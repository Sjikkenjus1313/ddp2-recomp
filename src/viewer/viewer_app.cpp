#include "ddp2/viewer_app.h"
#include "ddp2/crc32.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ddp2 {

namespace {

constexpr int kHeaderHeight = 52;
constexpr int kFooterHeight = 36;
constexpr int kSidebarWidth = 310;

constexpr uint32_t kColBg        = 0xFF12151Du;
constexpr uint32_t kColPanel     = 0xFF1A1F2Cu;
constexpr uint32_t kColHeader    = 0xFF0E1118u;
constexpr uint32_t kColBorder    = 0xFF2D364Bu;
constexpr uint32_t kColAccent    = 0xFFF5A623u; // Bee Storm Amber
constexpr uint32_t kColCyan      = 0xFF4FC3F7u;
constexpr uint32_t kColOk        = 0xFF4CD964u;
constexpr uint32_t kColWarn      = 0xFFFFCC00u;
constexpr uint32_t kColError     = 0xFFFF4D4Du;
constexpr uint32_t kColText      = 0xFFE6ECF5u;
constexpr uint32_t kColTextDim   = 0xFF8C99B3u;
constexpr uint32_t kColCheckerA  = 0xFF222836u;
constexpr uint32_t kColCheckerB  = 0xFF2A3142u;

} // namespace

ViewerApp::ViewerApp(const LoadedRomSet& roms, const ViewerConfig& config)
    : roms_(roms),
      config_(config),
      tate_rotate_(config.start_tate),
      fb_w_(config.window_width),
      fb_h_(config.window_height) {
    mode_ = static_cast<ViewMode>(std::clamp(config.initial_mode, 0, 3));
    framebuffer_.assign(static_cast<size_t>(fb_w_) * fb_h_, kColBg);

    builtin_palettes_ = create_builtin_palettes();
    rom_palettes_ = scan_rom_palettes(roms_.maincpu, 192);

    tx_total_tiles_ = static_cast<uint32_t>(roms_.igs023_tiles.size() / kTxTileBytes);
    bg_total_tiles_ = static_cast<uint32_t>(roms_.igs023_tiles.size() / kBgTileBytes);

    // Start TX view at the beginning of Cart T-ROM (0x180000 -> tile 0xC000) if present
    if (tx_total_tiles_ > kCartTxFirstTile) {
        tx_selected_tile_ = static_cast<int>(kCartTxFirstTile);
    }

    // Find first non-empty 32x32 BG tile inside Cart T-ROM for immediate visual gratification
    bg_selected_tile_ = static_cast<int>(std::min<uint32_t>(kCartBgFirstTile, bg_total_tiles_ > 0 ? bg_total_tiles_ - 1 : 0));
    for (uint32_t t = kCartBgFirstTile; t < bg_total_tiles_; ++t) {
        if (is_bg_tile_nonempty(roms_.igs023_tiles, t)) {
            bg_selected_tile_ = static_cast<int>(t);
            break;
        }
    }

    // Scan B-ROM for sprite boundaries
    sprites_ = scan_bdata_sprites(roms_.igs023_sprcol, roms_.igs023_sprmask, 16384);
    sync_sprite_dims_from_discovered();
}

const Palette32& ViewerApp::current_palette() const {
    if (use_rom_palettes_ && !rom_palettes_.empty()) {
        return rom_palettes_[rom_pal_idx_ % rom_palettes_.size()];
    }
    return builtin_palettes_[builtin_pal_idx_ % builtin_palettes_.size()];
}

void ViewerApp::set_status(const std::string& msg) {
    status_message_ = msg;
    status_ticks_remaining_ = 180;
}

void ViewerApp::sync_sprite_dims_from_discovered() {
    if (!sprite_manual_mode_ && !sprites_.empty()) {
        sprite_idx_ = std::clamp(sprite_idx_, 0, static_cast<int>(sprites_.size()) - 1);
        const auto& s = sprites_[sprite_idx_];
        sprite_width_chunks_ = s.est_width_chunks;
        sprite_height_ = s.est_height;
        manual_b_offset_ = s.b_word_offset;
    }
}

void ViewerApp::blit_indexed_preview(const uint8_t* indices, int src_w, int src_h,
                                     int dst_x, int dst_y, int scale,
                                     uint8_t transparent_pen, const Palette32& pal,
                                     bool rotate_270_ccw, bool draw_checker) {
    const int out_w = rotate_270_ccw ? src_h : src_w;
    const int out_h = rotate_270_ccw ? src_w : src_h;

    for (int oy = 0; oy < out_h; ++oy) {
        const int py0 = dst_y + oy * scale;
        if (py0 + scale <= 0 || py0 >= fb_h_) continue;
        for (int ox = 0; ox < out_w; ++ox) {
            const int px0 = dst_x + ox * scale;
            if (px0 + scale <= 0 || px0 >= fb_w_) continue;

            // ROT270 CCW: (sx, sy) -> ox = sy, oy = (src_w - 1 - sx)
            // Inverse:    sy = ox, sx = (src_w - 1 - oy)
            const int sx = rotate_270_ccw ? (src_w - 1 - oy) : ox;
            const int sy = rotate_270_ccw ? ox : oy;
            const uint8_t idx = indices[sy * src_w + sx];

            uint32_t col = 0;
            if (idx == transparent_pen || idx == 0xFFu) {
                if (!draw_checker) continue;
                col = (((ox >> 2) ^ (oy >> 2)) & 1) ? kColCheckerA : kColCheckerB;
            } else {
                col = pal.colors[idx & 31u];
            }

            fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, px0, py0, scale, scale, col);
        }
    }
}

