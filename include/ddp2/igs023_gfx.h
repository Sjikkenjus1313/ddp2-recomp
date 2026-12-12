#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ddp2 {

/// IGS023 hardware display constants (native 448x224 landscape, rotated 270° CCW = 224x448 TATE).
constexpr int kPgmScreenWidth  = 448;
constexpr int kPgmScreenHeight = 224;

constexpr int kTxTileWidth  = 8;
constexpr int kTxTileHeight = 8;
constexpr int kTxTileBytes  = 32;  // 8*8 * 4bpp / 8
constexpr uint8_t kTxTransparentPen = 15;

constexpr int kBgTileWidth  = 32;
constexpr int kBgTileHeight = 32;
constexpr int kBgTileBytes  = 640; // 32*32 * 5bpp / 8
constexpr uint8_t kBgTransparentPen = 31;

constexpr uint32_t kCartTileOffsetBytes = 0x180000;
constexpr uint32_t kCartTxFirstTile     = kCartTileOffsetBytes / kTxTileBytes;  // 0xC000
constexpr uint32_t kCartBgFirstTile     = (kCartTileOffsetBytes + kBgTileBytes - 1) / kBgTileBytes; // 0x099A

/// Convert PGM 15-bit xRGB555 (0RRRRRGGGGGBBBBB) to 32-bit ARGB8888 (0xAARRGGBB).
inline uint32_t pgm_rgb555_to_argb8888(uint16_t c) {
    const uint32_t r5 = (c >> 10) & 0x1F;
    const uint32_t g5 = (c >> 5)  & 0x1F;
    const uint32_t b5 =  c        & 0x1F;
    const uint32_t r8 = (r5 << 3) | (r5 >> 2);
    const uint32_t g8 = (g5 << 3) | (g5 >> 2);
    const uint32_t b8 = (b5 << 3) | (b5 >> 2);
    return 0xFF000000u | (r8 << 16) | (g8 << 8) | b8;
}

/// 32-color palette bank (used by 5bpp BG tiles & sprites; 4bpp TX tiles use entries 0..15).
struct Palette32 {
    std::string name;
    std::array<uint32_t, 32> colors{};
};

/// Discovered sprite boundary inside the IGS023 B-ROM (`sprmask`).
struct DiscoveredSprite {
    uint32_t b_word_offset = 0;  // Word offset of 2-word header in B-ROM
    uint32_t a_word_offset = 0;  // Decoded A-ROM starting word offset (header >> 2)
    uint32_t mask_words = 0;     // Total 16-pixel mask words in body
    uint32_t opaque_pixels = 0;  // Total non-transparent pixels consumed from A-ROM
    int est_width_chunks = 2;    // Estimated width in 16-pixel chunks (1..32)
    int est_height = 32;         // Estimated height in pixels
};

/// Decode a single 8x8 4bpp TX tile (MAME `gfx_8x8x4_packed_lsb`: low nibble = even x, high nibble = odd x).
/// `out_indices` must have space for 64 bytes (8x8 row-major). Pen 15 = transparent.
void decode_tx_tile_8x8(const std::vector<uint8_t>& tile_rom, uint32_t tile_index, uint8_t* out_indices);

/// Check if an 8x8 TX tile has any visible (non-transparent / non-zero) pixels.
bool is_tx_tile_nonempty(const std::vector<uint8_t>& tile_rom, uint32_t tile_index);

/// Decode a single 32x32 5bpp BG tile (MAME `pgm32_charlayout` + `GFXENTRY_REVERSE`: LSB-first 5-bit stream).
/// `out_indices` must have space for 1024 bytes (32x32 row-major). Pen 31 = transparent.
void decode_bg_tile_32x32(const std::vector<uint8_t>& tile_rom, uint32_t tile_index, uint8_t* out_indices);

/// Check if a 32x32 BG tile has any visible (non-transparent) pixels.
bool is_bg_tile_nonempty(const std::vector<uint8_t>& tile_rom, uint32_t tile_index);

/// Decode an IGS023 sprite starting at B-ROM word offset `b_word_offset` with dimensions
/// `(width_chunks * 16)` x `height`.
/// Outputs `width_chunks * 16 * height` 5-bit color indices (`0..31`), or `0xFF` for transparent pixels.
/// Returns the number of opaque pixels decoded.
uint32_t decode_sprite_raw(const std::vector<uint16_t>& adata,
                           const std::vector<uint16_t>& bdata,
                           uint32_t b_word_offset,
                           int width_chunks,
                           int height,
                           std::vector<uint8_t>& out_indices,
                           uint32_t* out_a_word_offset = nullptr,
                           uint32_t* out_next_b_offset = nullptr);

/// Scan `bdata` sequentially using the IGS023 A-ROM word-advance invariant to discover
/// sprite entries and estimate their (width_chunks, height).
std::vector<DiscoveredSprite> scan_bdata_sprites(const std::vector<uint16_t>& adata,
                                                 const std::vector<uint16_t>& bdata,
                                                 size_t max_sprites = 16384);

/// Build built-in visualization palettes (useful before 68000 palette RAM is populated).
std::vector<Palette32> create_builtin_palettes();

/// Scan the 68000 cartridge ROM for candidate 32-color xRGB555 palette blocks.
std::vector<Palette32> scan_rom_palettes(const std::vector<uint8_t>& maincpu_rom,
                                         size_t max_palettes = 128);

/// Crisp UTF-8 bitmap font renderer (5x7 ASCII + embedded 12x12 CJK/Kana/Hangul atlas, zero SDL_ttf).
void draw_text_argb(uint32_t* fb, int fb_w, int fb_h,
                    int x, int y, const std::string& text,
                    uint32_t fg_argb, uint32_t bg_argb = 0, int scale = 1);

/// Compute the pixel width of a single-line UTF-8 string rendered by `draw_text_argb`.
int measure_text_argb(const std::string& text, int scale = 1);

/// Fill an axis-aligned rectangle in an ARGB8888 framebuffer.
void fill_rect_argb(uint32_t* fb, int fb_w, int fb_h,
                    int x, int y, int w, int h, uint32_t color);

/// Draw a 1px rectangle outline in an ARGB8888 framebuffer.
void draw_rect_outline_argb(uint32_t* fb, int fb_w, int fb_h,
                            int x, int y, int w, int h, uint32_t color);

} // namespace ddp2
