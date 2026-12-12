#pragma once

#include "ddp2/ddp2_gadgets.h"
#include "ddp2/qol.h"

#include <array>
#include <cstdint>

namespace ddp2 {

inline constexpr int kSoundtrackCount = 20;

struct SoundtrackEntry {
    int         track_num;    // 1..20 (Official SCDC-00126 order)
    const char* title_en;     // Official English track title
    const char* title_jp;     // Official Japanese track title (UTF-8)
    const char* scene;        // Stage / Boss / Scene description
    const char* duration;     // Official soundtrack duration
    uint8_t     pgm_cmd_hint; // Optional Z80 sound latch trigger hint for Jukebox test
};

/// Return the official 20-track DoDonPachi II: Bee Storm (SCDC-00126) catalog.
const std::array<SoundtrackEntry, kSoundtrackCount>& soundtrack_catalog();

/// Resolve the live "Now Playing" track index (0..19) from active gameplay telemetry.
/// Returns a valid index into `soundtrack_catalog()`.
int resolve_now_playing_track(const Ddp2LiveTelemetry& tel, bool audio_active);

/// Format a compact Now Playing banner string (e.g. "TRK 05: Move Out (Stage 2)").
const char* soundtrack_display_title(int track_idx, UiLanguage resolved_lang);

} // namespace ddp2
