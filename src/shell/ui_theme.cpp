#include "ddp2/ui_theme.h"
#include "ddp2/cjk_hi_font.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/ui_hi_font.h"
#include "ddp2/ui_sprites.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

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

inline uint32_t add_glow(uint32_t base, uint32_t glow_rgb, float intensity) {
    if (intensity <= 0.0f) return base;
    const int r = std::min(255, static_cast<int>((base >> 16) & 0xFFu) + static_cast<int>(((glow_rgb >> 16) & 0xFFu) * intensity));
    const int g = std::min(255, static_cast<int>((base >>  8) & 0xFFu) + static_cast<int>(((glow_rgb >>  8) & 0xFFu) * intensity));
    const int b = std::min(255, static_cast<int>((base      ) & 0xFFu) + static_cast<int>(((glow_rgb      ) & 0xFFu) * intensity));
    return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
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

void draw_rivet(uint32_t* buf, int w, int h, int cx, int cy, bool golden) {
    // Machined metallic rivet: dark recess ring + specular steel/gold center
    const uint32_t ring = golden ? 0xFF3E2406u : 0xFF141A20u;
    const uint32_t body = golden ? 0xFFD99B28u : 0xFF5D6A78u;
    const uint32_t spec = golden ? 0xFFFFF2B0u : 0xFFAAB8C6u;
    fill_rect_argb(buf, w, h, cx - 2, cy - 2, 5, 5, ring);
    fill_rect_argb(buf, w, h, cx - 1, cy - 1, 3, 3, body);
    put_px(buf, w, h, cx - 1, cy - 1, spec);
}

void fill_chamfered_rect_vgrad(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                               int chamfer, uint32_t top_col, uint32_t bot_col) {
    if (rw <= 0 || rh <= 0) return;
    const int c = std::clamp(chamfer, 0, std::min(rw, rh) / 3);
    for (int dy = 0; dy < rh; ++dy) {
        const int py = y + dy;
        if (py < 0 || py >= h) continue;
        int inset = 0;
        if (dy < c) inset = c - dy;
        else if (dy >= rh - c) inset = dy - (rh - c - 1);
        const int x0 = std::max(0, x + inset);
        const int x1 = std::min(w, x + rw - inset);
        const float t = (rh > 1) ? static_cast<float>(dy) / static_cast<float>(rh - 1) : 0.0f;
        const uint32_t col = lerp_color(top_col, bot_col, t);
        uint32_t* row = buf + py * w;
        for (int px = x0; px < x1; ++px) {
            row[px] = col;
        }
    }
}

void draw_chamfered_outline(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                            int chamfer, uint32_t top_col, uint32_t bot_col) {
    const int c = std::clamp(chamfer, 0, std::min(rw, rh) / 3);
    const int x1 = x + rw - 1;
    const int y1 = y + rh - 1;
    // Top & left specular highlights
    draw_line(buf, w, h, x + c, y, x1 - c, y, top_col);
    draw_line(buf, w, h, x, y + c, x, y1 - c, top_col);
    draw_line(buf, w, h, x, y + c, x + c, y, top_col);
    draw_line(buf, w, h, x1 - c, y, x1, y + c, top_col);
    // Bottom & right deep shadows
    draw_line(buf, w, h, x + c, y1, x1 - c, y1, bot_col);
    draw_line(buf, w, h, x1, y + c, x1, y1 - c, bot_col);
    draw_line(buf, w, h, x, y1 - c, x + c, y1, bot_col);
    draw_line(buf, w, h, x1 - c, y1, x1, y1 - c, bot_col);
}

// Fast deterministic PRNG for cached burning-city backdrop & embers
inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

void render_warzone_backdrop_uncached(uint32_t* buf, int w, int h) {
    // 1. Smoky war-torn twilight sky + dramatic fiery inferno blooms (matching Nano Banana mockups!)
    const float fw = static_cast<float>(std::max(1, w));
    const float fh = static_cast<float>(std::max(1, h));

    struct Bloom { float cx, cy, rx, ry, power; uint32_t col; };
    const Bloom blooms[5] = {
        { 0.72f * fw, 0.44f * fh, 0.34f * fw, 0.32f * fh, 0.85f, 0x00FF7B1Cu }, // Main right inferno fireball
        { 0.86f * fw, 0.56f * fh, 0.28f * fw, 0.28f * fh, 0.70f, 0x00FF4A10u }, // Lower-right blazing city fire
        { 0.50f * fw, 0.62f * fh, 0.32f * fw, 0.25f * fh, 0.48f, 0x00D8420Cu }, // Mid horizon embers
        { 0.20f * fw, 0.72f * fh, 0.26f * fw, 0.26f * fh, 0.35f, 0x00B83410u }, // Left skyline glow
        { 0.74f * fw, 0.14f * fh, 0.12f * fw, 0.12f * fh, 0.38f, 0x00FF9628u }, // High aerial explosion flash
    };

    for (int y = 0; y < h; ++y) {
        const float ty = static_cast<float>(y) / fh;
        // Base smoky dark-charcoal-to-ember gradient
        const uint32_t row_base = lerp_color(0xFF141518u, 0xFF1E110Cu, ty);
        uint32_t* row = buf + y * w;
        for (int x = 0; x < w; ++x) {
            uint32_t c = row_base;
            for (const auto& b : blooms) {
                const float dx = (static_cast<float>(x) - b.cx) / b.rx;
                const float dy = (static_cast<float>(y) - b.cy) / b.ry;
                const float d2 = dx * dx + dy * dy;
                if (d2 < 1.35f) {
                    const float falloff = std::max(0.0f, 1.0f - std::sqrt(d2) / 1.16f);
                    const float k = falloff * falloff * b.power;
                    c = add_glow(c, b.col, k);
                }
            }
            // Subtle warm core flare inside main fireball
            {
                const float dx = (static_cast<float>(x) - 0.73f * fw) / (0.14f * fw);
                const float dy = (static_cast<float>(y) - 0.46f * fh) / (0.13f * fh);
                const float d2 = dx * dx + dy * dy;
                if (d2 < 1.0f) {
                    const float k = (1.0f - d2) * (1.0f - d2) * 0.55f;
                    c = add_glow(c, 0x00FFE47Au, k);
                }
            }
            // Subtle vignette toward extreme edges
            const float ex = (static_cast<float>(x) / fw - 0.5f) * 2.0f;
            const float ey = (static_cast<float>(y) / fh - 0.5f) * 2.0f;
            const float vig = std::clamp(1.0f - (ex * ex * 0.20f + ey * ey * 0.22f), 0.55f, 1.0f);
            const uint32_t r = static_cast<uint32_t>(((c >> 16) & 0xFFu) * vig);
            const uint32_t g = static_cast<uint32_t>(((c >>  8) & 0xFFu) * vig);
            const uint32_t bl = static_cast<uint32_t>((c & 0xFFu) * vig);
            row[x] = 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
    }

    // 2. Dark silhouetted futuristic skyscrapers / bombed-out city skyline along lower half
    int bx = 0;
    uint32_t seed = 0xDD022001u;
    while (bx < w) {
        seed = hash32(seed + 17u);
        const int bw = 18 + static_cast<int>(seed % 34u);
        seed = hash32(seed + 31u);
        const int bh = static_cast<int>(fh * (0.16f + static_cast<float>(seed % 36u) / 100.0f));
        const int top_y = h - bh;
        // Distant silhouette darker near bottom, warm rim on top edge
        fill_vgrad(buf, w, h, bx, top_y, bw - 2, bh, 0xFF1A1210u, 0xFF0A0809u);
        // Subtle lit window dots on buildings
        for (int wy = top_y + 6; wy < h - 38; wy += 8) {
            for (int wx = bx + 3; wx < bx + bw - 5; wx += 6) {
                if ((hash32(static_cast<uint32_t>(wx * 73 + wy * 131)) & 7u) == 0u) {
                    put_pixel_blend(buf, w, h, wx, wy, 0x66FF9E3Au);
                    put_pixel_blend(buf, w, h, wx + 1, wy, 0x44FF7220u);
                }
            }
        }
        bx += bw;
    }

    // 3. Subtle translucent amber/emerald honeycomb tactical overlay mesh
    constexpr int kR = 26;
    const int dx = 45;
    const int dy = 39;
    const uint32_t hex_col = 0x2268D89Cu;
    for (int row = -1; row * dy < h + kR * 2; ++row) {
        const int offset_x = (row & 1) ? (dx / 2) : 0;
        for (int col = -1; col * dx < w + kR * 2; ++col) {
            draw_hex_outline(buf, w, h, col * dx + offset_x, row * dy, kR, hex_col);
        }
    }

    // 4. Floating glowing fire sparks / rising battle embers
    for (int i = 0; i < 64; ++i) {
        const uint32_t h1 = hash32(0xBEE50000u + static_cast<uint32_t>(i) * 97u);
        const uint32_t h2 = hash32(h1 ^ 0xA55A1234u);
        const int sx = static_cast<int>(h1 % static_cast<uint32_t>(w));
        const int sy = static_cast<int>(h2 % static_cast<uint32_t>(h));
        const bool bright = ((h1 >> 20) & 3u) == 0u;
        put_pixel_blend(buf, w, h, sx, sy, bright ? 0xDDFFE070u : 0x99FF8224u);
        if (bright) {
            put_pixel_blend(buf, w, h, sx + 1, sy, 0x77FF9020u);
            put_pixel_blend(buf, w, h, sx, sy + 1, 0x77FF6014u);
        }
    }

    // 5. Armored top & bottom steel rail accents
    fill_rect_argb(buf, w, h, 0, 0, w, 3, Theme::kSteelLight);
    fill_rect_argb(buf, w, h, 0, 3, w, 2, Theme::kSteelDark);
    fill_rect_argb(buf, w, h, 0, h - 3, w, 3, Theme::kSteelDark);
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

void draw_hazard_stripes(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                         uint32_t col_a, uint32_t col_b, int period) {
    if (rw <= 0 || rh <= 0 || period < 2) return;
    const int y0 = std::max(0, y);
    const int y1 = std::min(h, y + rh);
    const int x0 = std::max(0, x);
    const int x1 = std::min(w, x + rw);
    const int half = period / 2;
    for (int py = y0; py < y1; ++py) {
        uint32_t* row = buf + py * w;
        for (int px = x0; px < x1; ++px) {
            const int v = ((px + py) % period + period) % period;
            row[px] = (v < half) ? col_a : col_b;
        }
    }
}

void draw_led_orb(uint32_t* buf, int w, int h, int cx, int cy, int r,
                  uint32_t core_col, uint32_t glow_col) {
    if (r < 2) return;
    const int outer = r + 3;
    const float fr = static_cast<float>(r);
    for (int dy = -outer; dy <= outer; ++dy) {
        const int py = cy + dy;
        if (py < 0 || py >= h) continue;
        for (int dx = -outer; dx <= outer; ++dx) {
            const int px = cx + dx;
            if (px < 0 || px >= w) continue;
            const float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            if (dist <= fr - 0.5f) {
                // Inner glowing 3D orb gradient
                const float nx = static_cast<float>(dx) / fr;
                const float ny = static_cast<float>(dy) / fr;
                const float spec_d = std::sqrt((nx + 0.35f) * (nx + 0.35f) + (ny + 0.35f) * (ny + 0.35f));
                const float shade = std::clamp(1.0f - (dist / fr) * 0.55f, 0.25f, 1.0f);
                uint32_t c = lerp_color(glow_col, core_col, shade);
                if (spec_d < 0.42f) {
                    const float sp = (1.0f - spec_d / 0.42f);
                    c = lerp_color(c, 0xFFFFFFFFu, sp * sp * 0.85f);
                }
                buf[py * w + px] = c;
            } else if (dist <= fr + 1.4f) {
                // Machined gunmetal bezel socket ring
                const uint32_t rim = (dx + dy < 0) ? 0xFF707E8Cu : 0xFF1A2028u;
                buf[py * w + px] = rim;
            } else if (dist <= static_cast<float>(outer)) {
                // Soft outer ambient LED glow halo
                const float a = (1.0f - (dist - (fr + 1.4f)) / 2.2f);
                const uint32_t alpha = static_cast<uint32_t>(std::clamp(a * 110.0f, 0.0f, 140.0f));
                put_pixel_blend(buf, w, h, px, py, (alpha << 24) | (glow_col & 0x00FFFFFFu));
            }
        }
    }
}

void fill_honeycomb_bg(uint32_t* buf, int w, int h, uint32_t /*base_top*/, uint32_t /*base_bot*/) {
    struct CachedBg {
        int w = 0;
        int h = 0;
        std::vector<uint32_t> pixels;
    };
    static std::array<CachedBg, 4> caches{};
    static size_t next_slot = 0;

    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    for (auto& c : caches) {
        if (c.w == w && c.h == h && c.pixels.size() == n) {
            std::memcpy(buf, c.pixels.data(), n * sizeof(uint32_t));
            return;
        }
    }
    auto& slot = caches[next_slot % caches.size()];
    next_slot++;
    slot.w = w;
    slot.h = h;
    slot.pixels.resize(n);
    render_warzone_backdrop_uncached(slot.pixels.data(), w, h);
    std::memcpy(buf, slot.pixels.data(), n * sizeof(uint32_t));
}

void draw_steel_rivet(uint32_t* buf, int w, int h, int cx, int cy, bool golden) {
    draw_rivet(buf, w, h, cx, cy, golden);
}

void blit_argb_scaled(uint32_t* buf, int w, int h,
                      int dst_x, int dst_y, int dst_w, int dst_h,
                      const uint32_t* src, int sw, int sh) {
    if (!buf || !src || dst_w <= 0 || dst_h <= 0 || sw <= 0 || sh <= 0) return;

    const int x0 = std::max(0, dst_x);
    const int y0 = std::max(0, dst_y);
    const int x1 = std::min(w, dst_x + dst_w);
    const int y1 = std::min(h, dst_y + dst_h);

    for (int py = y0; py < y1; ++py) {
        const float fy = ((static_cast<float>(py - dst_y) + 0.5f) * static_cast<float>(sh) /
                          static_cast<float>(dst_h)) - 0.5f;
        const int sy0 = std::clamp(static_cast<int>(std::floor(fy)), 0, sh - 1);
        const int sy1 = std::clamp(sy0 + 1, 0, sh - 1);
        const float wy = std::clamp(fy - static_cast<float>(sy0), 0.0f, 1.0f);

        for (int px = x0; px < x1; ++px) {
            const float fx = ((static_cast<float>(px - dst_x) + 0.5f) * static_cast<float>(sw) /
                              static_cast<float>(dst_w)) - 0.5f;
            const int sx0 = std::clamp(static_cast<int>(std::floor(fx)), 0, sw - 1);
            const int sx1 = std::clamp(sx0 + 1, 0, sw - 1);
            const float wx = std::clamp(fx - static_cast<float>(sx0), 0.0f, 1.0f);

            const uint32_t c00 = src[sy0 * sw + sx0];
            const uint32_t c10 = src[sy0 * sw + sx1];
            const uint32_t c01 = src[sy1 * sw + sx0];
            const uint32_t c11 = src[sy1 * sw + sx1];

            const float w00 = (1.0f - wx) * (1.0f - wy);
            const float w10 = wx * (1.0f - wy);
            const float w01 = (1.0f - wx) * wy;
            const float w11 = wx * wy;

            const float a00 = static_cast<float>((c00 >> 24) & 0xFFu);
            const float a10 = static_cast<float>((c10 >> 24) & 0xFFu);
            const float a01 = static_cast<float>((c01 >> 24) & 0xFFu);
            const float a11 = static_cast<float>((c11 >> 24) & 0xFFu);

            const float af = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
            if (af < 1.0f) continue;

            // Premultiplied-alpha bilinear filtering avoids dark fringes at sprite edges
            const auto sample_ch = [&](int shift) -> uint32_t {
                const float num =
                    static_cast<float>((c00 >> shift) & 0xFFu) * a00 * w00 +
                    static_cast<float>((c10 >> shift) & 0xFFu) * a10 * w10 +
                    static_cast<float>((c01 >> shift) & 0xFFu) * a01 * w01 +
                    static_cast<float>((c11 >> shift) & 0xFFu) * a11 * w11;
                return static_cast<uint32_t>(std::clamp(num / af, 0.0f, 255.0f));
            };

            const uint32_t a = static_cast<uint32_t>(std::clamp(af, 0.0f, 255.0f));
            const uint32_t r = sample_ch(16);
            const uint32_t g = sample_ch(8);
            const uint32_t b = sample_ch(0);
            put_pixel_blend(buf, w, h, px, py, (a << 24) | (r << 16) | (g << 8) | b);
        }
    }
}

namespace {

uint32_t decode_utf8_next(const std::string& s, size_t& i) {
    const unsigned char c0 = static_cast<unsigned char>(s[i++]);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && i < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[i++]);
        return ((static_cast<uint32_t>(c0 & 0x1Fu) << 6) | static_cast<uint32_t>(c1 & 0x3Fu));
    }
    if ((c0 & 0xF0u) == 0xE0u && i + 1u < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[i++]);
        const unsigned char c2 = static_cast<unsigned char>(s[i++]);
        return ((static_cast<uint32_t>(c0 & 0x0Fu) << 12) |
                (static_cast<uint32_t>(c1 & 0x3Fu) << 6) |
                 static_cast<uint32_t>(c2 & 0x3Fu));
    }
    if ((c0 & 0xF8u) == 0xF0u && i + 2u < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[i++]);
        const unsigned char c2 = static_cast<unsigned char>(s[i++]);
        const unsigned char c3 = static_cast<unsigned char>(s[i++]);
        return ((static_cast<uint32_t>(c0 & 0x07u) << 18) |
                (static_cast<uint32_t>(c1 & 0x3Fu) << 12) |
                (static_cast<uint32_t>(c2 & 0x3Fu) << 6) |
                 static_cast<uint32_t>(c3 & 0x3Fu));
    }
    return '?';
}

