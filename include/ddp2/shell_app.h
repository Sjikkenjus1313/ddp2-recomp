#pragma once

#include "ddp2/hw/pgm_machine.h"
#include "ddp2/input_remap.h"
#include "ddp2/qol.h"
#include "ddp2/rom_loader.h"

#include <filesystem>
#include <string>

namespace ddp2 {

struct ShellConfig {
    bool tate_mode = false;           // false = Landscape (Horizontal monitor, upright 224x448); true = TATE (Vertical monitor, 448x224)
    TateRotation tate_rotation = TateRotation::Ccw270;
    int  scale = 2;                   // 2x -> 448x896 Landscape or 896x448 TATE
    bool fullscreen = true;           // Start directly in Fullscreen Desktop mode
    int  display_zoom_percent = 100;  // Cave X360-style screen size (75..150%, aspect locked)
    bool arcade_aspect = true;        // true = 3:4 Arcade CRT (TATE) / 4:3, false = 1:2 / 2:1 raw pixel
    bool side_gadgets = false;        // M2 ShotTriggers-style widescreen sidebars (OFF by default)
    bool integer_scaling = false;     // Snap viewport to exact integer multiple inside window
    GraphicsFilter gfx_filter = GraphicsFilter::SharpPixel;
    ScanlineMode scanlines = ScanlineMode::Off;
    AutofireRate autofire_rate = AutofireRate::Hz30;
    GameMode game_mode = GameMode::Arcade;
    SlowdownMode slowdown_mode = SlowdownMode::AutoCave;
    FirepowerMode firepower_mode = FirepowerMode::Auto;
    GameDifficulty difficulty = GameDifficulty::Normal;
    DifficultyMode difficulty_mode = DifficultyMode::ArcadeOperator;
    int  starting_lives = 3;          // 1..5 starting ships
    ExtendMode extend_mode = ExtendMode::Off;
    bool unlock_stage7_tlb = false;   // Guarantee Stage 7 Hibachi TLB after Stage 6
    UiLanguage language = UiLanguage::Auto;
    bool hitbox_overlay = false;      // Live sprite/bullet bounding box + core overlay (toggle H)
    bool enable_audio = true;
    int  volume_percent = 100;        // Master audio volume 0..100%
    bool show_hud = false;            // Compact telemetry + input display (OFF by default; toggle F8)
    bool freeplay = true;
    bool dip_music_on = true;
    bool dip_voice_on = true;
    InputRemapConfig input_remap{};
    std::filesystem::path rom_dir;
    std::filesystem::path nvram_path;
    std::filesystem::path states_dir;
    std::filesystem::path practice_dir;
    std::filesystem::path replays_dir;
    std::filesystem::path config_ini_path;
    std::filesystem::path trace_out_path;
    std::filesystem::path miss_trace_out_path;
    const recomp::RecompModuleDescriptor* recomp_module = nullptr;
};

/// Return codes from ShellApp::run().
inline constexpr int kShellExitReturnToLauncher = 0;
inline constexpr int kShellExitError            = 1;
inline constexpr int kShellExitQuitToDesktop    = 2;

/// Interactive SDL2 Native IGS PGM Shell / Statically Recompiled Runtime (Milestones 2..8).
class ShellApp {
public:
    ShellApp(const LoadedRomSet& roms, const ShellConfig& config);
    ~ShellApp();

    int run();

private:
    std::filesystem::path slot_path(int slot) const;
    void save_live_config() const;

    const LoadedRomSet& roms_;
    ShellConfig config_;
    hw::PgmMachine machine_;

    bool tate_mode_ = false;
    TateRotation tate_rotation_ = TateRotation::Ccw270;
    bool integer_scaling_ = false;
    bool fullscreen_ = true;
    int  display_zoom_percent_ = 100;
    bool arcade_aspect_ = true;
    bool side_gadgets_ = false;
    GraphicsFilter gfx_filter_ = GraphicsFilter::SharpPixel;
    ScanlineMode scanlines_ = ScanlineMode::Off;
    AutofireRate autofire_rate_ = AutofireRate::Hz30;
    GameMode game_mode_ = GameMode::Arcade;
    SlowdownMode slowdown_mode_ = SlowdownMode::AutoCave;
    FirepowerMode firepower_mode_ = FirepowerMode::Auto;
    GameDifficulty difficulty_ = GameDifficulty::Normal;
    DifficultyMode difficulty_mode_ = DifficultyMode::ArcadeOperator;
    int  starting_lives_ = 3;
    ExtendMode extend_mode_ = ExtendMode::Off;
    bool unlock_stage7_tlb_ = false;
    UiLanguage language_ = UiLanguage::Auto;
    PracticeSpeed practice_speed_ = PracticeSpeed::Full;
    bool hitbox_overlay_ = false;
    bool show_hud_ = false;
    bool paused_ = false;
    bool pause_menu_open_ = false;
    bool operator_menu_open_ = false;
    bool muted_ = false;
    int  volume_percent_ = 100;
    int  scale_ = 2;
    int  state_slot_ = 0;
    InputRemapConfig input_remap_{};
};

} // namespace ddp2