void ViewerApp::render_header_bar() {
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 0, 0, fb_w_, kHeaderHeight, kColHeader);
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 0, kHeaderHeight - 1, fb_w_, 1, kColBorder);

    char title_buf[192];
    std::snprintf(title_buf, sizeof(title_buf),
                  "DDP2-RECOMP M1  |  %s (v%s %s, %s)",
                  roms_.set_name.c_str(),
                  version_to_string(roms_.version),
                  region_to_short_code(roms_.region),
                  bios_to_string(roms_.bios_version));
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 12, 8, title_buf, kColAccent, 0, 2);

    // Verification badge
    const uint32_t badge_col = roms_.all_required_ok ? kColOk : (roms_.graphics_ok ? kColWarn : kColError);
    const char* badge_txt = roms_.all_required_ok ? "CRC32: ALL OK" : (roms_.graphics_ok ? "CRC32: PARTIAL" : "CRC32: ERRORS");
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, fb_w_ - 160, 8, 148, 18, 0xFF1E2433u);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, fb_w_ - 160, 8, 148, 18, badge_col);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, fb_w_ - 150, 14, badge_txt, badge_col, 0, 1);

    // Mode tabs
    static constexpr const char* kTabLabels[4] = {
        "[1] TX 8x8 (4bpp)",
        "[2] BG 32x32 (5bpp)",
        "[3] Sprites (A+B ROM)",
        "[4] ROM Dashboard"
    };
    int tx = 12;
    for (int i = 0; i < 4; ++i) {
        const bool active = (static_cast<int>(mode_) == i);
        const int tw = static_cast<int>(std::strlen(kTabLabels[i])) * 6 + 16;
        fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, tx, 30, tw, 18, active ? kColAccent : kColPanel);
        draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, tx + 8, 36, kTabLabels[i],
                       active ? 0xFF0E1118u : kColText, 0, 1);
        tx += tw + 8;
    }

    // Orientation + Palette quick status on right
    char right_buf[128];
    std::snprintf(right_buf, sizeof(right_buf), "ROT: %s  |  PAL: %s",
                  tate_rotate_ ? "TATE 270 CCW" : "LANDSCAPE",
                  current_palette().name.c_str());
    const int rw = static_cast<int>(std::strlen(right_buf)) * 6;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, std::max(tx + 12, fb_w_ - rw - 14), 36,
                   right_buf, kColCyan, 0, 1);
}

void ViewerApp::render_footer_bar() {
    const int fy = fb_h_ - kFooterHeight;
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 0, fy, fb_w_, kFooterHeight, kColHeader);
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 0, fy, fb_w_, 1, kColBorder);

    std::string help;
    switch (mode_) {
        case ViewMode::TxTiles8x8:
            help = "Arrows/Wheel: Scroll  PgUp/PgDn: Page  Home: BIOS  G: Cart(0xC000)  N/B: Next/Prev Non-Empty  +/-: Zoom  R: TATE  P/,/.: Pal  F12: BMP  Esc: Quit";
            break;
        case ViewMode::BgTiles32x32:
            help = "Arrows/Wheel: Scroll  PgUp/PgDn: Page  Home: Start  G: Cart(0x99A)  N/B: Next/Prev Non-Empty  +/-: Zoom  R: TATE  P/,/.: Pal  F12: BMP  Esc: Quit";
            break;
        case ViewMode::Sprites:
            help = "Left/Right: Sprite  PgUp/PgDn: +/-25  W/S or [/]: Width  A/D: Height  M: Manual B-ROM  +/-: Zoom  R: TATE  C: Grid  P/,/.: Pal  F12: BMP";
            break;
        case ViewMode::RomDashboard:
            help = "1/2/3: Switch to IGS023 Tile/Sprite Viewers   R: Toggle TATE   F12: Save BMP Screenshot   Esc: Quit";
            break;
    }
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 12, fy + 8, help, kColTextDim, 0, 1);

    if (status_ticks_remaining_ > 0) {
        draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 12, fy + 22, status_message_, kColAccent, 0, 1);
    } else {
        draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 12, fy + 22,
                       "Milestone 1 UAT: Multi-Version ROM Loader + CRC32 Verifier + IGS023 Tile/Sprite Viewer",
                       kColText, 0, 1);
    }
}