struct HiFontAtlasView {
    const HiGlyph* glyphs;
    const uint8_t* alpha;
    int cap_top;
    int cap_h;
};

HiFontAtlasView get_hi_font_atlas(HiFontSize sz, bool hidpi_2x = false) {
    if (hidpi_2x) {
        switch (sz) {
            case HiFontSize::Small:  return { kHiFontSmall2xGlyphs, kHiFontSmall2xAlpha, kHiFontSmall2xCapTop, kHiFontSmall2xCapH };
            case HiFontSize::Medium: return { kHiFontMed2xGlyphs,   kHiFontMed2xAlpha,   kHiFontMed2xCapTop,   kHiFontMed2xCapH };
            case HiFontSize::Large:
            case HiFontSize::XLarge:
            default:                 return { kHiFontLarge2xGlyphs, kHiFontLarge2xAlpha, kHiFontLarge2xCapTop, kHiFontLarge2xCapH };
        }
    }
    switch (sz) {
        case HiFontSize::Small:  return { kHiFontSmallGlyphs,  kHiFontSmallAlpha,  kHiFontSmallCapTop,  kHiFontSmallCapH };
        case HiFontSize::Medium: return { kHiFontMedGlyphs,    kHiFontMedAlpha,    kHiFontMedCapTop,    kHiFontMedCapH };
        case HiFontSize::XLarge: return { kHiFontXLargeGlyphs, kHiFontXLargeAlpha, kHiFontXLargeCapTop, kHiFontXLargeCapH };
        case HiFontSize::Large:
        default:                 return { kHiFontLargeGlyphs,  kHiFontLargeAlpha,  kHiFontLargeCapTop,  kHiFontLargeCapH };
    }
}

