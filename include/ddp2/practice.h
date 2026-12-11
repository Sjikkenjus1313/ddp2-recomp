#pragma once

#include "ddp2/hw/pgm_machine.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

namespace ddp2 {

inline constexpr int kPracticePresetCount = 10;

/// Metadata for a Stage/Boss Practice Preset slot.
struct PracticePresetMeta {
    int         id = 0;
    const char* short_tag = "";
    const char* title = "";
    int         stage_num = 1;
    bool        is_boss = false;
};

/// Live status of a Practice Preset file on disk.
struct PracticePresetStatus {
    PracticePresetMeta    meta{};
    std::filesystem::path path;
    bool                  captured = false;
    uint64_t              file_size = 0;
    std::string           timestamp;
};

/// Live training-room modifiers for bullet-pattern drills (clearly flagged [PRACTICE]).
struct PracticeModifiers {
    bool invincible_drill = false; // Keeps lives/bombs refilled during pattern study
};

const std::array<PracticePresetMeta, kPracticePresetCount>& practice_preset_catalog();

std::filesystem::path practice_preset_path(const std::filesystem::path& practice_dir,
                                           const std::string& set_name,
                                           int preset_id);

std::array<PracticePresetStatus, kPracticePresetCount> scan_practice_presets(
    const std::filesystem::path& practice_dir,
    const std::string& set_name);

/// Capture current gameplay moment into a named Stage/Boss Practice Preset.
bool capture_practice_preset(const hw::PgmMachine& machine,
                             const std::filesystem::path& practice_dir,
                             const std::string& set_name,
                             int preset_id);

/// Load a previously captured Stage/Boss Practice Preset.
bool load_practice_preset(hw::PgmMachine& machine,
                          const std::filesystem::path& practice_dir,
                          const std::string& set_name,
                          int preset_id);

/// Calibrated 68000 Main RAM training helpers (using verified DDP2 v102/v101/v100 offsets).
void practice_apply_max_power(hw::PgmMachine& machine);
void practice_refill_bombs_and_energy(hw::PgmMachine& machine);
void practice_apply_full_lives(hw::PgmMachine& machine);
void practice_tick_modifiers(hw::PgmMachine& machine, const PracticeModifiers& mods);

} // namespace ddp2
