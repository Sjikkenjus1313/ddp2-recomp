#include "ddp2/igs023_gfx.h"
#include "ddp2/cjk_glyphs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ddp2 {

namespace {

inline int popcount16(uint16_t v) {
    int c = 0;
    while (v) {
        v &= static_cast<uint16_t>(v - 1u);
        ++c;
    }
    return c;
}

/// Estimate best (width_chunks, height) for a sprite containing `mask_words` 16-pixel words.
/// Prefers divisors w in [1..16] with reasonable aspect ratio and strong vertical coherence
/// between adjacent rows in the B-ROM mask.
void estimate_sprite_dimensions(const std::vector<uint16_t>& bdata,
                                uint32_t body_word_offset,
                                uint32_t mask_words,
                                int& out_w_chunks,
                                int& out_h) {
    out_w_chunks = 1;
    out_h = static_cast<int>(std::max<uint32_t>(1, mask_words));
    if (mask_words == 0) {
        return;
    }

    const uint32_t bmask = static_cast<uint32_t>(bdata.size() - 1);
    double best_score = -1e18;
    int best_w = 1;
    int best_h = static_cast<int>(mask_words);

    const int max_w = std::min<int>(16, static_cast<int>(mask_words));
    for (int w = 1; w <= max_w; ++w) {
        if (mask_words % static_cast<uint32_t>(w) != 0) {
            continue;
        }
        const int h = static_cast<int>(mask_words / static_cast<uint32_t>(w));
        if (h < 2 || h > 256) {
            continue;
        }

        // Measure bit coherence between row y and row y+1 across all chunks
        int same_bits = 0;
        int total_bits = 0;
        const int sample_rows = std::min(h - 1, 64);
        for (int y = 0; y < sample_rows; ++y) {
            for (int x = 0; x < w; ++x) {
                const uint16_t m0 = bdata[(body_word_offset + static_cast<uint32_t>(y * w + x)) & bmask];
                const uint16_t m1 = bdata[(body_word_offset + static_cast<uint32_t>((y + 1) * w + x)) & bmask];
                const uint16_t diff = static_cast<uint16_t>(m0 ^ m1);
                same_bits += 16 - popcount16(diff);
                total_bits += 16;
            }
        }
        const double coherence = (total_bits > 0) ? (static_cast<double>(same_bits) / total_bits) : 0.0;

        // Slight preference for common arcade sprite heights (multiples of 8/16) and balanced aspect ratios
        const double px_w = static_cast<double>(w * 16);
        const double px_h = static_cast<double>(h);
        const double ratio = std::max(px_w / px_h, px_h / px_w);
        double aspect_penalty = (ratio > 4.0) ? (ratio - 4.0) * 0.04 : 0.0;
        double mult_bonus = ((h % 16) == 0) ? 0.03 : (((h % 8) == 0) ? 0.015 : 0.0);

        const double score = coherence + mult_bonus - aspect_penalty;
        if (score > best_score) {
            best_score = score;
            best_w = w;
            best_h = h;
        }
    }

    out_w_chunks = best_w;
    out_h = best_h;
}

// Crisp 5x7 ASCII bitmap font (characters 0x20..0x7E, 5 columns per char, bit 0 = top row)
// Each uint8_t encodes 7 vertical pixels (bits 0..6, LSB = top).
static constexpr uint8_t kFont5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '\''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a'
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x7F,0x10,0x28,0x44,0x00}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x10,0x08,0x08,0x10,0x08}, // '~'
};

} // namespace

// ============================================================================
// IGS023 8x8 4bpp TX Tile Decoder (gfx_8x8x4_packed_lsb)
// ============================================================================

void decode_tx_tile_8x8(const std::vector<uint8_t>& tile_rom, uint32_t tile_index, uint8_t* out_indices) {
    const size_t base = static_cast<size_t>(tile_index) * kTxTileBytes;
    if (base + kTxTileBytes > tile_rom.size()) {
        std::memset(out_indices, kTxTransparentPen, kTxTileWidth * kTxTileHeight);
        return;
    }

    const uint8_t* src = tile_rom.data() + base;
    for (int i = 0; i < kTxTileBytes; ++i) {
        const uint8_t b = src[i];
        out_indices[i * 2 + 0] = static_cast<uint8_t>(b & 0x0Fu);
        out_indices[i * 2 + 1] = static_cast<uint8_t>((b >> 4) & 0x0Fu);
    }
}