float cjk_hi_scale(HiFontSize sz, bool hidpi_2x) {
    // Master NotoSansCJK-Bold atlas is 21px (cap_h = 16), matching Small2x 1:1 natively!
    switch (sz) {
        case HiFontSize::Small:  return hidpi_2x ? 1.0000f : 0.5000f;
        case HiFontSize::Medium: return hidpi_2x ? 1.3750f : 0.6875f;
        case HiFontSize::XLarge: return hidpi_2x ? 1.6250f : 1.1875f;
        case HiFontSize::Large:
        default:                 return hidpi_2x ? 1.6250f : 0.8125f;
    }
}

int cjk_scaled_advance(uint8_t raw_adv, HiFontSize sz, bool hidpi_2x) {
    const int adv_1x = std::max(1, static_cast<int>(std::lround(static_cast<float>(raw_adv) * cjk_hi_scale(sz, false))));
    return hidpi_2x ? (adv_1x * 2) : adv_1x;
}

inline uint32_t sample_cjk_nibble(const uint8_t* alpha_base, const CjkHiGlyph& g, int sx, int sy) {
    if (sx < 0 || sx >= static_cast<int>(g.w) || sy < 0 || sy >= static_cast<int>(g.h)) return 0u;
    const uint32_t idx = static_cast<uint32_t>(sy) * static_cast<uint32_t>(g.w) + static_cast<uint32_t>(sx);
    const uint8_t byte = alpha_base[g.alpha_offset + (idx >> 1)];
    const uint32_t nib = ((idx & 1u) == 0u) ? ((byte >> 4) & 0x0Fu) : (byte & 0x0Fu);
    return nib * 17u; // 0..15 -> exact 0..255
}

struct HiDpiCmd {
    enum class Kind : uint8_t { Text, Bee, Fighter };
    Kind        kind = Kind::Text;
    int         x = 0;
    int         y = 0;
    int         radius = 0;
    uint32_t    top_col = 0;
    uint32_t    bot_col = 0;
    HiFontSize  sz = HiFontSize::Small;
    std::string text;
};

bool g_hidpi_overlay_active = false;
std::vector<HiDpiCmd> g_hidpi_cmds;

void rasterize_cjk_hi_glyph(uint32_t* buf, int w, int h, int pen_x, int y, int cap_h,
                            const CjkHiGlyph& g, const uint8_t* alpha_base,
                            float scale, bool shadow_pass, int sh_off,
                            uint32_t top_col, uint32_t bot_col) {
    if (g.w == 0u || g.h == 0u) return;

    // Fast 1:1 native path (Small2x = 90% of all menu & About UI text: zero resampling!)
    if (std::abs(scale - 1.0f) < 0.01f) {
        const int gx0 = pen_x + g.x_off;
        const int gy0 = y + g.y_off;
        for (int row = 0; row < static_cast<int>(g.h); ++row) {
            const int py = gy0 + row;
            const float t = std::clamp(static_cast<float>(py - y) / static_cast<float>(cap_h), 0.0f, 1.0f);
            const uint32_t rgb = (top_col == bot_col) ? (top_col & 0x00FFFFFFu)
                                                      : (lerp_color(top_col, bot_col, t) & 0x00FFFFFFu);
            for (int col = 0; col < static_cast<int>(g.w); ++col) {
                const uint32_t a = sample_cjk_nibble(alpha_base, g, col, row);
                if (a == 0u) continue;
                if (shadow_pass) {
                    if (a < 48u) continue;
                    const uint32_t sa = (a * 225u) >> 8;
                    put_pixel_blend(buf, w, h, gx0 + col + sh_off, py + sh_off, (sa << 24) | 0x00030608u);
                } else {
                    put_pixel_blend(buf, w, h, gx0 + col, py, (a << 24) | rgb);
                }
            }
        }
        return;
    }

    // Smooth bilinear-resampled anti-aliased path for 1x M2 Gadgets & Med2x/Large2x headers
    const int dst_w = std::max(1, static_cast<int>(std::ceil(static_cast<float>(g.w) * scale)));
    const int dst_h = std::max(1, static_cast<int>(std::ceil(static_cast<float>(g.h) * scale)));
    const int gx0 = pen_x + static_cast<int>(std::lround(static_cast<float>(g.x_off) * scale));
    const int gy0 = y + static_cast<int>(std::lround(static_cast<float>(g.y_off) * scale));
    const bool upscale = (scale > 1.05f);

    for (int row = 0; row < dst_h; ++row) {
        const float fy = (static_cast<float>(row) + 0.5f) / scale - 0.5f;
        const int sy0 = static_cast<int>(std::floor(fy));
        const int sy1 = sy0 + 1;
        const float wy = fy - static_cast<float>(sy0);
        const int py = gy0 + row;
        const float t = std::clamp(static_cast<float>(py - y) / static_cast<float>(cap_h), 0.0f, 1.0f);
        const uint32_t rgb = (top_col == bot_col) ? (top_col & 0x00FFFFFFu)
                                                  : (lerp_color(top_col, bot_col, t) & 0x00FFFFFFu);

        for (int col = 0; col < dst_w; ++col) {
            const float fx = (static_cast<float>(col) + 0.5f) / scale - 0.5f;
            const int sx0 = static_cast<int>(std::floor(fx));
            const int sx1 = sx0 + 1;
            const float wx = fx - static_cast<float>(sx0);

            const float a00 = static_cast<float>(sample_cjk_nibble(alpha_base, g, sx0, sy0));
            const float a10 = static_cast<float>(sample_cjk_nibble(alpha_base, g, sx1, sy0));
            const float a01 = static_cast<float>(sample_cjk_nibble(alpha_base, g, sx0, sy1));
            const float a11 = static_cast<float>(sample_cjk_nibble(alpha_base, g, sx1, sy1));
            float af = (a00 * (1.0f - wx) + a10 * wx) * (1.0f - wy) +
                       (a01 * (1.0f - wx) + a11 * wx) * wy;
            if (upscale) {
                af = std::clamp((af - 14.0f) * 1.12f, 0.0f, 255.0f);
            }
            const uint32_t a = static_cast<uint32_t>(std::clamp(af, 0.0f, 255.0f));
            if (a == 0u) continue;
            if (shadow_pass) {
                if (a < 48u) continue;
                const uint32_t sa = (a * 225u) >> 8;
                put_pixel_blend(buf, w, h, gx0 + col + sh_off, py + sh_off, (sa << 24) | 0x00030608u);
            } else {
                put_pixel_blend(buf, w, h, gx0 + col, py, (a << 24) | rgb);
            }
        }
    }
}