void ViewerApp::render_tx_mode() {
    const int content_y = kHeaderHeight + 8;
    const int content_h = fb_h_ - kHeaderHeight - kFooterHeight - 16;
    const int grid_w = fb_w_ - kSidebarWidth - 24;

    const int cell = kTxTileWidth * tx_zoom_ + 2;
    const int cols = std::max(1, grid_w / cell);
    const int rows = std::max(1, content_h / cell);

    const int max_row = std::max(0, static_cast<int>((tx_total_tiles_ + cols - 1) / cols) - rows);
    // Keep selected tile visible
    const int sel_row = tx_selected_tile_ / cols;
    if (sel_row < tx_scroll_row_) tx_scroll_row_ = sel_row;
    if (sel_row >= tx_scroll_row_ + rows) tx_scroll_row_ = sel_row - rows + 1;
    tx_scroll_row_ = std::clamp(tx_scroll_row_, 0, max_row);

    const auto& pal = current_palette();
    uint8_t tile_buf[64];

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const uint32_t tid = static_cast<uint32_t>((tx_scroll_row_ + r) * cols + c);
            if (tid >= tx_total_tiles_) break;

            const int dx = 12 + c * cell;
            const int dy = content_y + r * cell;
            decode_tx_tile_8x8(roms_.igs023_tiles, tid, tile_buf);
            blit_indexed_preview(tile_buf, kTxTileWidth, kTxTileHeight,
                                 dx + 1, dy + 1, tx_zoom_, kTxTransparentPen,
                                 pal, tate_rotate_, false);

            if (static_cast<int>(tid) == tx_selected_tile_) {
                draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, dx, dy, cell, cell, kColAccent);
            }
        }
    }

    // Inspector sidebar
    const int sx = fb_w_ - kSidebarWidth - 8;
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColPanel);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColBorder);

    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, content_y + 12, "8x8 TX TILE INSPECTOR", kColAccent, 0, 2);

    const uint32_t tid = static_cast<uint32_t>(std::clamp(tx_selected_tile_, 0, static_cast<int>(tx_total_tiles_ > 0 ? tx_total_tiles_ - 1 : 0)));
    decode_tx_tile_8x8(roms_.igs023_tiles, tid, tile_buf);

    // Zoomed 16x preview (128x128)
    const int prev_x = sx + (kSidebarWidth - 128) / 2;
    const int prev_y = content_y + 42;
    blit_indexed_preview(tile_buf, kTxTileWidth, kTxTileHeight, prev_x, prev_y, 16,
                         kTxTransparentPen, pal, tate_rotate_, true);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, prev_x - 1, prev_y - 1, 130, 130, kColBorder);

    const uint32_t byte_off = tid * kTxTileBytes;
    const bool is_cart = (byte_off >= kCartTileOffsetBytes);
    char info[256];
    int iy = prev_y + 144;
    std::snprintf(info, sizeof(info), "Tile Index : 0x%05X (%u)", tid, tid);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Byte Offset: 0x%06X", byte_off);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Source ROM : %s", is_cart ? "pgm_t1300.u21 (Cart)" : "pgm_t01s.rom (BIOS)");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, is_cart ? kColCyan : kColWarn, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Format     : 4bpp Packed LSB (Pen 15=Trans)");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Grid Zoom  : %dx  (%d cols x %d rows)", tx_zoom_, cols, rows);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 24;

    // 16-color palette swatches (TX uses 4bpp = 16 pens)
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "ACTIVE 16-COLOR TX PALETTE:", kColAccent, 0, 1);
    iy += 14;
    for (int i = 0; i < 16; ++i) {
        const int px = sx + 12 + (i % 8) * 34;
        const int py = iy + (i / 8) * 24;
        fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 18, pal.colors[i]);
        draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 18,
                               i == kTxTransparentPen ? kColError : kColBorder);
    }
}

void ViewerApp::render_bg_mode() {
    const int content_y = kHeaderHeight + 8;
    const int content_h = fb_h_ - kHeaderHeight - kFooterHeight - 16;
    const int grid_w = fb_w_ - kSidebarWidth - 24;

    const int cell = kBgTileWidth * bg_zoom_ + 4;
    const int cols = std::max(1, grid_w / cell);
    const int rows = std::max(1, content_h / cell);

    const int max_row = std::max(0, static_cast<int>((bg_total_tiles_ + cols - 1) / cols) - rows);
    const int sel_row = bg_selected_tile_ / cols;
    if (sel_row < bg_scroll_row_) bg_scroll_row_ = sel_row;
    if (sel_row >= bg_scroll_row_ + rows) bg_scroll_row_ = sel_row - rows + 1;
    bg_scroll_row_ = std::clamp(bg_scroll_row_, 0, max_row);

    const auto& pal = current_palette();
    uint8_t tile_buf[1024];

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const uint32_t tid = static_cast<uint32_t>((bg_scroll_row_ + r) * cols + c);
            if (tid >= bg_total_tiles_) break;

            const int dx = 12 + c * cell;
            const int dy = content_y + r * cell;
            decode_bg_tile_32x32(roms_.igs023_tiles, tid, tile_buf);
            blit_indexed_preview(tile_buf, kBgTileWidth, kBgTileHeight,
                                 dx + 2, dy + 2, bg_zoom_, kBgTransparentPen,
                                 pal, tate_rotate_, false);

            if (static_cast<int>(tid) == bg_selected_tile_) {
                draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, dx, dy, cell, cell, kColAccent);
            }
        }
    }

    // Inspector sidebar
    const int sx = fb_w_ - kSidebarWidth - 8;
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColPanel);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColBorder);

    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, content_y + 12, "32x32 BG TILE INSPECTOR", kColAccent, 0, 2);

    const uint32_t tid = static_cast<uint32_t>(std::clamp(bg_selected_tile_, 0, static_cast<int>(bg_total_tiles_ > 0 ? bg_total_tiles_ - 1 : 0)));
    decode_bg_tile_32x32(roms_.igs023_tiles, tid, tile_buf);

    // Zoomed 6x preview (192x192)
    const int prev_x = sx + (kSidebarWidth - 192) / 2;
    const int prev_y = content_y + 42;
    blit_indexed_preview(tile_buf, kBgTileWidth, kBgTileHeight, prev_x, prev_y, 6,
                         kBgTransparentPen, pal, tate_rotate_, true);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, prev_x - 1, prev_y - 1, 194, 194, kColBorder);

    const uint32_t byte_off = tid * kBgTileBytes;
    const bool is_cart = (byte_off >= kCartTileOffsetBytes);
    char info[256];
    int iy = prev_y + 208;
    std::snprintf(info, sizeof(info), "BG Tile ID : 0x%04X (%u)", tid, tid);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Byte Offset: 0x%06X (640 B/tile)", byte_off);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Source ROM : %s", is_cart ? "pgm_t1300.u21 (Cart)" : "pgm_t01s.rom (BIOS)");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, is_cart ? kColCyan : kColWarn, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Format     : 5bpp Reverse-Bit (Pen 31=Trans)");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 24;

    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "ACTIVE 32-COLOR BG PALETTE:", kColAccent, 0, 1);
    iy += 14;
    for (int i = 0; i < 32; ++i) {
        const int px = sx + 12 + (i % 8) * 34;
        const int py = iy + (i / 8) * 18;
        fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 14, pal.colors[i]);
        draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 14,
                               i == kBgTransparentPen ? kColError : kColBorder);
    }
}

