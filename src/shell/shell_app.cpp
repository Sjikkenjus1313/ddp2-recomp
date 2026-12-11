#include "ddp2/shell_app.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/launcher_config.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace ddp2 {

namespace {

// Palette matching the arcade cabinet Launcher UI (ARGB8888)
constexpr uint32_t kColBg         = 0xFF0A0E17u;
constexpr uint32_t kColPanel      = 0xFF121927u;
constexpr uint32_t kColPanelAlt   = 0xFF182235u;
constexpr uint32_t kColBorder     = 0xFF2B3B58u;
constexpr uint32_t kColAccent     = 0xFFFFB300u; // Bee gold
constexpr uint32_t kColTitle      = 0xFFFFD54Fu;
constexpr uint32_t kColText       = 0xFFE6EDF7u;
constexpr uint32_t kColTextDim    = 0xFF7D8DA8u;
constexpr uint32_t kColGreen      = 0xFF3DDB6Eu;
constexpr uint32_t kColCyan       = 0xFF4FC3F7u;
constexpr uint32_t kColRed        = 0xFFFF5252u;
constexpr uint32_t kColRowSel     = 0xFF23334Eu;

constexpr int kSideW = 240;
constexpr int kSideH = 480;
constexpr int kMenuW = 600;
constexpr int kMenuH = 420;

struct AudioRing {
    std::mutex mtx;
    std::vector<int16_t> fifo;
    size_t read_pos = 0;
    bool muted = false;
    int volume_percent = 100;

    void clear() {
        std::lock_guard<std::mutex> lock(mtx);
        fifo.clear();
        read_pos = 0;
    }

    void push(const int16_t* samples, size_t count) {
        std::lock_guard<std::mutex> lock(mtx);
        if (fifo.size() - read_pos > 12000) {
            fifo.clear();
            read_pos = 0;
        }
        if (read_pos > 4096) {
            fifo.erase(fifo.begin(), fifo.begin() + static_cast<std::ptrdiff_t>(read_pos));
            read_pos = 0;
        }
        fifo.insert(fifo.end(), samples, samples + count);
    }

    void pull(int16_t* dst, size_t count) {
        std::lock_guard<std::mutex> lock(mtx);
        const size_t avail = fifo.size() - read_pos;
        const size_t n = std::min(avail, count);
        const int vol = std::clamp(volume_percent, 0, 100);
        if (!muted && vol > 0 && n > 0) {
            if (vol >= 100) {
                std::memcpy(dst, fifo.data() + read_pos, n * sizeof(int16_t));
            } else {
                const int16_t* src = fifo.data() + read_pos;
                for (size_t i = 0; i < n; ++i) {
                    dst[i] = static_cast<int16_t>((static_cast<int32_t>(src[i]) * vol) / 100);
                }
            }
        } else if (n > 0) {
            std::memset(dst, 0, n * sizeof(int16_t));
        }
        read_pos += n;
        if (n < count) {
            std::memset(dst + n, 0, (count - n) * sizeof(int16_t));
        }
    }
};

void sdl_audio_callback(void* userdata, uint8_t* stream, int len) {
    auto* ring = static_cast<AudioRing*>(userdata);
    ring->pull(reinterpret_cast<int16_t*>(stream), static_cast<size_t>(len) / sizeof(int16_t));
}

void rotate_270_ccw(const uint32_t* src_448x224, uint32_t* dst_224x448) {
    constexpr int W = hw::Igs023Video::kWidth;  // 448
    constexpr int H = hw::Igs023Video::kHeight; // 224
    for (int oy = 0; oy < W; ++oy) {
        const int sx = W - 1 - oy;
        uint32_t* row = dst_224x448 + static_cast<size_t>(oy) * H;
        for (int ox = 0; ox < H; ++ox) {
            row[ox] = src_448x224[static_cast<size_t>(ox) * W + sx];
        }
    }
}

void draw_outline_argb(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t col) {
    if (rw <= 0 || rh <= 0) return;
    fill_rect_argb(buf, w, h, x, y, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y + rh - 1, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y, 1, rh, col);
    fill_rect_argb(buf, w, h, x + rw - 1, y, 1, rh, col);
}

std::string format_commas(uint64_t val) {
    std::string raw = std::to_string(val);
    std::string out;
    out.reserve(raw.size() + raw.size() / 3);
    const size_t n = raw.size();
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && ((n - i) % 3) == 0) out.push_back(',');
        out.push_back(raw[i]);
    }
    return out;
}

void draw_hitbox_overlay(uint32_t* buf, int dw, int dh, bool tate,
                         const std::vector<hw::Igs023Video::SpriteBox>& boxes) {
    for (const auto& b : boxes) {
        if (b.w <= 0 || b.h <= 0) continue;
        if (b.w > 160 && b.h > 160) continue;

        int dx = 0, dy = 0, rw = 0, rh = 0;
        if (tate) {
            dx = b.y;
            dy = hw::Igs023Video::kWidth - (b.x + b.w);
            rw = b.h;
            rh = b.w;
        } else {
            dx = b.x;
            dy = b.y;
            rw = b.w;
            rh = b.h;
        }

        if (dx + rw <= 0 || dy + rh <= 0 || dx >= dw || dy >= dh) continue;

        const int cx = dx + rw / 2;
        const int cy = dy + rh / 2;
        if (rw <= 20 && rh <= 20) {
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFFFF3864u);
            fill_rect_argb(buf, dw, dh, cx - 1, cy - 1, 3, 3, 0xFFFFF040u);
        } else if (rw <= 72 && rh <= 72) {
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFF3DDB6Eu);
            fill_rect_argb(buf, dw, dh, cx - 3, cy, 7, 1, 0xFFFFE040u);
            fill_rect_argb(buf, dw, dh, cx, cy - 3, 1, 7, 0xFFFFE040u);
        } else {
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFF4FC3F7u);
        }
    }
}

void draw_compact_input_pill(uint32_t* buf, int dw, int dh,
                             const hw::PgmInputState& in, bool rapid_active) {
    const int bx = 4;
    const int by = dh - 24;
    if (by < 26) return;

    fill_rect_argb(buf, dw, dh, bx, by, 88, 20, 0xD00D121Cu);
    draw_outline_argb(buf, dw, dh, bx, by, 88, 20, kColBorder);

    const uint32_t col_off = 0xFF2A3448u;
    const int sx = bx + 5;
    const int sy = by + 3;
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 0, 4, 4, in.p1_up    ? kColAccent : col_off);
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 10, 4, 4, in.p1_down ? kColAccent : col_off);
    fill_rect_argb(buf, dw, dh, sx + 0, sy + 5, 4, 4, in.p1_left  ? kColAccent : col_off);
    fill_rect_argb(buf, dw, dh, sx + 10, sy + 5, 4, 4, in.p1_right ? kColAccent : col_off);
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 5, 4, 4, 0xFF475569u);

    auto draw_btn = [&](int x, const char* lbl, bool active, uint32_t on_col) {
        fill_rect_argb(buf, dw, dh, x, by + 4, 13, 12, active ? on_col : 0xFF1E293Bu);
        draw_outline_argb(buf, dw, dh, x, by + 4, 13, 12, active ? 0xFFFFFFFFu : 0xFF3B4A66u);
        draw_text_argb(buf, dw, dh, x + 4, by + 6, lbl, active ? 0xFF0A0D14u : kColTextDim, 0, 1);
    };
    draw_btn(bx + 24, "A", in.p1_b1, kColRed);
    draw_btn(bx + 40, "B", in.p1_b2, kColGreen);
    draw_btn(bx + 56, "C", in.p1_b3, kColCyan);
    draw_btn(bx + 72, "R", rapid_active, kColTitle);
}