void rasterize_hi_text_direct(uint32_t* buf, int w, int h, int x, int y,
                              const std::string& text, uint32_t top_col, uint32_t bot_col,
                              const HiFontAtlasView& f, HiFontSize sz, bool hidpi_2x, int sh_off) {
    const int cap_h = std::max(1, f.cap_h);
    const int base_y = y - f.cap_top;
    const float cjk_sc = cjk_hi_scale(sz, hidpi_2x);
    const uint8_t* cjk_alpha = cjk_hi_alpha_data();

    // Pass 1: Single tight crisp dark drop shadow (unified across English & CJK!)
    // Pass 2: Contrast-sharpened metallic gradient foreground glyph (unified across English & CJK!)
    for (int pass = 0; pass < 2; ++pass) {
        const bool shadow_pass = (pass == 0);
        int pen_x = x;
        size_t idx = 0;
        while (idx < text.size()) {
            const uint32_t cp = decode_utf8_next(text, idx);
            if (cp < 0x80u) {
                const uint32_t c = (cp >= 32u && cp <= 126u) ? cp : static_cast<uint32_t>('?');
                const HiGlyph& g = f.glyphs[c - 32u];
                const uint8_t* src = f.alpha + g.alpha_offset;
                const int gx0 = pen_x + g.x_off;
                const int gy0 = base_y + g.y_off;
                for (int row = 0; row < g.h; ++row) {
                    const int py = gy0 + row;
                    const float t = std::clamp(static_cast<float>(py - y) / static_cast<float>(cap_h), 0.0f, 1.0f);
                    const uint32_t rgb = (top_col == bot_col) ? (top_col & 0x00FFFFFFu)
                                                              : (lerp_color(top_col, bot_col, t) & 0x00FFFFFFu);
                    for (int col = 0; col < g.w; ++col) {
                        const uint32_t a = src[row * g.w + col];
                        if (a == 0u) continue;
                        if (shadow_pass) {
                            if (a < 48u) continue;
                            const uint32_t sa = (a * 225u) >> 8;
                            put_pixel_blend(buf, w, h, gx0 + col + sh_off, py + sh_off, (sa << 24) | 0x00030608u);
                        } else {
                            put_pixel_blend(buf, w, h, gx0 + col, py, (a << 24) | rgb);
                        }
                    }
                }
                pen_x += g.advance;
            } else {
                const CjkHiGlyph* cg = find_cjk_hi_glyph(cp);
                if (cg) {
                    rasterize_cjk_hi_glyph(buf, w, h, pen_x, y, cap_h, *cg, cjk_alpha,
                                           cjk_sc, shadow_pass, sh_off, top_col, bot_col);
                    pen_x += cjk_scaled_advance(cg->advance, sz, hidpi_2x);
                } else {
                    const HiGlyph& g = f.glyphs['?' - 32u];
                    pen_x += g.advance;
                }
            }
        }
    }
}
} // namespace

void begin_hidpi_overlay() {
    g_hidpi_overlay_active = true;
    g_hidpi_cmds.clear();
}

void clear_hidpi_overlay_rect(int x, int y, int rw, int rh) {
    if (!g_hidpi_overlay_active) return;
    const int x1 = x + rw;
    const int y1 = y + rh;
    g_hidpi_cmds.erase(
        std::remove_if(g_hidpi_cmds.begin(), g_hidpi_cmds.end(), [&](const HiDpiCmd& cmd) {
            return cmd.x >= x && cmd.x < x1 && cmd.y >= y && cmd.y < y1;
        }),
        g_hidpi_cmds.end());
}

void flush_hidpi_overlay(uint32_t* buf_2x, int w2, int h2) {
    g_hidpi_overlay_active = false;
    if (!buf_2x || w2 <= 0 || h2 <= 0) {
        g_hidpi_cmds.clear();
        return;
    }
    for (const auto& cmd : g_hidpi_cmds) {
        if (cmd.kind == HiDpiCmd::Kind::Text) {
            const HiFontAtlasView f = get_hi_font_atlas(cmd.sz, true);
            rasterize_hi_text_direct(buf_2x, w2, h2, cmd.x * 2, cmd.y * 2,
                                     cmd.text, cmd.top_col, cmd.bot_col, f, cmd.sz, true, 2);
        } else if (cmd.kind == HiDpiCmd::Kind::Bee) {
            const int dst_sz = std::max(32, (cmd.radius * 2 + 8) * 2);
            blit_argb_scaled(buf_2x, w2, h2, cmd.x * 2 - dst_sz / 2, cmd.y * 2 - dst_sz / 2,
                             dst_sz, dst_sz, kBeeMedallionArgb, kBeeMedallionW, kBeeMedallionH);
        } else if (cmd.kind == HiDpiCmd::Kind::Fighter) {
            constexpr int kDstW = 168;
            constexpr int kDstH = 192;
            blit_argb_scaled(buf_2x, w2, h2, cmd.x * 2 - kDstW / 2, cmd.y * 2 - kDstH / 2,
                             kDstW, kDstH, kFighter3DArgb, kFighter3DW, kFighter3DH);
        }
    }
    g_hidpi_cmds.clear();
}

int measure_hi_text(const std::string& text, HiFontSize sz) {
    const HiFontAtlasView f = get_hi_font_atlas(sz, false);
    int total = 0;
    size_t idx = 0;
    while (idx < text.size()) {
        const uint32_t cp = decode_utf8_next(text, idx);
        if (cp < 0x80u) {
            const uint32_t c = (cp >= 32u && cp <= 126u) ? cp : static_cast<uint32_t>('?');
            total += f.glyphs[c - 32u].advance;
        } else {
            const CjkHiGlyph* cg = find_cjk_hi_glyph(cp);
            if (cg) {
                total += cjk_scaled_advance(cg->advance, sz, false);
            } else {
                total += f.glyphs['?' - 32u].advance;
            }
        }
    }
    return total;
}

int measure_ui_text(const std::string& text, int scale) {
    return measure_hi_text(text, (scale >= 2) ? HiFontSize::Large : HiFontSize::Small);
}

void upscale_sharp_2x(const uint32_t* src, int sw, int sh, uint32_t* dst) {
    if (!src || !dst || sw <= 0 || sh <= 0) return;
    const int dw = sw * 2;
    for (int y = 0; y < sh; ++y) {
        const uint32_t* srow = src + y * sw;
        uint32_t* drow0 = dst + (y * 2) * dw;
        uint32_t* drow1 = drow0 + dw;
        for (int x = 0; x < sw; ++x) {
            const uint32_t px = srow[x];
            drow0[x * 2]     = px;
            drow0[x * 2 + 1] = px;
            drow1[x * 2]     = px;
            drow1[x * 2 + 1] = px;
        }
    }
}