void ViewerApp::render_sprite_mode() {
    const int content_y = kHeaderHeight + 8;
    const int content_h = fb_h_ - kHeaderHeight - kFooterHeight - 16;
    const int canvas_w = fb_w_ - kSidebarWidth - 24;

    // Main sprite viewport
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 12, content_y, canvas_w, content_h, kColPanel);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, 12, content_y, canvas_w, content_h, kColBorder);

    const uint32_t b_off = sprite_manual_mode_
        ? manual_b_offset_
        : (!sprites_.empty() ? sprites_[sprite_idx_].b_word_offset : 0u);

    std::vector<uint8_t> spr_pixels;
    uint32_t a_off = 0;
    uint32_t next_b = 0;
    const uint32_t opaque = decode_sprite_raw(roms_.igs023_sprcol, roms_.igs023_sprmask,
                                              b_off, sprite_width_chunks_, sprite_height_,
                                              spr_pixels, &a_off, &next_b);

    const int src_w = sprite_width_chunks_ * 16;
    const int src_h = sprite_height_;
    const int disp_w = (tate_rotate_ ? src_h : src_w) * sprite_zoom_;
    const int disp_h = (tate_rotate_ ? src_w : src_h) * sprite_zoom_;
    const int draw_x = 12 + std::max(8, (canvas_w - disp_w) / 2);
    const int draw_y = content_y + std::max(8, (content_h - disp_h) / 2);

    const auto& pal = current_palette();
    if (!spr_pixels.empty()) {
        blit_indexed_preview(spr_pixels.data(), src_w, src_h,
                             draw_x, draw_y, sprite_zoom_, 0xFFu,
                             pal, tate_rotate_, show_checkerboard_);
        draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_,
                               draw_x - 1, draw_y - 1, disp_w + 2, disp_h + 2, kColAccent);
    }

    // Inspector sidebar
    const int sx = fb_w_ - kSidebarWidth - 8;
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColPanel);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, sx, content_y, kSidebarWidth, content_h, kColBorder);

    int iy = content_y + 12;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "IGS023 SPRITE DECODER", kColAccent, 0, 2);
    iy += 28;

    char info[256];
    std::snprintf(info, sizeof(info), "Scan Mode  : %s", sprite_manual_mode_ ? "MANUAL B-ROM OFFSET" : "AUTO-SCANNED INDEX");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, sprite_manual_mode_ ? kColWarn : kColOk, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Sprite #   : %d / %zu",
                  sprites_.empty() ? 0 : (sprite_idx_ + 1), sprites_.size());
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "B-ROM Word : 0x%06X (byte 0x%06X)", b_off, b_off * 2);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColCyan, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "A-ROM Word : 0x%06X (byte 0x%07X)", a_off, a_off * 2);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColCyan, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Next B-ROM : 0x%06X", next_b);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Dimensions : %d chunks (%d px) x %d px",
                  sprite_width_chunks_, src_w, src_h);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    std::snprintf(info, sizeof(info), "Opaque Pix : %u (%u A-ROM words)", opaque, (opaque + 2) / 3);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColText, 0, 1); iy += 16;

    if (!sprite_manual_mode_ && !sprites_.empty()) {
        const auto& s = sprites_[sprite_idx_];
        std::snprintf(info, sizeof(info), "Mask Body  : %u words (est %dx%d)",
                      s.mask_words, s.est_width_chunks * 16, s.est_height);
        draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 16;
    }

    std::snprintf(info, sizeof(info), "Zoom       : %dx   Checker: %s",
                  sprite_zoom_, show_checkerboard_ ? "ON" : "OFF");
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, info, kColTextDim, 0, 1); iy += 24;

    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "CONTROLS (SPRITE MODE):", kColAccent, 0, 1); iy += 14;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "Left / Right : Prev / Next sprite", kColTextDim, 0, 1); iy += 13;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "PgUp / PgDn  : Jump +/-25 sprites", kColTextDim, 0, 1); iy += 13;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "[ / ] or W/S : Adjust width (16px)", kColTextDim, 0, 1); iy += 13;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "A / D        : Adjust height (+/-8)", kColTextDim, 0, 1); iy += 13;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "M            : Toggle Auto / Manual", kColTextDim, 0, 1); iy += 13;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "P / , / .    : Switch / Step Palette", kColTextDim, 0, 1); iy += 22;

    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, sx + 12, iy, "ACTIVE 32-COLOR SPRITE PALETTE:", kColAccent, 0, 1);
    iy += 14;
    for (int i = 0; i < 32; ++i) {
        const int px = sx + 12 + (i % 8) * 34;
        const int py = iy + (i / 8) * 18;
        fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 14, pal.colors[i]);
        draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, px, py, 30, 14, kColBorder);
    }
}

