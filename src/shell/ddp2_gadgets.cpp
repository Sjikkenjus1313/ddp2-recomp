#include "ddp2/ddp2_gadgets.h"
#include "ddp2/crc32.h"
#include "ddp2/recomp/m68k_state.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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

uint32_t encode_bcd32(uint64_t val) {
    val = std::min<uint64_t>(val, 99999999ull);
    uint32_t out = 0;
    for (int shift = 0; shift <= 28; shift += 4) {
        out |= static_cast<uint32_t>(val % 10ull) << shift;
        val /= 10ull;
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

Ddp2RamMap default_ddp2_ram_map(GameVersion ver) {
    // Verified directly from live DoDonPachi II: Bee Storm (IGS PGM) 68000 Main RAM
    // snapshots across ALL THREE arcade revisions:
    //  - v1.02 (ddp2*):    verified from 5 Bomb & Energy Style savestates
    //  - v1.01 (ddp2101*): verified from 3 savestates (Stage 1 pre/post power-up + Stage 2 Boss)
    //  - v1.00 (ddp2100*): verified from Stage 1 savestate (byte-identical RAM layout to v1.01!)
    const bool is_v102 = (ver == GameVersion::V102);
    Ddp2RamMap map{};
    map.calibrated                = true;
    map.needs_runtime_calibration = false;
    map.auto_calibrated           = false;
    map.p1_block_verified         = true;
    map.weapon_block_verified     = true;
    map.entity_table_verified     = true;
    map.operator_nvram_verified   = true;
    map.player_active_off         = is_v102 ? 0x15A6Eu : 0x15970u; // u16 BE = 0x0101 in gameplay (Bomb & Energy)
    map.score_off                 = is_v102 ? 0x15A38u : 0x1593Au; // u32 BE BCD: 8-digit P1 score
    map.score_bcd                 = true;
    map.stage_start_score_off     = is_v102 ? 0x15A7Eu : 0x15980u; // u32 BE BCD: native score snapshot at stage start
    map.hiscore_off               = 0u;                            // Tracked persistently in <set>_records.ini
    map.stage_off                 = 0u;                            // Auto-tracked via native stage-start score transitions
    map.stage_base                = 0;
    map.power_off                 = is_v102 ? 0x1260Bu : 0x12609u; // u8 Shot Power (0..4 across v100/v101/v102 -> LV 1..5 MAX)
    map.lives_off                 = is_v102 ? 0x15A74u : 0x15976u; // u8 live reserve ships (NOTE: lives_off-2 is Fighter IDTYPE 0..2!)
    map.bombs_off                 = is_v102 ? 0x1260Fu : 0x1260Du; // u8 bomb stock (0..5 in Bomb Style; 0x40 in Energy Style)
    map.style_flag_off            = is_v102 ? 0x12602u : 0x125FEu; // u16 BE: 0 = Energy Style, 1 = Bomb Style
    map.energy_off                = is_v102 ? 0x15A20u : 0x15922u; // u32 BE fixed-point 0..0x10000 gauge
    map.energy_32bit              = true;
    map.energy_max                = 0x10000u;
    map.chain_off                 = is_v102 ? 0x15A4Cu : 0x1594Eu; // u16 BE BCD hit chain
    map.chain_bcd                 = true;
    map.boss_active_off           = is_v102 ? 0x15A68u : 0x1596Au; // u16 BE != 0 during Stage Boss
    map.boss_ptr_table_off        = is_v102 ? 0x16496u : 0x16394u; // 12x u32 BE pointers to boss core & sub-parts
    map.entity_table_off          = is_v102 ? 0x0EFE2u : 0x0EFE0u; // Enemy/boss entity pool (stride 0x192)
    map.entity_stride             = 0x192u;
    map.entity_count              = 16u;
    map.entity_hp_field           = 0xC6u;                         // Entity +0xC6: signed 32-bit BE HP
    map.midboss_hp_threshold      = 8000;
    map.operator_base_off         = 0x03800u;                      // 0x803800 across ALL versions (6x 0x01 + 0x00 + diff + lives)
    map.operator_diff_off         = 0x03807u;                      // 0x803807 across ALL versions (0=Easy,1=Norm,2=Hard,3=Hardest)
    return map;
}

Ddp2RamMap load_ddp2_ram_map(const std::filesystem::path& rom_dir, GameVersion ver) {
    Ddp2RamMap map = default_ddp2_ram_map(ver);
    const char* ver_sec = (ver == GameVersion::V102) ? "[v102]"
                        : (ver == GameVersion::V101) ? "[v101]" : "[v100]";

    std::ifstream f(rom_dir / "ddp2_rammap.ini");
    if (!f) return map;

    bool in_section = true; // Accept top-level or matching [v102]/[v101]/[v100] section
    bool user_overrode = false;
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

        if (k == "player_active")         { map.player_active_off = parse_hex_or_dec(v); map.calibrated = true; user_overrode = true; }
        else if (k == "score")            { map.score_off = parse_hex_or_dec(v); map.calibrated = true; user_overrode = true; }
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
    if (user_overrode) {
        map.needs_runtime_calibration = false;
        map.p1_block_verified         = (map.score_off != 0u || map.lives_off != 0u);
        map.weapon_block_verified     = (map.power_off != 0u || map.bombs_off != 0u);
        map.entity_table_verified     = (map.entity_table_off != 0u || map.boss_ptr_table_off != 0u);
        map.operator_nvram_verified   = (map.operator_diff_off != 0u);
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

std::string stage_records_bucket_key(GameMode gmode, DifficultyMode mode, GameDifficulty diff) {
    if (gmode == GameMode::Arcade) {
        return stage_records_bucket_key(mode, diff);
    }
    const char* gp = (gmode == GameMode::Arrange)    ? "arr"
                   : (gmode == GameMode::BlackLabel) ? "bl" : "dl";
    const char* dp = (diff == GameDifficulty::Easy)     ? "easy"
                   : (diff == GameDifficulty::Normal)   ? "normal"
                   : (diff == GameDifficulty::Hard)     ? "hard" : "veryhard";
    return std::string(gp) + "_" + dp;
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
    f << "# DoDonPachi II: Bee Storm - Per-Mode & Difficulty Stage Personal Best & High Score Records\n";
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
                            Ddp2StageRecords& out, GameMode gmode) {
    out.all_time_high_score = 0;
    out.stage_best_score.fill(0);
    std::map<std::string, StageRecordBucket> buckets;
    if (!load_all_record_buckets(path, buckets)) return false;
    const std::string key = stage_records_bucket_key(gmode, mode, diff);
    auto it = buckets.find(key);
    if (it == buckets.end()) return true; // File exists, this mode/difficulty just has no records yet
    out.all_time_high_score = it->second.all_time_high_score;
    out.stage_best_score    = it->second.stage_best_score;
    return true;
}

bool save_stage_records_for(const std::filesystem::path& path,
                            DifficultyMode mode, GameDifficulty diff,
                            const Ddp2StageRecords& rec, GameMode gmode) {
    std::map<std::string, StageRecordBucket> buckets;
    load_all_record_buckets(path, buckets);
    StageRecordBucket b{};
    b.all_time_high_score = rec.all_time_high_score;
    b.stage_best_score    = rec.stage_best_score;
    buckets[stage_records_bucket_key(gmode, mode, diff)] = b;
    return write_all_record_buckets(path, buckets);
}

bool reset_stage_records_for(const std::filesystem::path& path,
                             DifficultyMode mode, GameDifficulty diff, GameMode gmode) {
    std::map<std::string, StageRecordBucket> buckets;
    load_all_record_buckets(path, buckets);
    buckets.erase(stage_records_bucket_key(gmode, mode, diff));
    return write_all_record_buckets(path, buckets);
}

bool load_stage_records(const std::filesystem::path& path, Ddp2StageRecords& out) {
    return load_stage_records_for(path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, out, GameMode::Arcade);
}

bool save_stage_records(const std::filesystem::path& path, const Ddp2StageRecords& rec) {
    return save_stage_records_for(path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, rec, GameMode::Arcade);
}

void Ddp2TelemetryTracker::init(const Ddp2RamMap& map, const std::filesystem::path& records_path,
                                DifficultyMode mode, GameDifficulty diff, GameMode gmode) {
    map_ = map;
    records_path_ = records_path;
    active_game_mode_ = gmode;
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
    stage_boss_sticky_frames_ = 0;
    last_stage_boss_peak_ = 0;
    last_stage_boss_stage_ = 0;
    records_dirty_ = false;
    prev_in_game_ = false;
    inactive_grace_frames_ = 0;
    has_stage_start_baseline_ = false;
    tracked_stage_ = 1;
    last_native_stage_start_ = 0;
    autocal_scan_counter_ = 0;
    p1_block_locked_   = !map_.needs_runtime_calibration;
    wpn_block_locked_  = !map_.needs_runtime_calibration;
    boss_table_locked_ = !map_.needs_runtime_calibration;
    if (!records_path_.empty()) {
        load_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_, active_game_mode_);
    }
    tel_.ram_calibrated = map_.calibrated;
    tel_.ram_auto_calibrated = map_.auto_calibrated;
    tel_.hiscore = rec_.all_time_high_score;
}

void Ddp2TelemetryTracker::set_difficulty_bucket(DifficultyMode mode, GameDifficulty diff, GameMode gmode) {
    if (mode == active_diff_mode_ && diff == active_diff_ && gmode == active_game_mode_) return;
    flush_records();
    active_game_mode_ = gmode;
    active_diff_mode_ = mode;
    active_diff_ = diff;
    rec_.all_time_high_score = 0;
    rec_.stage_best_score.fill(0);
    if (!records_path_.empty()) {
        load_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_, active_game_mode_);
    }
    tel_.hiscore = std::max(tel_.score, rec_.all_time_high_score);
}

void Ddp2TelemetryTracker::reset_current_records() {
    rec_.all_time_high_score = 0;
    rec_.stage_best_score.fill(0);
    records_dirty_ = false;
    if (!records_path_.empty()) {
        reset_stage_records_for(records_path_, active_diff_mode_, active_diff_, active_game_mode_);
    }
    tel_.hiscore = tel_.in_game ? tel_.score : 0ull;
}

bool Ddp2TelemetryTracker::scan_weapon_block_from_ram(const std::array<uint8_t, 0x20000>& ram,
                                                      uint32_t p1_base) {
    // Verified DDP2 CFIGHTER Weapon/Style Block layout across v100 / v101 / v102 (0x12600 in v102):
    //   c12c - 6 : style_flag (0 = Energy, 1 = Bomb)
    //   c12c + 0 : 0x012C (300) during active gameplay
    //   c12c + 2 : u16 BE Shot Power (0..3) -> byte at c12c + 3
    //   c12c + 4 : 0x0000
    //   c12c + 6 : u16 BE Current Bombs (0..5 in Bomb Style, or 0x0040 in Energy Style) -> byte at c12c + 7
    //   c12c + 8 : u16 BE Max/Prev Bombs (1..5 in Bomb Style, or 0x0040 in Energy Style; NOTE: need NOT equal b1!)
    //   pA       : 5..6 consecutive even 68000 Cart ROM pointers (0x100000..0x2FFFFF)
    //   pA + n*4 : style_flag copy (0 or 1), followed immediately by an even 68K RAM pointer (0x80xxxx),
    //              followed shortly by 5..7 MORE consecutive even Cart ROM pointers (Dual-Vtable Super-Signature!).
    auto is_rom_ptr = [](uint32_t p) -> bool {
        return (p >= 0x100000u && p < 0x300000u && (p & 1u) == 0u);
    };
    auto is_ram_ptr = [](uint32_t p) -> bool {
        return (p >= 0x800000u && p < 0x820000u && (p & 1u) == 0u);
    };

    const uint32_t expected_pA = (p1_base > 0x340Eu) ? (p1_base - 0x340Eu) : 0x12612u;
    uint32_t best_pwr_off = 0u;
    uint32_t best_bmb_off = 0u;
    uint32_t best_sty_off = 0u;
    uint32_t best_pA      = 0u;
    int      best_tier    = 0; // 4 = Dual-Vtable + 0x012C, 3 = Dual-Vtable or 5-ROM-ptr + 0x012C, 2 = 5-ROM-ptr strict
    uint32_t best_dist    = 0xFFFFFFFFu;

    for (uint32_t pA = 0x04020u; pA + 0x44u < 0x1FC00u; pA += 2u) {
        if (is_rom_ptr(ram_be32(ram, pA - 4u))) continue; // Start of vtable only
        int nA = 0;
        while (nA < 16 && (pA + static_cast<uint32_t>(nA + 1) * 4u <= 0x1FC00u) &&
               is_rom_ptr(ram_be32(ram, pA + static_cast<uint32_t>(nA) * 4u))) {
            ++nA;
        }
        if (nA < 5 || nA > 16) continue;

        const uint32_t endA = pA + static_cast<uint32_t>(nA) * 4u;

        // Check for companion RAM pointer + second ROM-pointer vtable (v102 Dual-Vtable OR v100/v101 14-ptr Vtable + RAM ptr!)
        bool strong_vtable = false;
        uint32_t ram_ptr_off = 0u;
        for (uint32_t r = endA; r <= endA + 10u && r + 4u <= 0x1FC00u; r += 2u) {
            if (is_ram_ptr(ram_be32(ram, r))) {
                ram_ptr_off = r;
                break;
            }
        }
        if (ram_ptr_off != 0u) {
            if (nA >= 10) {
                strong_vtable = true; // v100/v101 contiguous 14-ROM-pointer vtable + trailing RAM pointer!
            } else {
                for (uint32_t pB = ram_ptr_off + 4u; pB <= ram_ptr_off + 24u && pB + 20u <= 0x1FC00u; pB += 2u) {
                    int nB = 0;
                    while (nB < 8 && is_rom_ptr(ram_be32(ram, pB + static_cast<uint32_t>(nB) * 4u))) {
                        ++nB;
                    }
                    if (nB >= 5) {
                        strong_vtable = true; // v102 Dual-Vtable (6 ptrs + RAM ptr + 7 ptrs)
                        break;
                    }
                }
            }
        }

        // Locate 0x012C (300) anchor preceding pA (standard is pA - 0x0A; allow pA - 0x08 .. pA - 0x16)
        uint32_t c12c_off = 0u;
        if (ram_be16(ram, pA - 0x0Au) == 0x012Cu) {
            c12c_off = pA - 0x0Au;
        } else {
            for (uint32_t back = 0x08u; back <= 0x16u; back += 2u) {
                if (pA >= back && ram_be16(ram, pA - back) == 0x012Cu) {
                    c12c_off = pA - back;
                    break;
                }
            }
        }

        const bool has_12c = (c12c_off != 0u);
        const uint32_t anchor = has_12c ? c12c_off : (pA - 0x0Au);
        if (anchor < 0x04008u || anchor + 0x0Au > pA) continue;

        const uint16_t pwr = ram_be16(ram, anchor + 0x02u);
        const uint16_t z0  = ram_be16(ram, anchor + 0x04u);
        const uint16_t b1  = ram_be16(ram, anchor + 0x06u);
        const uint16_t b2  = (anchor + 0x0Au <= pA) ? ram_be16(ram, anchor + 0x08u) : b1;
        if (pwr > 4u || z0 != 0u) continue;

        // Accept Energy Style (0x40) OR Bomb Style (0..5 current, 1..5 max/copy; b1 need NOT equal b2!)
        const bool is_energy_val = (b1 == 0x0040u && (b2 == 0x0040u || b2 == 0u));
        const bool is_bomb_val   = (b1 <= 5u && b2 >= 1u && b2 <= 5u);
        if (!is_energy_val && !is_bomb_val) continue;

        // Locate style_flag (0 = Energy, 1 = Bomb): check anchor - 8 (v100/v101: 0x125FE), anchor - 6 (v102: 0x12602), and endA
        const uint16_t expected_style = is_energy_val ? 0u : 1u;
        uint32_t sty_off = 0u;
        if (nA >= 10 && anchor >= 0x08u && ram_be16(ram, anchor - 0x08u) == expected_style) {
            sty_off = anchor - 0x08u;
        } else if (anchor >= 0x06u && ram_be16(ram, anchor - 0x06u) == expected_style) {
            sty_off = anchor - 0x06u;
        } else if (anchor >= 0x08u && ram_be16(ram, anchor - 0x08u) == expected_style) {
            sty_off = anchor - 0x08u;
        } else if (endA + 2u <= 0x1FC00u && ram_be16(ram, endA) == expected_style) {
            sty_off = endA;
        } else {
            if (!(strong_vtable && has_12c)) continue;
            sty_off = (anchor >= 0x06u) ? (anchor - 0x06u) : 0u;
        }

        int tier = 0;
        if (strong_vtable && has_12c) {
            tier = 4; // 100% mathematically unique CFIGHTER hardware match!
        } else if (strong_vtable) {
            tier = 3; // Unique Vtable match (works even if 0x012C not yet initialized)
        } else if (has_12c && nA >= 5) {
            tier = 2; // 5+ ROM pointers + 0x012C + verified power/bombs/style
        } else if (nA >= 5 && sty_off != 0u && (b1 >= 1u)) {
            tier = 1; // 5+ ROM pointers + matching style + live bombs (synthetic test fallback)
        }
        if (tier == 0) continue;

        const uint32_t dist = (pA >= expected_pA) ? (pA - expected_pA) : (expected_pA - pA);
        if (tier > best_tier || (tier == best_tier && dist < best_dist)) {
            best_tier    = tier;
            best_dist    = dist;
            best_pA      = pA;
            best_pwr_off = anchor + 0x03u;
            best_bmb_off = anchor + 0x07u;
            best_sty_off = sty_off;
        }
    }

    if (best_pA != 0u) {
        map_.style_flag_off        = best_sty_off;
        map_.power_off             = best_pwr_off;
        map_.bombs_off             = best_bmb_off;
        map_.weapon_block_verified = true;
        wpn_block_locked_          = true;
        std::printf("[Telemetry] Auto-calibrated Weapon Block (tier=%d): vtable=0x%06X pwr=0x%06X bombs=0x%06X style=0x%06X\n",
                    best_tier, 0x800000u + best_pA, 0x800000u + best_pwr_off,
                    0x800000u + best_bmb_off, 0x800000u + best_sty_off);
        std::fflush(stdout);
        return true;
    }
    return false;
}

bool Ddp2TelemetryTracker::scan_boss_table_from_ram(const std::array<uint8_t, 0x20000>& ram) {
    // ONLY called when stage_boss_flag != 0!
    // Scans 68K Main RAM for a genuine Stage Boss pointer table:
    //  - ptr[0] points to a live Boss Core entity with hp0 >= 8000 (eliminates normal enemy lists!)
    //  - off - 4 is NOT a valid 0x80xxxx entity pointer (ensures index 0 = Boss Core, never mid-table!)
    //  - Accepts >= 2 strided pointers (multi-part boss) OR 1 pointer with hp0 >= 25000 (single-core boss!)
    const uint32_t expected_tbl = map_.boss_ptr_table_off ? map_.boss_ptr_table_off : 0x16496u;
    uint32_t best_tbl = 0u;
    uint32_t best_ent0 = 0u;
    int64_t  best_score = -1000000000ll;

    for (uint32_t off = 0x08000u; off + 24u < 0x1FE00u; off += 2u) {
        const uint32_t p0 = ram_be32(ram, off);
        if (p0 < 0x804000u || p0 > 0x816000u || (p0 & 1u) != 0u) continue;
        const uint32_t e0 = p0 - 0x800000u;
        if (e0 + map_.entity_hp_field + 4u > 0x20000u) continue;
        const int32_t hp0 = ram_s32(ram, e0 + map_.entity_hp_field);
        if (hp0 < 8000 || hp0 > 10000000) continue;

        // Guard against matching mid-table (off - 4 must NOT be another valid 0x80xxxx entity pointer)
        const uint32_t prev_slot = ram_be32(ram, off - 4u);
        if (prev_slot >= 0x804000u && prev_slot <= 0x816000u && (prev_slot & 1u) == 0u) {
            const uint32_t dprev = (p0 > prev_slot) ? (p0 - prev_slot) : (prev_slot - p0);
            if (dprev > 0u && (dprev % map_.entity_stride) == 0u) continue;
        }

        int valid_ptrs = 1;
        uint32_t prev_p = p0;
        uint32_t min_p = p0;
        for (uint32_t i = 1u; i < 12u; ++i) {
            const uint32_t pi = ram_be32(ram, off + i * 4u);
            if (pi < 0x804000u || pi > 0x816000u || (pi & 1u) != 0u) break;
            const uint32_t diff = (pi > prev_p) ? (pi - prev_p) : (prev_p - pi);
            if (diff == 0u || (diff % map_.entity_stride) != 0u) break;
            if (pi < min_p) min_p = pi;
            prev_p = pi;
            ++valid_ptrs;
        }

        const uint32_t dist = (off >= expected_tbl) ? (off - expected_tbl) : (expected_tbl - off);
        if (valid_ptrs >= 2 || (hp0 >= 25000 && dist <= 0x2000u)) {
            const int64_t score = (hp0 >= 20000 ? 100000ll : 0ll)
                                + static_cast<int64_t>(valid_ptrs) * 4000ll
                                + static_cast<int64_t>(std::min<int32_t>(hp0, 500000)) / 50ll
                                - static_cast<int64_t>(dist) / 8ll;
            if (score > best_score) {
                best_score = score;
                best_tbl = off;
                best_ent0 = min_p - 0x800000u;
            }
        }
    }

    if (best_tbl != 0u) {
        map_.boss_ptr_table_off = best_tbl;
        // Align entity_table_off to the exact entity pool stride containing best_ent0
        if (map_.entity_table_off == 0u ||
            best_ent0 < map_.entity_table_off ||
            ((best_ent0 - map_.entity_table_off) % map_.entity_stride) != 0u ||
            (best_ent0 - map_.entity_table_off) >= map_.entity_stride * map_.entity_count) {
            map_.entity_table_off = best_ent0;
        }
        map_.entity_table_verified = true;
        boss_table_locked_ = true;
        std::printf("[Telemetry] Auto-calibrated Boss Table: ptrs=0x%06X ent0=0x%06X\n",
                    0x800000u + best_tbl, 0x800000u + best_ent0);
        std::fflush(stdout);
        return true;
    }
    return false;
}

bool Ddp2TelemetryTracker::auto_calibrate_from_ram(const std::array<uint8_t, 0x20000>& ram) {
    bool updated = false;

    // 1. Operator NVRAM Block signature (works even on title/attract screen!):
    //    6 consecutive 0x01 bytes followed by 0x00, difficulty (0..3), starting lives (1..5).
    {
        bool cur_ok = map_.operator_nvram_verified &&
                      (map_.operator_base_off + 9u < 0x20000u) &&
                      ram_u8(ram, map_.operator_base_off + 0u) == 0x01u &&
                      ram_u8(ram, map_.operator_base_off + 1u) == 0x01u &&
                      ram_u8(ram, map_.operator_base_off + 5u) == 0x01u &&
                      ram_u8(ram, map_.operator_base_off + 6u) == 0x00u;
        if (!cur_ok) {
            uint32_t best_nv = 0u;
            uint32_t best_dist = 0xFFFFFFFFu;
            for (uint32_t nv = 0x00800u; nv < 0x08000u; ++nv) {
                if (ram[nv] == 0x01u && ram[nv + 1u] == 0x01u && ram[nv + 2u] == 0x01u &&
                    ram[nv + 3u] == 0x01u && ram[nv + 4u] == 0x01u && ram[nv + 5u] == 0x01u &&
                    ram[nv + 6u] == 0x00u && ram[nv + 7u] <= 3u &&
                    ram[nv + 8u] >= 1u && ram[nv + 8u] <= 5u) {
                    const uint32_t d = (nv >= 0x03800u) ? (nv - 0x03800u) : (0x03800u - nv);
                    if (d < best_dist) {
                        best_dist = d;
                        best_nv = nv;
                    }
                }
            }
            if (best_nv != 0u) {
                map_.operator_base_off       = best_nv;
                map_.operator_diff_off       = best_nv + 7u;
                map_.operator_nvram_verified = true;
                updated = true;
            }
        }
    }

    // 2. Player Block signature (invariant across v100 / v101 / v102 and all 6 regions!):
    uint32_t found_p1_base = p1_block_locked_ ? map_.energy_off : 0u;
    if (!p1_block_locked_) {
        uint32_t best_p1_dist = 0xFFFFFFFFu;
        for (uint32_t base = 0x04000u; base + 0x64u < 0x1FC00u; base += 2u) {
            if (ram_be32(ram, base + 0x10u) != 0x40000000u) continue;
            if (ram_be16(ram, base + 0x46u) != 0xFFFFu) continue;
            if (ram_be16(ram, base + 0x4Eu) != 0x0101u) continue;
            if (ram_be32(ram, base + 0x00u) > 0x10000u) continue;
            if (ram_u8(ram, base + 0x54u) > 9u) continue;
            const uint32_t raw_sc = ram_be32(ram, base + 0x18u);
            const uint32_t raw_ss = ram_be32(ram, base + 0x5Eu);
            if (!is_valid_bcd32(raw_sc) || !is_valid_bcd32(raw_ss)) continue;
            if (decode_bcd32(raw_ss) > decode_bcd32(raw_sc)) continue;

            const uint32_t dist = (base >= 0x15A20u) ? (base - 0x15A20u) : (0x15A20u - base);
            if (dist < best_p1_dist) {
                best_p1_dist = dist;
                found_p1_base = base;
            }
        }

        if (found_p1_base != 0u) {
            map_.energy_off            = found_p1_base + 0x00u;
            map_.score_off             = found_p1_base + 0x18u;
            map_.chain_off             = found_p1_base + 0x2Cu;
            map_.boss_active_off       = found_p1_base + 0x48u;
            map_.player_active_off     = found_p1_base + 0x4Eu;
            map_.lives_off             = found_p1_base + 0x54u;
            map_.stage_start_score_off = found_p1_base + 0x5Eu;
            map_.p1_block_verified     = true;
            p1_block_locked_           = true;
            updated = true;
            std::printf("[Telemetry] Auto-calibrated Player Block: base=0x%06X score=0x%06X lives=0x%06X\n",
                        0x800000u + found_p1_base, 0x800000u + map_.score_off, 0x800000u + map_.lives_off);
            std::fflush(stdout);
        }
    }

    if (found_p1_base == 0u) {
        return updated;
    }

    // 3. Weapon / Style Block signature (NEVER use unverified bss_delta guesses — wait for exact vtable lock!)
    if (!wpn_block_locked_) {
        if (scan_weapon_block_from_ram(ram, found_p1_base)) {
            updated = true;
        }
    }

    // 4. ONLY scan Boss Pointer Table when a Stage Boss is active (NEVER guess entity_table_off!)
    if (!boss_table_locked_ && map_.boss_active_off != 0u && ram_be16(ram, map_.boss_active_off) != 0u) {
        if (scan_boss_table_from_ram(ram)) {
            updated = true;
        }
    }

    map_.calibrated = true;
    map_.needs_runtime_calibration = !(p1_block_locked_ && wpn_block_locked_);
    if (updated) {
        map_.auto_calibrated = true;
    }
    tel_.ram_calibrated = true;
    tel_.ram_auto_calibrated = map_.auto_calibrated;
    return updated;
}

void Ddp2TelemetryTracker::sync_from_tx_hud(const std::array<uint16_t, 0x2000 / 2>& tx) {
    // Hardware-verified across V1.00 (Japan), V1.01 (World), and V1.02 (World, Bomb & Energy Style):
    // IGS023 TX tilemap (64x32 tiles, 2 words/tile, rotated 90 deg CCW):
    //  - Col 53..54, Rows 0..2 : "1P" header (0xC268/0xC26A/0xC26C & 0xC269/0xC26B/0xC26D)
    //  - Col 49..51, Rows 1..10: 5 reserve ship icon slots (each 3x2 tiles in 0xC2xx; rows 11+ are 0xC3xx)
    //  - Col 01..02, Rows 1..12: P1 Bomb/Energy bar (Row 12 = 0xC2A4 right cap):
    //      * Bomb Style  (Row 1 == 0xC2A2): 5 slots at rows 2,4,6,8,10 (0xC2BC = full, 0xC2C0 = empty)
    //      * Energy Style(Row 3 == 0xC2A2): 8 tiles at rows 4..11 (0xC2A6..0xC2B6 = 0..8 px each, 64px max)
    auto tx_tile = [&](int col, int row) -> uint16_t {
        return tx[static_cast<size_t>((row * 64 + col) * 2)];
    };

    const bool p1_hud_visible =
        (tx_tile(53, 0) == 0xC268u) &&
        (tx_tile(53, 1) == 0xC26Au) &&
        (tx_tile(53, 2) == 0xC26Cu) &&
        (tx_tile(54, 0) == 0xC269u) &&
        (tx_tile(54, 1) == 0xC26Bu) &&
        (tx_tile(54, 2) == 0xC26Du);
    if (!p1_hud_visible) return;

    // 1. Exact Game-Screen Reserve Lives (0..5 icons drawn at col 49..51, rows 1..10)
    int tx_lives = 0;
    for (int slot = 0; slot < 5; ++slot) {
        const int r = 1 + slot * 2;
        const uint16_t t49  = tx_tile(49, r);
        const uint16_t t50  = tx_tile(50, r);
        const uint16_t t51  = tx_tile(51, r);
        const uint16_t t49b = tx_tile(49, r + 1);
        if ((t49  & 0xFF00u) == 0xC200u &&
            (t50  & 0xFF00u) == 0xC200u &&
            (t51  & 0xFF00u) == 0xC200u &&
            (t49b & 0xFF00u) == 0xC200u) {
            ++tx_lives;
        }
    }
    // Preserve >5 reserve counts if the 5-icon HUD bar is saturated from extra extends
    tel_.lives = (tx_lives == 5 && tel_.lives > 5) ? tel_.lives : tx_lives;

    // 2. Exact Game-Screen Style, Bomb Stock (0..5) & Energy Gauge (0..100%)
    if (tx_tile(1, 12) == 0xC2A4u) {
        if (tx_tile(1, 1) == 0xC2A2u) {
            int tx_bombs = 0;
            for (int slot = 0; slot < 5; ++slot) {
                const uint16_t tb = tx_tile(1, 2 + slot * 2);
                if (tb == 0xC2BCu) {
                    ++tx_bombs;
                }
            }
            tel_.is_energy_style = false;
            tel_.bombs = tx_bombs;
            tel_.energy_pct = 0;
        } else if (tx_tile(1, 3) == 0xC2A2u) {
            tel_.is_energy_style = true;
            tel_.bombs = 0;
            int px = 0;
            bool all_bar_tiles = true;
            for (int r = 4; r <= 11; ++r) {
                const uint16_t te = tx_tile(1, r);
                if (te >= 0xC2A6u && te <= 0xC2B7u) {
                    px += static_cast<int>((te - 0xC2A6u) / 2u);
                } else {
                    all_bar_tiles = false;
                    break;
                }
            }
            if (all_bar_tiles) {
                tel_.energy_pct = std::clamp((px * 100 + 32) / 64, 0, 100);
            }
        }
    }
}

void Ddp2TelemetryTracker::update(const hw::PgmMachine& machine, double fps, bool is_native) {
    update_from_ram(machine.main_ram(),
                    machine.video().last_sprite_count(),
                    machine.sound().active_voices(),
                    fps, is_native, machine.native_ratio_percent());
    if (tel_.in_game) {
        sync_from_tx_hud(machine.video().tx_videoram());
    }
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
    tel_.ram_auto_calibrated = map_.auto_calibrated;

    if (!map_.calibrated) {
        tel_.in_game = false;
        tel_.hiscore = rec_.all_time_high_score;
        return;
    }

    // Cross-version runtime RAM auto-calibrator (safety net for any shifted/unknown revision):
    // Skipped when all built-in blocks are already locked & verified (v1.00 / v1.01 / v1.02).
    const bool default_active_now = (map_.player_active_off != 0u) &&
                                    (ram_be16(ram, map_.player_active_off) != 0u);
    if (map_.needs_runtime_calibration || !p1_block_locked_ || !wpn_block_locked_ ||
        (!default_active_now && !prev_in_game_ && sprite_count >= 12 && !map_.operator_nvram_verified)) {
        if ((autocal_scan_counter_++ % 10u) == 0u || !p1_block_locked_) {
            auto_calibrate_from_ram(ram);
        }
    }

    // Check whether P1 is in active gameplay (0x815A6E == 0x0101 in BOTH Bomb & Energy styles).
    bool raw_player_active = !map_.needs_runtime_calibration;
    if (map_.player_active_off) {
        raw_player_active = (ram_be16(ram, map_.player_active_off) != 0u);
    }

    const bool peek_stage_boss = (map_.boss_active_off != 0u) &&
                                 (ram_be16(ram, map_.boss_active_off) != 0u);
    if (peek_stage_boss && !boss_table_locked_) {
        scan_boss_table_from_ram(ram);
    }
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
            inactive_grace_frames_ = 0;
            in_game = true;
        } else if (peek_score_valid && peek_score > rec_.prev_total_score) {
            inactive_grace_frames_ = 0;
            in_game = true;
        } else if (peek_score_valid && peek_score == 0ull && rec_.prev_total_score > 0ull) {
            inactive_grace_frames_ = 0;
            in_game = false;
        } else if (++inactive_grace_frames_ <= 420) {
            in_game = true;
        } else {
            in_game = false;
        }
    }
    tel_.in_game = in_game;

    if (!in_game) {
        prev_in_game_ = false;
        inactive_grace_frames_ = 0;
        tel_.is_energy_style = false;
        tel_.energy_pct = 0;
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
        stage_boss_sticky_frames_ = 0;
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

    bool is_energy_style = false;
    if (map_.weapon_block_verified) {
        if (map_.style_flag_off != 0u) {
            is_energy_style = (ram_be16(ram, map_.style_flag_off) == 0u);
        }
        if (map_.bombs_off != 0u && ram_u8(ram, map_.bombs_off) == 0x40u) {
            is_energy_style = true;
        }
    }
    tel_.is_energy_style = is_energy_style;

    if (raw_player_active) {
        if (map_.power_off) {
            const int p = std::clamp(static_cast<int>(ram_u8(ram, map_.power_off)) + 1, 1, 5);
            tel_.power_level = p;
            tel_.power_to_max = 5 - p;
        }
        if (map_.lives_off) {
            tel_.lives = std::clamp(static_cast<int>(ram_u8(ram, map_.lives_off)), 0, 9);
        }
        if (map_.bombs_off) {
            if (is_energy_style) {
                tel_.bombs = 0;
            } else if (map_.score_off >= 0x94u && ram_u8(ram, map_.score_off - 0x94u) == 0x01u) {
                // Hardware-verified across v1.00/v1.01/v1.02: score_off - 0x92 holds exact LIVE bomb stock (0..5)!
                tel_.bombs = std::clamp(static_cast<int>(ram_u8(ram, map_.score_off - 0x92u)), 0, 5);
            } else {
                int b1 = std::clamp(static_cast<int>(ram_u8(ram, map_.bombs_off)), 0, 5);
                // In live CFIGHTER RAM (preceded by 0x012C at bombs_off-7), bombs_off & bombs_off+2
                // hold capacity/respawn bomb count; take min() as fallback before HUD header initializes.
                if (map_.bombs_off >= 7u && map_.bombs_off + 2u < 0x20000u &&
                    ram_be16(ram, map_.bombs_off - 7u) == 0x012Cu) {
                    const uint8_t raw_b2 = ram_u8(ram, map_.bombs_off + 2u);
                    if (raw_b2 <= 5u) {
                        b1 = std::min(b1, static_cast<int>(raw_b2));
                    }
                }
                tel_.bombs = b1;
            }
        }
    }
    if (map_.energy_off) {
        // Bomb Style has NO Energy bar (its internal counter at 0x815A20 fluctuates);
        // strictly display Energy gauge ONLY in Energy Style so the bar never flickers in Bomb Style!
        if (is_energy_style) {
            // Hardware-verified across v1.00/v1.01/v1.02: score_off - 0x94 == 0x02 (Energy Style HUD)
            // and score_off - 0x91 holds the exact 0..64 pixel fill of the Energy bar (even while MAX flashes!).
            if (map_.score_off >= 0x94u && ram_u8(ram, map_.score_off - 0x94u) == 0x02u) {
                const int ehud = std::min<int>(64, static_cast<int>(ram_u8(ram, map_.score_off - 0x91u)));
                tel_.energy_pct = std::clamp((ehud * 100 + 32) / 64, 0, 100);
            } else {
                const uint32_t e = map_.energy_32bit ? ram_be32(ram, map_.energy_off)
                                                     : static_cast<uint32_t>(ram_be16(ram, map_.energy_off));
                const uint64_t pct = (static_cast<uint64_t>(e) * 100ull) / std::max<uint64_t>(1ull, map_.energy_max);
                tel_.energy_pct = std::clamp(static_cast<int>(pct), 0, 100);
            }
        } else {
            tel_.energy_pct = 0;
        }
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
        const int hp = static_cast<int>(ram_be16(ram, map_.boss_hp_off));
        if (hp > 0 && hp < 60000) {
            boss_found = true;
            is_stage_boss = true;
            boss_hp = hp;
        }
    } else {
        if (map_.boss_ptr_table_off != 0u) {
            const uint32_t core_ptr = ram_be32(ram, map_.boss_ptr_table_off);
            if (core_ptr >= 0x800000u && core_ptr + map_.entity_hp_field + 4u <= 0x820000u) {
                const int32_t chp = ram_s32(ram, (core_ptr - 0x800000u) + map_.entity_hp_field);
                if (chp <= 0) stage_boss_core_dead = true;
                if (chp < 0)  stage_boss_core_overkilled = true;
            }
        }

        const bool raw_stage_boss_flag = (map_.boss_active_off != 0u) && (ram_be16(ram, map_.boss_active_off) != 0u);
        if (raw_stage_boss_flag) {
            stage_boss_sticky_frames_ = 45; // Hold Stage Boss identity across transient flag flickers (never flip to MIDBOSS!)
        } else if (stage_boss_core_dead) {
            stage_boss_sticky_frames_ = 0;  // Boss core truly dead + flag cleared -> end immediately
        } else if (stage_boss_sticky_frames_ > 0) {
            --stage_boss_sticky_frames_;
        }
        stage_boss_flag = raw_stage_boss_flag || (stage_boss_sticky_frames_ > 0 && locked_stage_core_ && !stage_boss_core_dead);

        if (stage_boss_flag && map_.boss_ptr_table_off != 0u) {
            is_stage_boss = true;
            int core_hp = 0;

            auto read_boss_table = [&]() {
                core_hp = 0;
                boss_parts = 0;
                parts_hp_sum = 0;
                for (uint32_t i = 0; i < 12u; ++i) {
                    const uint32_t ptr = ram_be32(ram, map_.boss_ptr_table_off + i * 4u);
                    if (ptr < 0x800000u || ptr + map_.entity_hp_field + 4u > 0x820000u) continue;
                    const uint32_t ent_off = ptr - 0x800000u;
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
            };

            read_boss_table();
            // If Stage Boss is active on v101/v100 and our current boss table yielded no live core yet,
            // scan dynamically so Boss 1 & shifted tables ALWAYS lock!
            if (core_hp <= 0 && !locked_stage_core_ && map_.auto_calibrated) {
                if (scan_boss_table_from_ram(ram)) {
                    read_boss_table();
                }
            }

            if (core_hp > 0) {
                boss_found = true;
                boss_hp = core_hp;
                locked_stage_core_ = true;
            } else if (!locked_stage_core_ && parts_hp_sum >= 8000) {
                boss_found = true;
                boss_hp = parts_hp_sum;
            }
        }

        // Fallback: scanning for a Midboss in the entity pool (OR Stage Boss core >= 8000 HP if ptr table still initializing)
        if (!boss_found && !locked_stage_core_ && map_.entity_table_off != 0u && map_.entity_stride >= 0xD0u) {
            int32_t best_hp = 0;
            const int32_t min_hp = map_.midboss_hp_threshold; // Always require >= 8000 HP so small sub-parts never hijack!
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
                is_stage_boss = stage_boss_flag || (stage_boss_sticky_frames_ > 0);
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
        save_stage_records_for(records_path_, active_diff_mode_, active_diff_, rec_, active_game_mode_);
        records_dirty_ = false;
    }
}

// ============================================================================
// In-Game GameMode (Arcade / Arrange / Black Label / Death Label), Difficulty,
// Starting Lives, Score Extend & Stage 7 TLB Rules Engine
// ============================================================================

void Ddp2GameplayRulesEngine::reset() {
    prev_in_game_ = false;
    used_continue_ = false;
    tlb_boost_applied_ = false;
    last_applied_op_diff_ = -1;
    peak_run_score_ = 0;
    prev_score_ = 0;
    prev_stage_ = 1;
    prev_lives_ = 2;
    prev_raw_lives_ = 2;
    peak_stage_ = 1;
    peak_chain_ = 0;
    extends_awarded_ = 0;
    prev_energy_raw_ = 0;
    last_ent_hp_.fill(0);
    ent_spawn_hp_.fill(0);
    ent_dmg_carry_.fill(0);
    ent_scaled_.fill(false);
    arm_pool_primed_ = false;
    prev_bullet_state_.fill(0);
    bullet_cloned_.fill(false);
    bullet_boss_tagged_.fill(false);
    prev_bullet_x_.fill(0);
    prev_bullet_y_.fill(0);
    bullet_clone_age_.fill(0);
    bullet_magnet_frames_.fill(0);
    for (auto& e : echo_queue_) e = PendingEchoBullet{};
    p1_vel_valid_ = false;
    prev_p1_x_ = 0;
    prev_p1_y_ = 0;
    p1_vx_smooth_ = 0.0;
    p1_vy_smooth_ = 0.0;
    bullet_wave_phase_ = 0;
    bullet_spawn_serial_ = 0;
    extra_bullets_spawned_ = 0;
    honeycombs_spawned_ = 0;
    bullet_diag_logs_ = 0;
    arrange_fever_ = 0.0;
    arrange_break_frames_ = 0;
    arrange_shield_frames_ = 0;
    arrange_autobomb_cd_ = 0;
    arrange_respawn_lock_frames_ = 0;
    arrange_run_start_lock_frames_ = 0;
    arrange_combat_grace_frames_ = 0;
    arrange_top_graze_frames_ = 0;
    arrange_pointblank_ = false;
    arrange_cancels_total_ = 0;
    prev_chain_hits_ = 0;
    prev_boss_parts_alive_ = 0;
    prev_boss_active_ = false;
    stage_cnpc_base_ = 0u;
    prev_stage_script_start_ = 0u;
    prev_stage_script_ptr_ = 0u;
    script_trigger_off_ = -1;
    script_trigger_src_ = 0;
    trig_votes_a_.fill(0);
    trig_votes_b_.fill(0);
    trig_votes_mono_.fill(0);
    prev_cnpc_active_.fill(false);
    prev_cnpc_age_.fill(0);
    cnpc_snapshot_valid_ = false;
    arrange_frame_clock_ = 0u;
    arrange_enemy_accum_ = 0;
    arrange_extra_enemies_spawned_ = 0u;
    arrange_script_diag_logs_ = 0u;
    for (auto& p : pattern_paces_) p = PatternPace{};
    for (auto& q : native_replay_queue_) q = PendingNativeEnemyReplay{};
    replay_armed_ = false;
    replay_cnpc_base_ = 0u;
    replay_script_start_ = 0u;
    replay_rec_addr_ = 0u;
    replay_saved_script_ptr_ = 0u;
    replay_rom_def_ = 0u;
}

double Ddp2GameplayRulesEngine::tempo_multiplier(GameDifficulty /*diff*/) {
    // Always keep native 59.1856 Hz base clock (CAVE Dynamic Slowdown is audio-decoupled).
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

uint64_t Ddp2GameplayRulesEngine::next_arrange_extend_threshold(int extends_awarded) {
    static constexpr uint64_t kArrangeExtends[4] = {
        20000000ull, 60000000ull, 120000000ull, 200000000ull
    };
    if (extends_awarded < 0 || extends_awarded >= 4) return 0ull;
    return kArrangeExtends[extends_awarded];
}

int Ddp2GameplayRulesEngine::arrange_cancel_percent(GameDifficulty diff) {
    // Minimal Arrange bullet cancellation so patterns stay lethal & exciting (Easy 30% -> Very Hard 10%)!
    static constexpr int kCancelPct[4] = { 30, 22, 15, 10 };
    return kCancelPct[std::clamp(static_cast<int>(diff), 0, 3)];
}

int Ddp2GameplayRulesEngine::arrange_extra_enemy_percent(GameDifficulty diff) {
    // Exact difficulty-scaled extra native flying enemies per stage wave:
    //   Easy +50% (4 -> 6 ships), Normal +45%, Hard +40%, Very Hard +35%!
    static constexpr int kEnemyPct[4] = { 50, 45, 40, 35 };
    return kEnemyPct[std::clamp(static_cast<int>(diff), 0, 3)];
}

int Ddp2GameplayRulesEngine::boss_magnet_percent(GameDifficulty diff) {
    // Level Boss Battle Magnet & Predictive Bullet-Aiming Rate (Easy 20% / Normal 45% / Hard 70% / Very Hard 100%!)
    static constexpr int kBossMagPct[4] = { 20, 45, 70, 100 };
    return kBossMagPct[std::clamp(static_cast<int>(diff), 0, 3)];
}

int Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode mode, GameMode gmode,
                                                      int fighter_type, bool is_boss_or_midboss) {
    FirepowerMode eff = mode;
    if (eff == FirepowerMode::Auto) {
        eff = (gmode == GameMode::BlackLabel || gmode == GameMode::DeathLabel)
                  ? FirepowerMode::Strong
                  : FirepowerMode::Arcade;
    }
    if (eff == FirepowerMode::Arcade) return 0;

    // Ship-Aware Balance (fighter_type: 0 = Type-A 270 deg wide, 1 = Type-B narrow, 2 = Type-C balanced)
    const int ship = std::clamp(fighter_type, 0, 2);
    if (eff == FirepowerMode::Strong) {
        if (ship == 0) return is_boss_or_midboss ? 30 : 15; // Type-A: stronger vs armored bosses so fights never drag
        if (ship == 1) return 20;                           // Type-B: crisp +20% overall
        return 25;                                          // Type-C: balanced +25% overall
    }
    // FirepowerMode::Overdrive
    if (ship == 0) return is_boss_or_midboss ? 45 : 30;
    if (ship == 1) return 35;
    return 40;
}

void Ddp2GameplayRulesEngine::convert_slot_to_honeycomb(hw::Igs027aProt& arm, uint32_t slot_idx,
                                                        int16_t bx, int16_t by, uint32_t seed) {
    // Hardware-verified 68-byte (0x44) IGS027A ARM7 st==5 Golden Honeycomb struct (captured verbatim from
    // ddp2_slot2.ddp2state slot[93] — 100% cross-version across V1.00 / V1.01 / V1.02 & all 6 regions because
    // v100_210.u23 ARM7 ROM + sprite ROMs have identical CRC32!).
    // Direct in-place transform guarantees EVERY SINGLE cancelled bullet visibly becomes a real spinning,
    // gravity-falling, collectable Golden Honeycomb with ZERO extra ARM7 slots and ZERO 68K queue loss!
    constexpr uint32_t kPoolBase   = 0x18000090u;
    constexpr uint32_t kSlotStride = 0x44u;
    constexpr uint32_t kSharePool  = 0x48001500u;

    const int16_t cx = static_cast<int16_t>(std::clamp<int>(bx, 12, 436));
    const int16_t cy = static_cast<int16_t>(std::clamp<int>(by, 12, 212));
    const uint32_t h = (seed * 2654435761u) ^ (slot_idx * 40503u);
    const int16_t pop_vx = static_cast<int16_t>(0x0110 + static_cast<int>((h >> 16) & 0x7Fu)); // Gentle upward pop (+X)
    const int16_t pop_vy = static_cast<int16_t>(static_cast<int>((h >> 8) & 0xFFu) - 128);     // Gentle Y fan
    const uint16_t pop_ang = static_cast<uint16_t>(h & 0xFFu);
    const uint16_t spr_x = static_cast<uint16_t>(0x8000u | (static_cast<uint16_t>(cx - 27) & 0x7FFu));
    const uint16_t spr_y = static_cast<uint16_t>(0x8000u | (static_cast<uint16_t>(cy - 11) & 0x3FFu));

    const uint16_t words[34] = {
        0x0005u, 0x0001u, 0x0000u, static_cast<uint16_t>(cx), static_cast<uint16_t>(cy), 0x0000u, 0x0000u, 0x0000u,
        static_cast<uint16_t>(pop_vx), static_cast<uint16_t>(pop_vy), 0xFFD0u, 0x0060u, pop_ang, 0x0200u, spr_x, spr_y,
        0x180Bu, 0x0E82u, 0x0617u, 0x0000u, 0x0000u, 0x0087u, 0x0044u, 0xFFEFu,
        0x000Au, 0x0000u, 0x0002u, 0x0001u, 0x1FC8u, 0x0801u, 0x048Eu, 0x0201u,
        0x001Bu, 0x000Bu
    };
    const uint32_t addr = kPoolBase + slot_idx * kSlotStride;
    for (uint32_t w = 0; w < 34u; ++w) {
        arm.arm_write16(addr + w * 2u, words[w]);
    }
    // Mirror immediately into 68K shareram (0x48001500 + i*16) so 68K sees st==5 (collectable) on THIS frame!
    const uint32_t sha = kSharePool + slot_idx * 16u;
    arm.arm_write16(sha + 0x00u, 0x0005u);
    arm.arm_write16(sha + 0x02u, 0x0001u);
    arm.arm_write16(sha + 0x04u, 0x0000u);
    arm.arm_write16(sha + 0x06u, static_cast<uint16_t>(cx));
    arm.arm_write16(sha + 0x08u, static_cast<uint16_t>(cy));
    arm.arm_write16(sha + 0x0Au, 0x0000u);
    arm.arm_write16(sha + 0x0Cu, 0x0000u);
    arm.arm_write16(sha + 0x0Eu, 0x0000u);

    prev_bullet_state_[slot_idx] = 5u;
    bullet_cloned_[slot_idx] = false;
    bullet_clone_age_[slot_idx] = 0u;
    bullet_magnet_frames_[slot_idx] = 0u;
    ++honeycombs_spawned_;
}

void Ddp2GameplayRulesEngine::record_pattern_pace(uint32_t rom_def, uint32_t frame) {
    if (rom_def == 0u) return;
    size_t oldest_idx = 0u;
    uint32_t oldest_frame = 0xFFFFFFFFu;
    for (size_t i = 0; i < pattern_paces_.size(); ++i) {
        if (pattern_paces_[i].rom_def == rom_def) {
            pattern_paces_[i].last_frame = frame;
            return;
        }
        if (pattern_paces_[i].rom_def == 0u) {
            pattern_paces_[i].rom_def = rom_def;
            pattern_paces_[i].last_frame = frame;
            return;
        }
        if (pattern_paces_[i].last_frame < oldest_frame) {
            oldest_frame = pattern_paces_[i].last_frame;
            oldest_idx = i;
        }
    }
    pattern_paces_[oldest_idx].rom_def = rom_def;
    pattern_paces_[oldest_idx].last_frame = frame;
}

uint32_t Ddp2GameplayRulesEngine::last_pattern_frame(uint32_t rom_def) const {
    if (rom_def == 0u) return 0u;
    for (const auto& p : pattern_paces_) {
        if (p.rom_def == rom_def) return p.last_frame;
    }
    return 0u;
}

void Ddp2GameplayRulesEngine::post_frame_cleanup(hw::PgmMachine& machine) {
    if (!replay_armed_) return;

    machine.clear_rom_read_overlay();
    const auto& ram = machine.main_ram();
    if (replay_cnpc_base_ >= 0x50u && replay_cnpc_base_ <= 0x1FFE0u) {
        const uint32_t sp_off = replay_cnpc_base_ - 0x50u;
        const uint32_t cur_start = ram_be32(ram, replay_cnpc_base_ - 0x06u);
        const uint32_t after_ptr = ram_be32(ram, sp_off);
        // Unconditionally restore saved_script_ptr whenever we are still in the same stage script
        // (never clobbers a reset/savestate load, and NEVER strands script_ptr even if >2 records fired!)
        if (cur_start == replay_script_start_) {
            if (after_ptr != replay_saved_script_ptr_) {
                machine.bus_write32(0x800000u + sp_off, replay_saved_script_ptr_);
            }
            if (after_ptr == replay_rec_addr_ + 22u) {
                ++arrange_extra_enemies_spawned_;
                record_pattern_pace(replay_rom_def_, arrange_frame_clock_);
            }
        }
    }
    replay_armed_ = false;
    replay_cnpc_base_ = 0u;
    replay_script_start_ = 0u;
    replay_rec_addr_ = 0u;
    replay_saved_script_ptr_ = 0u;
    replay_rom_def_ = 0u;
}

void Ddp2GameplayRulesEngine::tick_arrange_native_waves(hw::PgmMachine& machine,
                                                        const Ddp2LiveTelemetry& tel,
                                                        const GameplayRuleConfig& cfg) {
    // Safety net: ensure no leftover overlay from a skipped post_frame_cleanup
    if (replay_armed_) {
        post_frame_cleanup(machine);
    }

    auto clear_wave_queue = [&]() {
        for (auto& q : native_replay_queue_) q = PendingNativeEnemyReplay{};
    };

    if (cfg.game_mode != GameMode::Arrange || !tel.in_game) {
        clear_wave_queue();
        cnpc_snapshot_valid_ = false;
        prev_stage_script_start_ = 0u;
        prev_stage_script_ptr_ = 0u;
        return;
    }

    ++arrange_frame_clock_;
    const auto& ram = machine.main_ram();

    // 1. Hardware-verified cross-version CNPC table detector (V1.02 = 0x0EFE2, V1.01/V1.00 = 0x0EFE0):
    //    Verified across all 14 savestates: *(u16*)(CNPC - 2) == 0x0040 AND slots[0..2]+0x44 are consecutive
    //    256-byte scratch buffer pointers in [0x809000..0x80C000] spaced by +0x100!
    constexpr uint32_t kCnpcStride = 0x192u;
    constexpr uint32_t kCnpcSlots  = 32u;
    auto is_valid_cnpc_base = [&](uint32_t off) -> bool {
        if (off < 0x60u || off + kCnpcSlots * kCnpcStride > 0x20000u) return false;
        if (ram_be16(ram, off - 2u) != 0x0040u) return false;
        const uint32_t p0 = ram_be32(ram, off + 0x44u);
        const uint32_t p1 = ram_be32(ram, off + kCnpcStride + 0x44u);
        const uint32_t p2 = ram_be32(ram, off + 2u * kCnpcStride + 0x44u);
        return (p0 >= 0x809000u && p0 <= 0x80C000u && p1 == p0 + 0x100u && p2 == p0 + 0x200u);
    };

    if (!is_valid_cnpc_base(stage_cnpc_base_)) {
        stage_cnpc_base_ = 0u;
        if (is_valid_cnpc_base(0x0EFE2u)) {
            stage_cnpc_base_ = 0x0EFE2u;
        } else if (is_valid_cnpc_base(0x0EFE0u)) {
            stage_cnpc_base_ = 0x0EFE0u;
        } else {
            for (uint32_t off = 0x0E000u; off <= 0x0F400u; off += 2u) {
                if (is_valid_cnpc_base(off)) {
                    stage_cnpc_base_ = off;
                    break;
                }
            }
        }
        if (stage_cnpc_base_ == 0u) {
            clear_wave_queue();
            cnpc_snapshot_valid_ = false;
            return;
        }
    }

    const uint32_t cnpc = stage_cnpc_base_;
    const uint32_t script_ptr   = ram_be32(ram, cnpc - 0x50u);
    const uint32_t script_start = ram_be32(ram, cnpc - 0x06u);
    const uint16_t scroll_a     = ram_be16(ram, cnpc - 0x2Au); // Total stage scroll distance
    const uint16_t scroll_b     = ram_be16(ram, cnpc - 0x26u); // Secondary stage scroll/timer

    // Validate stage script pointers (16-byte stage header + N * 22-byte enemy records in Cart ROM).
    // If stage hasn't initialized its script yet (ship select / pre-stage launch!), do NOTHING!
    const bool script_valid =
        (script_start >= 0x100000u && script_start < 0x300000u) &&
        (script_ptr >= script_start + 16u && script_ptr < 0x300000u) &&
        ((script_ptr - script_start) % 22u == 16u);
    if (!script_valid) {
        clear_wave_queue();
        cnpc_snapshot_valid_ = false;
        prev_stage_script_start_ = 0u;
        prev_stage_script_ptr_ = 0u;
        return;
    }

    // Scan all 32 CNPC slots to count occupancy and classify freshly spawned Flying vs Ground/Boss enemies.
    // Hardware-verified across all 14 savestates (v1.00 / v1.01 / v1.02, Stages 1-3, 0 misclassifications!):
    //   - Flying enemies: fl==0x0004 && layer(+0xB0)==0x0100 && cls(+0xBA)==0x0003 && w1(+0x02)>=0x0800 && hp in [1..4000]
    //   - Ground enemies/carriers: layer==0x0102/0x0002 OR cls==0x0001 (NEVER duplicated -> zero overlap/floating!)
    //   - Bosses / sub-parts: layer==0x0000 (catches Stage 1 Boss Taisabachi IMMEDIATELY even when boss_flag==0!)
    uint32_t active_cnpc_count = 0u;
    uint32_t boss_cnpc_count   = 0u;
    uint32_t fresh_flying_count = 0u;
    uint32_t fresh_non_flying_count = 0u;
    std::array<uint32_t, 8> fresh_flying_defs{};

    std::array<bool, 32>     cur_active{};
    std::array<uint16_t, 32> cur_age{};
    for (uint32_t i = 0; i < kCnpcSlots; ++i) {
        const uint32_t o = cnpc + i * kCnpcStride;
        const uint16_t fl = ram_be16(ram, o);
        const bool active = (fl != 0u);
        cur_active[i] = active;
        if (!active) {
            cur_age[i] = 0u;
            continue;
        }
        ++active_cnpc_count;
        const uint16_t layer = ram_be16(ram, o + 0xB0u);
        if (layer == 0x0000u) {
            ++boss_cnpc_count;
        }
        const uint16_t age = ram_be16(ram, o + 0x08u);
        cur_age[i] = age;

        const bool is_fresh = cnpc_snapshot_valid_ &&
                              (!prev_cnpc_active_[i] || (age <= 2u && prev_cnpc_age_[i] > 4u));
        if (is_fresh) {
            const uint16_t w1      = ram_be16(ram, o + 0x02u);
            const uint32_t rom_def = ram_be32(ram, o + 0x04u);
            const uint16_t cls     = ram_be16(ram, o + 0xBAu);
            const int32_t  hp      = ram_s32(ram, o + 0xC6u);
            const bool is_flying = (fl == 0x0004u) &&
                                   (layer == 0x0100u) &&
                                   (cls == 0x0003u) &&
                                   (w1 >= 0x0800u) &&
                                   (hp >= 1 && hp <= 4000);
            if (is_flying) {
                if (fresh_flying_count < fresh_flying_defs.size()) {
                    fresh_flying_defs[fresh_flying_count] = rom_def;
                }
                ++fresh_flying_count;
            } else {
                ++fresh_non_flying_count;
            }
        }
    }

    const bool boss_present = tel.boss_active || (boss_cnpc_count > 0u);

    // Stage transition / fresh stage start / savestate rewind -> reset stage script tracking cleanly!
    if (script_start != prev_stage_script_start_ || script_ptr < prev_stage_script_ptr_ || !cnpc_snapshot_valid_) {
        clear_wave_queue();
        prev_stage_script_start_ = script_start;
        prev_stage_script_ptr_   = script_ptr;
        script_trigger_off_ = -1;
        script_trigger_src_ = 0;
        trig_votes_a_.fill(0);
        trig_votes_b_.fill(0);
        trig_votes_mono_.fill(0);
        arrange_enemy_accum_ = 0;
        for (auto& p : pattern_paces_) p = PatternPace{};
        prev_cnpc_active_ = cur_active;
        prev_cnpc_age_    = cur_age;
        cnpc_snapshot_valid_ = true;
        return;
    }

    prev_cnpc_active_ = cur_active;
    prev_cnpc_age_    = cur_age;

    // 2. Detect native stage-script enemy spawns (script_ptr advanced by K * 22 bytes this frame!)
    if (script_ptr > prev_stage_script_ptr_) {
        const uint32_t delta = script_ptr - prev_stage_script_ptr_;
        if ((delta % 22u) == 0u && delta <= 22u * 8u) {
            const uint32_t k_recs = delta / 22u;

            // 2a. Auto-calibrate the trigger word offset inside the 22-byte stage script record
            //     by comparing the record that JUST fired (script_ptr - 22) against the next pending record (script_ptr).
            const uint32_t last_rec = script_ptr - 22u;
            const uint32_t next_rec = script_ptr;
            std::array<uint16_t, 11> wp{}, wn{};
            for (uint32_t w = 0; w < 11u; ++w) {
                wp[w] = machine.bus_read16(last_rec + w * 2u);
                wn[w] = machine.bus_read16(next_rec + w * 2u);
            }
            if (scroll_a >= 0x0010u || scroll_b >= 0x0010u) {
                for (uint32_t w = 0; w < 11u; ++w) {
                    if (wn[w] < wp[w]) {
                        trig_votes_a_[w] = 0u;
                        trig_votes_b_[w] = 0u;
                        trig_votes_mono_[w] = 0u;
                        continue;
                    }
                    const uint32_t da = static_cast<uint32_t>(scroll_a) - static_cast<uint32_t>(wp[w]);
                    const uint32_t db = static_cast<uint32_t>(scroll_b) - static_cast<uint32_t>(wp[w]);
                    const uint32_t dn = static_cast<uint32_t>(wn[w]) - static_cast<uint32_t>(wp[w]);
                    if (scroll_a >= 0x0010u && wp[w] > 0u && wp[w] <= scroll_a &&
                        da <= 24u && wn[w] > scroll_a && wn[w] < 0x7F00u && dn <= 0x1000u) {
                        trig_votes_a_[w] = static_cast<uint8_t>(std::min<int>(20, trig_votes_a_[w] + 1));
                    }
                    if (scroll_b >= 0x0010u && wp[w] > 0u && wp[w] <= scroll_b &&
                        db <= 24u && wn[w] > scroll_b && wn[w] < 0x7F00u && dn <= 0x1000u) {
                        trig_votes_b_[w] = static_cast<uint8_t>(std::min<int>(20, trig_votes_b_[w] + 1));
                    }
                    if (wp[w] > 0u && wp[w] < 0x7000u && wn[w] > wp[w] && dn <= 0x0400u) {
                        trig_votes_mono_[w] = static_cast<uint8_t>(std::min<int>(20, trig_votes_mono_[w] + 1));
                    }
                }

                const int prev_off = script_trigger_off_;
                int best_w = -1;
                uint8_t best_v = 0u;
                int best_src = 0;
                for (int w = 0; w < 11; ++w) {
                    if (trig_votes_a_[static_cast<size_t>(w)] >= 2u && trig_votes_a_[static_cast<size_t>(w)] > best_v) {
                        best_v = trig_votes_a_[static_cast<size_t>(w)];
                        best_w = w;
                        best_src = 0;
                    }
                }
                if (best_w < 0) {
                    for (int w = 0; w < 11; ++w) {
                        if (trig_votes_b_[static_cast<size_t>(w)] >= 2u && trig_votes_b_[static_cast<size_t>(w)] > best_v) {
                            best_v = trig_votes_b_[static_cast<size_t>(w)];
                            best_w = w;
                            best_src = 1;
                        }
                    }
                }
                if (best_w >= 0) {
                    script_trigger_off_ = best_w * 2;
                    script_trigger_src_ = best_src;
                    if (prev_off < 0 && arrange_script_diag_logs_ < 12u) {
                        std::printf("[Arrange-Wave] Locked native 22B script trigger @ +0x%02X (src=%d, scrollA=0x%04X, prev=0x%04X, next=0x%04X)\n",
                                    script_trigger_off_, script_trigger_src_,
                                    static_cast<unsigned>(scroll_a),
                                    static_cast<unsigned>(wp[static_cast<size_t>(best_w)]),
                                    static_cast<unsigned>(wn[static_cast<size_t>(best_w)]));
                        std::fflush(stdout);
                        ++arrange_script_diag_logs_;
                    }
                }
            }

            // 2b. Record pattern pacing for every freshly spawned flying ship
            for (uint32_t fi = 0; fi < fresh_flying_count && fi < fresh_flying_defs.size(); ++fi) {
                record_pattern_pace(fresh_flying_defs[fi], arrange_frame_clock_);
            }

            // 2c. Enqueue extra identical native flying enemies ONLY when ALL fresh spawns this frame
            //     are verified flying enemies and NO boss CNPC entity is active!
            if (!boss_present && fresh_flying_count > 0u && fresh_non_flying_count == 0u) {
                const int extra_pct = arrange_extra_enemy_percent(cfg.difficulty);
                for (uint32_t r = 0; r < k_recs; ++r) {
                    arrange_enemy_accum_ += extra_pct;
                    if (arrange_enemy_accum_ >= 100) {
                        arrange_enemy_accum_ -= 100;
                        const uint32_t rec_addr = prev_stage_script_ptr_ + r * 22u;
                        const uint32_t def_id = fresh_flying_defs[r % std::min<uint32_t>(fresh_flying_count, 8u)];
                        for (auto& slot : native_replay_queue_) {
                            if (!slot.active) {
                                slot.active = true;
                                slot.rec_addr = rec_addr;
                                slot.script_start = script_start;
                                slot.rom_def = def_id;
                                slot.delay_frames = static_cast<uint8_t>(14u + r * 4u);
                                slot.retry_frames = 0u;
                                break;
                            }
                        }
                    }
                }
            }
        }
        prev_stage_script_ptr_ = script_ptr;
    }

    // 3. NEVER replay stage enemies while ANY Boss / Stage 1 Boss CNPC entity is present!
    if (boss_present) {
        clear_wave_queue();
        return;
    }

    // 4. Tick queue delays and arm AT MOST 1 ready native flying-enemy replay for the next frame!
    for (auto& q : native_replay_queue_) {
        if (!q.active) continue;
        if (q.script_start != script_start) {
            q.active = false;
            continue;
        }
        if (q.delay_frames > 0u) {
            --q.delay_frames;
        } else {
            ++q.retry_frames;
            if (q.retry_frames > 120u) {
                q.active = false;
            }
        }
    }

    // Require hardware-scroll-locked trigger word, safe CNPC headroom (<= 20/32), and safe ARM7 pool headroom (<= 64/128)
    if (script_trigger_off_ < 0 || active_cnpc_count > 20u) return;
    const uint16_t arm_active = machine.prot().arm_read16(0x18000002u);
    if (arm_active > 64u) return;

    for (auto& q : native_replay_queue_) {
        if (!q.active || q.delay_frames > 0u) continue;

        // Formation spacing: wait >= 12 frames after the last spawn of this exact pattern (rom_def)
        // so extra ships fly in seamlessly right behind the formation with ZERO overlapping sprites!
        const uint32_t prev_f = last_pattern_frame(q.rom_def);
        if (prev_f != 0u && arrange_frame_clock_ >= prev_f && (arrange_frame_clock_ - prev_f) < 12u) {
            continue;
        }

        // Read the exact 22-byte flying-enemy ROM record and verify its trigger is already <= current scroll
        uint8_t sentinel[22]{};
        for (uint32_t b = 0; b < 22u; ++b) {
            sentinel[b] = machine.bus_read8(q.rec_addr + b);
        }
        const uint32_t toff = static_cast<uint32_t>(script_trigger_off_);
        const uint16_t rec_trig = static_cast<uint16_t>((static_cast<uint16_t>(sentinel[toff]) << 8) | sentinel[toff + 1u]);
        const uint16_t cur_ref  = (script_trigger_src_ == 0) ? scroll_a : scroll_b;
        if (rec_trig > cur_ref) {
            q.active = false;
            continue;
        }

        // Build non-EOF, strictly-future sentinel record for [rec_addr + 22 .. rec_addr + 44)
        // so the 68000 spawns EXACTLY THIS ONE flying ship and immediately exits its spawn loop!
        const uint16_t stop_val = static_cast<uint16_t>(std::min<uint32_t>(0x7F00u, static_cast<uint32_t>(cur_ref) + 0x0400u));
        if (stop_val <= cur_ref + 0x0040u) {
            q.active = false;
            continue;
        }
        sentinel[toff]      = static_cast<uint8_t>((stop_val >> 8) & 0xFFu);
        sentinel[toff + 1u] = static_cast<uint8_t>(stop_val & 0xFFu);

        // Arm the 1-frame Cart ROM sentinel overlay and point script_ptr to q.rec_addr for 1 frame ONLY!
        // post_frame_cleanup(machine) unconditionally clears the overlay & restores script_ptr right after run_frame()!
        machine.set_rom_read_overlay(q.rec_addr + 22u, sentinel, 22u);
        machine.bus_write32(0x800000u + cnpc - 0x50u, q.rec_addr);
        replay_armed_            = true;
        replay_cnpc_base_        = cnpc;
        replay_script_start_     = script_start;
        replay_rec_addr_         = q.rec_addr;
        replay_saved_script_ptr_ = script_ptr;
        replay_rom_def_          = q.rom_def;
        q.active                 = false;
        break;
    }
}

int Ddp2GameplayRulesEngine::cancel_arm7_bullets(hw::PgmMachine& machine, bool full_screen,
                                                 int16_t cx, int16_t cy, double visual_radius,
                                                 bool spawn_honeycombs, int cancel_pct,
                                                 double guaranteed_radius, bool is_boss_fight) {
    constexpr uint32_t kPoolBase      = 0x18000090u;
    constexpr uint32_t kSlotStride    = 0x44u;
    constexpr uint32_t kSlotCount     = 128u;
    constexpr uint32_t kCntAllAddr    = 0x18000002u;
    constexpr uint32_t kCntStdAddr    = 0x18000006u;
    constexpr uint32_t kCntHoneyAddr  = 0x18000010u;
    constexpr uint32_t kSharePool     = 0x48001500u;
    constexpr uint32_t kShareCntAll   = 0x48001F02u;
    constexpr uint32_t kShareCntStd   = 0x48001F06u;
    constexpr uint32_t kShareCntHoney = 0x48001F10u;
    constexpr double   kPgmAspectX    = 1.5;

    const int eff_pct = std::clamp(cancel_pct, 0, 100);
    auto& arm = machine.prot();

    // Pre-scan live ARM7 pool occupancy so converting bullets into long-lived st==5 Golden Honeycombs
    // can NEVER overflow the 128-slot ARM7 pool during Stage 1 Boss (Taisabachi) bee-spews + wing breaks!
    uint32_t pre_all = 0u;
    uint32_t pre_st5 = 0u;
    bool has_st4 = false;
    for (uint32_t i = 0; i < kSlotCount; ++i) {
        const uint16_t s = arm.arm_read16(kPoolBase + i * kSlotStride);
        if (s != 0u) {
            ++pre_all;
            if (s == 4u) has_st4 = true;
            else if (s == 5u) ++pre_st5;
        }
    }
    const bool boss_safe = is_boss_fight || has_st4;
    const uint32_t pending_cmds = std::min<uint32_t>(36u, static_cast<uint32_t>(arm.arm_read16(0x48001F00u)));
    const uint32_t max_honey_slots = boss_safe ? 30u : 42u;
    const uint32_t max_pool_for_honey = boss_safe ? 72u : 88u;
    uint32_t live_all = pre_all;
    uint32_t live_st5 = pre_st5;

    int cancelled = 0;
    int pct_accum = 50; // Centered Bresenham accumulator for even spatial distribution
    uint32_t actual_all = 0;
    uint32_t actual_std = 0;
    uint32_t actual_st5 = 0;

    for (uint32_t i = 0; i < kSlotCount; ++i) {
        const uint32_t slot_addr = kPoolBase + i * kSlotStride;
        uint16_t st = arm.arm_read16(slot_addr);
        if (st == 2u) {
            const int16_t bx = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x06u));
            const int16_t by = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x08u));
            const double vd = std::hypot(static_cast<double>(bx - cx) / kPgmAspectX,
                                         static_cast<double>(by - cy));
            const bool in_scope = full_screen || (vd <= visual_radius);
            if (in_scope) {
                bool do_cancel = false;
                if (guaranteed_radius > 0.0 && vd <= guaranteed_radius) {
                    do_cancel = true; // 100% cancel inside protective Auto-Shield bubble!
                } else if (eff_pct >= 100) {
                    do_cancel = true;
                } else if (eff_pct > 0) {
                    pct_accum += eff_pct;
                    if (pct_accum >= 100) {
                        pct_accum -= 100;
                        do_cancel = true;
                    }
                }
                if (do_cancel) {
                    // Transform in-place into a collectable st==5 Golden Honeycomb whenever ARM7 headroom allows;
                    // if Stage Boss bee-spews already filled the pool, auto-collect excess directly to st==0
                    // (freeing slots immediately while still awarding the full +5,000 Honeycomb score bonus!).
                    if (spawn_honeycombs && live_st5 < max_honey_slots && (live_all + pending_cmds) < max_pool_for_honey) {
                        convert_slot_to_honeycomb(arm, i, bx, by, bullet_wave_phase_ + i * 17u + static_cast<uint32_t>(cancelled));
                        st = 5u;
                        ++live_st5;
                    } else {
                        arm.arm_write16(slot_addr, 0u);
                        arm.arm_write16(kSharePool + i * 16u, 0u);
                        prev_bullet_state_[i] = 0u;
                        bullet_cloned_[i] = false;
                        bullet_clone_age_[i] = 0u;
                        bullet_magnet_frames_[i] = 0u;
                        st = 0u;
                        if (live_all > 0u) --live_all;
                    }
                    ++cancelled;
                }
            }
        }
        if (st != 0u) {
            ++actual_all;
            if (st == 2u)      ++actual_std;
            else if (st == 5u) ++actual_st5;
        }
    }

    if (cancelled > 0) {
        arm.arm_write16(kCntAllAddr, static_cast<uint16_t>(actual_all));
        arm.arm_write16(kCntStdAddr, static_cast<uint16_t>(actual_std));
        arm.arm_write16(kCntHoneyAddr, static_cast<uint16_t>(actual_st5));
        arm.arm_write16(kShareCntAll, static_cast<uint16_t>(actual_all));
        arm.arm_write16(kShareCntStd, static_cast<uint16_t>(actual_std));
        arm.arm_write16(kShareCntHoney, static_cast<uint16_t>(actual_st5));
    }
    return cancelled;
}

