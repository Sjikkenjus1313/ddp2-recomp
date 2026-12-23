#include "ddp2/shell_app.h"
#include "ddp2/about_ui.h"
#include "ddp2/app_icon_rgba.h"
#include "ddp2/arrange_audio.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/gadget_ui.h"
#include "ddp2/gfx_filter.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/launcher_config.h"
#include "ddp2/pause_ui.h"
#include "ddp2/practice.h"
#include "ddp2/replay.h"
#include "ddp2/scoreboard.h"
#include "ddp2/soundtrack.h"
#include "ddp2/ui_theme.h"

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

constexpr int kSideW = ui::kGadgetPanelW;
constexpr int kSideH = ui::kGadgetPanelH;
constexpr int kMenuW = 600;
constexpr int kMenuH = 420;

struct AudioRing {
    std::mutex mtx;
    std::vector<int16_t> fifo;
    size_t read_pos = 0;
    bool primed = false;
    int16_t last_l = 0;
    int16_t last_r = 0;
    bool muted = false;
    int volume_percent = 100;

    static constexpr size_t kPrimeInt16    = 4608;  // 2304 stereo frames (~52 ms) cushion before first pull
    static constexpr size_t kMaxInt16      = 20480; // 10240 stereo frames (~232 ms) ceiling
    static constexpr size_t kTrimToInt16   = 7680;  // 3840 stereo frames (~87 ms) soft-trim target

    void clear() {
        std::lock_guard<std::mutex> lock(mtx);
        fifo.clear();
        read_pos = 0;
        primed = false;
        last_l = 0;
        last_r = 0;
    }

    size_t buffered_frames() {
        std::lock_guard<std::mutex> lock(mtx);
        return (fifo.size() - read_pos) / 2u;
    }

    void push(const int16_t* samples, size_t count) {
        std::lock_guard<std::mutex> lock(mtx);
        if (read_pos > 4096) {
            fifo.erase(fifo.begin(), fifo.begin() + static_cast<std::ptrdiff_t>(read_pos));
            read_pos = 0;
        }
        fifo.insert(fifo.end(), samples, samples + count);
        const size_t avail = fifo.size() - read_pos;
        if (avail >= kPrimeInt16) {
            primed = true;
        }
        // Soft-trim excess oldest audio down to kTrimToInt16 (NEVER clear to 0!)
        if (avail > kMaxInt16) {
            const size_t drop = (avail - kTrimToInt16) & ~size_t(1u);
            read_pos += drop;
        }
    }