void ViewerApp::render_dashboard_mode() {
    const int content_y = kHeaderHeight + 12;
    const int content_h = fb_h_ - kHeaderHeight - kFooterHeight - 24;
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 16, content_y, fb_w_ - 32, content_h, kColPanel);
    draw_rect_outline_argb(framebuffer_.data(), fb_w_, fb_h_, 16, content_y, fb_w_ - 32, content_h, kColBorder);

    int y = content_y + 14;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y,
                   "DODONPACHI II: BEE STORM - MULTI-VERSION ROM & CRC32 VERIFICATION DASHBOARD",
                   kColAccent, 0, 2);
    y += 28;

    char buf[256];
    std::snprintf(buf, sizeof(buf), "Active Set : %s  (%s)", roms_.set_name.c_str(), roms_.title.c_str());
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, buf, kColText, 0, 1); y += 16;

    std::snprintf(buf, sizeof(buf), "68000 BIOS : SSP = 0x%08X   PC = 0x%08X   |   Cart [0x100000] = 0x%08X  [0x100004] = 0x%08X",
                  roms_.bios_initial_ssp, roms_.bios_initial_pc, roms_.cart_vector_0, roms_.cart_vector_1);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, buf, kColCyan, 0, 1); y += 16;

    std::snprintf(buf, sizeof(buf), "Graphics   : %u TX 8x8 tiles  |  %u BG 32x32 tiles  |  %zu auto-scanned sprites  |  %zu ROM palettes",
                  tx_total_tiles_, bg_total_tiles_, sprites_.size(), rom_palettes_.size());
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, buf, kColTextDim, 0, 1); y += 24;

    // Table header
    fill_rect_argb(framebuffer_.data(), fb_w_, fb_h_, 28, y, fb_w_ - 56, 18, kColHeader);
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 36, y + 5,
                   "STATUS        FILENAME                    REGION          OFFSET      SIZE        ACTUAL CRC32   EXPECTED CRC32  SOURCE",
                   kColAccent, 0, 1);
    y += 22;

    for (const auto& rep : roms_.reports) {
        const uint32_t st_col = (rep.status == RomVerifyStatus::Ok) ? kColOk
                              : (rep.status == RomVerifyStatus::CrcMismatch ? kColWarn : kColError);
        std::snprintf(buf, sizeof(buf), "%-12s  %-26s  %-14s  0x%06X  %9uB   %-12s   %-12s    %s",
                      verify_status_to_string(rep.status),
                      rep.spec.filename,
                      memory_region_to_string(rep.spec.region),
                      rep.spec.offset,
                      rep.status == RomVerifyStatus::Missing ? rep.spec.size : rep.actual_size,
                      rep.status == RomVerifyStatus::Missing ? "--------" : crc32_to_hex(rep.actual_crc32).c_str(),
                      crc32_to_hex(rep.spec.crc32).c_str(),
                      rep.source_location.empty() ? "(not found)" : rep.source_location.c_str());
        draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 36, y, buf, st_col, 0, 1);
        y += 18;
    }

    y += 16;
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, "DETECTED INVENTORY IN ROM DIRECTORY:", kColAccent, 0, 1);
    y += 16;

    std::string vers_str = "Versions : ";
    if (roms_.inventory.versions.empty()) vers_str += "(none)";
    for (size_t i = 0; i < roms_.inventory.versions.size(); ++i) {
        if (i > 0) vers_str += ", ";
        vers_str += std::string("ver. ") + version_to_string(roms_.inventory.versions[i]);
    }
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, vers_str, kColText, 0, 1); y += 16;

    std::string regs_str = "Regions  : ";
    if (roms_.inventory.regions.empty()) regs_str += "(none)";
    for (size_t i = 0; i < roms_.inventory.regions.size(); ++i) {
        if (i > 0) regs_str += ", ";
        regs_str += region_to_string(roms_.inventory.regions[i]);
    }
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, regs_str, kColText, 0, 1); y += 16;

    std::string arcs_str = "Archives : ";
    if (roms_.inventory.scanned_archives.empty()) arcs_str += "(loose files)";
    for (size_t i = 0; i < roms_.inventory.scanned_archives.size(); ++i) {
        if (i > 0) arcs_str += ", ";
        arcs_str += roms_.inventory.scanned_archives[i];
    }
    draw_text_argb(framebuffer_.data(), fb_w_, fb_h_, 32, y, arcs_str, kColTextDim, 0, 1);
}

void ViewerApp::render_frame() {
    std::fill(framebuffer_.begin(), framebuffer_.end(), kColBg);
    render_header_bar();
    switch (mode_) {
        case ViewMode::TxTiles8x8:   render_tx_mode(); break;
        case ViewMode::BgTiles32x32: render_bg_mode(); break;
        case ViewMode::Sprites:      render_sprite_mode(); break;
        case ViewMode::RomDashboard: render_dashboard_mode(); break;
    }
    render_footer_bar();
}