void draw_scanlines_overlay(SDL_Renderer* renderer, const SDL_Rect& dst_rect,
                            bool tate, ScanlineMode mode) {
    if (mode == ScanlineMode::Off || dst_rect.w <= 0 || dst_rect.h <= 0) return;
    const uint8_t alpha = (mode == ScanlineMode::Arcade) ? 128u : 64u;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);

    constexpr int kHardwareLines = hw::Igs023Video::kHeight; // 224
    if (tate) {
        const double pitch = static_cast<double>(dst_rect.w) / static_cast<double>(kHardwareLines);
        if (pitch < 1.5) return;
        const int bar_w = std::max(1, static_cast<int>(pitch * 0.45));
        for (int i = 0; i < kHardwareLines; ++i) {
            const int x = dst_rect.x + static_cast<int>(i * pitch + pitch * 0.5);
            SDL_Rect r{x, dst_rect.y, bar_w, dst_rect.h};
            SDL_RenderFillRect(renderer, &r);
        }
    } else {
        const double pitch = static_cast<double>(dst_rect.h) / static_cast<double>(kHardwareLines);
        if (pitch < 1.5) return;
        const int bar_h = std::max(1, static_cast<int>(pitch * 0.45));
        for (int i = 0; i < kHardwareLines; ++i) {
            const int y = dst_rect.y + static_cast<int>(i * pitch + pitch * 0.5);
            SDL_Rect r{dst_rect.x, y, dst_rect.w, bar_h};
            SDL_RenderFillRect(renderer, &r);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

// ============================================================================
// M2 ShotTriggers-Style Left Sidebar (240x480)
// ============================================================================
void render_left_gadget_panel(uint32_t* buf, const LoadedRomSet& roms,
                              const Ddp2LiveTelemetry& tel, const Ddp2StageRecords& rec,
                              int active_slot, const StateSlotMeta& active_slot_meta,
                              PracticeSpeed spd, AutofireRate af, bool hitbox, ScanlineMode crt,
                              bool integer_scale) {
    std::fill(buf, buf + static_cast<size_t>(kSideW) * kSideH, kColBg);
    draw_outline_argb(buf, kSideW, kSideH, 0, 0, kSideW, kSideH, kColBorder);

    // Header banner
    fill_rect_argb(buf, kSideW, kSideH, 1, 1, kSideW - 2, 42, kColPanel);
    fill_rect_argb(buf, kSideW, kSideH, 1, 43, kSideW - 2, 2, kColAccent);
    draw_text_argb(buf, kSideW, kSideH, 10, 7, "DODONPACHI II", kColTitle, 0, 2);
    char sub[64];
    std::snprintf(sub, sizeof(sub), "BEE STORM  V%u %s",
                  game_version_number(roms.version), region_to_short_code(roms.region));
    draw_text_argb(buf, kSideW, kSideH, 10, 28, sub, kColCyan, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 178, 28, tel.is_native ? "NATIVE" : "SHELL",
                   tel.is_native ? kColGreen : kColAccent, 0, 1);

    // Card 1: Score & Stage Personal Best Tracker (y: 52..202)
    fill_rect_argb(buf, kSideW, kSideH, 8, 52, kSideW - 16, 148, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 52, kSideW - 16, 148, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 52, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 56, "SCORE & STAGE PB", kColAccent, 0, 1);

    if (tel.ram_calibrated && tel.in_game) {
        draw_text_argb(buf, kSideW, kSideH, 14, 74, "TOTAL SCORE", kColTextDim, 0, 1);
        const std::string sc = format_commas(tel.score);
        draw_text_argb(buf, kSideW, kSideH, 14, 85, sc.c_str(), kColTitle, 0, 2);

        draw_text_argb(buf, kSideW, kSideH, 14, 105, "ALL-TIME HI-SCORE", kColTextDim, 0, 1);
        const std::string hi = format_commas(tel.hiscore);
        draw_text_argb(buf, kSideW, kSideH, 14, 115, hi.c_str(), kColGreen, 0, 1);

        const size_t sidx = static_cast<size_t>(std::clamp(tel.stage, 1, 7) - 1);
        const uint64_t pb = rec.stage_best_score[sidx];
        char st_lbl[48];
        std::snprintf(st_lbl, sizeof(st_lbl), "STAGE %d  NOW / BEST", tel.stage);
        draw_text_argb(buf, kSideW, kSideH, 14, 130, st_lbl, kColCyan, 0, 1);
        const std::string sline = format_commas(rec.current_stage_score) + " / " + format_commas(pb);
        draw_text_argb(buf, kSideW, kSideH, 14, 141, sline.c_str(), kColText, 0, 1);

        // Delta vs Stage PB
        if (pb > 0) {
            const bool ahead = (rec.current_stage_score >= pb);
            const uint64_t diff = ahead ? (rec.current_stage_score - pb) : (pb - rec.current_stage_score);
            const std::string dstr = (ahead ? "NEW PB! +" : "TO PB -") + format_commas(diff);
            draw_text_argb(buf, kSideW, kSideH, 14, 154, dstr.c_str(), ahead ? kColGreen : kColAccent, 0, 1);
        }

        // TLB 400,000,000 Unlock Meter (Stage 7 Hibachi!)
        draw_text_argb(buf, kSideW, kSideH, 14, 170, "STAGE 7 TLB (400M)", kColTextDim, 0, 1);
        const int bar_w = kSideW - 30;
        const int fill_w = static_cast<int>(std::min<uint64_t>(tel.score, 400000000ull) *
                                            static_cast<uint64_t>(bar_w) / 400000000ull);
        fill_rect_argb(buf, kSideW, kSideH, 14, 182, bar_w, 10, 0xFF1A2233u);
        fill_rect_argb(buf, kSideW, kSideH, 14, 182, fill_w, 10, (tel.score >= 400000000ull) ? kColGreen : kColAccent);
        draw_outline_argb(buf, kSideW, kSideH, 14, 182, bar_w, 10, kColBorder);
    } else if (tel.ram_calibrated) {
        draw_text_argb(buf, kSideW, kSideH, 14, 76, "ALL-TIME HI-SCORE", kColTextDim, 0, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_text_argb(buf, kSideW, kSideH, 14, 88, hi.c_str(), kColGreen, 0, 2);

        draw_text_argb(buf, kSideW, kSideH, 14, 114, "LIVE TELEMETRY: ARMED", kColCyan, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 128, "TITLE / ATTRACT STANDBY", kColText, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 144, "Insert Coin & Press Start", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 158, "to begin Stage PB & Score", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 172, "live tracking!", kColTextDim, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 76, "ALL-TIME HI-SCORE", kColTextDim, 0, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_text_argb(buf, kSideW, kSideH, 14, 88, hi.c_str(), kColGreen, 0, 1);

        draw_text_argb(buf, kSideW, kSideH, 14, 108, "LIVE RAM TELEMETRY:", kColAccent, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 120, "READY FOR RAM MAP", kColText, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 134, "Save 2 states & run:", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 146, "--diff-states A B", kColCyan, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 160, "or drop ddp2_rammap.ini", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 172, "into your ROM folder!", kColTextDim, 0, 1);
    }

    // Card 2: Ship Power Level (4-Level System) & Armament (y: 208..330)
    fill_rect_argb(buf, kSideW, kSideH, 8, 208, kSideW - 16, 122, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 208, kSideW - 16, 122, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 208, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 212, "SHOT POWER (4 LEVELS)", kColAccent, 0, 1);

    const bool live_ship = tel.ram_calibrated && tel.in_game;
    const int plv = live_ship ? tel.power_level : 1;
    const int pneed = 4 - plv;
    for (int i = 0; i < 4; ++i) {
        const int bx = 14 + i * 54;
        const bool lit = live_ship && (i < plv);
        const uint32_t col = (i == 3) ? kColRed : ((i == 2) ? kColAccent : kColGreen);
        fill_rect_argb(buf, kSideW, kSideH, bx, 232, 48, 20, lit ? col : 0xFF1A2233u);
        draw_outline_argb(buf, kSideW, kSideH, bx, 232, 48, 20, lit ? 0xFFFFFFFFu : kColBorder);
        const char* plbl = (i == 3) ? "MAX" : (i == 2 ? "LV3" : (i == 1 ? "LV2" : "LV1"));
        draw_text_argb(buf, kSideW, kSideH, bx + 14, 238, plbl, lit ? 0xFF0A0E17u : kColTextDim, 0, 1);
    }
    if (live_ship) {
        char ptxt[48];
        if (pneed <= 0) {
            std::snprintf(ptxt, sizeof(ptxt), "MAX POWER REACHED (LV 4/4)");
        } else {
            std::snprintf(ptxt, sizeof(ptxt), "LV %d/4  (+%d P-UP TO MAX)", plv, pneed);
        }
        draw_text_argb(buf, kSideW, kSideH, 14, 258, ptxt, (pneed <= 0) ? kColRed : kColTitle, 0, 1);

        // Bomb Stock (0..5) + Lives
        draw_text_argb(buf, kSideW, kSideH, 14, 276, "BOMBS:", kColTextDim, 0, 1);
        for (int b = 0; b < 5; ++b) {
            fill_rect_argb(buf, kSideW, kSideH, 58 + b * 22, 275, 18, 10, (b < tel.bombs) ? kColCyan : 0xFF1A2233u);
            draw_outline_argb(buf, kSideW, kSideH, 58 + b * 22, 275, 18, 10, kColBorder);
        }
        char ltxt[48];
        std::snprintf(ltxt, sizeof(ltxt), "LIVES: %d    CHAIN: %d HIT", tel.lives, tel.chain_hits);
        draw_text_argb(buf, kSideW, kSideH, 14, 294, ltxt, kColText, 0, 1);

        // Energy / Bomb Charge bar
        draw_text_argb(buf, kSideW, kSideH, 14, 310, "ENRG:", kColTextDim, 0, 1);
        fill_rect_argb(buf, kSideW, kSideH, 50, 310, 168, 9, 0xFF1A2233u);
        fill_rect_argb(buf, kSideW, kSideH, 50, 310, (168 * tel.energy_pct) / 100, 9,
                       (tel.energy_pct >= 100) ? kColAccent : kColGreen);
        draw_outline_argb(buf, kSideW, kSideH, 50, 310, 168, 9, kColBorder);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 260, "DDP2 POWER: 4 LEVELS", kColText, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 274, "Start LV1 -> +3 'P' = MAX", kColCyan, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 290, "Max Bombs: 5 (Bomb Type)", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 304, "Grazing refills Energy!", kColTextDim, 0, 1);
    }

    // Card 3: Active Savestate Slot & QoL Controls (y: 338..472)
    fill_rect_argb(buf, kSideW, kSideH, 8, 338, kSideW - 16, 134, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 338, kSideW - 16, 134, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 338, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 342, "SAVESTATE & PRACTICE", kColAccent, 0, 1);

    char slot_hdr[48];
    std::snprintf(slot_hdr, sizeof(slot_hdr), "ACTIVE SLOT: %d", active_slot);
    fill_rect_argb(buf, kSideW, kSideH, 14, 360, kSideW - 28, 34, kColRowSel);
    draw_outline_argb(buf, kSideW, kSideH, 14, 360, kSideW - 28, 34, kColAccent);
    draw_text_argb(buf, kSideW, kSideH, 20, 366, slot_hdr, kColTitle, 0, 1);
    if (active_slot_meta.exists) {
        draw_text_argb(buf, kSideW, kSideH, 148, 366, "[SAVED]", kColGreen, 0, 1);
        char sdet[48];
        std::snprintf(sdet, sizeof(sdet), "F:%llu  %s",
                      static_cast<unsigned long long>(active_slot_meta.frame_count),
                      active_slot_meta.timestamp_str.c_str());
        draw_text_argb(buf, kSideW, kSideH, 20, 380, sdet, kColCyan, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 148, 366, "[EMPTY]", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 20, 380, "Press F1/L3 or ESC Menu", kColTextDim, 0, 1);
    }

    char q1[64], q2[64];
    std::snprintf(q1, sizeof(q1), "SPEED: %-4s   AUTO: %-4s",
                  practice_speed_short(spd), autofire_rate_short(af));
    std::snprintf(q2, sizeof(q2), "HB:%-3s  CRT:%-3s  INT:%-3s",
                  hitbox ? "ON" : "OFF",
                  (crt == ScanlineMode::Off) ? "OFF" : (crt == ScanlineMode::Subtle ? "25%" : "50%"),
                  integer_scale ? "ON" : "FIT");
    draw_text_argb(buf, kSideW, kSideH, 14, 404, q1, kColText, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 418, q2, kColCyan, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 438, "ESC/P: Pause & Slot Menu", kColTitle, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 452, "F1/L3 Save  F9/R3 Load", kColTextDim, 0, 1);
}

// ============================================================================
// M2 ShotTriggers-Style Right Sidebar (240x480)
// ============================================================================
void render_right_gadget_panel(uint32_t* buf, const Ddp2LiveTelemetry& tel,
                               const Ddp2StageRecords& rec, const hw::PgmInputState& in,
                               bool rapid_active, int volume_percent, bool muted) {
    std::fill(buf, buf + static_cast<size_t>(kSideW) * kSideH, kColBg);
    draw_outline_argb(buf, kSideW, kSideH, 0, 0, kSideW, kSideH, kColBorder);

    // Card 1: Boss / Midboss Vitality Meter (y: 8..116)
    fill_rect_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 108, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 108, tel.boss_active ? kColRed : kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 16, kColPanelAlt);
    const char* boss_hdr = tel.boss_active
        ? (tel.boss_is_stage_boss ? "STAGE BOSS VITALITY" : "MIDBOSS VITALITY")
        : "BOSS / MIDBOSS VITALITY";
    draw_text_argb(buf, kSideW, kSideH, 14, 12, boss_hdr,
                   tel.boss_active ? kColRed : kColAccent, 0, 1);

    // 20-segment high-visibility boss HP bar
    constexpr int kSegs = 20;
    const int lit_segs = tel.boss_active ? ((tel.boss_hp_pct * kSegs + 99) / 100) : 0;
    for (int i = 0; i < kSegs; ++i) {
        const int sx = 14 + i * 10;
        const bool lit = (i < lit_segs);
        const uint32_t col = (tel.boss_hp_pct <= 25) ? kColRed
                           : (tel.boss_hp_pct <= 60) ? kColAccent : kColGreen;
        fill_rect_argb(buf, kSideW, kSideH, sx, 34, 8, 28, lit ? col : 0xFF1A2233u);
    }
    draw_outline_argb(buf, kSideW, kSideH, 12, 32, 204, 32, kColBorder);

    if (tel.boss_active) {
        char btxt[64];
        std::snprintf(btxt, sizeof(btxt), "VITALITY: %3d%% (%d/%d)",
                      tel.boss_hp_pct, tel.boss_hp, tel.boss_max_hp);
        draw_text_argb(buf, kSideW, kSideH, 14, 72, btxt,
                       (tel.boss_hp_pct <= 25) ? kColRed : kColTitle, 0, 1);
        char stxt[64];
        if (tel.boss_hp_pct <= 20) {
            std::snprintf(stxt, sizeof(stxt), "WARNING: ALMOST DESTROYED!");
        } else if (tel.boss_parts_alive > 0) {
            std::snprintf(stxt, sizeof(stxt), "CORE LOCKED  (PARTS: %d)", tel.boss_parts_alive);
        } else {
            std::snprintf(stxt, sizeof(stxt), "ENGAGING TARGET...");
        }
        draw_text_argb(buf, kSideW, kSideH, 14, 88, stxt,
                       (tel.boss_hp_pct <= 20) ? kColRed : kColGreen, 0, 1);
    } else if (tel.ram_calibrated) {
        draw_text_argb(buf, kSideW, kSideH, 14, 74, "STANDBY - NO BOSS ACTIVE", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 90, "Auto-locks on Mid/End Boss", kColCyan, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 72, "BOSS HP METER STANDBY", kColTitle, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 88, "Awaiting v102 RAM offset", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 100, "(ddp2_rammap.ini)", kColCyan, 0, 1);
    }

    // Card 2: 7-Stage Progress & Per-Stage Personal Bests (y: 124..312)
    fill_rect_argb(buf, kSideW, kSideH, 8, 124, kSideW - 16, 188, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 124, kSideW - 16, 188, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 124, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 128, "STAGE LADDER & BESTS", kColAccent, 0, 1);

    for (int st = 1; st <= 7; ++st) {
        const int ry = 144 + (st - 1) * 23;
        const bool active = tel.ram_calibrated && tel.in_game && (st == tel.stage);
        if (active) {
            fill_rect_argb(buf, kSideW, kSideH, 12, ry, kSideW - 24, 20, kColRowSel);
            draw_outline_argb(buf, kSideW, kSideH, 12, ry, kSideW - 24, 20, kColAccent);
        } else if ((st & 1) == 0) {
            fill_rect_argb(buf, kSideW, kSideH, 12, ry, kSideW - 24, 20, kColPanelAlt);
        }
        char slbl[48];
        std::snprintf(slbl, sizeof(slbl), "%sS%d %.12s", active ? ">" : " ", st, ddp2_stage_name(st));
        draw_text_argb(buf, kSideW, kSideH, 14, ry + 6, slbl, active ? kColTitle : kColText, 0, 1);

        const uint64_t pb = rec.stage_best_score[static_cast<size_t>(st - 1)];
        char pbl[24];
        if (pb > 0) {
            if (pb >= 10000000ull) {
                std::snprintf(pbl, sizeof(pbl), "%llu.%lluM",
                              static_cast<unsigned long long>(pb / 1000000ull),
                              static_cast<unsigned long long>((pb / 100000ull) % 10ull));
            } else if (pb >= 1000000ull) {
                std::snprintf(pbl, sizeof(pbl), "%llu.%02lluM",
                              static_cast<unsigned long long>(pb / 1000000ull),
                              static_cast<unsigned long long>((pb / 10000ull) % 100ull));
            } else if (pb >= 1000ull) {
                std::snprintf(pbl, sizeof(pbl), "%lluK", static_cast<unsigned long long>(pb / 1000ull));
            } else {
                std::snprintf(pbl, sizeof(pbl), "%llu", static_cast<unsigned long long>(pb));
            }
        } else {
            std::snprintf(pbl, sizeof(pbl), "---");
        }
        draw_text_argb(buf, kSideW, kSideH, 180, ry + 6, pbl, pb > 0 ? kColGreen : kColTextDim, 0, 1);
    }

    // Card 3: M2 Live Arcade Input & ICS2115 Audio Monitor (y: 320..472)
    fill_rect_argb(buf, kSideW, kSideH, 8, 320, kSideW - 16, 152, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 320, kSideW - 16, 152, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 320, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 324, "M2 INPUT & AUDIO MONITOR", kColAccent, 0, 1);

    // 8-Way Arcade Stick Gate (left side of card)
    const int gx = 20, gy = 346;
    fill_rect_argb(buf, kSideW, kSideH, gx, gy, 54, 54, 0xFF0E1420u);
    draw_outline_argb(buf, kSideW, kSideH, gx, gy, 54, 54, kColBorder);
    const uint32_t d_off = 0xFF232E42u;
    fill_rect_argb(buf, kSideW, kSideH, gx + 20, gy + 4,  14, 14, in.p1_up    ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 20, gy + 36, 14, 14, in.p1_down  ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 4,  gy + 20, 14, 14, in.p1_left  ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 36, gy + 20, 14, 14, in.p1_right ? kColAccent : d_off);
    // Ball-top shifted in live input direction
    const int dx = (in.p1_right ? 8 : 0) - (in.p1_left ? 8 : 0);
    const int dy = (in.p1_down  ? 8 : 0) - (in.p1_up   ? 8 : 0);
    fill_rect_argb(buf, kSideW, kSideH, gx + 21 + dx, gy + 21 + dy, 12, 12, kColRed);
    draw_outline_argb(buf, kSideW, kSideH, gx + 21 + dx, gy + 21 + dy, 12, 12, 0xFFFFFFFFu);

    // 4 Arcade Buttons (right side of card)
    auto draw_big_btn = [&](int bx, int by, const char* lbl, bool active, uint32_t col) {
        fill_rect_argb(buf, kSideW, kSideH, bx, by, 58, 22, active ? col : 0xFF1A2233u);
        draw_outline_argb(buf, kSideW, kSideH, bx, by, 58, 22, active ? 0xFFFFFFFFu : kColBorder);
        draw_text_argb(buf, kSideW, kSideH, bx + 6, by + 7, lbl, active ? 0xFF0A0E17u : kColTextDim, 0, 1);
    };
    draw_big_btn(88,  346, "A: SHOT", in.p1_b1, kColRed);
    draw_big_btn(156, 346, "B: BOMB", in.p1_b2, kColGreen);
    draw_big_btn(88,  376, "C: ENRG", in.p1_b3, kColCyan);
    draw_big_btn(156, 376, "R: AUTO", rapid_active, kColTitle);

    // ICS2115 32-Voice Polyphony Bar + FPS/Volume
    char vtxt[48];
    std::snprintf(vtxt, sizeof(vtxt), "ICS2115 VOICES: %2d/32", tel.active_voices);
    draw_text_argb(buf, kSideW, kSideH, 14, 412, vtxt, kColCyan, 0, 1);
    fill_rect_argb(buf, kSideW, kSideH, 14, 424, 212, 10, 0xFF1A2233u);
    const int vw = (212 * std::clamp(tel.active_voices, 0, 32)) / 32;
    fill_rect_argb(buf, kSideW, kSideH, 14, 424, vw, 10, (tel.active_voices > 24) ? kColAccent : kColGreen);
    draw_outline_argb(buf, kSideW, kSideH, 14, 424, 212, 10, kColBorder);

    char ftxt[64];
    std::snprintf(ftxt, sizeof(ftxt), "FPS:%4.1f  SPR:%3d  VOL:%s",
                  tel.fps, tel.sprite_count,
                  muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
    draw_text_argb(buf, kSideW, kSideH, 14, 444, ftxt, kColText, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 456, "Alt+Enter: Fullscreen", kColTextDim, 0, 1);
}

// ============================================================================
// In-Game Pause & Savestate Browser Modal (600x420)
// ============================================================================
constexpr int kPauseActionCount = 15;
constexpr int kOpActionCount    = 10;

void render_pause_menu(uint32_t* buf, int active_pane, int action_idx, int active_slot,
                       const std::array<StateSlotMeta, 10>& slots,
                       bool fullscreen, int display_zoom_percent, bool arcade_aspect,
                       bool side_gadgets, PracticeSpeed spd,
                       AutofireRate af, bool hitbox, ScanlineMode crt,
                       int volume_percent, bool muted) {
    std::fill(buf, buf + static_cast<size_t>(kMenuW) * kMenuH, kColBg);
    draw_outline_argb(buf, kMenuW, kMenuH, 0, 0, kMenuW, kMenuH, kColAccent);
    draw_outline_argb(buf, kMenuW, kMenuH, 1, 1, kMenuW - 2, kMenuH - 2, kColAccent);

    // Header
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 2, kMenuW - 4, 38, kColPanel);
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 40, kMenuW - 4, 2, kColAccent);
    draw_text_argb(buf, kMenuW, kMenuH, 16, 10, "PAUSED - SAVESTATES & SETTINGS", kColTitle, 0, 2);

    char sbadge[32];
    std::snprintf(sbadge, sizeof(sbadge), "ACTIVE: SLOT %d", active_slot);
    draw_text_argb(buf, kMenuW, kMenuH, 468, 16, sbadge, kColGreen, 0, 1);

    // Left Column: Actions & Live Settings (x: 14..286, y: 60..378)
    draw_text_argb(buf, kMenuW, kMenuH, 16, 48, "GAME & DISPLAY MENU",
                   active_pane == 0 ? kColAccent : kColTextDim, 0, 1);
    fill_rect_argb(buf, kMenuW, kMenuH, 14, 60, 272, 318, kColPanel);
    draw_outline_argb(buf, kMenuW, kMenuH, 14, 60, 272, 318,
                      active_pane == 0 ? kColAccent : kColBorder);

    char labels[kPauseActionCount][48];
    std::snprintf(labels[0],  48, "RESUME GAME");
    std::snprintf(labels[1],  48, "SAVE TO SLOT %d", active_slot);
    std::snprintf(labels[2],  48, "LOAD FROM SLOT %d", active_slot);
    std::snprintf(labels[3],  48, "DISPLAY: %s", fullscreen ? "FULLSCREEN" : "WINDOWED");
    std::snprintf(labels[4],  48, "SCREEN SIZE: %d%%", display_zoom_percent);
    std::snprintf(labels[5],  48, "ASPECT: %s", arcade_aspect ? "3:4 ARCADE CRT" : "1:2 RAW PIXEL");
    std::snprintf(labels[6],  48, "M2 GADGETS: %s", side_gadgets ? "ON" : "OFF");
    std::snprintf(labels[7],  48, "SLOW-MO: %s", practice_speed_short(spd));
    std::snprintf(labels[8],  48, "AUTOFIRE: %s", autofire_rate_short(af));
    std::snprintf(labels[9],  48, "HITBOX OVERLAY: %s", hitbox ? "ON" : "OFF");
    std::snprintf(labels[10], 48, "CRT SCANLINES: %s", scanline_mode_name(crt));
    std::snprintf(labels[11], 48, "VOLUME: %s", muted ? "MUTED" : (std::to_string(volume_percent) + "%").c_str());
    std::snprintf(labels[12], 48, "OPERATOR MENU (F2)");
    std::snprintf(labels[13], 48, "SOFT RESET MACHINE");
    std::snprintf(labels[14], 48, "RETURN TO LAUNCHER");

    for (int i = 0; i < kPauseActionCount; ++i) {
        const int ry = 65 + i * 20;
        const bool sel = (active_pane == 0 && i == action_idx);
        if (sel) {
            fill_rect_argb(buf, kMenuW, kMenuH, 18, ry, 264, 18, kColRowSel);
            draw_outline_argb(buf, kMenuW, kMenuH, 18, ry, 264, 18, kColAccent);
        }
        uint32_t col = sel ? kColTitle : kColText;
        if (i == 0) col = kColGreen;
        if (i == 4) col = sel ? kColTitle : kColGreen;
        if (i == 12) col = sel ? kColTitle : kColCyan;
        if (i == 14) col = sel ? kColRed : 0xFFFF8A80u;
        draw_text_argb(buf, kMenuW, kMenuH, 26, ry + 5, labels[i], col, 0, 1);
    }

    // Right Column: 10-Slot Visual Savestate Browser (x: 298..586, y: 60..378)
    draw_text_argb(buf, kMenuW, kMenuH, 300, 48, "SAVESTATE SLOTS (0 - 9)",
                   active_pane == 1 ? kColAccent : kColTextDim, 0, 1);
    fill_rect_argb(buf, kMenuW, kMenuH, 298, 60, 288, 318, kColPanel);
    draw_outline_argb(buf, kMenuW, kMenuH, 298, 60, 288, 318,
                      active_pane == 1 ? kColAccent : kColBorder);

    for (int s = 0; s < 10; ++s) {
        const int ry = 66 + s * 27;
        const bool sel = (s == active_slot);
        if (sel) {
            fill_rect_argb(buf, kMenuW, kMenuH, 302, ry, 280, 24, kColRowSel);
            draw_outline_argb(buf, kMenuW, kMenuH, 302, ry, 280, 24,
                              active_pane == 1 ? kColAccent : kColCyan);
        } else if ((s & 1) == 1) {
            fill_rect_argb(buf, kMenuW, kMenuH, 302, ry, 280, 24, kColPanelAlt);
        }

        char sname[32];
        std::snprintf(sname, sizeof(sname), "%sSLOT %d", sel ? ">" : " ", s);
        draw_text_argb(buf, kMenuW, kMenuH, 308, ry + 8, sname, sel ? kColTitle : kColText, 0, 1);

        if (slots[static_cast<size_t>(s)].exists) {
            draw_text_argb(buf, kMenuW, kMenuH, 366, ry + 8, "SAVED", kColGreen, 0, 1);
            char meta[48];
            std::snprintf(meta, sizeof(meta), "F:%-6llu %s",
                          static_cast<unsigned long long>(slots[static_cast<size_t>(s)].frame_count),
                          slots[static_cast<size_t>(s)].timestamp_str.c_str());
            draw_text_argb(buf, kMenuW, kMenuH, 414, ry + 8, meta, kColCyan, 0, 1);
        } else {
            draw_text_argb(buf, kMenuW, kMenuH, 366, ry + 8, "EMPTY", kColTextDim, 0, 1);
        }
    }

    // Quick Save / Quick Load clickable buttons at bottom of slot column
    fill_rect_argb(buf, kMenuW, kMenuH, 306, 342, 130, 28, 0xFF1F6F43u);
    draw_outline_argb(buf, kMenuW, kMenuH, 306, 342, 130, 28, kColGreen);
    draw_text_argb(buf, kMenuW, kMenuH, 326, 352, "SAVE (S / F1)", 0xFFFFFFFFu, 0, 1);

    const bool has_slot = slots[static_cast<size_t>(active_slot)].exists;
    fill_rect_argb(buf, kMenuW, kMenuH, 448, 342, 130, 28, has_slot ? 0xFF1B4F72u : kColPanelAlt);
    draw_outline_argb(buf, kMenuW, kMenuH, 448, 342, 130, 28, has_slot ? kColCyan : kColBorder);
    draw_text_argb(buf, kMenuW, kMenuH, 468, 352, "LOAD (L / F9)", has_slot ? 0xFFFFFFFFu : kColTextDim, 0, 1);

    // Footer hints
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 388, kMenuW - 4, 30, kColPanel);
    draw_text_argb(buf, kMenuW, kMenuH, 14, 398,
                   "STICK/DPAD: Move  L/R: Adjust (LB/RB: +/-5% Zoom / Pane)  A: OK  B/ESC: Resume",
                   kColTextDim, 0, 1);
}

