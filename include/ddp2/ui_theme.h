#pragma once

#include <cstdint>
#include <string>

namespace ddp2::ui {

/// Bee Storm Industrial Armored Steel + CRT Tactical Radar Color Palette (ARGB8888).
namespace Theme {
inline constexpr uint32_t kBgDeep       = 0xFF0A0D0Fu;
inline constexpr uint32_t kBgPanel      = 0xFF0B1F1Bu; // Deep CRT tactical radar emerald
inline constexpr uint32_t kBgCard       = 0xFF0E2620u; // Recessed CRT card emerald
inline constexpr uint32_t kBgCardHi     = 0xFF153830u; // Highlighted CRT card
inline constexpr uint32_t kBgSelected   = 0xFF2E220Du; // Glowing amber-gold selected CRT
inline constexpr uint32_t kSteelLight   = 0xFF6B7886u; // Brushed gunmetal top bevel
inline constexpr uint32_t kSteelMid     = 0xFF3E4854u; // Gunmetal plate body
inline constexpr uint32_t kSteelDark    = 0xFF1C232Bu; // Gunmetal shadow recess
inline constexpr uint32_t kBorderDim    = 0xFF495664u; // Armored steel border
inline constexpr uint32_t kBorderAmber  = 0xFFD4921Eu; // Heated gold armor border
inline constexpr uint32_t kAmberDim     = 0xFF7A5212u;
inline constexpr uint32_t kAmber        = 0xFFFFB822u;
inline constexpr uint32_t kAmberBright  = 0xFFFFE57Cu;
inline constexpr uint32_t kAmberGlow    = 0xFFFF8A14u;
inline constexpr uint32_t kCrimson      = 0xFFFF3A4Eu;
inline constexpr uint32_t kCyan         = 0xFF3CE6E0u;
inline constexpr uint32_t kEmerald      = 0xFF44F29Cu;
inline constexpr uint32_t kViolet       = 0xFFA478FFu;
inline constexpr uint32_t kTextHi       = 0xFFF2F7F5u;
inline constexpr uint32_t kTextMid      = 0xFFB0C4BEu;
inline constexpr uint32_t kTextDim      = 0xFF6E8A82u;
} // namespace Theme

/// Set a single pixel with bounds check and alpha blending.
void put_pixel_blend(uint32_t* buf, int w, int h, int x, int y, uint32_t argb);

/// Draw a straight line (Bresenham) with bounds checking.
void draw_line(uint32_t* buf, int w, int h, int x0, int y0, int x1, int y1, uint32_t col);

/// Fill a vertical gradient rectangle.
void fill_vgrad(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t top_col, uint32_t bot_col);

/// Draw diagonal 45-degree industrial caution hazard stripes.
void draw_hazard_stripes(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                         uint32_t col_a = 0xFFD89A1Eu, uint32_t col_b = 0xFF1A1D22u, int period = 10);

/// Draw a machined socket + glowing 3D radial status LED orb with specular highlight.
void draw_led_orb(uint32_t* buf, int w, int h, int cx, int cy, int r,
                  uint32_t core_col, uint32_t glow_col);

/// Fill the cached Bee Storm fiery burning-city warzone + tactical hex grid backdrop with steel trim.
void fill_honeycomb_bg(uint32_t* buf, int w, int h, uint32_t base_top = 0xFF141214u, uint32_t base_bot = 0xFF0A090Bu);

/// Draw a chamfered, riveted gunmetal armored steel card with CRT tactical radar grid interior.
/// When border_col == Theme::kAmberBright or bg_col == Theme::kBgSelected, renders glowing golden-amber armor.
void draw_tactical_card(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                        uint32_t bg_col, uint32_t border_col, uint32_t top_accent = 0);

/// Size selector for the embedded crisp anti-aliased TrueType UI font family.
enum class HiFontSize {
    Small,  // ~11px bold (Menu body text, tabs, cards, badges, settings, About)
    Medium, // ~15px bold (HiDPI 480x960 M2 Sidebar body text & Pause SLOT titles)
    Large,  // ~19px bold (Launcher/Pause headers, LAUNCH GAME, HiDPI M2 Card headers)
    XLarge, // ~28px bold (HiDPI 480x960 M2 Sidebar main title & live score)
};

/// Measure pixel width of text in the embedded anti-aliased UI font (falls back cleanly for non-ASCII UTF-8).
int measure_hi_text(const std::string& text, HiFontSize sz = HiFontSize::Large);

/// Measure pixel width of text rendered via draw_text_shadow (unified TrueType ASCII + 12x12 CJK fallback).
int measure_ui_text(const std::string& text, int scale = 1);

/// Draw crisp, contrast-sharpened, vertically shaded metallic TrueType text with tight 1px drop shadow.
/// Automatically falls back to the embedded CJK/bitmap font if text contains non-ASCII UTF-8 bytes.
void draw_hi_text(uint32_t* buf, int w, int h, int x, int y,
                  const std::string& text, uint32_t top_col, uint32_t bot_col,
                  HiFontSize sz = HiFontSize::Large);

/// Fast 2x integer prescale (sw*sh -> (2*sw)*(2*sh)) for razor-sharp Sharp-Bilinear fullscreen UI presentation.
void upscale_sharp_2x(const uint32_t* src, int sw, int sh, uint32_t* dst);

/// Begin recording 2x native HiDPI text (22px/30px/38px) & 3D sprite commands while rendering a 1x menu canvas.
void begin_hidpi_overlay();

/// Discard previously queued HiDPI overlay commands inside a 1x logical rectangle (for popup modals).
void clear_hidpi_overlay_rect(int x, int y, int rw, int rh);

/// Render all queued 2x native HiDPI text & 3D sprites directly onto the 2x upscaled framebuffer, then end the pass.
void flush_hidpi_overlay(uint32_t* buf_2x, int w2, int h2);

/// Blit an ARGB8888 sprite with smooth bilinear scaling and alpha blending.
void blit_argb_scaled(uint32_t* buf, int w, int h,
                      int dst_x, int dst_y, int dst_w, int dst_h,
                      const uint32_t* src, int sw, int sh);

/// Draw a machined metallic steel or golden rivet.
void draw_steel_rivet(uint32_t* buf, int w, int h, int cx, int cy, bool golden = false);

/// Draw crisp drop-shadowed UI text (unified TrueType ASCII + embedded 12x12 CJK font fallback).
void draw_text_shadow(uint32_t* buf, int w, int h, int x, int y,
                      const std::string& text, uint32_t fg, int scale = 1);

/// Draw a compact recessed CRT pill badge (e.g. NATIVE C++, READY, MAX).
void draw_badge(uint32_t* buf, int w, int h, int x, int y,
                const std::string& text, uint32_t bg_col, uint32_t fg_col, int scale = 1);

/// Draw an armored beveled tab strip with gunmetal [LB] / [RB] bumper caps and glowing active plate.
void draw_tab_bar(uint32_t* buf, int w, int h, int x, int y, int total_w, int tab_h,
                  const char* const* labels, int count, int active_idx);

/// Draw the armored gunmetal header bulkhead with Bee Storm stylized logo, 3D wasp medallion, and LED status bay.
void draw_beestorm_header(uint32_t* buf, int w, int h,
                          const std::string& subtitle,
                          const std::string& status_badge,
                          bool status_native,
                          bool is_pause_header = false);

/// Draw the iconic riveted armored steel + hazard-striped glowing amber LAUNCH GAME plate.
void draw_launch_plate(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                       const std::string& title, const std::string& sub1, const std::string& sub2,
                       bool enabled);

/// Draw the bottom riveted gunmetal status bar with hazard trim.
void draw_steel_footer(uint32_t* buf, int w, int h, const std::string& text, uint32_t fg_col);

/// Draw the 3D glowing holographic Bee Storm Delta Fighter inside the briefing CRT panel.
void draw_briefing_fighter(uint32_t* buf, int w, int h, int cx, int cy);

/// Draw a downscaled 3D metallic Bee Storm Delta Fighter icon (for M2 sidebar LIVES bay).
void draw_mini_fighter_3d(uint32_t* buf, int w, int h, int cx, int cy, int dst_w = 34, int dst_h = 38);

/// Draw a 3D machined gunmetal + glowing segmented tactical progress / zoom / volume slider bar.
void draw_slider_bar(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                     float frac, uint32_t fill_col, uint32_t bg_col = 0xFF071613u);

/// Draw the 3D Golden Hex-Wasp tactical medallion emblem.
void draw_wasp_emblem(uint32_t* buf, int w, int h, int cx, int cy, int radius);

/// Draw a crisp procedural ship silhouette + weapon arc diagram:
/// ship_idx: 0 = Type-A (270 deg wide crimson), 1 = Type-B (90 deg narrow cyan), 2 = Type-C (180 deg emerald).
void draw_ship_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, int ship_idx);

/// Draw a clean IGS PGM + Static Recompilation hardware block diagram.
void draw_pgm_architecture_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh);

} // namespace ddp2::ui