    void pull(int16_t* dst, size_t count) {
        std::lock_guard<std::mutex> lock(mtx);
        if (!primed) {
            std::memset(dst, 0, count * sizeof(int16_t));
            return;
        }
        const size_t avail = fifo.size() - read_pos;
        const size_t n = std::min(avail, count) & ~size_t(1u);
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
            last_l = dst[n - 2];
            last_r = dst[n - 1];
        } else if (n > 0) {
            std::memset(dst, 0, n * sizeof(int16_t));
            last_l = 0;
            last_r = 0;
        }
        read_pos += n;
        if (n < count) {
            // Smooth exponential decay on any extreme OS stall instead of a hard click/dropout
            for (size_t i = n; i + 1 < count; i += 2) {
                last_l = static_cast<int16_t>((static_cast<int32_t>(last_l) * 15) / 16);
                last_r = static_cast<int16_t>((static_cast<int32_t>(last_r) * 15) / 16);
                dst[i]     = last_l;
                dst[i + 1] = last_r;
            }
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

void rotate_180(const uint32_t* src_448x224, uint32_t* dst_448x224) {
    constexpr int W = hw::Igs023Video::kWidth;  // 448
    constexpr int H = hw::Igs023Video::kHeight; // 224
    constexpr size_t kPixels = static_cast<size_t>(W) * static_cast<size_t>(H);
    for (size_t i = 0; i < kPixels; ++i) {
        dst_448x224[i] = src_448x224[kPixels - 1u - i];
    }
}

void draw_outline_argb(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t col) {
    if (rw <= 0 || rh <= 0) return;
    fill_rect_argb(buf, w, h, x, y, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y + rh - 1, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y, 1, rh, col);
    fill_rect_argb(buf, w, h, x + rw - 1, y, 1, rh, col);
}

void draw_hitbox_overlay(uint32_t* buf, int dw, int dh, bool upright_224x448, bool tate_flip_180,
                         const std::vector<hw::Igs023Video::SpriteBox>& boxes) {
    for (const auto& b : boxes) {
        if (b.w <= 0 || b.h <= 0) continue;
        if (b.w > 160 && b.h > 160) continue;

        int dx = 0, dy = 0, rw = 0, rh = 0;
        if (upright_224x448) {
            dx = b.y;
            dy = hw::Igs023Video::kWidth - (b.x + b.w);
            rw = b.h;
            rh = b.w;
        } else if (tate_flip_180) {
            dx = hw::Igs023Video::kWidth  - (b.x + b.w);
            dy = hw::Igs023Video::kHeight - (b.y + b.h);
            rw = b.w;
            rh = b.h;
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

constexpr int kOpActionCount = 10;

// ============================================================================
// Standalone Arcade Operator Menu Popup (600x420) - Triggered via F2 / Pause
// ============================================================================
void render_operator_menu(uint32_t* buf, int sel_idx, const LoadedRomSet& roms,
                          const hw::PgmInputState& inputs, int nv_snap_count,
                          const std::string& last_nv_snap) {
    ui::fill_honeycomb_bg(buf, kMenuW, kMenuH);

    // Armored Header Bulkhead
    ui::fill_vgrad(buf, kMenuW, kMenuH, 0, 0, kMenuW, 44, 0xFF2D3640u, 0xFF141A20u);
    ui::fill_vgrad(buf, kMenuW, kMenuH, 5, 4, kMenuW - 10, 35, 0xFF151E25u, 0xFF0C1216u);
    draw_outline_argb(buf, kMenuW, kMenuH, 5, 4, kMenuW - 10, 35, 0xFF42505Eu);
    fill_rect_argb(buf, kMenuW, kMenuH, 0, 0, kMenuW, 2, 0xFF7B8A9Au);
    fill_rect_argb(buf, kMenuW, kMenuH, 0, 42, kMenuW, 2, 0xFF0A0D10u);
    ui::draw_wasp_emblem(buf, kMenuW, kMenuH, 24, 22, 13);
    ui::draw_hi_text(buf, kMenuW, kMenuH, 46, 12, "ARCADE OPERATOR MENU",
                     0xFFFFF8C4u, 0xFFE69618u, ui::HiFontSize::Large);

    char rbadge[48];
    std::snprintf(rbadge, sizeof(rbadge), "PGM %s  V%u %s",
                  roms.set_name.c_str(), game_version_number(roms.version),
                  region_to_short_code(roms.region));
    ui::draw_badge(buf, kMenuW, kMenuH, 444, 14, rbadge, 0xFF0E2923u, ui::Theme::kCyan, 1);

    // Left Panel: DIP Switches + NVRAM Settings + Operator Tools (x: 12..366, y: 52..382)
    ui::draw_tactical_card(buf, kMenuW, kMenuH, 12, 52, 354, 330,
                           ui::Theme::kBgPanel, ui::Theme::kBorderAmber, ui::Theme::kAmber);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 20, 60, "HARDWARE DIP SWITCHES & GAME SETUP", ui::Theme::kAmberBright, 1);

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
        const int ry = 76 + i * 30;
        const bool sel = (i == sel_idx);
        if (sel) {
            ui::fill_vgrad(buf, kMenuW, kMenuH, 18, ry, 342, 25, 0xFF423010u, 0xFF221808u);
            draw_outline_argb(buf, kMenuW, kMenuH, 18, ry, 342, 25, ui::Theme::kAmberBright);
        } else if ((i & 1) == 1) {
            fill_rect_argb(buf, kMenuW, kMenuH, 18, ry, 342, 25, 0xFF102822u);
        }
        if (rows[i].is_action) {
            ui::draw_text_shadow(buf, kMenuW, kMenuH, 26, ry + 8, rows[i].name,
                                 sel ? ui::Theme::kAmberBright : rows[i].val_col, 1);
        } else {
            ui::draw_text_shadow(buf, kMenuW, kMenuH, 26, ry + 8, rows[i].name,
                                 sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);
            ui::draw_text_shadow(buf, kMenuW, kMenuH, 206, ry + 8, rows[i].val,
                                 rows[i].val_col, 1);
        }
    }

    // Right Panel: Live Hardware DIP Status & NVRAM Calibration Guide (x: 374..588, y: 52..382)
    ui::draw_tactical_card(buf, kMenuW, kMenuH, 374, 52, 214, 330,
                           ui::Theme::kBgPanel, ui::Theme::kBorderDim, ui::Theme::kCyan);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 60, "PGM HARDWARE & NVRAM INFO", ui::Theme::kCyan, 1);

    uint16_t dsw = 0xFFFFu;
    if (inputs.dip_service)   dsw &= ~0x0001u;
    if (inputs.dip_music_off) dsw &= ~0x0002u;
    if (inputs.dip_voice_off) dsw &= ~0x0004u;
    if (inputs.dip_freeplay)  dsw &= ~0x0008u;
    if (inputs.dip_stop)      dsw &= ~0x0010u;

    char dsw_str[48];
    std::snprintf(dsw_str, sizeof(dsw_str), "PORT 0xC08006: 0x%04X", dsw);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 80, "LIVE PGM DIP SWITCHES", ui::Theme::kAmberBright, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 94, dsw_str, ui::Theme::kEmerald, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 110, "Changes take effect on", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 122, "hardware immediately &", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 134, "save to ddp2_config.ini.", ui::Theme::kTextDim, 1);

    fill_rect_argb(buf, kMenuW, kMenuH, 384, 154, 194, 1, ui::Theme::kBorderDim);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 164, "DIFFICULTY / LIVES / 1UP", ui::Theme::kCyan, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 180, "Stored in PGM battery RAM", ui::Theme::kTextHi, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 192, "(ddp2.nv) with checksum.", ui::Theme::kTextHi, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 210, "To enable direct sliders:", ui::Theme::kAmberBright, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 224, "1. Save NVRAM Snapshot 0", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 236, "2. Open Raw Test Menu &", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 248, "   change Diff/Lives/1UP", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 260, "3. Save NVRAM Snapshot 1", ui::Theme::kTextDim, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 274, "All changes in Raw Test", ui::Theme::kEmerald, 1);
    ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 286, "Menu auto-save to .nv!", ui::Theme::kEmerald, 1);

    if (nv_snap_count > 0 && !last_nv_snap.empty()) {
        fill_rect_argb(buf, kMenuW, kMenuH, 384, 306, 194, 1, ui::Theme::kBorderDim);
        char sinfo[48];
        std::snprintf(sinfo, sizeof(sinfo), "SNAPSHOTS SAVED: %d", nv_snap_count);
        ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 316, sinfo, ui::Theme::kEmerald, 1);
        ui::draw_text_shadow(buf, kMenuW, kMenuH, 384, 332, last_nv_snap.c_str(), ui::Theme::kCyan, 1);
    }

    // Bottom Armored Footer Bar
    ui::draw_steel_footer(buf, kMenuW, kMenuH,
                          "STICK/DPAD: Move   LEFT/RIGHT/A/ENTER: Toggle/Run   ESC/B/F2: Close",
                          ui::Theme::kTextMid);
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
    std::array<int16_t, 16> raw_axis_rest{};
    int raw_axis_count = 0;

    void close() {
        if (controller) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
        } else if (joystick) {
            SDL_JoystickClose(joystick);
        }
        joystick = nullptr;
        instance_id = -1;
        raw_axis_rest.fill(0);
        raw_axis_count = 0;
    }

    void refresh_axis_rest() {
        raw_axis_rest.fill(0);
        raw_axis_count = 0;
        if (!joystick) return;
        SDL_JoystickUpdate();
        raw_axis_count = std::min(16, SDL_JoystickNumAxes(joystick));
        for (int a = 0; a < raw_axis_count; ++a) {
            raw_axis_rest[static_cast<size_t>(a)] = SDL_JoystickGetAxis(joystick, a);
        }
    }

    void try_open_index(int device_index) {
        if (controller || joystick) return;
        if (SDL_IsGameController(device_index)) {
            controller = SDL_GameControllerOpen(device_index);
            if (controller) {
                joystick = SDL_GameControllerGetJoystick(controller);
                instance_id = SDL_JoystickInstanceID(joystick);
                refresh_axis_rest();
                std::printf("[Input] GameController connected: %s\n", SDL_GameControllerName(controller));
                std::fflush(stdout);
            }
        } else {
            joystick = SDL_JoystickOpen(device_index);
            if (joystick) {
                instance_id = SDL_JoystickInstanceID(joystick);
                refresh_axis_rest();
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

    bool is_pad_code_pressed(int pad_code) const {
        if (!controller || pad_code < 0) return false;
        if (pad_code < SDL_CONTROLLER_BUTTON_MAX) {
            return SDL_GameControllerGetButton(controller, static_cast<SDL_GameControllerButton>(pad_code)) != 0;
        }
        if (pad_code == kPadTriggerLeft) {
            return SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 10000;
        }
        if (pad_code == kPadTriggerRight) {
            return SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 10000;
        }
        return false;
    }

    bool is_raw_joy_code_pressed(int raw_code) const {
        if (controller || !joystick || raw_code < 0) return false;
        if (raw_code < kRawJoyAxisBase) {
            if (raw_code < SDL_JoystickNumButtons(joystick)) {
                return SDL_JoystickGetButton(joystick, raw_code) != 0;
            }
            return false;
        }
        if (raw_code < kRawJoyHatBase) {
            const int axis = (raw_code - kRawJoyAxisBase) / 2;
            const bool neg = ((raw_code - kRawJoyAxisBase) & 1) != 0;
            if (axis < 0 || axis >= SDL_JoystickNumAxes(joystick)) return false;
            const int32_t val = static_cast<int32_t>(SDL_JoystickGetAxis(joystick, axis));
            const int32_t rest = (axis < raw_axis_count) ? static_cast<int32_t>(raw_axis_rest[static_cast<size_t>(axis)]) : 0;
            // Handle both centered axes (rest ~ 0) and DirectInput analog triggers (rest ~ -32768 or +32767)
            if (rest < -20000) {
                return !neg && (val > rest + 16000);
            }
            if (rest > 20000) {
                return neg && (val < rest - 16000);
            }
            return neg ? (val < rest - 14000) : (val > rest + 14000);
        }
        if (raw_code <= kRawJoyHatBase + 3 && SDL_JoystickNumHats(joystick) > 0) {
            const uint8_t hat = SDL_JoystickGetHat(joystick, 0);
            static constexpr uint8_t kMask[4] = { SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT };
            return (hat & kMask[raw_code - kRawJoyHatBase]) != 0;
        }
        return false;
    }

    bool is_action_pressed(const InputRemapConfig& remap, BindableAction a) const {
        const auto& b = remap.binding(a);
        return is_pad_code_pressed(b.pad_button) || is_raw_joy_code_pressed(b.raw_joy_button);
    }

    void merge_into(hw::PgmInputState& in, bool& rapid_fire_held, const InputRemapConfig& remap) const {
        constexpr int16_t kDeadzone = 8000;
        if (controller) {
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            if (ly < -kDeadzone) in.p1_up    = true;
            if (ly >  kDeadzone) in.p1_down  = true;
            if (lx < -kDeadzone) in.p1_left  = true;
            if (lx >  kDeadzone) in.p1_right = true;
            // Default RT convenience for Rapid-Fire ONLY when RT isn't explicitly bound to another action
            if (!remap.is_pad_button_bound(kPadTriggerRight) &&
                SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 10000) {
                rapid_fire_held = true;
            }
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

        if (is_action_pressed(remap, BindableAction::Up))      in.p1_up = true;
        if (is_action_pressed(remap, BindableAction::Down))    in.p1_down = true;
        if (is_action_pressed(remap, BindableAction::Left))    in.p1_left = true;
        if (is_action_pressed(remap, BindableAction::Right))   in.p1_right = true;
        if (is_action_pressed(remap, BindableAction::ShotA))   in.p1_b1 = true;
        if (is_action_pressed(remap, BindableAction::BombB))   in.p1_b2 = true;
        if (is_action_pressed(remap, BindableAction::RapidC))  rapid_fire_held = true;
        if (is_action_pressed(remap, BindableAction::OptionD)) { in.p1_b3 = true; in.p1_b4 = true; }
        if (is_action_pressed(remap, BindableAction::Start))   in.p1_start = true;
        if (is_action_pressed(remap, BindableAction::Coin))    in.coin1 = true;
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
      game_mode_(config.game_mode),
      slowdown_mode_(config.slowdown_mode),
      firepower_mode_(config.firepower_mode),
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
    lc.game_mode = game_mode_;
    lc.slowdown_mode = slowdown_mode_;
    lc.firepower_mode = firepower_mode_;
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
    lc.dip_music_on = config_.dip_music_on;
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
    // Enable full HIDAPI support for PS4/PS5 DualSense, Switch Pro, and modern XInput/DInput sticks
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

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

    // Landscape (tate_mode_ == false): upright 224x448 game on a normal horizontal monitor.
    // TATE      (tate_mode_ == true) : sideways 448x224 output for physically rotated vertical monitors.
    auto compute_window_dims = [&](int& w, int& h) {
        const bool upright = !tate_mode_;
        const int base_w = upright ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
        const int base_h = upright ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
        w = base_w * scale_;
        h = base_h * scale_;
    };

    int win_w = 0, win_h = 0;
    compute_window_dims(win_w, win_h);

    const bool is_native = (machine_.cpu_backend() == hw::CpuBackend::Recompiled);
    const std::string title = std::string("DoDonPachi II: Bee Storm - ")
                            + (is_native ? "Native Recompiled [" : "PGM Shell [")
                            + roms_.set_name + "]";
    uint32_t win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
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
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Texture* tex_left_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_right_side = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kSideW, kSideH
    );
    SDL_Texture* tex_pause = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kMenuW * 2, kMenuH * 2
    );
    SDL_Texture* tex_pause_v2 = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        ui::kPauseCanvasW * 2, ui::kPauseCanvasH * 2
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
                 difficulty_mode_, difficulty_, game_mode_);
    Ddp2GameplayRulesEngine rules_engine;
    rules_engine.reset();
    CaveSlowdownController cave_slowdown;
    cave_slowdown.reset();
    ArrangeAudioPlayer arrange_audio;
    const int arrange_wav_count = arrange_audio.scan_directory(data_dir);
    if (arrange_wav_count > 0) {
        std::printf("[Arrange OST] Found %d custom WAV tracks in music/arrange/\n", arrange_wav_count);
    }
    double slowdown_audio_carry = 0.0;
    std::vector<int16_t> extra_audio;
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
    std::vector<uint32_t> pause_buf_2x(static_cast<size_t>(kMenuW * 2) * (kMenuH * 2));
    std::vector<uint32_t> pause_v2_buf(static_cast<size_t>(ui::kPauseCanvasW) * ui::kPauseCanvasH);
    std::vector<uint32_t> pause_v2_buf_2x(static_cast<size_t>(ui::kPauseCanvasW * 2) * (ui::kPauseCanvasH * 2));

    constexpr int kAudioSamplesPerFrame = static_cast<int>(hw::PgmSoundSystem::kOutputRateHz / hw::PgmMachine::kFrameRateHz + 0.5);
    std::vector<int16_t> frame_audio(static_cast<size_t>(kAudioSamplesPerFrame) * 2);

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
    const double base_frame_sec = 1.0 / hw::PgmMachine::kFrameRateHz;
    uint64_t next_frame_tick = SDL_GetPerformanceCounter();
    uint64_t prev_audio_tick = next_frame_tick;
    bool     audio_clock_synced = false;
    double   smoothed_real_dt = base_frame_sec;
    double   z80_time_debt_sec = 0.0;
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
            rules_engine.reset();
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
                rules_engine.reset();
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
            case ui::kPauseTabGame:     return 12; // Game Mode, Slowdown, Firepower, Diff, Diff Mode, Lives, Extend, TLB, Lang, OST Track, Play Track, Reset Stage Bests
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
            if (pause_cursor != 11) {
                confirm_reset_bests = false;
            }
            switch (pause_cursor) {
                case 0:
                    game_mode_ = static_cast<GameMode>((static_cast<int>(game_mode_) + delta + 4) % 4);
                    tracker.set_difficulty_bucket(difficulty_mode_, difficulty_, game_mode_);
                    cave_slowdown.reset();
                    if (game_mode_ != GameMode::Arrange) {
                        arrange_audio.stop();
                        machine_.inputs().dip_music_off = !config_.dip_music_on;
                    }
                    show_toast(std::string("GAME MODE: ") + game_mode_name(game_mode_),
                               (game_mode_ == GameMode::DeathLabel) ? kColRed : kColGreen);
                    break;
                case 1:
                    slowdown_mode_ = static_cast<SlowdownMode>((static_cast<int>(slowdown_mode_) + delta + 4) % 4);
                    cave_slowdown.reset();
                    show_toast(std::string("CAVE SLOWDOWN: ") + slowdown_mode_name(slowdown_mode_), kColCyan);
                    break;
                case 2:
                    firepower_mode_ = static_cast<FirepowerMode>((static_cast<int>(firepower_mode_) + delta + 4) % 4);
                    show_toast(std::string("SHIP FIREPOWER: ") + firepower_mode_name(firepower_mode_), kColGreen);
                    break;
                case 3:
                    difficulty_ = static_cast<GameDifficulty>((static_cast<int>(difficulty_) + delta + 4) % 4);
                    tracker.set_difficulty_bucket(difficulty_mode_, difficulty_, game_mode_);
                    show_toast(std::string("DIFFICULTY: ") + difficulty_name(difficulty_), kColAccent);
                    break;
                case 4:
                    difficulty_mode_ = static_cast<DifficultyMode>((static_cast<int>(difficulty_mode_) + delta + 3) % 3);
                    tracker.set_difficulty_bucket(difficulty_mode_, difficulty_, game_mode_);
                    show_toast(std::string("DIFFICULTY MODE: ") + difficulty_mode_name(difficulty_mode_), kColCyan);
                    break;
                case 5:
                    starting_lives_ = ((starting_lives_ - 1 + delta + 5) % 5) + 1;
                    show_toast("STARTING LIVES: " + std::to_string(starting_lives_) + " SHIPS", kColCyan);
                    break;
                case 6:
                    extend_mode_ = static_cast<ExtendMode>((static_cast<int>(extend_mode_) + delta + 6) % 6);
                    show_toast(std::string("BONUS EXTEND: ") + extend_mode_name(extend_mode_), kColGreen);
                    break;
                case 7:
                    unlock_stage7_tlb_ = !unlock_stage7_tlb_;
                    show_toast(unlock_stage7_tlb_ ? "STAGE 7 HIBACHI UNLOCK: ON" : "STAGE 7 HIBACHI UNLOCK: OFF",
                               unlock_stage7_tlb_ ? kColAccent : kColTitle);
                    break;
                case 8:
                    language_ = static_cast<UiLanguage>((static_cast<int>(language_) + delta + 6) % 6);
                    show_toast(std::string("LANGUAGE: ") + ui_language_name(language_), kColCyan);
                    break;
                case 9:
                    jukebox_track = (jukebox_track + delta + kSoundtrackCount) % kSoundtrackCount;
                    break;
                case 10: {
                    const auto& trk = soundtrack_catalog()[static_cast<size_t>(jukebox_track)];
                    machine_.sound().m68k_latch_write(0, trk.pgm_cmd_hint);
                    machine_.sound().run_z80_cycles(512);
                    show_toast("JUKEBOX TRIGGER: TRK " + std::to_string(trk.track_num) + " - " + trk.title_en, kColCyan);
                    break;
                }
                case 11: {
                    if (!confirm_reset_bests) {
                        confirm_reset_bests = true;
                        show_toast("PRESS AGAIN TO RESET STAGE BESTS!", kColRed);
                    } else {
                        confirm_reset_bests = false;
                        tracker.reset_current_records();
                        char rmsg[64];
                        const char* mtag = (game_mode_ == GameMode::Arcade)
                                               ? difficulty_mode_short(difficulty_mode_)
                                               : game_mode_short(game_mode_);
                        std::snprintf(rmsg, sizeof(rmsg), "STAGE BESTS RESET [%s:%s]!",
                                      mtag, difficulty_short(difficulty_));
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
                    show_toast(tate_mode_
                        ? (std::string("DISPLAY: TATE (") + tate_rotation_name(tate_rotation_) + ")")
                        : "DISPLAY: LANDSCAPE");
                    break;
                case 2:
                    tate_rotation_ = (tate_rotation_ == TateRotation::Ccw270) ? TateRotation::Cw90 : TateRotation::Ccw270;
                    show_toast(std::string("TATE ROTATION: ") + tate_rotation_name(tate_rotation_), kColCyan);
                    break;
                case 3:
                    arcade_aspect_ = !arcade_aspect_;
                    show_toast(arcade_aspect_
                        ? (tate_mode_ ? "ASPECT: 4:3 ARCADE CRT" : "ASPECT: 3:4 ARCADE CRT")
                        : (tate_mode_ ? "ASPECT: 2:1 RAW PIXEL" : "ASPECT: 1:2 RAW PIXEL"));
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
                pad.refresh_axis_rest();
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
                (pause_tab == ui::kPauseTabGame && pause_cursor < 10) ||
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

    bool prev_lt_down = false;
    bool prev_rt_down = false;
    int  prev_raw_axis_code[16]{};
    for (int i = 0; i < 16; ++i) prev_raw_axis_code[i] = -1;

    while (running) {
        int cur_w = 0, cur_h = 0;
        SDL_GetRendererOutputSize(renderer, &cur_w, &cur_h);
        int log_w = cur_w, log_h = cur_h;
        SDL_GetWindowSize(window, &log_w, &log_h);
        const double mouse_sx = (log_w > 0) ? (static_cast<double>(cur_w) / static_cast<double>(log_w)) : 1.0;
        const double mouse_sy = (log_h > 0) ? (static_cast<double>(cur_h) / static_cast<double>(log_h)) : 1.0;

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
                        const int px = static_cast<int>(ev.button.x * mouse_sx + 0.5);
                        const int py = static_cast<int>(ev.button.y * mouse_sy + 0.5);
                        const int mx = (px - pause_dst_rect.x) * kMenuW / pause_dst_rect.w;
                        const int my = (py - pause_dst_rect.y) * kMenuH / pause_dst_rect.h;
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
                    } else if (ev.type == SDL_CONTROLLERAXISMOTION) {
                        int trig_code = -1;
                        if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT && ev.caxis.value > 14000) {
                            trig_code = kPadTriggerLeft;
                        } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT && ev.caxis.value > 14000) {
                            trig_code = kPadTriggerRight;
                        }
                        if (trig_code >= 0) {
                            input_remap_.binding(act).pad_button = trig_code;
                            remapping_active = false;
                            save_live_config();
                            show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                       pad_button_display_name(trig_code), kColGreen);
                        }
                    } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                        input_remap_.binding(act).raw_joy_button = static_cast<int>(ev.jbutton.button);
                        remapping_active = false;
                        save_live_config();
                        show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                   raw_joy_button_display_name(input_remap_.binding(act).raw_joy_button), kColGreen);
                    } else if (ev.type == SDL_JOYAXISMOTION && !pad.controller && pad.joystick) {
                        const int axis = static_cast<int>(ev.jaxis.axis);
                        const bool is_dir_action = (act == BindableAction::Up || act == BindableAction::Down ||
                                                    act == BindableAction::Left || act == BindableAction::Right);
                        if (axis >= 0 && axis < 16 && (axis >= 2 || is_dir_action)) {
                            const int rest = static_cast<int>(pad.raw_axis_rest[axis]);
                            const int val  = static_cast<int>(ev.jaxis.value);
                            const int diff = val - rest;
                            if (std::abs(diff) > 16000) {
                                const int code = kRawJoyAxisBase + axis * 2 + (diff < 0 ? 1 : 0);
                                input_remap_.binding(act).raw_joy_button = code;
                                remapping_active = false;
                                save_live_config();
                                show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                           raw_joy_button_display_name(code), kColGreen);
                            }
                        }
                    } else if (ev.type == SDL_JOYHATMOTION && !pad.controller && pad.joystick) {
                        int hcode = -1;
                        if (ev.jhat.value & SDL_HAT_UP)         hcode = kRawJoyHatBase + 0;
                        else if (ev.jhat.value & SDL_HAT_DOWN)  hcode = kRawJoyHatBase + 1;
                        else if (ev.jhat.value & SDL_HAT_LEFT)  hcode = kRawJoyHatBase + 2;
                        else if (ev.jhat.value & SDL_HAT_RIGHT) hcode = kRawJoyHatBase + 3;
                        if (hcode >= 0) {
                            input_remap_.binding(act).raw_joy_button = hcode;
                            remapping_active = false;
                            save_live_config();
                            show_toast(std::string("BOUND ") + bindable_action_name(act) + " -> " +
                                       raw_joy_button_display_name(hcode), kColGreen);
                        }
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
                        const int px = static_cast<int>(ev.button.x * mouse_sx + 0.5);
                        const int py = static_cast<int>(ev.button.y * mouse_sy + 0.5);
                        const int mx = (px - pause_v2_dst_rect.x) * ui::kPauseCanvasW / pause_v2_dst_rect.w;
                        const int my = (py - pause_v2_dst_rect.y) * ui::kPauseCanvasH / pause_v2_dst_rect.h;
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
                            if (mx >= 30 && mx < 484 && my >= 128 && my < 452) {
                                const int idx = (my - 128) / 27;
                                if (idx >= 0 && idx < 12) {
                                    if (idx != pause_cursor) confirm_reset_bests = false;
                                    pause_cursor = idx;
                                    execute_pause_confirm((mx < 320 && idx < 10) ? -1 : +1);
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
                auto dispatch_pad_hotkey = [&](int code) {
                    if (code < 0) return;
                    if (code == input_remap_.binding(BindableAction::QuickSave).pad_button) {
                        do_save_state();
                    } else if (code == input_remap_.binding(BindableAction::QuickLoad).pad_button) {
                        do_load_state();
                    } else if (code == input_remap_.binding(BindableAction::PracticeRestart).pad_button) {
                        do_practice_restart();
                    } else if (code == input_remap_.binding(BindableAction::PauseMenu).pad_button) {
                        open_pause_menu();
                    }
                };
                auto dispatch_raw_joy_hotkey = [&](int code) {
                    if (code < 0) return;
                    if (code == input_remap_.binding(BindableAction::QuickSave).raw_joy_button) {
                        do_save_state();
                    } else if (code == input_remap_.binding(BindableAction::QuickLoad).raw_joy_button) {
                        do_load_state();
                    } else if (code == input_remap_.binding(BindableAction::PracticeRestart).raw_joy_button) {
                        do_practice_restart();
                    } else if (code == input_remap_.binding(BindableAction::PauseMenu).raw_joy_button) {
                        open_pause_menu();
                    }
                };

                if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    const int btn = static_cast<int>(ev.cbutton.button);
                    if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) {
                        open_pause_menu();
                    } else if (pad.controller &&
                               ((ev.cbutton.button == SDL_CONTROLLER_BUTTON_START &&
                                 SDL_GameControllerGetButton(pad.controller, SDL_CONTROLLER_BUTTON_BACK)) ||
                                (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK &&
                                 SDL_GameControllerGetButton(pad.controller, SDL_CONTROLLER_BUTTON_START)))) {
                        open_pause_menu();
                    } else {
                        dispatch_pad_hotkey(btn);
                    }
                } else if (ev.type == SDL_CONTROLLERAXISMOTION) {
                    if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
                        const bool down = (ev.caxis.value > 14000);
                        if (down && !prev_lt_down) dispatch_pad_hotkey(kPadTriggerLeft);
                        prev_lt_down = down;
                    } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                        const bool down = (ev.caxis.value > 14000);
                        if (down && !prev_rt_down) dispatch_pad_hotkey(kPadTriggerRight);
                        prev_rt_down = down;
                    }
                } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                    dispatch_raw_joy_hotkey(static_cast<int>(ev.jbutton.button));
                } else if (ev.type == SDL_JOYAXISMOTION && !pad.controller && pad.joystick) {
                    const int axis = static_cast<int>(ev.jaxis.axis);
                    if (axis >= 0 && axis < 16) {
                        const int rest = static_cast<int>(pad.raw_axis_rest[axis]);
                        const int diff = static_cast<int>(ev.jaxis.value) - rest;
                        int cur_code = -1;
                        if (diff > 16000)       cur_code = kRawJoyAxisBase + axis * 2;
                        else if (diff < -16000) cur_code = kRawJoyAxisBase + axis * 2 + 1;
                        if (cur_code >= 0 && cur_code != prev_raw_axis_code[axis]) {
                            dispatch_raw_joy_hotkey(cur_code);
                        }
                        prev_raw_axis_code[axis] = cur_code;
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
                            const bool upright = !tate_mode_;
                            const int sw = upright ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
                            const int sh = upright ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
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

        double eff_speed = 1.0;
        if (!paused_ || step_one_frame) {
            const bool stepped = step_one_frame;
            step_one_frame = false;
            if (replay_recorder.is_recording() && !replay_player.is_playing()) {
                replay_recorder.record_frame(machine_.inputs(), rapid_fire_held, frame_af_rate);
            }
            if (autofire_gen.tick(rapid_fire_held, frame_af_rate)) {
                machine_.inputs().p1_b1 = true;
            }

            // Compute unified gameplay pace: Black Label / Death Label audio-decoupled turbo pace
            // (1.02x..1.28x) smoothly dipping into authentic CAVE Dynamic Slowdown (0.64x..0.78x)
            // ONLY under massive high-density bullet curtains.
            if (!stepped && practice_speed_ == PracticeSpeed::Full &&
                !replay_player.is_playing() && !replay_recorder.is_recording()) {
                eff_speed = cave_slowdown.update(machine_.video().last_sprite_count(),
                                                 tracker.telemetry().in_game,
                                                 tracker.telemetry().boss_active,
                                                 game_mode_, slowdown_mode_, difficulty_);
                int slow_hud = cave_slowdown.slowdown_percent();
                if (game_mode_ == GameMode::Arrange && rules_engine.arrange_break_active() &&
                    slowdown_mode_ != SlowdownMode::Off) {
                    // Brief 12% audio-decoupled "bullet-time focus" during Arrange HYPER BREAK!
                    eff_speed = std::min(eff_speed, 0.88);
                    slow_hud = std::max(slow_hud, 12);
                }
                eff_speed = std::clamp(eff_speed, 0.55, 1.35);
                tracker.set_speed_hud(slow_hud, cave_slowdown.turbo_percent());
            } else {
                cave_slowdown.reset();
                eff_speed = 1.0;
                tracker.set_speed_hud(0, 0);
            }

            // Wall-Clock Measured Audio-Decoupled Frame Execution:
            // Instead of assuming the host hits target FPS (which starves audio on 60Hz DWM caps in
            // Death Label turbo OR during heavy stage-load frames on V1.01), we measure ACTUAL
            // wall-clock elapsed time every frame so Z80 ALWAYS runs at exact 8.4672 MHz and
            // ICS2115 ALWAYS produces exact 44,100 samples/sec at ANY FPS (15..120 FPS)!
            const bool live_full_speed = (!stepped && practice_speed_ == PracticeSpeed::Full);
            double z80_scale_est = 1.0;
            if (live_full_speed) {
                const double ideal_dt = base_frame_sec / eff_speed;
                const double est_dt = audio_clock_synced ? smoothed_real_dt : ideal_dt;
                z80_scale_est = std::clamp(est_dt * hw::PgmMachine::kFrameRateHz, 0.35, 3.5);
            }
            machine_.run_frame(z80_scale_est);
            if (!replay_player.is_playing() && !replay_recorder.is_recording()) {
                practice_tick_modifiers(machine_, practice_mods);
            }

            if (audio_dev != 0) {
                if (live_full_speed) {
                    const uint64_t now_audio_tick = SDL_GetPerformanceCounter();
                    double real_dt = base_frame_sec / eff_speed;
                    if (audio_clock_synced) {
                        const double raw_dt = static_cast<double>(now_audio_tick - prev_audio_tick)
                                            / static_cast<double>(perf_freq);
                        real_dt = std::clamp(raw_dt, 0.004, 0.080);
                    } else {
                        audio_clock_synced = true;
                        z80_time_debt_sec = 0.0;
                        slowdown_audio_carry = 0.0;
                    }
                    prev_audio_tick = now_audio_tick;
                    smoothed_real_dt = smoothed_real_dt * 0.80 + real_dt * 0.20;

                    // Reconcile Z80 wall-clock debt immediately if this frame spiked (e.g. stage load!)
                    const double stepped_z80_sec = z80_scale_est / hw::PgmMachine::kFrameRateHz;
                    z80_time_debt_sec += (real_dt - stepped_z80_sec);
                    if (z80_time_debt_sec > 0.0005) {
                        const double catchup_sec = std::min(z80_time_debt_sec, 0.080);
                        const int extra_z80 = static_cast<int>(catchup_sec * static_cast<double>(hw::PgmSoundSystem::kZ80ClockHz));
                        if (extra_z80 > 0) {
                            machine_.sound().run_z80_cycles(extra_z80);
                        }
                        z80_time_debt_sec -= catchup_sec;
                    } else if (z80_time_debt_sec < -0.025) {
                        z80_time_debt_sec = -0.025;
                    }

                    // Mix exact wall-clock 44.1 kHz samples + gentle cushion centering around ~2640 frames (~60ms)
                    double target_f = real_dt * static_cast<double>(hw::PgmSoundSystem::kOutputRateHz)
                                    + slowdown_audio_carry;
                    const size_t q_frames = audio_ring.buffered_frames();
                    if (q_frames < 1800u)      target_f += 10.0;
                    else if (q_frames < 2300u) target_f += 3.0;
                    else if (q_frames > 4400u) target_f -= 10.0;
                    else if (q_frames > 3400u) target_f -= 3.0;

                    int n_samples = static_cast<int>(target_f);
                    slowdown_audio_carry = target_f - static_cast<double>(n_samples);
                    n_samples = std::clamp(n_samples, 128, 4096);

                    extra_audio.resize(static_cast<size_t>(n_samples) * 2u);
                    machine_.sound().mix_audio(extra_audio.data(), n_samples);
                    if (arrange_audio.is_playing()) {
                        arrange_audio.mix_into(extra_audio.data(), n_samples, 100);
                    }
                    audio_ring.push(extra_audio.data(), extra_audio.size());
                } else {
                    audio_clock_synced = false;
                    z80_time_debt_sec = 0.0;
                    slowdown_audio_carry = 0.0;
                    machine_.sound().mix_audio(frame_audio.data(), kAudioSamplesPerFrame);
                }
            }
            fps_frames++;
        } else {
            audio_clock_synced = false;
            z80_time_debt_sec = 0.0;
            slowdown_audio_carry = 0.0;
            prev_audio_tick = SDL_GetPerformanceCounter();
        }

        if (machine_.reached_cart_code()) {
            tracker.update(machine_, measured_fps, is_native);
        }
        if (machine_.reached_cart_code() && !paused_ && !replay_player.is_playing() && !replay_recorder.is_recording()) {
            const bool p1_firing_now = machine_.inputs().p1_b1 || rapid_fire_held;
            const bool p1_bomb_now   = machine_.inputs().p1_b2;
            const GameplayRuleConfig rcfg{ difficulty_, difficulty_mode_, starting_lives_, extend_mode_, unlock_stage7_tlb_, game_mode_, firepower_mode_, p1_firing_now, p1_bomb_now };
            const GameplayRuleEvent rev = rules_engine.tick(machine_, tracker.telemetry(), tracker.ram_map(), rcfg);
            tracker.set_arrange_hud(rules_engine.arrange_fever_pct(),
                                    rules_engine.arrange_break_active(),
                                    rules_engine.arrange_pointblank_active(),
                                    rules_engine.arrange_shield_active(),
                                    rules_engine.arrange_cancels_total());
            if (rev.extend_awarded) {
                show_toast("1UP! BONUS EXTEND AWARDED! (" + std::to_string(rev.new_lives) + " SHIPS)", kColGreen);
            }
            if (rev.arrange_autobomb_triggered) {
                show_toast(rev.arrange_autobomb_used_energy
                               ? "AUTO-SHIELD SAVED! (-50% ENERGY)"
                               : "AUTO-SHIELD SAVED! (-1 BOMB)",
                           kColCyan);
            }
            if (rev.arrange_break_activated) {
                show_toast("HYPER BREAK! +50% OVERDRIVE & BULLET CANCEL!", kColAccent);
            }
            if (rev.arrange_bomb_refilled) {
                show_toast("ARRANGE STAGE CLEAR: +2 BOMBS REFILLED!", kColCyan);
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
                se.game_mode = game_mode_;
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
        // Optional Custom Arrange WAV Soundtrack switching (zero-config fallback to authentic arcade OST)
        if (game_mode_ == GameMode::Arrange && arrange_audio.has_track(now_playing_track)) {
            if (arrange_audio.select_track(now_playing_track)) {
                machine_.inputs().dip_music_off = true; // Keep arcade SFX/voices; custom WAV supplies BGM
            }
        } else {
            if (arrange_audio.is_playing()) {
                arrange_audio.stop();
            }
            machine_.inputs().dip_music_off = !config_.dip_music_on;
        }

        // Compute centered, strictly aspect-locked playfield viewport with Cave X360-style Zoom.
        // PGM hardware outputs DDP2 sideways (448x224, rotated for a monitor pivoted 90 CCW):
        //   - Landscape (tate_mode_ == false): rotate 270 CCW -> upright 224x448 (3:4) + optional M2 sidebars.
        //   - TATE      (tate_mode_ == true) : sideways 448x224 (4:3, NO sidebars) for physically rotated monitors
        //                                      (Ccw270 = 0 deg raw PGM output; Cw90 = 180 deg rotated).
        const bool upright = !tate_mode_;
        const bool tate_flip_180 = tate_mode_ && (tate_rotation_ == TateRotation::Cw90);
        const int dw = upright ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
        const int dh = upright ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
        const double src_aspect = arcade_aspect_
            ? (upright ? (3.0 / 4.0) : (4.0 / 3.0))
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
        const bool show_sidebars = upright && side_gadgets_ && (left_margin >= 160) && (right_margin >= 160);

        // Composite Arrange Mode extra flying fighters onto the native 448x224 canvas before rotation & HD filtering!
        const uint32_t* src_fb_448x224 = machine_.video().framebuffer_argb();
        static std::array<uint32_t, hw::Igs023Video::kWidth * hw::Igs023Video::kHeight> arrange_fb_buf{};
        if (game_mode_ == GameMode::Arrange && rules_engine.has_visible_arrange_drones()) {
            std::memcpy(arrange_fb_buf.data(), src_fb_448x224, arrange_fb_buf.size() * sizeof(uint32_t));
            rules_engine.render_arrange_drones(arrange_fb_buf.data());
            src_fb_448x224 = arrange_fb_buf.data();
        }

        // Prepare game framebuffer texture (upright 224x448 in Landscape, sideways 448x224 in TATE)
        if (upright) {
            rotate_270_ccw(src_fb_448x224, display_buf.data());
        } else if (tate_flip_180) {
            rotate_180(src_fb_448x224, display_buf.data());
        } else {
            std::memcpy(display_buf.data(), src_fb_448x224,
                        display_buf.size() * sizeof(uint32_t));
        }

        if (hitbox_overlay_) {
            draw_hitbox_overlay(display_buf.data(), dw, dh, upright, tate_flip_180,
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
            if (upright) {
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
        // (tex_tate* holds 224x448 upright buffers; tex_land* holds 448x224 sideways TATE buffers)
        SDL_Texture* active_tex = nullptr;
        if (gfx_filter_ == GraphicsFilter::SharpPixel) {
            active_tex = upright ? tex_tate : tex_land;
            SDL_UpdateTexture(active_tex, nullptr, display_buf.data(), dw * static_cast<int>(sizeof(uint32_t)));
        } else if (gfx_filter_ == GraphicsFilter::SharpBilinear) {
            apply_graphics_filter_2x(gfx_filter_, display_buf.data(), dw, dh, filtered_buf.data());
            active_tex = upright ? tex_tate_2x_lin : tex_land_2x_lin;
            SDL_UpdateTexture(active_tex, nullptr, filtered_buf.data(), (dw * 2) * static_cast<int>(sizeof(uint32_t)));
        } else {
            apply_graphics_filter_2x(gfx_filter_, display_buf.data(), dw, dh, filtered_buf.data());
            active_tex = upright ? tex_tate_2x : tex_land_2x;
            SDL_UpdateTexture(active_tex, nullptr, filtered_buf.data(), (dw * 2) * static_cast<int>(sizeof(uint32_t)));
        }

        SDL_SetRenderDrawColor(renderer, 8, 10, 16, 255);
        SDL_RenderClear(renderer);

        // Draw center game playfield + optional CRT scanlines first
        SDL_RenderCopy(renderer, active_tex, nullptr, &dst_rect);
        draw_scanlines_overlay(renderer, dst_rect, upright, scanlines_);

        // Render M2 ShotTriggers-style Left & Right Sidebars in the pillarbox margins!
        // Throttle full pixel redraw to every 3 frames (~20 Hz) during active play to keep 59.19 FPS locked.
        static uint32_t side_render_tick = 0;
        if (show_sidebars) {
            if ((side_render_tick++ % 3u) == 0u || paused_) {
                ui::render_left_gadget_panel(left_side_buf.data(), roms_,
                                             tracker.telemetry(), tracker.records(),
                                             state_slot_, slot_metas[static_cast<size_t>(state_slot_)],
                                             practice_speed_, autofire_rate_, hitbox_overlay_,
                                             scanlines_, integer_scaling_,
                                             difficulty_, difficulty_mode_, resolved_lang, game_mode_);
                ui::render_right_gadget_panel(right_side_buf.data(),
                                              tracker.telemetry(), tracker.records(),
                                              machine_.inputs(), rapid_fire_held,
                                              volume_percent_, muted_,
                                              now_playing_track, difficulty_mode_,
                                              difficulty_, resolved_lang, game_mode_);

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
                ui::begin_hidpi_overlay();
                render_operator_menu(pause_buf.data(), op_sel, roms_, machine_.inputs(),
                                     nv_snap_count, last_nv_snap);
                ui::upscale_sharp_2x(pause_buf.data(), kMenuW, kMenuH, pause_buf_2x.data());
                ui::flush_hidpi_overlay(pause_buf_2x.data(), kMenuW * 2, kMenuH * 2);
                SDL_UpdateTexture(tex_pause, nullptr, pause_buf_2x.data(), (kMenuW * 2) * 4);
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
                pv.game_mode = game_mode_;
                pv.slowdown_mode = slowdown_mode_;
                pv.firepower_mode = firepower_mode_;
                pv.arrange_wav_count = arrange_wav_count;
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

                ui::begin_hidpi_overlay();
                ui::render_pause_menu_v2(pause_v2_buf.data(), pv);
                ui::upscale_sharp_2x(pause_v2_buf.data(), ui::kPauseCanvasW, ui::kPauseCanvasH, pause_v2_buf_2x.data());
                ui::flush_hidpi_overlay(pause_v2_buf_2x.data(), ui::kPauseCanvasW * 2, ui::kPauseCanvasH * 2);
                SDL_UpdateTexture(tex_pause_v2, nullptr, pause_v2_buf_2x.data(), (ui::kPauseCanvasW * 2) * 4);
                SDL_RenderCopy(renderer, tex_pause_v2, nullptr, &pause_v2_dst_rect);
            }
        }

        SDL_RenderPresent(renderer);

        // Precision hybrid sleep + micro spin-wait for rock-steady 59.1856 Hz arcade pacing,
        // smoothly adjusted by audio-decoupled Black/Death Label Turbo (>1.0x) and CAVE Slowdown (<1.0x)!
        const double speed_mul = paused_ ? 1.0
                               : (practice_speed_ == PracticeSpeed::Half)    ? 2.0
                               : (practice_speed_ == PracticeSpeed::Quarter) ? 4.0
                               : (1.0 / std::clamp(eff_speed, 0.55, 1.35));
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
