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

    // Gameplay / Difficulty / Extend Settings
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

    // Display Settings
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

    // Sidebar / Gadget Headers
    GadScorePb,
    GadTotalScore,
    GadHiScore,
    GadShotPower,
    GadLives,
    GadBombs,
    GadEnergy,
    GadBossVitality,
    GadStageLadder,
    GadInputMonitor,
    GadNowPlaying,
    GadSavestatePractice,

    // Difficulty Value Labels
    DiffEasy,
    DiffNormal,
    DiffHard,
    DiffVeryHard,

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

} // namespace ddp2
