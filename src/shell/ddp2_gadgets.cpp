#include "ddp2/ddp2_gadgets.h"
#include "ddp2/crc32.h"
#include "ddp2/recomp/m68k_state.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>

namespace ddp2 {

namespace {

struct SavestateHeaderView {
    char     magic[8];
    uint32_t version;
    uint32_t payload_size;
    uint32_t payload_crc32;
};

constexpr char kExpectedMagic[8] = { 'D', 'D', 'P', '2', 'S', 'T', '0', '1' };

uint8_t ram_u8(const std::array<uint8_t, 0x20000>& ram, uint32_t off) {
    return ram[off & 0x1FFFFu];
}

uint16_t ram_be16(const std::array<uint8_t, 0x20000>& ram, uint32_t off) {
    const uint32_t a = off & 0x1FFFFu;
    return static_cast<uint16_t>((static_cast<uint16_t>(ram[a]) << 8) | ram[(a + 1u) & 0x1FFFFu]);
}

uint32_t ram_be32(const std::array<uint8_t, 0x20000>& ram, uint32_t off) {
    const uint32_t a = off & 0x1FFFFu;
    return (static_cast<uint32_t>(ram[a]) << 24)
         | (static_cast<uint32_t>(ram[(a + 1u) & 0x1FFFFu]) << 16)
         | (static_cast<uint32_t>(ram[(a + 2u) & 0x1FFFFu]) << 8)
         |  static_cast<uint32_t>(ram[(a + 3u) & 0x1FFFFu]);
}

uint64_t decode_bcd32(uint32_t v) {
    uint64_t out = 0;
    for (int shift = 28; shift >= 0; shift -= 4) {
        const uint32_t d = (v >> shift) & 0xFu;
        if (d > 9u) return static_cast<uint64_t>(v); // Fallback if not valid BCD
        out = out * 10u + d;
    }
    return out;
}

std::string trim_str(std::string s) {
    auto is_ws = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

uint32_t parse_hex_or_dec(const std::string& val) {
    if (val.empty()) return 0u;
    uint32_t raw = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 0));
    // Allow users to write either 0x801234 (full 68000 bus address) or 0x1234 (RAM offset)
    if (raw >= 0x800000u && raw < 0x820000u) {
        raw -= 0x800000u;
    }
    return raw & 0x1FFFFu;
}

} // namespace

const char* ddp2_stage_name(int stage_1_to_7) {
    switch (stage_1_to_7) {
        case 1: return "WAKING OF INSECTS";
        case 2: return "ATTACK";
        case 3: return "SOAR";
        case 4: return "INVASION";
        case 5: return "IMPRISONMENT";
        case 6: return "THE END";
        case 7: return "THE TRUTH (TLB)";
        default: return "STAGE";
    }
}

bool inspect_state_slot(const std::filesystem::path& path, StateSlotMeta& out) {
    out = StateSlotMeta{};
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return false;

    std::ifstream f(path, std::ios::binary);
    if (!f) return false;

    SavestateHeaderView hdr{};
    f.read(reinterpret_cast<char*>(&hdr), static_cast<std::streamsize>(sizeof(hdr)));
    if (f.gcount() != static_cast<std::streamsize>(sizeof(hdr))) return false;
    if (std::memcmp(hdr.magic, kExpectedMagic, sizeof(kExpectedMagic)) != 0 || hdr.version != 1u) {
        return false;
    }

    // Payload begins with: M68kState, mainram (0x20000), int irq4_line_accum_, uint64_t frame_count_
    const std::streamoff frame_off = static_cast<std::streamoff>(
        sizeof(SavestateHeaderView) + sizeof(recomp::M68kState) + 0x20000u + sizeof(int));
    f.seekg(frame_off, std::ios::beg);
    uint64_t fcnt = 0;
    f.read(reinterpret_cast<char*>(&fcnt), static_cast<std::streamsize>(sizeof(fcnt)));
    if (f.gcount() == static_cast<std::streamsize>(sizeof(fcnt))) {
        out.frame_count = fcnt;
    }

    out.exists = true;
    out.payload_size = hdr.payload_size;

    // Portable file modification time formatting
    const auto ftime = std::filesystem::last_write_time(path, ec);
    if (!ec) {
        const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
        const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
        std::tm tm_buf{};
#if defined(_WIN32)
        localtime_s(&tm_buf, &tt);
#else
        localtime_r(&tt, &tm_buf);
#endif
        char tstr[32];
        std::snprintf(tstr, sizeof(tstr), "%02d/%02d %02d:%02d",
                      tm_buf.tm_mon + 1, tm_buf.tm_mday, tm_buf.tm_hour, tm_buf.tm_min);
        out.timestamp_str = tstr;
    } else {
        out.timestamp_str = "SAVED";
    }
    return true;
}

