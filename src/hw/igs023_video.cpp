#include "ddp2/hw/igs023_video.h"
#include "ddp2/hw/state_serializer.h"

#include <algorithm>
#include <cstring>

namespace ddp2::hw {

namespace {

constexpr uint16_t kSpriteRamMask[5] = { 0xFFFFu, 0xFBFFu, 0x7FFFu, 0xFFFFu, 0xFFFFu };

inline int32_t sign_extend(uint32_t val, int bits) {
    const uint32_t sign_bit = 1u << (bits - 1);
    return static_cast<int32_t>((val ^ sign_bit) - sign_bit);
}

inline uint16_t combine16(uint16_t old_val, uint16_t new_val, uint16_t mask) {
    return static_cast<uint16_t>((old_val & ~mask) | (new_val & mask));
}

} // namespace

Igs023Video::Igs023Video() {
    index_fb_.assign(static_cast<size_t>(kWidth) * kHeight, 0x3FFu);
    priority_fb_.assign(static_cast<size_t>(kWidth) * kHeight, 0);
    framebuffer_.assign(static_cast<size_t>(kWidth) * kHeight, 0xFF000000u);
    spritelist_.reserve(256);
    reset();
}

void Igs023Video::attach_roms(const std::vector<uint8_t>* tile_rom,
                              const std::vector<uint16_t>* sprcol_rom,
                              const std::vector<uint16_t>* sprmask_rom) {
    tile_rom_ = tile_rom;
    adata_ = sprcol_rom;
    bdata_ = sprmask_rom;
}

void Igs023Video::reset() {
    bg_videoram_.fill(0);
    tx_videoram_.fill(0);
    rowscrollram_.fill(0);
    spritebuffer_.fill(0);
    zoomram_.fill(0);
    paletteram_.fill(0);
    palette_argb_.fill(0xFF000000u);

    bg_yscroll_ = 0;
    bg_xscroll_ = 0;
    bg_scale_ = 0x210;
    tx_yscroll_ = 0;
    tx_xscroll_ = 0;
    ctrl_ = 0;
    vpos_ = 0;
    irq4_pending_ = false;
    irq6_pending_ = false;
    irq4_count_ = 0;
    irq6_count_ = 0;
    spritelist_.clear();
    last_sprite_count_ = 0;
}

uint16_t Igs023Video::videoram_read16(uint32_t offset) {
    const uint32_t a = offset & 0x7FFEu;
    if (a < 0x4000u) {
        return bg_videoram_[(a & 0x0FFEu) >> 1];
    }
    if (a < 0x7000u) {
        return tx_videoram_[((a - 0x4000u) & 0x1FFEu) >> 1];
    }
    return rowscrollram_[(a - 0x7000u) >> 1];
}

void Igs023Video::videoram_write16(uint32_t offset, uint16_t data, uint16_t mask) {
    const uint32_t a = offset & 0x7FFEu;
    if (a < 0x4000u) {
        auto& slot = bg_videoram_[(a & 0x0FFEu) >> 1];
        slot = combine16(slot, data, mask);
    } else if (a < 0x7000u) {
        auto& slot = tx_videoram_[((a - 0x4000u) & 0x1FFEu) >> 1];
        slot = combine16(slot, data, mask);
    } else {
        auto& slot = rowscrollram_[(a - 0x7000u) >> 1];
        slot = combine16(slot, data, mask);
    }
}

uint16_t Igs023Video::palette_read16(uint32_t offset) {
    const uint32_t idx = (offset >> 1);
    if (idx < kPaletteEntries) {
        return paletteram_[idx];
    }
    return 0;
}

void Igs023Video::palette_write16(uint32_t offset, uint16_t data, uint16_t mask) {
    const uint32_t idx = (offset >> 1);
    if (idx < kPaletteEntries) {
        paletteram_[idx] = combine16(paletteram_[idx], data, mask);
        palette_argb_[idx] = pgm_rgb555_to_argb8888(paletteram_[idx]);
    }
}

uint16_t Igs023Video::videoregs_read16(uint32_t offset) {
    const uint32_t a = offset & 0xFFFEu;
    if (a < 0x1000u) return spritebuffer_[a >> 1];
    switch (a) {
        case 0x2000u: return bg_yscroll_;
        case 0x3000u: return bg_xscroll_;
        case 0x4000u: return bg_scale_;
        case 0x5000u: return tx_yscroll_;
        case 0x6000u: return tx_xscroll_;
        case 0x7000u: return vpos_;
        case 0xE000u: return ctrl_;
        default:      return 0;
    }
}

void Igs023Video::videoregs_write16(uint32_t offset, uint16_t data, uint16_t mask) {
    const uint32_t a = offset & 0xFFFEu;
    if (a < 0x1000u) {
        auto& slot = spritebuffer_[a >> 1];
        slot = combine16(slot, data, mask);
        return;
    }
    if (a >= 0x1000u && a < 0x1040u) {
        auto& slot = zoomram_[(a - 0x1000u) >> 1];
        slot = combine16(slot, data, mask);
        return;
    }
    switch (a) {
        case 0x2000u: bg_yscroll_ = combine16(bg_yscroll_, data, mask); break;
        case 0x3000u: bg_xscroll_ = combine16(bg_xscroll_, data, mask); break;
        case 0x4000u: bg_scale_   = combine16(bg_scale_, data, mask);   break;
        case 0x5000u: tx_yscroll_ = combine16(tx_yscroll_, data, mask); break;
        case 0x6000u: tx_xscroll_ = combine16(tx_xscroll_, data, mask); break;
        case 0xE000u:
            ctrl_ = combine16(ctrl_, data, mask);
            if ((ctrl_ & 0x0004u) == 0) irq4_pending_ = false;
            if ((ctrl_ & 0x0008u) == 0) irq6_pending_ = false;
            break;
        default:
            break;
    }
}

void Igs023Video::trigger_irq4_tick() {
    if (ctrl_ & 0x0004u) {
        irq4_pending_ = true;
        irq4_count_++;
    }
}

void Igs023Video::on_vblank_start(const uint8_t* mainram_be, size_t mainram_size) {
    perform_sprite_dma(mainram_be, mainram_size);
    parse_spritelist();
    if (ctrl_ & 0x0008u) {
        irq6_pending_ = true;
        irq6_count_++;
    }
}

void Igs023Video::perform_sprite_dma(const uint8_t* mainram_be, size_t mainram_size) {
    if ((ctrl_ & 0x0001u) == 0 || !mainram_be || mainram_size < 0x0A00u) {
        return;
    }
    // Hardware copies up to 256 x 5 words from Main RAM 0x800000 into spritebuffer (8-word stride),
    // halting immediately when (word4 & 0x7FFF) == 0.
    size_t src_word = 0;
    for (int i = 0; i < 256; ++i) {
        const size_t dst_base = static_cast<size_t>(i) * 8;
        for (int c = 0; c < 5; ++c) {
            const size_t byte_off = src_word * 2;
            const uint16_t raw = (static_cast<uint16_t>(mainram_be[byte_off]) << 8)
                               |  static_cast<uint16_t>(mainram_be[byte_off + 1]);
            spritebuffer_[dst_base + c] = static_cast<uint16_t>(raw & kSpriteRamMask[c]);
            src_word++;
        }
        if ((spritebuffer_[dst_base + 4] & 0x7FFFu) == 0) {
            break;
        }
    }
}

void Igs023Video::parse_spritelist() {
    spritelist_.clear();
    for (int sprite_num = 0; sprite_num < 0x1000 / 2; sprite_num += 8) {
        const uint16_t spr4 = spritebuffer_[sprite_num + 4];
        if ((spr4 & 0x7FFFu) == 0) {
            break;
        }

        const uint16_t spr0 = spritebuffer_[sprite_num + 0];
        const uint16_t spr1 = spritebuffer_[sprite_num + 1];
        const uint16_t spr2 = spritebuffer_[sprite_num + 2];
        const uint16_t spr3 = spritebuffer_[sprite_num + 3];

        SpriteEntry s;
        s.xgrow = (spr0 & 0x8000u) != 0;
        int xzom = (spr0 & 0x7800u) >> 11;
        s.x = sign_extend(spr0 & 0x07FFu, 11);

        s.ygrow = (spr1 & 0x8000u) != 0;
        int yzom = (spr1 & 0x7800u) >> 11;
        s.y = sign_extend(spr1 & 0x03FFu, 10);

        s.flip   = (spr2 & 0x6000u) >> 13;
        s.color  = (spr2 & 0x1F00u) >> 8;
        s.pri    = (spr2 & 0x0080u) != 0 ? 1 : 0;
        s.offs   = (static_cast<uint32_t>(spr2 & 0x007Fu) << 16) | spr3;
        s.width  = (spr4 & 0x7E00u) >> 9;
        s.height = (spr4 & 0x01FFu);

        if (s.xgrow) xzom = 0x10 - xzom;
        if (s.ygrow) yzom = 0x10 - yzom;

        s.xzoom = (xzom < 0x10)
            ? ((xzom == 0x0F) ? 1u : ((static_cast<uint32_t>(zoomram_[xzom * 2]) << 16) | zoomram_[xzom * 2 + 1]))
            : 0u;
        s.yzoom = (yzom < 0x10)
            ? ((yzom == 0x0F) ? 1u : ((static_cast<uint32_t>(zoomram_[yzom * 2]) << 16) | zoomram_[yzom * 2 + 1]))
            : 0u;

        spritelist_.push_back(s);
    }
    last_sprite_count_ = static_cast<int>(spritelist_.size());
}

void Igs023Video::render_bg_layer() {
    if ((ctrl_ & 0x1000u) != 0 || !tile_rom_ || tile_rom_->empty()) {
        return;
    }

    // BG tilemap: 64x16 tiles of 32x32 5bpp = 2048x512 virtual plane
    uint8_t tile_cache[1024];
    uint32_t cached_tileno = 0xFFFFFFFFu;

    for (int sy = 0; sy < kHeight; ++sy) {
        const int map_y = (sy + static_cast<int>(bg_yscroll_)) & 0x1FF;
        const int tile_row = map_y >> 5;   // 0..15
        const int fine_y = map_y & 31;     // 0..31
        const int row_scroll_x = static_cast<int>(bg_xscroll_) + static_cast<int>(rowscrollram_[sy]);

        uint16_t* dst = index_fb_.data() + static_cast<size_t>(sy) * kWidth;
        uint8_t* pri = priority_fb_.data() + static_cast<size_t>(sy) * kWidth;

        for (int sx = 0; sx < kWidth; ++sx) {
            const int map_x = (sx + row_scroll_x) & 0x7FF;
            const int tile_col = map_x >> 5; // 0..63
            const int fine_x = map_x & 31;

            const size_t tindex = static_cast<size_t>(tile_row * 64 + tile_col);
            const uint32_t tileno = bg_videoram_[tindex * 2];
            const uint16_t attr = bg_videoram_[tindex * 2 + 1];
            const uint16_t pal_base = static_cast<uint16_t>(0x400u + (((attr & 0x3Eu) >> 1) * 32u));
            const bool flipx = (attr & 0x40u) != 0;
            const bool flipy = (attr & 0x80u) != 0;

            if (tileno != cached_tileno) {
                decode_bg_tile_32x32(*tile_rom_, tileno, tile_cache);
                cached_tileno = tileno;
            }

            const int tx = flipx ? (31 - fine_x) : fine_x;
            const int ty = flipy ? (31 - fine_y) : fine_y;
            const uint8_t pen = tile_cache[ty * 32 + tx];
            if (pen != kBgTransparentPen) {
                dst[sx] = static_cast<uint16_t>(pal_base + pen);
                pri[sx] = 2u; // BG priority bit
            }
        }
    }
}

inline uint8_t Igs023Video::get_sprite_pix() {
    const uint32_t amask = static_cast<uint32_t>(adata_->size() - 1);
    const uint8_t srcdat = static_cast<uint8_t>(((*adata_)[aoffset_ & amask] >> abit_) & 0x1Fu);
    abit_ += 5;
    if (abit_ >= 15) {
        aoffset_++;
        abit_ = 0;
    }
    return srcdat;
}

inline void Igs023Video::put_sprite_pix(int xdrawpos, int pri, uint16_t* dest, uint8_t* destpri, uint16_t srcdat) {
    if (xdrawpos >= 0 && xdrawpos < kWidth) {
        if ((destpri[xdrawpos] & 1u) == 0) {
            if (!pri || (destpri[xdrawpos] & 2u) == 0) {
                dest[xdrawpos] = srcdat;
            }
        }
        destpri[xdrawpos] |= 1u;
    }
}

void Igs023Video::draw_sprite_line(int wide, uint16_t* dest, uint8_t* destpri,
                                   uint32_t xzoom, bool xgrow, int flip, int xpos,
                                   int pri, int realxsize, int palt, bool draw) {
    const uint32_t bmask = static_cast<uint32_t>(bdata_->size() - 1);
    const bool flipx = (flip & 1) != 0;
    int xoffset = 0;
    int xcntdraw = 0;

    for (int xcnt = 0; xcnt < wide; ++xcnt) {
        uint16_t msk = (*bdata_)[boffset_ & bmask];

        for (int x = 0; x < 16; ++x) {
            const bool xzoombit = ((xzoom >> (xoffset & 31)) & 1u) != 0;
            xoffset++;

            if ((msk & 1u) == 0u) {
                const uint16_t srcdat = static_cast<uint16_t>(get_sprite_pix() + palt * 32);
                if (draw && (xgrow || !xzoombit)) {
                    const int cols = xzoombit ? 2 : 1;
                    for (int i = 0; i < cols; ++i) {
                        const int xdrawpos = flipx ? (xpos + realxsize - xcntdraw) : (xpos + xcntdraw);
                        put_sprite_pix(xdrawpos, pri, dest, destpri, srcdat);
                        xcntdraw++;
                    }
                }
            } else {
                if (xgrow || !xzoombit) {
                    xcntdraw += xzoombit ? 2 : 1;
                }
            }
            msk >>= 1;
        }
        boffset_++;
    }
}

void Igs023Video::draw_sprite_zoomed(const SpriteEntry& s) {
    if (s.width <= 0 || s.height <= 0) return;

    const uint32_t bmask = static_cast<uint32_t>(bdata_->size() - 1);
    boffset_ = s.offs;

    const uint32_t raw_a = (static_cast<uint32_t>((*bdata_)[(boffset_ + 1) & bmask]) << 16)
                         |  static_cast<uint32_t>((*bdata_)[(boffset_ + 0) & bmask]);
    aoffset_ = raw_a >> 2;
    abit_ = 0;
    boffset_ += 2;

    int realysize = 0;
    for (int ycnt = 0; ycnt < s.height; ++ycnt) {
        const bool yzoombit = ((s.yzoom >> (ycnt & 31)) & 1u) != 0;
        if (s.ygrow || !yzoombit) {
            realysize += yzoombit ? 2 : 1;
        }
    }
    realysize--;

    int realxsize = 0;
    for (int xcnt = 0; xcnt < s.width * 16; ++xcnt) {
        const bool xzoombit = ((s.xzoom >> (xcnt & 31)) & 1u) != 0;
        if (s.xgrow || !xzoombit) {
            realxsize += xzoombit ? 2 : 1;
        }
    }
    realxsize--;

    const bool flipy = (s.flip & 2) != 0;
    int ycntdraw = 0;

    for (int ycnt = 0; ycnt < s.height; ++ycnt) {
        const bool yzoombit = ((s.yzoom >> (ycnt & 31)) & 1u) != 0;

        if (yzoombit && s.ygrow) {
            // Double this scanline
            const uint32_t saved_a = aoffset_;
            const int saved_bit = abit_;
            const uint32_t saved_b = boffset_;

            for (int rep = 0; rep < 2; ++rep) {
                if (rep == 1) {
                    aoffset_ = saved_a;
                    abit_ = saved_bit;
                    boffset_ = saved_b;
                }
                const int ydrawpos = flipy ? (s.y + realysize - ycntdraw) : (s.y + ycntdraw);
                if (ydrawpos >= 0 && ydrawpos < kHeight) {
                    draw_sprite_line(s.width,
                                     index_fb_.data() + static_cast<size_t>(ydrawpos) * kWidth,
                                     priority_fb_.data() + static_cast<size_t>(ydrawpos) * kWidth,
                                     s.xzoom, s.xgrow, s.flip, s.x, s.pri, realxsize, s.color, true);
                } else {
                    draw_sprite_line(s.width, nullptr, nullptr,
                                     s.xzoom, s.xgrow, s.flip, s.x, s.pri, realxsize, s.color, false);
                }
                ycntdraw++;
            }
        } else if (yzoombit && !s.ygrow) {
            // Skip this scanline (still advance compressed A/B streams)
            draw_sprite_line(s.width, nullptr, nullptr,
                             s.xzoom, s.xgrow, s.flip, s.x, s.pri, realxsize, s.color, false);
        } else {
            // Normal 1x scanline
            const int ydrawpos = flipy ? (s.y + realysize - ycntdraw) : (s.y + ycntdraw);
            if (ydrawpos >= 0 && ydrawpos < kHeight) {
                draw_sprite_line(s.width,
                                 index_fb_.data() + static_cast<size_t>(ydrawpos) * kWidth,
                                 priority_fb_.data() + static_cast<size_t>(ydrawpos) * kWidth,
                                 s.xzoom, s.xgrow, s.flip, s.x, s.pri, realxsize, s.color, true);
            } else {
                draw_sprite_line(s.width, nullptr, nullptr,
                                 s.xzoom, s.xgrow, s.flip, s.x, s.pri, realxsize, s.color, false);
            }
            ycntdraw++;
        }
    }
}

void Igs023Video::render_sprites() {
    if (!adata_ || adata_->empty() || !bdata_ || bdata_->empty()) {
        return;
    }
    const bool disable_high_pri = (ctrl_ & 0x2000u) != 0;
    // IGS023 scans the sprite list in reverse order (last entry down to 0) with
    // first-writer-wins occlusion (priority_fb & 1), so higher-index sprites
    // render on top of lower-index sprites.
    for (int i = static_cast<int>(spritelist_.size()) - 1; i >= 0; --i) {
        const auto& s = spritelist_[static_cast<size_t>(i)];
        if (disable_high_pri && s.pri == 0) {
            continue;
        }
        draw_sprite_zoomed(s);
    }
}

void Igs023Video::render_tx_layer() {
    if ((ctrl_ & 0x0800u) != 0 || !tile_rom_ || tile_rom_->empty()) {
        return;
    }

    // TX tilemap: 64x32 tiles of 8x8 4bpp = 512x256 virtual plane
    uint8_t tile_cache[64];
    uint32_t cached_tileno = 0xFFFFFFFFu;

    for (int sy = 0; sy < kHeight; ++sy) {
        const int map_y = (sy + static_cast<int>(tx_yscroll_)) & 0xFF;
        const int tile_row = map_y >> 3; // 0..31
        const int fine_y = map_y & 7;

        uint16_t* dst = index_fb_.data() + static_cast<size_t>(sy) * kWidth;

        for (int sx = 0; sx < kWidth; ++sx) {
            const int map_x = (sx + static_cast<int>(tx_xscroll_)) & 0x1FF;
            const int tile_col = map_x >> 3; // 0..63
            const int fine_x = map_x & 7;

            const size_t tindex = static_cast<size_t>(tile_row * 64 + tile_col);
            const uint32_t tileno = tx_videoram_[tindex * 2];
            const uint16_t attr = tx_videoram_[tindex * 2 + 1];
            const uint16_t pal_base = static_cast<uint16_t>(0x800u + (((attr & 0x3Eu) >> 1) * 16u));
            const bool flipx = (attr & 0x40u) != 0;
            const bool flipy = (attr & 0x80u) != 0;

            if (tileno != cached_tileno) {
                decode_tx_tile_8x8(*tile_rom_, tileno, tile_cache);
                cached_tileno = tileno;
            }

            const int tx = flipx ? (7 - fine_x) : fine_x;
            const int ty = flipy ? (7 - fine_y) : fine_y;
            const uint8_t pen = tile_cache[ty * 8 + tx];
            if (pen != kTxTransparentPen) {
                dst[sx] = static_cast<uint16_t>(pal_base + pen);
            }
        }
    }
}

void Igs023Video::render_frame() {
    // Hardware fill color 0x3FF (required for DDP2 IGS logo background!)
    std::fill(index_fb_.begin(), index_fb_.end(), static_cast<uint16_t>(0x3FFu));
    std::fill(priority_fb_.begin(), priority_fb_.end(), static_cast<uint8_t>(0));

    render_bg_layer();
    render_sprites();
    render_tx_layer();

    const size_t count = index_fb_.size();
    for (size_t i = 0; i < count; ++i) {
        const uint16_t idx = index_fb_[i];
        framebuffer_[i] = (idx < kPaletteEntries) ? palette_argb_[idx] : 0xFF000000u;
    }
}

std::vector<Igs023Video::SpriteBox> Igs023Video::active_sprite_boxes() const {
    std::vector<SpriteBox> out;
    out.reserve(spritelist_.size());
    for (const auto& s : spritelist_) {
        if (s.width <= 0 || s.height <= 0) continue;
        SpriteBox b;
        b.x = s.x;
        b.y = s.y;
        b.w = s.width * 16;
        b.h = s.height;
        b.color = s.color;
        b.pri = s.pri;
        out.push_back(b);
    }
    return out;
}

void Igs023Video::save_state(StateWriter& w) const {
    w.write_array(bg_videoram_);
    w.write_array(tx_videoram_);
    w.write_array(rowscrollram_);
    w.write_array(spritebuffer_);
    w.write_array(zoomram_);
    w.write_array(paletteram_);
    w.write_pod(bg_yscroll_);
    w.write_pod(bg_xscroll_);
    w.write_pod(bg_scale_);
    w.write_pod(tx_yscroll_);
    w.write_pod(tx_xscroll_);
    w.write_pod(ctrl_);
    w.write_pod(vpos_);
    w.write_pod(irq4_pending_);
    w.write_pod(irq6_pending_);
    w.write_pod(irq4_count_);
    w.write_pod(irq6_count_);
}

bool Igs023Video::load_state(StateReader& r) {
    r.read_array(bg_videoram_);
    r.read_array(tx_videoram_);
    r.read_array(rowscrollram_);
    r.read_array(spritebuffer_);
    r.read_array(zoomram_);
    r.read_array(paletteram_);
    r.read_pod(bg_yscroll_);
    r.read_pod(bg_xscroll_);
    r.read_pod(bg_scale_);
    r.read_pod(tx_yscroll_);
    r.read_pod(tx_xscroll_);
    r.read_pod(ctrl_);
    r.read_pod(vpos_);
    r.read_pod(irq4_pending_);
    r.read_pod(irq6_pending_);
    r.read_pod(irq4_count_);
    r.read_pod(irq6_count_);
    if (!r.ok()) return false;

    for (size_t i = 0; i < paletteram_.size(); ++i) {
        palette_argb_[i] = pgm_rgb555_to_argb8888(paletteram_[i]);
    }
    parse_spritelist();
    render_frame();
    return true;
}

} // namespace ddp2::hw
