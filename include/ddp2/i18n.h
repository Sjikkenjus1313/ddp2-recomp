#pragma once

#include "ddp2/qol.h"
#include "ddp2/rom_manifest.h"

#include <cstdint>

namespace ddp2 {

/// Resolve `UiLanguage::Auto` into a concrete display language based on the active ROM region.
UiLanguage resolve_ui_language(UiLanguage pref, GameRegion region);

enum class StrId : uint16_t {
    // Launcher Tabs
    TabPlay = 0,
    TabSettings,
    TabRecords,
    TabAbout,

    // Pause Menu Tabs
    PauseTabResume,
    PauseTabStates,
    PauseTabPractice,
    PauseTabGame,
    PauseTabDisplay,
    PauseTabControls,
    PauseTabAbout,

    // Launcher UI
    LauncherTitle,
    LauncherLaunchGame,
    LauncherRescan,
    LauncherExit,
    LauncherSettingsGameplay,
    LauncherSettingsDisplay,
    LauncherRecordsHeader,
    LauncherNoRunsYet,

    // Pause Resume Actions
    ActResumeGame,
    ActQuickSave,
    ActQuickLoad,
    ActPracticeRestart,
    ActOperatorMenu,
    ActSoftReset,
    ActReturnLauncher,
    ActQuitDesktop,

    // Gameplay / Mode / Difficulty / Extend Settings
    LblGameMode,
    LblCaveSlowdown,
    LblDifficulty,
    LblDifficultyMode,
    LblStartingLives,
    LblExtendBonus,
    LblStage7Tlb,
    LblFreePlay,
    LblLanguage,
    LblSoundtrack,
    LblJukeboxPlay,
    LblResetStageBests,
    LblFirepower,

    // Display & System Settings
    LblFullscreen,
    LblOrientation,
    LblTateRotation,
    LblArcadeAspect,
    LblScreenZoom,
    LblGraphicsFilter,
    LblCrtScanlines,
    LblM2Sidebars,
    LblHitboxOverlay,
    LblIntegerScale,
    LblMasterVolume,
    LblAutofireRate,
    LblPgmBios,
    LblCpuEngine,

    // Controls & Practice Sub-Menu Labels
    CtrlHeaderHint,
    CtrlColAction,
    CtrlColKeyboard,
    CtrlColGamepad,
    CtrlColArcadeStick,
    CtrlResetDefaults,
    PracBookmarksHdr,
    PracToolsHdr,
    PracStartRec,
    PracStopRec,
    PracGrantMaxPow,
    PracRefillBombs,
    PracGrantLives,
    PracInvincible,
    PracSpeed,
    PracSavedReplays,

    // Sidebar / Gadget Headers
    GadScorePb,
    GadTotalScore,
    GadHiScore,
    GadShotPower,
    GadLives,
    GadBombs,
    GadEnergy,
    GadBossVitality,
    GadBossParts,
    GadBossDestroyed,
    GadStageLadder,
    GadInputMonitor,
    GadNowPlaying,
    GadSavestatePractice,
    GadSlowdownActive,

    // Game Mode Value Labels
    ModeArcade,
    ModeArrange,
    ModeBlackLabel,
    ModeDeathLabel,

    // CAVE Slowdown Value Labels
    SlowAutoCave,
    SlowLight,
    SlowHeavy,
    SlowOff,

    // Difficulty Value Labels
    DiffEasy,
    DiffNormal,
    DiffHard,
    DiffVeryHard,

    // About / Navigation Hints
    AboutNavHint,
    PauseFooterHint,

    // Generic States
    ValOn,
    ValOff,
    ValSaved,
    ValEmpty,
    ValPinned,
    ValReady,
    ValMissing,

    Count
};

/// Return the localized UTF-8 string for `id` in `lang` (if `Auto`, falls back to English).
const char* tr(StrId id, UiLanguage lang);

/// Localized display names for GameMode & SlowdownMode.
const char* tr_game_mode(GameMode m, UiLanguage lang);
const char* tr_slowdown_mode(SlowdownMode s, UiLanguage lang);

} // namespace ddp2