void draw_hi_text(uint32_t* buf, int w, int h, int x, int y,
                  const std::string& text, uint32_t top_col, uint32_t bot_col,
                  HiFontSize sz) {
    if (!buf || text.empty()) return;

    if (g_hidpi_overlay_active) {
        HiDpiCmd cmd{};
        cmd.kind = HiDpiCmd::Kind::Text;
        cmd.x = x;
        cmd.y = y;
        cmd.top_col = top_col;
        cmd.bot_col = bot_col;
        cmd.sz = sz;
        cmd.text = text;
        g_hidpi_cmds.push_back(std::move(cmd));
        return;
    }

    const HiFontAtlasView f = get_hi_font_atlas(sz, false);
    const int sh_off = (sz == HiFontSize::XLarge) ? 2 : 1;
    rasterize_hi_text_direct(buf, w, h, x, y, text, top_col, bot_col, f, sz, false, sh_off);
}

void draw_tactical_card(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                        uint32_t bg_col, uint32_t border_col, uint32_t top_accent) {
    if (rw < 12 || rh < 12) return;

    const bool is_amber_sel = (border_col == Theme::kAmberBright || bg_col == Theme::kBgSelected);
    const int ch = (rw >= 100 && rh >= 48) ? 5 : 3;

    // 1. Soft outer glow halo for active/selected golden card
    if (is_amber_sel) {
        draw_chamfered_outline(buf, w, h, x - 2, y - 2, rw + 4, rh + 4, ch + 1, 0x55FFB822u, 0x44FF8810u);
        draw_chamfered_outline(buf, w, h, x - 1, y - 1, rw + 2, rh + 2, ch, 0xAAFFCC44u, 0x88D88214u);
    }

    // 2. Armored Gunmetal (or Heated Gold) Outer Bevel Frame (4px thick)
    const uint32_t frame_top = is_amber_sel ? 0xFFE8A828u : 0xFF566270u;
    const uint32_t frame_bot = is_amber_sel ? 0xFF7B4A0Eu : 0xFF28303Au;
    const uint32_t hi_rim    = is_amber_sel ? 0xFFFFEE96u : 0xFF8392A2u;
    const uint32_t lo_rim    = is_amber_sel ? 0xFF4A2A06u : 0xFF10151Au;

    fill_chamfered_rect_vgrad(buf, w, h, x, y, rw, rh, ch, frame_top, frame_bot);
    draw_chamfered_outline(buf, w, h, x, y, rw, rh, ch, hi_rim, lo_rim);
    draw_chamfered_outline(buf, w, h, x + 1, y + 1, rw - 2, rh - 2, std::max(1, ch - 1),
                           is_amber_sel ? 0xFFFFD866u : 0xFF647280u,
                           is_amber_sel ? 0xFF5C3608u : 0xFF1B222Au);

    // 3. Recessed Inner CRT Tactical Radar Screen
    const int pad = (rw >= 80 && rh >= 42) ? 4 : 3;
    const int ix = x + pad;
    const int iy = y + pad;
    const int iw = rw - pad * 2;
    const int ih = rh - pad * 2;

    if (iw > 4 && ih > 4) {
        // Choose rich CRT emerald-teal gradient (or warm amber CRT when selected)
        uint32_t crt_top = 0xFF0E2923u;
        uint32_t crt_bot = 0xFF061613u;
        uint32_t grid_col = 0x2642D89Cu;
        if (is_amber_sel) {
            crt_top = 0xFF36260Eu;
            crt_bot = 0xFF1C1408u;
            grid_col = 0x2AFFC844u;
        } else if (bg_col == 0xFF1E1418u || border_col == Theme::kCrimson) {
            crt_top = 0xFF281216u;
            crt_bot = 0xFF14090Cu;
            grid_col = 0x24FF4858u;
        }

        fill_vgrad(buf, w, h, ix, iy, iw, ih, crt_top, crt_bot);

        // Crisp CRT tactical radar grid lines (auto-scales to 24px for HiDPI 480x960 panels!)
        const int gstep = (w == 480 && h == 960) ? 24 : 12;
        for (int gx = ix + gstep; gx < ix + iw - 1; gx += gstep) {
            for (int gy = iy + 1; gy < iy + ih - 1; ++gy) {
                put_pixel_blend(buf, w, h, gx, gy, grid_col);
            }
        }
        for (int gy = iy + gstep; gy < iy + ih - 1; gy += gstep) {
            for (int gx = ix + 1; gx < ix + iw - 1; ++gx) {
                put_pixel_blend(buf, w, h, gx, gy, grid_col);
            }
        }
        // Subtle horizontal CRT phosphor scanlines
        for (int gy = iy + 2; gy < iy + ih - 1; gy += 3) {
            for (int gx = ix + 1; gx < ix + iw - 1; ++gx) {
                put_pixel_blend(buf, w, h, gx, gy, 0x16000000u);
            }
        }

        // Recessed inner shadow & accent glow rim
        const uint32_t inner_rim = is_amber_sel ? 0xFFFFCA44u
                                 : (top_accent != 0 ? top_accent : 0xFF2E7866u);
        draw_rect_outline_argb(buf, w, h, ix - 1, iy - 1, iw + 2, ih + 2, 0xFF0A0E12u);
        draw_rect_outline_argb(buf, w, h, ix, iy, iw, ih, (0x88u << 24) | (inner_rim & 0x00FFFFFFu));
        put_pixel_blend(buf, w, h, ix, iy, inner_rim);
    }

    // 4. Crisp 3x3 metallic corner rivets on bezel corners
    if (rw >= 90 && rh >= 46) {
        auto pin = [&](int rx, int ry) {
            const uint32_t ring = is_amber_sel ? 0xFF4A2804u : 0xFF141A20u;
            const uint32_t spec = is_amber_sel ? 0xFFFFF4B8u : 0xFFB8C6D4u;
            fill_rect_argb(buf, w, h, rx - 1, ry - 1, 3, 3, ring);
            put_px(buf, w, h, rx, ry, spec);
        };
        pin(x + 3, y + 3);
        pin(x + rw - 4, y + 3);
        pin(x + 3, y + rh - 4);
        pin(x + rw - 4, y + rh - 4);
    }

    // Subtle top-bezel industrial caution ticks when top_accent is amber/gold
    if (top_accent != 0 && rw >= 110) {
        const int strip_w = std::min(56, rw / 5);
        const int strip_x = x + rw - strip_w - 18;
        draw_hazard_stripes(buf, w, h, strip_x, y + 1, strip_w, 3,
                            is_amber_sel ? 0xFFFFE57Cu : top_accent, 0xFF1A2026u, 6);
    }
}

void draw_text_shadow(uint32_t* buf, int w, int h, int x, int y,
                      const std::string& text, uint32_t fg, int scale) {
    if (!buf || text.empty()) return;
    const HiFontSize fsz = (scale >= 2) ? HiFontSize::Large : HiFontSize::Small;
    draw_hi_text(buf, w, h, x, y, text, fg, fg, fsz);
}

void draw_badge(uint32_t* buf, int w, int h, int x, int y,
                const std::string& text, uint32_t bg_col, uint32_t fg_col, int scale) {
    const int pad_x = 5 * scale;
    const int pad_y = 3 * scale;
    const int tw = measure_ui_text(text, scale);
    const int th = (scale >= 2) ? 14 : 8;
    const int bw = tw + pad_x * 2;
    const int bh = th + pad_y * 2;
    fill_vgrad(buf, w, h, x, y, bw, bh, bg_col, lerp_color(bg_col, 0xFF040A08u, 0.45f));
    draw_rect_outline_argb(buf, w, h, x, y, bw, bh, fg_col);
    draw_rect_outline_argb(buf, w, h, x + 1, y + 1, std::max(1, bw - 2), std::max(1, bh - 2), 0xFF081410u);
    draw_text_shadow(buf, w, h, x + pad_x, y + pad_y, text, fg_col, scale);
}

