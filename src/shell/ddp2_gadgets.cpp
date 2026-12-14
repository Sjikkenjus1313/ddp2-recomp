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
#include <map>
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

int32_t ram_s32(const std::array<uint8_t, 0x20000>& ram, uint32_t off) {
    return static_cast<int32_t>(ram_be32(ram, off));
}

bool is_valid_bcd32(uint32_t v) {
    for (int shift = 28; shift >= 0; shift -= 4) {
        if (((v >> shift) & 0xFu) > 9u) return false;
    }
    return true;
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

int decode_bcd16(uint16_t v) {
    int out = 0;
    for (int shift = 12; shift >= 0; shift -= 4) {
        const uint32_t d = (static_cast<uint32_t>(v) >> shift) & 0xFu;
        if (d > 9u) return static_cast<int>(v); // Fallback to binary if any hex nibble > 9
        out = out * 10 + static_cast<int>(d);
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

Ddp2RamMap default_ddp2_ram_map(GameVersion /*ver*/) {
    // Verified directly from live DoDonPachi II: Bee Storm (IGS PGM, v102) 68000 Main RAM
    // snapshots and cross-checked 1:1 against IGS023 TX VRAM HUD tiles.
    // Applied as the built-in default across v102/v101/v100 (overridable via ddp2_rammap.ini).
    Ddp2RamMap map{};
    map.calibrated            = true;
    map.player_active_off     = 0x15A6Eu; // 0x815A6E (u16 BE = 0x0101 while P1 is in gameplay in BOTH Bomb & Energy styles!)
    map.score_off             = 0x15A38u; // 0x815A38 (u32 BE BCD: 8-digit P1 score)
    map.score_bcd             = true;
    map.stage_start_score_off = 0x15A7Eu; // 0x815A7E (u32 BE BCD: native score snapshot at stage start)
    map.hiscore_off           = 0u;       // Tracked persistently in <set>_records.ini
    map.stage_off             = 0u;       // Auto-tracked via verified 0x815A7E stage-start score transitions (overridable via ddp2_rammap.ini)
    map.stage_base            = 0;
    map.power_off             = 0x1260Bu; // 0x81260A low byte (0..3 -> Shot Power Lv 1..4)
    map.lives_off             = 0x15A74u; // 0x815A74 (u8 live remaining reserve ships; 0x815A72 is static initial reserve)
    map.bombs_off             = 0x1260Fu; // 0x81260E low byte (0..5 bomb stock in Bomb Style; 0x40 in Energy Style)
    map.style_flag_off        = 0x12602u; // 0x812602 (u16 BE: 0 = Energy Style, 1 = Bomb Style)
    map.energy_off            = 0x15A20u; // 0x815A20 (u32 BE fixed-point 0..0x10000 gauge)
    map.energy_32bit          = true;
    map.energy_max            = 0x10000u;
    map.chain_off             = 0x15A4Cu; // 0x815A4C (u16 BE BCD hit chain)
    map.chain_bcd             = true;
    map.boss_active_off       = 0x15A68u; // 0x815A68 (u16 BE != 0 during Stage Boss)
    map.boss_ptr_table_off    = 0x16496u; // 0x816496 (12x u32 BE pointers to boss core & parts)
    map.entity_table_off      = 0x0EFE2u; // 0x80EFE2 (enemy/boss entity pool, stride 0x192)
    map.entity_stride         = 0x192u;
    map.entity_count          = 16u;
    map.entity_hp_field       = 0xC6u;    // Entity +0xC6: signed 32-bit BE HP
    map.midboss_hp_threshold  = 8000;
    map.operator_diff_off     = 0x03807u; // 0x803807 (u8: native IGS Operator Difficulty 0=Easy,1=Norm,2=Hard,3=Hardest)
    return map;
}

Ddp2RamMap load_ddp2_ram_map(const std::filesystem::path& rom_dir, GameVersion ver) {
    Ddp2RamMap map = default_ddp2_ram_map(ver);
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

        if (k == "player_active")         { map.player_active_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "score")            { map.score_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "score_bcd")        { map.score_bcd = (v == "1" || v == "true"); }
        else if (k == "stage_start_score"){ map.stage_start_score_off = parse_hex_or_dec(v); }
        else if (k == "hiscore")          { map.hiscore_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "stage")            { map.stage_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "stage_base")       { map.stage_base = std::atoi(v.c_str()); }
        else if (k == "power")            { map.power_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "lives")            { map.lives_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "bombs")            { map.bombs_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "energy")           { map.energy_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "energy_32bit")     { map.energy_32bit = (v == "1" || v == "true"); }
        else if (k == "energy_max")       { map.energy_max = std::max(1u, static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0))); }
        else if (k == "chain")            { map.chain_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "chain_bcd")        { map.chain_bcd = (v == "1" || v == "true"); }
        else if (k == "operator_diff")    { map.operator_diff_off = parse_hex_or_dec(v); }
        else if (k == "boss_hp")          { map.boss_hp_off = parse_hex_or_dec(v); map.calibrated = true; }
        else if (k == "boss_max_hp")      { map.boss_max_hp_off = parse_hex_or_dec(v); }
        else if (k == "boss_active")      { map.boss_active_off = parse_hex_or_dec(v); }
        else if (k == "boss_ptr_table")   { map.boss_ptr_table_off = parse_hex_or_dec(v); }
        else if (k == "entity_table")     { map.entity_table_off = parse_hex_or_dec(v); }
    }
    return map;
}

