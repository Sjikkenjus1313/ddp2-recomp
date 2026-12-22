#pragma once

#include "ddp2/qol.h"

#include <cstdint>

namespace ddp2::ui {

inline constexpr int kAboutPageCount = 11;

/// Render one of the 10 illustrated, 5-language "About DoDonPachi II: Bee Storm" encyclopedia pages
/// inside the given rectangle (x, y, rw, rh) of an ARGB8888 canvas (w x h).
/// Shared cleanly between the Launcher UI and the in-game Pause Menu!
void render_about_game_panel(uint32_t* buf, int w, int h,
                             int x, int y, int rw, int rh,
                             int page_idx,
                             UiLanguage lang = UiLanguage::English);

const char* about_page_title(int page_idx, UiLanguage lang = UiLanguage::English);

} // namespace ddp2::ui