void draw_tab_bar(uint32_t* buf, int w, int h, int x, int y, int total_w, int tab_h,
                  const char* const* labels, int count, int active_idx) {
    if (count <= 0) return;

    // Armored horizontal rail behind tabs
    fill_vgrad(buf, w, h, x + 2, y + tab_h / 2 - 4, total_w - 4, 8, 0xFF2A323Cu, 0xFF14181Eu);
    draw_rect_outline_argb(buf, w, h, x + 2, y + tab_h / 2 - 4, total_w - 4, 8, 0xFF485462u);

    // Rounded Gunmetal [LB] / [RB] Controller Bumper Caps
    const int wing = 36;
    auto draw_bumper = [&](int bx, const char* lbl) {
        fill_chamfered_rect_vgrad(buf, w, h, bx, y + 4, wing - 4, tab_h - 8, 4, 0xFF3E4854u, 0xFF1C222Au);
        draw_chamfered_outline(buf, w, h, bx, y + 4, wing - 4, tab_h - 8, 4, 0xFF7B8A9Au, 0xFF0E1216u);
        const int lw = measure_ui_text(lbl, 1);
        draw_text_shadow(buf, w, h, bx + ((wing - 4) - lw) / 2, y + (tab_h - 8) / 2, lbl, Theme::kAmberBright, 1);
    };
    draw_bumper(x, "LB");
    draw_bumper(x + total_w - (wing - 4), "RB");

    const int inner_x = x + wing;
    const int inner_w = total_w - wing * 2;
    const int gap = 6;
    const int tab_w = (inner_w - gap * (count - 1)) / count;

    for (int i = 0; i < count; ++i) {
        const int tx = inner_x + i * (tab_w + gap);
        const int tw = (i == count - 1) ? (inner_x + inner_w - tx) : tab_w;
        const bool active = (i == active_idx);

        if (active) {
            // Glowing Heated Amber Armored Tab Plate
            draw_chamfered_outline(buf, w, h, tx - 1, y - 1, tw + 2, tab_h + 2, 5, 0x88FFCC44u, 0x66D88414u);
            fill_chamfered_rect_vgrad(buf, w, h, tx, y, tw, tab_h, 5, 0xFFCF8A1Eu, 0xFF6B410Bu);
            draw_chamfered_outline(buf, w, h, tx, y, tw, tab_h, 5, 0xFFFFEE90u, 0xFF3E2204u);
            fill_chamfered_rect_vgrad(buf, w, h, tx + 3, y + 3, tw - 6, tab_h - 6, 3, 0xFF52380Eu, 0xFF2C1E08u);
            draw_chamfered_outline(buf, w, h, tx + 3, y + 3, tw - 6, tab_h - 6, 3, 0xFFFFC844u, 0xFF8C5A12u);
            // Small glowing amber indicator orb on right of wide active tabs (e.g. Launcher 4-tab bar)
            if (tw >= 120) {
                draw_led_orb(buf, w, h, tx + tw - 12, y + tab_h / 2, 3, 0xFFFFF2A0u, 0xFFFF9818u);
            }
        } else {
            // Brushed Gunmetal Armored Inactive Tab Plate
            fill_chamfered_rect_vgrad(buf, w, h, tx, y + 1, tw, tab_h - 2, 5, 0xFF4A5563u, 0xFF232A33u);
            draw_chamfered_outline(buf, w, h, tx, y + 1, tw, tab_h - 2, 5, 0xFF7B8A9Au, 0xFF10151Au);
            fill_chamfered_rect_vgrad(buf, w, h, tx + 3, y + 4, tw - 6, tab_h - 8, 3, 0xFF232C35u, 0xFF141A20u);
            draw_chamfered_outline(buf, w, h, tx + 3, y + 4, tw - 6, tab_h - 8, 3, 0xFF12181Eu, 0xFF3E4A56u);
            if (tw >= 80) {
                put_px(buf, w, h, tx + 6, y + 6, 0xFF8695A4u);
                put_px(buf, w, h, tx + tw - 7, y + 6, 0xFF8695A4u);
            }
        }

        const std::string lbl = labels[i];
        const int text_w = measure_ui_text(lbl, 1);
        const int lx = tx + std::max(6, (tw - text_w) / 2);
        const int ly = y + (tab_h - 8) / 2;
        draw_text_shadow(buf, w, h, lx, ly, lbl, active ? Theme::kAmberBright : Theme::kTextMid, 1);
    }
}

void draw_beestorm_header(uint32_t* buf, int w, int h,
                          const std::string& subtitle,
                          const std::string& status_badge,
                          bool status_native,
                          bool is_pause_header) {
    // Full-width riveted steel bulkhead bar (y: 0..59)
    fill_vgrad(buf, w, h, 0, 0, w, 58, 0xFF2B333Du, 0xFF151A20u);
    // Darker recessed center telemetry bay behind logo
    fill_vgrad(buf, w, h, 6, 5, w - 12, 48, 0xFF171E25u, 0xFF0E1318u);
    draw_rect_outline_argb(buf, w, h, 6, 5, w - 12, 48, 0xFF424E5Cu);

    // Top metallic highlight + industrial caution ticks on left/right bulkhead edges
    fill_rect_argb(buf, w, h, 0, 0, w, 2, 0xFF7B8A9Au);
    fill_rect_argb(buf, w, h, 0, 56, w, 2, 0xFF0A0D10u);
    fill_rect_argb(buf, w, h, 0, 58, w, 1, 0xFF4C5A68u);
    draw_hazard_stripes(buf, w, h, 76, 1, 34, 4, 0xFFD99A1Eu, 0xFF1A1E24u, 6);
    draw_hazard_stripes(buf, w, h, w - 110, 1, 34, 4, 0xFFD99A1Eu, 0xFF1A1E24u, 6);

    // Rivets at bulkhead corners
    draw_rivet(buf, w, h, 10, 9, false);
    draw_rivet(buf, w, h, 10, 49, false);
    draw_rivet(buf, w, h, w - 11, 9, false);
    draw_rivet(buf, w, h, w - 11, 49, false);

    // 3D Golden Hex-Wasp Medallion Emblem on left
    draw_wasp_emblem(buf, w, h, 36, 29, 21);

    if (!is_pause_header) {
        // Smooth Anti-Aliased Metallic Arcade Title: Silver "DO DONPACHI" + Crimson "II" + Fiery Gold "BEE STORM"
        const int tx = 70;
        const int ty = 11;
        const int w_ddp = measure_hi_text("DO DONPACHI", HiFontSize::Large);
        const int w_ii  = measure_hi_text("II", HiFontSize::Large);
        const int w_bs  = measure_hi_text("BEE STORM", HiFontSize::Large);
        const int x_ii  = tx + w_ddp + 7;
        const int x_bs  = x_ii + w_ii + 9;

        // Soft warm fiery glow behind "BEE STORM"
        const int glow_cx = x_bs + w_bs / 2;
        for (int gy = ty - 4; gy < ty + 20; ++gy) {
            for (int gx = x_bs - 8; gx < x_bs + w_bs + 10; ++gx) {
                const float dx = static_cast<float>(gx - glow_cx) / static_cast<float>(std::max(1, w_bs / 2 + 10));
                const float dy = static_cast<float>(gy - (ty + 7)) / 13.0f;
                const float d2 = dx * dx + dy * dy;
                if (d2 < 1.0f) {
                    const uint32_t a = static_cast<uint32_t>((1.0f - d2) * 62.0f);
                    put_pixel_blend(buf, w, h, gx, gy, (a << 24) | 0x00FF8814u);
                }
            }
        }

        draw_hi_text(buf, w, h, tx,   ty, "DO DONPACHI", 0xFFFFFFFFu, 0xFF98AEC0u, HiFontSize::Large);
        draw_hi_text(buf, w, h, x_ii, ty, "II",          0xFFFF7A86u, 0xFFCC182Eu, HiFontSize::Large);
        draw_hi_text(buf, w, h, x_bs, ty, "BEE STORM",   0xFFFFF4A8u, 0xFFE08814u, HiFontSize::Large);

        draw_text_shadow(buf, w, h, tx, 36, subtitle, Theme::kTextMid, 1);
    } else {
        draw_hi_text(buf, w, h, 68, 12, "PAUSED - BEE STORM TACTICAL MENU",
                     0xFFFFF4A8u, 0xFFE08814u, HiFontSize::Large);
        draw_text_shadow(buf, w, h, 68, 36, subtitle, Theme::kTextMid, 1);
    }

    // Right Armored Status Bay (Chamfered Teal-Cyan Steel Box + LED Dots + Bar, like mockup!)
    if (!status_badge.empty()) {
        const int tw = measure_ui_text(status_badge, 1);
        const int bay_w = std::max(146, tw + 28);
        const int bay_h = 38;
        const int bx = w - bay_w - 18;
        const int by = 10;
        const uint32_t accent = status_native ? Theme::kEmerald : Theme::kCyan;

        fill_chamfered_rect_vgrad(buf, w, h, bx, by, bay_w, bay_h, 5, 0xFF475763u, 0xFF1F2B32u);
        draw_chamfered_outline(buf, w, h, bx, by, bay_w, bay_h, 5, accent, 0xFF10191Eu);
        fill_vgrad(buf, w, h, bx + 4, by + 4, bay_w - 8, bay_h - 8, 0xFF0D2824u, 0xFF071715u);
        draw_rect_outline_argb(buf, w, h, bx + 4, by + 4, bay_w - 8, bay_h - 8, (0xAAu << 24) | (accent & 0x00FFFFFFu));

        // Centered status text + mini green LED dots + segmented bar below
        draw_text_shadow(buf, w, h, bx + (bay_w - tw) / 2, by + 10, status_badge, accent, 1);
        for (int d = 0; d < 4; ++d) {
            fill_rect_argb(buf, w, h, bx + 12 + d * 8, by + 24, 4, 4, accent);
        }
        fill_rect_argb(buf, w, h, bx + 50, by + 24, bay_w - 64, 4, 0xFF102A24u);
        fill_rect_argb(buf, w, h, bx + 50, by + 24, (bay_w - 64) * 3 / 4, 4, accent);
    }
}

