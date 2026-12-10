#pragma once

#include "ddp2/igs023_gfx.h"
#include "ddp2/rom_loader.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ddp2 {

struct ViewerConfig {
    int window_width = 1280;
    int window_height = 800;
    bool start_tate = false;
    int initial_mode = 0; // 0=TX 8x8, 1=BG 32x32, 2=Sprites, 3=ROM Dashboard
};

/// Interactive SDL2 IGS023 Tile, Sprite & ROM Verification Viewer (Milestone 1).
class ViewerApp {
public:
    ViewerApp(const LoadedRomSet& roms, const ViewerConfig& config);

    /// Run the interactive SDL2 main loop. Returns 0 on normal exit, non-zero on SDL error.
    int run();

private:
    enum class ViewMode : int {
        TxTiles8x8    = 0,
        BgTiles32x32  = 1,
        Sprites       = 2,
        RomDashboard  = 3,
    };

    const LoadedRomSet& roms_;
    ViewerConfig config_;

    ViewMode mode_ = ViewMode::TxTiles8x8;
    bool tate_rotate_ = false; // Rotate tile/sprite previews 270 deg CCW (vertical shmup orientation)

    // Palettes
    std::vector<Palette32> builtin_palettes_;
    std::vector<Palette32> rom_palettes_;
    bool use_rom_palettes_ = false;
    size_t builtin_pal_idx_ = 0;
    size_t rom_pal_idx_ = 0;

    // Mode 0: 8x8 TX tiles
    int tx_scroll_row_ = 0;
    int tx_zoom_ = 3; // 2, 3, 4
    int tx_selected_tile_ = 0;
    uint32_t tx_total_tiles_ = 0;

    // Mode 1: 32x32 BG tiles
    int bg_scroll_row_ = 0;
    int bg_zoom_ = 2; // 1, 2, 3
    int bg_selected_tile_ = 0;
    uint32_t bg_total_tiles_ = 0;

    // Mode 2: Sprites (A-ROM + B-ROM)
    std::vector<DiscoveredSprite> sprites_;
    int sprite_idx_ = 0;
    bool sprite_manual_mode_ = false;
    uint32_t manual_b_offset_ = 0;
    int sprite_width_chunks_ = 2;
    int sprite_height_ = 32;
    int sprite_zoom_ = 4; // 1..8
    bool show_checkerboard_ = true;

    // Status toast
    std::string status_message_;
    uint32_t status_ticks_remaining_ = 0;

    // Framebuffer
    int fb_w_ = 1280;
    int fb_h_ = 800;
    std::vector<uint32_t> framebuffer_;

    const Palette32& current_palette() const;
    void set_status(const std::string& msg);
    void sync_sprite_dims_from_discovered();

    void handle_keydown(int sdl_sym, uint16_t sdl_mod);
    void handle_mouse_click(int mx, int my);
    void handle_mouse_wheel(int wheel_y);

    void render_frame();
    void render_header_bar();
    void render_footer_bar();
    void render_tx_mode();
    void render_bg_mode();
    void render_sprite_mode();
    void render_dashboard_mode();

    void blit_indexed_preview(const uint8_t* indices, int src_w, int src_h,
                              int dst_x, int dst_y, int scale,
                              uint8_t transparent_pen, const Palette32& pal,
                              bool rotate_270_ccw, bool draw_checker);
};

} // namespace ddp2
