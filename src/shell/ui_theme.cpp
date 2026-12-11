#include "ddp2/ui_theme.h"
#include "ddp2/igs023_gfx.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ddp2::ui {

namespace {

inline uint32_t lerp_color(uint32_t c0, uint32_t c1, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto ch = [t](uint32_t a, uint32_t b, int shift) -> uint32_t {
        const float va = static_cast<float>((a >> shift) & 0xFFu);
        const float vb = static_cast<float>((b >> shift) & 0xFFu);
        return static_cast<uint32_t>(std::clamp(va + (vb - va) * t, 0.0f, 255.0f)) << shift;
    };
    return 0xFF000000u | ch(c0, c1, 16) | ch(c0, c1, 8) | ch(c0, c1, 0);
}

inline void put_px(uint32_t* buf, int w, int h, int x, int y, uint32_t col) {
    if (x >= 0 && x < w && y >= 0 && y < h) {
        buf[y * w + x] = col;
    }
}

void draw_hex_outline(uint32_t* buf, int w, int h, int cx, int cy, int r, uint32_t col) {
    int vx[6], vy[6];
    for (int i = 0; i < 6; ++i) {
        const double ang = (60.0 * i - 30.0) * 3.14159265358979323846 / 180.0;
        vx[i] = cx + static_cast<int>(std::round(r * std::cos(ang)));
        vy[i] = cy + static_cast<int>(std::round(r * std::sin(ang)));
    }
    for (int i = 0; i < 6; ++i) {
        draw_line(buf, w, h, vx[i], vy[i], vx[(i + 1) % 6], vy[(i + 1) % 6], col);
    }
}

void fill_triangle(uint32_t* buf, int w, int h,
                   int x0, int y0, int x1, int y1, int x2, int y2, uint32_t col) {
    const int min_y = std::max(0, std::min({ y0, y1, y2 }));
    const int max_y = std::min(h - 1, std::max({ y0, y1, y2 }));
    const int min_x = std::max(0, std::min({ x0, x1, x2 }));
    const int max_x = std::min(w - 1, std::max({ x0, x1, x2 }));
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> int {
        return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
    };
    const int area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;
    for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
            const int w0 = edge(x1, y1, x2, y2, x, y);
            const int w1 = edge(x2, y2, x0, y0, x, y);
            const int w2 = edge(x0, y0, x1, y1, x, y);
            if ((area > 0 && w0 >= 0 && w1 >= 0 && w2 >= 0) ||
                (area < 0 && w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                put_pixel_blend(buf, w, h, x, y, col);
            }
        }
    }
}

} // namespace