bool is_tx_tile_nonempty(const std::vector<uint8_t>& tile_rom, uint32_t tile_index) {
    const size_t base = static_cast<size_t>(tile_index) * kTxTileBytes;
    if (base + kTxTileBytes > tile_rom.size()) return false;
    const uint8_t* src = tile_rom.data() + base;
    // Empty tiles are all 0x00 or all 0xFF (pen 15 = transparent)
    bool all_zero = true;
    bool all_ff = true;
    for (int i = 0; i < kTxTileBytes; ++i) {
        if (src[i] != 0x00u) all_zero = false;
        if (src[i] != 0xFFu) all_ff = false;
        if (!all_zero && !all_ff) return true;
    }
    return false;
}

// ============================================================================
// IGS023 32x32 5bpp BG Tile Decoder (pgm32_charlayout + GFXENTRY_REVERSE)
// ============================================================================

void decode_bg_tile_32x32(const std::vector<uint8_t>& tile_rom, uint32_t tile_index, uint8_t* out_indices) {
    const size_t base = static_cast<size_t>(tile_index) * kBgTileBytes;
    if (base + kBgTileBytes > tile_rom.size()) {
        std::memset(out_indices, kBgTransparentPen, kBgTileWidth * kBgTileHeight);
        return;
    }

    // 5 bytes = 40 bits = 8 pixels of 5bpp packed LSB-first.
    // 640 bytes / 5 = 128 groups of 8 pixels = 1024 pixels (32x32).
    const uint8_t* src = tile_rom.data() + base;
    uint8_t* dst = out_indices;
    for (int grp = 0; grp < 128; ++grp) {
        const uint8_t b0 = src[0];
        const uint8_t b1 = src[1];
        const uint8_t b2 = src[2];
        const uint8_t b3 = src[3];
        const uint8_t b4 = src[4];
        src += 5;

        dst[0] = static_cast<uint8_t>( b0 & 0x1Fu);
        dst[1] = static_cast<uint8_t>(((b0 >> 5) | (b1 << 3)) & 0x1Fu);
        dst[2] = static_cast<uint8_t>(( b1 >> 2) & 0x1Fu);
        dst[3] = static_cast<uint8_t>(((b1 >> 7) | (b2 << 1)) & 0x1Fu);
        dst[4] = static_cast<uint8_t>(((b2 >> 4) | (b3 << 4)) & 0x1Fu);
        dst[5] = static_cast<uint8_t>(( b3 >> 1) & 0x1Fu);
        dst[6] = static_cast<uint8_t>(((b3 >> 6) | (b4 << 2)) & 0x1Fu);
        dst[7] = static_cast<uint8_t>(( b4 >> 3) & 0x1Fu);
        dst += 8;
    }
}

bool is_bg_tile_nonempty(const std::vector<uint8_t>& tile_rom, uint32_t tile_index) {
    const size_t base = static_cast<size_t>(tile_index) * kBgTileBytes;
    if (base + kBgTileBytes > tile_rom.size()) return false;
    const uint8_t* src = tile_rom.data() + base;
    bool all_zero = true;
    bool all_ff = true;
    for (int i = 0; i < kBgTileBytes; ++i) {
        if (src[i] != 0x00u) all_zero = false;
        if (src[i] != 0xFFu) all_ff = false;
        if (!all_zero && !all_ff) return true;
    }
    return false;
}

// ============================================================================
// IGS023 Sprite Decoder (A-ROM 5bpp color + B-ROM 16-bit mask)
// ============================================================================