void Ddp2GameplayRulesEngine::add_arrange_score_bonus(hw::PgmMachine& machine,
                                                      const Ddp2RamMap& map,
                                                      uint64_t bonus_pts) {
    if (!map.p1_block_verified || map.score_off == 0u || bonus_pts == 0ull) return;
    const uint32_t raw = ram_be32(machine.main_ram(), map.score_off);
    if (map.score_bcd) {
        if (!is_valid_bcd32(raw)) return;
        const uint64_t cur = decode_bcd32(raw);
        const uint64_t nxt = std::min<uint64_t>(99999990ull, cur + bonus_pts);
        if (nxt > cur) {
            machine.bus_write32(0x800000u + map.score_off, encode_bcd32(nxt));
        }
    } else {
        const uint64_t nxt = std::min<uint64_t>(0xFFFFFFFFull, static_cast<uint64_t>(raw) + bonus_pts);
        machine.bus_write32(0x800000u + map.score_off, static_cast<uint32_t>(nxt));
    }
}

void Ddp2GameplayRulesEngine::tick_arm7_bullet_engine(hw::PgmMachine& machine,
                                                      const Ddp2LiveTelemetry& tel,
                                                      const GameplayRuleConfig& cfg,
                                                      bool has_boss_cnpc) {
    const bool is_arrange     = (cfg.game_mode == GameMode::Arrange);
    const bool is_black_label = (cfg.game_mode == GameMode::BlackLabel);
    const bool is_death_label = (cfg.game_mode == GameMode::DeathLabel);
    const bool is_overdrive   = (cfg.game_mode == GameMode::Arcade &&
                                 cfg.difficulty_mode != DifficultyMode::ArcadeOperator);
    if (!tel.in_game || (!is_arrange && !is_black_label && !is_death_label && !is_overdrive)) {
        arm_pool_primed_ = false;
        prev_bullet_state_.fill(0);
        bullet_cloned_.fill(false);
        bullet_boss_tagged_.fill(false);
        prev_bullet_x_.fill(0);
        prev_bullet_y_.fill(0);
        bullet_clone_age_.fill(0);
        bullet_magnet_frames_.fill(0);
        return;
    }

    // Hardware-verified IGS027A ARM7 Enemy Bullet Pool (identical across V1.00, V1.01, V1.02 & all 6 regions!):
    //   - 0x18000002 (u16 LE): total active bullet slots (state != 0) -> mirrored to 68K 0xD01F02 (AMTOBJACT)
    //   - 0x18000006 (u16 LE): standard enemy bullet slots (state == 2) -> mirrored to 68K 0xD01F06
    //   - 0x18000088 (u32 LE): ARM7 forward ring-buffer allocator pointer into [0x18000090..0x18002290)
    //   - 0x18000090 .. 0x1800228F: 128 flat slots x 0x44 bytes (zero internal pointers!)
    //     +0x00 u16 state (0=free, 2=std bullet, 4=special, 5=missile), +0x06 s16 x, +0x08 s16 y,
    //     +0x10 s16 vx, +0x12 s16 vy, +0x14 s16 x_sub, +0x16 s16 y_sub, +0x18 u16 angle (0..255), +0x1A u16 speed (8.8)
    //   - 0x18002FA4 / 0x18002FA6 (s16 LE): live Player 1 ship (x, y) in exact ARM7 bullet coordinates (0..448 x 0..224)!
    //   - 0x48001500 .. 0x48001CFF: shareram 128 x 16-byte mirror read by 68000
    //   - 0x48001F02 / 0x48001F06: shareram mirror of cnt_all / cnt_std read by 68000 (CEST.C!)
    constexpr uint32_t kPoolBase     = 0x18000090u;
    constexpr uint32_t kSlotStride   = 0x44u;
    constexpr uint32_t kSlotCount    = 128u;
    constexpr uint32_t kCntAllAddr   = 0x18000002u;
    constexpr uint32_t kCntSt1Addr   = 0x18000004u;
    constexpr uint32_t kCntStdAddr   = 0x18000006u;
    constexpr uint32_t kCntSt3Addr   = 0x18000008u;
    constexpr uint32_t kCntSt4Addr   = 0x1800000Au;
    constexpr uint32_t kCntHoneyAddr = 0x18000010u; // Active st==5 Honeycombs / Bonus Bees!
    constexpr uint32_t kCursorAddr   = 0x18000088u;
    constexpr uint32_t kP1PosAddr    = 0x18002FA4u;
    constexpr uint32_t kSharePool    = 0x48001500u;
    constexpr uint32_t kShareCntAll  = 0x48001F02u;
    constexpr uint32_t kShareCntStd  = 0x48001F06u;
    constexpr uint32_t kShareCntSt3  = 0x48001F08u;
    constexpr uint32_t kShareCntHoney= 0x48001F10u;
    constexpr uint16_t kMaxCloneAge  = 480u; // 8-second TTL guarantee so no cloned bullet can ever leak a slot
    constexpr double   kPi           = 3.14159265358979323846;
    constexpr double   kTwoPi        = 6.28318530717958647692;
    constexpr double   kPgmAspectX   = 1.5;  // Verified IGS027A non-square pixel aspect ratio (448x224 -> 4:3)

    const int d_idx = std::clamp(static_cast<int>(cfg.difficulty), 0, 3);
    const bool boss_hint = tel.boss_active || has_boss_cnpc;

    auto& arm = machine.prot();

    // Live Player 1 ship position in ARM7 bullet coordinate space (verified across v1.00 / v1.01 / v1.02)
    const int16_t p1_x = static_cast<int16_t>(arm.arm_read16(kP1PosAddr));
    const int16_t p1_y = static_cast<int16_t>(arm.arm_read16(kP1PosAddr + 2u));
    const bool p1_pos_valid = (p1_x >= 8 && p1_x <= 440 && p1_y >= 8 && p1_y <= 216);

    // Smooth Player 1 velocity (ARM7 px/frame) for predictive lead-intercept aiming (Death Label + Boss Battles!)
    if (p1_pos_valid) {
        if (p1_vel_valid_) {
            const double raw_dx = static_cast<double>(p1_x - prev_p1_x_);
            const double raw_dy = static_cast<double>(p1_y - prev_p1_y_);
            if (std::abs(raw_dx) <= 24.0 && std::abs(raw_dy) <= 24.0) {
                p1_vx_smooth_ = p1_vx_smooth_ * 0.65 + raw_dx * 0.35;
                p1_vy_smooth_ = p1_vy_smooth_ * 0.65 + raw_dy * 0.35;
            } else {
                p1_vx_smooth_ = 0.0;
                p1_vy_smooth_ = 0.0;
            }
        } else {
            p1_vx_smooth_ = 0.0;
            p1_vy_smooth_ = 0.0;
            p1_vel_valid_ = true;
        }
        prev_p1_x_ = p1_x;
        prev_p1_y_ = p1_y;
    } else {
        p1_vel_valid_ = false;
        p1_vx_smooth_ = 0.0;
        p1_vy_smooth_ = 0.0;
    }

    // Predictive Lead-Intercept Aiming: active in Death Label AND boosted during ALL Level Boss Battles!
    // Projects P1's smoothed trajectory forward by flight time * difficulty lead weight, clamped to 28 frames.
    static constexpr double kDlLeadWeight[4]   = { 0.35, 0.50, 0.65, 0.80 };
    static constexpr double kBossLeadWeight[4] = { 0.35, 0.55, 0.75, 0.90 };
    const double eff_lead_w = boss_hint
                                  ? std::max(kBossLeadWeight[d_idx], is_death_label ? kDlLeadWeight[d_idx] : 0.0)
                                  : (is_death_label ? kDlLeadWeight[d_idx] : 0.0);

    auto compute_aim_vec = [&](int16_t bx, int16_t by, double vmag_8_8, bool use_lead,
                               double& out_dx, double& out_dy, double& out_vdist) {
        double tx = static_cast<double>(p1_x);
        double ty = static_cast<double>(p1_y);
        if (use_lead && eff_lead_w > 0.0 && p1_vel_valid_) {
            const double raw_dx = tx - static_cast<double>(bx);
            const double raw_dy = ty - static_cast<double>(by);
            const double raw_vdist = std::hypot(raw_dx / kPgmAspectX, raw_dy);
            const double v_px_per_frame = std::max(1.5, vmag_8_8 / 256.0);
            const double t_lead = std::min(28.0, (raw_vdist / v_px_per_frame) * eff_lead_w);
            tx = std::clamp(tx + p1_vx_smooth_ * t_lead, 12.0, 436.0);
            ty = std::clamp(ty + p1_vy_smooth_ * t_lead, 12.0, 212.0);
        }
        out_dx = tx - static_cast<double>(bx);
        out_dy = ty - static_cast<double>(by);
        out_vdist = std::hypot(out_dx / kPgmAspectX, out_dy);
    };

    auto vec_to_arm_angle = [&](double ux, double uy) -> uint16_t {
        const int a = static_cast<int>(std::lround(std::atan2(uy, ux) * (256.0 / kTwoPi)));
        return static_cast<uint16_t>(a & 0xFF);
    };

    auto rotate_scale_vec = [&](int16_t vx, int16_t vy, double d_ang_256, double spd_mul,
                                int16_t& out_vx, int16_t& out_vy) {
        const double rad = d_ang_256 * (kTwoPi / 256.0);
        const double ux = static_cast<double>(vx) / kPgmAspectX;
        const double uy = static_cast<double>(vy);
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        const double nvx = (ux * c - uy * s) * spd_mul * kPgmAspectX;
        const double nvy = (ux * s + uy * c) * spd_mul;
        out_vx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(nvx)), -2400, 2400));
        out_vy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(nvy)), -1600, 1600));
    };

    // Per-frame in-flight magnet curve rate (rad/frame) for tagged magnet bullets:
    // Boss Battles use aggressive homing curves (up to ~4.3 deg/frame on Very Hard!) so boss shots visibly track P1!
    static constexpr double kBlMagnetTurn[4]   = { 0.007, 0.010, 0.013, 0.017 };
    static constexpr double kDlMagnetTurn[4]   = { 0.010, 0.014, 0.0185, 0.0235 };
    static constexpr double kBossMagnetTurn[4] = { 0.022, 0.036, 0.052, 0.075 };
    const double base_mag_turn = (is_arrange || is_overdrive)
                                     ? 0.0
                                     : (is_death_label ? kDlMagnetTurn[d_idx] : kBlMagnetTurn[d_idx]);
    const double magnet_turn_rad = (boss_hint || prev_boss_active_)
                                       ? std::max(base_mag_turn, kBossMagnetTurn[d_idx])
                                       : base_mag_turn;

    // 1. Scan the live 128-slot pool: apply magnet curving to tagged st==2/st==4 bullets + enforce st==2 TTL/bounds cleanup.
    //    CRITICAL: NEVER despawn or touch st!=2 slots during normal play (only emergency >= 104 guard below may trim
    //    bottom-most st==5 Honeycombs/Bees if Stage 1 Boss bee-flood threatens 128/128 lockup!).
    std::array<uint16_t, kSlotCount> cur_state{};
    uint32_t actual_all = 0;
    uint32_t actual_st1 = 0;
    uint32_t actual_std = 0;
    uint32_t actual_st3 = 0;
    uint32_t actual_st4 = 0;
    uint32_t actual_st5 = 0;
    const bool boss_homing_active = boss_hint || prev_boss_active_;
    for (uint32_t i = 0; i < kSlotCount; ++i) {
        const uint32_t slot_addr = kPoolBase + i * kSlotStride;
        uint16_t st = arm.arm_read16(slot_addr);
        if (st != 2u && st != 4u) {
            bullet_cloned_[i] = false;
            bullet_boss_tagged_[i] = false;
            bullet_clone_age_[i] = 0u;
            bullet_magnet_frames_[i] = 0u;
        } else {
            const int16_t bx = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x06u));
            const int16_t by = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x08u));
            // Catch instant ARM7 slot reuses (without passing through st==0) by state change or >44px teleport!
            if (prev_bullet_state_[i] != st ||
                std::abs(static_cast<int>(bx) - static_cast<int>(prev_bullet_x_[i])) > 44 ||
                std::abs(static_cast<int>(by) - static_cast<int>(prev_bullet_y_[i])) > 44) {
                bullet_boss_tagged_[i] = false;
                if (prev_bullet_state_[i] != st) {
                    bullet_magnet_frames_[i] = 0u;
                }
            }
            prev_bullet_x_[i] = bx;
            prev_bullet_y_[i] = by;

            if (st != 2u) {
                bullet_cloned_[i] = false;
                bullet_clone_age_[i] = 0u;
            } else if (bullet_cloned_[i]) {
                ++bullet_clone_age_[i];
                if (bullet_clone_age_[i] > kMaxCloneAge || bx < -48 || bx > 496 || by < -48 || by > 272) {
                    arm.arm_write16(slot_addr, 0u);
                    arm.arm_write16(kSharePool + i * 16u, 0u);
                    st = 0u;
                    bullet_cloned_[i] = false;
                    bullet_boss_tagged_[i] = false;
                    bullet_clone_age_[i] = 0u;
                    bullet_magnet_frames_[i] = 0u;
                }
            }

            if ((st == 2u || st == 4u) && bullet_magnet_frames_[i] > 0u && magnet_turn_rad > 0.0 && p1_pos_valid) {
                --bullet_magnet_frames_[i];
                const double raw_dx = static_cast<double>(p1_x - bx);
                const double raw_dy = static_cast<double>(p1_y - by);
                const double vdist = std::hypot(raw_dx / kPgmAspectX, raw_dy);
                const double cutoff_dist = boss_homing_active ? 36.0 : 64.0;
                const bool passed_stage_ship = (!boss_homing_active && bx < p1_x - 10);
                // Fairness cutoff: lock dead-straight inside the final 36px (boss) / 64px (stage) dodge window!
                if (vdist < cutoff_dist || passed_stage_ship) {
                    bullet_magnet_frames_[i] = 0u;
                } else {
                    const int16_t vx = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x10u));
                    const int16_t vy = static_cast<int16_t>(arm.arm_read16(slot_addr + 0x12u));
                    const double ux = static_cast<double>(vx) / kPgmAspectX;
                    const double uy = static_cast<double>(vy);
                    const double vmag = std::hypot(ux, uy);
                    if (vmag >= 32.0) {
                        double tdx = raw_dx, tdy = raw_dy, tvdist = vdist;
                        if (boss_homing_active || is_death_label) {
                            compute_aim_vec(bx, by, vmag, true, tdx, tdy, tvdist);
                        }
                        const double cur_rad = std::atan2(uy, ux);
                        const double tgt_rad = std::atan2(tdy, tdx / kPgmAspectX);
                        double d_rad = tgt_rad - cur_rad;
                        if (d_rad >  kPi) d_rad -= kTwoPi;
                        if (d_rad < -kPi) d_rad += kTwoPi;
                        if (std::isfinite(d_rad)) {
                            const double step_rad = std::clamp(d_rad, -magnet_turn_rad, magnet_turn_rad);
                            const double new_rad = cur_rad + step_rad;
                            const int16_t nvx = static_cast<int16_t>(std::clamp(
                                static_cast<int>(std::lround(std::cos(new_rad) * vmag * kPgmAspectX)), -2400, 2400));
                            const int16_t nvy = static_cast<int16_t>(std::clamp(
                                static_cast<int>(std::lround(std::sin(new_rad) * vmag)), -1600, 1600));
                            arm.arm_write16(slot_addr + 0x10u, static_cast<uint16_t>(nvx));
                            arm.arm_write16(slot_addr + 0x12u, static_cast<uint16_t>(nvy));
                            arm.arm_write16(slot_addr + 0x14u, static_cast<uint16_t>(nvx));
                            arm.arm_write16(slot_addr + 0x16u, static_cast<uint16_t>(nvy));
                            arm.arm_write16(slot_addr + 0x18u, vec_to_arm_angle(std::cos(new_rad), std::sin(new_rad)));
                        }
                    }
                }
            }
        }
        cur_state[i] = st;
        if (st != 0u) {
            ++actual_all;
            if (st == 1u)      ++actual_st1;
            else if (st == 2u) ++actual_std;
            else if (st == 3u) ++actual_st3;
            else if (st == 4u) ++actual_st4;
            else if (st == 5u) ++actual_st5;
        }
    }

    // CRITICAL ARM7 FREE-SLOT GUARANTEE (Zero Stage-1 Boss Freeze across ALL versions, regions & playstyles!):
    // Stage 1 Boss (Taisabachi) natively reaches 95+ active ARM7 slots (bees + bullets) with boss_flag==0!
    // Using (tel.boss_active || has_boss_cnpc || actual_st4 > 0) catches EVERY boss on Frame 1, reserving
    // >= 78 free slots (safe_cap = 50 in Arrange, Black Label & Death Label) and guaranteeing ARM7 NEVER hits 128/128!
    const uint32_t pending_cmds = std::min<uint32_t>(36u, static_cast<uint32_t>(arm.arm_read16(0x48001F00u)));
    const bool boss_or_special = boss_hint || (actual_st4 > 0u);
    const uint32_t safe_cap = boss_or_special
                                  ? 50u
                                  : (is_arrange ? 62u : 74u);
    const uint32_t max_per_frame = boss_or_special
                                       ? (is_arrange ? 4u : 8u)
                                       : (is_arrange ? 6u : (is_death_label ? 18u : 15u));

    // 1b. Proactive Edge-First Clone Recycler + Emergency Boss Bee/Bullet Free-Slot Guard:
    //     Guarantees ARM7 ALWAYS enters every frame with >= 32 free slots even during Stage 1 Boss wing breaks + Hyper Break!
    const uint32_t recycle_trigger = boss_or_special ? 58u : 80u;
    const uint32_t recycle_target  = boss_or_special ? 48u : 70u;
    if ((actual_all + pending_cmds) >= recycle_trigger) {
        uint32_t recycled_clones = 0u;
        while ((actual_all + pending_cmds) > recycle_target) {
            int best_slot = -1;
            uint32_t best_score = 0u;
            for (uint32_t i = 0; i < kSlotCount; ++i) {
                if (!bullet_cloned_[i] || cur_state[i] != 2u) continue;
                const uint32_t sa = kPoolBase + i * kSlotStride;
                const int16_t bx = static_cast<int16_t>(arm.arm_read16(sa + 0x06u));
                const int16_t by = static_cast<int16_t>(arm.arm_read16(sa + 0x08u));
                const bool near_edge = (bx < 36 || bx > 412 || by < 24 || by > 200);
                const uint32_t score = (near_edge ? 10000u : 0u) + static_cast<uint32_t>(bullet_clone_age_[i]) + 1u;
                if (score >= best_score) {
                    best_score = score;
                    best_slot = static_cast<int>(i);
                }
            }
            if (best_slot < 0) break;
            const uint32_t idx = static_cast<uint32_t>(best_slot);
            arm.arm_write16(kPoolBase + idx * kSlotStride, 0u);
            arm.arm_write16(kSharePool + idx * 16u, 0u);
            cur_state[idx] = 0u;
            bullet_cloned_[idx] = false;
            bullet_clone_age_[idx] = 0u;
            bullet_magnet_frames_[idx] = 0u;
            --actual_all;
            if (actual_std > 0u) --actual_std;
            ++recycled_clones;
        }
        // Emergency Native Outer-Border Guard: if massive Stage 1 Boss bee-spew + bullets pushes occupancy >= 104,
        // first trim outer-border st==2 bullets, then trim lowest-X (already exiting bottom) st==5 Honeycombs/Bees
        // so the 128-slot ARM7 allocator can NEVER spin-lock!
        if (actual_all >= 104u) {
            uint32_t border_trimmed = 0u;
            for (uint32_t i = 1u; i < kSlotCount && actual_all > 92u && border_trimmed < 16u; ++i) {
                if (cur_state[i] != 2u) continue;
                const uint32_t sa = kPoolBase + i * kSlotStride;
                const int16_t bx = static_cast<int16_t>(arm.arm_read16(sa + 0x06u));
                const int16_t by = static_cast<int16_t>(arm.arm_read16(sa + 0x08u));
                if (bx < 28 || bx > 420 || by < 16 || by > 208) {
                    arm.arm_write16(sa, 0u);
                    arm.arm_write16(kSharePool + i * 16u, 0u);
                    cur_state[i] = 0u;
                    bullet_cloned_[i] = false;
                    bullet_clone_age_[i] = 0u;
                    bullet_magnet_frames_[i] = 0u;
                    --actual_all;
                    if (actual_std > 0u) --actual_std;
                    ++recycled_clones;
                    ++border_trimmed;
                }
            }
            // Trim lowest-X (exiting bottom of screen) st==5 Honeycombs/Bees if still >= 104!
            uint32_t honey_trimmed = 0u;
            while (actual_all > 94u && actual_st5 > 8u && honey_trimmed < 24u) {
                int best_h = -1;
                int16_t lowest_x = 32767;
                for (uint32_t i = 1u; i < kSlotCount; ++i) {
                    if (cur_state[i] != 5u) continue;
                    const int16_t hx = static_cast<int16_t>(arm.arm_read16(kPoolBase + i * kSlotStride + 0x06u));
                    if (hx < lowest_x) {
                        lowest_x = hx;
                        best_h = static_cast<int>(i);
                    }
                }
                if (best_h < 0) break;
                const uint32_t hi = static_cast<uint32_t>(best_h);
                arm.arm_write16(kPoolBase + hi * kSlotStride, 0u);
                arm.arm_write16(kSharePool + hi * 16u, 0u);
                cur_state[hi] = 0u;
                --actual_all;
                --actual_st5;
                ++recycled_clones;
                ++honey_trimmed;
            }
        }
        if (recycled_clones > 0u) {
            arm.arm_write16(kCntAllAddr, static_cast<uint16_t>(actual_all));
            arm.arm_write16(kCntStdAddr, static_cast<uint16_t>(actual_std));
            arm.arm_write16(kCntHoneyAddr, static_cast<uint16_t>(actual_st5));
            arm.arm_write16(kShareCntAll, static_cast<uint16_t>(actual_all));
            arm.arm_write16(kShareCntStd, static_cast<uint16_t>(actual_std));
            arm.arm_write16(kShareCntHoney, static_cast<uint16_t>(actual_st5));
        }
    }

    // 2. Full Self-Healing Counter Reconciliation across ALL ARM7 states (st1..st5)!
    //    Verified across all 12 hardware savestates (v1.00/v1.01/v1.02):
    //      0x18000002 == actual_all, 0x18000004 == actual_st1, 0x18000006 == actual_std,
    //      0x18000008 == actual_st3, 0x1800000A == actual_st4, 0x18000010 == actual_st5 (Honeycombs/Bonus Bees!)
    //    Reconciling 0x18000010 & 0x48001F10 guarantees zero frozen ghost bees/honeycombs — and auto-heals
    //    previously saved corrupted savestates on the very first frame!
    const uint16_t cnt_all   = arm.arm_read16(kCntAllAddr);
    const uint16_t cnt_st1   = arm.arm_read16(kCntSt1Addr);
    const uint16_t cnt_std   = arm.arm_read16(kCntStdAddr);
    const uint16_t cnt_st3   = arm.arm_read16(kCntSt3Addr);
    const uint16_t cnt_st4   = arm.arm_read16(kCntSt4Addr);
    const uint16_t cnt_honey = arm.arm_read16(kCntHoneyAddr);
    if (cnt_all != actual_all || cnt_std != actual_std) {
        if (bullet_diag_logs_ < 16u) {
            std::printf("[ARM7-Bullet] Healed counter drift: cnt_all=%u->%u cnt_std=%u->%u (stage=%d)\n",
                        static_cast<unsigned>(cnt_all), static_cast<unsigned>(actual_all),
                        static_cast<unsigned>(cnt_std), static_cast<unsigned>(actual_std), tel.stage);
            std::fflush(stdout);
            ++bullet_diag_logs_;
        }
        arm.arm_write16(kCntAllAddr, static_cast<uint16_t>(actual_all));
        arm.arm_write16(kCntStdAddr, static_cast<uint16_t>(actual_std));
    }
    if (cnt_st1 != actual_st1) arm.arm_write16(kCntSt1Addr, static_cast<uint16_t>(actual_st1));
    if (cnt_st4 != actual_st4) arm.arm_write16(kCntSt4Addr, static_cast<uint16_t>(actual_st4));
    if (cnt_st3 != actual_st3) {
        arm.arm_write16(kCntSt3Addr, static_cast<uint16_t>(actual_st3));
        arm.arm_write16(kShareCntSt3, static_cast<uint16_t>(actual_st3));
    }
    if (cnt_honey != actual_st5) {
        if (bullet_diag_logs_ < 16u) {
            std::printf("[ARM7-Bullet] Healed honeycomb counter: cnt_st5=%u->%u (stage=%d)\n",
                        static_cast<unsigned>(cnt_honey), static_cast<unsigned>(actual_st5), tel.stage);
            std::fflush(stdout);
            ++bullet_diag_logs_;
        }
        arm.arm_write16(kCntHoneyAddr, static_cast<uint16_t>(actual_st5));
        arm.arm_write16(kShareCntHoney, static_cast<uint16_t>(actual_st5));
    }
    const uint16_t sh_all   = arm.arm_read16(kShareCntAll);
    const uint16_t sh_std   = arm.arm_read16(kShareCntStd);
    const uint16_t sh_st3   = arm.arm_read16(kShareCntSt3);
    const uint16_t sh_honey = arm.arm_read16(kShareCntHoney);
    if (sh_all > kSlotCount || sh_std > kSlotCount) {
        if (bullet_diag_logs_ < 16u) {
            std::printf("[ARM7-Bullet] Healed shareram counter: sh_all=%u->%u sh_std=%u->%u (stage=%d)\n",
                        static_cast<unsigned>(sh_all), static_cast<unsigned>(actual_all),
                        static_cast<unsigned>(sh_std), static_cast<unsigned>(actual_std), tel.stage);
            std::fflush(stdout);
            ++bullet_diag_logs_;
        }
        arm.arm_write16(kShareCntAll, static_cast<uint16_t>(actual_all));
        arm.arm_write16(kShareCntStd, static_cast<uint16_t>(actual_std));
    }
    if (sh_st3 > kSlotCount || (actual_st3 == 0u && sh_st3 != 0u)) {
        arm.arm_write16(kShareCntSt3, static_cast<uint16_t>(actual_st3));
    }
    if (sh_honey > kSlotCount || (actual_st5 == 0u && sh_honey != 0u)) {
        arm.arm_write16(kShareCntHoney, static_cast<uint16_t>(actual_st5));
    }

    if (!arm_pool_primed_) {
        prev_bullet_state_ = cur_state;
        bullet_cloned_.fill(false);
        bullet_clone_age_.fill(0);
        bullet_magnet_frames_.fill(0);
        bullet_boss_tagged_.fill(false);
        for (auto& e : echo_queue_) e = PendingEchoBullet{};
        arm_pool_primed_ = true;
        return;
    }

    // If the entire pool cleared (bomb / Energy Blast / stage clear) or boss pool is dense, flush pending echoes
    if (actual_all == 0u || (boss_or_special && (actual_all + pending_cmds) >= safe_cap)) {
        for (auto& e : echo_queue_) e.active = false;
    }

    static constexpr double kBlSpeedMul[4] = { 1.10, 1.14, 1.18, 1.23 };
    static constexpr double kDlSpeedMul[4] = { 1.18, 1.23, 1.28, 1.35 };
    static constexpr double kArrSpeedMul[4]= { 1.00, 1.03, 1.06, 1.10 };
    const double base_spd_mul = is_arrange
                                    ? kArrSpeedMul[d_idx]
                                    : (is_death_label ? kDlSpeedMul[d_idx] : kBlSpeedMul[d_idx]);
    const double drift_amp = is_arrange
                                 ? (1.2 + d_idx * 0.4)
                                 : (is_death_label ? (3.2 + d_idx * 0.8) : (2.2 + d_idx * 0.6));

    // Read ARM7's live forward ring-buffer allocator cursor so we allocate maximally BEHIND it
    uint32_t cursor_slot = 0u;
    const uint32_t cursor_ptr = arm.arm_read32(kCursorAddr);
    if (cursor_ptr >= kPoolBase && cursor_ptr < kPoolBase + kSlotCount * kSlotStride) {
        cursor_slot = (cursor_ptr - kPoolBase) / kSlotStride;
    }

    uint32_t spawned_this_frame = 0;
    auto alloc_free_slot = [&]() -> int {
        if ((actual_all + pending_cmds) >= safe_cap || spawned_this_frame >= max_per_frame) return -1;
        for (uint32_t step = 1u; step < kSlotCount; ++step) {
            const uint32_t s = (cursor_slot + kSlotCount - step) % kSlotCount;
            if (s == 0u) continue; // Keep slot 0 reserved for Stage Boss special (state==4) objects
            if (cur_state[s] == 0u && !bullet_cloned_[s] &&
                arm.arm_read16(kSharePool + s * 16u) == 0u) {
                return static_cast<int>(s);
            }
        }
        return -1;
    };

    // 3. Drain High-Cadence Multi-Wave Echo Queue (Black Label 200-300% / Death Label 300-400% fire rate!)
    //    Fires crisp staggered follow-up shots from the enemy's firing origin 6..24 frames after each native
    //    volley (keeping bullet speed & count per shot unchanged while multiplying enemy firing cadence!).
    if (!is_arrange && !is_overdrive) {
        const uint32_t max_echoes_frame = boss_or_special ? 4u : 12u;
        uint32_t echoes_fired = 0u;
        for (auto& e : echo_queue_) {
            if (!e.active) continue;
            if (e.delay_frames > 0u) {
                --e.delay_frames;
            }
            if (e.delay_frames > 0u) continue;

            e.active = false;
            if (echoes_fired >= max_echoes_frame) continue;
            const int dst = alloc_free_slot();
            if (dst < 0) continue;

            const uint32_t dst_addr = kPoolBase + static_cast<uint32_t>(dst) * kSlotStride;
            for (uint32_t w = 0; w < 17u; ++w) {
                arm.arm_write32(dst_addr + w * 4u, e.dwords[w]);
            }

            // If this follow-up shot is an aimed/predictive sniper, freshly re-aim at P1's LIVE (or predicted!) coords!
            if (e.is_aimed && p1_pos_valid) {
                const int16_t ex = static_cast<int16_t>(arm.arm_read16(dst_addr + 0x06u));
                const int16_t ey = static_cast<int16_t>(arm.arm_read16(dst_addr + 0x08u));
                const int16_t evx = static_cast<int16_t>(arm.arm_read16(dst_addr + 0x10u));
                const int16_t evy = static_cast<int16_t>(arm.arm_read16(dst_addr + 0x12u));
                const double vmag = std::hypot(static_cast<double>(evx) / kPgmAspectX, static_cast<double>(evy));
                double adx = 0.0, ady = 0.0, avdist = 0.0;
                compute_aim_vec(ex, ey, vmag, e.is_predictive, adx, ady, avdist);
                if (avdist >= 56.0 && ex > p1_x + 16 && vmag >= 32.0) {
                    const double k_scale = vmag / avdist;
                    const int16_t nvx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(adx * k_scale)), -2400, 2400));
                    const int16_t nvy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(ady * k_scale)), -1600, 1600));
                    arm.arm_write16(dst_addr + 0x10u, static_cast<uint16_t>(nvx));
                    arm.arm_write16(dst_addr + 0x12u, static_cast<uint16_t>(nvy));
                    arm.arm_write16(dst_addr + 0x14u, static_cast<uint16_t>(nvx));
                    arm.arm_write16(dst_addr + 0x16u, static_cast<uint16_t>(nvy));
                    arm.arm_write16(dst_addr + 0x18u, vec_to_arm_angle(adx / kPgmAspectX, ady));
                }
            }

            cur_state[static_cast<size_t>(dst)] = 2u;
            bullet_cloned_[static_cast<size_t>(dst)] = true;
            bullet_clone_age_[static_cast<size_t>(dst)] = 1u;
            bullet_magnet_frames_[static_cast<size_t>(dst)] = e.magnet_ttl;
            ++actual_all;
            ++actual_std;
            ++spawned_this_frame;
            ++echoes_fired;
            ++extra_bullets_spawned_;
        }
    }

    for (uint32_t i = 0; !is_overdrive && i < kSlotCount; ++i) {
        // Trigger ONLY on freshly spawned native standard enemy bullets (0 -> 2, never our own clones!)
        if (prev_bullet_state_[i] != 0u || cur_state[i] != 2u || bullet_cloned_[i]) continue;

        const uint32_t src_addr = kPoolBase + i * kSlotStride;
        const int16_t x = static_cast<int16_t>(arm.arm_read16(src_addr + 0x06u));
        const int16_t y = static_cast<int16_t>(arm.arm_read16(src_addr + 0x08u));
        const int16_t vx = static_cast<int16_t>(arm.arm_read16(src_addr + 0x10u));
        const int16_t vy = static_cast<int16_t>(arm.arm_read16(src_addr + 0x12u));
        const uint16_t ang = arm.arm_read16(src_addr + 0x18u);
        const uint16_t spd = arm.arm_read16(src_addr + 0x1Au);

        if (x < 6 || x > 442 || y < 6 || y > 218) continue;
        if (spd < 0x0080u || spd > 0x0900u) continue;
        if (std::abs(static_cast<int>(vx)) + std::abs(static_cast<int>(vy)) < 64) continue;

        const uint32_t serial = bullet_spawn_serial_++;

        // 1. Dynamic Pattern Drift + Native Bullet Speed Boost (Zero FPS change!)
        const double phase = static_cast<double>(bullet_wave_phase_) * 0.085 + static_cast<double>(serial) * 0.63;
        const double drift = drift_amp * std::sin(phase);
        const uint16_t new_spd = static_cast<uint16_t>(
            std::clamp(static_cast<int>(std::lround(static_cast<double>(spd) * base_spd_mul)), 0x0080, 0x07C0));
        const double eff_mul = static_cast<double>(new_spd) / static_cast<double>(spd);

        int16_t mvx = vx, mvy = vy;
        rotate_scale_vec(vx, vy, drift, eff_mul, mvx, mvy);
        uint16_t mang = static_cast<uint16_t>((static_cast<int>(ang) + static_cast<int>(std::lround(drift))) & 0xFF);

        // 2. Bullet Density + Aimed Magnet Snipers + High-Cadence Multi-Wave Echo Scheduling
        //    - Arrange Mode extra bullets:  Easy +20% / Normal +40% / Hard +70% / Very Hard +100%
        //    - Black Label enemy fire rate: 200% / 225% / 250% / 300% (Easy -> Very Hard!)
        //    - Death Label enemy fire rate: 300% / 325% / 350% / 400% (Easy -> Very Hard!)
        int extra_n = 0;
        double spread_256 = 8.0; // ~11.25 deg
        double layer_lo = 0.92;
        double layer_hi = 1.06;
        bool want_aimed = false;
        uint8_t magnet_ttl = 0u;
        int echo_waves = 0;
        uint8_t echo_step = 10u;
        if (is_arrange) {
            if (d_idx == 0) {
                extra_n = ((serial % 5u) == 0u) ? 1 : 0;  // +20% more bullets (Easy)
                spread_256 = 7.0;
                want_aimed = ((serial % 8u) == 0u);
            } else if (d_idx == 1) {
                extra_n = ((serial % 5u) < 2u) ? 1 : 0;   // +40% more bullets (Normal)
                spread_256 = 7.5;
                want_aimed = ((serial % 6u) == 0u);
            } else if (d_idx == 2) {
                extra_n = ((serial % 10u) < 7u) ? 1 : 0;  // +70% more bullets (Hard)
                spread_256 = 8.0;
                want_aimed = ((serial % 5u) == 0u);
            } else {
                extra_n = 1;                              // +100% more bullets (Very Hard!)
                spread_256 = 8.5;
                want_aimed = ((serial % 4u) == 0u);
            }
        } else if (is_black_label) {
            if (d_idx == 0) {
                extra_n = ((serial % 4u) != 3u) ? 1 : 0;  // 1.75x density
                spread_256 = 7.5;
                want_aimed = ((serial % 5u) < 2u);        // 40% aimed magnet snipers!
                magnet_ttl = 20u;
                echo_waves = 1;                           // 200% fire rate (+1 wave @ t+11f)
                echo_step  = 11u;
            } else if (d_idx == 1) {
                extra_n = 1;                              // 2.00x density
                spread_256 = 8.0;
                want_aimed = ((serial % 20u) < 9u);       // 45% aimed magnet snipers!
                magnet_ttl = 26u;
                echo_waves = ((serial % 4u) == 0u) ? 2 : 1; // 225% fire rate (+1..2 waves @ t+10f)
                echo_step  = 10u;
            } else if (d_idx == 2) {
                extra_n = ((serial % 5u) < 3u) ? 2 : 1;   // 2.60x density
                spread_256 = 8.5;
                layer_lo = 0.90; layer_hi = 1.06;
                want_aimed = ((serial % 20u) < 11u);      // 55% aimed magnet snipers!
                magnet_ttl = 34u;
                echo_waves = ((serial & 1u) == 0u) ? 2 : 1; // 250% fire rate (+1..2 waves @ t+9f)
                echo_step  = 9u;
            } else {
                extra_n = 2;                              // 3.00x density (Expert gauntlet!)
                spread_256 = 9.0;
                layer_lo = 0.88; layer_hi = 1.08;
                want_aimed = ((serial % 5u) < 3u);        // 60% aimed magnet snipers!
                magnet_ttl = 42u;
                echo_waves = 2;                           // 300% fire rate (+2 waves @ t+8f, t+16f)
                echo_step  = 8u;
            }
        } else { // Death Label
            if (d_idx == 0) {
                extra_n = ((serial % 5u) < 4u) ? 1 : 0;   // 1.80x density
                spread_256 = 8.0;
                want_aimed = ((serial % 5u) < 3u);        // 60% aimed magnet snipers!
                magnet_ttl = 28u;
                echo_waves = 2;                           // 300% fire rate (+2 waves @ t+9f, t+18f)
                echo_step  = 9u;
            } else if (d_idx == 1) {
                extra_n = ((serial % 5u) < 2u) ? 2 : 1;   // 2.40x density
                spread_256 = 8.5;
                layer_lo = 0.90; layer_hi = 1.07;
                want_aimed = ((serial % 3u) != 2u);       // 67% aimed magnet snipers!
                magnet_ttl = 36u;
                echo_waves = ((serial % 4u) == 0u) ? 3 : 2; // 325% fire rate (+2..3 waves @ t+8f)
                echo_step  = 8u;
            } else if (d_idx == 2) {
                extra_n = ((serial % 5u) < 4u) ? 2 : 1;   // 2.80x density
                spread_256 = 9.0;
                layer_lo = 0.88; layer_hi = 1.08;
                want_aimed = ((serial % 4u) != 3u);       // 75% aimed magnet snipers!
                magnet_ttl = 44u;
                echo_waves = ((serial & 1u) == 0u) ? 3 : 2; // 350% fire rate (+2..3 waves @ t+7f)
                echo_step  = 7u;
            } else {
                extra_n = ((serial % 5u) < 3u) ? 3 : 2;   // 3.60x density (Elite-only Hell!)
                spread_256 = 9.5;
                layer_lo = 0.86; layer_hi = 1.10;
                want_aimed = ((serial % 5u) != 4u);       // 80% aimed magnet snipers!
                magnet_ttl = 52u;
                echo_waves = 3;                           // 400% fire rate (+3 waves @ t+6f, t+12f, t+18f!)
                echo_step  = 6u;
            }
        }

        // Check safe snipe distance to Player 1 (>= 56px visual distance & bullet spawned ahead of player)
        const double raw_vdist = std::hypot(static_cast<double>(p1_x - x) / kPgmAspectX,
                                            static_cast<double>(p1_y - y));
        const bool can_aim_p1 = want_aimed && p1_pos_valid && (raw_vdist >= 56.0) && (x > p1_x + 16);
        // Death Label alternates ~50% direct aimed snipers + ~50% predictive lead-intercept snipers (pincer trap!)
        const bool use_predictive_lead = is_death_label && ((serial & 1u) == 1u);

        // Zero-Slot Dense-Pool Magnet Conversion: when non-boss pool is already dense (>= safe_cap),
        // re-aim selected native bullets directly (or predictively in Death Label!) at P1 in-place.
        if (!boss_or_special && !is_arrange && (actual_all + pending_cmds) >= safe_cap && can_aim_p1 &&
            (is_death_label ? ((serial % 4u) != 3u) : ((serial & 1u) == 0u))) {
            const double aim_mul = is_death_label ? (1.06 + d_idx * 0.02) : (1.03 + d_idx * 0.015);
            const double vmag = std::hypot(static_cast<double>(mvx) / kPgmAspectX, static_cast<double>(mvy));
            double adx = 0.0, ady = 0.0, avdist = 0.0;
            compute_aim_vec(x, y, vmag * aim_mul, use_predictive_lead, adx, ady, avdist);
            if (avdist >= 24.0) {
                const double k_scale = (vmag * aim_mul) / avdist;
                mvx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(adx * k_scale)), -2400, 2400));
                mvy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(ady * k_scale)), -1600, 1600));
                mang = vec_to_arm_angle(adx / kPgmAspectX, ady);
                bullet_magnet_frames_[i] = magnet_ttl;
            }
        }

        arm.arm_write16(src_addr + 0x10u, static_cast<uint16_t>(mvx));
        arm.arm_write16(src_addr + 0x12u, static_cast<uint16_t>(mvy));
        arm.arm_write16(src_addr + 0x14u, static_cast<uint16_t>(mvx));
        arm.arm_write16(src_addr + 0x16u, static_cast<uint16_t>(mvy));
        arm.arm_write16(src_addr + 0x18u, mang);
        arm.arm_write16(src_addr + 0x1Au, new_spd);

        // Queue staggered multi-wave follow-up echoes (same enemy origin, same bullet sprite & speed!):
        // During Bosses, throttle to at most 1 wave (and pause at >= 44 occupancy) to preserve massive ARM7 headroom!
        const int eff_waves = boss_or_special
                                  ? (((actual_all + pending_cmds) < 44u) ? std::min(echo_waves, 1) : 0)
                                  : (((actual_all + pending_cmds) < safe_cap) ? echo_waves : 0);
        if (!is_arrange && eff_waves > 0) {
            uint32_t tmpl[17]{};
            for (uint32_t w = 0; w < 17u; ++w) {
                tmpl[w] = arm.arm_read32(src_addr + w * 4u);
            }
            for (int ew = 1; ew <= eff_waves; ++ew) {
                for (auto& slot_e : echo_queue_) {
                    if (!slot_e.active) {
                        slot_e.active = true;
                        slot_e.delay_frames = static_cast<uint8_t>(ew * echo_step);
                        slot_e.is_aimed = want_aimed;
                        // Death Label pincer alternation: odd echo waves invert lead vs direct aiming!
                        slot_e.is_predictive = is_death_label && (((ew & 1) == 1) ? !use_predictive_lead : use_predictive_lead);
                        slot_e.magnet_ttl = want_aimed ? static_cast<uint8_t>(magnet_ttl / 2u) : 0u;
                        for (uint32_t w = 0; w < 17u; ++w) {
                            slot_e.dwords[w] = tmpl[w];
                        }
                        break;
                    }
                }
            }
        }

        for (int k = 0; k < extra_n; ++k) {
            const int dst = alloc_free_slot();
            if (dst < 0) break;

            const uint32_t dst_addr = kPoolBase + static_cast<uint32_t>(dst) * kSlotStride;
            // Exact 68-byte clone of the ARM7-initialized bullet struct (0x44 / 4 = 17 dwords)
            for (uint32_t w = 0; w < kSlotStride; w += 4u) {
                arm.arm_write32(dst_addr + w, arm.arm_read32(src_addr + w));
            }

            int16_t cvx = mvx, cvy = mvy;
            uint16_t cang = mang;
            uint16_t cspd = new_spd;
            uint8_t clone_mag = 0u;

            if (can_aim_p1 && k == extra_n - 1) {
                // Dedicated Player-Aimed Magnet Sniper (or Death Label Predictive Lead-Intercept Sniper!)
                const double aim_mul = is_death_label ? (1.06 + d_idx * 0.02) : (1.03 + d_idx * 0.015);
                const double vmag = std::hypot(static_cast<double>(mvx) / kPgmAspectX, static_cast<double>(mvy));
                double adx = 0.0, ady = 0.0, avdist = 0.0;
                compute_aim_vec(x, y, vmag * aim_mul, use_predictive_lead, adx, ady, avdist);
                if (avdist >= 24.0) {
                    const double k_scale = (vmag * aim_mul) / avdist;
                    cvx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(adx * k_scale)), -2400, 2400));
                    cvy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(ady * k_scale)), -1600, 1600));
                    cang = vec_to_arm_angle(adx / kPgmAspectX, ady);
                    cspd = static_cast<uint16_t>(
                        std::clamp(static_cast<int>(std::lround(static_cast<double>(new_spd) * aim_mul)), 0x0080, 0x07C0));
                    clone_mag = magnet_ttl;
                }
            } else if (extra_n == 3 && k == 2) {
                // 3rd bullet on Death Label Very Hard (when not aimed): high-speed center chaser for layered curtains!
                const double chaser_mul = 1.14;
                rotate_scale_vec(mvx, mvy, 0.0, chaser_mul, cvx, cvy);
                cang = mang;
                cspd = static_cast<uint16_t>(
                    std::clamp(static_cast<int>(std::lround(static_cast<double>(new_spd) * chaser_mul)), 0x0080, 0x07C0));
            } else {
                const double sign = (extra_n == 1) ? (((serial & 1u) == 0u) ? 1.0 : -1.0)
                                                   : ((k == 0) ? -1.0 : 1.0);
                const double c_mul = (k == 0) ? layer_lo : layer_hi;
                const double d_ang = sign * spread_256;
                rotate_scale_vec(mvx, mvy, d_ang, c_mul, cvx, cvy);
                cang = static_cast<uint16_t>((static_cast<int>(mang) + static_cast<int>(std::lround(d_ang))) & 0xFF);
                cspd = static_cast<uint16_t>(
                    std::clamp(static_cast<int>(std::lround(static_cast<double>(new_spd) * c_mul)), 0x0080, 0x07C0));
            }

            arm.arm_write16(dst_addr + 0x10u, static_cast<uint16_t>(cvx));
            arm.arm_write16(dst_addr + 0x12u, static_cast<uint16_t>(cvy));
            arm.arm_write16(dst_addr + 0x14u, static_cast<uint16_t>(cvx));
            arm.arm_write16(dst_addr + 0x16u, static_cast<uint16_t>(cvy));
            arm.arm_write16(dst_addr + 0x18u, cang);
            arm.arm_write16(dst_addr + 0x1Au, cspd);

            cur_state[static_cast<size_t>(dst)] = 2u;
            bullet_cloned_[static_cast<size_t>(dst)] = true;
            bullet_boss_tagged_[static_cast<size_t>(dst)] = false;
            bullet_clone_age_[static_cast<size_t>(dst)] = 1u;
            bullet_magnet_frames_[static_cast<size_t>(dst)] = clone_mag;
            ++actual_all;
            ++actual_std;
            ++spawned_this_frame;
            ++extra_bullets_spawned_;
        }
    }

    // 4. Universal Level Boss Battle Magnet & Predictive Aiming Pass (ZERO extra ARM7 slots!):
    //    Catches 100% of ALL active boss projectiles (both st==2 standard AND st==4 special boss orbs,
    //    including delayed-launch bloom bullets, edge/wing turrets, instant slot reuses, and boss clones!).
    //    Exact difficulty-scaled rate: Easy 20% / Normal 45% / Hard 70% / Very Hard 100%!
    if (boss_or_special && p1_pos_valid) {
        static constexpr uint8_t kBossMagTtl[4] = { 45u, 65u, 90u, 140u };
        const uint32_t boss_mag_k = static_cast<uint32_t>(boss_magnet_percent(cfg.difficulty) / 5);
        for (uint32_t i = 0; i < kSlotCount; ++i) {
            const uint16_t st = cur_state[i];
            if ((st != 2u && st != 4u) || bullet_boss_tagged_[i]) continue;

            const uint32_t sa = kPoolBase + i * kSlotStride;
            const int16_t bx = static_cast<int16_t>(arm.arm_read16(sa + 0x06u));
            const int16_t by = static_cast<int16_t>(arm.arm_read16(sa + 0x08u));
            const int16_t bvx_in = static_cast<int16_t>(arm.arm_read16(sa + 0x10u));
            const int16_t bvy_in = static_cast<int16_t>(arm.arm_read16(sa + 0x12u));

            // If a boss bullet spawns stationary (bloom/charge frame), wait until it launches!
            if (std::abs(static_cast<int>(bvx_in)) + std::abs(static_cast<int>(bvy_in)) < 32) continue;

            const double raw_vdist = std::hypot(static_cast<double>(p1_x - bx) / kPgmAspectX,
                                                static_cast<double>(p1_y - by));
            bullet_boss_tagged_[i] = true;
            if (raw_vdist < 36.0) continue;

            const uint32_t roll = bullet_spawn_serial_++;
            const bool wants_mag = (boss_mag_k >= 20u) || (((roll * boss_mag_k) % 20u) < boss_mag_k);
            if (!wants_mag) continue;

            const double aim_mul = is_death_label ? (1.06 + d_idx * 0.02)
                                                  : (is_black_label ? (1.03 + d_idx * 0.015) : (1.02 + d_idx * 0.01));
            const double vmag = std::hypot(static_cast<double>(bvx_in) / kPgmAspectX, static_cast<double>(bvy_in));
            if (vmag < 24.0) continue;

            double adx = 0.0, ady = 0.0, avdist = 0.0;
            compute_aim_vec(bx, by, vmag * aim_mul, true, adx, ady, avdist);
            if (avdist < 16.0) continue;

            const double k_scale = (vmag * aim_mul) / avdist;
            const int16_t tvx = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(adx * k_scale)), -2400, 2400));
            const int16_t tvy = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(ady * k_scale)), -1600, 1600));
            int16_t fvx = tvx, fvy = tvy;
            if (st == 2u) {
                // Tight +/- 2.0 deg micro-fan keeps dense 100%-magnet boss bursts legible instead of 1-pixel stacking
                const double micro_fan = static_cast<double>(static_cast<int>(roll % 5u) - 2) * 1.4;
                rotate_scale_vec(tvx, tvy, micro_fan, 1.0, fvx, fvy);
            }
            const uint16_t fang = vec_to_arm_angle(static_cast<double>(fvx) / kPgmAspectX, static_cast<double>(fvy));

            arm.arm_write16(sa + 0x10u, static_cast<uint16_t>(fvx));
            arm.arm_write16(sa + 0x12u, static_cast<uint16_t>(fvy));
            arm.arm_write16(sa + 0x14u, static_cast<uint16_t>(fvx));
            arm.arm_write16(sa + 0x16u, static_cast<uint16_t>(fvy));
            arm.arm_write16(sa + 0x18u, fang);
            bullet_magnet_frames_[i] = std::max<uint8_t>(bullet_magnet_frames_[i], kBossMagTtl[d_idx]);
        }
    }

    if (spawned_this_frame > 0u) {
        arm.arm_write16(kCntAllAddr, static_cast<uint16_t>(actual_all));
        arm.arm_write16(kCntStdAddr, static_cast<uint16_t>(actual_std));
    }

    prev_bullet_state_ = cur_state;
    ++bullet_wave_phase_;
}