void put_pixel_blend(uint32_t* buf, int w, int h, int x, int y, uint32_t argb) {
    if (x < 0 || x >= w || y < 0 || y >= h) return;
    const uint32_t a = (argb >> 24) & 0xFFu;
    if (a == 0u) return;
    if (a == 255u) {
        buf[y * w + x] = argb;
        return;
    }
    const uint32_t dst = buf[y * w + x];
    const uint32_t inv = 255u - a;
    const uint32_t r = (((argb >> 16) & 0xFFu) * a + ((dst >> 16) & 0xFFu) * inv) >> 8;
    const uint32_t g = (((argb >>  8) & 0xFFu) * a + ((dst >>  8) & 0xFFu) * inv) >> 8;
    const uint32_t b = (((argb      ) & 0xFFu) * a + ((dst      ) & 0xFFu) * inv) >> 8;
    buf[y * w + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
}

void draw_line(uint32_t* buf, int w, int h, int x0, int y0, int x1, int y1, uint32_t col) {
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        put_pixel_blend(buf, w, h, x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void fill_vgrad(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t top_col, uint32_t bot_col) {
    if (rw <= 0 || rh <= 0) return;
    const int y0 = std::max(0, y);
    const int y1 = std::min(h, y + rh);
    const int x0 = std::max(0, x);
    const int x1 = std::min(w, x + rw);
    for (int py = y0; py < y1; ++py) {
        const float t = (rh > 1) ? static_cast<float>(py - y) / static_cast<float>(rh - 1) : 0.0f;
        const uint32_t col = lerp_color(top_col, bot_col, t);
        uint32_t* row = buf + py * w;
        for (int px = x0; px < x1; ++px) {
            row[px] = col;
        }
    }
}

void fill_honeycomb_bg(uint32_t* buf, int w, int h, uint32_t base_top, uint32_t base_bot) {
    fill_vgrad(buf, w, h, 0, 0, w, h, base_top, base_bot);

    // Subtle Bee Storm amber-tinted hexagonal honeycomb grid
    constexpr int kR = 24;
    const int dx = 42;
    const int dy = 36;
    const uint32_t hex_col = 0x26FFB822u; // translucent warm amber
    for (int row = -1; row * dy < h + kR * 2; ++row) {
        const int offset_x = (row & 1) ? (dx / 2) : 0;
        for (int col = -1; col * dx < w + kR * 2; ++col) {
            draw_hex_outline(buf, w, h, col * dx + offset_x, row * dy, kR, hex_col);
        }
    }

    // Subtle top & bottom amber glow trim bars
    fill_rect_argb(buf, w, h, 0, 0, w, 3, Theme::kAmber);
    fill_rect_argb(buf, w, h, 0, 3, w, 2, 0xFF4A330Cu);
    fill_rect_argb(buf, w, h, 0, h - 3, w, 3, Theme::kAmberDim);
}

void draw_tactical_card(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                        uint32_t bg_col, uint32_t border_col, uint32_t top_accent) {
    if (rw < 8 || rh < 8) return;
    fill_rect_argb(buf, w, h, x + 1, y + 1, rw - 2, rh - 2, bg_col);
    draw_rect_outline_argb(buf, w, h, x, y, rw, rh, border_col);

    // Tactical corner brackets (4px L-corners in brighter amber/border tint)
    const uint32_t corner_col = (top_accent != 0) ? top_accent : Theme::kAmber;
    const int cl = std::min(8, std::min(rw, rh) / 4);
    fill_rect_argb(buf, w, h, x, y, cl, 2, corner_col);
    fill_rect_argb(buf, w, h, x, y, 2, cl, corner_col);
    fill_rect_argb(buf, w, h, x + rw - cl, y, cl, 2, corner_col);
    fill_rect_argb(buf, w, h, x + rw - 2, y, 2, cl, corner_col);
    fill_rect_argb(buf, w, h, x, y + rh - 2, cl, 2, corner_col);
    fill_rect_argb(buf, w, h, x, y + rh - cl, 2, cl, corner_col);
    fill_rect_argb(buf, w, h, x + rw - cl, y + rh - 2, cl, 2, corner_col);
    fill_rect_argb(buf, w, h, x + rw - 2, y + rh - cl, 2, cl, corner_col);

    if (top_accent != 0) {
        fill_rect_argb(buf, w, h, x + 2, y + 1, rw - 4, 2, top_accent);
    }
}

void draw_text_shadow(uint32_t* buf, int w, int h, int x, int y,
                      const std::string& text, uint32_t fg, int scale) {
    const int off = std::max(1, scale);
    draw_text_argb(buf, w, h, x + off, y + off, text, 0xFF04060Au, 0, scale);
    draw_text_argb(buf, w, h, x, y, text, fg, 0, scale);
}

void draw_badge(uint32_t* buf, int w, int h, int x, int y,
                const std::string& text, uint32_t bg_col, uint32_t fg_col, int scale) {
    const int pad_x = 5 * scale;
    const int pad_y = 3 * scale;
    const int tw = static_cast<int>(text.size()) * 6 * scale;
    const int th = 7 * scale;
    fill_rect_argb(buf, w, h, x, y, tw + pad_x * 2, th + pad_y * 2, bg_col);
    draw_rect_outline_argb(buf, w, h, x, y, tw + pad_x * 2, th + pad_y * 2, fg_col);
    draw_text_argb(buf, w, h, x + pad_x, y + pad_y, text, fg_col, 0, scale);
}

void draw_tab_bar(uint32_t* buf, int w, int h, int x, int y, int total_w, int tab_h,
                  const char* const* labels, int count, int active_idx) {
    if (count <= 0) return;
    fill_rect_argb(buf, w, h, x, y, total_w, tab_h, 0xFF0B0F18u);
    draw_rect_outline_argb(buf, w, h, x, y, total_w, tab_h, Theme::kBorderDim);

    // Reserve left/right LB / RB indicator wings
    const int wing = 36;
    draw_text_argb(buf, w, h, x + 6, y + (tab_h - 7) / 2, "[LB]", Theme::kAmber, 0, 1);
    draw_text_argb(buf, w, h, x + total_w - wing + 4, y + (tab_h - 7) / 2, "[RB]", Theme::kAmber, 0, 1);

    const int inner_x = x + wing;
    const int inner_w = total_w - wing * 2;
    const int tab_w = inner_w / count;

    for (int i = 0; i < count; ++i) {
        const int tx = inner_x + i * tab_w;
        const int tw = (i == count - 1) ? (inner_x + inner_w - tx) : tab_w;
        const bool active = (i == active_idx);

        if (active) {
            fill_vgrad(buf, w, h, tx + 1, y + 1, tw - 2, tab_h - 2, 0xFF3E2D0Eu, 0xFF221A0Cu);
            fill_rect_argb(buf, w, h, tx + 1, y + 1, tw - 2, 3, Theme::kAmberBright);
            fill_rect_argb(buf, w, h, tx + 1, y + tab_h - 3, tw - 2, 2, Theme::kAmber);
            draw_rect_outline_argb(buf, w, h, tx, y, tw, tab_h, Theme::kAmber);
        } else {
            fill_rect_argb(buf, w, h, tx + 1, y + 2, tw - 2, tab_h - 4, 0xFF121826u);
            if (i > 0) {
                fill_rect_argb(buf, w, h, tx, y + 4, 1, tab_h - 8, Theme::kBorderDim);
            }
        }

        const std::string lbl = labels[i];
        const int text_w = static_cast<int>(lbl.size()) * 6;
        const int lx = tx + std::max(4, (tw - text_w) / 2);
        const int ly = y + (tab_h - 7) / 2;
        draw_text_shadow(buf, w, h, lx, ly, lbl, active ? Theme::kAmberBright : Theme::kTextMid, 1);
    }
}

void draw_slider_bar(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                     float frac, uint32_t fill_col, uint32_t bg_col) {
    frac = std::clamp(frac, 0.0f, 1.0f);
    fill_rect_argb(buf, w, h, x, y, rw, rh, bg_col);
    draw_rect_outline_argb(buf, w, h, x, y, rw, rh, Theme::kBorderDim);
    const int inner = std::max(0, rw - 4);
    const int fill_w = static_cast<int>(std::round(static_cast<float>(inner) * frac));
    if (fill_w > 0) {
        fill_rect_argb(buf, w, h, x + 2, y + 2, fill_w, std::max(1, rh - 4), fill_col);
        // Segmented tactical tick notches every 10 px
        for (int sx = x + 12; sx < x + 2 + fill_w; sx += 10) {
            fill_rect_argb(buf, w, h, sx, y + 2, 1, std::max(1, rh - 4), 0xFF0A0D14u);
        }
    }
}

void draw_wasp_emblem(uint32_t* buf, int w, int h, int cx, int cy, int radius) {
    // Nested golden honeycomb rings
    draw_hex_outline(buf, w, h, cx, cy, radius, Theme::kAmber);
    draw_hex_outline(buf, w, h, cx, cy, radius - 2, Theme::kAmberBright);
    draw_hex_outline(buf, w, h, cx, cy, (radius * 2) / 3, Theme::kAmberGlow);

    // Stylized geometric wing/chevron icon inside hexagon
    const int r2 = radius / 2;
    fill_triangle(buf, w, h, cx, cy - r2 - 2, cx - r2, cy + 2, cx, cy - 2, 0xDDFFB822u);
    fill_triangle(buf, w, h, cx, cy - r2 - 2, cx + r2, cy + 2, cx, cy - 2, 0xDDFFE27Au);
    fill_triangle(buf, w, h, cx, cy + r2 + 2, cx - r2 / 2, cy, cx + r2 / 2, cy, 0xDDFF3A4Eu);
    put_px(buf, w, h, cx, cy - 2, 0xFFFFFFFFu);
}

void draw_ship_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, int ship_idx) {
    const uint32_t ship_col = (ship_idx == 0) ? Theme::kCrimson : (ship_idx == 1 ? Theme::kCyan : Theme::kEmerald);
    const uint32_t glow_col = (ship_idx == 0) ? 0x55FF3A4Eu : (ship_idx == 1 ? 0x5532D8FFu : 0x553EE68Au);

    draw_tactical_card(buf, w, h, x, y, rw, rh, 0xFF0E1420u, Theme::kBorderDim, ship_col);

    // Blueprint grid inside diagram box
    for (int gx = x + 12; gx < x + rw - 4; gx += 12) {
        for (int gy = y + 6; gy < y + rh - 4; gy += 3) {
            put_pixel_blend(buf, w, h, gx, gy, 0x18FFFFFFu);
        }
    }

    const int cx = x + rw / 2;
    const int cy = y + (rh * 2) / 3;

    // Weapon spread-angle fan rays above the ship
    const int spread_deg = (ship_idx == 0) ? 62 : (ship_idx == 1 ? 14 : 36);
    const int ray_len = std::max(24, rh / 2 - 8);
    const int rays = (ship_idx == 0) ? 7 : (ship_idx == 1 ? 3 : 5);
    for (int i = 0; i < rays; ++i) {
        const double frac = (rays > 1) ? (-1.0 + 2.0 * i / (rays - 1)) : 0.0;
        const double ang = (-90.0 + frac * spread_deg) * 3.14159265358979323846 / 180.0;
        const int tx = cx + static_cast<int>(std::round(ray_len * std::cos(ang)));
        const int ty = cy - 10 + static_cast<int>(std::round(ray_len * std::sin(ang)));
        draw_line(buf, w, h, cx, cy - 10, tx, ty, Theme::kAmberBright);
        draw_line(buf, w, h, cx + 1, cy - 10, tx + 1, ty, glow_col);
    }

    // Ship body silhouette
    if (ship_idx == 0) {
        // Type-A: Heavy wide-wing delta
        fill_triangle(buf, w, h, cx, cy - 14, cx - 22, cy + 12, cx + 22, cy + 12, ship_col);
        fill_triangle(buf, w, h, cx, cy - 10, cx - 7, cy + 14, cx + 7, cy + 14, Theme::kAmberBright);
    } else if (ship_idx == 1) {
        // Type-B: Sleek needle speed interceptor
        fill_triangle(buf, w, h, cx, cy - 18, cx - 12, cy + 12, cx + 12, cy + 12, ship_col);
        fill_triangle(buf, w, h, cx, cy - 16, cx - 4, cy + 14, cx + 4, cy + 14, 0xFFE6FAFFu);
    } else {
        // Type-C: Twin-wing balanced striker + option pods
        fill_triangle(buf, w, h, cx, cy - 15, cx - 17, cy + 12, cx + 17, cy + 12, ship_col);
        fill_rect_argb(buf, w, h, cx - 22, cy - 2, 5, 9, Theme::kAmber);
        fill_rect_argb(buf, w, h, cx + 18, cy - 2, 5, 9, Theme::kAmber);
        fill_triangle(buf, w, h, cx, cy - 10, cx - 5, cy + 13, cx + 5, cy + 13, 0xFFE6FFF2u);
    }
    // Engine thrusters
    fill_rect_argb(buf, w, h, cx - 4, cy + 13, 3, 5, Theme::kAmberBright);
    fill_rect_argb(buf, w, h, cx + 2, cy + 13, 3, 5, Theme::kAmberBright);
}

void draw_pgm_architecture_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh) {
    draw_tactical_card(buf, w, h, x, y, rw, rh, 0xFF0C111Cu, Theme::kBorderDim, Theme::kAmber);
    draw_text_shadow(buf, w, h, x + 12, y + 10, "IGS PGM HARDWARE -> NATIVE PC STATIC RECOMPILATION", Theme::kAmberBright, 1);

    const int box_w = (rw - 60) / 3;
    const int box_h = 46;
    const int row1_y = y + 30;
    const int row2_y = y + 96;
    const int c0 = x + 16;
    const int c1 = c0 + box_w + 14;
    const int c2 = c1 + box_w + 14;

    // Row 1: Main CPU -> Protection MCU -> Sound Subsystem
    draw_tactical_card(buf, w, h, c0, row1_y, box_w, box_h, 0xFF1A2234u, Theme::kAmber, Theme::kAmber);
    draw_text_shadow(buf, w, h, c0 + 8, row1_y + 8,  "MC68000 (20 MHz)", Theme::kAmberBright, 1);
    draw_text_shadow(buf, w, h, c0 + 8, row1_y + 22, "Lifted -> Native C++20", Theme::kEmerald, 1);

    draw_tactical_card(buf, w, h, c1, row1_y, box_w, box_h, 0xFF1A2234u, Theme::kCyan, Theme::kCyan);
    draw_text_shadow(buf, w, h, c1 + 8, row1_y + 8,  "IGS027A ARM7TDMI", Theme::kCyan, 1);
    draw_text_shadow(buf, w, h, c1 + 8, row1_y + 22, "Region + Protection", Theme::kTextMid, 1);

    draw_tactical_card(buf, w, h, c2, row1_y, box_w, box_h, 0xFF1A2234u, Theme::kViolet, Theme::kViolet);
    draw_text_shadow(buf, w, h, c2 + 8, row1_y + 8,  "Z80 + ICS2115", Theme::kViolet, 1);
    draw_text_shadow(buf, w, h, c2 + 8, row1_y + 22, "32-Voice WaveFront", Theme::kTextMid, 1);

    // Interconnect bus lines
    const int mid_y = row1_y + box_h + 10;
    draw_line(buf, w, h, c0 + box_w / 2, row1_y + box_h, c0 + box_w / 2, row2_y, Theme::kAmber);
    draw_line(buf, w, h, c1 + box_w / 2, row1_y + box_h, c1 + box_w / 2, mid_y, Theme::kCyan);
    draw_line(buf, w, h, c2 + box_w / 2, row1_y + box_h, c2 + box_w / 2, mid_y, Theme::kViolet);
    draw_line(buf, w, h, c0 + box_w / 2, mid_y, c2 + box_w / 2, mid_y, Theme::kAmberBright);

    // Row 2: IGS023 Video + HD Filters -> SDL2 Native Host
    const int wide_w = (rw - 46) / 2;
    draw_tactical_card(buf, w, h, c0, row2_y, wide_w, box_h, 0xFF16242Au, Theme::kEmerald, Theme::kEmerald);
    draw_text_shadow(buf, w, h, c0 + 8, row2_y + 8,  "IGS023 VDP (448x224)", Theme::kEmerald, 1);
    draw_text_shadow(buf, w, h, c0 + 8, row2_y + 22, "BG + Sprite DMA + xBR/CRT", Theme::kTextMid, 1);

    const int c_right = c0 + wide_w + 14;
    draw_tactical_card(buf, w, h, c_right, row2_y, wide_w, box_h, 0xFF261E14u, Theme::kAmberBright, Theme::kAmberBright);
    draw_text_shadow(buf, w, h, c_right + 8, row2_y + 8,  "DDP2-RECOMP PC SHELL", Theme::kAmberBright, 1);
    draw_text_shadow(buf, w, h, c_right + 8, row2_y + 22, "M2 Gadgets + States + Replay", Theme::kTextHi, 1);

    draw_line(buf, w, h, c0 + wide_w, row2_y + box_h / 2, c_right, row2_y + box_h / 2, Theme::kAmberBright);
}

} // namespace ddp2::ui