uint32_t decode_sprite_raw(const std::vector<uint16_t>& adata,
                           const std::vector<uint16_t>& bdata,
                           uint32_t b_word_offset,
                           int width_chunks,
                           int height,
                           std::vector<uint8_t>& out_indices,
                           uint32_t* out_a_word_offset,
                           uint32_t* out_next_b_offset) {
    if (adata.empty() || bdata.empty() || width_chunks <= 0 || height <= 0) {
        out_indices.clear();
        return 0;
    }

    const uint32_t amask = static_cast<uint32_t>(adata.size() - 1);
    const uint32_t bmask = static_cast<uint32_t>(bdata.size() - 1);

    // 2-word (32-bit LE) header in B-ROM encodes A-ROM word offset << 2
    const uint32_t raw_a = (static_cast<uint32_t>(bdata[(b_word_offset + 1) & bmask]) << 16)
                         |  static_cast<uint32_t>(bdata[(b_word_offset + 0) & bmask]);
    uint32_t aoffset = raw_a >> 2;
    int abit = 0;
    uint32_t boffset = b_word_offset + 2;

    if (out_a_word_offset) {
        *out_a_word_offset = aoffset;
    }

    const int px_w = width_chunks * 16;
    out_indices.assign(static_cast<size_t>(px_w) * static_cast<size_t>(height), 0xFFu);

    uint32_t opaque_count = 0;
    for (int y = 0; y < height; ++y) {
        uint8_t* row = out_indices.data() + static_cast<size_t>(y) * static_cast<size_t>(px_w);
        for (int xc = 0; xc < width_chunks; ++xc) {
            uint16_t msk = bdata[boffset & bmask];
            boffset++;
            for (int x = 0; x < 16; ++x) {
                if ((msk & 1u) == 0u) {
                    const uint8_t pix = static_cast<uint8_t>((adata[aoffset & amask] >> abit) & 0x1Fu);
                    abit += 5;
                    if (abit >= 15) {
                        aoffset++;
                        abit = 0;
                    }
                    row[xc * 16 + x] = pix;
                    opaque_count++;
                }
                msk >>= 1;
            }
        }
    }

    if (out_next_b_offset) {
        *out_next_b_offset = boffset;
    }
    return opaque_count;
}

std::vector<DiscoveredSprite> scan_bdata_sprites(const std::vector<uint16_t>& adata,
                                                 const std::vector<uint16_t>& bdata,
                                                 size_t max_sprites) {
    std::vector<DiscoveredSprite> found;
    if (adata.empty() || bdata.size() < 8) {
        return found;
    }

    const uint32_t adata_words = static_cast<uint32_t>(adata.size());
    const uint32_t bdata_words = static_cast<uint32_t>(bdata.size());

    auto read_header = [&](uint32_t pos, uint32_t& out_a_word) -> bool {
        if (pos + 2 > bdata_words) return false;
        const uint32_t raw = (static_cast<uint32_t>(bdata[pos + 1]) << 16) | bdata[pos];
        if (raw == 0xFFFFFFFFu || (raw & 3u) != 0u) return false;
        const uint32_t aw = raw >> 2;
        if (aw >= adata_words) return false;
        out_a_word = aw;
        return true;
    };

    found.reserve(std::min<size_t>(max_sprites, 4096));

    uint32_t pos = 0;
    while (pos + 6 < bdata_words && found.size() < max_sprites) {
        uint32_t cur_a = 0;
        if (!read_header(pos, cur_a)) {
            pos++;
            continue;
        }

        // Scan forward for the next sprite header whose A-ROM offset matches the exact
        // 3-pixels-per-word advancement invariant of the IGS023 sprite decoder.
        uint32_t opaque = 0;
        bool matched = false;
        const uint32_t max_body = std::min<uint32_t>(4096u, bdata_words - pos - 4u);

        for (uint32_t w = 1; w <= max_body; ++w) {
            const uint16_t msk = bdata[pos + 2 + w - 1];
            opaque += static_cast<uint32_t>(popcount16(static_cast<uint16_t>(~msk)));

            if (w < 2 || opaque == 0) {
                continue;
            }

            const uint32_t p_next = pos + 2 + w;
            uint32_t next_a = 0;
            if (!read_header(p_next, next_a)) {
                continue;
            }

            const uint32_t consumed_a_words = (opaque + 2u) / 3u;
            const uint32_t expected_a = cur_a + consumed_a_words;
            if (next_a == expected_a) {
                DiscoveredSprite spr;
                spr.b_word_offset = pos;
                spr.a_word_offset = cur_a;
                spr.mask_words = w;
                spr.opaque_pixels = opaque;
                estimate_sprite_dimensions(bdata, pos + 2, w, spr.est_width_chunks, spr.est_height);
                found.push_back(spr);
                pos = p_next;
                matched = true;
                break;
            }
        }

        if (!matched) {
            // Skip past unindexed/blank region
            if (bdata[pos] == 0xFFFFu && bdata[pos + 1] == 0xFFFFu) {
                while (pos < bdata_words && bdata[pos] == 0xFFFFu) {
                    ++pos;
                }
            } else {
                pos += 1;
            }
        }
    }

    return found;
}