void ViewerApp::handle_keydown(int sdl_sym, uint16_t sdl_mod) {
    const bool shift = (sdl_mod & KMOD_SHIFT) != 0;

    // Global keys
    if (sdl_sym == SDLK_1) { mode_ = ViewMode::TxTiles8x8;   set_status("Mode 1: 8x8 4bpp TX Tiles"); return; }
    if (sdl_sym == SDLK_2) { mode_ = ViewMode::BgTiles32x32; set_status("Mode 2: 32x32 5bpp BG Tiles"); return; }
    if (sdl_sym == SDLK_3) { mode_ = ViewMode::Sprites;      set_status("Mode 3: IGS023 Sprites (A+B ROM)"); return; }
    if (sdl_sym == SDLK_4) { mode_ = ViewMode::RomDashboard; set_status("Mode 4: ROM Verification Dashboard"); return; }
    if (sdl_sym == SDLK_TAB) {
        mode_ = static_cast<ViewMode>((static_cast<int>(mode_) + 1) % 4);
        return;
    }
    if (sdl_sym == SDLK_r) {
        tate_rotate_ = !tate_rotate_;
        set_status(tate_rotate_ ? "Orientation: TATE (270 deg CCW vertical shmup)" : "Orientation: Native Landscape");
        return;
    }
    if (sdl_sym == SDLK_p) {
        if (!rom_palettes_.empty()) {
            use_rom_palettes_ = !use_rom_palettes_;
            set_status(use_rom_palettes_ ? "Switched to 68K ROM scanned palettes (, / . to cycle)"
                                         : "Switched to Built-in palettes (, / . to cycle)");
        } else {
            builtin_pal_idx_ = (builtin_pal_idx_ + 1) % builtin_palettes_.size();
            set_status("Palette: " + current_palette().name);
        }
        return;
    }
    if (sdl_sym == SDLK_COMMA) {
        if (use_rom_palettes_ && !rom_palettes_.empty()) {
            rom_pal_idx_ = (rom_pal_idx_ + rom_palettes_.size() - 1) % rom_palettes_.size();
        } else {
            builtin_pal_idx_ = (builtin_pal_idx_ + builtin_palettes_.size() - 1) % builtin_palettes_.size();
        }
        set_status("Palette: " + current_palette().name);
        return;
    }
    if (sdl_sym == SDLK_PERIOD) {
        if (use_rom_palettes_ && !rom_palettes_.empty()) {
            rom_pal_idx_ = (rom_pal_idx_ + 1) % rom_palettes_.size();
        } else {
            builtin_pal_idx_ = (builtin_pal_idx_ + 1) % builtin_palettes_.size();
        }
        set_status("Palette: " + current_palette().name);
        return;
    }

    // Mode-specific controls
    if (mode_ == ViewMode::TxTiles8x8) {
        const int cell = kTxTileWidth * tx_zoom_ + 2;
        const int cols = std::max(1, (fb_w_ - kSidebarWidth - 24) / cell);
        const int rows = std::max(1, (fb_h_ - kHeaderHeight - kFooterHeight - 16) / cell);
        const int max_t = static_cast<int>(tx_total_tiles_ > 0 ? tx_total_tiles_ - 1 : 0);

        if (sdl_sym == SDLK_LEFT)     tx_selected_tile_ = std::max(0, tx_selected_tile_ - 1);
        if (sdl_sym == SDLK_RIGHT)    tx_selected_tile_ = std::min(max_t, tx_selected_tile_ + 1);
        if (sdl_sym == SDLK_UP)       tx_selected_tile_ = std::max(0, tx_selected_tile_ - cols);
        if (sdl_sym == SDLK_DOWN)     tx_selected_tile_ = std::min(max_t, tx_selected_tile_ + cols);
        if (sdl_sym == SDLK_PAGEUP)   tx_selected_tile_ = std::max(0, tx_selected_tile_ - cols * rows);
        if (sdl_sym == SDLK_PAGEDOWN) tx_selected_tile_ = std::min(max_t, tx_selected_tile_ + cols * rows);
        if (sdl_sym == SDLK_HOME)   { tx_selected_tile_ = 0; set_status("Jumped to BIOS TX tiles (0x00000)"); }
        if (sdl_sym == SDLK_g)      { tx_selected_tile_ = std::min(max_t, static_cast<int>(kCartTxFirstTile)); set_status("Jumped to Cart TX tiles (0x0C000)"); }
        if (sdl_sym == SDLK_EQUALS || sdl_sym == SDLK_KP_PLUS)  tx_zoom_ = std::min(5, tx_zoom_ + 1);
        if (sdl_sym == SDLK_MINUS  || sdl_sym == SDLK_KP_MINUS) tx_zoom_ = std::max(1, tx_zoom_ - 1);
        if (sdl_sym == SDLK_n) {
            for (int t = tx_selected_tile_ + cols; t <= max_t; ++t) {
                if (is_tx_tile_nonempty(roms_.igs023_tiles, static_cast<uint32_t>(t))) {
                    tx_selected_tile_ = t;
                    break;
                }
            }
        }
        if (sdl_sym == SDLK_b) {
            for (int t = tx_selected_tile_ - cols; t >= 0; --t) {
                if (is_tx_tile_nonempty(roms_.igs023_tiles, static_cast<uint32_t>(t))) {
                    tx_selected_tile_ = t;
                    break;
                }
            }
        }
    } else if (mode_ == ViewMode::BgTiles32x32) {
        const int cell = kBgTileWidth * bg_zoom_ + 4;
        const int cols = std::max(1, (fb_w_ - kSidebarWidth - 24) / cell);
        const int rows = std::max(1, (fb_h_ - kHeaderHeight - kFooterHeight - 16) / cell);
        const int max_t = static_cast<int>(bg_total_tiles_ > 0 ? bg_total_tiles_ - 1 : 0);

        if (sdl_sym == SDLK_LEFT)     bg_selected_tile_ = std::max(0, bg_selected_tile_ - 1);
        if (sdl_sym == SDLK_RIGHT)    bg_selected_tile_ = std::min(max_t, bg_selected_tile_ + 1);
        if (sdl_sym == SDLK_UP)       bg_selected_tile_ = std::max(0, bg_selected_tile_ - cols);
        if (sdl_sym == SDLK_DOWN)     bg_selected_tile_ = std::min(max_t, bg_selected_tile_ + cols);
        if (sdl_sym == SDLK_PAGEUP)   bg_selected_tile_ = std::max(0, bg_selected_tile_ - cols * rows);
        if (sdl_sym == SDLK_PAGEDOWN) bg_selected_tile_ = std::min(max_t, bg_selected_tile_ + cols * rows);
        if (sdl_sym == SDLK_HOME)   { bg_selected_tile_ = 0; set_status("Jumped to BG Tile 0x0000"); }
        if (sdl_sym == SDLK_g)      { bg_selected_tile_ = std::min(max_t, static_cast<int>(kCartBgFirstTile)); set_status("Jumped to Cart BG Tiles (0x099A)"); }
        if (sdl_sym == SDLK_EQUALS || sdl_sym == SDLK_KP_PLUS)  bg_zoom_ = std::min(4, bg_zoom_ + 1);
        if (sdl_sym == SDLK_MINUS  || sdl_sym == SDLK_KP_MINUS) bg_zoom_ = std::max(1, bg_zoom_ - 1);
        if (sdl_sym == SDLK_n) {
            for (int t = bg_selected_tile_ + 1; t <= max_t; ++t) {
                if (is_bg_tile_nonempty(roms_.igs023_tiles, static_cast<uint32_t>(t))) {
                    bg_selected_tile_ = t;
                    break;
                }
            }
        }
        if (sdl_sym == SDLK_b) {
            for (int t = bg_selected_tile_ - 1; t >= 0; --t) {
                if (is_bg_tile_nonempty(roms_.igs023_tiles, static_cast<uint32_t>(t))) {
                    bg_selected_tile_ = t;
                    break;
                }
            }
        }
    } else if (mode_ == ViewMode::Sprites) {
        if (sdl_sym == SDLK_m) {
            sprite_manual_mode_ = !sprite_manual_mode_;
            set_status(sprite_manual_mode_ ? "Sprite Mode: Manual B-ROM word offset" : "Sprite Mode: Auto-scanned sprite index");
            sync_sprite_dims_from_discovered();
            return;
        }
        if (sdl_sym == SDLK_c) {
            show_checkerboard_ = !show_checkerboard_;
            return;
        }
        if (sdl_sym == SDLK_EQUALS || sdl_sym == SDLK_KP_PLUS)  sprite_zoom_ = std::min(10, sprite_zoom_ + 1);
        if (sdl_sym == SDLK_MINUS  || sdl_sym == SDLK_KP_MINUS) sprite_zoom_ = std::max(1, sprite_zoom_ - 1);

        // Width & height adjustments
        if (sdl_sym == SDLK_LEFTBRACKET  || sdl_sym == SDLK_s) sprite_width_chunks_ = std::max(1, sprite_width_chunks_ - 1);
        if (sdl_sym == SDLK_RIGHTBRACKET || sdl_sym == SDLK_w) sprite_width_chunks_ = std::min(24, sprite_width_chunks_ + 1);
        if (sdl_sym == SDLK_a) sprite_height_ = std::max(4, sprite_height_ - (shift ? 1 : 8));
        if (sdl_sym == SDLK_d) sprite_height_ = std::min(256, sprite_height_ + (shift ? 1 : 8));

        if (!sprite_manual_mode_) {
            if (!sprites_.empty()) {
                const int max_s = static_cast<int>(sprites_.size()) - 1;
                if (sdl_sym == SDLK_LEFT  || sdl_sym == SDLK_UP)       sprite_idx_ = std::max(0, sprite_idx_ - 1);
                if (sdl_sym == SDLK_RIGHT || sdl_sym == SDLK_DOWN)     sprite_idx_ = std::min(max_s, sprite_idx_ + 1);
                if (sdl_sym == SDLK_PAGEUP)   sprite_idx_ = std::max(0, sprite_idx_ - 25);
                if (sdl_sym == SDLK_PAGEDOWN) sprite_idx_ = std::min(max_s, sprite_idx_ + 25);
                if (sdl_sym == SDLK_HOME)     sprite_idx_ = 0;
                if (sdl_sym == SDLK_END)      sprite_idx_ = max_s;
                sync_sprite_dims_from_discovered();
            }
        } else {
            const uint32_t max_b = static_cast<uint32_t>(roms_.igs023_sprmask.size() > 8 ? roms_.igs023_sprmask.size() - 8 : 0);
            const uint32_t step = shift ? 1u : 16u;
            if (sdl_sym == SDLK_LEFT)     manual_b_offset_ = (manual_b_offset_ > step) ? (manual_b_offset_ - step) : 0u;
            if (sdl_sym == SDLK_RIGHT)    manual_b_offset_ = std::min(max_b, manual_b_offset_ + step);
            if (sdl_sym == SDLK_PAGEUP)   manual_b_offset_ = (manual_b_offset_ > 0x400u) ? (manual_b_offset_ - 0x400u) : 0u;
            if (sdl_sym == SDLK_PAGEDOWN) manual_b_offset_ = std::min(max_b, manual_b_offset_ + 0x400u);
            if (sdl_sym == SDLK_HOME)     manual_b_offset_ = 0;
        }
    }
}

