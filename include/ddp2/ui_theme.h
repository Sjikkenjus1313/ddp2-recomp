#pragma once

#include <cstdint>
#include <string>

namespace ddp2::ui {

/// Bee Storm Military-Cyber Honeycomb Tactical Color Palette (ARGB8888).
namespace Theme {
inline constexpr uint32_t kBgDeep       = 0xFF0A0D14u;
inline constexpr uint32_t kBgPanel      = 0xFF101520u;
inline constexpr uint32_t kBgCard       = 0xFF161D2Cu;
inline constexpr uint32_t kBgCardHi     = 0xFF212B40u;
inline constexpr uint32_t kBgSelected   = 0xFF2B2416u;
inline constexpr uint32_t kBorderDim    = 0xFF29354Bu;
inline constexpr uint32_t kBorderAmber  = 0xFF9E701Au;
inline constexpr uint32_t kAmberDim     = 0xFF7A5616u;
inline constexpr uint32_t kAmber        = 0xFFFFB822u;
inline constexpr uint32_t kAmberBright  = 0xFFFFE27Au;
inline constexpr uint32_t kAmberGlow    = 0xFFFF9010u;
inline constexpr uint32_t kCrimson      = 0xFFFF3A4Eu;
inline constexpr uint32_t kCyan         = 0xFF32D8FFu;
inline constexpr uint32_t kEmerald      = 0xFF3EE68Au;
inline constexpr uint32_t kViolet       = 0xFFA478FFu;
inline constexpr uint32_t kTextHi       = 0xFFF4F7FCu;
inline constexpr uint32_t kTextMid      = 0xFFB4C1D4u;
inline constexpr uint32_t kTextDim      = 0xFF728099u;
} // namespace Theme

/// Set a single pixel with bounds check and alpha blending.
void put_pixel_blend(uint32_t* buf, int w, int h, int x, int y, uint32_t argb);

/// Draw a straight line (Bresenham) with bounds checking.
void draw_line(uint32_t* buf, int w, int h, int x0, int y0, int x1, int y1, uint32_t col);

/// Fill a vertical gradient rectangle.
void fill_vgrad(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t top_col, uint32_t bot_col);

/// Fill a Bee Storm military-cyber honeycomb grid backdrop with subtle top/bottom amber accents.
void fill_honeycomb_bg(uint32_t* buf, int w, int h, uint32_t base_top = 0xFF0E131Eu, uint32_t base_bot = 0xFF07090Fu);

/// Draw a chamfered tactical panel card with optional glowing top accent bar.
void draw_tactical_card(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                        uint32_t bg_col, uint32_t border_col, uint32_t top_accent = 0);

/// Draw crisp drop-shadowed text using the built-in 5x7 font.
void draw_text_shadow(uint32_t* buf, int w, int h, int x, int y,
                      const std::string& text, uint32_t fg, int scale = 1);

/// Draw a compact rounded/chamfered pill badge (e.g. NATIVE, v102, REC, MAX).
void draw_badge(uint32_t* buf, int w, int h, int x, int y,
                const std::string& text, uint32_t bg_col, uint32_t fg_col, int scale = 1);

/// Draw a clean horizontal tab strip with LB / RB controller hints.
void draw_tab_bar(uint32_t* buf, int w, int h, int x, int y, int total_w, int tab_h,
                  const char* const* labels, int count, int active_idx);

/// Draw a segmented tactical progress / zoom / volume slider bar.
void draw_slider_bar(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                     float frac, uint32_t fill_col, uint32_t bg_col = 0xFF0B0F18u);

/// Draw the geometric Bee Storm Hex-Wasp tactical emblem.
void draw_wasp_emblem(uint32_t* buf, int w, int h, int cx, int cy, int radius);

/// Draw a crisp procedural ship silhouette + weapon arc diagram:
/// ship_idx: 0 = Type-A (270 deg wide crimson), 1 = Type-B (90 deg narrow cyan), 2 = Type-C (180 deg emerald).
void draw_ship_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, int ship_idx);

/// Draw a clean IGS PGM + Static Recompilation hardware block diagram.
void draw_pgm_architecture_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh);

} // namespace ddp2::ui