bool extract_state_mainram(const std::filesystem::path& path, std::array<uint8_t, 0x20000>& out_ram) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;

    SavestateHeaderView hdr{};
    f.read(reinterpret_cast<char*>(&hdr), static_cast<std::streamsize>(sizeof(hdr)));
    if (f.gcount() != static_cast<std::streamsize>(sizeof(hdr))) return false;
    if (std::memcmp(hdr.magic, kExpectedMagic, sizeof(kExpectedMagic)) != 0 || hdr.version != 1u) {
        return false;
    }

    const std::streamoff ram_off = static_cast<std::streamoff>(
        sizeof(SavestateHeaderView) + sizeof(recomp::M68kState));
    f.seekg(ram_off, std::ios::beg);
    f.read(reinterpret_cast<char*>(out_ram.data()), static_cast<std::streamsize>(out_ram.size()));
    return f.gcount() == static_cast<std::streamsize>(out_ram.size());
}

Ddp2RamMap load_ddp2_ram_map(const std::filesystem::path& rom_dir, GameVersion ver) {
    Ddp2RamMap map{};
    const char* ver_sec = (ver == GameVersion::V102) ? "[v102]"
                        : (ver == GameVersion::V101) ? "[v101]" : "[v100]";

    std::ifstream f(rom_dir / "ddp2_rammap.ini");
    if (!f) return map;

    bool in_section = true; // Accept top-level or matching [v102]/[v101]/[v100] section
    std::string line;
    while (std::getline(f, line)) {
        line = trim_str(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            in_section = (line == ver_sec || line == "[all]");
            continue;
        }
        if (!in_section) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_str(line.substr(0, eq));
        const std::string v = trim_str(line.substr(eq + 1));

        if (k == "score")            { map.score_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "score_bcd")   { map.score_bcd = (v == "1" || v == "true"); }
        else if (k == "hiscore")     { map.hiscore_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "stage")       { map.stage_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "stage_base")  { map.stage_base = std::atoi(v.c_str()); }
        else if (k == "power")       { map.power_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "lives")       { map.lives_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "bombs")       { map.bombs_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "energy")      { map.energy_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "energy_max")  { map.energy_max = std::max(1u, static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0))); }
        else if (k == "chain")       { map.chain_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "boss_hp")     { map.boss_hp_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "boss_max_hp") { map.boss_max_hp_off = parse_hex_or_dec(v); }
    }
    return map;
}

bool load_stage_records(const std::filesystem::path& path, Ddp2StageRecords& out) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        line = trim_str(line);
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_str(line.substr(0, eq));
        const uint64_t val = std::strtoull(trim_str(line.substr(eq + 1)).c_str(), nullptr, 10);
        if (k == "all_time_high_score") {
            out.all_time_high_score = val;
        } else if (k.rfind("stage_best_", 0) == 0) {
            const int idx = std::atoi(k.c_str() + 11) - 1;
            if (idx >= 0 && idx < Ddp2StageRecords::kNumStages) {
                out.stage_best_score[static_cast<size_t>(idx)] = val;
            }
        }
    }
    return true;
}

bool save_stage_records(const std::filesystem::path& path, const Ddp2StageRecords& rec) {
    std::ofstream f(path, std::ios::trunc);
    if (!f) return false;
    f << "# DoDonPachi II: Bee Storm - Stage Personal Best & High Score Records\n";
    f << "all_time_high_score=" << rec.all_time_high_score << "\n";
    for (int i = 0; i < Ddp2StageRecords::kNumStages; ++i) {
        f << "stage_best_" << (i + 1) << "=" << rec.stage_best_score[static_cast<size_t>(i)] << "\n";
    }
    return f.good();
}