// ============================================================================
// Palettes (Built-in visualization + 68K ROM xRGB555 scanner)
// ============================================================================

std::vector<Palette32> create_builtin_palettes() {
    std::vector<Palette32> pals;

    // 0: Arcade Steel / Shmup Default (high contrast across 0..31)
    {
        Palette32 p;
        p.name = "Shmup Steel & Fire (Built-in)";
        for (int i = 0; i < 32; ++i) {
            if (i == 0) {
                p.colors[i] = 0xFF10141Eu;
            } else if (i < 16) {
                // Cool steel blues -> white highlights (great for 4bpp TX fonts & ships)
                const int t = i * 255 / 15;
                const uint32_t r = static_cast<uint32_t>(std::min(255, t * 85 / 100 + 20));
                const uint32_t g = static_cast<uint32_t>(std::min(255, t * 95 / 100 + 25));
                const uint32_t b = static_cast<uint32_t>(std::min(255, t + 40));
                p.colors[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
            } else {
                // Warm amber/crimson/gold accents (great for 5bpp bullets, bees, explosions)
                const int t = (i - 16) * 255 / 15;
                const uint32_t r = static_cast<uint32_t>(std::min(255, 110 + t * 60 / 100));
                const uint32_t g = static_cast<uint32_t>(std::min(255, 30 + t * 88 / 100));
                const uint32_t b = static_cast<uint32_t>(std::min(255, 10 + t * 45 / 100));
                p.colors[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        pals.push_back(std::move(p));
    }

    // 1: Crisp Grayscale (linear luminance)
    {
        Palette32 p;
        p.name = "Grayscale Linear (Built-in)";
        for (int i = 0; i < 32; ++i) {
            const uint32_t v = static_cast<uint32_t>(i * 255 / 31);
            p.colors[i] = 0xFF000000u | (v << 16) | (v << 8) | v;
        }
        pals.push_back(std::move(p));
    }

    // 2: Bee Storm Amber / Gold
    {
        Palette32 p;
        p.name = "Bee Storm Gold (Built-in)";
        for (int i = 0; i < 32; ++i) {
            const double t = static_cast<double>(i) / 31.0;
            const uint32_t r = static_cast<uint32_t>(std::clamp(t * 1.4, 0.0, 1.0) * 255.0);
            const uint32_t g = static_cast<uint32_t>(std::clamp(t * t * 1.15, 0.0, 1.0) * 255.0);
            const uint32_t b = static_cast<uint32_t>(std::clamp((t - 0.5) * 1.8, 0.0, 1.0) * 255.0);
            p.colors[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        pals.push_back(std::move(p));
    }

    // 3: High-Contrast Rainbow (debug individual pen indices)
    {
        Palette32 p;
        p.name = "Index Debug Rainbow (Built-in)";
        for (int i = 0; i < 32; ++i) {
            const double h = (static_cast<double>(i) / 32.0) * 6.0;
            const double s = (i % 2 == 0) ? 0.90 : 0.65;
            const double v = 0.45 + 0.55 * (static_cast<double>(i & 7) / 7.0);
            const int hi = static_cast<int>(h) % 6;
            const double f = h - std::floor(h);
            const double p0 = v * (1.0 - s);
            const double q = v * (1.0 - f * s);
            const double t = v * (1.0 - (1.0 - f) * s);
            double rf = 0, gf = 0, bf = 0;
            switch (hi) {
                case 0: rf = v;  gf = t;  bf = p0; break;
                case 1: rf = q;  gf = v;  bf = p0; break;
                case 2: rf = p0; gf = v;  bf = t;  break;
                case 3: rf = p0; gf = q;  bf = v;  break;
                case 4: rf = t;  gf = p0; bf = v;  break;
                default: rf = v; gf = p0; bf = q;  break;
            }
            const uint32_t r = static_cast<uint32_t>(rf * 255.0);
            const uint32_t g = static_cast<uint32_t>(gf * 255.0);
            const uint32_t b = static_cast<uint32_t>(bf * 255.0);
            p.colors[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        pals.push_back(std::move(p));
    }

    return pals;
}

std::vector<Palette32> scan_rom_palettes(const std::vector<uint8_t>& maincpu_rom, size_t max_palettes) {
    std::vector<Palette32> out;
    // Cart 68000 ROM sits at 0x100000..0x2FFFFF in maincpu_rom (already big-endian word-swapped)
    constexpr size_t kStart = 0x100000;
    constexpr size_t kEnd   = 0x300000;
    if (maincpu_rom.size() < kEnd) {
        return out;
    }

    // Heuristic scan for 32-color xRGB555 blocks (64 bytes aligned):
    // - Bit 15 must be 0 for all 32 entries (valid 15-bit xRGB555)
    // - At least 14 distinct colors
    // - Smooth gradient / low average step distance typical of real game sprite/BG palettes
    for (size_t off = kStart; off + 64 <= kEnd && out.size() < max_palettes; off += 64) {
        bool valid_rgb555 = true;
        std::array<uint16_t, 32> raw{};
        for (int i = 0; i < 32; ++i) {
            const uint16_t w = (static_cast<uint16_t>(maincpu_rom[off + i * 2]) << 8)
                             |  static_cast<uint16_t>(maincpu_rom[off + i * 2 + 1]);
            if (w & 0x8000u) {
                valid_rgb555 = false;
                break;
            }
            raw[i] = w;
        }
        if (!valid_rgb555) continue;

        // Count unique colors & compute color smoothness
        std::array<uint16_t, 32> sorted = raw;
        std::sort(sorted.begin(), sorted.end());
        const size_t unique_cnt = static_cast<size_t>(std::unique(sorted.begin(), sorted.end()) - sorted.begin());
        if (unique_cnt < 14) continue;

        int total_delta = 0;
        for (int i = 0; i < 31; ++i) {
            const int r0 = (raw[i] >> 10) & 31, g0 = (raw[i] >> 5) & 31, b0 = raw[i] & 31;
            const int r1 = (raw[i + 1] >> 10) & 31, g1 = (raw[i + 1] >> 5) & 31, b1 = raw[i + 1] & 31;
            total_delta += std::abs(r1 - r0) + std::abs(g1 - g0) + std::abs(b1 - b0);
        }
        const double avg_delta = static_cast<double>(total_delta) / 31.0;
        if (avg_delta > 16.0 || avg_delta < 1.5) continue;

        Palette32 pal;
        char label[64];
        std::snprintf(label, sizeof(label), "68K ROM Palette @ 0x%06zX", off);
        pal.name = label;
        for (int i = 0; i < 32; ++i) {
            pal.colors[i] = pgm_rgb555_to_argb8888(raw[i]);
        }
        out.push_back(std::move(pal));
    }

    return out;
}

// ============================================================================
// Framebuffer Drawing Primitives & 5x7 Bitmap Font
// ============================================================================

void fill_rect_argb(uint32_t* fb, int fb_w, int fb_h,
                    int x, int y, int w, int h, uint32_t color) {
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(fb_w, x + w);
    const int y1 = std::min(fb_h, y + h);
    for (int py = y0; py < y1; ++py) {
        uint32_t* row = fb + static_cast<size_t>(py) * fb_w;
        for (int px = x0; px < x1; ++px) {
            row[px] = color;
        }
    }
}

void draw_rect_outline_argb(uint32_t* fb, int fb_w, int fb_h,
                            int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    fill_rect_argb(fb, fb_w, fb_h, x, y, w, 1, color);
    fill_rect_argb(fb, fb_w, fb_h, x, y + h - 1, w, 1, color);
    fill_rect_argb(fb, fb_w, fb_h, x, y, 1, h, color);
    fill_rect_argb(fb, fb_w, fb_h, x + w - 1, y, 1, h, color);
}

namespace {

uint32_t decode_utf8_next(const std::string& s, size_t& i) {
    const uint8_t b0 = static_cast<uint8_t>(s[i++]);
    if (b0 < 0x80u) return b0;
    if ((b0 & 0xE0u) == 0xC0u && i < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[i++]);
        return ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6) | (b1 & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && i + 1u < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[i++]);
        const uint8_t b2 = static_cast<uint8_t>(s[i++]);
        return ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12)
             | ((static_cast<uint32_t>(b1 & 0x3Fu)) << 6)
             |  (static_cast<uint32_t>(b2 & 0x3Fu));
    }
    if ((b0 & 0xF8u) == 0xF0u && i + 2u < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[i++]);
        const uint8_t b2 = static_cast<uint8_t>(s[i++]);
        const uint8_t b3 = static_cast<uint8_t>(s[i++]);
        return ((static_cast<uint32_t>(b0 & 0x07u)) << 18)
             | ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12)
             | ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6)
             |  (static_cast<uint32_t>(b3 & 0x3Fu));
    }
    return static_cast<uint32_t>('?');
}

} // namespace

int measure_text_argb(const std::string& text, int scale) {
    if (scale < 1) scale = 1;
    int max_w = 0;
    int cur_w = 0;
    size_t i = 0;
    while (i < text.size()) {
        const uint32_t cp = decode_utf8_next(text, i);
        if (cp == '\n') {
            if (cur_w > max_w) max_w = cur_w;
            cur_w = 0;
        } else if (cp < 0x80u) {
            cur_w += 6 * scale;
        } else {
            cur_w += 13 * scale;
        }
    }
    return (cur_w > max_w) ? cur_w : max_w;
}

void draw_text_argb(uint32_t* fb, int fb_w, int fb_h,
                    int x, int y, const std::string& text,
                    uint32_t fg_argb, uint32_t bg_argb, int scale) {
    if (scale < 1) scale = 1;
    int cx = x;
    size_t i = 0;
    while (i < text.size()) {
        const uint32_t cp = decode_utf8_next(text, i);
        if (cp == '\n') {
            cx = x;
            y += 12 * scale;
            continue;
        }
        if (cp < 0x80u) {
            const int idx = (cp >= 32u && cp <= 126u) ? static_cast<int>(cp - 32u) : ('?' - 32);
            const uint8_t* glyph = kFont5x7[idx];

            if (bg_argb != 0) {
                fill_rect_argb(fb, fb_w, fb_h, cx, y, 6 * scale, 8 * scale, bg_argb);
            }

            for (int col = 0; col < 5; ++col) {
                const uint8_t bits = glyph[col];
                for (int row = 0; row < 7; ++row) {
                    if (bits & (1u << row)) {
                        fill_rect_argb(fb, fb_w, fb_h,
                                       cx + col * scale, y + row * scale,
                                       scale, scale, fg_argb);
                    }
                }
            }
            cx += 6 * scale;
        } else {
            const CjkGlyph12* cg = find_cjk_glyph(cp);
            if (bg_argb != 0) {
                fill_rect_argb(fb, fb_w, fb_h, cx, y - 2 * scale, 13 * scale, 12 * scale, bg_argb);
            }
            if (cg) {
                // Vertically align 12px CJK glyph neatly against the 7px ASCII baseline
                const int cy = y - 2 * scale;
                for (int row = 0; row < 12; ++row) {
                    const uint16_t bits = cg->rows[row];
                    if (bits == 0u) continue;
                    for (int col = 0; col < 12; ++col) {
                        if (bits & (1u << (11 - col))) {
                            fill_rect_argb(fb, fb_w, fb_h,
                                           cx + col * scale, cy + row * scale,
                                           scale, scale, fg_argb);
                        }
                    }
                }
            } else {
                // Unknown codepoint fallback: compact box
                draw_rect_outline_argb(fb, fb_w, fb_h, cx + scale, y, 8 * scale, 7 * scale, fg_argb);
            }
            cx += 13 * scale;
        }
    }
}

} // namespace ddp2