void ViewerApp::handle_mouse_click(int mx, int my) {
    // Check tab bar clicks
    if (my >= 30 && my <= 48) {
        static constexpr const char* kTabLabels[4] = {
            "[1] TX 8x8 (4bpp)",
            "[2] BG 32x32 (5bpp)",
            "[3] Sprites (A+B ROM)",
            "[4] ROM Dashboard"
        };
        int tx = 12;
        for (int i = 0; i < 4; ++i) {
            const int tw = static_cast<int>(std::strlen(kTabLabels[i])) * 6 + 16;
            if (mx >= tx && mx < tx + tw) {
                mode_ = static_cast<ViewMode>(i);
                return;
            }
            tx += tw + 8;
        }
    }

    const int content_y = kHeaderHeight + 8;
    const int content_h = fb_h_ - kHeaderHeight - kFooterHeight - 16;
    const int grid_w = fb_w_ - kSidebarWidth - 24;

    if (mx >= 12 && mx < 12 + grid_w && my >= content_y && my < content_y + content_h) {
        if (mode_ == ViewMode::TxTiles8x8) {
            const int cell = kTxTileWidth * tx_zoom_ + 2;
            const int cols = std::max(1, grid_w / cell);
            const int c = (mx - 12) / cell;
            const int r = (my - content_y) / cell;
            const uint32_t tid = static_cast<uint32_t>((tx_scroll_row_ + r) * cols + c);
            if (tid < tx_total_tiles_) {
                tx_selected_tile_ = static_cast<int>(tid);
            }
        } else if (mode_ == ViewMode::BgTiles32x32) {
            const int cell = kBgTileWidth * bg_zoom_ + 4;
            const int cols = std::max(1, grid_w / cell);
            const int c = (mx - 12) / cell;
            const int r = (my - content_y) / cell;
            const uint32_t tid = static_cast<uint32_t>((bg_scroll_row_ + r) * cols + c);
            if (tid < bg_total_tiles_) {
                bg_selected_tile_ = static_cast<int>(tid);
            }
        }
    }
}