// ============================================================================
// Standalone Arcade Operator Menu Popup (600x420) - Triggered via F2 / Pause
// ============================================================================
void render_operator_menu(uint32_t* buf, int sel_idx, const LoadedRomSet& roms,
                          const hw::PgmInputState& inputs, int nv_snap_count,
                          const std::string& last_nv_snap) {
    std::fill(buf, buf + static_cast<size_t>(kMenuW) * kMenuH, kColBg);
    draw_outline_argb(buf, kMenuW, kMenuH, 0, 0, kMenuW, kMenuH, kColCyan);
    draw_outline_argb(buf, kMenuW, kMenuH, 1, 1, kMenuW - 2, kMenuH - 2, kColCyan);

    // Header
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 2, kMenuW - 4, 38, kColPanel);
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 40, kMenuW - 4, 2, kColCyan);
    draw_text_argb(buf, kMenuW, kMenuH, 16, 10, "ARCADE OPERATOR MENU", kColTitle, 0, 2);

    char rbadge[48];
    std::snprintf(rbadge, sizeof(rbadge), "PGM %s  V%u %s",
                  roms.set_name.c_str(), game_version_number(roms.version),
                  region_to_short_code(roms.region));
    draw_text_argb(buf, kMenuW, kMenuH, 420, 16, rbadge, kColCyan, 0, 1);

    // Left Panel: DIP Switches + NVRAM Settings + Operator Tools (x: 14..364, y: 60..378)
    draw_text_argb(buf, kMenuW, kMenuH, 16, 48, "HARDWARE DIP SWITCHES & GAME SETUP", kColAccent, 0, 1);
    fill_rect_argb(buf, kMenuW, kMenuH, 14, 60, 350, 318, kColPanel);
    draw_outline_argb(buf, kMenuW, kMenuH, 14, 60, 350, 318, kColBorder);

    struct OpRow {
        const char* name;
        const char* val;
        uint32_t    val_col;
        bool        is_action;
    };
    const OpRow rows[kOpActionCount] = {
        { "FREE PLAY (DIP 4)",    inputs.dip_freeplay  ? "ON  (FREE PLAY)" : "OFF (COIN MODE)", inputs.dip_freeplay  ? kColGreen : kColAccent, false },
        { "BGM / MUSIC (DIP 2)",  inputs.dip_music_off ? "OFF (MUTED)"     : "ON  (ENABLED)",   inputs.dip_music_off ? kColRed   : kColGreen,  false },
        { "VOICE / SFX (DIP 3)",  inputs.dip_voice_off ? "OFF (MUTED)"     : "ON  (ENABLED)",   inputs.dip_voice_off ? kColRed   : kColGreen,  false },
        { "STOP / FREEZE (DIP 5)",inputs.dip_stop      ? "ON  (FROZEN)"    : "OFF (NORMAL)",    inputs.dip_stop      ? kColRed   : kColTextDim,false },
        { "DIFFICULTY (NVRAM)",   "VIA ROM TEST / .nv",                                         kColTextDim, false },
        { "STARTING LIVES (NVRAM)","VIA ROM TEST / .nv",                                        kColTextDim, false },
        { "EXTEND / 1UP (NVRAM)", "VIA ROM TEST / .nv",                                         kColTextDim, false },
        { "OPEN RAW PGM TEST MENU (DIFFICULTY / LIVES / EXTEND)", "",                           kColCyan,    true  },
        { "SAVE NVRAM SNAPSHOT (.nv FOR CALIBRATION)",            "",                           kColAccent,  true  },
        { "CLOSE OPERATOR MENU",                                  "",                           kColGreen,   true  },
    };

    for (int i = 0; i < kOpActionCount; ++i) {
        const int ry = 68 + i * 30;
        const bool sel = (i == sel_idx);
        if (sel) {
            fill_rect_argb(buf, kMenuW, kMenuH, 20, ry, 338, 25, kColRowSel);
            draw_outline_argb(buf, kMenuW, kMenuH, 20, ry, 338, 25, kColAccent);
        } else if ((i & 1) == 1) {
            fill_rect_argb(buf, kMenuW, kMenuH, 20, ry, 338, 25, kColPanelAlt);
        }
        if (rows[i].is_action) {
            draw_text_argb(buf, kMenuW, kMenuH, 28, ry + 8, rows[i].name,
                           sel ? kColTitle : rows[i].val_col, 0, 1);
        } else {
            draw_text_argb(buf, kMenuW, kMenuH, 28, ry + 8, rows[i].name,
                           sel ? kColTitle : kColText, 0, 1);
            draw_text_argb(buf, kMenuW, kMenuH, 206, ry + 8, rows[i].val,
                           rows[i].val_col, 0, 1);
        }
    }

    // Right Panel: Live Hardware DIP Status & NVRAM Calibration Guide (x: 374..586, y: 60..378)
    draw_text_argb(buf, kMenuW, kMenuH, 376, 48, "PGM HARDWARE & NVRAM INFO", kColCyan, 0, 1);
    fill_rect_argb(buf, kMenuW, kMenuH, 374, 60, 212, 318, kColPanel);
    draw_outline_argb(buf, kMenuW, kMenuH, 374, 60, 212, 318, kColBorder);

    uint16_t dsw = 0xFFFFu;
    if (inputs.dip_service)   dsw &= ~0x0001u;
    if (inputs.dip_music_off) dsw &= ~0x0002u;
    if (inputs.dip_voice_off) dsw &= ~0x0004u;
    if (inputs.dip_freeplay)  dsw &= ~0x0008u;
    if (inputs.dip_stop)      dsw &= ~0x0010u;

    char dsw_str[48];
    std::snprintf(dsw_str, sizeof(dsw_str), "PORT 0xC08006: 0x%04X", dsw);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 72, "LIVE PGM DIP SWITCHES", kColAccent, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 86, dsw_str, kColGreen, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 102, "Changes take effect on", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 114, "hardware immediately &", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 126, "save to ddp2_config.ini.", kColTextDim, 0, 1);

    fill_rect_argb(buf, kMenuW, kMenuH, 384, 146, 192, 1, kColBorder);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 156, "DIFFICULTY / LIVES / 1UP", kColCyan, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 172, "Stored in PGM battery RAM", kColText, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 184, "(ddp2.nv) with checksum.", kColText, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 202, "To enable direct sliders:", kColAccent, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 216, "1. Save NVRAM Snapshot 0", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 228, "2. Open Raw Test Menu &", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 240, "   change Diff/Lives/1UP", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 252, "3. Save NVRAM Snapshot 1", kColTextDim, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 266, "All changes in Raw Test", kColGreen, 0, 1);
    draw_text_argb(buf, kMenuW, kMenuH, 384, 278, "Menu auto-save to .nv!", kColGreen, 0, 1);

    if (nv_snap_count > 0 && !last_nv_snap.empty()) {
        fill_rect_argb(buf, kMenuW, kMenuH, 384, 300, 192, 1, kColBorder);
        char sinfo[48];
        std::snprintf(sinfo, sizeof(sinfo), "SNAPSHOTS SAVED: %d", nv_snap_count);
        draw_text_argb(buf, kMenuW, kMenuH, 384, 310, sinfo, kColGreen, 0, 1);
        draw_text_argb(buf, kMenuW, kMenuH, 384, 326, last_nv_snap.c_str(), kColCyan, 0, 1);
    }

    // Footer hints
    fill_rect_argb(buf, kMenuW, kMenuH, 2, 388, kMenuW - 4, 30, kColPanel);
    draw_text_argb(buf, kMenuW, kMenuH, 16, 398,
                   "STICK/DPAD: Move   LEFT/RIGHT/A/ENTER: Toggle/Run   ESC/B/F2: Close",
                   kColTextDim, 0, 1);
}

