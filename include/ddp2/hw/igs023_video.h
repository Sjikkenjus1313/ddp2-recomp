#pragma once

#include "ddp2/igs023_gfx.h"

#include <array>
#include <cstdint>
#include <vector>

namespace ddp2::hw {

/// Live IGS023 Video Processor for IGS PGM hardware.
/// Native resolution: 448x224 landscape (264 total scanlines, 59.1856 Hz).
/// Renders BG 32x32 5bpp + rowscroll, zoomed/flipped/priority Sprites, and TX 8x8 4bpp.
class Igs023Video {
public:
    static constexpr int kWidth          = kPgmScreenWidth;  // 448
    static constexpr int kHeight         = kPgmScreenHeight; // 224
    static constexpr int kTotalScanlines = 264;
    static constexpr int kPaletteEntries = 0x1400 / 2;       // 2560 xRGB555 colors

    Igs023Video();

    /// Bind ROM buffers (must outlive Igs023Video).
    void attach_roms(const std::vector<uint8_t>* tile_rom,
                     const std::vector<uint16_t>* sprcol_rom,
                     const std::vector<uint16_t>* sprmask_rom);

    void reset();

    // 68000 bus accessors (16-bit big-endian word interface)
    // Video RAM: 0x900000..0x907FFF (mirrored up to 0x9FFFFF)
    uint16_t videoram_read16(uint32_t offset);
    void videoram_write16(uint32_t offset, uint16_t data, uint16_t mask = 0xFFFF);

    // Palette RAM: 0xA00000..0xA013FF (2560 xRGB555 entries)
    uint16_t palette_read16(uint32_t offset);
    void palette_write16(uint32_t offset, uint16_t data, uint16_t mask = 0xFFFF);

    // Video Registers: 0xB00000..0xB0FFFF
    uint16_t videoregs_read16(uint32_t offset);
    void videoregs_write16(uint32_t offset, uint16_t data, uint16_t mask = 0xFFFF);

    // Timing hooks driven by PgmMachine scanline scheduler
    void set_vpos(uint16_t line) { vpos_ = line; }
    uint16_t vpos() const { return vpos_; }

    /// Called every 62 scanlines (hardware continuous divider).
    void trigger_irq4_tick();

    /// Called at start of VBlank (scanline 224). Performs Sprite DMA from Main RAM and asserts IRQ6 if enabled.
    void on_vblank_start(const uint8_t* mainram_be, size_t mainram_size);

    /// Interrupt state queries (active while asserted & enabled in ctrl_).
    bool irq4_pending() const { return irq4_pending_; }
    bool irq6_pending() const { return irq6_pending_; }

    /// Render the current 448x224 ARGB8888 frame from VRAM, palette RAM, and latched sprite list.
    void render_frame();

    struct SpriteBox {
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
        int color = 0;
        int pri = 0;
    };

    const uint32_t* framebuffer_argb() const { return framebuffer_.data(); }
    const std::array<uint16_t, 0x2000 / 2>& tx_videoram() const { return tx_videoram_; }
    int last_sprite_count() const { return last_sprite_count_; }
    uint16_t ctrl_reg() const { return ctrl_; }
    std::vector<SpriteBox> active_sprite_boxes() const;

    void save_state(class StateWriter& w) const;
    bool load_state(class StateReader& r);

    // Diagnostics
    uint64_t irq4_count() const { return irq4_count_; }
    uint64_t irq6_count() const { return irq6_count_; }

private:
    struct SpriteEntry {
        int x = 0;
        int y = 0;
        int width = 0;   // in 16px chunks
        int height = 0;  // in pixels
        int color = 0;   // 0..31 palette bank
        int flip = 0;    // bit 0 = flipx, bit 1 = flipy
        int pri = 0;     // 0 = over BG, 1 = under BG
        uint32_t offs = 0; // B-ROM word offset
        uint32_t xzoom = 0;
        uint32_t yzoom = 0;
        bool xgrow = false;
        bool ygrow = false;
    };

    void perform_sprite_dma(const uint8_t* mainram_be, size_t mainram_size);
    void parse_spritelist();
    void render_bg_layer();
    void render_sprites();
    void render_tx_layer();

    inline uint8_t get_sprite_pix();
    inline void put_sprite_pix(int xdrawpos, int pri, uint16_t* dest, uint8_t* destpri, uint16_t srcdat);
    void draw_sprite_line(int wide, uint16_t* dest, uint8_t* destpri,
                          uint32_t xzoom, bool xgrow, int flip, int xpos,
                          int pri, int realxsize, int palt, bool draw);
    void draw_sprite_zoomed(const SpriteEntry& s);

    // Attached ROM pointers
    const std::vector<uint8_t>* tile_rom_ = nullptr;
    const std::vector<uint16_t>* adata_ = nullptr;
    const std::vector<uint16_t>* bdata_ = nullptr;

    // Video RAM (word-addressed)
    std::array<uint16_t, 0x1000 / 2> bg_videoram_{};    // 64x16 tiles x 2 words
    std::array<uint16_t, 0x2000 / 2> tx_videoram_{};    // 64x32 tiles x 2 words
    std::array<uint16_t, 0x1000 / 2> rowscrollram_{};   // 2048 words
    std::array<uint16_t, 0x1000 / 2> spritebuffer_{};   // 256 sprites x 8 words
    std::array<uint16_t, 0x40 / 2>   zoomram_{};        // 16 x 32-bit zoom entries

    // Palette RAM + pre-converted ARGB8888 lookup table
    std::array<uint16_t, kPaletteEntries> paletteram_{};
    std::array<uint32_t, kPaletteEntries> palette_argb_{};

    // Registers
    uint16_t bg_yscroll_ = 0;
    uint16_t bg_xscroll_ = 0;
    uint16_t bg_scale_ = 0x210;
    uint16_t tx_yscroll_ = 0;
    uint16_t tx_xscroll_ = 0;
    uint16_t ctrl_ = 0;
    uint16_t vpos_ = 0;

    bool irq4_pending_ = false;
    bool irq6_pending_ = false;
    uint64_t irq4_count_ = 0;
    uint64_t irq6_count_ = 0;

    // Decoded sprite list for current frame
    std::vector<SpriteEntry> spritelist_;
    int last_sprite_count_ = 0;

    // Active sprite bitstream cursor
    uint32_t aoffset_ = 0;
    int abit_ = 0;
    uint32_t boffset_ = 0;

    // Internal indexed + priority + final ARGB8888 framebuffers
    std::vector<uint16_t> index_fb_;
    std::vector<uint8_t> priority_fb_;
    std::vector<uint32_t> framebuffer_;
};

} // namespace ddp2::hw