std::string stage_records_bucket_key(DifficultyMode mode, GameDifficulty diff) {
    const char* mp = (mode == DifficultyMode::ArcadeOperator)  ? "op"
                   : (mode == DifficultyMode::RecompOverdrive) ? "rc" : "comb";
    const char* dp = (diff == GameDifficulty::Easy)     ? "easy"
                   : (diff == GameDifficulty::Normal)   ? "normal"
                   : (diff == GameDifficulty::Hard)     ? "hard" : "veryhard";
    return std::string(mp) + "_" + dp;
}

namespace {

struct StageRecordBucket {
    uint64_t all_time_high_score = 0;
    std::array<uint64_t, Ddp2StageRecords::kNumStages> stage_best_score{};

    bool is_empty() const {
        if (all_time_high_score != 0) return false;
        for (uint64_t v : stage_best_score) {
            if (v != 0) return false;
        }
        return true;
    }
};

bool load_all_record_buckets(const std::filesystem::path& path,
                             std::map<std::string, StageRecordBucket>& out_buckets) {
    out_buckets.clear();
    std::ifstream f(path);
    if (!f) return false;

    std::string cur_sec = "op_normal"; // Legacy unsectioned files map to Arcade Operator Normal
    std::string line;
    while (std::getline(f, line)) {
        line = trim_str(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']' && line.size() > 2) {
            cur_sec = trim_str(line.substr(1, line.size() - 2));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_str(line.substr(0, eq));
        const uint64_t val = std::strtoull(trim_str(line.substr(eq + 1)).c_str(), nullptr, 10);
        auto& b = out_buckets[cur_sec];
        if (k == "all_time_high_score") {
            b.all_time_high_score = val;
        } else if (k.rfind("stage_best_", 0) == 0) {
            const int idx = std::atoi(k.c_str() + 11) - 1;
            if (idx >= 0 && idx < Ddp2StageRecords::kNumStages) {
                b.stage_best_score[static_cast<size_t>(idx)] = val;
            }
        }
    }
    return true;
}

bool write_all_record_buckets(const std::filesystem::path& path,
                              const std::map<std::string, StageRecordBucket>& buckets) {
    std::ofstream f(path, std::ios::trunc);
    if (!f) return false;
    f << "# DoDonPachi II: Bee Storm - Per-Difficulty Stage Personal Best & High Score Records\n";
    for (const auto& [sec, b] : buckets) {
        f << "\n[" << sec << "]\n";
        f << "all_time_high_score=" << b.all_time_high_score << "\n";
        for (int i = 0; i < Ddp2StageRecords::kNumStages; ++i) {
            f << "stage_best_" << (i + 1) << "=" << b.stage_best_score[static_cast<size_t>(i)] << "\n";
        }
    }
    return f.good();
}

} // namespace

bool load_stage_records_for(const std::filesystem::path& path,
                            DifficultyMode mode, GameDifficulty diff,
                            Ddp2StageRecords& out) {
    out.all_time_high_score = 0;
    out.stage_best_score.fill(0);
    std::map<std::string, StageRecordBucket> buckets;
    if (!load_all_record_buckets(path, buckets)) return false;
    const std::string key = stage_records_bucket_key(mode, diff);
    auto it = buckets.find(key);
    if (it == buckets.end()) return true; // File exists, this difficulty just has no records yet
    out.all_time_high_score = it->second.all_time_high_score;
    out.stage_best_score    = it->second.stage_best_score;
    return true;
}

bool save_stage_records_for(const std::filesystem::path& path,
                            DifficultyMode mode, GameDifficulty diff,
                            const Ddp2StageRecords& rec) {
    std::map<std::string, StageRecordBucket> buckets;
    load_all_record_buckets(path, buckets);
    StageRecordBucket b{};
    b.all_time_high_score = rec.all_time_high_score;
    b.stage_best_score    = rec.stage_best_score;
    buckets[stage_records_bucket_key(mode, diff)] = b;
    return write_all_record_buckets(path, buckets);
}

bool reset_stage_records_for(const std::filesystem::path& path,
                             DifficultyMode mode, GameDifficulty diff) {
    std::map<std::string, StageRecordBucket> buckets;
    load_all_record_buckets(path, buckets);
    buckets.erase(stage_records_bucket_key(mode, diff));
    return write_all_record_buckets(path, buckets);
}

bool load_stage_records(const std::filesystem::path& path, Ddp2StageRecords& out) {
    return load_stage_records_for(path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, out);
}

bool save_stage_records(const std::filesystem::path& path, const Ddp2StageRecords& rec) {
    return save_stage_records_for(path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, rec);
}

void Ddp2TelemetryTracker::init(const Ddp2RamMap& map, const std::filesystem::path& records_path,
                                DifficultyMode mode, GameDifficulty diff) {
    map_ = map;
    records_path_ = records_path;
    active_diff_mode_ = mode;
    active_diff_ = diff;
    rec_ = Ddp2StageRecords{};
    tel_ = Ddp2LiveTelemetry{};
    observed_boss_peak_hp_ = 0;
    observed_parts_peak_hp_ = 0;
    prev_valid_boss_hp_ = 0;
    boss_phase_ = 1;
    prev_boss_is_stage_ = false;
    locked_stage_core_ = false;
    stage_boss_zero_frames_ = 0;
    last_stage_boss_peak_ = 0;
    last_stage_boss_stage_ = 0;
    records_dirty_ = false;
    prev_in_game_ = false;
    inactive_grace_frames_ = 0;
    has_stage_start_baseline_ = false;
    tracked_stage_ = 1;
    last_native_stage_start_ = 0;
    if (!records_path_.empty()) {
        load_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_);
    }
    tel_.ram_calibrated = map_.calibrated;
    tel_.hiscore = rec_.all_time_high_score;
}