struct MenuNavRepeater {
    int      prev_dx = 0;
    int      prev_dy = 0;
    uint32_t next_repeat_ms = 0;

    void reset() {
        prev_dx = 0;
        prev_dy = 0;
        next_repeat_ms = 0;
    }

    /// Poll GameController D-Pad + Left Stick OR raw USB Joystick Hat + Axes.
    /// Outputs edge-triggered + hold-to-repeat (-1/0/+1) direction pulses.
    void poll(SDL_GameController* controller, SDL_Joystick* joystick,
              uint32_t repeat_interval_ms, int& out_dx, int& out_dy) {
        out_dx = 0;
        out_dy = 0;
        int dx = 0, dy = 0;
        constexpr int16_t kMenuDeadzone = 14000;

        if (controller) {
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  dx = -1;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) dx = +1;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP))    dy = -1;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  dy = +1;
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            if (lx < -kMenuDeadzone) dx = -1;
            else if (lx > kMenuDeadzone) dx = +1;
            if (ly < -kMenuDeadzone) dy = -1;
            else if (ly > kMenuDeadzone) dy = +1;
        } else if (joystick) {
            if (SDL_JoystickNumHats(joystick) > 0) {
                const uint8_t hat = SDL_JoystickGetHat(joystick, 0);
                if (hat & SDL_HAT_LEFT)  dx = -1;
                if (hat & SDL_HAT_RIGHT) dx = +1;
                if (hat & SDL_HAT_UP)    dy = -1;
                if (hat & SDL_HAT_DOWN)  dy = +1;
            }
            if (SDL_JoystickNumAxes(joystick) >= 2) {
                const int16_t ax = SDL_JoystickGetAxis(joystick, 0);
                const int16_t ay = SDL_JoystickGetAxis(joystick, 1);
                if (ax < -kMenuDeadzone) dx = -1;
                else if (ax > kMenuDeadzone) dx = +1;
                if (ay < -kMenuDeadzone) dy = -1;
                else if (ay > kMenuDeadzone) dy = +1;
            }
        }

        const uint32_t now = SDL_GetTicks();
        if (dx == 0 && dy == 0) {
            prev_dx = 0;
            prev_dy = 0;
            next_repeat_ms = 0;
            return;
        }
        if (dx != prev_dx || dy != prev_dy) {
            out_dx = dx;
            out_dy = dy;
            prev_dx = dx;
            prev_dy = dy;
            next_repeat_ms = now + 260u;
        } else if (now >= next_repeat_ms) {
            out_dx = dx;
            out_dy = dy;
            next_repeat_ms = now + repeat_interval_ms;
        }
    }
};

struct PadState {
    SDL_GameController* controller = nullptr;
    SDL_Joystick* joystick = nullptr;
    SDL_JoystickID instance_id = -1;