void ViewerApp::handle_mouse_wheel(int wheel_y) {
    if (wheel_y == 0) return;
    const int dir = (wheel_y > 0) ? -1 : 1;

    if (mode_ == ViewMode::TxTiles8x8) {
        const int cell = kTxTileWidth * tx_zoom_ + 2;
        const int cols = std::max(1, (fb_w_ - kSidebarWidth - 24) / cell);
        const int max_t = static_cast<int>(tx_total_tiles_ > 0 ? tx_total_tiles_ - 1 : 0);
        tx_selected_tile_ = std::clamp(tx_selected_tile_ + dir * cols * 4, 0, max_t);
    } else if (mode_ == ViewMode::BgTiles32x32) {
        const int cell = kBgTileWidth * bg_zoom_ + 4;
        const int cols = std::max(1, (fb_w_ - kSidebarWidth - 24) / cell);
        const int max_t = static_cast<int>(bg_total_tiles_ > 0 ? bg_total_tiles_ - 1 : 0);
        bg_selected_tile_ = std::clamp(bg_selected_tile_ + dir * cols * 2, 0, max_t);
    } else if (mode_ == ViewMode::Sprites && !sprite_manual_mode_ && !sprites_.empty()) {
        const int max_s = static_cast<int>(sprites_.size()) - 1;
        sprite_idx_ = std::clamp(sprite_idx_ + dir, 0, max_s);
        sync_sprite_dims_from_discovered();
    }
}

int ViewerApp::run() {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    std::string win_title = "DoDonPachi II: Bee Storm - IGS023 Tile & Sprite Viewer [" + roms_.set_name + "]";
    SDL_Window* window = SDL_CreateWindow(
        win_title.c_str(),
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        fb_w_, fb_h_,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_Texture* texture = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, fb_w_, fb_h_
    );
    if (!texture) {
        std::fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    bool running = true;
    int screenshot_counter = 1;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                const int nw = std::max(640, ev.window.data1);
                const int nh = std::max(480, ev.window.data2);
                if (nw != fb_w_ || nh != fb_h_) {
                    fb_w_ = nw;
                    fb_h_ = nh;
                    framebuffer_.assign(static_cast<size_t>(fb_w_) * fb_h_, kColBg);
                    SDL_DestroyTexture(texture);
                    texture = SDL_CreateTexture(
                        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, fb_w_, fb_h_
                    );
                }
            } else if (ev.type == SDL_KEYDOWN) {
                if (ev.key.keysym.sym == SDLK_ESCAPE) {
                    running = false;
                } else if (ev.key.keysym.sym == SDLK_F12) {
                    char fname[64];
                    std::snprintf(fname, sizeof(fname), "ddp2_m1_shot_%03d.bmp", screenshot_counter++);
                    SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(
                        framebuffer_.data(), fb_w_, fb_h_, 32, fb_w_ * 4,
                        0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u
                    );
                    if (surf) {
                        if (SDL_SaveBMP(surf, fname) == 0) {
                            set_status(std::string("Saved screenshot: ") + fname);
                        } else {
                            set_status(std::string("Screenshot failed: ") + SDL_GetError());
                        }
                        SDL_FreeSurface(surf);
                    }
                } else {
                    handle_keydown(ev.key.keysym.sym, ev.key.keysym.mod);
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                handle_mouse_click(ev.button.x, ev.button.y);
            } else if (ev.type == SDL_MOUSEWHEEL) {
                handle_mouse_wheel(ev.wheel.y);
            }
        }

        if (status_ticks_remaining_ > 0) {
            status_ticks_remaining_--;
        }

        render_frame();
        SDL_UpdateTexture(texture, nullptr, framebuffer_.data(), fb_w_ * static_cast<int>(sizeof(uint32_t)));
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace ddp2
