#pragma once

#include "ddp2/hw/pgm_machine.h"
#include "ddp2/qol.h"
#include "ddp2/rom_manifest.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

/// Metadata inspected quickly from a `.ddp2state` file header + filesystem timestamp.
struct StateSlotMeta {
    bool        exists = false;
    uint64_t    frame_count = 0;
    uint32_t    payload_size = 0;
    std::string timestamp_str; // e.g. "2026-12-10 19:05" or "Saved"
};

/// 68000 Main RAM offset map (offsets relative to 0x800000, range 0x00000..0x1FFFF).
/// Zero means unmapped/uncalibrated for a given field.
struct Ddp2RamMap {
    bool     calibrated = false;
    uint32_t score_off = 0;       // 32-bit BE (or BCD if score_bcd=true)
    bool     score_bcd = false;
    uint32_t hiscore_off = 0;     // 32-bit BE
    uint32_t stage_off = 0;       // 8-bit or 16-bit (0-based or 1-based -> stage_offset_add)
    int      stage_base = 1;      // Add to raw byte to get 1..7
    uint32_t power_off = 0;       // 8-bit (0..3 -> Lv 1..4)
    uint32_t lives_off = 0;       // 8-bit
    uint32_t bombs_off = 0;       // 8-bit (0..5)
    uint32_t energy_off = 0;      // 16-bit energy gauge (0..energy_max)
    uint32_t energy_max = 100;
    uint32_t chain_off = 0;       // 16-bit hit counter
    uint32_t boss_hp_off = 0;     // 16-bit current boss/midboss HP
    uint32_t boss_max_hp_off = 0; // 16-bit max HP (if 0, tracked dynamically from peak HP!)
};

/// Persisted All-Time High Score & Per-Stage Personal Best records (`<set>_records.ini`).
struct Ddp2StageRecords {
    static constexpr int kNumStages = 7; // Stages 1..6 + Stage 7 (True Last Boss)
    uint64_t all_time_high_score = 0;
    std::array<uint64_t, kNumStages> stage_best_score{};

    // Live run tracking (reset on new run / stage transition)
    int      active_stage = 1; // 1..7
    uint64_t stage_start_score = 0;
    uint64_t current_stage_score = 0;
    uint64_t current_total_score = 0;
    uint64_t prev_total_score = 0;
};

/// Real-time gameplay & hardware snapshot rendered into the M2-style sidebars.
struct Ddp2LiveTelemetry {
    bool     ram_calibrated = false;
    uint64_t score = 0;
    uint64_t hiscore = 0;
    int      stage = 1;            // 1..7
    int      power_level = 1;      // 1..4 (DDP2 has a 4-level shot/laser power system)
    int      power_to_max = 3;     // 4 - power_level
    int      lives = 3;
    int      bombs = 3;            // Max 5 in Bomb Type
    int      energy_pct = 0;       // 0..100%
    int      chain_hits = 0;
    bool     boss_active = false;
    int      boss_hp = 0;
    int      boss_max_hp = 0;
    int      boss_hp_pct = 0;      // 0..100%

    // Always-available hardware telemetry
    int      sprite_count = 0;
    int      active_voices = 0;
    double   fps = 0.0;
    double   native_ratio = 0.0;
    bool     is_native = false;
};

/// Official DoDonPachi II: Bee Storm stage titles (Stages 1..7).
const char* ddp2_stage_name(int stage_1_to_7);

/// Fast header-only inspection of a `.ddp2state` slot file.
bool inspect_state_slot(const std::filesystem::path& path, StateSlotMeta& out);

/// Extract raw 128 KB 68000 Main RAM from a saved `.ddp2state` file (for RAM diff calibration).
bool extract_state_mainram(const std::filesystem::path& path, std::array<uint8_t, 0x20000>& out_ram);

/// Load per-version RAM map from optional `<rom_dir>/ddp2_rammap.ini` (returns default uncalibrated map if absent).
Ddp2RamMap load_ddp2_ram_map(const std::filesystem::path& rom_dir, GameVersion ver);

/// Load & save per-set stage PB & all-time high score records.
bool load_stage_records(const std::filesystem::path& path, Ddp2StageRecords& out);
bool save_stage_records(const std::filesystem::path& path, const Ddp2StageRecords& rec);

/// Update live telemetry + stage score PB tracking from the active PGM machine.
class Ddp2TelemetryTracker {
public:
    void init(const Ddp2RamMap& map, const std::filesystem::path& records_path);
    void update(const hw::PgmMachine& machine, double fps, bool is_native);
    void flush_records();

    const Ddp2LiveTelemetry& telemetry() const { return tel_; }
    const Ddp2StageRecords&  records() const { return rec_; }
    const Ddp2RamMap&        ram_map() const { return map_; }

private:
    Ddp2RamMap            map_{};
    Ddp2StageRecords      rec_{};
    Ddp2LiveTelemetry     tel_{};
    std::filesystem::path records_path_;
    int                   observed_boss_peak_hp_ = 0;
    bool                  records_dirty_ = false;
};

/// CLI helper: compare 68000 Main RAM across two `.ddp2state` files and print candidate addresses.
/// `mode`: "all", "inc", "dec", "val" (with `target_val`).
int run_savestate_ram_diff(const std::filesystem::path& state_a,
                           const std::filesystem::path& state_b,
                           const std::string& mode,
                           uint32_t target_val);

} // namespace ddp2
