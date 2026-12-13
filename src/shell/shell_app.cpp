#include "ddp2/shell_app.h"
#include "ddp2/about_ui.h"
#include "ddp2/app_icon_rgba.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/gfx_filter.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/launcher_config.h"
#include "ddp2/pause_ui.h"
#include "ddp2/practice.h"
#include "ddp2/replay.h"
#include "ddp2/scoreboard.h"
#include "ddp2/soundtrack.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace ddp2 {

namespace {

// Palette matching the Armored Gunmetal + CRT Tactical Radar Launcher UI (ARGB8888)
constexpr uint32_t kColBg         = 0xFF0B1014u;
constexpr uint32_t kColPanel      = 0xFF0B1F1Bu;
constexpr uint32_t kColPanelAlt   = 0xFF142E28u;
constexpr uint32_t kColBorder     = 0xFF495664u;
constexpr uint32_t kColAccent     = 0xFFFFB822u; // Bee gold
constexpr uint32_t kColTitle      = 0xFFFFE57Cu;
constexpr uint32_t kColText       = 0xFFF2F7F5u;
constexpr uint32_t kColTextDim    = 0xFF729088u;
constexpr uint32_t kColGreen      = 0xFF44F29Cu;
constexpr uint32_t kColCyan       = 0xFF3CE6E0u;
constexpr uint32_t kColRed        = 0xFFFF3A4Eu;
constexpr uint32_t kColRowSel     = 0xFF2E220Du;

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

void rotate_90_cw(const uint32_t* src_448x224, uint32_t* dst_224x448) {
    constexpr int W = hw::Igs023Video::kWidth;  // 448
    constexpr int H = hw::Igs023Video::kHeight; // 224
    for (int oy = 0; oy < W; ++oy) {
        const int sx = oy;
        uint32_t* row = dst_224x448 + static_cast<size_t>(oy) * H;
        for (int ox = 0; ox < H; ++ox) {
            row[ox] = src_448x224[static_cast<size_t>(H - 1 - ox) * W + sx];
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

// Miniature glowing fighter icon for the M2 Left Sidebar LIVES display (11x9)
void draw_mini_ship_icon(uint32_t* buf, int w, int h, int x, int y, uint32_t body_col, uint32_t wing_col) {
    fill_rect_argb(buf, w, h, x + 5, y + 0, 1, 2, 0xFFFFFFFFu); // Nose tip
    fill_rect_argb(buf, w, h, x + 4, y + 2, 3, 5, body_col);    // Fuselage
    fill_rect_argb(buf, w, h, x + 2, y + 4, 7, 2, wing_col);    // Mid wings
    fill_rect_argb(buf, w, h, x + 0, y + 6, 11, 2, wing_col);   // Swept wingtips
    fill_rect_argb(buf, w, h, x + 4, y + 7, 3, 2, kColRed);     // Thruster glow
}

// ============================================================================
// M2 ShotTriggers-Style Left Sidebar (240x480)
// ============================================================================
void render_left_gadget_panel(uint32_t* buf, const LoadedRomSet& roms,
                              const Ddp2LiveTelemetry& tel, const Ddp2StageRecords& rec,
                              int active_slot, const StateSlotMeta& active_slot_meta,
                              PracticeSpeed spd, AutofireRate af, bool hitbox, ScanlineMode crt,
                              bool integer_scale, GameDifficulty diff, DifficultyMode diff_mode, UiLanguage lang) {
    std::fill(buf, buf + static_cast<size_t>(kSideW) * kSideH, kColBg);
    draw_outline_argb(buf, kSideW, kSideH, 0, 0, kSideW, kSideH, kColBorder);

    // Header banner
    fill_rect_argb(buf, kSideW, kSideH, 1, 1, kSideW - 2, 42, kColPanel);
    fill_rect_argb(buf, kSideW, kSideH, 1, 43, kSideW - 2, 2, kColAccent);
    draw_text_argb(buf, kSideW, kSideH, 10, 7, "DODONPACHI II", kColTitle, 0, 2);
    char sub[64];
    std::snprintf(sub, sizeof(sub), "V%u %s %s:%s",
                  game_version_number(roms.version), region_to_short_code(roms.region),
                  difficulty_mode_short(diff_mode), difficulty_short(diff));
    draw_text_argb(buf, kSideW, kSideH, 10, 28, sub, kColCyan, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 182, 28, tel.is_native ? "NATIVE" : "SHELL",
                   tel.is_native ? kColGreen : kColAccent, 0, 1);

    // Card 1: Score & Stage Personal Best Tracker (y: 50..196)
    fill_rect_argb(buf, kSideW, kSideH, 8, 50, kSideW - 16, 146, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 50, kSideW - 16, 146, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 50, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 54, tr(StrId::GadScorePb, lang), kColAccent, 0, 1);

    if (tel.ram_calibrated && tel.in_game) {
        draw_text_argb(buf, kSideW, kSideH, 14, 71, tr(StrId::GadTotalScore, lang), kColTextDim, 0, 1);
        const std::string sc = format_commas(tel.score);
        draw_text_argb(buf, kSideW, kSideH, 14, 82, sc.c_str(), kColTitle, 0, 2);

        draw_text_argb(buf, kSideW, kSideH, 14, 101, tr(StrId::GadHiScore, lang), kColTextDim, 0, 1);
        const std::string hi = format_commas(tel.hiscore);
        draw_text_argb(buf, kSideW, kSideH, 14, 111, hi.c_str(), kColGreen, 0, 1);

        const size_t sidx = static_cast<size_t>(std::clamp(tel.stage, 1, 7) - 1);
        const uint64_t pb = rec.stage_best_score[sidx];
        char st_lbl[48];
        std::snprintf(st_lbl, sizeof(st_lbl), "STAGE %d  NOW / BEST", tel.stage);
        draw_text_argb(buf, kSideW, kSideH, 14, 125, st_lbl, kColCyan, 0, 1);
        const std::string sline = format_commas(rec.current_stage_score) + " / " + format_commas(pb);
        draw_text_argb(buf, kSideW, kSideH, 14, 136, sline.c_str(), kColText, 0, 1);

        if (pb > 0) {
            const bool ahead = (rec.current_stage_score >= pb);
            const uint64_t diff_pts = ahead ? (rec.current_stage_score - pb) : (pb - rec.current_stage_score);
            const std::string dstr = (ahead ? "NEW PB! +" : "TO PB -") + format_commas(diff_pts);
            draw_text_argb(buf, kSideW, kSideH, 14, 149, dstr.c_str(), ahead ? kColGreen : kColAccent, 0, 1);
        }

        // TLB 400,000,000 Unlock Meter (Stage 7 Hibachi!)
        draw_text_argb(buf, kSideW, kSideH, 14, 165, "STAGE 7 TLB (400M)", kColTextDim, 0, 1);
        const int bar_w = kSideW - 30;
        const int fill_w = static_cast<int>(std::min<uint64_t>(tel.score, 400000000ull) *
                                            static_cast<uint64_t>(bar_w) / 400000000ull);
        fill_rect_argb(buf, kSideW, kSideH, 14, 177, bar_w, 10, 0xFF1A2233u);
        fill_rect_argb(buf, kSideW, kSideH, 14, 177, fill_w, 10, (tel.score >= 400000000ull) ? kColGreen : kColAccent);
        draw_outline_argb(buf, kSideW, kSideH, 14, 177, bar_w, 10, kColBorder);
    } else if (tel.ram_calibrated) {
        draw_text_argb(buf, kSideW, kSideH, 14, 74, tr(StrId::GadHiScore, lang), kColTextDim, 0, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_text_argb(buf, kSideW, kSideH, 14, 86, hi.c_str(), kColGreen, 0, 2);

        draw_text_argb(buf, kSideW, kSideH, 14, 112, "LIVE TELEMETRY: ARMED", kColCyan, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 126, "TITLE / ATTRACT STANDBY", kColText, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 142, "Insert Coin & Press Start", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 156, "to begin Stage PB & Score", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 170, "live tracking!", kColTextDim, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 74, tr(StrId::GadHiScore, lang), kColTextDim, 0, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_text_argb(buf, kSideW, kSideH, 14, 86, hi.c_str(), kColGreen, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 108, "READY FOR RAM MAP", kColText, 0, 1);
    }

    // Card 2: Ship Status, Prominent LIVES (with Ship Icons), Shot Power & Armament (y: 202..338)
    fill_rect_argb(buf, kSideW, kSideH, 8, 202, kSideW - 16, 136, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 202, kSideW - 16, 136, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 202, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 206, tr(StrId::GadShotPower, lang), kColAccent, 0, 1);

    const bool live_ship = tel.ram_calibrated && tel.in_game;
    const int plv = live_ship ? tel.power_level : 1;
    const int pneed = 4 - plv;
    for (int i = 0; i < 4; ++i) {
        const int bx = 14 + i * 54;
        const bool lit = live_ship && (i < plv);
        const uint32_t col = (i == 3) ? kColRed : ((i == 2) ? kColAccent : kColGreen);
        fill_rect_argb(buf, kSideW, kSideH, bx, 224, 48, 18, lit ? col : 0xFF1A2233u);
        draw_outline_argb(buf, kSideW, kSideH, bx, 224, 48, 18, lit ? 0xFFFFFFFFu : kColBorder);
        const char* plbl = (i == 3) ? "MAX" : (i == 2 ? "LV3" : (i == 1 ? "LV2" : "LV1"));
        draw_text_argb(buf, kSideW, kSideH, bx + 14, 229, plbl, lit ? 0xFF0A0E17u : kColTextDim, 0, 1);
    }

    if (live_ship) {
        char ptxt[48];
        if (pneed <= 0) {
            std::snprintf(ptxt, sizeof(ptxt), "MAX POWER (LV 4/4)  %d HIT", tel.chain_hits);
        } else {
            std::snprintf(ptxt, sizeof(ptxt), "LV %d/4 (+%d TO MAX) %d HIT", plv, pneed, tel.chain_hits);
        }
        draw_text_argb(buf, kSideW, kSideH, 14, 248, ptxt, (pneed <= 0) ? kColRed : kColTitle, 0, 1);

        // Prominent LIVES Left Row with miniature fighter icons (Active Ship + Reserve Ships!)
        const int total_ships = tel.lives + 1; // HUD reserve lives + current active ship
        fill_rect_argb(buf, kSideW, kSideH, 14, 262, kSideW - 28, 22, 0xFF151E30u);
        draw_outline_argb(buf, kSideW, kSideH, 14, 262, kSideW - 28, 22,
                          (total_ships <= 1) ? kColRed : kColAccent);
        draw_text_argb(buf, kSideW, kSideH, 20, 269, tr(StrId::GadLives, lang), kColTitle, 0, 1);
        const int icons_shown = std::min(total_ships, 6);
        for (int s = 0; s < icons_shown; ++s) {
            draw_mini_ship_icon(buf, kSideW, kSideH, 74 + s * 17, 268,
                                (total_ships <= 1) ? kColRed : kColTitle,
                                (total_ships <= 1) ? 0xFFFF8888u : kColCyan);
        }
        char scnt[24];
        std::snprintf(scnt, sizeof(scnt), "x%d", total_ships);
        draw_text_argb(buf, kSideW, kSideH, 198, 269, scnt,
                       (total_ships <= 1) ? kColRed : kColGreen, 0, 1);

        // Bomb Stock (0..5)
        draw_text_argb(buf, kSideW, kSideH, 14, 293, tr(StrId::GadBombs, lang), kColTextDim, 0, 1);
        for (int b = 0; b < 5; ++b) {
            fill_rect_argb(buf, kSideW, kSideH, 68 + b * 24, 292, 20, 10, (b < tel.bombs) ? kColCyan : 0xFF1A2233u);
            draw_outline_argb(buf, kSideW, kSideH, 68 + b * 24, 292, 20, 10, kColBorder);
        }

        // Energy / Bomb Charge bar
        draw_text_argb(buf, kSideW, kSideH, 14, 314, tr(StrId::GadEnergy, lang), kColTextDim, 0, 1);
        fill_rect_argb(buf, kSideW, kSideH, 68, 314, 150, 10, 0xFF1A2233u);
        fill_rect_argb(buf, kSideW, kSideH, 68, 314, (150 * tel.energy_pct) / 100, 10,
                       (tel.energy_pct >= 100) ? kColAccent : kColGreen);
        draw_outline_argb(buf, kSideW, kSideH, 68, 314, 150, 10, kColBorder);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 254, "DDP2 POWER: 4 LEVELS", kColText, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 270, "Start LV1 -> +3 'P' = MAX", kColCyan, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 288, "Lives, Bombs & Energy", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 304, "display live during play!", kColTextDim, 0, 1);
    }

    // Card 3: Active Savestate Slot & QoL Controls (y: 344..472)
    fill_rect_argb(buf, kSideW, kSideH, 8, 344, kSideW - 16, 128, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 344, kSideW - 16, 128, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 344, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 348, tr(StrId::GadSavestatePractice, lang), kColAccent, 0, 1);

    char slot_hdr[48];
    std::snprintf(slot_hdr, sizeof(slot_hdr), "ACTIVE SLOT: %d", active_slot);
    fill_rect_argb(buf, kSideW, kSideH, 14, 366, kSideW - 28, 32, kColRowSel);
    draw_outline_argb(buf, kSideW, kSideH, 14, 366, kSideW - 28, 32, kColAccent);
    draw_text_argb(buf, kSideW, kSideH, 20, 371, slot_hdr, kColTitle, 0, 1);
    if (active_slot_meta.exists) {
        draw_text_argb(buf, kSideW, kSideH, 148, 371, "[SAVED]", kColGreen, 0, 1);
        char sdet[48];
        std::snprintf(sdet, sizeof(sdet), "F:%llu  %s",
                      static_cast<unsigned long long>(active_slot_meta.frame_count),
                      active_slot_meta.timestamp_str.c_str());
        draw_text_argb(buf, kSideW, kSideH, 20, 384, sdet, kColCyan, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 148, 371, "[EMPTY]", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 20, 384, "Press F1/L3 or ESC Menu", kColTextDim, 0, 1);
    }

    char q1[64], q2[64];
    std::snprintf(q1, sizeof(q1), "SPEED: %-4s   AUTO: %-4s",
                  practice_speed_short(spd), autofire_rate_short(af));
    std::snprintf(q2, sizeof(q2), "HB:%-3s  CRT:%-3s  INT:%-3s",
                  hitbox ? "ON" : "OFF",
                  (crt == ScanlineMode::Off) ? "OFF" : (crt == ScanlineMode::Subtle ? "25%" : "50%"),
                  integer_scale ? "ON" : "FIT");
    draw_text_argb(buf, kSideW, kSideH, 14, 406, q1, kColText, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 420, q2, kColCyan, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 439, "ESC/P: Tactical Pause Menu", kColTitle, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 453, "F1/L3 Save  F9/R3 Load", kColTextDim, 0, 1);
}

// ============================================================================
// M2 ShotTriggers-Style Right Sidebar (240x480)
// ============================================================================
void render_right_gadget_panel(uint32_t* buf, const Ddp2LiveTelemetry& tel,
                               const Ddp2StageRecords& rec, const hw::PgmInputState& in,
                               bool rapid_active, int volume_percent, bool muted,
                               int now_playing_track, DifficultyMode diff_mode,
                               GameDifficulty diff, UiLanguage lang) {
    std::fill(buf, buf + static_cast<size_t>(kSideW) * kSideH, kColBg);
    draw_outline_argb(buf, kSideW, kSideH, 0, 0, kSideW, kSideH, kColBorder);

    // Card 1: Boss / Midboss Vitality Meter (y: 8..112)
    fill_rect_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 104, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 104, tel.boss_active ? kColRed : kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 8, kSideW - 16, 16, kColPanelAlt);
    char boss_hdr_buf[48];
    const char* boss_hdr = tr(StrId::GadBossVitality, lang);
    if (tel.boss_active) {
        if (tel.boss_is_stage_boss) {
            if (tel.boss_phase >= 2) {
                std::snprintf(boss_hdr_buf, sizeof(boss_hdr_buf), "STAGE BOSS [PH %d]", tel.boss_phase);
                boss_hdr = boss_hdr_buf;
            } else {
                boss_hdr = "STAGE BOSS VITALITY";
            }
        } else {
            boss_hdr = "MIDBOSS VITALITY";
        }
    }
    draw_text_argb(buf, kSideW, kSideH, 14, 12, boss_hdr,
                   tel.boss_active ? kColRed : kColAccent, 0, 1);

    constexpr int kSegs = 20;
    const int lit_segs = tel.boss_active ? ((tel.boss_hp_pct * kSegs + 99) / 100) : 0;
    for (int i = 0; i < kSegs; ++i) {
        const int sx = 14 + i * 10;
        const bool lit = (i < lit_segs);
        const uint32_t col = (tel.boss_hp_pct <= 25) ? kColRed
                           : (tel.boss_hp_pct <= 60) ? kColAccent : kColGreen;
        fill_rect_argb(buf, kSideW, kSideH, sx, 32, 8, 26, lit ? col : 0xFF1A2233u);
    }
    draw_outline_argb(buf, kSideW, kSideH, 12, 30, 204, 30, kColBorder);

    if (tel.boss_active) {
        char btxt[64];
        std::snprintf(btxt, sizeof(btxt), "VITALITY: %3d%% (%d/%d)",
                      tel.boss_hp_pct, tel.boss_hp, tel.boss_max_hp);
        draw_text_argb(buf, kSideW, kSideH, 14, 68, btxt,
                       (tel.boss_hp_pct <= 25) ? kColRed : kColTitle, 0, 1);
        char stxt[64];
        uint32_t scol = kColGreen;
        if (tel.boss_hp <= 0) {
            std::snprintf(stxt, sizeof(stxt), "PHASE TRANSITION...");
            scol = kColAccent;
        } else if (tel.boss_hp_pct <= 20) {
            std::snprintf(stxt, sizeof(stxt), "WARNING: ALMOST DESTROYED!");
            scol = kColRed;
        } else if (tel.boss_parts_alive > 0) {
            std::snprintf(stxt, sizeof(stxt), "CORE LOCKED  (PARTS: %d)", tel.boss_parts_alive);
        } else {
            std::snprintf(stxt, sizeof(stxt), "ENGAGING TARGET...");
        }
        draw_text_argb(buf, kSideW, kSideH, 14, 84, stxt, scol, 0, 1);
    } else if (tel.ram_calibrated) {
        draw_text_argb(buf, kSideW, kSideH, 14, 70, "STANDBY - NO BOSS ACTIVE", kColTextDim, 0, 1);
        draw_text_argb(buf, kSideW, kSideH, 14, 86, "Auto-locks on Mid/End Boss", kColCyan, 0, 1);
    } else {
        draw_text_argb(buf, kSideW, kSideH, 14, 70, "BOSS HP METER STANDBY", kColTitle, 0, 1);
    }

    // Card 2: 7-Stage Progress & Per-Stage Personal Bests (y: 118..302)
    fill_rect_argb(buf, kSideW, kSideH, 8, 118, kSideW - 16, 184, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 118, kSideW - 16, 184, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 118, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 122, tr(StrId::GadStageLadder, lang), kColAccent, 0, 1);
    {
        char dtag[32];
        std::snprintf(dtag, sizeof(dtag), "[%s:%s]",
                      difficulty_mode_short(diff_mode), difficulty_short(diff));
        const int tw = measure_text_argb(dtag, 1);
        draw_text_argb(buf, kSideW, kSideH, std::max(130, kSideW - 12 - tw), 122, dtag, kColCyan, 0, 1);
    }

    for (int st = 1; st <= 7; ++st) {
        const int ry = 138 + (st - 1) * 23;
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

    // Card 3: Live Arcade Input Monitor + Live "Now Playing" Soundtrack Ticker (y: 308..472)
    fill_rect_argb(buf, kSideW, kSideH, 8, 308, kSideW - 16, 164, kColPanel);
    draw_outline_argb(buf, kSideW, kSideH, 8, 308, kSideW - 16, 164, kColBorder);
    fill_rect_argb(buf, kSideW, kSideH, 8, 308, kSideW - 16, 16, kColPanelAlt);
    draw_text_argb(buf, kSideW, kSideH, 14, 312, tr(StrId::GadInputMonitor, lang), kColAccent, 0, 1);

    // 8-Way Arcade Stick Gate
    const int gx = 20, gy = 332;
    fill_rect_argb(buf, kSideW, kSideH, gx, gy, 54, 54, 0xFF0E1420u);
    draw_outline_argb(buf, kSideW, kSideH, gx, gy, 54, 54, kColBorder);
    const uint32_t d_off = 0xFF232E42u;
    fill_rect_argb(buf, kSideW, kSideH, gx + 20, gy + 4,  14, 14, in.p1_up    ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 20, gy + 36, 14, 14, in.p1_down  ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 4,  gy + 20, 14, 14, in.p1_left  ? kColAccent : d_off);
    fill_rect_argb(buf, kSideW, kSideH, gx + 36, gy + 20, 14, 14, in.p1_right ? kColAccent : d_off);
    const int dx = (in.p1_right ? 8 : 0) - (in.p1_left ? 8 : 0);
    const int dy = (in.p1_down  ? 8 : 0) - (in.p1_up   ? 8 : 0);
    fill_rect_argb(buf, kSideW, kSideH, gx + 21 + dx, gy + 21 + dy, 12, 12, kColRed);
    draw_outline_argb(buf, kSideW, kSideH, gx + 21 + dx, gy + 21 + dy, 12, 12, 0xFFFFFFFFu);

    auto draw_big_btn = [&](int bx, int by, const char* lbl, bool active, uint32_t col) {
        fill_rect_argb(buf, kSideW, kSideH, bx, by, 58, 22, active ? col : 0xFF1A2233u);
        draw_outline_argb(buf, kSideW, kSideH, bx, by, 58, 22, active ? 0xFFFFFFFFu : kColBorder);
        draw_text_argb(buf, kSideW, kSideH, bx + 6, by + 7, lbl, active ? 0xFF0A0E17u : kColTextDim, 0, 1);
    };
    draw_big_btn(88,  332, "A: SHOT", in.p1_b1, kColRed);
    draw_big_btn(156, 332, "B: BOMB", in.p1_b2, kColGreen);
    draw_big_btn(88,  362, "C: ENRG", in.p1_b3, kColCyan);
    draw_big_btn(156, 362, "R: AUTO", rapid_active, kColTitle);

    // Live "NOW PLAYING" Official Soundtrack Ticker (SCDC-00126)
    const auto& trk = soundtrack_catalog()[static_cast<size_t>(std::clamp(now_playing_track, 0, kSoundtrackCount - 1))];
    fill_rect_argb(buf, kSideW, kSideH, 14, 394, kSideW - 28, 36, 0xFF131B2Cu);
    draw_outline_argb(buf, kSideW, kSideH, 14, 394, kSideW - 28, 36, kColAccent);
    char np_hdr[48];
    std::snprintf(np_hdr, sizeof(np_hdr), "%s #%02d", tr(StrId::GadNowPlaying, lang), trk.track_num);
    draw_text_argb(buf, kSideW, kSideH, 20, 399, np_hdr, kColAccent, 0, 1);
    std::string np_title = soundtrack_display_title(now_playing_track, lang);
    if (lang != UiLanguage::Japanese && np_title.size() > 32u) {
        np_title = np_title.substr(0, 31) + ".";
    }
    draw_text_argb(buf, kSideW, kSideH, 20, 414, np_title, kColCyan, 0, 1);

    // Clean compact FPS / Volume & Shortcut Footer
    char ftxt[64];
    std::snprintf(ftxt, sizeof(ftxt), "FPS:%4.1f     VOL:%s",
                  tel.fps,
                  muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
    draw_text_argb(buf, kSideW, kSideH, 14, 439, ftxt, kColText, 0, 1);
    draw_text_argb(buf, kSideW, kSideH, 14, 454, "ESC:Menu  U:HD  Alt+Ent:Full", kColTextDim, 0, 1);
}

constexpr int kOpActionCount = 10;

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

    void merge_into(hw::PgmInputState& in, bool& rapid_fire_held, const InputRemapConfig& remap) const {
        constexpr int16_t kDeadzone = 8000;
        auto pad_pressed = [&](BindableAction a) -> bool {
            const auto& b = remap.binding(a);
            if (controller && b.pad_button >= 0 && b.pad_button < SDL_CONTROLLER_BUTTON_MAX) {
                if (SDL_GameControllerGetButton(controller, static_cast<SDL_GameControllerButton>(b.pad_button))) {
                    return true;
                }
            }
            if (!controller && joystick && b.raw_joy_button >= 0 && b.raw_joy_button < SDL_JoystickNumButtons(joystick)) {
                if (SDL_JoystickGetButton(joystick, b.raw_joy_button)) {
                    return true;
                }
            }
            return false;
        };

        if (controller) {
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            const int16_t rt = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
            if (ly < -kDeadzone) in.p1_up    = true;
            if (ly >  kDeadzone) in.p1_down  = true;
            if (lx < -kDeadzone) in.p1_left  = true;
            if (lx >  kDeadzone) in.p1_right = true;
            if (rt > 10000)      rapid_fire_held = true;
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
        }

        if (pad_pressed(BindableAction::Up))      in.p1_up = true;
        if (pad_pressed(BindableAction::Down))    in.p1_down = true;
        if (pad_pressed(BindableAction::Left))    in.p1_left = true;
        if (pad_pressed(BindableAction::Right))   in.p1_right = true;
        if (pad_pressed(BindableAction::ShotA))   in.p1_b1 = true;
        if (pad_pressed(BindableAction::BombB))   in.p1_b2 = true;
        if (pad_pressed(BindableAction::RapidC))  rapid_fire_held = true;
        if (pad_pressed(BindableAction::OptionD)) { in.p1_b3 = true; in.p1_b4 = true; }
        if (pad_pressed(BindableAction::Start))   in.p1_start = true;
        if (pad_pressed(BindableAction::Coin))    in.coin1 = true;
    }
};

void update_inputs_from_keyboard(hw::PgmInputState& in, bool& rapid_fire_held,
                                 const uint8_t* keys, const InputRemapConfig& remap) {
    auto key_down = [&](BindableAction a) -> bool {
        const auto& b = remap.binding(a);
        if (b.key_primary >= 0 && b.key_primary < SDL_NUM_SCANCODES && keys[b.key_primary]) return true;
        if (b.key_secondary >= 0 && b.key_secondary < SDL_NUM_SCANCODES && keys[b.key_secondary]) return true;
        return false;
    };

    in.p1_up    = key_down(BindableAction::Up);
    in.p1_down  = key_down(BindableAction::Down);
    in.p1_left  = key_down(BindableAction::Left);
    in.p1_right = key_down(BindableAction::Right);

    in.p1_b1    = key_down(BindableAction::ShotA) || keys[SDL_SCANCODE_SPACE];
    in.p1_b2    = key_down(BindableAction::BombB);
    in.p1_b3    = key_down(BindableAction::OptionD);
    in.p1_b4    = key_down(BindableAction::OptionD);
    rapid_fire_held = key_down(BindableAction::RapidC);

    in.p1_start = key_down(BindableAction::Start);
    in.p2_start = keys[SDL_SCANCODE_2];
    in.coin1    = key_down(BindableAction::Coin);
    in.coin2    = keys[SDL_SCANCODE_6];

    in.test_btn    = false;
    in.service_btn = keys[SDL_SCANCODE_9];
}

} // namespace

ShellApp::ShellApp(const LoadedRomSet& roms, const ShellConfig& config)
    : roms_(roms),
      config_(config),
      tate_mode_(config.tate_mode),
      tate_rotation_(config.tate_rotation),
      integer_scaling_(config.integer_scaling),
      fullscreen_(config.fullscreen),
      display_zoom_percent_(std::clamp(config.display_zoom_percent, 75, 150)),
      arcade_aspect_(config.arcade_aspect),
      side_gadgets_(config.side_gadgets),
      gfx_filter_(config.gfx_filter),
      scanlines_(config.scanlines),
      autofire_rate_(config.autofire_rate),
      difficulty_(config.difficulty),
      difficulty_mode_(config.difficulty_mode),
      starting_lives_(std::clamp(config.starting_lives, 1, 5)),
      extend_mode_(config.extend_mode),
      unlock_stage7_tlb_(config.unlock_stage7_tlb),
      language_(config.language),
      hitbox_overlay_(config.hitbox_overlay),
      show_hud_(config.show_hud),
      muted_(!config.enable_audio),
      volume_percent_(std::clamp(config.volume_percent, 0, 100)),
      scale_(std::clamp(config.scale, 1, 4)),
      input_remap_(config.input_remap) {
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
    lc.tate_rotation = tate_rotation_;
    lc.scale = scale_;
    lc.fullscreen = fullscreen_;
    lc.display_zoom_percent = std::clamp(display_zoom_percent_, 75, 150);
    lc.arcade_aspect = arcade_aspect_;
    lc.side_gadgets = side_gadgets_;
    lc.integer_scaling = integer_scaling_;
    lc.gfx_filter = gfx_filter_;
    lc.scanlines = scanlines_;
    lc.autofire_rate = autofire_rate_;
    lc.difficulty = difficulty_;
    lc.difficulty_mode = difficulty_mode_;
    lc.starting_lives = std::clamp(starting_lives_, 1, 5);
    lc.extend_mode = extend_mode_;
    lc.unlock_stage7_tlb = unlock_stage7_tlb_;
    lc.language = language_;
    lc.hitbox_overlay = hitbox_overlay_;
    lc.enable_audio = !muted_;
    lc.volume_percent = volume_percent_;
    lc.show_hud = show_hud_;
    lc.freeplay = machine_.inputs().dip_freeplay;
    lc.dip_music_on = !machine_.inputs().dip_music_off;
    lc.dip_voice_on = !machine_.inputs().dip_voice_off;
    lc.input_remap = input_remap_;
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
    if (SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(
            const_cast<uint8_t*>(kAppIconRgba), kAppIconWidth, kAppIconHeight,
            32, kAppIconWidth * 4,
            0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u)) {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }

    // Use accelerated renderer without VSync so our precision 59.1856 Hz arcade clock
    // never fights a 60 Hz monitor VSync boundary (eliminates 30/45/60 FPS bouncing).
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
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

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Texture* tex_land = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kWidth, hw::Igs023Video::kHeight
    );
    SDL_Texture* tex_tate = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kHeight, hw::Igs023Video::kWidth
    );
    SDL_Texture* tex_land_2x = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kWidth * 2, hw::Igs023Video::kHeight * 2
    );
    SDL_Texture* tex_tate_2x = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kHeight * 2, hw::Igs023Video::kWidth * 2
    );
    // Sharp Bilinear uses GPU linear filtering on top of a crisp 2x pixel-doubled texture
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Texture* tex_land_2x_lin = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kWidth * 2, hw::Igs023Video::kHeight * 2
    );
    SDL_Texture* tex_tate_2x_lin = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kHeight * 2, hw::Igs023Video::kWidth * 2
    );
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Texture* tex_left_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_right_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_pause = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kMenuW, kMenuH
    );
    SDL_Texture* tex_pause_v2 = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        ui::kPauseCanvasW, ui::kPauseCanvasH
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

    // Initialize M2 Telemetry, Stage PB Tracker, Gameplay Rules Engine, Scoreboard & Caches
    const std::filesystem::path data_dir = !config_.rom_dir.empty()
        ? config_.rom_dir
        : (!config_.nvram_path.empty() ? config_.nvram_path.parent_path() : std::filesystem::path("."));
    const std::filesystem::path practice_dir = !config_.practice_dir.empty()
        ? config_.practice_dir : (data_dir / "practice");
    const std::filesystem::path replays_dir = !config_.replays_dir.empty()
        ? config_.replays_dir : (data_dir / "replays");
    const std::filesystem::path scoreboard_path = data_dir / (roms_.set_name + "_scoreboard.ini");

    Ddp2TelemetryTracker tracker;
    tracker.init(load_ddp2_ram_map(data_dir, roms_.version),
                 data_dir / (roms_.set_name + "_records.ini"),
                 difficulty_mode_, difficulty_);
    Ddp2GameplayRulesEngine rules_engine;
    rules_engine.reset();
    LocalScoreboard scoreboard;
    scoreboard.load(scoreboard_path);
    int jukebox_track = 3; // Default to Track 04: Awakening ~ NIGHTMARE

    std::array<StateSlotMeta, 10> slot_metas{};
    auto refresh_all_slots = [&]() {
        for (int s = 0; s < 10; ++s) {
            inspect_state_slot(slot_path(s), slot_metas[static_cast<size_t>(s)]);
        }
    };
    refresh_all_slots();

    std::array<PracticePresetStatus, kPracticePresetCount> practice_presets =
        scan_practice_presets(practice_dir, roms_.set_name);
    std::vector<ReplaySummary> saved_replays = scan_replays(replays_dir);
    ReplayRecorder replay_recorder;
    ReplayPlayer   replay_player;
    PracticeModifiers practice_mods{};
    int active_practice_preset = -1;

    auto refresh_practice_and_replays = [&]() {
        practice_presets = scan_practice_presets(practice_dir, roms_.set_name);
        saved_replays = scan_replays(replays_dir);
    };

    std::vector<uint32_t> display_buf(static_cast<size_t>(hw::Igs023Video::kWidth) * hw::Igs023Video::kHeight);
    std::vector<uint32_t> filtered_buf(static_cast<size_t>(hw::Igs023Video::kWidth * 2) * (hw::Igs023Video::kHeight * 2));
    std::vector<uint32_t> left_side_buf(static_cast<size_t>(kSideW) * kSideH);
    std::vector<uint32_t> right_side_buf(static_cast<size_t>(kSideW) * kSideH);
    std::vector<uint32_t> pause_buf(static_cast<size_t>(kMenuW) * kMenuH);
    std::vector<uint32_t> pause_v2_buf(static_cast<size_t>(ui::kPauseCanvasW) * ui::kPauseCanvasH);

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
        toast_until_ms = SDL_GetTicks() + 2000u;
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
            replay_player.stop();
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

    auto do_clear_state_slot = [&](int slot) {
        std::error_code ec;
        const auto p = slot_path(slot);
        if (std::filesystem::remove(p, ec)) {
            inspect_state_slot(p, slot_metas[static_cast<size_t>(slot)]);
            show_toast("CLEARED STATE SLOT " + std::to_string(slot), kColAccent);
        }
    };

    auto do_practice_restart = [&]() {
        if (active_practice_preset >= 0 && active_practice_preset < kPracticePresetCount) {
            if (load_practice_preset(machine_, practice_dir, roms_.set_name, active_practice_preset)) {
                replay_player.stop();
                audio_ring.clear();
                autofire_gen.reset();
                next_frame_tick = SDL_GetPerformanceCounter();
                show_toast(std::string("PRACTICE RESTART: ") +
                           practice_preset_catalog()[static_cast<size_t>(active_practice_preset)].short_tag, kColCyan);
                return;
            }
        }
        do_load_state();
    };

    auto do_toggle_replay_record = [&]() {
        if (replay_recorder.is_recording()) {
            const std::time_t now_t = std::time(nullptr);
            std::tm tm_val{};
#ifdef _WIN32
            localtime_s(&tm_val, &now_t);
#else
            localtime_r(&now_t, &tm_val);
#endif
            char fname[96];
            std::snprintf(fname, sizeof(fname), "%s_%04d%02d%02d_%02d%02d%02d.ddp2rep",
                          roms_.set_name.c_str(),
                          tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                          tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
            const auto out_path = replays_dir / fname;
            if (replay_recorder.stop_and_save(out_path, tracker.telemetry().score)) {
                refresh_practice_and_replays();
                show_toast(std::string("REPLAY SAVED: ") + fname, kColGreen);
            } else {
                show_toast("FAILED SAVING REPLAY", kColRed);
            }
        } else {
            replay_player.stop();
            if (replay_recorder.start(machine_, roms_.set_name, roms_.version, roms_.region)) {
                show_toast("RECORDING REPLAY STARTED", kColRed);
            } else {
                show_toast("FAILED STARTING REPLAY REC", kColRed);
            }
        }
    };

    // 6-Tab Pause Menu & Standalone Operator Menu state
    int pause_tab = ui::kPauseTabResume;
    int pause_cursor = 0;
    int practice_pane = 0;
    int practice_preset_cursor = 0;
    int practice_tool_cursor = 0;
    int about_page = 0;
    bool remapping_active = false;
    int remapping_action = 0;
    bool confirm_reset_bests = false;

    int op_sel = 0;      // 0..kOpActionCount-1
    int nv_snap_count = 0;
    std::string last_nv_snap;
    SDL_Rect pause_dst_rect{};
    SDL_Rect pause_v2_dst_rect{};
    MenuNavRepeater menu_nav;

    auto open_pause_menu = [&]() {
        operator_menu_open_ = false;
        pause_menu_open_ = true;
        remapping_active = false;
        confirm_reset_bests = false;
        paused_ = true;
        audio_ring.clear();
        refresh_all_slots();
        refresh_practice_and_replays();
        menu_nav.reset();
    };
    auto open_operator_menu = [&]() {
        pause_menu_open_ = false;
        remapping_active = false;
        confirm_reset_bests = false;
        operator_menu_open_ = true;
        paused_ = true;
        audio_ring.clear();
        menu_nav.reset();
    };
    auto close_all_menus = [&]() {
        pause_menu_open_ = false;
        operator_menu_open_ = false;
        remapping_active = false;
        confirm_reset_bests = false;
        paused_ = false;
        next_frame_tick = SDL_GetPerformanceCounter();
        menu_nav.reset();
    };

    bool running = true;
    int exit_code = kShellExitReturnToLauncher;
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

    auto pause_tab_row_count = [&](int tab) -> int {
        switch (tab) {
            case ui::kPauseTabResume:   return 8;
            case ui::kPauseTabStates:   return 10;
            case ui::kPauseTabPractice: return (practice_pane == 0)
                                                 ? kPracticePresetCount
                                                 : (6 + std::min<int>(5, static_cast<int>(saved_replays.size())));
            case ui::kPauseTabGame:     return 9; // Diff, Diff Mode, Lives, Extend, TLB, Lang, OST Track, Play Track, Reset Stage Bests
            case ui::kPauseTabDisplay:  return 11;
            case ui::kPauseTabControls: return 16; // Autofire + 14 actions + Reset Defaults
            default:                    return 1;
        }
    };

    auto switch_pause_tab = [&](int delta) {
        pause_tab = (pause_tab + delta + ui::kPauseTabCount) % ui::kPauseTabCount;
        pause_cursor = (pause_tab == ui::kPauseTabStates) ? state_slot_ : 0;
        remapping_active = false;
        confirm_reset_bests = false;
    };

    auto execute_pause_confirm = [&](int delta) {
        if (pause_tab == ui::kPauseTabResume) {
            switch (pause_cursor) {
                case 0: close_all_menus(); break;
                case 1: do_save_state(); break;
                case 2: if (do_load_state()) close_all_menus(); break;
                case 3:
                    practice_speed_ = static_cast<PracticeSpeed>((static_cast<int>(practice_speed_) + delta + 3) % 3);
                    show_toast(std::string("SPEED: ") + practice_speed_short(practice_speed_));
                    break;
                case 4: open_operator_menu(); break;
                case 5:
                    replay_player.stop();
                    machine_.reset();
                    rules_engine.reset();
                    audio_ring.clear();
                    autofire_gen.reset();
                    close_all_menus();
                    show_toast("MACHINE RESET", kColAccent);
                    break;
                case 6:
                    exit_code = kShellExitReturnToLauncher;
                    running = false;
                    break;
                case 7:
                    exit_code = kShellExitQuitToDesktop;
                    running = false;
                    break;
                default: break;
            }
        } else if (pause_tab == ui::kPauseTabStates) {
            state_slot_ = std::clamp(pause_cursor, 0, 9);
            if (slot_metas[static_cast<size_t>(state_slot_)].exists) {
                if (do_load_state()) close_all_menus();
            } else {
                do_save_state();
            }
        } else if (pause_tab == ui::kPauseTabPractice) {
            if (practice_pane == 0) {
                const int pid = std::clamp(practice_preset_cursor, 0, kPracticePresetCount - 1);
                if (practice_presets[static_cast<size_t>(pid)].captured) {
                    if (load_practice_preset(machine_, practice_dir, roms_.set_name, pid)) {
                        active_practice_preset = pid;
                        replay_player.stop();
                        audio_ring.clear();
                        autofire_gen.reset();
                        close_all_menus();
                        show_toast(std::string("WARPED TO: ") + practice_preset_catalog()[static_cast<size_t>(pid)].title, kColCyan);
                    }
                } else {
                    show_toast("EMPTY SLOT - Reach this stage/boss in-game, then press [S / X] to bookmark!", kColAccent);
                }
            } else {
                if (practice_tool_cursor == 0) {
                    do_toggle_replay_record();
                } else if (practice_tool_cursor == 1) {
                    if (replay_player.is_playing()) {
                        replay_player.stop();
                        show_toast("REPLAY PLAYBACK STOPPED", kColAccent);
                    } else {
                        practice_apply_max_power(machine_);
                        show_toast("SHOT POWER SET TO LV 4 (MAX)", kColGreen);
                    }
                } else if (practice_tool_cursor == 2) {
                    practice_refill_bombs_and_energy(machine_);
                    show_toast("BOMBS (5) & ENERGY GAUGE REFILLED", kColCyan);
                } else if (practice_tool_cursor == 3) {
                    practice_apply_full_lives(machine_);
                    show_toast("LIVES SET TO 5 (PRACTICE)", kColGreen);
                } else if (practice_tool_cursor == 4) {
                    practice_mods.invincible_drill = !practice_mods.invincible_drill;
                    show_toast(practice_mods.invincible_drill ? "INVINCIBLE DRILL: ON" : "INVINCIBLE DRILL: OFF",
                               practice_mods.invincible_drill ? kColAccent : kColTitle);
                } else if (practice_tool_cursor == 5) {
                    practice_speed_ = static_cast<PracticeSpeed>((static_cast<int>(practice_speed_) + delta + 3) % 3);
                    show_toast(std::string("SPEED: ") + practice_speed_short(practice_speed_));
                } else {
                    const int ridx = practice_tool_cursor - 6;
                    if (ridx >= 0 && ridx < static_cast<int>(saved_replays.size())) {
                        std::string err;
                        if (replay_player.load_and_start(saved_replays[static_cast<size_t>(ridx)].path, machine_, &err)) {
                            replay_recorder.cancel();
                            audio_ring.clear();
                            autofire_gen.reset();
                            close_all_menus();
                            show_toast("PLAYING REPLAY: " + saved_replays[static_cast<size_t>(ridx)].filename, kColCyan);
                        } else {
                            show_toast("REPLAY ERROR: " + err, kColRed);
                        }
                    }
                }
            }
        } else if (pause_tab == ui::kPauseTabGame) {
            if (pause_cursor != 8) {
                confirm_reset_bests = false;
            }
            switch (pause_cursor) {
                case 0:
                    difficulty_ = static_cast<GameDifficulty>((static_cast<int>(difficulty_) + delta + 4) % 4);
                    tracker.set_difficulty_bucket(difficulty_mode_, difficulty_);
                    show_toast(std::string("DIFFICULTY: ") + difficulty_name(difficulty_), kColAccent);
                    break;
                case 1:
                    difficulty_mode_ = static_cast<DifficultyMode>((static_cast<int>(difficulty_mode_) + delta + 3) % 3);
                    tracker.set_difficulty_bucket(difficulty_mode_, difficulty_);
                    show_toast(std::string("DIFFICULTY MODE: ") + difficulty_mode_name(difficulty_mode_), kColCyan);
                    break;
                case 2:
                    starting_lives_ = ((starting_lives_ - 1 + delta + 5) % 5) + 1;
                    show_toast("STARTING LIVES: " + std::to_string(starting_lives_) + " SHIPS", kColCyan);
                    break;
                case 3:
                    extend_mode_ = static_cast<ExtendMode>((static_cast<int>(extend_mode_) + delta + 6) % 6);
                    show_toast(std::string("BONUS EXTEND: ") + extend_mode_name(extend_mode_), kColGreen);
                    break;
                case 4:
                    unlock_stage7_tlb_ = !unlock_stage7_tlb_;
                    show_toast(unlock_stage7_tlb_ ? "STAGE 7 HIBACHI UNLOCK: ON" : "STAGE 7 HIBACHI UNLOCK: OFF",
                               unlock_stage7_tlb_ ? kColAccent : kColTitle);
                    break;
                case 5:
                    language_ = static_cast<UiLanguage>((static_cast<int>(language_) + delta + 6) % 6);
                    show_toast(std::string("LANGUAGE: ") + ui_language_name(language_), kColCyan);
                    break;
                case 6:
                    jukebox_track = (jukebox_track + delta + kSoundtrackCount) % kSoundtrackCount;
                    break;
                case 7: {
                    const auto& trk = soundtrack_catalog()[static_cast<size_t>(jukebox_track)];
                    machine_.sound().m68k_latch_write(0, trk.pgm_cmd_hint);
                    machine_.sound().run_z80_cycles(512);
                    show_toast("JUKEBOX TRIGGER: TRK " + std::to_string(trk.track_num) + " - " + trk.title_en, kColCyan);
                    break;
                }
                case 8: {
                    if (!confirm_reset_bests) {
                        confirm_reset_bests = true;
                        show_toast("PRESS AGAIN TO RESET STAGE BESTS!", kColRed);
                    } else {
                        confirm_reset_bests = false;
                        tracker.reset_current_records();
                        char rmsg[64];
                        std::snprintf(rmsg, sizeof(rmsg), "STAGE BESTS RESET [%s:%s]!",
                                      difficulty_mode_short(difficulty_mode_), difficulty_short(difficulty_));
                        show_toast(rmsg, kColGreen);
                    }
                    break;
                }
                default: break;
            }
            save_live_config();
        } else if (pause_tab == ui::kPauseTabDisplay) {
            switch (pause_cursor) {
                case 0: toggle_fullscreen(); break;
                case 1:
                    tate_mode_ = !tate_mode_;
                    if (!fullscreen_) {
                        compute_window_dims(win_w, win_h);
                        SDL_SetWindowSize(window, win_w, win_h);
                    }
                    show_toast(tate_mode_ ? "DISPLAY: TATE" : "DISPLAY: LANDSCAPE");
                    break;
                case 2:
                    tate_rotation_ = (tate_rotation_ == TateRotation::Ccw270) ? TateRotation::Cw90 : TateRotation::Ccw270;
                    show_toast(std::string("TATE ROTATION: ") + tate_rotation_name(tate_rotation_), kColCyan);
                    break;
                case 3:
                    arcade_aspect_ = !arcade_aspect_;
                    show_toast(arcade_aspect_ ? "ASPECT: 3:4 ARCADE CRT" : "ASPECT: 1:2 RAW PIXEL");
                    break;
                case 4:
                    display_zoom_percent_ = std::clamp(display_zoom_percent_ + delta, 75, 150);
                    show_toast("SCREEN SIZE: " + std::to_string(display_zoom_percent_) + "%");
                    break;
                case 5:
                    gfx_filter_ = static_cast<GraphicsFilter>((static_cast<int>(gfx_filter_) + delta + 5) % 5);
                    show_toast(std::string("FILTER: ") + graphics_filter_name(gfx_filter_), kColCyan);
                    break;
                case 6:
                    scanlines_ = static_cast<ScanlineMode>((static_cast<int>(scanlines_) + delta + 3) % 3);
                    show_toast(std::string("SCANLINES: ") + scanline_mode_name(scanlines_));
                    break;
                case 7:
                    integer_scaling_ = !integer_scaling_;
                    show_toast(integer_scaling_ ? "INTEGER SCALING: ON" : "INTEGER SCALING: OFF");
                    break;
                case 8:
                    side_gadgets_ = !side_gadgets_;
                    show_toast(side_gadgets_ ? "M2 SIDE GADGETS: ON" : "M2 SIDE GADGETS: OFF");
                    break;
                case 9:
                    hitbox_overlay_ = !hitbox_overlay_;
                    show_toast(hitbox_overlay_ ? "HITBOX OVERLAY: ON" : "HITBOX OVERLAY: OFF");
                    break;
                case 10: {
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
                default: break;
            }
            save_live_config();
        } else if (pause_tab == ui::kPauseTabControls) {
            if (pause_cursor == 0) {
                autofire_rate_ = static_cast<AutofireRate>((static_cast<int>(autofire_rate_) + delta + 5) % 5);
                autofire_gen.reset();
                save_live_config();
                show_toast(std::string("AUTOFIRE: ") + autofire_rate_name(autofire_rate_));
            } else if (pause_cursor >= 1 && pause_cursor <= static_cast<int>(kBindableActionCount)) {
                remapping_active = true;
                remapping_action = pause_cursor - 1;
            } else if (pause_cursor == static_cast<int>(kBindableActionCount) + 1) {
                input_remap_.reset_defaults();
                save_live_config();
                show_toast("CONTROLS RESET TO DEFAULTS", kColGreen);
            }
        } else if (pause_tab == ui::kPauseTabAbout) {
            about_page = (about_page + delta + ui::kAboutPageCount) % ui::kAboutPageCount;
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
        if (remapping_active) return;
        if (pause_tab == ui::kPauseTabAbout) {
            if (dx < 0) about_page = (about_page + ui::kAboutPageCount - 1) % ui::kAboutPageCount;
            else if (dx > 0) about_page = (about_page + 1) % ui::kAboutPageCount;
            return;
        }
        if (pause_tab == ui::kPauseTabPractice) {
            if (dx < 0) {
                if (practice_pane == 1 && practice_tool_cursor == 5) execute_pause_confirm(-1);
                else practice_pane = 0;
            } else if (dx > 0) {
                if (practice_pane == 1 && practice_tool_cursor == 5) execute_pause_confirm(+1);
                else practice_pane = 1;
            } else if (dy != 0) {
                if (practice_pane == 0) {
                    practice_preset_cursor = (practice_preset_cursor + dy + kPracticePresetCount) % kPracticePresetCount;
                } else {
                    const int n = pause_tab_row_count(ui::kPauseTabPractice);
                    practice_tool_cursor = (practice_tool_cursor + dy + n) % n;
                }
            }
            return;
        }
        if (pause_tab == ui::kPauseTabStates) {
            if (dx != 0) {
                pause_cursor = (pause_cursor + 5) % 10;
            } else if (dy != 0) {
                pause_cursor = (pause_cursor + dy + 10) % 10;
            }
            state_slot_ = pause_cursor;
            return;
        }
        const int n = pause_tab_row_count(pause_tab);
        if (dy != 0) {
            pause_cursor = (pause_cursor + dy + n) % n;
            confirm_reset_bests = false;
        } else if (dx != 0) {
            if (pause_tab == ui::kPauseTabDisplay ||
                (pause_tab == ui::kPauseTabGame && pause_cursor < 7) ||
                (pause_tab == ui::kPauseTabResume && pause_cursor == 3) ||
                (pause_tab == ui::kPauseTabControls && pause_cursor == 0)) {
                execute_pause_confirm(dx);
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

        // Compute centered Operator Menu & 6-Tab Pause Menu rects for crisp rendering + mouse hit-testing
        {
            const double ma = static_cast<double>(kMenuW) / static_cast<double>(kMenuH);
            const int max_w = static_cast<int>(cur_w * 0.90);
            const int max_h = static_cast<int>(cur_h * 0.90);
            int mw = std::min(kMenuW * 2, max_w);
            int mh = static_cast<int>(mw / ma + 0.5);
            if (mh > max_h) { mh = max_h; mw = static_cast<int>(mh * ma + 0.5); }
            pause_dst_rect = { (cur_w - mw) / 2, (cur_h - mh) / 2, mw, mh };

            const double va = static_cast<double>(ui::kPauseCanvasW) / static_cast<double>(ui::kPauseCanvasH);
            int vw = std::min(static_cast<int>(cur_w * 0.94), ui::kPauseCanvasW * 2);
            int vh = static_cast<int>(vw / va + 0.5);
            if (vh > static_cast<int>(cur_h * 0.94)) {
                vh = static_cast<int>(cur_h * 0.94);
                vw = static_cast<int>(vh * va + 0.5);
            }
            pause_v2_dst_rect = { (cur_w - vw) / 2, (cur_h - vh) / 2, vw, vh };
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                exit_code = kShellExitQuitToDesktop;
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
                // 6-Tab Bee Storm Tactical Pause Menu + Live Controls Remapper
                // ============================================================
                if (remapping_active) {
                    const auto act = static_cast<BindableAction>(
                        std::clamp(remapping_action, 0, static_cast<int>(kBindableActionCount) - 1));
                    if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                        if (ev.key.keysym.sym == SDLK_ESCAPE) {
                            remapping_active = false;
                            show_toast("REMAP CANCELLED");
                        } else {
                            input_remap_.binding(act).key_primary = static_cast<int>(ev.key.keysym.scancode);
                            remapping_active = false;
                            save_live_config();
                            show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                       scancode_display_name(input_remap_.binding(act).key_primary), kColGreen);
                        }
                    } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                        input_remap_.binding(act).pad_button = static_cast<int>(ev.cbutton.button);
                        remapping_active = false;
                        save_live_config();
                        show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                   pad_button_display_name(input_remap_.binding(act).pad_button), kColGreen);
                    } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                        input_remap_.binding(act).raw_joy_button = static_cast<int>(ev.jbutton.button);
                        remapping_active = false;
                        save_live_config();
                        show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                   raw_joy_button_display_name(input_remap_.binding(act).raw_joy_button), kColGreen);
                    }
                    continue;
                }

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
                        case SDLK_q:
                            switch_pause_tab(-1);
                            break;
                        case SDLK_e:
                            switch_pause_tab(+1);
                            break;
                        case SDLK_TAB:
                            if (pause_tab == ui::kPauseTabPractice) practice_pane = 1 - practice_pane;
                            else switch_pause_tab(+1);
                            break;
                        case SDLK_UP:
                        case SDLK_w:
                            pause_nav_dir(0, -1);
                            break;
                        case SDLK_DOWN:
                            pause_nav_dir(0, +1);
                            break;
                        case SDLK_s:
                            if (pause_tab == ui::kPauseTabStates) {
                                state_slot_ = std::clamp(pause_cursor, 0, 9);
                                do_save_state();
                            } else if (pause_tab == ui::kPauseTabPractice && practice_pane == 0) {
                                const int pid = std::clamp(practice_preset_cursor, 0, kPracticePresetCount - 1);
                                if (capture_practice_preset(machine_, practice_dir, roms_.set_name, pid)) {
                                    active_practice_preset = pid;
                                    refresh_practice_and_replays();
                                    show_toast(std::string("CAPTURED PRESET: ") + practice_preset_catalog()[static_cast<size_t>(pid)].short_tag, kColGreen);
                                }
                            } else {
                                pause_nav_dir(0, +1);
                            }
                            break;
                        case SDLK_LEFT:
                        case SDLK_a:
                            pause_nav_dir(-1, 0);
                            break;
                        case SDLK_RIGHT:
                        case SDLK_d:
                            pause_nav_dir(+1, 0);
                            break;
                        case SDLK_PAGEUP:
                            if (pause_tab == ui::kPauseTabDisplay && pause_cursor == 3) execute_pause_confirm(+5);
                            break;
                        case SDLK_PAGEDOWN:
                            if (pause_tab == ui::kPauseTabDisplay && pause_cursor == 3) execute_pause_confirm(-5);
                            break;
                        case SDLK_DELETE:
                        case SDLK_BACKSPACE:
                            if (pause_tab == ui::kPauseTabStates) {
                                do_clear_state_slot(std::clamp(pause_cursor, 0, 9));
                            } else if (pause_tab == ui::kPauseTabControls &&
                                       pause_cursor >= 1 && pause_cursor <= static_cast<int>(kBindableActionCount)) {
                                const auto act = static_cast<BindableAction>(pause_cursor - 1);
                                input_remap_.binding(act) = { -1, -1, -1, -1 };
                                save_live_config();
                                show_toast(std::string("CLEARED ") + bindable_action_name(act), kColAccent);
                            }
                            break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER:
                        case SDLK_SPACE:
                            execute_pause_confirm(+1);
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
                            if (pause_tab == ui::kPauseTabStates) pause_cursor = state_slot_;
                            break;
                        case SDLK_RIGHTBRACKET:
                            state_slot_ = (state_slot_ + 1) % 10;
                            if (pause_tab == ui::kPauseTabStates) pause_cursor = state_slot_;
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
                            switch_pause_tab(-1);
                            break;
                        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                            switch_pause_tab(+1);
                            break;
                        case SDL_CONTROLLER_BUTTON_X:
                            if (pause_tab == ui::kPauseTabStates) {
                                state_slot_ = std::clamp(pause_cursor, 0, 9);
                                do_save_state();
                            } else if (pause_tab == ui::kPauseTabPractice && practice_pane == 0) {
                                const int pid = std::clamp(practice_preset_cursor, 0, kPracticePresetCount - 1);
                                if (capture_practice_preset(machine_, practice_dir, roms_.set_name, pid)) {
                                    active_practice_preset = pid;
                                    refresh_practice_and_replays();
                                    show_toast(std::string("CAPTURED PRESET: ") + practice_preset_catalog()[static_cast<size_t>(pid)].short_tag, kColGreen);
                                }
                            } else {
                                do_save_state();
                            }
                            break;
                        case SDL_CONTROLLER_BUTTON_Y:
                            if (pause_tab == ui::kPauseTabStates) {
                                do_clear_state_slot(std::clamp(pause_cursor, 0, 9));
                            } else if (pause_tab == ui::kPauseTabPractice) {
                                practice_pane = 1 - practice_pane;
                            } else if (pause_tab == ui::kPauseTabControls &&
                                       pause_cursor >= 1 && pause_cursor <= static_cast<int>(kBindableActionCount)) {
                                const auto act = static_cast<BindableAction>(pause_cursor - 1);
                                input_remap_.binding(act) = { -1, -1, -1, -1 };
                                save_live_config();
                                show_toast(std::string("CLEARED ") + bindable_action_name(act), kColAccent);
                            }
                            break;
                        case SDL_CONTROLLER_BUTTON_LEFTSTICK:
                            do_save_state();
                            break;
                        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
                            if (do_load_state()) close_all_menus();
                            break;
                        case SDL_CONTROLLER_BUTTON_A:
                        case SDL_CONTROLLER_BUTTON_START:
                            execute_pause_confirm(+1);
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                    switch (ev.jbutton.button) {
                        case 0:
                        case 7:
                        case 9:
                            execute_pause_confirm(+1);
                            break;
                        case 1:
                            close_all_menus();
                            break;
                        case 4:
                            switch_pause_tab(-1);
                            break;
                        case 5:
                            switch_pause_tab(+1);
                            break;
                        case 3:
                            if (pause_tab == ui::kPauseTabPractice && practice_pane == 0) {
                                const int pid = std::clamp(practice_preset_cursor, 0, kPracticePresetCount - 1);
                                if (capture_practice_preset(machine_, practice_dir, roms_.set_name, pid)) {
                                    active_practice_preset = pid;
                                    refresh_practice_and_replays();
                                    show_toast("CAPTURED PRESET", kColGreen);
                                }
                            } else {
                                do_save_state();
                            }
                            break;
                        default: break;
                    }
                } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    if (pause_v2_dst_rect.w > 0 && pause_v2_dst_rect.h > 0) {
                        const int mx = (ev.button.x - pause_v2_dst_rect.x) * ui::kPauseCanvasW / pause_v2_dst_rect.w;
                        const int my = (ev.button.y - pause_v2_dst_rect.y) * ui::kPauseCanvasH / pause_v2_dst_rect.h;
                        // Top 6-tab bar click (y: 60..92)
                        if (my >= 60 && my <= 92 && mx >= 54 && mx <= ui::kPauseCanvasW - 54) {
                            const int tw = (ui::kPauseCanvasW - 108) / ui::kPauseTabCount;
                            const int target_tab = std::clamp((mx - 54) / tw, 0, ui::kPauseTabCount - 1);
                            pause_tab = target_tab;
                            pause_cursor = (pause_tab == ui::kPauseTabStates) ? state_slot_ : 0;
                            confirm_reset_bests = false;
                        } else if (pause_tab == ui::kPauseTabResume) {
                            if (mx >= 32 && mx < 484 && my >= 118 && my < 478) {
                                const int idx = (my - 118) / 45;
                                if (idx >= 0 && idx < 8) { pause_cursor = idx; execute_pause_confirm(+1); }
                            }
                        } else if (pause_tab == ui::kPauseTabGame) {
                            if (mx >= 30 && mx < 474 && my >= 134 && my < 449) {
                                const int idx = (my - 134) / 35;
                                if (idx >= 0 && idx < 9) {
                                    if (idx != pause_cursor) confirm_reset_bests = false;
                                    pause_cursor = idx;
                                    execute_pause_confirm((mx < 320 && idx < 7) ? -1 : +1);
                                }
                            }
                        } else if (pause_tab == ui::kPauseTabDisplay) {
                            if (mx >= 32 && mx < ui::kPauseCanvasW - 32 && my >= 114 && my < 488) {
                                const int idx = (my - 114) / 34;
                                if (idx >= 0 && idx < 11) {
                                    pause_cursor = idx;
                                    execute_pause_confirm((mx < ui::kPauseCanvasW / 2) ? -1 : +1);
                                }
                            }
                        } else if (pause_tab == ui::kPauseTabAbout) {
                            if (my >= 104 && my <= 138) {
                                pause_nav_dir((mx < ui::kPauseCanvasW / 2) ? -1 : +1, 0);
                            }
                        }
                    }
                }
            } else {
                // ============================================================
                // Live Gameplay Input & QoL Hotkeys
                // ============================================================
                if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    const int btn = static_cast<int>(ev.cbutton.button);
                    if (btn == input_remap_.binding(BindableAction::QuickSave).pad_button) {
                        do_save_state();
                    } else if (btn == input_remap_.binding(BindableAction::QuickLoad).pad_button) {
                        do_load_state();
                    } else if (btn == input_remap_.binding(BindableAction::PracticeRestart).pad_button) {
                        do_practice_restart();
                    } else if (btn == input_remap_.binding(BindableAction::PauseMenu).pad_button ||
                               ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) {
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
                    const int sc = static_cast<int>(ev.key.keysym.scancode);
                    auto matches_act = [&](BindableAction a) -> bool {
                        const auto& b = input_remap_.binding(a);
                        return (b.key_primary >= 0 && sc == b.key_primary) ||
                               (b.key_secondary >= 0 && sc == b.key_secondary);
                    };

                    if (matches_act(BindableAction::PauseMenu) || ev.key.keysym.sym == SDLK_F5) {
                        open_pause_menu();
                    } else if (matches_act(BindableAction::QuickSave)) {
                        do_save_state();
                    } else if (matches_act(BindableAction::QuickLoad)) {
                        do_load_state();
                    } else if (matches_act(BindableAction::PracticeRestart)) {
                        do_practice_restart();
                    } else switch (ev.key.keysym.sym) {
                        case SDLK_F2:
                            open_operator_menu();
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
                            replay_player.stop();
                            machine_.reset();
                            rules_engine.reset();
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
                            show_toast(tate_mode_
                                ? (std::string("DISPLAY: TATE (") + tate_rotation_name(tate_rotation_) + ")")
                                : "DISPLAY: LANDSCAPE");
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
                        case SDLK_u:
                            gfx_filter_ = static_cast<GraphicsFilter>((static_cast<uint8_t>(gfx_filter_) + 1u) % 5u);
                            save_live_config();
                            show_toast(std::string("HD FILTER: ") + graphics_filter_name(gfx_filter_), kColCyan);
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
        } else if (pause_menu_open_ && !remapping_active) {
            const uint32_t rep = (pause_tab == ui::kPauseTabDisplay && pause_cursor == 3) ? 65u : 135u;
            int dx = 0, dy = 0;
            menu_nav.poll(pad.controller, pad.joystick, rep, dx, dy);
            if (dx != 0 || dy != 0) pause_nav_dir(dx, dy);
        }

        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        bool rapid_fire_held = false;
        AutofireRate frame_af_rate = autofire_rate_;
        if (!pause_menu_open_ && !operator_menu_open_) {
            if (replay_player.is_playing()) {
                if (!replay_player.next_frame(machine_.inputs(), rapid_fire_held, frame_af_rate)) {
                    show_toast("REPLAY FINISHED", kColCyan);
                }
            } else {
                update_inputs_from_keyboard(machine_.inputs(), rapid_fire_held, keys, input_remap_);
                pad.merge_into(machine_.inputs(), rapid_fire_held, input_remap_);
                if (test_pulse_frames > 0) {
                    machine_.inputs().test_btn = true;
                    --test_pulse_frames;
                }
            }
        }

        if (!paused_ || step_one_frame) {
            const bool stepped = step_one_frame;
            step_one_frame = false;
            if (replay_recorder.is_recording() && !replay_player.is_playing()) {
                replay_recorder.record_frame(machine_.inputs(), rapid_fire_held, frame_af_rate);
            }
            if (autofire_gen.tick(rapid_fire_held, frame_af_rate)) {
                machine_.inputs().p1_b1 = true;
            }
            machine_.run_frame();
            if (!replay_player.is_playing() && !replay_recorder.is_recording()) {
                practice_tick_modifiers(machine_, practice_mods);
            }
            if (audio_dev != 0) {
                machine_.sound().mix_audio(frame_audio.data(), kAudioSamplesPerFrame);
                if (!stepped && practice_speed_ == PracticeSpeed::Full) {
                    audio_ring.push(frame_audio.data(), frame_audio.size());
                }
            }
            fps_frames++;
        }

        tracker.update(machine_, measured_fps, is_native);
        if (!paused_ && !replay_player.is_playing() && !replay_recorder.is_recording()) {
            const GameplayRuleConfig rcfg{ difficulty_, difficulty_mode_, starting_lives_, extend_mode_, unlock_stage7_tlb_ };
            const GameplayRuleEvent rev = rules_engine.tick(machine_, tracker.telemetry(), tracker.ram_map(), rcfg);
            if (rev.extend_awarded) {
                show_toast("1UP! BONUS EXTEND AWARDED! (" + std::to_string(rev.new_lives) + " SHIPS)", kColGreen);
            }
            if (rev.tlb_unlocked_bonus) {
                show_toast("STAGE 7 HIBACHI TLB QUALIFIED!", kColAccent);
            }
            if (rev.run_finished) {
                ScoreboardEntry se{};
                se.score = rev.finished_score;
                se.stage_reached = rev.finished_stage;
                se.cleared_1cc = rev.finished_1cc;
                se.cleared_tlb = rev.finished_tlb;
                se.difficulty = difficulty_;
                se.starting_lives = starting_lives_;
                se.extend_mode = extend_mode_;
                se.max_chain = rev.finished_max_chain;
                const int rank = scoreboard.record_run(se);
                scoreboard.save(scoreboard_path);
                if (rank > 0) {
                    show_toast("NEW TOP-10 SCORE (#" + std::to_string(rank) + ") SAVED!", kColGreen);
                }
            }
        }
        const UiLanguage resolved_lang = resolve_ui_language(language_, roms_.region);
        const int now_playing_track = resolve_now_playing_track(tracker.telemetry(),
                                                                machine_.sound().active_voices() > 0);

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

        const double zoom = static_cast<double>(std::clamp(display_zoom_percent_, 75, 150)) / 100.0;
        SDL_Rect dst_rect{};
        dst_rect.w = std::max(64, static_cast<int>(base_w * zoom + 0.5));
        dst_rect.h = std::max(64, static_cast<int>(base_h * zoom + 0.5));
        dst_rect.x = (cur_w - dst_rect.w) / 2;
        dst_rect.y = (cur_h - dst_rect.h) / 2;

        const int left_margin  = std::max(0, dst_rect.x);
        const int right_margin = std::max(0, cur_w - (dst_rect.x + dst_rect.w));
        const bool show_sidebars = side_gadgets_ && (left_margin >= 160) && (right_margin >= 160);

        // Prepare game framebuffer texture (supports 270 CCW & 90 CW TATE rotation)
        if (tate_mode_) {
            if (tate_rotation_ == TateRotation::Cw90) {
                rotate_90_cw(machine_.video().framebuffer_argb(), display_buf.data());
            } else {
                rotate_270_ccw(machine_.video().framebuffer_argb(), display_buf.data());
            }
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
                std::snprintf(line2, sizeof(line2), "S%d:%c AF:%-4s %s %s",
                              state_slot_,
                              slot_metas[static_cast<size_t>(state_slot_)].exists ? '*' : '-',
                              autofire_rate_short(autofire_rate_),
                              graphics_filter_short(gfx_filter_),
                              hitbox_overlay_ ? "HB" : "");
            } else {
                std::snprintf(line2, sizeof(line2), "SLOT:%d(%s) AF:%-4s FLT:%-7s SPR:%3d",
                              state_slot_,
                              slot_metas[static_cast<size_t>(state_slot_)].exists ? "SAVED" : "EMPTY",
                              autofire_rate_short(autofire_rate_),
                              graphics_filter_short(gfx_filter_),
                              machine_.video().last_sprite_count());
            }
            draw_text_argb(display_buf.data(), dw, dh, 4, 2, line1,
                           paused_ ? 0xFFF5A623u : (machine_.reached_cart_code() ? 0xFF4CD964u : 0xFFF5A623u), 0, 1);
            draw_text_argb(display_buf.data(), dw, dh, 4, 12, line2, kColCyan, 0, 1);
            draw_compact_input_pill(display_buf.data(), dw, dh, machine_.inputs(), rapid_fire_held);
        }

        // Live REC / PLAY / PRACTICE DRILL tiny badge at bottom-left of playfield
        if (replay_recorder.is_recording()) {
            char b[32];
            std::snprintf(b, sizeof(b), "REC %u", replay_recorder.frame_count());
            fill_rect_argb(display_buf.data(), dw, dh, 4, dh - 14, 62, 11, 0xD8380C14u);
            draw_text_argb(display_buf.data(), dw, dh, 7, dh - 12, b, kColRed, 0, 1);
        } else if (replay_player.is_playing()) {
            char b[32];
            std::snprintf(b, sizeof(b), "PLAY %u/%u", replay_player.frame_index(), replay_player.total_frames());
            fill_rect_argb(display_buf.data(), dw, dh, 4, dh - 14, 88, 11, 0xD80E2232u);
            draw_text_argb(display_buf.data(), dw, dh, 7, dh - 12, b, kColCyan, 0, 1);
        } else if (practice_mods.invincible_drill) {
            fill_rect_argb(display_buf.data(), dw, dh, 4, dh - 14, 62, 11, 0xD82A200Au);
            draw_text_argb(display_buf.data(), dw, dh, 7, dh - 12, "PRACTICE", kColAccent, 0, 1);
        }

        // Timed Toast Notification Banner
        if (!toast_msg.empty() && SDL_GetTicks() < toast_until_ms) {
            const int tw = std::min(dw - 8, measure_text_argb(toast_msg, 1) + 12);
            const int tx = (dw - tw) / 2;
            const int ty = (show_hud_ && !show_sidebars) ? 26 : 6;
            fill_rect_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, 0xE8101828u);
            draw_outline_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, toast_color);
            draw_text_argb(display_buf.data(), dw, dh, tx + 6, ty + 4, toast_msg.c_str(), toast_color, 0, 1);
        }

        // Upload native 1x, Sharp Bilinear (GPU linear on 2x pixel-double), OR multithreaded 2x HD filter
        SDL_Texture* active_tex = nullptr;
        if (gfx_filter_ == GraphicsFilter::SharpPixel) {
            active_tex = tate_mode_ ? tex_tate : tex_land;
            SDL_UpdateTexture(active_tex, nullptr, display_buf.data(), dw * static_cast<int>(sizeof(uint32_t)));
        } else if (gfx_filter_ == GraphicsFilter::SharpBilinear) {
            apply_graphics_filter_2x(gfx_filter_, display_buf.data(), dw, dh, filtered_buf.data());
            active_tex = tate_mode_ ? tex_tate_2x_lin : tex_land_2x_lin;
            SDL_UpdateTexture(active_tex, nullptr, filtered_buf.data(), (dw * 2) * static_cast<int>(sizeof(uint32_t)));
        } else {
            apply_graphics_filter_2x(gfx_filter_, display_buf.data(), dw, dh, filtered_buf.data());
            active_tex = tate_mode_ ? tex_tate_2x : tex_land_2x;
            SDL_UpdateTexture(active_tex, nullptr, filtered_buf.data(), (dw * 2) * static_cast<int>(sizeof(uint32_t)));
        }

        SDL_SetRenderDrawColor(renderer, 8, 10, 16, 255);
        SDL_RenderClear(renderer);

        // Draw center game playfield + optional CRT scanlines first
        SDL_RenderCopy(renderer, active_tex, nullptr, &dst_rect);
        draw_scanlines_overlay(renderer, dst_rect, tate_mode_, scanlines_);

        // Render M2 ShotTriggers-style Left & Right Sidebars in the pillarbox margins!
        // Throttle full pixel redraw to every 3 frames (~20 Hz) during active play to keep 59.19 FPS locked.
        static uint32_t side_render_tick = 0;
        if (show_sidebars) {
            if ((side_render_tick++ % 3u) == 0u || paused_) {
                render_left_gadget_panel(left_side_buf.data(), roms_,
                                         tracker.telemetry(), tracker.records(),
                                         state_slot_, slot_metas[static_cast<size_t>(state_slot_)],
                                         practice_speed_, autofire_rate_, hitbox_overlay_,
                                         scanlines_, integer_scaling_,
                                         difficulty_, difficulty_mode_, resolved_lang);
                render_right_gadget_panel(right_side_buf.data(),
                                          tracker.telemetry(), tracker.records(),
                                          machine_.inputs(), rapid_fire_held,
                                          volume_percent_, muted_,
                                          now_playing_track, difficulty_mode_,
                                          difficulty_, resolved_lang);

                SDL_UpdateTexture(tex_left_side, nullptr, left_side_buf.data(), kSideW * 4);
                SDL_UpdateTexture(tex_right_side, nullptr, right_side_buf.data(), kSideW * 4);
            }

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

        // Draw In-Game 7-Tab Bee Storm Pause Menu OR Standalone Arcade Operator Menu Modal
        if (pause_menu_open_ || operator_menu_open_) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 178);
            SDL_Rect full_screen{0, 0, cur_w, cur_h};
            SDL_RenderFillRect(renderer, &full_screen);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

            if (operator_menu_open_) {
                render_operator_menu(pause_buf.data(), op_sel, roms_, machine_.inputs(),
                                     nv_snap_count, last_nv_snap);
                SDL_UpdateTexture(tex_pause, nullptr, pause_buf.data(), kMenuW * 4);
                SDL_RenderCopy(renderer, tex_pause, nullptr, &pause_dst_rect);
            } else {
                ui::PauseMenuView pv{};
                pv.active_tab = pause_tab;
                pv.cursor = pause_cursor;
                pv.practice_pane = practice_pane;
                pv.practice_preset_cursor = practice_preset_cursor;
                pv.practice_tool_cursor = practice_tool_cursor;
                pv.active_practice_preset = active_practice_preset;
                pv.about_page = about_page;
                pv.jukebox_track = jukebox_track;
                pv.now_playing_track = now_playing_track;
                pv.remapping_active = remapping_active;
                pv.remapping_action = remapping_action;
                pv.roms = &roms_;
                pv.native_mode = is_native;
                pv.telemetry = tracker.telemetry();
                pv.active_slot = state_slot_;
                for (int s = 0; s < 10; ++s) {
                    pv.slots[static_cast<size_t>(s)] = {
                        slot_metas[static_cast<size_t>(s)].exists,
                        slot_metas[static_cast<size_t>(s)].payload_size,
                        slot_metas[static_cast<size_t>(s)].timestamp_str
                    };
                }
                pv.difficulty = difficulty_;
                pv.difficulty_mode = difficulty_mode_;
                pv.starting_lives = starting_lives_;
                pv.extend_mode = extend_mode_;
                pv.unlock_stage7_tlb = unlock_stage7_tlb_;
                pv.language_pref = language_;
                pv.resolved_lang = resolved_lang;
                pv.scoreboard = &scoreboard;
                pv.confirm_reset_bests = confirm_reset_bests;
                pv.fullscreen = fullscreen_;
                pv.tate_mode = tate_mode_;
                pv.tate_rotation = tate_rotation_;
                pv.arcade_aspect = arcade_aspect_;
                pv.display_zoom_percent = display_zoom_percent_;
                pv.gfx_filter = gfx_filter_;
                pv.scanlines = scanlines_;
                pv.side_gadgets = side_gadgets_;
                pv.hitbox_overlay = hitbox_overlay_;
                pv.integer_scaling = integer_scaling_;
                pv.volume_percent = volume_percent_;
                pv.muted = muted_;
                pv.autofire_rate = autofire_rate_;
                pv.practice_speed = practice_speed_;
                pv.practice_mods = practice_mods;
                pv.input_remap = &input_remap_;
                pv.presets = practice_presets;
                pv.replay_recording = replay_recorder.is_recording();
                pv.replay_rec_frames = replay_recorder.frame_count();
                pv.replay_playing = replay_player.is_playing();
                pv.replay_play_frame = replay_player.frame_index();
                pv.replay_play_total = replay_player.total_frames();
                pv.replays = saved_replays;
                if (!toast_msg.empty() && SDL_GetTicks() < toast_until_ms) {
                    pv.status_banner = toast_msg;
                }

                ui::render_pause_menu_v2(pause_v2_buf.data(), pv);
                SDL_UpdateTexture(tex_pause_v2, nullptr, pause_v2_buf.data(), ui::kPauseCanvasW * 4);
                SDL_RenderCopy(renderer, tex_pause_v2, nullptr, &pause_v2_dst_rect);
            }
        }

        SDL_RenderPresent(renderer);

        // Precision hybrid sleep + micro spin-wait for rock-steady 59.1856 Hz arcade pacing
        // across all difficulty levels (never alters FPS or ICS2115 audio pitch/buffering).
        const double speed_mul = paused_ ? 1.0
                               : (practice_speed_ == PracticeSpeed::Half)    ? 2.0
                               : (practice_speed_ == PracticeSpeed::Quarter) ? 4.0
                               : 1.0;
        const uint64_t frame_ticks = static_cast<uint64_t>(base_frame_sec * speed_mul * static_cast<double>(perf_freq));
        next_frame_tick += frame_ticks;

        uint64_t now = SDL_GetPerformanceCounter();
        if (now < next_frame_tick) {
            // Coarse sleep until ~2.5 ms remain (avoids Windows OS timer oversleep)
            while (now < next_frame_tick) {
                const double remain_ms = static_cast<double>(next_frame_tick - now) * 1000.0 / static_cast<double>(perf_freq);
                if (remain_ms > 2.5) {
                    SDL_Delay(1);
                    now = SDL_GetPerformanceCounter();
                } else {
                    break;
                }
            }
            // High-precision spin for the final ~1.5-2.5 ms -> sub-0.1 ms frame stability!
            while (now < next_frame_tick) {
                now = SDL_GetPerformanceCounter();
            }
        } else if (now - next_frame_tick > frame_ticks * 3u) {
            // Clamp catch-up after window drag / menu pause so there is no fast-forward burst
            next_frame_tick = now;
        }

        // Measure steady FPS using post-wait timestamp over 0.5s windows with gentle smoothing
        if (!paused_) {
            const double fps_elapsed = static_cast<double>(now - fps_timer) / static_cast<double>(perf_freq);
            if (fps_elapsed >= 0.5) {
                const double inst_fps = static_cast<double>(fps_frames) / fps_elapsed;
                measured_fps = (measured_fps <= 1.0) ? inst_fps : (measured_fps * 0.7 + inst_fps * 0.3);
                fps_frames = 0;
                fps_timer = now;
            }
        } else {
            fps_frames = 0;
            fps_timer = now;
        }
    }

    tracker.flush_records();

    if (audio_dev != 0) {
        SDL_CloseAudioDevice(audio_dev);
    }
    pad.close();
    SDL_DestroyTexture(tex_pause_v2);
    SDL_DestroyTexture(tex_pause);
    SDL_DestroyTexture(tex_right_side);
    SDL_DestroyTexture(tex_left_side);
    SDL_DestroyTexture(tex_tate_2x_lin);
    SDL_DestroyTexture(tex_land_2x_lin);
    SDL_DestroyTexture(tex_tate_2x);
    SDL_DestroyTexture(tex_land_2x);
    SDL_DestroyTexture(tex_tate);
    SDL_DestroyTexture(tex_land);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return exit_code;
}

} // namespace ddp2
