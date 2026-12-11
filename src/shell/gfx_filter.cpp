#include "ddp2/gfx_filter.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ddp2 {

namespace {

inline int color_diff_yuv(uint32_t c1, uint32_t c2) {
    if (c1 == c2) return 0;
    const int r = static_cast<int>((c1 >> 16) & 0xFFu) - static_cast<int>((c2 >> 16) & 0xFFu);
    const int g = static_cast<int>((c1 >>  8) & 0xFFu) - static_cast<int>((c2 >>  8) & 0xFFu);
    const int b = static_cast<int>((c1      ) & 0xFFu) - static_cast<int>((c2      ) & 0xFFu);
    const int y = std::abs(r * 299 + g * 587 + b * 114) / 1000;
    const int u = std::abs(-r * 169 - g * 331 + b * 500) / 1000;
    const int v = std::abs(r * 500 - g * 419 - b * 81) / 1000;
    return y * 48 + u * 7 + v * 6;
}

inline uint32_t blend_25_75(uint32_t a, uint32_t b) {
    // 25% a + 75% b
    const uint32_t r = ((((a >> 16) & 0xFFu) + 3u * ((b >> 16) & 0xFFu)) >> 2);
    const uint32_t g = ((((a >>  8) & 0xFFu) + 3u * ((b >>  8) & 0xFFu)) >> 2);
    const uint32_t bl = (((a & 0xFFu) + 3u * (b & 0xFFu)) >> 2);
    return 0xFF000000u | (r << 16) | (g << 8) | bl;
}

inline uint32_t blend_50_50(uint32_t a, uint32_t b) {
    return 0xFF000000u | (((a & 0xFEFEFEu) + (b & 0xFEFEFEu)) >> 1);
}

inline uint32_t scale_rgb_clamped(uint32_t c, int mr, int mg, int mb, int add_bloom) {
    const int r = std::clamp((static_cast<int>((c >> 16) & 0xFFu) * mr) / 256 + add_bloom, 0, 255);
    const int g = std::clamp((static_cast<int>((c >>  8) & 0xFFu) * mg) / 256 + add_bloom, 0, 255);
    const int b = std::clamp((static_cast<int>((c      ) & 0xFFu) * mb) / 256 + add_bloom, 0, 255);
    return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

inline int pixel_luma(uint32_t c) {
    const int r = static_cast<int>((c >> 16) & 0xFFu);
    const int g = static_cast<int>((c >>  8) & 0xFFu);
    const int b = static_cast<int>(c & 0xFFu);
    return (r * 77 + g * 150 + b * 29) >> 8;
}

void run_nearest_2x(const uint32_t* src, int w, int h, uint32_t* dst) {
    const int dw = w * 2;
    for (int y = 0; y < h; ++y) {
        const uint32_t* srow = src + y * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;
        for (int x = 0; x < w; ++x) {
            const uint32_t p = srow[x];
            d0[x * 2] = p;
            d0[x * 2 + 1] = p;
            d1[x * 2] = p;
            d1[x * 2 + 1] = p;
        }
    }
}

void run_scale2x(const uint32_t* src, int w, int h, uint32_t* dst) {
    const int dw = w * 2;
    for (int y = 0; y < h; ++y) {
        const int ym = (y > 0) ? (y - 1) : 0;
        const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
        const uint32_t* r_up = src + ym * w;
        const uint32_t* r_c  = src + y  * w;
        const uint32_t* r_dn = src + yp * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        for (int x = 0; x < w; ++x) {
            const int xm = (x > 0) ? (x - 1) : 0;
            const int xp = (x + 1 < w) ? (x + 1) : (w - 1);
            const uint32_t B = r_up[x];
            const uint32_t D = r_c[xm];
            const uint32_t E = r_c[x];
            const uint32_t F = r_c[xp];
            const uint32_t H = r_dn[x];

            uint32_t e0 = E, e1 = E, e2 = E, e3 = E;
            if (B != H && D != F) {
                if (D == B) e0 = D;
                if (B == F) e1 = F;
                if (D == H) e2 = D;
                if (H == F) e3 = F;
            }
            d0[x * 2]     = e0;
            d0[x * 2 + 1] = e1;
            d1[x * 2]     = e2;
            d1[x * 2 + 1] = e3;
        }
    }
}

void run_xbr_lite_2x(const uint32_t* src, int w, int h, uint32_t* dst) {
    // Fast diagonal-aware 2x edge upscaler inspired by xBR (weighted YUV corner matching)
    const int dw = w * 2;
    constexpr int kEqThresh = 960; // Perceptual YUV match tolerance for anti-aliased sprite edges

    for (int y = 0; y < h; ++y) {
        const int ym = (y > 0) ? (y - 1) : 0;
        const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
        const uint32_t* r_up = src + ym * w;
        const uint32_t* r_c  = src + y  * w;
        const uint32_t* r_dn = src + yp * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        for (int x = 0; x < w; ++x) {
            const int xm = (x > 0) ? (x - 1) : 0;
            const int xp = (x + 1 < w) ? (x + 1) : (w - 1);

            const uint32_t A = r_up[xm], B = r_up[x], C = r_up[xp];
            const uint32_t D = r_c[xm],  E = r_c[x],  F = r_c[xp];
            const uint32_t G = r_dn[xm], H = r_dn[x], I = r_dn[xp];

            uint32_t e0 = E, e1 = E, e2 = E, e3 = E;

            const bool bh_diff = color_diff_yuv(B, H) > kEqThresh;
            const bool df_diff = color_diff_yuv(D, F) > kEqThresh;

            if (bh_diff && df_diff) {
                // Top-left corner (e0): compare diagonal (D-B) vs (E-A)
                if (color_diff_yuv(D, B) <= kEqThresh) {
                    const int w_edge = color_diff_yuv(E, C) + color_diff_yuv(E, G) + color_diff_yuv(D, B);
                    const int w_diag = color_diff_yuv(D, A) + color_diff_yuv(B, A) + color_diff_yuv(E, D);
                    const uint32_t edge_col = blend_50_50(D, B);
                    e0 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
                }
                // Top-right corner (e1): compare diagonal (B-F) vs (E-C)
                if (color_diff_yuv(B, F) <= kEqThresh) {
                    const int w_edge = color_diff_yuv(E, A) + color_diff_yuv(E, I) + color_diff_yuv(B, F);
                    const int w_diag = color_diff_yuv(B, C) + color_diff_yuv(F, C) + color_diff_yuv(E, F);
                    const uint32_t edge_col = blend_50_50(B, F);
                    e1 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
                }
                // Bottom-left corner (e2): compare diagonal (D-H) vs (E-G)
                if (color_diff_yuv(D, H) <= kEqThresh) {
                    const int w_edge = color_diff_yuv(E, A) + color_diff_yuv(E, I) + color_diff_yuv(D, H);
                    const int w_diag = color_diff_yuv(D, G) + color_diff_yuv(H, G) + color_diff_yuv(E, D);
                    const uint32_t edge_col = blend_50_50(D, H);
                    e2 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
                }
                // Bottom-right corner (e3): compare diagonal (H-F) vs (E-I)
                if (color_diff_yuv(H, F) <= kEqThresh) {
                    const int w_edge = color_diff_yuv(E, C) + color_diff_yuv(E, G) + color_diff_yuv(H, F);
                    const int w_diag = color_diff_yuv(H, I) + color_diff_yuv(F, I) + color_diff_yuv(E, F);
                    const uint32_t edge_col = blend_50_50(H, F);
                    e3 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
                }
            }

            d0[x * 2]     = e0;
            d0[x * 2 + 1] = e1;
            d1[x * 2]     = e2;
            d1[x * 2 + 1] = e3;
        }
    }
}

void run_crt_phosphor_2x(const uint32_t* src, int w, int h, uint32_t* dst) {
    // 2x Arcade CRT aperture-grille phosphor mask + bright bullet/laser horizontal halation bloom
    const int dw = w * 2;
    for (int y = 0; y < h; ++y) {
        const uint32_t* r_c = src + y * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        for (int x = 0; x < w; ++x) {
            const uint32_t c  = r_c[x];
            const uint32_t cl = r_c[(x > 0) ? (x - 1) : 0];
            const uint32_t cr = r_c[(x + 1 < w) ? (x + 1) : (w - 1)];

            // Subtle phosphor bloom on bright bullets / explosions (luma > 180)
            const int l_self = pixel_luma(c);
            const int l_nbr  = std::max(pixel_luma(cl), pixel_luma(cr));
            const int bloom  = (l_nbr > 190) ? ((l_nbr - 190) / 3) : 0;

            // Aperture-grille alternating warm/cool subpixel tint on primary scanline
            const uint32_t p_left  = scale_rgb_clamped(c, 272, 252, 240, bloom);
            const uint32_t p_right = scale_rgb_clamped(c, 242, 266, 274, bloom);

            // Secondary scanline is darker on dim areas, brighter on glowing bullets (beam bloom!)
            const int sl_gain = 164 + (l_self * 68) / 255; // 164..232 / 256
            const uint32_t p_sl0 = scale_rgb_clamped(c, sl_gain + 8, sl_gain, sl_gain - 6, bloom / 2);
            const uint32_t p_sl1 = scale_rgb_clamped(c, sl_gain - 6, sl_gain + 4, sl_gain + 10, bloom / 2);

            d0[x * 2]     = p_left;
            d0[x * 2 + 1] = p_right;
            d1[x * 2]     = p_sl0;
            d1[x * 2 + 1] = p_sl1;
        }
    }
}

} // namespace

void apply_graphics_filter_2x(GraphicsFilter filter,
                              const uint32_t* src,
                              int src_w,
                              int src_h,
                              uint32_t* dst) {
    if (!src || !dst || src_w <= 0 || src_h <= 0) return;
    switch (filter) {
        case GraphicsFilter::SharpPixel:  run_nearest_2x(src, src_w, src_h, dst); break;
        case GraphicsFilter::Scale2x:     run_scale2x(src, src_w, src_h, dst); break;
        case GraphicsFilter::XbrLite2x:   run_xbr_lite_2x(src, src_w, src_h, dst); break;
        case GraphicsFilter::CrtPhosphor: run_crt_phosphor_2x(src, src_w, src_h, dst); break;
    }
}

} // namespace ddp2