void draw_launch_plate(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                       const std::string& title, const std::string& sub1, const std::string& sub2,
                       bool enabled) {
    // 1. Heavy Chamfered Armored Gunmetal Outer Frame + 4 Rivets
    const uint32_t glow_hi = enabled ? 0xAAFFD452u : 0x88FF384Cu;
    const uint32_t glow_lo = enabled ? 0x66C87610u : 0x55981822u;
    draw_chamfered_outline(buf, w, h, x - 2, y - 2, rw + 4, rh + 4, 7, glow_hi, glow_lo);
    fill_chamfered_rect_vgrad(buf, w, h, x, y, rw, rh, 6, 0xFF5D6A78u, 0xFF28303Au);
    draw_chamfered_outline(buf, w, h, x, y, rw, rh, 6, 0xFF8C9BA8u, 0xFF0E1216u);

    draw_rivet(buf, w, h, x + 6, y + 6, false);
    draw_rivet(buf, w, h, x + rw - 7, y + 6, false);
    draw_rivet(buf, w, h, x + 6, y + rh - 7, false);
    draw_rivet(buf, w, h, x + rw - 7, y + rh - 7, false);

    // 2. Top & Bottom Diagonal Industrial Caution Hazard Strips (signature mockup detail!)
    const uint32_t haz_col = enabled ? 0xFFE5A420u : 0xFFD03848u;
    draw_hazard_stripes(buf, w, h, x + 16, y + 2, rw - 32, 6, haz_col, 0xFF191D22u, 10);
    draw_hazard_stripes(buf, w, h, x + 16, y + rh - 8, rw - 32, 6, haz_col, 0xFF191D22u, 10);

    // 3. Glowing Heated Amber-Gold (or Crimson) Inner Screen with Radar Grid
    const int ix = x + 8;
    const int iy = y + 11;
    const int iw = rw - 16;
    const int ih = rh - 22;

    const uint32_t scr_top = enabled ? 0xFF5A3B0Cu : 0xFF3A141Au;
    const uint32_t scr_bot = enabled ? 0xFF241606u : 0xFF1A080Cu;
    const uint32_t rim_col = enabled ? Theme::kAmberBright : Theme::kCrimson;
    const uint32_t grd_col = enabled ? 0x26FFC844u : 0x22FF4458u;

    fill_vgrad(buf, w, h, ix, iy, iw, ih, scr_top, scr_bot);
    for (int gx = ix + 12; gx < ix + iw; gx += 12) {
        for (int gy = iy; gy < iy + ih; ++gy) put_pixel_blend(buf, w, h, gx, gy, grd_col);
    }
    for (int gy = iy + 12; gy < iy + ih; gy += 12) {
        for (int gx = ix; gx < ix + iw; ++gx) put_pixel_blend(buf, w, h, gx, gy, grd_col);
    }
    draw_rect_outline_argb(buf, w, h, ix - 1, iy - 1, iw + 2, ih + 2, 0xFF100B04u);
    draw_rect_outline_argb(buf, w, h, ix, iy, iw, ih, rim_col);
    draw_rect_outline_argb(buf, w, h, ix + 1, iy + 1, iw - 2, ih - 2, enabled ? 0xFF9E6412u : 0xFF701824u);

    // 4. Crisp Anti-Aliased Bold Metallic Title + Prompt Lines
    const HiFontSize fsz = (measure_hi_text(title, HiFontSize::Large) <= iw - 14)
                               ? HiFontSize::Large
                               : HiFontSize::Medium;
    const int bw = measure_hi_text(title, fsz);
    draw_hi_text(buf, w, h, ix + std::max(4, (iw - bw) / 2),
                 iy + (fsz == HiFontSize::Large ? 18 : 21),
                 title,
                 enabled ? 0xFFFFF8C4u : 0xFFFF7A86u,
                 enabled ? 0xFFE69618u : 0xFFC81A2Eu,
                 fsz);

    const int s1w = measure_ui_text(sub1, 1);
    draw_text_shadow(buf, w, h, ix + std::max(4, (iw - s1w) / 2), iy + 52, sub1, Theme::kTextHi, 1);

    const int s2w = measure_ui_text(sub2, 1);
    draw_text_shadow(buf, w, h, ix + std::max(4, (iw - s2w) / 2), iy + 70, sub2,
                     enabled ? Theme::kAmberBright : Theme::kTextMid, 1);
}

void draw_steel_footer(uint32_t* buf, int w, int h, const std::string& text, uint32_t fg_col) {
    const int fy = h - 32;
    fill_vgrad(buf, w, h, 0, fy, w, 32, 0xFF28303Au, 0xFF12161Cu);
    fill_rect_argb(buf, w, h, 0, fy, w, 2, 0xFF667484u);
    fill_rect_argb(buf, w, h, 0, fy + 2, w, 1, 0xFF0E1216u);
    // Subtle industrial caution hazard stripes near right corner (like mockup!)
    draw_hazard_stripes(buf, w, h, w - 120, fy + 2, 46, 5, 0xFFD99A1Eu, 0xFF181C22u, 8);
    draw_rivet(buf, w, h, 10, fy + 16, false);
    draw_rivet(buf, w, h, w - 11, fy + 16, false);
    draw_text_shadow(buf, w, h, 24, fy + 12, text, fg_col, 1);
}

void draw_briefing_fighter(uint32_t* buf, int w, int h, int cx, int cy) {
    if (g_hidpi_overlay_active) {
        HiDpiCmd cmd{};
        cmd.kind = HiDpiCmd::Kind::Fighter;
        cmd.x = cx;
        cmd.y = cy;
        g_hidpi_cmds.push_back(std::move(cmd));
        return;
    }
    // Blit true 3D glowing holographic Bee Storm fighter centered inside the CRT briefing bay
    constexpr int kDstW = 84;
    constexpr int kDstH = 96;
    blit_argb_scaled(buf, w, h, cx - kDstW / 2, cy - kDstH / 2, kDstW, kDstH,
                     kFighter3DArgb, kFighter3DW, kFighter3DH);
}

void draw_mini_fighter_3d(uint32_t* buf, int w, int h, int cx, int cy, int dst_w, int dst_h) {
    // Subtle warm golden-cyan radial backlight behind the 3D metallic miniature fighter
    const int rx = std::max(4, dst_w / 2);
    const int ry = std::max(4, dst_h / 2);
    for (int gy = cy - ry; gy <= cy + ry; ++gy) {
        for (int gx = cx - rx; gx <= cx + rx; ++gx) {
            const float dx = static_cast<float>(gx - cx) / static_cast<float>(rx);
            const float dy = static_cast<float>(gy - cy) / static_cast<float>(ry);
            const float d2 = dx * dx + dy * dy;
            if (d2 < 1.0f) {
                const uint32_t a = static_cast<uint32_t>((1.0f - d2) * 52.0f);
                put_pixel_blend(buf, w, h, gx, gy, (a << 24) | 0x00FFB828u);
            }
        }
    }
    blit_argb_scaled(buf, w, h, cx - dst_w / 2, cy - dst_h / 2, dst_w, dst_h,
                     kFighter3DArgb, kFighter3DW, kFighter3DH);
}