void Ddp2TelemetryTracker::set_difficulty_bucket(DifficultyMode mode, GameDifficulty diff) {
    if (mode == active_diff_mode_ && diff == active_diff_) return;
    flush_records();
    active_diff_mode_ = mode;
    active_diff_ = diff;
    rec_.all_time_high_score = 0;
    rec_.stage_best_score.fill(0);
    if (!records_path_.empty()) {
        load_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_);
    }
    tel_.hiscore = std::max(tel_.score, rec_.all_time_high_score);
}

void Ddp2TelemetryTracker::reset_current_records() {
    rec_.all_time_high_score = 0;
    rec_.stage_best_score.fill(0);
    records_dirty_ = false;
    if (!records_path_.empty()) {
        reset_stage_records_for(records_path_, active_diff_mode_, active_diff_);
    }
    tel_.hiscore = tel_.in_game ? tel_.score : 0ull;
}

void Ddp2TelemetryTracker::update(const hw::PgmMachine& machine, double fps, bool is_native) {
    update_from_ram(machine.main_ram(),
                    machine.video().last_sprite_count(),
                    machine.sound().active_voices(),
                    fps, is_native, machine.native_ratio_percent());
}

void Ddp2TelemetryTracker::update_from_ram(const std::array<uint8_t, 0x20000>& ram,
                                           int sprite_count, int active_voices,
                                           double fps, bool is_native, double native_ratio) {
    tel_.fps = fps;
    tel_.is_native = is_native;
    tel_.native_ratio = native_ratio;
    tel_.sprite_count = sprite_count;
    tel_.active_voices = active_voices;
    tel_.ram_calibrated = map_.calibrated;

    if (!map_.calibrated) {
        tel_.in_game = false;
        tel_.hiscore = rec_.all_time_high_score;
        return;
    }

    // Check whether P1 is in active gameplay (0x815A6E == 0x0101 in BOTH Bomb & Energy styles).
    // Once a run is underway (prev_in_game_ == true), we also hold in_game across transient
    // death/respawn or cutscene windows so Power-Up, Boss Vitality, and Stage never flicker/reset!
    bool raw_player_active = true;
    if (map_.player_active_off) {
        raw_player_active = (ram_be16(ram, map_.player_active_off) != 0u);
    }

    const bool peek_stage_boss = (map_.boss_active_off != 0u) &&
                                 (ram_be16(ram, map_.boss_active_off) != 0u);
    uint64_t peek_score = tel_.score;
    bool peek_score_valid = false;
    if (map_.score_off) {
        const uint32_t raw = ram_be32(ram, map_.score_off);
        if (!map_.score_bcd || is_valid_bcd32(raw)) {
            peek_score = map_.score_bcd ? decode_bcd32(raw) : static_cast<uint64_t>(raw);
            peek_score_valid = true;
        }
    }

    bool in_game = raw_player_active;
    if (raw_player_active) {
        inactive_grace_frames_ = 0;
    } else if (prev_in_game_) {
        if (peek_stage_boss) {
            // Stage Boss encounter is still active (Energy Blast or mid-boss death/respawn)
            inactive_grace_frames_ = 0;
            in_game = true;
        } else if (peek_score_valid && peek_score > rec_.prev_total_score) {
            // Score is actively climbing (Energy Blast / active gameplay)
            inactive_grace_frames_ = 0;
            in_game = true;
        } else if (peek_score_valid && peek_score == 0ull && rec_.prev_total_score > 0ull) {
            // Score explicitly cleared to 0 (machine reset / title screen) -> exit immediately
            inactive_grace_frames_ = 0;
            in_game = false;
        } else if (++inactive_grace_frames_ <= 420) {
            // Hold up to ~7s across Energy Blast (~4s) or Death/Respawn (~3s) animations
            in_game = true;
        } else {
            in_game = false;
        }
    }
    tel_.in_game = in_game;

    if (!in_game) {
        prev_in_game_ = false;
        inactive_grace_frames_ = 0;
        tel_.boss_active = false;
        tel_.boss_is_stage_boss = false;
        tel_.boss_phase = 1;
        tel_.boss_parts_alive = 0;
        tel_.boss_hp = 0;
        tel_.boss_max_hp = 0;
        tel_.boss_hp_pct = 0;
        observed_boss_peak_hp_ = 0;
        prev_valid_boss_hp_ = 0;
        boss_phase_ = 1;
        locked_stage_core_ = false;
        stage_boss_zero_frames_ = 0;
        last_stage_boss_peak_ = 0;
        last_stage_boss_stage_ = 0;
        tel_.hiscore = rec_.all_time_high_score;
        return;
    }

    if (peek_score_valid) {
        tel_.score = peek_score;
    }
    if (map_.hiscore_off) {
        const uint32_t raw = ram_be32(ram, map_.hiscore_off);
        const uint64_t hi = map_.score_bcd ? decode_bcd32(raw) : static_cast<uint64_t>(raw);
        tel_.hiscore = std::max(hi, rec_.all_time_high_score);
    } else {
        tel_.hiscore = std::max(tel_.score, rec_.all_time_high_score);
    }

    // Hold Shot Power / Lives / Bombs during transient Energy Blast or explosion frames
    // when raw_player_active drops to 0 so the Power-Up indicator never flashes empty!
    if (raw_player_active) {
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
            const bool is_energy_style = (map_.style_flag_off != 0u) &&
                                         (ram_be16(ram, map_.style_flag_off) == 0u);
            tel_.bombs = is_energy_style ? 0 : std::clamp(static_cast<int>(ram_u8(ram, map_.bombs_off)), 0, 5);
        }
    }
    if (map_.energy_off) {
        const uint32_t e = map_.energy_32bit ? ram_be32(ram, map_.energy_off)
                                             : static_cast<uint32_t>(ram_be16(ram, map_.energy_off));
        const uint64_t pct = (static_cast<uint64_t>(e) * 100ull) / std::max<uint64_t>(1ull, map_.energy_max);
        tel_.energy_pct = std::clamp(static_cast<int>(pct), 0, 100);
    }
    if (map_.chain_off) {
        const uint16_t raw_c = ram_be16(ram, map_.chain_off);
        tel_.chain_hits = map_.chain_bcd ? decode_bcd16(raw_c) : static_cast<int>(raw_c);
    }

    // ---- Boss / Midboss HP & Destructible Sub-Parts Tracking ----
    bool boss_found = false;
    bool is_stage_boss = false;
    bool stage_boss_flag = false;
    int  boss_hp = 0;
    int  boss_parts = 0;
    int  parts_hp_sum = 0;
    bool stage_boss_core_dead = false;
    bool stage_boss_core_overkilled = false;

    if (map_.boss_hp_off) {
        // Direct 16-bit override from ddp2_rammap.ini
        const int hp = static_cast<int>(ram_be16(ram, map_.boss_hp_off));
        if (hp > 0 && hp < 60000) {
            boss_found = true;
            is_stage_boss = true;
            boss_hp = hp;
        }
    } else {
        stage_boss_flag = (map_.boss_active_off != 0u) && (ram_be16(ram, map_.boss_active_off) != 0u);
        if (map_.boss_ptr_table_off != 0u) {
            const uint32_t core_ptr = ram_be32(ram, map_.boss_ptr_table_off);
            if (core_ptr >= 0x800000u && core_ptr + map_.entity_hp_field + 4u <= 0x820000u) {
                const int32_t chp = ram_s32(ram, (core_ptr - 0x800000u) + map_.entity_hp_field);
                if (chp <= 0) stage_boss_core_dead = true;
                if (chp < 0)  stage_boss_core_overkilled = true;
            }
        }

        if (stage_boss_flag && map_.boss_ptr_table_off != 0u) {
            is_stage_boss = true;
            int core_hp = 0;

            for (uint32_t i = 0; i < 12u; ++i) {
                const uint32_t ptr = ram_be32(ram, map_.boss_ptr_table_off + i * 4u);
                if (ptr < 0x800000u || ptr + map_.entity_hp_field + 4u > 0x820000u) continue;
                const uint32_t ent_off = ptr - 0x800000u;
                // NOTE: Do NOT skip ptr[0] when flags momentarily flicker to 0 during an Energy Blast
                // (Hyper Laser) freeze/invincibility window! Dead boss entities always have hp <= 0.
                const uint16_t flags = ram_be16(ram, ent_off);
                const int32_t hp = ram_s32(ram, ent_off + map_.entity_hp_field);
                if (hp <= 0 || hp > 10000000) continue;

                if (i == 0u) {
                    core_hp = hp;
                } else if (flags != 0u) {
                    ++boss_parts;
                    parts_hp_sum += hp;
                }
            }

            if (core_hp > 0) {
                boss_found = true;
                boss_hp = core_hp;
                locked_stage_core_ = true;
            } else if (!locked_stage_core_ && parts_hp_sum > 0) {
                // Only fall back to parts sum if we haven't locked onto the main boss core
                // (prevents jumping from 0% core HP back to 100% parts HP during core defeat!)
                boss_found = true;
                boss_hp = parts_hp_sum;
            }
        }

        // Fallback: if stage_boss_flag is set OR scanning for a Midboss in the entity pool
        if (!boss_found && !locked_stage_core_ && map_.entity_table_off != 0u && map_.entity_stride >= 0xD0u) {
            int32_t best_hp = 0;
            const int32_t min_hp = stage_boss_flag ? 1 : map_.midboss_hp_threshold;
            for (uint32_t i = 0; i < map_.entity_count; ++i) {
                const uint32_t ent_off = map_.entity_table_off + i * map_.entity_stride;
                if (ent_off + map_.entity_hp_field + 4u > 0x20000u) break;
                const uint16_t flags = ram_be16(ram, ent_off);
                if (flags == 0u) continue;
                const int32_t hp = ram_s32(ram, ent_off + map_.entity_hp_field);
                if (hp >= min_hp && hp < 10000000 && hp > best_hp) {
                    best_hp = hp;
                }
            }
            if (best_hp > 0) {
                boss_found = true;
                is_stage_boss = stage_boss_flag;
                boss_hp = best_hp;
            }
        }
    }

    if (boss_found) {
        if (!tel_.boss_active || is_stage_boss != prev_boss_is_stage_) {
            if (is_stage_boss && last_stage_boss_peak_ > boss_hp && last_stage_boss_stage_ == tracked_stage_) {
                // Recover peak HP if boss_active_off flickered momentarily during Energy Blast
                observed_boss_peak_hp_ = last_stage_boss_peak_;
            } else {
                observed_boss_peak_hp_ = boss_hp;
                observed_parts_peak_hp_ = parts_hp_sum;
                boss_phase_ = 1;
            }
        } else if (is_stage_boss && stage_boss_zero_frames_ >= 12 &&
                   boss_hp > prev_valid_boss_hp_ + std::max(1, observed_boss_peak_hp_ / 5)) {
            // Genuine multi-phase Stage Boss form transition: HP refilled significantly UPWARD
            // above what it was before the transition (NEVER triggers on an Energy Blast blip
            // where the boss comes back at equal or lower HP!).
            ++boss_phase_;
            observed_boss_peak_hp_ = boss_hp;
            observed_parts_peak_hp_ = parts_hp_sum;
        } else if (boss_hp > observed_boss_peak_hp_) {
            // Higher peak observed (e.g., savestate load into earlier part of fight or Phase 2 refill)
            observed_boss_peak_hp_ = boss_hp;
        }
        if (parts_hp_sum > observed_parts_peak_hp_) {
            observed_parts_peak_hp_ = parts_hp_sum;
        }
        prev_valid_boss_hp_ = boss_hp;
        stage_boss_zero_frames_ = 0;
        prev_boss_is_stage_ = is_stage_boss;
        if (is_stage_boss) {
            last_stage_boss_peak_ = std::max(last_stage_boss_peak_, observed_boss_peak_hp_);
            last_stage_boss_stage_ = tracked_stage_;
        }
        tel_.boss_active = true;
        tel_.boss_is_stage_boss = is_stage_boss;
        tel_.boss_phase = boss_phase_;
        tel_.boss_parts_alive = boss_parts;
        tel_.boss_parts_hp = parts_hp_sum;
        tel_.boss_parts_max_hp = observed_parts_peak_hp_;
        tel_.boss_parts_pct = (observed_parts_peak_hp_ > 0 && parts_hp_sum > 0)
                                  ? std::clamp(static_cast<int>((static_cast<int64_t>(parts_hp_sum) * 100 +
                                                                 observed_parts_peak_hp_ - 1) /
                                                                observed_parts_peak_hp_),
                                               1, 100)
                                  : 0;
        tel_.boss_hp = boss_hp;
        if (map_.boss_max_hp_off) {
            tel_.boss_max_hp = std::max(boss_hp, static_cast<int>(ram_be16(ram, map_.boss_max_hp_off)));
        } else {
            tel_.boss_max_hp = std::max(1, observed_boss_peak_hp_);
        }
        tel_.boss_hp_pct = std::clamp(
            static_cast<int>((static_cast<int64_t>(boss_hp) * 100 + tel_.boss_max_hp - 1) / tel_.boss_max_hp),
            1, 100);
    } else if (stage_boss_flag && observed_boss_peak_hp_ > 0) {
        // Stage boss flag (0x815A68) is still set while boss core HP is <= 0 or unreadable.
        // In DDP2, a defeated boss Core ALWAYS overkills to strictly negative HP (e.g. -36);
        // drain the bar cleanly to 0% right away (2-frame debounce) so it NEVER stays stuck
        // partially filled during death explosions! Meanwhile, a transient chp == 0 unreadable
        // during an Energy Blast holds the last valid HP smoothly without flickering.
        ++stage_boss_zero_frames_;
        tel_.boss_active = true;
        tel_.boss_is_stage_boss = true;
        tel_.boss_phase = boss_phase_;
        tel_.boss_parts_alive = stage_boss_core_overkilled ? 0 : boss_parts;
        tel_.boss_max_hp = std::max(1, observed_boss_peak_hp_);
        const bool was_near_phase_end = (prev_valid_boss_hp_ <= observed_boss_peak_hp_ / 4);
        if ((stage_boss_core_overkilled && stage_boss_zero_frames_ >= 2) ||
            (was_near_phase_end && stage_boss_zero_frames_ > 12) ||
            stage_boss_zero_frames_ > 300) {
            tel_.boss_hp = 0;
            tel_.boss_hp_pct = 0;
            tel_.boss_parts_hp = 0;
            tel_.boss_parts_pct = 0;
        }
    } else {
        tel_.boss_active = false;
        tel_.boss_is_stage_boss = false;
        tel_.boss_phase = 1;
        tel_.boss_parts_alive = 0;
        tel_.boss_parts_hp = 0;
        tel_.boss_parts_max_hp = 0;
        tel_.boss_parts_pct = 0;
        tel_.boss_hp = 0;
        tel_.boss_max_hp = 0;
        tel_.boss_hp_pct = 0;
        observed_boss_peak_hp_ = 0;
        observed_parts_peak_hp_ = 0;
        prev_valid_boss_hp_ = 0;
        boss_phase_ = 1;
        locked_stage_core_ = false;
        stage_boss_zero_frames_ = 0;
        prev_boss_is_stage_ = false;
        if (stage_boss_core_dead) {
            last_stage_boss_peak_ = 0;
            last_stage_boss_stage_ = 0;
        }
    }

    // ---- Track Stage Progression, Per-Stage Score Delta & Personal Bests ----
    uint64_t native_ss = 0;
    bool has_native_ss = false;
    if (map_.stage_start_score_off) {
        const uint32_t raw_ss = ram_be32(ram, map_.stage_start_score_off);
        if (!map_.score_bcd || is_valid_bcd32(raw_ss)) {
            const uint64_t ss = map_.score_bcd ? decode_bcd32(raw_ss) : static_cast<uint64_t>(raw_ss);
            if (ss <= tel_.score) {
                native_ss = ss;
                has_native_ss = true;
            }
        }
    }

    if (map_.stage_off != 0u) {
        // Explicit RAM stage byte configured (e.g., via ddp2_rammap.ini or unit test)
        const int raw_st = static_cast<int>(ram_u8(ram, map_.stage_off)) + map_.stage_base;
        tel_.stage = std::clamp(raw_st, 1, Ddp2StageRecords::kNumStages);
    } else if (has_native_ss) {
        // Calibrated DDP2 transition detector: 0x815A7E snapshots total score at every new stage!
        if (!prev_in_game_ || !has_stage_start_baseline_) {
            tracked_stage_ = (native_ss == 0ull) ? 1 : 2;
            last_native_stage_start_ = native_ss;
            has_stage_start_baseline_ = true;
        } else if (native_ss > last_native_stage_start_) {
            // Game just advanced to the next stage! Commit finished stage's final PB first.
            const uint64_t finished_stage_score =
                std::max(rec_.current_stage_score, native_ss - last_native_stage_start_);
            const size_t prev_idx = static_cast<size_t>(std::clamp(tracked_stage_, 1, 7) - 1);
            if (finished_stage_score > rec_.stage_best_score[prev_idx]) {
                rec_.stage_best_score[prev_idx] = finished_stage_score;
                records_dirty_ = true;
            }
            tracked_stage_ = std::min(Ddp2StageRecords::kNumStages, tracked_stage_ + 1);
            last_native_stage_start_ = native_ss;
            last_stage_boss_peak_ = 0;
            last_stage_boss_stage_ = 0;
        } else if (native_ss == 0ull && last_native_stage_start_ > 0ull && tel_.score < rec_.prev_total_score) {
            // New run started from Stage 1 or savestate rewound back to Stage 1
            tracked_stage_ = 1;
            last_native_stage_start_ = 0ull;
            last_stage_boss_peak_ = 0;
            last_stage_boss_stage_ = 0;
        } else if (native_ss < last_native_stage_start_) {
            // Savestate loaded from an earlier stage
            tracked_stage_ = (native_ss == 0ull) ? 1 : std::max(1, tracked_stage_ - 1);
            last_native_stage_start_ = native_ss;
            last_stage_boss_peak_ = 0;
            last_stage_boss_stage_ = 0;
        }
        tel_.stage = tracked_stage_;
    } else {
        tel_.stage = tracked_stage_;
    }

    if (has_native_ss) {
        rec_.active_stage = tel_.stage;
        rec_.stage_start_score = native_ss;
    } else {
        if (tel_.score < rec_.prev_total_score) {
            rec_.active_stage = tel_.stage;
            rec_.stage_start_score = tel_.score;
            rec_.current_stage_score = 0;
        } else if (tel_.stage != rec_.active_stage) {
            const size_t prev_idx = static_cast<size_t>(std::clamp(rec_.active_stage, 1, 7) - 1);
            if (rec_.current_stage_score > rec_.stage_best_score[prev_idx]) {
                rec_.stage_best_score[prev_idx] = rec_.current_stage_score;
                records_dirty_ = true;
            }
            rec_.active_stage = tel_.stage;
            rec_.stage_start_score = tel_.score;
            rec_.current_stage_score = 0;
        }
    }

    prev_in_game_ = true;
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
        save_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_);
        records_dirty_ = false;
    }
}