    void close() {
        if (controller) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
        } else if (joystick) {
            SDL_JoystickClose(joystick);
        }
        joystick = nullptr;
        instance_id = -1;
    }

    void try_open_index(int device_index) {
        if (controller || joystick) return;
        if (SDL_IsGameController(device_index)) {
            controller = SDL_GameControllerOpen(device_index);
            if (controller) {
                joystick = SDL_GameControllerGetJoystick(controller);
                instance_id = SDL_JoystickInstanceID(joystick);
                std::printf("[Input] GameController connected: %s\n", SDL_GameControllerName(controller));
                std::fflush(stdout);
            }
        } else {
            joystick = SDL_JoystickOpen(device_index);
            if (joystick) {
                instance_id = SDL_JoystickInstanceID(joystick);
                std::printf("[Input] Joystick connected: %s (%d axes, %d buttons, %d hats)\n",
                            SDL_JoystickName(joystick),
                            SDL_JoystickNumAxes(joystick),
                            SDL_JoystickNumButtons(joystick),
                            SDL_JoystickNumHats(joystick));
                std::fflush(stdout);
            }
        }
    }

    void scan_all() {
        const int count = SDL_NumJoysticks();
        for (int i = 0; i < count; ++i) {
            try_open_index(i);
            if (controller || joystick) break;
        }
    }

    void merge_into(hw::PgmInputState& in, bool& rapid_fire_held) const {
        constexpr int16_t kDeadzone = 8000;
        if (controller) {
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            const int16_t rt = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -kDeadzone) in.p1_up    = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  kDeadzone) in.p1_down  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -kDeadzone) in.p1_left  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  kDeadzone) in.p1_right = true;

            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A))             in.p1_b1 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_X) || rt > 10000) rapid_fire_held = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_B))             in.p1_b2 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_Y) ||
                SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) in.p1_b3 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER))  in.p1_b4 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_START))         in.p1_start = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_BACK))          in.coin1    = true;
        } else if (joystick) {
            if (SDL_JoystickNumHats(joystick) > 0) {
                const uint8_t hat = SDL_JoystickGetHat(joystick, 0);
                if (hat & SDL_HAT_UP)    in.p1_up    = true;
                if (hat & SDL_HAT_DOWN)  in.p1_down  = true;
                if (hat & SDL_HAT_LEFT)  in.p1_left  = true;
                if (hat & SDL_HAT_RIGHT) in.p1_right = true;
            }
            if (SDL_JoystickNumAxes(joystick) >= 2) {
                const int16_t ax = SDL_JoystickGetAxis(joystick, 0);
                const int16_t ay = SDL_JoystickGetAxis(joystick, 1);
                if (ay < -kDeadzone) in.p1_up    = true;
                if (ay >  kDeadzone) in.p1_down  = true;
                if (ax < -kDeadzone) in.p1_left  = true;
                if (ax >  kDeadzone) in.p1_right = true;
            }
            const int nb = SDL_JoystickNumButtons(joystick);
            if (nb > 0 && SDL_JoystickGetButton(joystick, 0)) in.p1_b1 = true;
            if (nb > 1 && SDL_JoystickGetButton(joystick, 1)) in.p1_b2 = true;
            if (nb > 2 && SDL_JoystickGetButton(joystick, 2)) in.p1_b3 = true;
            if (nb > 3 && SDL_JoystickGetButton(joystick, 3)) rapid_fire_held = true;
            if (nb > 6 && SDL_JoystickGetButton(joystick, 6)) in.coin1 = true;
            if (nb > 7 && SDL_JoystickGetButton(joystick, 7)) in.p1_start = true;
            if (nb > 8 && SDL_JoystickGetButton(joystick, 8)) in.coin1 = true;
            if (nb > 9 && SDL_JoystickGetButton(joystick, 9)) in.p1_start = true;
        }
    }
};

void update_inputs_from_keyboard(hw::PgmInputState& in, bool& rapid_fire_held, const uint8_t* keys) {
    in.p1_up    = keys[SDL_SCANCODE_UP]    || keys[SDL_SCANCODE_W];
    in.p1_down  = keys[SDL_SCANCODE_DOWN]  || keys[SDL_SCANCODE_S];
    in.p1_left  = keys[SDL_SCANCODE_LEFT]  || keys[SDL_SCANCODE_A];
    in.p1_right = keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D];

    in.p1_b1    = keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_SPACE];
    in.p1_b2    = keys[SDL_SCANCODE_X] || keys[SDL_SCANCODE_K];
    in.p1_b3    = keys[SDL_SCANCODE_C] || keys[SDL_SCANCODE_L];
    in.p1_b4    = keys[SDL_SCANCODE_N];
    rapid_fire_held = keys[SDL_SCANCODE_V] || keys[SDL_SCANCODE_LSHIFT];

    in.p1_start = keys[SDL_SCANCODE_1] || keys[SDL_SCANCODE_RETURN];
    in.p2_start = keys[SDL_SCANCODE_2];
    in.coin1    = keys[SDL_SCANCODE_5] || keys[SDL_SCANCODE_TAB];
    in.coin2    = keys[SDL_SCANCODE_6];

    // F2 now opens our clean standalone Operator Menu popup (Raw Test Menu is inside it!)
    in.test_btn    = false;
    in.service_btn = keys[SDL_SCANCODE_9];
}

} // namespace

ShellApp::ShellApp(const LoadedRomSet& roms, const ShellConfig& config)
    : roms_(roms),
      config_(config),
      tate_mode_(config.tate_mode),
      integer_scaling_(config.integer_scaling),
      fullscreen_(config.fullscreen),
      display_zoom_percent_(std::clamp(config.display_zoom_percent, 75, 150)),
      arcade_aspect_(config.arcade_aspect),
      side_gadgets_(config.side_gadgets),
      scanlines_(config.scanlines),
      autofire_rate_(config.autofire_rate),
      hitbox_overlay_(config.hitbox_overlay),
      show_hud_(config.show_hud),
      muted_(!config.enable_audio),
      volume_percent_(std::clamp(config.volume_percent, 0, 100)),
      scale_(std::clamp(config.scale, 1, 4)) {
    machine_.init(roms_);
    if (config_.recomp_module) {
        machine_.set_recomp_module(config_.recomp_module);
    }
    machine_.inputs().dip_freeplay  = config.freeplay;
    machine_.inputs().dip_music_off = !config.dip_music_on;
    machine_.inputs().dip_voice_off = !config.dip_voice_on;

    if (!config.nvram_path.empty()) {
        machine_.load_nvram(config.nvram_path);
    }
    if (!config.trace_out_path.empty()) {
        machine_.set_trace_enabled(true);
    }
    if (!config.miss_trace_out_path.empty()) {
        machine_.recomp_cpu().set_record_misses(true);
    }
}

void ShellApp::save_live_config() const {
    if (config_.config_ini_path.empty()) return;
    LauncherConfig lc{};
    load_launcher_config(config_.config_ini_path, lc);
    lc.tate_mode = tate_mode_;
    lc.scale = scale_;
    lc.fullscreen = fullscreen_;
    lc.display_zoom_percent = std::clamp(display_zoom_percent_, 75, 150);
    lc.arcade_aspect = arcade_aspect_;
    lc.side_gadgets = side_gadgets_;
    lc.integer_scaling = integer_scaling_;
    lc.scanlines = scanlines_;
    lc.autofire_rate = autofire_rate_;
    lc.hitbox_overlay = hitbox_overlay_;
    lc.enable_audio = !muted_;
    lc.volume_percent = volume_percent_;
    lc.show_hud = show_hud_;
    lc.freeplay = machine_.inputs().dip_freeplay;
    lc.dip_music_on = !machine_.inputs().dip_music_off;
    lc.dip_voice_on = !machine_.inputs().dip_voice_off;
    save_launcher_config(config_.config_ini_path, lc);
}

ShellApp::~ShellApp() {
    save_live_config();
    if (!config_.nvram_path.empty()) {
        machine_.save_nvram(config_.nvram_path);
    }
    if (!config_.trace_out_path.empty()) {
        machine_.write_trace_file(config_.trace_out_path);
    }
    if (!config_.miss_trace_out_path.empty() && machine_.cpu_backend() == hw::CpuBackend::Recompiled) {
        machine_.recomp_cpu().write_miss_trace(config_.miss_trace_out_path);
        std::printf("[Recomp] Wrote %zu unlifted fallback PCs to %s\n",
                    machine_.recomp_cpu().missed_pc_count(),
                    config_.miss_trace_out_path.string().c_str());
    }
}

std::filesystem::path ShellApp::slot_path(int slot) const {
    const int s = std::clamp(slot, 0, 9);
    std::filesystem::path dir = config_.states_dir;
    if (dir.empty()) {
        if (!config_.nvram_path.empty() && config_.nvram_path.has_parent_path()) {
            dir = config_.nvram_path.parent_path() / "states";
        } else {
            dir = std::filesystem::path("states");
        }
    }
    return dir / (roms_.set_name + "_slot" + std::to_string(s) + ".ddp2state");
}