void draw_slider_bar(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                     float frac, uint32_t fill_col, uint32_t bg_col) {
    frac = std::clamp(frac, 0.0f, 1.0f);
    // 3D Machined Gunmetal Housing Frame (outer highlight bevel + recessed channel)
    fill_vgrad(buf, w, h, x, y, rw, rh, 0xFF141E22u, bg_col);
    draw_rect_outline_argb(buf, w, h, x, y, rw, rh, Theme::kSteelDark);
    fill_rect_argb(buf, w, h, x + 1, y, std::max(0, rw - 2), 1, Theme::kSteelLight);
    fill_rect_argb(buf, w, h, x + 1, y + rh - 1, std::max(0, rw - 2), 1, 0xFF0A0F14u);
    draw_rect_outline_argb(buf, w, h, x + 1, y + 1, std::max(0, rw - 2), std::max(0, rh - 2), 0xFF070C10u);

    const int inner_w = std::max(0, rw - 4);
    const int inner_h = std::max(1, rh - 4);
    const int fill_w = static_cast<int>(std::round(static_cast<float>(inner_w) * frac));
    if (fill_w > 0) {
        const uint32_t hi_c  = lerp_color(fill_col, 0xFFFFFFFFu, 0.42f);
        const uint32_t mid_c = fill_col;
        const uint32_t lo_c  = lerp_color(fill_col, 0xFF081014u, 0.42f);
        const int top_h = std::max(1, inner_h * 2 / 5);
        const int bot_h = std::max(0, inner_h - top_h);
        // Upper metallic gloss sheen + lower deep body gradient
        fill_vgrad(buf, w, h, x + 2, y + 2, fill_w, top_h, hi_c, mid_c);
        if (bot_h > 0) {
            fill_vgrad(buf, w, h, x + 2, y + 2 + top_h, fill_w, bot_h, mid_c, lo_c);
        }
        // Crisp specular highlight rim along top edge of filled bar
        fill_rect_argb(buf, w, h, x + 2, y + 2, fill_w, 1, lerp_color(fill_col, 0xFFFFFFFFu, 0.72f));
        // Machined segment dividers every 10 px
        for (int sx = x + 12; sx < x + 2 + fill_w; sx += 10) {
            fill_rect_argb(buf, w, h, sx, y + 2, 1, inner_h, 0xFF071110u);
            if (sx + 1 < x + 2 + fill_w) {
                fill_rect_argb(buf, w, h, sx + 1, y + 2, 1, inner_h, lerp_color(fill_col, 0xFFFFFFFFu, 0.30f));
            }
        }
    }
}

void draw_wasp_emblem(uint32_t* buf, int w, int h, int cx, int cy, int radius) {
    if (g_hidpi_overlay_active) {
        HiDpiCmd cmd{};
        cmd.kind = HiDpiCmd::Kind::Bee;
        cmd.x = cx;
        cmd.y = cy;
        cmd.radius = radius;
        g_hidpi_cmds.push_back(std::move(cmd));
        return;
    }
    // True 3D Golden Hex-Wasp Medallion scaled smoothly with bilinear filtering
    const int dst_sz = std::max(16, radius * 2 + 8);
    blit_argb_scaled(buf, w, h, cx - dst_sz / 2, cy - dst_sz / 2, dst_sz, dst_sz,
                     kBeeMedallionArgb, kBeeMedallionW, kBeeMedallionH);
}

void draw_ship_diagram(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, int ship_idx) {
    const uint32_t ship_col = (ship_idx == 0) ? Theme::kCrimson : (ship_idx == 1 ? Theme::kCyan : Theme::kEmerald);
    const uint32_t glow_col = (ship_idx == 0) ? 0x55FF3A4Eu : (ship_idx == 1 ? 0x5532D8FFu : 0x553EE68Au);

    draw_tactical_card(buf, w, h, x, y, rw, rh, Theme::kBgPanel, Theme::kBorderDim, ship_col);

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
        fill_triangle(buf, w, h, cx, cy - 14, cx - 22, cy + 12, cx + 22, cy + 12, ship_col);
        fill_triangle(buf, w, h, cx, cy - 10, cx - 7, cy + 14, cx + 7, cy + 14, Theme::kAmberBright);
    } else if (ship_idx == 1) {
        fill_triangle(buf, w, h, cx, cy - 18, cx - 12, cy + 12, cx + 12, cy + 12, ship_col);
        fill_triangle(buf, w, h, cx, cy - 16, cx - 4, cy + 14, cx + 4, cy + 14, 0xFFE6FAFFu);
    } else {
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
    draw_tactical_card(buf, w, h, x, y, rw, rh, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);
    draw_text_shadow(buf, w, h, x + 14, y + 10, "IGS PGM HARDWARE -> NATIVE PC STATIC RECOMPILATION", Theme::kAmberBright, 1);

    const int box_w = (rw - 60) / 3;
    const int box_h = 46;
    const int row1_y = y + 30;
    const int row2_y = y + 96;
    const int c0 = x + 16;
    const int c1 = c0 + box_w + 14;
    const int c2 = c1 + box_w + 14;

    draw_tactical_card(buf, w, h, c0, row1_y, box_w, box_h, Theme::kBgCard, Theme::kAmber, Theme::kAmber);
    draw_text_shadow(buf, w, h, c0 + 10, row1_y + 10, "MC68000 (20 MHz)", Theme::kAmberBright, 1);
    draw_text_shadow(buf, w, h, c0 + 10, row1_y + 24, "Lifted -> Native C++20", Theme::kEmerald, 1);

    draw_tactical_card(buf, w, h, c1, row1_y, box_w, box_h, Theme::kBgCard, Theme::kCyan, Theme::kCyan);
    draw_text_shadow(buf, w, h, c1 + 10, row1_y + 10, "IGS027A ARM7TDMI", Theme::kCyan, 1);
    draw_text_shadow(buf, w, h, c1 + 10, row1_y + 24, "Region + Protection", Theme::kTextMid, 1);

    draw_tactical_card(buf, w, h, c2, row1_y, box_w, box_h, Theme::kBgCard, Theme::kViolet, Theme::kViolet);
    draw_text_shadow(buf, w, h, c2 + 10, row1_y + 10, "Z80 + ICS2115", Theme::kViolet, 1);
    draw_text_shadow(buf, w, h, c2 + 10, row1_y + 24, "32-Voice WaveFront", Theme::kTextMid, 1);

    const int mid_y = row1_y + box_h + 10;
    draw_line(buf, w, h, c0 + box_w / 2, row1_y + box_h, c0 + box_w / 2, row2_y, Theme::kAmber);
    draw_line(buf, w, h, c1 + box_w / 2, row1_y + box_h, c1 + box_w / 2, mid_y, Theme::kCyan);
    draw_line(buf, w, h, c2 + box_w / 2, row1_y + box_h, c2 + box_w / 2, mid_y, Theme::kViolet);
    draw_line(buf, w, h, c0 + box_w / 2, mid_y, c2 + box_w / 2, mid_y, Theme::kAmberBright);

    const int wide_w = (rw - 46) / 2;
    draw_tactical_card(buf, w, h, c0, row2_y, wide_w, box_h, Theme::kBgCard, Theme::kEmerald, Theme::kEmerald);
    draw_text_shadow(buf, w, h, c0 + 10, row2_y + 10, "IGS023 VDP (448x224)", Theme::kEmerald, 1);
    draw_text_shadow(buf, w, h, c0 + 10, row2_y + 24, "BG + Sprite DMA + xBR/CRT", Theme::kTextMid, 1);

    const int c_right = c0 + wide_w + 14;
    draw_tactical_card(buf, w, h, c_right, row2_y, wide_w, box_h, Theme::kBgSelected, Theme::kAmberBright, Theme::kAmberBright);
    draw_text_shadow(buf, w, h, c_right + 10, row2_y + 10, "DDP2-RECOMP PC SHELL", Theme::kAmberBright, 1);
    draw_text_shadow(buf, w, h, c_right + 10, row2_y + 24, "M2 Gadgets + States + Replay", Theme::kTextHi, 1);

    draw_line(buf, w, h, c0 + wide_w, row2_y + box_h / 2, c_right, row2_y + box_h / 2, Theme::kAmberBright);
}

} // namespace ddp2::ui