// ============================================================================
// In-Game Difficulty, Starting Lives, Score Extend & Stage 7 TLB Rules Engine
// ============================================================================

void Ddp2GameplayRulesEngine::reset() {
    prev_in_game_ = false;
    used_continue_ = false;
    tlb_boost_applied_ = false;
    last_applied_op_diff_ = -1;
    peak_run_score_ = 0;
    prev_score_ = 0;
    peak_stage_ = 1;
    peak_chain_ = 0;
    extends_awarded_ = 0;
    prev_energy_raw_ = 0;
    last_ent_hp_.fill(0);
    ent_scaled_.fill(false);
}

double Ddp2GameplayRulesEngine::tempo_multiplier(GameDifficulty /*diff*/) {
    // Always keep native 59.1856 Hz arcade clock so FPS & ICS2115 audio stay rock-steady.
    return 1.00;
}

uint64_t Ddp2GameplayRulesEngine::next_extend_threshold(ExtendMode mode, int extends_awarded) {
    switch (mode) {
        case ExtendMode::Off:      return 0ull;
        case ExtendMode::At10M:    return (extends_awarded == 0) ? 10000000ull  : 0ull;
        case ExtendMode::At20M:    return (extends_awarded == 0) ? 20000000ull  : 0ull;
        case ExtendMode::At50M:    return (extends_awarded == 0) ? 50000000ull  : 0ull;
        case ExtendMode::At100M:   return (extends_awarded == 0) ? 100000000ull : 0ull;
        case ExtendMode::Every50M: return static_cast<uint64_t>(extends_awarded + 1) * 50000000ull;
    }
    return 0ull;
}