void Ddp2TelemetryTracker::init(const Ddp2RamMap& map, const std::filesystem::path& records_path) {
    map_ = map;
    records_path_ = records_path;
    rec_ = Ddp2StageRecords{};
    tel_ = Ddp2LiveTelemetry{};
    observed_boss_peak_hp_ = 0;
    records_dirty_ = false;
    if (!records_path_.empty()) {
        load_stage_records(records_path_, rec_);
    }
    tel_.ram_calibrated = map_.calibrated;
    tel_.hiscore = rec_.all_time_high_score;
}

void Ddp2TelemetryTracker::update(const hw::PgmMachine& machine, double fps, bool is_native) {
    tel_.fps = fps;
    tel_.is_native = is_native;
    tel_.native_ratio = machine.native_ratio_percent();
    tel_.sprite_count = machine.video().last_sprite_count();
    tel_.active_voices = machine.sound().active_voices();
    tel_.ram_calibrated = map_.calibrated;

    if (!map_.calibrated) {
        tel_.hiscore = rec_.all_time_high_score;
        return;
    }

    const auto& ram = machine.main_ram();

    if (map_.score_off) {
        const uint32_t raw = ram_be32(ram, map_.score_off);
        tel_.score = map_.score_bcd ? decode_bcd32(raw) : static_cast<uint64_t>(raw);
    }
    if (map_.hiscore_off) {
        const uint32_t raw = ram_be32(ram, map_.hiscore_off);
        const uint64_t hi = map_.score_bcd ? decode_bcd32(raw) : static_cast<uint64_t>(raw);
        tel_.hiscore = std::max(hi, rec_.all_time_high_score);
    } else {
        tel_.hiscore = std::max(tel_.score, rec_.all_time_high_score);
    }

    if (map_.stage_off) {
        const int raw_st = static_cast<int>(ram_u8(ram, map_.stage_off)) + map_.stage_base;
        tel_.stage = std::clamp(raw_st, 1, Ddp2StageRecords::kNumStages);
    }

    if (map_.power_off) {
        // DDP2 uses a 4-level shot/laser power system (0..3 -> Lv 1..4)
        const int p = std::clamp(static_cast<int>(ram_u8(ram, map_.power_off)) + 1, 1, 4);
        tel_.power_level = p;
        tel_.power_to_max = 4 - p;
    }

    if (map_.lives_off) {
        tel_.lives = std::clamp(static_cast<int>(ram_u8(ram, map_.lives_off)), 0, 9);
    }
    if (map_.bombs_off) {
        tel_.bombs = std::clamp(static_cast<int>(ram_u8(ram, map_.bombs_off)), 0, 5);
    }
    if (map_.energy_off) {
        const uint32_t e = ram_be16(ram, map_.energy_off);
        tel_.energy_pct = std::clamp(static_cast<int>((e * 100u) / std::max(1u, map_.energy_max)), 0, 100);
    }
    if (map_.chain_off) {
        tel_.chain_hits = static_cast<int>(ram_be16(ram, map_.chain_off));
    }

    if (map_.boss_hp_off) {
        const int hp = static_cast<int>(ram_be16(ram, map_.boss_hp_off));
        if (hp > 0 && hp < 60000) {
            tel_.boss_active = true;
            tel_.boss_hp = hp;
            if (map_.boss_max_hp_off) {
                tel_.boss_max_hp = std::max(hp, static_cast<int>(ram_be16(ram, map_.boss_max_hp_off)));
            } else {
                observed_boss_peak_hp_ = std::max(observed_boss_peak_hp_, hp);
                tel_.boss_max_hp = std::max(1, observed_boss_peak_hp_);
            }
            tel_.boss_hp_pct = std::clamp((hp * 100) / std::max(1, tel_.boss_max_hp), 0, 100);
        } else {
            tel_.boss_active = false;
            tel_.boss_hp = 0;
            tel_.boss_max_hp = 0;
            tel_.boss_hp_pct = 0;
            observed_boss_peak_hp_ = 0;
        }
    }

    // Track per-stage score delta & Personal Bests
    if (tel_.score < rec_.prev_total_score) {
        // New run started or savestate rewound
        rec_.active_stage = tel_.stage;
        rec_.stage_start_score = tel_.score;
        rec_.current_stage_score = 0;
    } else if (tel_.stage != rec_.active_stage) {
        // Stage transition! Commit previous stage PB if beaten
        const size_t prev_idx = static_cast<size_t>(std::clamp(rec_.active_stage, 1, 7) - 1);
        if (rec_.current_stage_score > rec_.stage_best_score[prev_idx]) {
            rec_.stage_best_score[prev_idx] = rec_.current_stage_score;
            records_dirty_ = true;
        }
        rec_.active_stage = tel_.stage;
        rec_.stage_start_score = tel_.score;
        rec_.current_stage_score = 0;
    }

    rec_.prev_total_score = tel_.score;
    rec_.current_total_score = tel_.score;
    rec_.current_stage_score = (tel_.score >= rec_.stage_start_score) ? (tel_.score - rec_.stage_start_score) : 0;

    const size_t cur_idx = static_cast<size_t>(std::clamp(tel_.stage, 1, 7) - 1);
    if (rec_.current_stage_score > rec_.stage_best_score[cur_idx]) {
        rec_.stage_best_score[cur_idx] = rec_.current_stage_score;
        records_dirty_ = true;
    }
    if (tel_.score > rec_.all_time_high_score) {
        rec_.all_time_high_score = tel_.score;
        records_dirty_ = true;
    }
    tel_.hiscore = std::max(tel_.hiscore, rec_.all_time_high_score);
}