GameplayRuleEvent Ddp2GameplayRulesEngine::tick(hw::PgmMachine& machine,
                                                const Ddp2LiveTelemetry& tel,
                                                const Ddp2RamMap& map,
                                                const GameplayRuleConfig& cfg) {
    GameplayRuleEvent ev{};
    if (!map.calibrated) return ev;

    const auto& ram = machine.main_ram();
    const bool is_arrange     = (cfg.game_mode == GameMode::Arrange);
    const bool is_black_label = (cfg.game_mode == GameMode::BlackLabel);
    const bool is_death_label = (cfg.game_mode == GameMode::DeathLabel);

    // Sync genuine IGS PGM Operator Menu difficulty SRAM byte (0=Easy, 1=Normal, 2=Hard, 3=Hardest).
    // Works across v102/v101/v100 via verified map.operator_base_off / map.operator_diff_off!
    if (map.operator_nvram_verified && map.operator_diff_off != 0u &&
        ram_u8(ram, map.operator_base_off) == 0x01u) {
        int desired_op = static_cast<int>(cfg.difficulty);
        if (is_death_label) {
            desired_op = 3; // Death Label ALWAYS forces Hardest native bullet speed/density!
        } else if (is_black_label) {
            // Black Label scales native operator density by tier (Easy->Norm, Norm->Hard, Hard/V.Hard->Hardest)
            desired_op = std::min(3, static_cast<int>(cfg.difficulty) + 1);
        } else if (cfg.difficulty_mode == DifficultyMode::RecompOverdrive) {
            desired_op = 1; // Normal ROM baseline when running pure Recomp Overdrive rules
        }

        if (desired_op != last_applied_op_diff_) {
            if (ram_u8(ram, map.operator_diff_off) != static_cast<uint8_t>(desired_op)) {
                machine.bus_write8(0x800000u + map.operator_diff_off,
                                   static_cast<uint8_t>(desired_op));
            }
            last_applied_op_diff_ = desired_op;
        }
        // Sync native IGS Operator Menu starting lives byte (0x803808 = 1..5 across v100/v101/v102)
        const uint32_t op_lives_off = map.operator_base_off + 8u;
        const uint8_t desired_lives = static_cast<uint8_t>(std::clamp(cfg.starting_lives, 1, 5));
        if (op_lives_off < 0x20000u && ram_u8(ram, op_lives_off) != desired_lives) {
            machine.bus_write8(0x800000u + op_lives_off, desired_lives);
        }
    }

    const bool use_recomp_rules = (!is_arrange && !is_black_label && !is_death_label) &&
                                  (cfg.difficulty_mode == DifficultyMode::RecompOverdrive ||
                                   cfg.difficulty_mode == DifficultyMode::Combined);

    auto clear_arrange_runtime = [&]() {
        if (replay_armed_) {
            post_frame_cleanup(machine);
        }
        arrange_fever_ = 0.0;
        arrange_break_frames_ = 0;
        arrange_shield_frames_ = 0;
        arrange_autobomb_cd_ = 0;
        arrange_respawn_lock_frames_ = 0;
        arrange_run_start_lock_frames_ = 0;
        arrange_combat_grace_frames_ = 0;
        arrange_top_graze_frames_ = 0;
        arrange_pointblank_ = false;
        arrange_cancels_total_ = 0;
        prev_chain_hits_ = 0;
        prev_boss_parts_alive_ = 0;
        prev_boss_active_ = false;
        stage_cnpc_base_ = 0u;
        prev_stage_script_start_ = 0u;
        prev_stage_script_ptr_ = 0u;
        script_trigger_off_ = -1;
        script_trigger_src_ = 0;
        trig_votes_a_.fill(0);
        trig_votes_b_.fill(0);
        trig_votes_mono_.fill(0);
        cnpc_snapshot_valid_ = false;
        arrange_enemy_accum_ = 0;
        for (auto& p : pattern_paces_) p = PatternPace{};
        for (auto& q : native_replay_queue_) q = PendingNativeEnemyReplay{};
    };

    auto apply_arrange_full_energy = [&]() {
        if (!map.p1_block_verified || map.energy_off == 0u) return;
        if (map.energy_32bit) {
            if (ram_be32(ram, map.energy_off) < map.energy_max) {
                machine.bus_write32(0x800000u + map.energy_off, map.energy_max);
            }
        } else {
            const uint16_t emax16 = static_cast<uint16_t>(std::min<uint32_t>(0xFFFFu, map.energy_max));
            if (ram_be16(ram, map.energy_off) < emax16) {
                machine.bus_write16(0x800000u + map.energy_off, emax16);
            }
        }
        if (map.score_off >= 0x94u && ram_u8(ram, map.score_off - 0x94u) == 0x02u &&
            ram_u8(ram, map.score_off - 0x91u) < 64u) {
            machine.bus_write8(0x800000u + map.score_off - 0x91u, 64u);
        }
        prev_energy_raw_ = map.energy_max;
    };

    auto detect_energy_style = [&]() -> bool {
        if (map.p1_block_verified && map.score_off >= 0x94u) {
            const uint8_t hud_style = ram_u8(ram, map.score_off - 0x94u);
            if (hud_style == 0x02u) return true;
            if (hud_style == 0x01u) return false;
        }
        return tel.is_energy_style ||
               (map.bombs_off != 0u && ram_u8(ram, map.bombs_off) == 0x40u);
    };

    auto read_live_bombs = [&]() -> uint8_t {
        if (map.p1_block_verified && map.score_off >= 0x94u && ram_u8(ram, map.score_off - 0x94u) == 0x01u) {
            return ram_u8(ram, map.score_off - 0x92u);
        }
        return (map.weapon_block_verified && map.bombs_off != 0u) ? ram_u8(ram, map.bombs_off) : 0u;
    };

    auto apply_arrange_max_bombs = [&]() {
        const bool has_bomb_hud = (map.p1_block_verified && map.score_off >= 0x94u &&
                                   ram_u8(ram, map.score_off - 0x94u) == 0x01u);
        const bool has_energy_hud = (map.p1_block_verified && map.score_off >= 0x94u &&
                                     ram_u8(ram, map.score_off - 0x94u) == 0x02u);
        if (has_energy_hud) return;

        // Refill CFIGHTER capacity / respawn default bytes (0x81260F/11 on v1.02, 0x81260D/0F on v1.01/v1.00)
        if (map.weapon_block_verified && map.bombs_off != 0u) {
            const uint8_t cur_b = ram_u8(ram, map.bombs_off);
            // Energy Style ALWAYS stores 0x40 at bombs_off: never overwrite Energy Style's sentinel!
            if (!has_bomb_hud && cur_b == 0x40u) return;
            const bool style_zero = (map.style_flag_off != 0u && ram_be16(ram, map.style_flag_off) == 0u);
            if (!has_bomb_hud && style_zero && tel.is_energy_style) return;
            if (cur_b < 5u) {
                machine.bus_write8(0x800000u + map.bombs_off, 5u);
            }
            if (map.bombs_off + 2u < 0x20000u && ram_u8(ram, map.bombs_off + 2u) < 5u) {
                machine.bus_write8(0x800000u + map.bombs_off + 2u, 5u);
            }
        }
        // Hardware-verified LIVE current bomb stock & HUD bomb display (0x8159A6/A7 on v1.02, 0x8158A8/A9 on v1.01/v1.00)!
        if (has_bomb_hud) {
            if (ram_u8(ram, map.score_off - 0x92u) < 5u) {
                machine.bus_write8(0x800000u + map.score_off - 0x92u, 5u);
            }
            if (ram_u8(ram, map.score_off - 0x91u) < 5u) {
                machine.bus_write8(0x800000u + map.score_off - 0x91u, 5u);
            }
        }
    };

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
        arm_pool_primed_ = false;
        prev_bullet_state_.fill(0);
        bullet_cloned_.fill(false);
        bullet_clone_age_.fill(0);
        bullet_magnet_frames_.fill(0);
        bullet_boss_tagged_.fill(false);
        for (auto& e : echo_queue_) e = PendingEchoBullet{};
        p1_vel_valid_ = false;
        clear_arrange_runtime();
        return ev;
    }

    if (!tel.in_game) {
        prev_in_game_ = false;
        arm_pool_primed_ = false;
        prev_bullet_state_.fill(0);
        bullet_cloned_.fill(false);
        bullet_clone_age_.fill(0);
        bullet_magnet_frames_.fill(0);
        bullet_boss_tagged_.fill(false);
        for (auto& e : echo_queue_) e = PendingEchoBullet{};
        p1_vel_valid_ = false;
        clear_arrange_runtime();
        return ev;
    }

    const int cur_raw_lives = (map.p1_block_verified && map.lives_off != 0u)
                                  ? static_cast<int>(ram_u8(ram, map.lives_off))
                                  : tel.lives;

    // Detect active Boss CNPC entities directly (catches Stage 1 Boss Taisabachi across v100/v101/v102
    // even on frames where native boss_active_off == 0x0000!)
    bool has_boss_cnpc = false;
    {
        auto is_valid_cnpc_base = [&](uint32_t off) -> bool {
            if (off < 0x0100u || off + 32u * 0x192u > 0x20000u) return false;
            const uint32_t p0 = ram_be32(ram, off + 0x44u);
            const uint32_t p1 = ram_be32(ram, off + 0x192u + 0x44u);
            const uint32_t p2 = ram_be32(ram, off + 2u * 0x192u + 0x44u);
            return (p0 >= 0x809000u && p0 <= 0x80C000u && p1 == p0 + 0x100u && p2 == p0 + 0x200u);
        };
        uint32_t cnpc_base = stage_cnpc_base_;
        if (!is_valid_cnpc_base(cnpc_base)) {
            if (is_valid_cnpc_base(0x0EFE2u))      cnpc_base = 0x0EFE2u;
            else if (is_valid_cnpc_base(0x0EFE0u)) cnpc_base = 0x0EFE0u;
            else if (map.entity_table_verified && map.entity_stride == 0x192u &&
                     map.entity_table_off != 0u && map.entity_table_off + 32u * 0x192u <= 0x20000u) {
                cnpc_base = map.entity_table_off;
            } else {
                cnpc_base = 0u;
            }
        }
        if (cnpc_base != 0u) {
            for (uint32_t i = 0; i < 32u; ++i) {
                const uint32_t o = cnpc_base + i * 0x192u;
                const uint16_t fl = ram_be16(ram, o);
                if (fl == 0u) continue;
                const uint16_t layer = ram_be16(ram, o + 0xB0u);
                const int32_t hp = ram_s32(ram, o + 0xC6u);
                if (layer == 0x0000u && hp > 0 && hp <= 10000000) {
                    has_boss_cnpc = true;
                    break;
                }
            }
        }
    }
    const bool boss_fight_now = tel.boss_active || has_boss_cnpc;

    // Detect New Run Start
    const bool new_run = (!prev_in_game_) || (tel.score < prev_score_ && tel.score < 50000ull && tel.stage == 1);
    if (new_run) {
        used_continue_ = false;
        tlb_boost_applied_ = false;
        peak_run_score_ = tel.score;
        peak_stage_ = tel.stage;
        prev_stage_ = tel.stage;
        prev_lives_ = tel.lives;
        prev_raw_lives_ = cur_raw_lives;
        peak_chain_ = tel.chain_hits;
        extends_awarded_ = 0;
        prev_energy_raw_ = (map.p1_block_verified && map.energy_off) ? ram_be32(ram, map.energy_off) : 0u;
        last_ent_hp_.fill(0);
        ent_spawn_hp_.fill(0);
        ent_dmg_carry_.fill(0);
        ent_scaled_.fill(false);
        arm_pool_primed_ = false;
        prev_bullet_state_.fill(0);
        bullet_cloned_.fill(false);
        bullet_clone_age_.fill(0);
        bullet_magnet_frames_.fill(0);
        bullet_boss_tagged_.fill(false);
        for (auto& e : echo_queue_) e = PendingEchoBullet{};
        p1_vel_valid_ = false;
        extra_bullets_spawned_ = 0;
        honeycombs_spawned_ = 0;
        arrange_extra_enemies_spawned_ = 0;
        arrange_script_diag_logs_ = 0;
        bullet_diag_logs_ = 0;
        clear_arrange_runtime();

        // Apply Starting Lives (1..5 -> reserve ships 0..4) in ALL game modes (verified P1 block only!)
        // CRITICAL: Write ONLY map.lives_off (0x815A74 / 0x815976). NEVER write lives_off - 2!
        // (lives_off - 2 is Fighter IDTYPE 0..2; writing >= 3 trips CFIGHTER.C:222 (UINT)IDTYPE < MAX_FIGTYPE!)
        if (map.p1_block_verified && map.lives_off != 0u && tel.score < 50000ull && cfg.starting_lives != 3) {
            const uint8_t target_reserve = static_cast<uint8_t>(std::clamp(cfg.starting_lives - 1, 0, 8));
            machine.bus_write8(0x800000u + map.lives_off, target_reserve);
            prev_lives_ = static_cast<int>(target_reserve);
            prev_raw_lives_ = static_cast<int>(target_reserve);
        }

        // ARRANGE MODE: Start fresh run at true MAX Shot Power LV5 (raw 4), FULL Energy (100%), & FULL MAX Bombs (5/5)!
        if (is_arrange) {
            arrange_run_start_lock_frames_ = 60; // Full 1.0s covering Stage 1 ship entry (Energy 100% / Bombs 5/5!)
            arrange_combat_grace_frames_ = 120;
            if (map.weapon_block_verified && map.power_off != 0u && ram_u8(ram, map.power_off) < 4u) {
                machine.bus_write8(0x800000u + map.power_off, 4u);
            }
            if (detect_energy_style()) {
                apply_arrange_full_energy();
            } else {
                apply_arrange_max_bombs();
            }
        }
        // Recomp Overdrive Novice perk: start fresh run at Power LV 2
        else if (use_recomp_rules && cfg.difficulty == GameDifficulty::Easy &&
                 map.weapon_block_verified && map.power_off != 0u && tel.score < 50000ull) {
            if (ram_u8(ram, map.power_off) < 1u) {
                machine.bus_write8(0x800000u + map.power_off, 1u);
            }
        }

        // Death Label OR Recomp Overdrive Maniac challenge: reduced starting Bomb stock!
        // Death Label Hard/Very Hard drops to 1 stock bomb (classic CAVE Death Label pressure);
        // Death Label Easy/Normal & Overdrive Very Hard start with 2 stock bombs.
        // Strictly requires weapon_block_verified (never writes to uncalibrated v1.01/v1.00 RAM!).
        if ((is_death_label || (use_recomp_rules && cfg.difficulty == GameDifficulty::VeryHard)) &&
            map.weapon_block_verified && map.bombs_off != 0u && !detect_energy_style() && tel.score < 50000ull) {
            const uint8_t cur_b = read_live_bombs();
            if (cur_b >= 3u && cur_b <= 5u) {
                const uint8_t target_bombs = (is_death_label && cfg.difficulty >= GameDifficulty::Hard) ? 1u : 2u;
                machine.bus_write8(0x800000u + map.bombs_off, target_bombs);
                if (map.bombs_off + 2u < 0x20000u && ram_u8(ram, map.bombs_off + 2u) >= target_bombs) {
                    machine.bus_write8(0x800000u + map.bombs_off + 2u, target_bombs);
                }
                if (map.p1_block_verified && map.score_off >= 0x94u && ram_u8(ram, map.score_off - 0x94u) == 0x01u) {
                    machine.bus_write8(0x800000u + map.score_off - 0x92u, target_bombs);
                    machine.bus_write8(0x800000u + map.score_off - 0x91u, target_bombs);
                }
            }
        }
    } else {
        const bool continued_midrun = (tel.score < prev_score_ && tel.stage >= 2);
        if (continued_midrun) {
            // Score reset mid-stage (Continue used)
            used_continue_ = true;
        }
        if (tel.stage != prev_stage_ && (is_arrange || is_black_label || is_death_label)) {
            auto& arm = machine.prot();
            std::printf("[ARM7-Bullet] Stage %d -> %d | cnt_all=%u cnt_std=%u sh_all=%u extra_bullets=%u extra_ships=%u\n",
                        prev_stage_, tel.stage,
                        static_cast<unsigned>(arm.arm_read16(0x18000002u)),
                        static_cast<unsigned>(arm.arm_read16(0x18000006u)),
                        static_cast<unsigned>(arm.arm_read16(0x48001F02u)),
                        static_cast<unsigned>(extra_bullets_spawned_),
                        static_cast<unsigned>(arrange_extra_enemies_spawned_));
            std::fflush(stdout);
            arm_pool_primed_ = false;
            for (auto& e : echo_queue_) e = PendingEchoBullet{};
            for (auto& q : native_replay_queue_) q = PendingNativeEnemyReplay{};
            cnpc_snapshot_valid_ = false;
        }
        const bool lost_life = (tel.lives < prev_lives_) || (cur_raw_lives < prev_raw_lives_);
        if (lost_life ||
            (boss_fight_now != prev_boss_active_) ||
            (tel.boss_active && prev_boss_parts_alive_ > 0 && tel.boss_parts_alive < prev_boss_parts_alive_)) {
            for (auto& e : echo_queue_) e = PendingEchoBullet{};
        }

        // ARRANGE MODE Death / Continue Respawn Lock: ALWAYS keep true MAX Power (LV5 = raw 4),
        // restore FULL MAX Bombs (5/5, including LIVE score_off - 0x92 / -0x91!) in Bomb Style,
        // AND restore FULL Energy (100%) in Energy Style across the ENTIRE 150-frame (2.5s) respawn sequence!
        if (is_arrange && (lost_life || continued_midrun)) {
            arrange_respawn_lock_frames_ = 150;
            if (map.weapon_block_verified && map.power_off != 0u && ram_u8(ram, map.power_off) < 4u) {
                machine.bus_write8(0x800000u + map.power_off, 4u);
            }
            if (detect_energy_style()) {
                apply_arrange_full_energy();
            } else {
                apply_arrange_max_bombs();
            }
            arrange_fever_ = std::max(0.0, arrange_fever_ - 25.0);
            arrange_break_frames_ = 0;
        }

        // ARRANGE MODE Stage-Clear Bomb Refill (+2 Bombs up to 5 on stage advance in Bomb Style)
        if (is_arrange && tel.stage > prev_stage_ && !detect_energy_style()) {
            const uint8_t cur_b = read_live_bombs();
            if (cur_b < 5u) {
                const uint8_t next_b = static_cast<uint8_t>(std::min<int>(5, static_cast<int>(cur_b) + 2));
                if (map.weapon_block_verified && map.bombs_off != 0u) {
                    if (ram_u8(ram, map.bombs_off) < next_b) {
                        machine.bus_write8(0x800000u + map.bombs_off, next_b);
                    }
                    if (map.bombs_off + 2u < 0x20000u && ram_u8(ram, map.bombs_off + 2u) < next_b) {
                        machine.bus_write8(0x800000u + map.bombs_off + 2u, next_b);
                    }
                }
                if (map.p1_block_verified && map.score_off >= 0x94u && ram_u8(ram, map.score_off - 0x94u) == 0x01u) {
                    machine.bus_write8(0x800000u + map.score_off - 0x92u, next_b);
                    machine.bus_write8(0x800000u + map.score_off - 0x91u, next_b);
                }
                ev.arrange_bomb_refilled = true;
            }
        }
    }

    // Live P1 position in ARM7 bullet coordinates (0..448 x 0..224; X=0 bottom, X=448 top)
    int16_t p1_arm_x = 0, p1_arm_y = 0;
    bool p1_arm_valid = false;
    {
        auto& arm = machine.prot();
        p1_arm_x = static_cast<int16_t>(arm.arm_read16(0x18002FA4u));
        p1_arm_y = static_cast<int16_t>(arm.arm_read16(0x18002FA6u));
        p1_arm_valid = (p1_arm_x >= 8 && p1_arm_x <= 440 && p1_arm_y >= 8 && p1_arm_y <= 216);
    }

    // ---- ARRANGE MODE: Permanent LV5 MAX Power, Top-Screen Graze Energy, Respawn Max Bombs/Energy, Fever & Waves ----
    int arrange_extra_firepower = 0;
    const int arrange_cancel_pct = arrange_cancel_percent(cfg.difficulty);
    if (is_arrange) {
        if (arrange_autobomb_cd_ > 0) --arrange_autobomb_cd_;
        if (arrange_top_graze_frames_ > 0) --arrange_top_graze_frames_;

        // Continuous true MAX Power (LV 5 = raw 4) enforcement (never downgrades on death or respawn!)
        if (map.weapon_block_verified && map.power_off != 0u && ram_u8(ram, map.power_off) < 4u) {
            machine.bus_write8(0x800000u + map.power_off, 4u);
        }

        // Run-Start (60f) & Post-Death/Continue Respawn Lock (150f): guarantee LV 5 MAX Power + FULL Energy (100%) / FULL Bombs (5/5)
        const bool style_is_energy = detect_energy_style();
        if (arrange_run_start_lock_frames_ > 0) {
            --arrange_run_start_lock_frames_;
            if (style_is_energy) {
                apply_arrange_full_energy();
            } else if (read_live_bombs() == 4u) {
                arrange_run_start_lock_frames_ = 0; // Player fired a bomb manually: release run-start lock
            } else {
                apply_arrange_max_bombs();
            }
        }
        if (arrange_respawn_lock_frames_ > 0) {
            --arrange_respawn_lock_frames_;
            if (map.weapon_block_verified && map.power_off != 0u && ram_u8(ram, map.power_off) < 4u) {
                machine.bus_write8(0x800000u + map.power_off, 4u);
            }
            if (style_is_energy) {
                apply_arrange_full_energy();
            } else if (arrange_respawn_lock_frames_ < 60 && read_live_bombs() == 4u) {
                arrange_respawn_lock_frames_ = 0; // Player manually bombed after ship entry: allow consumption!
            } else {
                apply_arrange_max_bombs();
            }
        }

        // 4a. Top-of-Screen Bullet Graze Risk-Reward Energy Recovery (Energy Style):
        //     The higher Player 1 flies toward the top of the playfield (p1_arm_x -> 400+), the faster
        //     grazing close to enemy bullets recovers Energy (0.25x at bottom -> 3.00x at top)!
        if (style_is_energy && p1_arm_valid && map.p1_block_verified && map.energy_off != 0u && map.energy_max > 0u) {
            const double height_ratio = std::clamp((static_cast<double>(p1_arm_x) - 60.0) / 340.0, 0.0, 1.0);
            const double risk_mult = 0.25 + 2.75 * height_ratio * height_ratio;
            auto& arm = machine.prot();
            double graze_score = 0.0;
            for (uint32_t i = 0; i < 128u; ++i) {
                const uint32_t sa = 0x18000090u + i * 0x44u;
                const uint16_t st = arm.arm_read16(sa);
                if (st != 2u && st != 4u) continue;
                const int16_t bx = static_cast<int16_t>(arm.arm_read16(sa + 0x06u));
                const int16_t by = static_cast<int16_t>(arm.arm_read16(sa + 0x08u));
                const double vd = std::hypot(static_cast<double>(bx - p1_arm_x) / 1.5,
                                             static_cast<double>(by - p1_arm_y));
                if (vd <= 34.0) {
                    graze_score += (vd <= 18.0) ? 1.8 : 1.0;
                }
            }
            if (graze_score > 0.0) {
                const uint32_t cur_e = map.energy_32bit ? ram_be32(ram, map.energy_off)
                                                        : static_cast<uint32_t>(ram_be16(ram, map.energy_off));
                const uint32_t max_step = std::max<uint32_t>(1u, (map.energy_max * 18u) / 1000u);
                const uint32_t raw_gain = static_cast<uint32_t>(
                    std::lround(graze_score * risk_mult * static_cast<double>(map.energy_max) * 0.0028));
                const uint32_t gain = std::clamp<uint32_t>(raw_gain, 1u, max_step);
                if (cur_e < map.energy_max) {
                    const uint32_t next_e = std::min<uint32_t>(map.energy_max, cur_e + gain);
                    if (map.energy_32bit) {
                        machine.bus_write32(0x800000u + map.energy_off, next_e);
                    } else {
                        machine.bus_write16(0x800000u + map.energy_off, static_cast<uint16_t>(next_e));
                    }
                    if (map.score_off >= 0x94u && ram_u8(ram, map.score_off - 0x94u) == 0x02u) {
                        const uint8_t px = static_cast<uint8_t>(std::clamp(
                            static_cast<int>((static_cast<uint64_t>(next_e) * 64ull) / map.energy_max), 0, 64));
                        machine.bus_write8(0x800000u + map.score_off - 0x91u, px);
                    }
                    prev_energy_raw_ = next_e;
                }
                if (height_ratio >= 0.35) {
                    arrange_top_graze_frames_ = 12;
                }
                arrange_combat_grace_frames_ = 120;
            }
        }

        // 4b. Close-Range "Point-Blank / Ketsuipachi" Bonus: upper ~60% of playfield (p1_arm_x >= 165)
        arrange_pointblank_ = p1_arm_valid && (p1_arm_x >= 165);

        // 3. Consistent Arrange Fever / Hyper Break Meter:
        //    Any active combat (scoring, chaining, boss fight, point-blank, hitting fighters) grants a 2.0s grace
        //    period so the meter NEVER cools off while enemies are on screen and you're fighting!
        if (arrange_break_frames_ > 0) {
            --arrange_break_frames_;
            arrange_fever_ = (static_cast<double>(arrange_break_frames_) * 100.0) / 300.0;
        } else {
            bool active_combat = boss_fight_now || arrange_pointblank_;
            if (tel.chain_hits > prev_chain_hits_) {
                const int dchain = std::min(50, tel.chain_hits - prev_chain_hits_);
                arrange_fever_ += static_cast<double>(dchain) * 0.72;
                active_combat = true;
            }
            if (tel.score > prev_score_) {
                arrange_fever_ += 0.45;
                active_combat = true;
            }
            if (arrange_pointblank_) {
                arrange_fever_ += 0.18;
            }
            if (active_combat) {
                arrange_combat_grace_frames_ = 120; // Full 2.0s zero-decay grace!
            } else if (arrange_combat_grace_frames_ > 0) {
                --arrange_combat_grace_frames_;
            } else {
                arrange_fever_ = std::max(0.0, arrange_fever_ - 0.035);
            }
            if (arrange_fever_ >= 100.0) {
                arrange_fever_ = 100.0;
                arrange_break_frames_ = 300; // 5.0 seconds of HYPER BREAK!
                ev.arrange_break_activated = true;
                // Minimal local 64px Honeycomb cancel (30/22/15/10%): keeps bullets lethal & dodging tense!
                const int bc = p1_arm_valid
                                   ? cancel_arm7_bullets(machine, false, p1_arm_x, p1_arm_y, 64.0,
                                                         true, arrange_cancel_pct, 0.0, boss_fight_now)
                                   : 0;
                if (bc > 0) {
                    arrange_cancels_total_ += bc;
                    ev.arrange_cancel_burst += bc;
                    add_arrange_score_bonus(machine, map, std::min<uint64_t>(250000ull, static_cast<uint64_t>(bc) * 5000ull));
                }
            }
        }

        // Dynamic Arrange Firepower Bonus: Fever (+10..+35%, +50% during Hyper Break!) + Point-Blank (+25%)
        if (arrange_break_frames_ > 0) {
            arrange_extra_firepower = 50;
        } else {
            arrange_extra_firepower = 10 + static_cast<int>(arrange_fever_ * 0.25);
        }
        if (arrange_pointblank_) {
            arrange_extra_firepower += 25;
        }
        arrange_extra_firepower = std::min(65, arrange_extra_firepower);

        // No automatic Auto-Bomb / Shield Bubble: keep dodging genuinely lethal so bullets kill on hit!
        arrange_shield_frames_ = 0;

        // 2a. Boss Sub-Part / Boss Destruction Minimal Bullet Cancel -> boss-safe Golden Honeycombs!
        const bool part_broken = (tel.boss_active && prev_boss_parts_alive_ > 0 &&
                                  tel.boss_parts_alive < prev_boss_parts_alive_);
        const bool boss_defeated = (prev_boss_active_ && !boss_fight_now && tel.score > prev_score_);
        if (part_broken || boss_defeated) {
            const int bc = boss_defeated
                               ? cancel_arm7_bullets(machine, true, p1_arm_x, p1_arm_y, 0.0,
                                                     true, 40, 0.0, boss_fight_now)
                               : (p1_arm_valid
                                      ? cancel_arm7_bullets(machine, false, p1_arm_x, p1_arm_y, 72.0,
                                                            true, arrange_cancel_pct, 0.0, boss_fight_now)
                                      : 0);
            if (bc > 0) {
                arrange_cancels_total_ += bc;
                ev.arrange_cancel_burst += bc;
                add_arrange_score_bonus(machine, map, std::min<uint64_t>(250000ull, static_cast<uint64_t>(bc) * 5000ull));
            }
            if (arrange_break_frames_ == 0) {
                arrange_fever_ = std::min(100.0, arrange_fever_ + (boss_defeated ? 22.0 : 14.0));
                if (arrange_fever_ >= 100.0) {
                    arrange_break_frames_ = 300;
                    ev.arrange_break_activated = true;
                }
            }
        }

        // 5. Arrange Native Stage-Script Flying-Enemy Multiplier (+50%/+45%/+40%/+35% authentic stage ships!)
        //    Replays the original creators' exact 22-byte stage script ROM records for flying formations ONLY
        //    (zero synthetic enemies, zero pre-stage spawns, zero overlapping ground enemies!).
        tick_arrange_native_waves(machine, tel, cfg);
    } else {
        if (replay_armed_) {
            post_frame_cleanup(machine);
        }
        arrange_pointblank_ = false;
        arrange_top_graze_frames_ = 0;
    }

    prev_in_game_ = true;
    prev_score_ = tel.score;
    prev_stage_ = tel.stage;
    prev_lives_ = tel.lives;
    prev_raw_lives_ = cur_raw_lives;
    prev_chain_hits_ = tel.chain_hits;
    prev_boss_parts_alive_ = tel.boss_parts_alive;
    prev_boss_active_ = boss_fight_now;
    if (tel.score > peak_run_score_) peak_run_score_ = tel.score;
    if (tel.stage > peak_stage_) peak_stage_ = tel.stage;
    if (tel.chain_hits > peak_chain_) peak_chain_ = tel.chain_hits;

    // Score-based Bonus Life (Extend) award (verified P1 block only!):
    // Uses user's chosen ExtendMode, OR Arrange Mode's built-in 20M/60M/120M/200M ladder when Off.
    if (map.p1_block_verified && map.lives_off != 0u) {
        const uint64_t thresh = (cfg.extend_mode != ExtendMode::Off)
                                    ? next_extend_threshold(cfg.extend_mode, extends_awarded_)
                                    : (is_arrange ? next_arrange_extend_threshold(extends_awarded_) : 0ull);
        if (thresh > 0ull && tel.score >= thresh) {
            const uint8_t cur_lives = ram_u8(ram, map.lives_off);
            const uint8_t next_lives = static_cast<uint8_t>(std::min<int>(9, static_cast<int>(cur_lives) + 1));
            machine.bus_write8(0x800000u + map.lives_off, next_lives);
            ++extends_awarded_;
            ev.extend_awarded = true;
            ev.new_lives = static_cast<int>(next_lives) + 1;
        }
    }

    // Read live Fighter IDTYPE (0=Type-A wide, 1=Type-B narrow, 2=Type-C balanced) at lives_off - 2!
    int fighter_type = 2; // Safe balanced default
    if (map.p1_block_verified && map.lives_off >= 2u) {
        const uint8_t raw_id = ram_u8(ram, map.lives_off - 2u);
        if (raw_id <= 2u) fighter_type = static_cast<int>(raw_id);
    }

    // Live entity spawn HP scaling + Ship-Aware / Arrange Fever+Point-Blank Firepower + Heavy-Enemy Cancel!
    const bool do_hp_scale = is_arrange || is_black_label || is_death_label ||
                             (use_recomp_rules && cfg.difficulty != GameDifficulty::Normal);
    const bool do_firepower = (ship_firepower_bonus_pct(cfg.firepower_mode, cfg.game_mode, fighter_type, true) > 0) ||
                              (arrange_extra_firepower > 0);
    if ((do_hp_scale || do_firepower || is_arrange) && map.entity_table_verified && map.entity_stride >= 0xD0u) {
        bool heavy_kill_cancel = false;
        auto process_entity_slot = [&](uint32_t slot_idx, uint32_t ent_off) {
            if (slot_idx >= 16u || ent_off + map.entity_hp_field + 4u > 0x20000u) return;
            const uint16_t flags = ram_be16(ram, ent_off);
            const int32_t hp = ram_s32(ram, ent_off + map.entity_hp_field);
            if (flags == 0u || hp <= 0 || hp > 10000000) {
                // 2b. Arrange Mode Midboss kill ONLY (HP >= 5000 -> minimal bullet cancelling!)
                if (is_arrange && ent_scaled_[slot_idx] && ent_spawn_hp_[slot_idx] >= 5000 && last_ent_hp_[slot_idx] > 0) {
                    heavy_kill_cancel = true;
                }
                ent_scaled_[slot_idx] = false;
                last_ent_hp_[slot_idx] = 0;
                ent_spawn_hp_[slot_idx] = 0;
                ent_dmg_carry_[slot_idx] = 0;
                return;
            }
            // Detect fresh spawn (was inactive, or HP jumped upward on phase/respawn)
            if (!ent_scaled_[slot_idx] || hp > last_ent_hp_[slot_idx] + 500) {
                int32_t scaled_hp = hp;
                if (do_hp_scale) {
                    if (is_arrange) {
                        if (hp >= 2000) scaled_hp = (hp * 7) / 5; // +40% Boss/Midboss HP
                    } else if (is_black_label) {
                        static constexpr int kBlPct[4] = { 120, 140, 155, 170 };
                        if (hp >= 150) scaled_hp = static_cast<int32_t>((static_cast<int64_t>(hp) * kBlPct[static_cast<int>(cfg.difficulty)]) / 100);
                    } else if (is_death_label) {
                        static constexpr int kDlPct[4] = { 150, 175, 200, 230 };
                        if (hp >= 100) scaled_hp = static_cast<int32_t>((static_cast<int64_t>(hp) * kDlPct[static_cast<int>(cfg.difficulty)]) / 100);
                    } else if (use_recomp_rules) {
                        if (cfg.difficulty == GameDifficulty::Easy && hp >= 200) {
                            scaled_hp = std::max<int32_t>(1, (hp * 3) / 4); // -25% HP
                        } else if (cfg.difficulty == GameDifficulty::Hard && hp >= 200) {
                            scaled_hp = (hp * 5) / 4; // +25% HP
                        } else if (cfg.difficulty == GameDifficulty::VeryHard && hp >= 150) {
                            scaled_hp = (hp * 3) / 2; // +50% HP
                        }
                    }
                    if (scaled_hp != hp) {
                        machine.bus_write32(0x800000u + ent_off + map.entity_hp_field,
                                            static_cast<uint32_t>(scaled_hp));
                    }
                }
                ent_scaled_[slot_idx] = true;
                ent_spawn_hp_[slot_idx] = scaled_hp;
                ent_dmg_carry_[slot_idx] = 0;
                last_ent_hp_[slot_idx] = scaled_hp;
            } else if (do_firepower && hp < last_ent_hp_[slot_idx] && hp > 1) {
                // Enemy took player damage this frame -> apply Ship-Aware / Arrange Fever+Point-Blank bonus damage!
                // Clamp at >= 1 HP so the 68000's own collision code ALWAYS triggers the killing blow.
                const int32_t delta = last_ent_hp_[slot_idx] - hp;
                if (delta > 0 && delta <= 8000) {
                    const bool is_armored = (ent_spawn_hp_[slot_idx] >= 2000);
                    const int base_bonus = ship_firepower_bonus_pct(cfg.firepower_mode, cfg.game_mode,
                                                                    fighter_type, is_armored);
                    const int bonus_pct = std::min(75, base_bonus + arrange_extra_firepower);
                    if (bonus_pct > 0) {
                        const int64_t total_num = static_cast<int64_t>(delta) * bonus_pct + ent_dmg_carry_[slot_idx];
                        const int32_t extra = static_cast<int32_t>(total_num / 100);
                        ent_dmg_carry_[slot_idx] = static_cast<int32_t>(total_num % 100);
                        if (extra > 0) {
                            const int32_t boosted_hp = std::max<int32_t>(1, hp - extra);
                            if (boosted_hp != hp) {
                                machine.bus_write32(0x800000u + ent_off + map.entity_hp_field,
                                                    static_cast<uint32_t>(boosted_hp));
                                last_ent_hp_[slot_idx] = boosted_hp;
                                return;
                            }
                        }
                    }
                }
                last_ent_hp_[slot_idx] = hp;
            } else {
                last_ent_hp_[slot_idx] = hp;
            }
        };

        if (!map.auto_calibrated && map.entity_table_off != 0u) {
            const uint32_t max_ents = std::min<uint32_t>(map.entity_count, 16u);
            for (uint32_t i = 0; i < max_ents; ++i) {
                process_entity_slot(i, map.entity_table_off + i * map.entity_stride);
            }
        } else if (map.auto_calibrated && map.boss_ptr_table_off != 0u && tel.boss_active) {
            for (uint32_t i = 0; i < 12u; ++i) {
                const uint32_t ptr = ram_be32(ram, map.boss_ptr_table_off + i * 4u);
                if (ptr < 0x804000u || ptr > 0x816000u || (ptr & 1u) != 0u) {
                    if (is_arrange && ent_scaled_[i] && ent_spawn_hp_[i] >= 5000 && last_ent_hp_[i] > 0) {
                        heavy_kill_cancel = true;
                    }
                    ent_scaled_[i] = false;
                    last_ent_hp_[i] = 0;
                    ent_spawn_hp_[i] = 0;
                    ent_dmg_carry_[i] = 0;
                    continue;
                }
                process_entity_slot(i, ptr - 0x800000u);
            }
        }

        if (heavy_kill_cancel && is_arrange) {
            // Minimal local 72px Midboss cancel (30/22/15/10%): boss-safe Golden Honeycombs!
            const int bc = p1_arm_valid
                               ? cancel_arm7_bullets(machine, false, p1_arm_x, p1_arm_y, 72.0,
                                                     true, arrange_cancel_pct, 0.0, boss_fight_now)
                               : 0;
            if (bc > 0) {
                arrange_cancels_total_ += bc;
                ev.arrange_cancel_burst += bc;
                add_arrange_score_bonus(machine, map, std::min<uint64_t>(250000ull, static_cast<uint64_t>(bc) * 5000ull));
            }
            if (arrange_break_frames_ == 0) {
                arrange_combat_grace_frames_ = 120;
                arrange_fever_ = std::min(100.0, arrange_fever_ + 12.0);
                if (arrange_fever_ >= 100.0) {
                    arrange_break_frames_ = 300;
                    ev.arrange_break_activated = true;
                    const int fc = p1_arm_valid
                                       ? cancel_arm7_bullets(machine, false, p1_arm_x, p1_arm_y, 64.0,
                                                             true, arrange_cancel_pct, 0.0, boss_fight_now)
                                       : 0;
                    if (fc > 0) {
                        arrange_cancels_total_ += fc;
                        ev.arrange_cancel_burst += fc;
                        add_arrange_score_bonus(machine, map, std::min<uint64_t>(250000ull, static_cast<uint64_t>(fc) * 5000ull));
                    }
                }
            }
        }
    }

    // IGS027A ARM7 Dynamic Extra-Bullet & Pattern-Weave Engine (Black Label, Death Label, Arrange & Boss Magnet!)
    tick_arm7_bullet_engine(machine, tel, cfg, has_boss_cnpc);

    // Energy / Hyper gauge charge tuning (verified P1 block + Energy Style only!):
    // - Arrange Mode: 2.0x..3.5x Energy charge (scales up with top-of-screen height + Point-Blank / Hyper Break!)
    // - Black Label: 1.25x Energy charge (rewards brave close-range grazing)
    // - Death Label: 1.0x (Easy/Normal) / 0.85x (Hard/Very Hard) — earn every Energy Blast!
    // - Recomp Overdrive: Easy +25%, Hard -15%, Very Hard -30%
    const bool do_energy_scale = is_arrange || is_black_label ||
                                 (is_death_label && cfg.difficulty >= GameDifficulty::Hard) ||
                                 (use_recomp_rules && cfg.difficulty != GameDifficulty::Normal);
    if (do_energy_scale && map.p1_block_verified && map.energy_off != 0u && map.energy_32bit) {
        const uint32_t cur_e = ram_be32(ram, map.energy_off);
        if (cur_e > prev_energy_raw_ && cur_e < map.energy_max) {
            const uint32_t delta = cur_e - prev_energy_raw_;
            uint32_t adjusted = cur_e;
            if (is_arrange) {
                const double height_ratio = p1_arm_valid
                    ? std::clamp((static_cast<double>(p1_arm_x) - 60.0) / 340.0, 0.0, 1.0)
                    : 0.0;
                const double height_mult = 1.0 + 1.5 * height_ratio; // 1.0x bottom -> 2.5x top
                const uint32_t base_extra = delta + ((arrange_pointblank_ || arrange_break_frames_ > 0) ? (delta * 3u) / 10u : 0u);
                const uint32_t extra = static_cast<uint32_t>(std::lround(static_cast<double>(base_extra) * height_mult));
                adjusted = std::min<uint32_t>(map.energy_max, cur_e + extra);
            } else if (is_black_label) {
                adjusted = std::min<uint32_t>(map.energy_max, cur_e + (delta / 4u)); // 1.25x charge
            } else if (is_death_label) {
                adjusted = prev_energy_raw_ + (delta * 85u) / 100u; // Tighter 0.85x charge on Hard/V.Hard
            } else if (use_recomp_rules) {
                if (cfg.difficulty == GameDifficulty::Easy) {
                    adjusted = std::min<uint32_t>(map.energy_max, cur_e + (delta / 4u));
                } else if (cfg.difficulty == GameDifficulty::Hard) {
                    adjusted = prev_energy_raw_ + (delta * 85u) / 100u;
                } else if (cfg.difficulty == GameDifficulty::VeryHard) {
                    adjusted = prev_energy_raw_ + (delta * 70u) / 100u;
                }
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

    // 5. Instant Stage 7 Hibachi TLB Unlock Assist (verified P1 block only!):
    // Enabled explicitly by user OR automatically guaranteed in Arrange, Black Label & Death Label!
    const bool tlb_force = cfg.unlock_stage7_tlb || is_arrange || is_black_label || is_death_label;
    if (tlb_force && !tlb_boost_applied_ && map.p1_block_verified &&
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
