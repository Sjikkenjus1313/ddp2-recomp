#pragma once

#include "ddp2/input_remap.h"
#include "ddp2/qol.h"
#include "ddp2/recomp/m68k_state.h"
#include "ddp2/rom_loader.h"
#include "ddp2/rom_manifest.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

/// User preferences persisted to `ddp2_config.ini`.
struct LauncherConfig {
    GameVersion    version = GameVersion::V102;
    GameRegion     region  = GameRegion::World;
    PgmBiosVersion bios    = PgmBiosVersion::V2;
    bool           tate_mode = false; // false = Landscape (Horizontal monitor, upright + M2 gadgets); true = TATE (Vertical monitor)
    TateRotation   tate_rotation = TateRotation::Ccw270;
    int            scale = 2;
    bool           fullscreen = true;          // Start directly in Fullscreen Desktop mode (Launcher + Game)
    int            display_zoom_percent = 100; // Cave X360-style screen size (75..150%, aspect locked)
    bool           arcade_aspect = true;       // true = 3:4 Arcade CRT (TATE) / 4:3, false = 1:2/2:1 raw pixel
    bool           side_gadgets = false;       // M2 ShotTriggers-style widescreen sidebars (OFF by default)
    bool           integer_scaling = false;
    GraphicsFilter gfx_filter = GraphicsFilter::SharpPixel;
    ScanlineMode   scanlines = ScanlineMode::Off;
    AutofireRate   autofire_rate = AutofireRate::Hz30;
    GameMode       game_mode = GameMode::Arcade;
    SlowdownMode   slowdown_mode = SlowdownMode::AutoCave;
    FirepowerMode  firepower_mode = FirepowerMode::Auto;
    GameDifficulty difficulty = GameDifficulty::Normal;
    DifficultyMode difficulty_mode = DifficultyMode::ArcadeOperator;
    int            starting_lives = 3;         // 1..5 starting ships
    ExtendMode     extend_mode = ExtendMode::Off;
    bool           unlock_stage7_tlb = false;  // Guarantee Stage 7 Hibachi TLB after Stage 6
    UiLanguage     language = UiLanguage::Auto;
    bool           hitbox_overlay = false;
    bool           freeplay = true;
    bool           dip_music_on = true;
    bool           dip_voice_on = true;
    bool           enable_audio = true;
    int            volume_percent = 100;
    bool           show_hud = false;           // Compact debug FPS/input overlay (OFF by default; toggle F8)
    bool           prefer_native = true; // Use compiled native C++ module when available
    InputRemapConfig input_remap{};
};

enum class SetAvailability : uint8_t {
    ReadyNative = 0, // All required ROMs present + matching compiled native C++ module linked!
    ReadyShell  = 1, // All required ROMs present (runs via Musashi shell or can be lifted)
    MissingRom  = 2, // One or more required ROMs missing from rom_dir
};

struct SetEntryStatus {
    GameSetSpec     spec{};
    SetAvailability status = SetAvailability::MissingRom;
    bool            has_prog_rom = false;
    bool            has_region_rom = false;
    bool            has_bios = false;
    const recomp::RecompModuleDescriptor* native_module = nullptr;
    std::string     detail; // e.g., "Native C++ (3546 fns / 67565 insns)" or "Missing: v101_16m.u8"
};

struct LauncherCatalog {
    std::filesystem::path       rom_dir;
    DetectedRomInventory        inventory;
    std::vector<SetEntryStatus> sets; // Always 18 entries (3 versions x 6 regions)
    int                         ready_native_count = 0;
    int                         ready_shell_count = 0;
};

/// Convert GameVersion enum to numeric version (100 / 101 / 102).
uint32_t game_version_number(GameVersion ver);

/// Build the 18-set (ver. 102/101/100 x 6 regions) availability matrix from a scanned inventory
/// and the linked compiled native modules (may be empty/nullptr for `ddp2_shell`).
LauncherCatalog build_launcher_catalog(const std::filesystem::path& rom_dir,
                                       const DetectedRomInventory& inventory,
                                       const recomp::RecompModuleDescriptor* const* compiled_modules,
                                       size_t module_count);

/// Load & save `ddp2_config.ini`. Returns false if file could not be read/written (defaults kept).
bool load_launcher_config(const std::filesystem::path& path, LauncherConfig& out_cfg);
bool save_launcher_config(const std::filesystem::path& path, const LauncherConfig& cfg);

} // namespace ddp2