GameplayRuleEvent Ddp2GameplayRulesEngine::tick(hw::PgmMachine& machine,
                                                const Ddp2LiveTelemetry& tel,
                                                const Ddp2RamMap& map,
                                                const GameplayRuleConfig& cfg) {
    GameplayRuleEvent ev{};
    if (!map.calibrated) return ev;

    const auto& ram = machine.main_ram();

    // Sync genuine IGS PGM Operator Menu difficulty SRAM byte (0x803807: 0=Easy, 1=Normal, 2=Hard, 3=Hardest).
    // Applied as soon as the cartridge operator config block is initialized (ram[0x03800] == 0x01)
    // and only written when our desired value changes so manual raw F2 edits are never fought.
    if (map.operator_diff_off != 0u && ram_u8(ram, 0x03800u) == 0x01u) {
        const int desired_op = (cfg.difficulty_mode == DifficultyMode::RecompOverdrive)
                                   ? 1 // Normal ROM baseline when running pure Recomp Overdrive rules
                                   : static_cast<int>(cfg.difficulty);
        if (desired_op != last_applied_op_diff_) {
            if (ram_u8(ram, map.operator_diff_off) != static_cast<uint8_t>(desired_op)) {
                machine.bus_write8(0x800000u + map.operator_diff_off,
                                   static_cast<uint8_t>(desired_op));
            }
            last_applied_op_diff_ = desired_op;
        }
    }

    const bool use_recomp_rules = (cfg.difficulty_mode == DifficultyMode::RecompOverdrive ||
                                   cfg.difficulty_mode == DifficultyMode::Combined);

    // Detect Run End (in_game -> title/game-over) so LocalScoreboard logs the run automatically
    if (prev_in_game_ && !tel.in_game) {
        if (peak_run_score_ > 0) {
            ev.run_finished = true;
            ev.finished_score = peak_run_score_;
            ev.finished_stage = peak_stage_;
            ev.finished_1cc = (!used_continue_ && peak_stage_ >= 6);
            ev.finished_tlb = (peak_stage_ >= 7);
            ev.finished_max_chain = peak_chain_;
        }
        prev_in_game_ = false;
        return ev;
    }

    if (!tel.in_game) {
        prev_in_game_ = false;
        return ev;
    }

    // Detect New Run Start
    const bool new_run = (!prev_in_game_) || (tel.score < prev_score_ && tel.score < 50000ull && tel.stage == 1);
    if (new_run) {
        used_continue_ = false;
        tlb_boost_applied_ = false;
        peak_run_score_ = tel.score;
        peak_stage_ = tel.stage;
        peak_chain_ = tel.chain_hits;
        extends_awarded_ = 0;
        prev_energy_raw_ = map.energy_off ? ram_be32(ram, map.energy_off) : 0u;
        last_ent_hp_.fill(0);
        ent_scaled_.fill(false);

        // Apply Starting Lives (1..5 -> reserve ships 0..4) in ALL difficulty modes
        if (map.lives_off != 0u && tel.score < 50000ull && cfg.starting_lives != 3) {
            const uint8_t target_reserve = static_cast<uint8_t>(std::clamp(cfg.starting_lives - 1, 0, 8));
            machine.bus_write8(0x800000u + map.lives_off, target_reserve);
            if (map.lives_off == 0x15A74u) {
                machine.bus_write8(0x800000u + 0x15A72u, target_reserve);
            }
        }

        // Recomp Overdrive Novice perk: start fresh run at Power LV 2
        if (use_recomp_rules && cfg.difficulty == GameDifficulty::Easy &&
            map.power_off != 0u && tel.score < 50000ull) {
            if (ram_u8(ram, map.power_off) < 1u) {
                machine.bus_write8(0x800000u + map.power_off, 1u);
            }
        }

        // Recomp Overdrive Maniac challenge: start fresh Bomb Style run with 2 stock bombs instead of 3
        if (use_recomp_rules && cfg.difficulty == GameDifficulty::VeryHard &&
            map.bombs_off != 0u && tel.score < 50000ull) {
            if (ram_u8(ram, map.bombs_off) == 3u) {
                machine.bus_write8(0x800000u + map.bombs_off, 2u);
            }
        }
    } else if (tel.score < prev_score_ && tel.stage >= 2) {
        // Score reset mid-stage (Continue used)
        used_continue_ = true;
    }

    prev_in_game_ = true;
    prev_score_ = tel.score;
    if (tel.score > peak_run_score_) peak_run_score_ = tel.score;
    if (tel.stage > peak_stage_) peak_stage_ = tel.stage;
    if (tel.chain_hits > peak_chain_) peak_chain_ = tel.chain_hits;

    // Score-based Bonus Life (Extend) award (works in ALL difficulty modes)
    if (map.lives_off != 0u && cfg.extend_mode != ExtendMode::Off) {
        const uint64_t thresh = next_extend_threshold(cfg.extend_mode, extends_awarded_);
        if (thresh > 0ull && tel.score >= thresh) {
            const uint8_t cur_lives = ram_u8(ram, map.lives_off);
            const uint8_t next_lives = static_cast<uint8_t>(std::min<int>(9, static_cast<int>(cur_lives) + 1));
            machine.bus_write8(0x800000u + map.lives_off, next_lives);
            ++extends_awarded_;
            ev.extend_awarded = true;
            ev.new_lives = static_cast<int>(next_lives) + 1;
        }
    }

    // Recomp Overdrive live entity spawn HP scaling (strictly one-time per entity spawn)
    if (use_recomp_rules && cfg.difficulty != GameDifficulty::Normal &&
        map.entity_table_off != 0u && map.entity_stride >= 0xD0u) {
        const uint32_t max_ents = std::min<uint32_t>(map.entity_count, 16u);
        for (uint32_t i = 0; i < max_ents; ++i) {
            const uint32_t ent_off = map.entity_table_off + i * map.entity_stride;
            if (ent_off + map.entity_hp_field + 4u > 0x20000u) break;
            const uint16_t flags = ram_be16(ram, ent_off);
            const int32_t hp = ram_s32(ram, ent_off + map.entity_hp_field);
            if (flags == 0u || hp <= 0 || hp > 10000000) {
                ent_scaled_[i] = false;
                last_ent_hp_[i] = 0;
                continue;
            }
            // Detect fresh spawn (was inactive, or HP jumped upward on phase/respawn)
            if (!ent_scaled_[i] || hp > last_ent_hp_[i] + 500) {
                int32_t scaled_hp = hp;
                if (cfg.difficulty == GameDifficulty::Easy && hp >= 200) {
                    scaled_hp = std::max<int32_t>(1, (hp * 3) / 4); // -25% HP
                } else if (cfg.difficulty == GameDifficulty::Hard && hp >= 200) {
                    scaled_hp = (hp * 5) / 4; // +25% HP
                } else if (cfg.difficulty == GameDifficulty::VeryHard && hp >= 150) {
                    scaled_hp = (hp * 3) / 2; // +50% HP
                }
                if (scaled_hp != hp) {
                    machine.bus_write32(0x800000u + ent_off + map.entity_hp_field,
                                        static_cast<uint32_t>(scaled_hp));
                }
                ent_scaled_[i] = true;
                last_ent_hp_[i] = scaled_hp;
            } else {
                last_ent_hp_[i] = hp;
            }
        }
    }

    // Recomp Overdrive Energy gauge graze charge tuning (Easy +25%, Hard -15%, Very Hard -30%)
    if (use_recomp_rules && cfg.difficulty != GameDifficulty::Normal &&
        map.energy_off != 0u && map.energy_32bit) {
        const uint32_t cur_e = ram_be32(ram, map.energy_off);
        if (cur_e > prev_energy_raw_ && cur_e < map.energy_max) {
            const uint32_t delta = cur_e - prev_energy_raw_;
            uint32_t adjusted = cur_e;
            if (cfg.difficulty == GameDifficulty::Easy) {
                adjusted = std::min<uint32_t>(map.energy_max, cur_e + (delta / 4u));
            } else if (cfg.difficulty == GameDifficulty::Hard) {
                adjusted = prev_energy_raw_ + (delta * 85u) / 100u;
            } else if (cfg.difficulty == GameDifficulty::VeryHard) {
                adjusted = prev_energy_raw_ + (delta * 70u) / 100u;
            }
            if (adjusted != cur_e) {
                machine.bus_write32(0x800000u + map.energy_off, adjusted);
                prev_energy_raw_ = adjusted;
            } else {
                prev_energy_raw_ = cur_e;
            }
        } else {
            prev_energy_raw_ = cur_e;
        }
    }

    // Instant Stage 7 Hibachi TLB Unlock Assist:
    // When enabled and fighting Stage 6 Boss with score < 400M, grant the 400M TLB qualification
    // score in BCD so clearing Stage 6 guarantees entry to Stage 7 (The Truth / Hibachi).
    if (cfg.unlock_stage7_tlb && !tlb_boost_applied_ &&
        tel.stage == 6 && tel.boss_active && tel.boss_is_stage_boss &&
        tel.score < 400000000ull && map.score_off != 0u && map.score_bcd) {
        machine.bus_write32(0x800000u + map.score_off, 0x40000000u); // 400,000,000 BCD
        tlb_boost_applied_ = true;
        ev.tlb_unlocked_bonus = true;
    }

    return ev;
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
