#pragma once

#include "ddp2/ddp2_gadgets.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/qol.h"
#include "ddp2/rom_loader.h"

#include <cstdint>

namespace ddp2::ui {

inline constexpr int kGadgetPanelW = 480;
inline constexpr int kGadgetPanelH = 960;

/// Render the HiDPI (480x960) Armored Steel + CRT Tactical Radar M2 Left Sidebar:
/// 3D Golden Bee Medallion header, Score & Stage PB tracker, Shot Power / Lives / Bombs / Energy,
/// and Active Savestate Slot & QoL controls.
void render_left_gadget_panel(uint32_t* buf, const LoadedRomSet& roms,
                              const Ddp2LiveTelemetry& tel, const Ddp2StageRecords& rec,
                              int active_slot, const StateSlotMeta& active_slot_meta,
                              PracticeSpeed spd, AutofireRate af, bool hitbox, ScanlineMode crt,
                              bool integer_scale, GameDifficulty diff, DifficultyMode diff_mode,
                              UiLanguage lang, GameMode game_mode = GameMode::Arcade);

/// Render the Armored Steel + CRT Tactical Radar M2 Right Sidebar (480x960 ARGB8888):
/// Boss / Midboss Vitality meter, 7-Stage Personal Best ladder, Arcade Input Monitor,
/// and Live Official Soundtrack "Now Playing" ticker.
void render_right_gadget_panel(uint32_t* buf, const Ddp2LiveTelemetry& tel,
                               const Ddp2StageRecords& rec, const hw::PgmInputState& in,
                               bool rapid_active, int volume_percent, bool muted,
                               int now_playing_track, DifficultyMode diff_mode,
                               GameDifficulty diff, UiLanguage lang,
                               GameMode game_mode = GameMode::Arcade);

} // namespace ddp2::ui