void Ddp2TelemetryTracker::flush_records() {
    if (records_dirty_ && !records_path_.empty()) {
        save_stage_records(records_path_, rec_);
        records_dirty_ = false;
    }
}

int run_savestate_ram_diff(const std::filesystem::path& state_a,
                           const std::filesystem::path& state_b,
                           const std::string& mode,
                           uint32_t target_val) {
    std::array<uint8_t, 0x20000> ram_a{}, ram_b{};
    if (!extract_state_mainram(state_a, ram_a)) {
        std::cerr << "Error: Failed to read Main RAM from " << state_a << "\n";
        return 1;
    }
    if (!extract_state_mainram(state_b, ram_b)) {
        std::cerr << "Error: Failed to read Main RAM from " << state_b << "\n";
        return 1;
    }

    std::cout << "====================================================================\n";
    std::cout << " DDP2 68000 Main RAM Diff (0x800000..0x81FFFF)  mode=" << mode;
    if (mode == "val") std::cout << " target=" << target_val;
    std::cout << "\n";
    std::cout << " A: " << state_a.string() << "\n";
    std::cout << " B: " << state_b.string() << "\n";
    std::cout << "====================================================================\n";

    int shown = 0;
    constexpr int kMaxShown = 80;
    // Skip sprite DMA buffer (0x0000..0x09FF) and stack (0x1E000..0x1FFFF) noise
    for (uint32_t off = 0x0A00u; off < 0x1E000u; off += 2u) {
        const uint16_t va = ram_be16(ram_a, off);
        const uint16_t vb = ram_be16(ram_b, off);
        if (va == vb) continue;

        bool match = false;
        if (mode == "all") match = true;
        else if (mode == "inc") match = (vb > va);
        else if (mode == "dec") match = (vb < va);
        else if (mode == "val") {
            const uint32_t v32b = (off + 4u <= 0x20000u) ? ram_be32(ram_b, off) : 0u;
            match = (vb == target_val || ram_u8(ram_b, off) == target_val ||
                     ram_u8(ram_b, off + 1u) == target_val || v32b == target_val);
        }
        if (match) {
            const uint32_t v32a = (off + 4u <= 0x20000u) ? ram_be32(ram_a, off) : 0u;
            const uint32_t v32b = (off + 4u <= 0x20000u) ? ram_be32(ram_b, off) : 0u;
            std::printf("  0x%06X (+0x%05X) | u16: %5u -> %5u (0x%04X -> 0x%04X) | u32: %u -> %u\n",
                        0x800000u + off, off, va, vb, va, vb, v32a, v32b);
            if (++shown >= kMaxShown) {
                std::cout << "  ... (capped at " << kMaxShown << " entries; refine with --inc / --dec / --val N)\n";
                break;
            }
        }
    }
    std::cout << "Total matches shown: " << shown << "\n";
    return 0;
}

} // namespace ddp2