int ShellApp::run() {
    SDL_SetMainReady();
    uint32_t init_flags = SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER
                        | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER;
    if (config_.enable_audio) {
        init_flags |= SDL_INIT_AUDIO;
    }
    if (SDL_Init(init_flags) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    PadState pad;
    pad.scan_all();

    auto compute_window_dims = [&](int& w, int& h) {
        const int base_w = tate_mode_ ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
        const int base_h = tate_mode_ ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
        w = base_w * scale_;
        h = base_h * scale_;
    };

    int win_w = 0, win_h = 0;
    compute_window_dims(win_w, win_h);

    const bool is_native = (machine_.cpu_backend() == hw::CpuBackend::Recompiled);
    const std::string title = std::string("DoDonPachi II: Bee Storm - ")
                            + (is_native ? "Native Recompiled [" : "PGM Shell [")
                            + roms_.set_name + "]";
    uint32_t win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    if (fullscreen_) {
        win_flags |= static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    SDL_Window* window = SDL_CreateWindow(
        title.c_str(),
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        win_w, win_h,
        win_flags
    );
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        pad.close();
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
        pad.close();
        SDL_Quit();
        return 1;
    }

    SDL_Texture* tex_land = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kWidth, hw::Igs023Video::kHeight
    );
    SDL_Texture* tex_tate = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kHeight, hw::Igs023Video::kWidth
    );
    SDL_Texture* tex_left_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_right_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_pause = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kMenuW, kMenuH
    );

    AudioRing audio_ring;
    audio_ring.muted = muted_;
    audio_ring.volume_percent = volume_percent_;
    SDL_AudioDeviceID audio_dev = 0;
    if (config_.enable_audio) {
        SDL_AudioSpec want{};
        want.freq = hw::PgmSoundSystem::kOutputRateHz;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 1024;
        want.callback = sdl_audio_callback;
        want.userdata = &audio_ring;
        audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        if (audio_dev != 0) {
            SDL_PauseAudioDevice(audio_dev, 0);
        }
    }

    // Initialize M2 Telemetry & Stage PB Tracker + Savestate Slot Cache
    const std::filesystem::path data_dir = !config_.rom_dir.empty()
        ? config_.rom_dir
        : (!config_.nvram_path.empty() ? config_.nvram_path.parent_path() : std::filesystem::path("."));
    Ddp2TelemetryTracker tracker;
    tracker.init(load_ddp2_ram_map(data_dir, roms_.version),
                 data_dir / (roms_.set_name + "_records.ini"));

    std::array<StateSlotMeta, 10> slot_metas{};
    auto refresh_all_slots = [&]() {
        for (int s = 0; s < 10; ++s) {
            inspect_state_slot(slot_path(s), slot_metas[static_cast<size_t>(s)]);
        }
    };
    refresh_all_slots();

    std::vector<uint32_t> display_buf(static_cast<size_t>(hw::Igs023Video::kWidth) * hw::Igs023Video::kHeight);
    std::vector<uint32_t> left_side_buf(static_cast<size_t>(kSideW) * kSideH);
    std::vector<uint32_t> right_side_buf(static_cast<size_t>(kSideW) * kSideH);
    std::vector<uint32_t> pause_buf(static_cast<size_t>(kMenuW) * kMenuH);

    constexpr int kAudioSamplesPerFrame = static_cast<int>(hw::PgmSoundSystem::kOutputRateHz / hw::PgmMachine::kFrameRateHz + 0.5);
    std::vector<int16_t> frame_audio(static_cast<size_t>(kAudioSamplesPerFrame) * 2);

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
    const double base_frame_sec = 1.0 / hw::PgmMachine::kFrameRateHz;
    uint64_t next_frame_tick = SDL_GetPerformanceCounter();
    uint64_t fps_timer = next_frame_tick;
    int fps_frames = 0;
    double measured_fps = 0.0;
    int shot_num = 1;

    AutofireGenerator autofire_gen;
    std::string toast_msg;
    uint32_t toast_color = kColTitle;
    uint32_t toast_until_ms = 0;

    auto show_toast = [&](const std::string& msg, uint32_t col = kColTitle) {
        toast_msg = msg;
        toast_color = col;
        toast_until_ms = SDL_GetTicks() + 1800u;
    };

    auto toggle_fullscreen = [&]() {
        fullscreen_ = !fullscreen_;
        SDL_SetWindowFullscreen(window, fullscreen_ ? static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u);
        show_toast(fullscreen_ ? "FULLSCREEN: ON" : "FULLSCREEN: WINDOWED");
    };

    auto do_save_state = [&]() {
        const auto p = slot_path(state_slot_);
        std::error_code ec;
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        if (machine_.save_state_file(p)) {
            inspect_state_slot(p, slot_metas[static_cast<size_t>(state_slot_)]);
            show_toast("SAVED STATE SLOT " + std::to_string(state_slot_), kColGreen);
            std::printf("[State] Saved slot %d -> %s\n", state_slot_, p.string().c_str());
            std::fflush(stdout);
        } else {
            show_toast("SAVE FAILED (SLOT " + std::to_string(state_slot_) + ")", kColRed);
        }
    };

    auto do_load_state = [&]() -> bool {
        const auto p = slot_path(state_slot_);
        if (machine_.load_state_file(p)) {
            audio_ring.clear();
            autofire_gen.reset();
            next_frame_tick = SDL_GetPerformanceCounter();
            show_toast("LOADED STATE SLOT " + std::to_string(state_slot_), kColCyan);
            std::printf("[State] Loaded slot %d <- %s\n", state_slot_, p.string().c_str());
            std::fflush(stdout);
            return true;
        }
        show_toast("NO STATE IN SLOT " + std::to_string(state_slot_), kColRed);
        return false;
    };

    // Pause & Operator menu UI state
    int menu_pane = 0;   // 0 = Actions, 1 = Savestate Slots (0..9)
    int menu_action = 0; // 0..kPauseActionCount-1
    int op_sel = 0;      // 0..kOpActionCount-1
    int nv_snap_count = 0;
    std::string last_nv_snap;
    SDL_Rect pause_dst_rect{};
    MenuNavRepeater menu_nav;

    auto open_pause_menu = [&]() {
        operator_menu_open_ = false;
        pause_menu_open_ = true;
        paused_ = true;
        audio_ring.clear();
        refresh_all_slots();
        menu_nav.reset();
    };
    auto open_operator_menu = [&]() {
        pause_menu_open_ = false;
        operator_menu_open_ = true;
        paused_ = true;
        audio_ring.clear();
        menu_nav.reset();
    };
    auto close_all_menus = [&]() {
        pause_menu_open_ = false;
        operator_menu_open_ = false;
        paused_ = false;
        next_frame_tick = SDL_GetPerformanceCounter();
        menu_nav.reset();
    };

    bool running = true;
    bool step_one_frame = false;
    int test_pulse_frames = 0;

    auto save_nvram_snapshot = [&]() {
        const std::string fname = roms_.set_name + "_nv_snap_" + std::to_string(nv_snap_count) + ".nv";
        const std::filesystem::path snap_path = data_dir / fname;
        if (machine_.save_nvram(snap_path)) {
            ++nv_snap_count;
            last_nv_snap = fname;
            show_toast("SAVED NVRAM: " + fname, kColGreen);
            std::printf("[Operator] Saved NVRAM snapshot -> %s\n", snap_path.string().c_str());
            std::fflush(stdout);
        } else {
            show_toast("FAILED SAVING NVRAM SNAPSHOT", kColRed);
        }
    };

    auto execute_pause_action = [&](int act, int delta) {
        switch (act) {
            case 0: close_all_menus(); break;
            case 1: do_save_state(); break;
            case 2: if (do_load_state()) close_all_menus(); break;
            case 3: toggle_fullscreen(); break;
            case 4:
                display_zoom_percent_ = std::clamp(display_zoom_percent_ + delta, 75, 150);
                show_toast("SCREEN SIZE: " + std::to_string(display_zoom_percent_) + "%");
                break;
            case 5:
                arcade_aspect_ = !arcade_aspect_;
                show_toast(arcade_aspect_ ? "ASPECT: 3:4 ARCADE CRT" : "ASPECT: 1:2 RAW PIXEL");
                break;
            case 6:
                side_gadgets_ = !side_gadgets_;
                show_toast(side_gadgets_ ? "M2 SIDE GADGETS: ON" : "M2 SIDE GADGETS: OFF");
                break;
            case 7:
                practice_speed_ = static_cast<PracticeSpeed>((static_cast<int>(practice_speed_) + delta + 3) % 3);
                break;
            case 8:
                autofire_rate_ = static_cast<AutofireRate>((static_cast<int>(autofire_rate_) + delta + 5) % 5);
                autofire_gen.reset();
                break;
            case 9: hitbox_overlay_ = !hitbox_overlay_; break;
            case 10:
                scanlines_ = static_cast<ScanlineMode>((static_cast<int>(scanlines_) + delta + 3) % 3);
                break;
            case 11: {
                int v = muted_ ? 0 : volume_percent_;
                v += delta * 10;
                if (v < 0) v = 100;
                if (v > 100) v = 0;
                muted_ = (v == 0);
                if (v > 0) volume_percent_ = v;
                audio_ring.muted = muted_;
                audio_ring.volume_percent = volume_percent_;
                break;
            }
            case 12:
                open_operator_menu();
                break;
            case 13:
                machine_.reset();
                audio_ring.clear();
                autofire_gen.reset();
                close_all_menus();
                show_toast("MACHINE RESET", kColAccent);
                break;
            case 14:
                running = false;
                break;
            default: break;
        }
    };

    auto execute_operator_action = [&](int act) {
        switch (act) {
            case 0:
                machine_.inputs().dip_freeplay = !machine_.inputs().dip_freeplay;
                save_live_config();
                show_toast(machine_.inputs().dip_freeplay ? "FREE PLAY: ON" : "FREE PLAY: OFF (COIN MODE)");
                break;
            case 1:
                machine_.inputs().dip_music_off = !machine_.inputs().dip_music_off;
                save_live_config();
                show_toast(machine_.inputs().dip_music_off ? "BGM DIP: OFF" : "BGM DIP: ON");
                break;
            case 2:
                machine_.inputs().dip_voice_off = !machine_.inputs().dip_voice_off;
                save_live_config();
                show_toast(machine_.inputs().dip_voice_off ? "VOICE DIP: OFF" : "VOICE DIP: ON");
                break;
            case 3:
                machine_.inputs().dip_stop = !machine_.inputs().dip_stop;
                show_toast(machine_.inputs().dip_stop ? "STOP DIP: ON" : "STOP DIP: OFF");
                break;
            case 4:
            case 5:
            case 6:
            case 7:
                test_pulse_frames = 12;
                close_all_menus();
                show_toast("ENTERING RAW PGM TEST MENU", kColCyan);
                break;
            case 8:
                save_nvram_snapshot();
                break;
            case 9:
                close_all_menus();
                break;
            default: break;
        }
    };

    auto pause_nav_dir = [&](int dx, int dy) {
        if (dy < 0) {
            if (menu_pane == 0) menu_action = (menu_action + kPauseActionCount - 1) % kPauseActionCount;
            else                state_slot_ = (state_slot_ + 9) % 10;
        } else if (dy > 0) {
            if (menu_pane == 0) menu_action = (menu_action + 1) % kPauseActionCount;
            else                state_slot_ = (state_slot_ + 1) % 10;
        } else if (dx < 0) {
            if (menu_pane == 0 && menu_action >= 3 && menu_action <= 11) {
                execute_pause_action(menu_action, -1);
            } else {
                menu_pane = 0;
            }
        } else if (dx > 0) {
            if (menu_pane == 0 && menu_action >= 3 && menu_action <= 11) {
                execute_pause_action(menu_action, +1);
            } else {
                menu_pane = 1;
            }
        }
    };

    auto operator_nav_dir = [&](int dx, int dy) {
        if (dy < 0) {
            op_sel = (op_sel + kOpActionCount - 1) % kOpActionCount;
        } else if (dy > 0) {
            op_sel = (op_sel + 1) % kOpActionCount;
        } else if (dx != 0 && op_sel <= 3) {
            execute_operator_action(op_sel);
        }
    };

    while (running) {
        int cur_w = 0, cur_h = 0;
        SDL_GetRendererOutputSize(renderer, &cur_w, &cur_h);

        // Compute centered Pause / Operator Menu rect for mouse hit-testing
        {
            const double ma = static_cast<double>(kMenuW) / static_cast<double>(kMenuH);
            const int max_w = static_cast<int>(cur_w * 0.90);
            const int max_h = static_cast<int>(cur_h * 0.90);
            int mw = std::min(kMenuW * 2, max_w);
            int mh = static_cast<int>(mw / ma + 0.5);
            if (mh > max_h) {
                mh = max_h;
                mw = static_cast<int>(mh * ma + 0.5);
            }
            pause_dst_rect = { (cur_w - mw) / 2, (cur_h - mh) / 2, mw, mh };
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_CONTROLLERDEVICEADDED || ev.type == SDL_JOYDEVICEADDED) {
                pad.try_open_index(ev.jdevice.which);
            } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED || ev.type == SDL_JOYDEVICEREMOVED) {
                if (ev.jdevice.which == pad.instance_id) {
                    std::printf("[Input] Controller disconnected\n");
                    std::fflush(stdout);
                    pad.close();
                    pad.scan_all();
                }
            } else if (operator_menu_open_) {
                // ============================================================
                // Standalone Arcade Operator Menu Input (Keyboard / Pad / Stick / Mouse)
                // ============================================================
                if (ev.type == SDL_KEYDOWN) {
                    switch (ev.key.keysym.sym) {
                        case SDLK_ESCAPE:
                        case SDLK_F2:
                            close_all_menus();
                            break;
                        case SDLK_UP:
                        case SDLK_w:
                            operator_nav_dir(0, -1);
                            break;
                        case SDLK_DOWN:
                        case SDLK_s:
                            operator_nav_dir(0, +1);
                            break;
                        case SDLK_LEFT:
                        case SDLK_a:
                            operator_nav_dir(-1, 0);
                            break;
                        case SDLK_RIGHT:
                        case SDLK_d:
                            operator_nav_dir(+1, 0);
                            break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER:
                        case SDLK_SPACE:
                            execute_operator_action(op_sel);
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    switch (ev.cbutton.button) {
                        case SDL_CONTROLLER_BUTTON_B:
                        case SDL_CONTROLLER_BUTTON_GUIDE:
                        case SDL_CONTROLLER_BUTTON_BACK:
                            close_all_menus();
                            break;
                        case SDL_CONTROLLER_BUTTON_A:
                        case SDL_CONTROLLER_BUTTON_START:
                            execute_operator_action(op_sel);
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                    switch (ev.jbutton.button) {
                        case 0:
                        case 7:
                        case 9:
                            execute_operator_action(op_sel);
                            break;
                        case 1:
                        case 6:
                        case 8:
                            close_all_menus();
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    if (pause_dst_rect.w > 0 && pause_dst_rect.h > 0) {
                        const int mx = (ev.button.x - pause_dst_rect.x) * kMenuW / pause_dst_rect.w;
                        const int my = (ev.button.y - pause_dst_rect.y) * kMenuH / pause_dst_rect.h;
                        if (mx >= 20 && mx < 358 && my >= 68 && my < 68 + kOpActionCount * 30) {
                            op_sel = (my - 68) / 30;
                            execute_operator_action(op_sel);
                        }
                    }
                }
            } else if (pause_menu_open_) {
                // ============================================================
                // Pause & Savestate Menu Input Handling (Keyboard / Pad / Stick / Mouse)
                // ============================================================
                if (ev.type == SDL_KEYDOWN) {
                    const bool alt_held = (ev.key.keysym.mod & KMOD_ALT) != 0;
                    if (alt_held && (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER)) {
                        toggle_fullscreen();
                        continue;
                    }
                    switch (ev.key.keysym.sym) {
                        case SDLK_ESCAPE:
                        case SDLK_p:
                        case SDLK_F5:
                            close_all_menus();
                            break;
                        case SDLK_F2:
                            open_operator_menu();
                            break;
                        case SDLK_TAB:
                            menu_pane = 1 - menu_pane;
                            break;
                        case SDLK_UP:
                        case SDLK_w:
                            pause_nav_dir(0, -1);
                            break;
                        case SDLK_DOWN:
                        case SDLK_s:
                            if (ev.key.keysym.sym == SDLK_s && menu_pane == 1) {
                                do_save_state();
                            } else {
                                pause_nav_dir(0, +1);
                            }
                            break;
                        case SDLK_LEFT:
                        case SDLK_a:
                            if (menu_pane == 0 && menu_action >= 3 && menu_action <= 11) {
                                execute_pause_action(menu_action, -1);
                            } else {
                                menu_pane = 1 - menu_pane;
                            }
                            break;
                        case SDLK_RIGHT:
                        case SDLK_d:
                            if (menu_pane == 0 && menu_action >= 3 && menu_action <= 11) {
                                execute_pause_action(menu_action, +1);
                            } else {
                                menu_pane = 1 - menu_pane;
                            }
                            break;
                        case SDLK_PAGEUP:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, +5);
                            break;
                        case SDLK_PAGEDOWN:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, -5);
                            break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER:
                        case SDLK_SPACE:
                            if (menu_pane == 0) {
                                execute_pause_action(menu_action, +1);
                            } else {
                                if (slot_metas[static_cast<size_t>(state_slot_)].exists) {
                                    if (do_load_state()) close_all_menus();
                                } else {
                                    do_save_state();
                                }
                            }
                            break;
                        case SDLK_F1:
                            do_save_state();
                            break;
                        case SDLK_F9:
                        case SDLK_l:
                            if (do_load_state()) close_all_menus();
                            break;
                        case SDLK_F7:
                            step_one_frame = true;
                            break;
                        case SDLK_LEFTBRACKET:
                            state_slot_ = (state_slot_ + 9) % 10;
                            break;
                        case SDLK_RIGHTBRACKET:
                            state_slot_ = (state_slot_ + 1) % 10;
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    switch (ev.cbutton.button) {
                        case SDL_CONTROLLER_BUTTON_B:
                        case SDL_CONTROLLER_BUTTON_GUIDE:
                            close_all_menus();
                            break;
                        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, -5);
                            else menu_pane = 1 - menu_pane;
                            break;
                        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, +5);
                            else menu_pane = 1 - menu_pane;
                            break;
                        case SDL_CONTROLLER_BUTTON_Y:
                            menu_pane = 1 - menu_pane;
                            break;
                        case SDL_CONTROLLER_BUTTON_X:
                        case SDL_CONTROLLER_BUTTON_LEFTSTICK:
                            do_save_state();
                            break;
                        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
                            if (do_load_state()) close_all_menus();
                            break;
                        case SDL_CONTROLLER_BUTTON_A:
                        case SDL_CONTROLLER_BUTTON_START:
                            if (menu_pane == 0) {
                                execute_pause_action(menu_action, +1);
                            } else {
                                if (slot_metas[static_cast<size_t>(state_slot_)].exists) {
                                    if (do_load_state()) close_all_menus();
                                } else {
                                    do_save_state();
                                }
                            }
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                    switch (ev.jbutton.button) {
                        case 0:
                        case 7:
                        case 9:
                            if (menu_pane == 0) {
                                execute_pause_action(menu_action, +1);
                            } else {
                                if (slot_metas[static_cast<size_t>(state_slot_)].exists) {
                                    if (do_load_state()) close_all_menus();
                                } else {
                                    do_save_state();
                                }
                            }
                            break;
                        case 1:
                            close_all_menus();
                            break;
                        case 2:
                        case 4:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, -5);
                            else menu_pane = 1 - menu_pane;
                            break;
                        case 5:
                            if (menu_pane == 0 && menu_action == 4) execute_pause_action(4, +5);
                            else menu_pane = 1 - menu_pane;
                            break;
                        case 3:
                            do_save_state();
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    if (pause_dst_rect.w > 0 && pause_dst_rect.h > 0) {
                        const int mx = (ev.button.x - pause_dst_rect.x) * kMenuW / pause_dst_rect.w;
                        const int my = (ev.button.y - pause_dst_rect.y) * kMenuH / pause_dst_rect.h;
                        // Action rows (x: 18..282, y: 65..365)
                        if (mx >= 18 && mx < 282 && my >= 65 && my < 65 + kPauseActionCount * 20) {
                            menu_pane = 0;
                            menu_action = (my - 65) / 20;
                            execute_pause_action(menu_action, +1);
                        }
                        // Slot rows (x: 302..582, y: 66..336)
                        if (mx >= 302 && mx < 582 && my >= 66 && my < 66 + 10 * 27) {
                            menu_pane = 1;
                            state_slot_ = (my - 66) / 27;
                            if (ev.button.clicks >= 2 && slot_metas[static_cast<size_t>(state_slot_)].exists) {
                                if (do_load_state()) close_all_menus();
                            }
                        }
                        // SAVE / LOAD buttons
                        if (mx >= 306 && mx < 436 && my >= 342 && my < 370) {
                            do_save_state();
                        } else if (mx >= 448 && mx < 578 && my >= 342 && my < 370) {
                            if (do_load_state()) close_all_menus();
                        }
                    }
                }
            } else {
                // ============================================================
                // Live Gameplay Input & QoL Hotkeys
                // ============================================================
                if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSTICK) {
                        do_save_state();
                    } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
                        do_load_state();
                    } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) {
                        open_pause_menu();
                    } else if (pad.controller &&
                               ((ev.cbutton.button == SDL_CONTROLLER_BUTTON_START &&
                                 SDL_GameControllerGetButton(pad.controller, SDL_CONTROLLER_BUTTON_BACK)) ||
                                (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK &&
                                 SDL_GameControllerGetButton(pad.controller, SDL_CONTROLLER_BUTTON_START)))) {
                        open_pause_menu();
                    }
                } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                    const bool alt_held = (ev.key.keysym.mod & KMOD_ALT) != 0;
                    if (alt_held && (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER)) {
                        toggle_fullscreen();
                        continue;
                    }
                    switch (ev.key.keysym.sym) {
                        case SDLK_ESCAPE:
                        case SDLK_p:
                        case SDLK_F5:
                            open_pause_menu();
                            break;
                        case SDLK_F2:
                            open_operator_menu();
                            break;
                        case SDLK_F1:
                            do_save_state();
                            break;
                        case SDLK_F9:
                            do_load_state();
                            break;
                        case SDLK_LEFTBRACKET:
                            state_slot_ = (state_slot_ + 9) % 10;
                            show_toast("ACTIVE SLOT: " + std::to_string(state_slot_) +
                                       (slot_metas[static_cast<size_t>(state_slot_)].exists ? " [SAVED]" : " [EMPTY]"));
                            break;
                        case SDLK_RIGHTBRACKET:
                            state_slot_ = (state_slot_ + 1) % 10;
                            show_toast("ACTIVE SLOT: " + std::to_string(state_slot_) +
                                       (slot_metas[static_cast<size_t>(state_slot_)].exists ? " [SAVED]" : " [EMPTY]"));
                            break;
                        case SDLK_F3:
                            machine_.reset();
                            audio_ring.clear();
                            autofire_gen.reset();
                            show_toast("MACHINE RESET", kColAccent);
                            break;
                        case SDLK_F4:
                            tate_mode_ = !tate_mode_;
                            if (!fullscreen_) {
                                compute_window_dims(win_w, win_h);
                                SDL_SetWindowSize(window, win_w, win_h);
                            }
                            show_toast(tate_mode_ ? "DISPLAY: TATE (270 CCW)" : "DISPLAY: LANDSCAPE");
                            break;
                        case SDLK_F6:
                            muted_ = !muted_;
                            audio_ring.muted = muted_;
                            show_toast(muted_ ? "AUDIO: MUTED" : ("AUDIO: " + std::to_string(volume_percent_) + "%"));
                            break;
                        case SDLK_F7:
                            if (paused_) step_one_frame = true;
                            break;
                        case SDLK_F8:
                            show_hud_ = !show_hud_;
                            break;
                        case SDLK_F10:
                            practice_speed_ = static_cast<PracticeSpeed>((static_cast<uint8_t>(practice_speed_) + 1u) % 3u);
                            next_frame_tick = SDL_GetPerformanceCounter();
                            if (practice_speed_ != PracticeSpeed::Full) audio_ring.clear();
                            show_toast(std::string("SPEED: ") + practice_speed_short(practice_speed_));
                            break;
                        case SDLK_F11:
                            autofire_rate_ = static_cast<AutofireRate>((static_cast<uint8_t>(autofire_rate_) + 1u) % 5u);
                            autofire_gen.reset();
                            show_toast(std::string("AUTOFIRE: ") + autofire_rate_name(autofire_rate_));
                            break;
                        case SDLK_h:
                            hitbox_overlay_ = !hitbox_overlay_;
                            show_toast(hitbox_overlay_ ? "HITBOX OVERLAY: ON" : "HITBOX OVERLAY: OFF",
                                       hitbox_overlay_ ? kColGreen : kColTitle);
                            break;
                        case SDLK_g:
                            scanlines_ = static_cast<ScanlineMode>((static_cast<uint8_t>(scanlines_) + 1u) % 3u);
                            show_toast(std::string("SCANLINES: ") + scanline_mode_name(scanlines_));
                            break;
                        case SDLK_i:
                            integer_scaling_ = !integer_scaling_;
                            show_toast(integer_scaling_ ? "INTEGER SCALING: ON" : "INTEGER SCALING: FIT");
                            break;
                        case SDLK_m:
                            side_gadgets_ = !side_gadgets_;
                            show_toast(side_gadgets_ ? "M2 SIDE GADGETS: ON" : "M2 SIDE GADGETS: OFF");
                            break;
                        case SDLK_MINUS:
                        case SDLK_KP_MINUS:
                            volume_percent_ = std::max(0, volume_percent_ - 10);
                            audio_ring.volume_percent = volume_percent_;
                            show_toast("VOLUME: " + std::to_string(volume_percent_) + "%");
                            break;
                        case SDLK_EQUALS:
                        case SDLK_KP_PLUS:
                            volume_percent_ = std::min(100, volume_percent_ + 10);
                            muted_ = false;
                            audio_ring.muted = false;
                            audio_ring.volume_percent = volume_percent_;
                            show_toast("VOLUME: " + std::to_string(volume_percent_) + "%");
                            break;
                        case SDLK_F12: {
                            char fname[64];
                            std::snprintf(fname, sizeof(fname), "ddp2_shot_%03d.bmp", shot_num++);
                            const int sw = tate_mode_ ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
                            const int sh = tate_mode_ ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
                            SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(
                                display_buf.data(), sw, sh, 32, sw * 4,
                                0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u
                            );
                            if (surf) {
                                SDL_SaveBMP(surf, fname);
                                SDL_FreeSurface(surf);
                                show_toast(std::string("SHOT: ") + fname, kColGreen);
                                std::printf("[Shell] Saved screenshot: %s\n", fname);
                                std::fflush(stdout);
                            }
                            break;
                        }
                        default: break;
                    }
                }
            }
        }

        // Poll GameController D-Pad + Left Analog Stick AND Raw USB Joystick for active menu navigation
        if (operator_menu_open_) {
            int dx = 0, dy = 0;
            menu_nav.poll(pad.controller, pad.joystick, 140u, dx, dy);
            if (dx != 0 || dy != 0) operator_nav_dir(dx, dy);
        } else if (pause_menu_open_) {
            const uint32_t rep = (menu_pane == 0 && menu_action == 4) ? 65u : 135u;
            int dx = 0, dy = 0;
            menu_nav.poll(pad.controller, pad.joystick, rep, dx, dy);
            if (dx != 0 || dy != 0) pause_nav_dir(dx, dy);
        }

        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        bool rapid_fire_held = false;
        if (!pause_menu_open_ && !operator_menu_open_) {
            update_inputs_from_keyboard(machine_.inputs(), rapid_fire_held, keys);
            pad.merge_into(machine_.inputs(), rapid_fire_held);
            if (test_pulse_frames > 0) {
                machine_.inputs().test_btn = true;
                --test_pulse_frames;
            }
        }

        if (!paused_ || step_one_frame) {
            const bool stepped = step_one_frame;
            step_one_frame = false;
            if (autofire_gen.tick(rapid_fire_held, autofire_rate_)) {
                machine_.inputs().p1_b1 = true;
            }
            machine_.run_frame();
            if (audio_dev != 0) {
                machine_.sound().mix_audio(frame_audio.data(), kAudioSamplesPerFrame);
                if (!stepped && practice_speed_ == PracticeSpeed::Full) {
                    audio_ring.push(frame_audio.data(), frame_audio.size());
                }
            }
            fps_frames++;
        }

        tracker.update(machine_, measured_fps, is_native);

        // Compute centered, strictly aspect-locked playfield viewport with Cave X360-style Zoom
        const int dw = tate_mode_ ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
        const int dh = tate_mode_ ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
        const double src_aspect = arcade_aspect_
            ? (tate_mode_ ? (3.0 / 4.0) : (4.0 / 3.0))
            : (static_cast<double>(dw) / static_cast<double>(dh));
        const double dst_aspect = static_cast<double>(cur_w) / static_cast<double>(std::max(1, cur_h));

        int base_w = dw;
        int base_h = dh;
        if (integer_scaling_ && cur_w >= dw && cur_h >= dh) {
            const int mult = std::max(1, std::min(cur_w / dw, cur_h / dh));
            base_h = dh * mult;
            base_w = arcade_aspect_ ? static_cast<int>(base_h * src_aspect + 0.5) : (dw * mult);
            if (base_w > cur_w) {
                base_w = cur_w;
                base_h = static_cast<int>(base_w / src_aspect + 0.5);
            }
        } else if (dst_aspect > src_aspect) {
            base_h = cur_h;
            base_w = static_cast<int>(cur_h * src_aspect + 0.5);
        } else {
            base_w = cur_w;
            base_h = static_cast<int>(cur_w / src_aspect + 0.5);
        }

        // Apply uniform zoom (75%..150%) to BOTH width and height so aspect ratio is ALWAYS preserved
        const double zoom = static_cast<double>(std::clamp(display_zoom_percent_, 75, 150)) / 100.0;
        SDL_Rect dst_rect{};
        dst_rect.w = std::max(64, static_cast<int>(base_w * zoom + 0.5));
        dst_rect.h = std::max(64, static_cast<int>(base_h * zoom + 0.5));
        dst_rect.x = (cur_w - dst_rect.w) / 2;
        dst_rect.y = (cur_h - dst_rect.h) / 2;

        // Determine if widescreen sidebars have enough room in the pillarbox margins
        const int left_margin  = std::max(0, dst_rect.x);
        const int right_margin = std::max(0, cur_w - (dst_rect.x + dst_rect.w));
        const bool show_sidebars = side_gadgets_ && (left_margin >= 160) && (right_margin >= 160);

        // Prepare game framebuffer texture
        if (tate_mode_) {
            rotate_270_ccw(machine_.video().framebuffer_argb(), display_buf.data());
        } else {
            std::memcpy(display_buf.data(), machine_.video().framebuffer_argb(),
                        display_buf.size() * sizeof(uint32_t));
        }

        if (hitbox_overlay_) {
            draw_hitbox_overlay(display_buf.data(), dw, dh, tate_mode_,
                                machine_.video().active_sprite_boxes());
        }

        // Compact on-screen HUD (kept minimal when M2 sidebars are active!)
        if (show_hud_ && !show_sidebars) {
            fill_rect_argb(display_buf.data(), dw, dh, 0, 0, dw, 22, 0xE010141Eu);
            char line1[128], line2[128];
            const char* spd = paused_ ? "PAUSE" : practice_speed_short(practice_speed_);
            if (is_native) {
                std::snprintf(line1, sizeof(line1), "FPS:%4.1f NAT:%5.1f%% %s",
                              measured_fps, machine_.native_ratio_percent(), spd);
            } else {
                std::snprintf(line1, sizeof(line1), "FPS:%4.1f EMU %s %s",
                              measured_fps, machine_.reached_cart_code() ? "CART" : "BIOS", spd);
            }
            if (tate_mode_) {
                std::snprintf(line2, sizeof(line2), "S%d:%c AF:%-4s V:%3s %s",
                              state_slot_,
                              slot_metas[static_cast<size_t>(state_slot_)].exists ? '*' : '-',
                              autofire_rate_short(autofire_rate_),
                              muted_ ? "MUT" : std::to_string(volume_percent_).c_str(),
                              hitbox_overlay_ ? "HB" : "");
            } else {
                std::snprintf(line2, sizeof(line2), "SLOT:%d(%s) AF:%-4s VOL:%3s%% SPR:%3d VOX:%2d %s",
                              state_slot_,
                              slot_metas[static_cast<size_t>(state_slot_)].exists ? "SAVED" : "EMPTY",
                              autofire_rate_short(autofire_rate_),
                              muted_ ? "MUT" : std::to_string(volume_percent_).c_str(),
                              machine_.video().last_sprite_count(),
                              machine_.sound().active_voices(),
                              hitbox_overlay_ ? "[HITBOX]" : "");
            }
            draw_text_argb(display_buf.data(), dw, dh, 4, 2, line1,
                           paused_ ? 0xFFF5A623u : (machine_.reached_cart_code() ? 0xFF4CD964u : 0xFFF5A623u), 0, 1);
            draw_text_argb(display_buf.data(), dw, dh, 4, 12, line2, kColCyan, 0, 1);
            draw_compact_input_pill(display_buf.data(), dw, dh, machine_.inputs(), rapid_fire_held);
        }

        // Timed Toast Notification Banner
        if (!toast_msg.empty() && SDL_GetTicks() < toast_until_ms) {
            const int tw = std::min(dw - 8, static_cast<int>(toast_msg.size()) * 6 + 12);
            const int tx = (dw - tw) / 2;
            const int ty = (show_hud_ && !show_sidebars) ? 26 : 6;
            fill_rect_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, 0xE8101828u);
            draw_outline_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, toast_color);
            draw_text_argb(display_buf.data(), dw, dh, tx + 6, ty + 4, toast_msg.c_str(), toast_color, 0, 1);
        }

        SDL_Texture* active_tex = tate_mode_ ? tex_tate : tex_land;
        SDL_UpdateTexture(active_tex, nullptr, display_buf.data(), dw * static_cast<int>(sizeof(uint32_t)));

        SDL_SetRenderDrawColor(renderer, 8, 10, 16, 255);
        SDL_RenderClear(renderer);

        // Draw center game playfield + optional CRT scanlines first
        SDL_RenderCopy(renderer, active_tex, nullptr, &dst_rect);
        draw_scanlines_overlay(renderer, dst_rect, tate_mode_, scanlines_);

        // Render M2 ShotTriggers-style Left & Right Sidebars in the pillarbox margins!
        if (show_sidebars) {
            render_left_gadget_panel(left_side_buf.data(), roms_,
                                     tracker.telemetry(), tracker.records(),
                                     state_slot_, slot_metas[static_cast<size_t>(state_slot_)],
                                     practice_speed_, autofire_rate_, hitbox_overlay_,
                                     scanlines_, integer_scaling_);
            render_right_gadget_panel(right_side_buf.data(),
                                      tracker.telemetry(), tracker.records(),
                                      machine_.inputs(), rapid_fire_held,
                                      volume_percent_, muted_);

            SDL_UpdateTexture(tex_left_side, nullptr, left_side_buf.data(), kSideW * 4);
            SDL_UpdateTexture(tex_right_side, nullptr, right_side_buf.data(), kSideW * 4);

            auto fit_side_rect = [](int region_x, int region_w, int screen_h) -> SDL_Rect {
                const int pad_x = std::max(8, region_w / 18);
                const int pad_y = std::max(8, screen_h / 36);
                const int avail_w = std::max(1, region_w - pad_x * 2);
                const int avail_h = std::max(1, screen_h - pad_y * 2);
                const double sa = static_cast<double>(kSideW) / static_cast<double>(kSideH);
                int rw = avail_w;
                int rh = static_cast<int>(rw / sa + 0.5);
                if (rh > avail_h) {
                    rh = avail_h;
                    rw = static_cast<int>(rh * sa + 0.5);
                }
                return SDL_Rect{ region_x + (region_w - rw) / 2, (screen_h - rh) / 2, rw, rh };
            };

            const SDL_Rect l_rect = fit_side_rect(0, left_margin, cur_h);
            const SDL_Rect r_rect = fit_side_rect(dst_rect.x + dst_rect.w, right_margin, cur_h);
            SDL_RenderCopy(renderer, tex_left_side, nullptr, &l_rect);
            SDL_RenderCopy(renderer, tex_right_side, nullptr, &r_rect);
        }

        // Draw In-Game Pause Menu or Standalone Arcade Operator Menu Modal if open
        if (pause_menu_open_ || operator_menu_open_) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 168);
            SDL_Rect full_screen{0, 0, cur_w, cur_h};
            SDL_RenderFillRect(renderer, &full_screen);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

            if (operator_menu_open_) {
                render_operator_menu(pause_buf.data(), op_sel, roms_, machine_.inputs(),
                                     nv_snap_count, last_nv_snap);
            } else {
                render_pause_menu(pause_buf.data(), menu_pane, menu_action, state_slot_, slot_metas,
                                  fullscreen_, display_zoom_percent_, arcade_aspect_,
                                  side_gadgets_, practice_speed_, autofire_rate_,
                                  hitbox_overlay_, scanlines_, volume_percent_, muted_);
            }
            SDL_UpdateTexture(tex_pause, nullptr, pause_buf.data(), kMenuW * 4);
            SDL_RenderCopy(renderer, tex_pause, nullptr, &pause_dst_rect);
        }

        SDL_RenderPresent(renderer);

        // Accurate 59.1856 Hz frame pacing (scaled by Practice Slow-Motion multiplier)
        const double speed_mul = (practice_speed_ == PracticeSpeed::Half)    ? 2.0
                               : (practice_speed_ == PracticeSpeed::Quarter) ? 4.0 : 1.0;
        next_frame_tick += static_cast<uint64_t>(base_frame_sec * speed_mul * static_cast<double>(perf_freq));
        const uint64_t now = SDL_GetPerformanceCounter();
        if (now < next_frame_tick) {
            const double remain_ms = static_cast<double>(next_frame_tick - now) * 1000.0 / static_cast<double>(perf_freq);
            if (remain_ms > 1.5) {
                SDL_Delay(static_cast<uint32_t>(remain_ms - 1.0));
            }
        } else if (now - next_frame_tick > perf_freq / 4) {
            next_frame_tick = now;
        }

        const double fps_elapsed = static_cast<double>(now - fps_timer) / static_cast<double>(perf_freq);
        if (fps_elapsed >= 0.5) {
            measured_fps = static_cast<double>(fps_frames) / fps_elapsed;
            fps_frames = 0;
            fps_timer = now;
        }
    }

    tracker.flush_records();

    if (audio_dev != 0) {
        SDL_CloseAudioDevice(audio_dev);
    }
    pad.close();
    SDL_DestroyTexture(tex_pause);
    SDL_DestroyTexture(tex_right_side);
    SDL_DestroyTexture(tex_left_side);
    SDL_DestroyTexture(tex_tate);
    SDL_DestroyTexture(tex_land);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace ddp2
