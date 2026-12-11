#pragma once

#include <cstdint>

namespace ddp2::ui {

inline constexpr int kAboutPageCount = 5;

/// Render one of the 5 illustrated "About DoDonPachi II: Bee Storm" encyclopedia pages
/// inside the given rectangle (x, y, rw, rh) of an ARGB8888 canvas (w x h).
/// Shared cleanly between the Launcher UI and the in-game Pause Menu!
void render_about_game_panel(uint32_t* buf, int w, int h,
                             int x, int y, int rw, int rh,
                             int page_idx);

const char* about_page_title(int page_idx);

} // namespace ddp2::ui
