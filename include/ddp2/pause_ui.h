#pragma once

#include "ddp2/ddp2_gadgets.h"
#include "ddp2/input_remap.h"
#include "ddp2/practice.h"
#include "ddp2/qol.h"
#include "ddp2/replay.h"
#include "ddp2/rom_loader.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "ddp2/scoreboard.h"

namespace ddp2::ui {

inline constexpr int kPauseCanvasW = 880;
inline constexpr int kPauseCanvasH = 540;

enum PauseTab : int {
    kPauseTabResume     = 0,
    kPauseTabStates     = 1,
    kPauseTabPractice   = 2,
    kPauseTabGame       = 3,
    kPauseTabDisplay    = 4,
    kPauseTabControls   = 5,
    kPauseTabAbout      = 6,
    kPauseTabCount      = 7,
};

struct SavestateSlotMeta {
    bool        exists = false;
    uint64_t    size_bytes = 0;
    std::string timestamp;
};

/// Complete view-model passed to the stateless Pause Menu renderer.
struct PauseMenuView {
    int  active_tab = kPauseTabResume;
    int  cursor = 0;
    int  practice_pane = 0; // 0 = Stage Presets, 1 = Training Tools & Replays
    int  practice_preset_cursor = 0;
    int  practice_tool_cursor = 0;
    int  active_practice_preset = -1;
    int  about_page = 0;
    int  jukebox_track = 0; // 0..19 (Official SCDC-00126 tracklist)
    int  now_playing_track = 0;

    // Live capture state for Controls Remapper
    bool remapping_active = false;
    int  remapping_action = 0;

    // Live hardware / config snapshot
    const LoadedRomSet* roms = nullptr;
    bool native_mode = false;
    Ddp2LiveTelemetry telemetry{};
    int  active_slot = 0;
    std::array<SavestateSlotMeta, 10> slots{};

    // Gameplay rules & localization (v1.2 / v1.3)
    GameMode       game_mode = GameMode::Arcade;
    SlowdownMode   slowdown_mode = SlowdownMode::AutoCave;
    FirepowerMode  firepower_mode = FirepowerMode::Auto;
    int            arrange_wav_count = 0;
    GameDifficulty difficulty = GameDifficulty::Normal;
    DifficultyMode difficulty_mode = DifficultyMode::ArcadeOperator;
    int            starting_lives = 3;
    ExtendMode     extend_mode = ExtendMode::Off;
    bool           unlock_stage7_tlb = false;
    UiLanguage     language_pref = UiLanguage::Auto;
    UiLanguage     resolved_lang = UiLanguage::English;
    const LocalScoreboard* scoreboard = nullptr;
    bool           confirm_reset_bests = false;

    bool fullscreen = false;
    bool tate_mode = false;
    TateRotation tate_rotation = TateRotation::Ccw270;
    bool arcade_aspect = true;
    int  display_zoom_percent = 100;
    GraphicsFilter gfx_filter = GraphicsFilter::SharpPixel;
    ScanlineMode   scanlines = ScanlineMode::Off;
    bool side_gadgets = true;
    bool hitbox_overlay = false;
    bool integer_scaling = false;
    int  volume_percent = 100;
    bool muted = false;

    AutofireRate  autofire_rate = AutofireRate::Hz30;
    PracticeSpeed practice_speed = PracticeSpeed::Full;
    PracticeModifiers practice_mods{};
    const InputRemapConfig* input_remap = nullptr;

    std::array<PracticePresetStatus, kPracticePresetCount> presets{};
    bool replay_recording = false;
    uint32_t replay_rec_frames = 0;
    bool replay_playing = false;
    uint32_t replay_play_frame = 0;
    uint32_t replay_play_total = 0;
    std::vector<ReplaySummary> replays;

    std::string status_banner;
};

void render_pause_menu_v2(uint32_t* buf, const PauseMenuView& v);

} // namespace ddp2::ui
