#include "ddp2/pause_ui.h"
#include "ddp2/about_ui.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ddp2::ui {

namespace {

const char* const kPauseTabLabels[kPauseTabCount] = {
    "RESUME",
    "SAVESTATES",
    "PRACTICE",
    "DISPLAY",
    "CONTROLS",
    "ABOUT GAME"
};

std::string fmt_score(uint64_t sc) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(sc));
    std::string raw(buf);
    std::string out;
    int n = static_cast<int>(raw.size());
    for (int i = 0; i < n; ++i) {
        if (i > 0 && (n - i) % 3 == 0) out.push_back(',');
        out.push_back(raw[static_cast<size_t>(i)]);
    }
    return out;
}

void draw_row_bg(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, bool selected) {
    if (selected) {
        fill_rect_argb(buf, w, h, x, y, rw, rh, Theme::kBgSelected);
        draw_rect_outline_argb(buf, w, h, x, y, rw, rh, Theme::kAmberBright);
        fill_rect_argb(buf, w, h, x + 1, y + 1, 4, rh - 2, Theme::kAmberBright);
    } else {
        fill_rect_argb(buf, w, h, x, y, rw, rh, Theme::kBgCard);
        draw_rect_outline_argb(buf, w, h, x, y, rw, rh, Theme::kBorderDim);
    }
}

} // namespace

void render_pause_menu_v2(uint32_t* buf, const PauseMenuView& v) {
    constexpr int W = kPauseCanvasW;
    constexpr int H = kPauseCanvasH;

    fill_honeycomb_bg(buf, W, H, 0xFF0E131Fu, 0xFF070A10u);

    // Header Bar
    fill_vgrad(buf, W, H, 0, 3, W, 50, 0xFF1D170Eu, 0xFF0E131Fu);
    draw_wasp_emblem(buf, W, H, 32, 28, 17);
    draw_text_shadow(buf, W, H, 60, 11, "PAUSED - BEE STORM TACTICAL MENU", Theme::kAmberBright, 2);
    if (v.roms) {
        char sub[128];
        std::snprintf(sub, sizeof(sub), "%s  |  %s  |  %s",
                      v.roms->title.c_str(),
                      v.native_mode ? "NATIVE C++20" : "PGM SHELL",
                      graphics_filter_short(v.gfx_filter));
        draw_text_shadow(buf, W, H, 60, 34, sub, Theme::kTextMid, 1);
    }

    // Live REC / PLAY status pill on top right
    if (v.replay_recording) {
        char rbuf[48];
        std::snprintf(rbuf, sizeof(rbuf), "REC %u F", v.replay_rec_frames);
        draw_badge(buf, W, H, W - 120, 16, rbuf, 0xFF3A1018u, Theme::kCrimson, 1);
    } else if (v.replay_playing) {
        char pbuf[48];
        std::snprintf(pbuf, sizeof(pbuf), "PLAY %u/%u", v.replay_play_frame, v.replay_play_total);
        draw_badge(buf, W, H, W - 140, 16, pbuf, 0xFF102834u, Theme::kCyan, 1);
    } else if (v.practice_mods.invincible_drill) {
        draw_badge(buf, W, H, W - 146, 16, "PRACTICE DRILL", 0xFF2C220Cu, Theme::kAmberBright, 1);
    }

    // Top 6-Tab Navigation Strip
    draw_tab_bar(buf, W, H, 18, 60, W - 36, 32, kPauseTabLabels, kPauseTabCount, v.active_tab);

    const int body_x = 18;
    const int body_y = 104;
    const int body_w = W - 36;
    const int body_h = H - body_y - 42;

    if (v.active_tab == kPauseTabResume) {
        // Left: 8 Clean Spacious Quick Actions
        const int left_w = 480;
        draw_tactical_card(buf, W, H, body_x, body_y, left_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        char qs_lbl[64], ql_lbl[64], sp_lbl[64];
        std::snprintf(qs_lbl, sizeof(qs_lbl), "Quick-Save to Slot %d  [F1 / L3]", v.active_slot);
        std::snprintf(ql_lbl, sizeof(ql_lbl), "Quick-Load Slot %d     [F9 / R3]", v.active_slot);
        std::snprintf(sp_lbl, sizeof(sp_lbl), "Practice Speed:  < %s >", practice_speed_short(v.practice_speed));

        const char* labels[8] = {
            "Resume Game",
            qs_lbl,
            ql_lbl,
            sp_lbl,
            "Arcade Operator Menu (DIPs & ROM Test)  [F2]",
            "Reset Arcade Machine  [F3]",
            "Return to Launcher",
            "Quit to Desktop"
        };

        for (int i = 0; i < 8; ++i) {
            const int ry = body_y + 14 + i * 45;
            const bool sel = (v.cursor == i);
            draw_row_bg(buf, W, H, body_x + 14, ry, left_w - 28, 37, sel);
            const uint32_t fg = sel ? Theme::kAmberBright
                              : (i == 7 ? Theme::kCrimson
                               : (i == 6 ? Theme::kAmber : Theme::kTextHi));
            draw_text_shadow(buf, W, H, body_x + 30, ry + 14,
                             (sel ? "> " : "  ") + std::string(labels[i]), fg, 1);
        }

        // Right: Live Run Telemetry Briefing Card
        const int rx = body_x + left_w + 14;
        const int rw = body_w - left_w - 14;
        draw_tactical_card(buf, W, H, rx, body_y, rw, body_h, Theme::kBgPanel, Theme::kBorderAmber, Theme::kCyan);
        draw_text_shadow(buf, W, H, rx + 16, body_y + 14, "LIVE RUN SNAPSHOT", Theme::kAmberBright, 1);

        int ty = body_y + 38;
        auto kv = [&](const char* k, const std::string& val, uint32_t col) {
            draw_text_shadow(buf, W, H, rx + 16, ty, k, Theme::kTextDim, 1);
            draw_text_shadow(buf, W, H, rx + 136, ty, val, col, 1);
            ty += 21;
        };

        kv("STATUS",       v.telemetry.in_game ? "IN COMBAT" : "ATTRACT / MENU",
                           v.telemetry.in_game ? Theme::kEmerald : Theme::kTextMid);
        kv("STAGE",        v.telemetry.stage > 0
                               ? ("STAGE " + std::to_string(v.telemetry.stage))
                               : "---", Theme::kAmberBright);
        kv("SCORE",        fmt_score(v.telemetry.score), Theme::kTextHi);
        kv("SHOT POWER",   v.telemetry.power_level >= 4
                               ? "LV 4 / 4 (MAX)"
                               : ("LV " + std::to_string(v.telemetry.power_level) + " / 4"),
                           Theme::kAmber);
        kv("LIVES / BOMBS", std::to_string(v.telemetry.lives) + " / " + std::to_string(v.telemetry.bombs),
                           Theme::kCyan);
        kv("ACTIVE SLOT",  "SLOT " + std::to_string(v.active_slot) +
                           (v.slots[static_cast<size_t>(v.active_slot)].exists ? " [SAVED]" : " [EMPTY]"),
                           v.slots[static_cast<size_t>(v.active_slot)].exists ? Theme::kEmerald : Theme::kTextDim);
        kv("UPSCALER",     graphics_filter_name(v.gfx_filter), Theme::kCyan);
        kv("ZOOM / ASPECT", std::to_string(v.display_zoom_percent) + "%  " + (v.arcade_aspect ? "3:4 CRT" : "1:2 RAW"),
                           Theme::kTextHi);
        {
            char lbuf[40];
            std::snprintf(lbuf, sizeof(lbuf), "%.1f ms (%.2ff)",
                          v.measured_lag_ms, v.measured_lag_ms / 16.896);
            kv("PIPELINE LAG", lbuf, v.measured_lag_ms <= 8.0 ? Theme::kEmerald : Theme::kAmber);
        }

        draw_tactical_card(buf, W, H, rx + 14, body_y + body_h - 104, rw - 28, 88, 0xFF101622u, Theme::kBorderDim, 0);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 94, "QUICK TIPS", Theme::kAmber, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 76, "- LB/RB or Q/E switches tabs", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 60, "- ABOUT GAME p.6 explains", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 46, "  Practice Mode & Input Lag!", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 30, "- CONTROLS tab remaps keys/pad", Theme::kTextMid, 1);
    } else if (v.active_tab == kPauseTabStates) {
        // 2x5 Visual Savestate Slot Browser
        draw_tactical_card(buf, W, H, body_x, body_y, body_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);
        draw_text_shadow(buf, W, H, body_x + 16, body_y + 12,
                         "10-SLOT HARDWARE SAVESTATE BROWSER  (FULL 68K + ARM7 + Z80 + VIDEO + AUDIO)",
                         Theme::kAmberBright, 1);
        draw_text_shadow(buf, W, H, body_x + 16, body_y + 28,
                         "[ENTER / A] Load Slot     [S / X] Save Slot     [DEL / Y] Clear Slot     Active Slot Highlighted",
                         Theme::kTextMid, 1);

        const int col_w = (body_w - 44) / 2;
        const int card_h = 62;
        for (int i = 0; i < 10; ++i) {
            const int col = i / 5;
            const int row = i % 5;
            const int sx = body_x + 16 + col * (col_w + 12);
            const int sy = body_y + 50 + row * (card_h + 6);
            const bool sel = (v.cursor == i);
            const bool is_active = (v.active_slot == i);
            const auto& meta = v.slots[static_cast<size_t>(i)];

            draw_row_bg(buf, W, H, sx, sy, col_w, card_h, sel);
            char title[32];
            std::snprintf(title, sizeof(title), "SLOT %d", i);
            draw_text_shadow(buf, W, H, sx + 14, sy + 10, title,
                             sel ? Theme::kAmberBright : Theme::kTextHi, 2);

            if (is_active) {
                draw_badge(buf, W, H, sx + 110, sy + 10, "ACTIVE", 0xFF33260Eu, Theme::kAmberBright, 1);
            }
            if (meta.exists) {
                draw_badge(buf, W, H, sx + col_w - 72, sy + 10, "SAVED", 0xFF102A1Du, Theme::kEmerald, 1);
                char info[96];
                std::snprintf(info, sizeof(info), "%s   |   %llu KB",
                              meta.timestamp.c_str(),
                              static_cast<unsigned long long>((meta.size_bytes + 1023u) / 1024u));
                draw_text_shadow(buf, W, H, sx + 14, sy + 38, info, Theme::kTextMid, 1);
            } else {
                draw_badge(buf, W, H, sx + col_w - 72, sy + 10, "EMPTY", 0xFF1C202Cu, Theme::kTextDim, 1);
                draw_text_shadow(buf, W, H, sx + 14, sy + 38, "Press [S / X] to save current game state", Theme::kTextDim, 1);
            }
        }
    } else if (v.active_tab == kPauseTabPractice) {
        // Left Pane: 10 Stage/Boss Practice Presets | Right Pane: Live Training Tools + Replays
        const int left_w = 434;
        const int right_x = body_x + left_w + 12;
        const int right_w = body_w - left_w - 12;

        // Left: Stage/Boss Presets
        draw_tactical_card(buf, W, H, body_x, body_y, left_w, body_h, Theme::kBgPanel,
                           v.practice_pane == 0 ? Theme::kAmber : Theme::kBorderDim, Theme::kAmber);
        draw_text_shadow(buf, W, H, body_x + 12, body_y + 8,
                         "STAGE & BOSS BOOKMARKS  [S/X: Save Spot] [A/ENT: Warp]",
                         v.practice_pane == 0 ? Theme::kAmberBright : Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, body_x + 12, body_y + 22,
                         "SAVED = Ready to warp   PINNED = Retry with [R / LB] in-game", Theme::kCyan, 1);

        for (int i = 0; i < kPracticePresetCount; ++i) {
            const int ry = body_y + 40 + i * 34;
            const bool sel = (v.practice_pane == 0 && v.practice_preset_cursor == i);
            const auto& ps = v.presets[static_cast<size_t>(i)];
            draw_row_bg(buf, W, H, body_x + 10, ry, left_w - 20, 30, sel);
            draw_badge(buf, W, H, body_x + 16, ry + 6, ps.meta.short_tag,
                       ps.meta.is_boss ? 0xFF34141Cu : 0xFF162236u,
                       ps.meta.is_boss ? Theme::kCrimson : Theme::kCyan, 1);
            draw_text_shadow(buf, W, H, body_x + 68, ry + 11, ps.meta.title,
                             sel ? Theme::kAmberBright : Theme::kTextHi, 1);
            if (ps.captured) {
                const bool pinned = (v.active_practice_preset == i);
                draw_badge(buf, W, H, body_x + left_w - (pinned ? 82 : 76), ry + 6,
                           pinned ? "PINNED" : "SAVED",
                           pinned ? 0xFF34240Cu : 0xFF102A1Du,
                           pinned ? Theme::kAmberBright : Theme::kEmerald, 1);
            } else {
                draw_text_shadow(buf, W, H, body_x + left_w - 66, ry + 11, "EMPTY", Theme::kTextDim, 1);
            }
        }

        // Right: Live Training Room + Replay Recorder/Player
        draw_tactical_card(buf, W, H, right_x, body_y, right_w, body_h, Theme::kBgPanel,
                           v.practice_pane == 1 ? Theme::kCyan : Theme::kBorderDim, Theme::kCyan);
        draw_text_shadow(buf, W, H, right_x + 12, body_y + 10,
                         "TRAINING TOOLS & REPLAYS (.ddp2rep)",
                         v.practice_pane == 1 ? Theme::kCyan : Theme::kTextMid, 1);

        // Tools (indices 0..5) + up to 5 recent replays (indices 6..10)
        std::string rec_lbl = v.replay_recording
            ? ("STOP & SAVE REPLAY  (" + std::to_string(v.replay_rec_frames) + " frames)")
            : "Start Recording Deterministic Replay";
        std::string inv_lbl = std::string("Invincible Drill Mode:  ") +
            (v.practice_mods.invincible_drill ? "[ON - PRACTICE]" : "[OFF]");
        std::string play_lbl = v.replay_playing
            ? ("Stop Replay Playback (" + std::to_string(v.replay_play_frame) + "/" + std::to_string(v.replay_play_total) + ")")
            : "Grant MAX Shot Power (LV 4)";

        const std::string tool_labels[6] = {
            rec_lbl,
            play_lbl,
            "Refill Bombs (5) & Full Energy Bar",
            "Grant 5 Lives (Training Room)",
            inv_lbl,
            "Practice Speed: < " + std::string(practice_speed_short(v.practice_speed)) + " >"
        };

        for (int i = 0; i < 6; ++i) {
            const int ry = body_y + 32 + i * 32;
            const bool sel = (v.practice_pane == 1 && v.practice_tool_cursor == i);
            draw_row_bg(buf, W, H, right_x + 10, ry, right_w - 20, 28, sel);
            const uint32_t col = (i == 0 && v.replay_recording) ? Theme::kCrimson
                               : sel ? Theme::kAmberBright : Theme::kTextHi;
            draw_text_shadow(buf, W, H, right_x + 20, ry + 10,
                             (sel ? "> " : "  ") + tool_labels[i], col, 1);
        }

        // Saved Replays List
        const int rep_hdr_y = body_y + 230;
        draw_text_shadow(buf, W, H, right_x + 12, rep_hdr_y, "SAVED REPLAYS (SELECT & PRESS ENTER/A TO WATCH):", Theme::kAmber, 1);
        if (v.replays.empty()) {
            draw_text_shadow(buf, W, H, right_x + 16, rep_hdr_y + 22,
                             "No replays yet. Start recording above!", Theme::kTextDim, 1);
        } else {
            const int shown = std::min<int>(5, static_cast<int>(v.replays.size()));
            for (int i = 0; i < shown; ++i) {
                const int ry = rep_hdr_y + 18 + i * 27;
                const bool sel = (v.practice_pane == 1 && v.practice_tool_cursor == 6 + i);
                const auto& r = v.replays[static_cast<size_t>(i)];
                draw_row_bg(buf, W, H, right_x + 10, ry, right_w - 20, 24, sel);
                char rline[96];
                const int sec = static_cast<int>(r.frame_count / 60u);
                std::snprintf(rline, sizeof(rline), "%s  %d:%02d  SC:%s",
                              r.set_name.c_str(), sec / 60, sec % 60, fmt_score(r.final_score).c_str());
                draw_text_shadow(buf, W, H, right_x + 18, ry + 8, rline,
                                 sel ? Theme::kAmberBright : Theme::kCyan, 1);
            }
        }
    } else if (v.active_tab == kPauseTabDisplay) {
        // Clean 10-row Display & Audio Settings Tab
        draw_tactical_card(buf, W, H, body_x, body_y, body_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        struct DispRow { const char* label; std::string val; float slider; };
        std::vector<DispRow> rows = {
            { "Fullscreen Desktop Mode  [Alt+Enter]", v.fullscreen ? "ON" : "OFF", -1.0f },
            { "Screen Orientation  [F4]",             v.tate_mode ? "TATE (Vertical)" : "Landscape", -1.0f },
            { "Aspect Ratio",                         v.arcade_aspect ? "3:4 Arcade CRT (Authentic)" : "1:2 Raw Pixel", -1.0f },
            { "Screen Size Zoom (Cave X360 Style)",   std::to_string(v.display_zoom_percent) + "%",
                                                      static_cast<float>(v.display_zoom_percent - 75) / 75.0f },
            { "HD Graphics Filter / Upscaler",        graphics_filter_name(v.gfx_filter), -1.0f },
            { "CRT Scanlines",                        scanline_mode_name(v.scanlines), -1.0f },
            { "Integer Pixel Scaling",                v.integer_scaling ? "ON" : "OFF", -1.0f },
            { "M2 Side-Panel Gadgets",                v.side_gadgets ? "ON (Widescreen Sidebars)" : "OFF", -1.0f },
            { "Live Hitbox / Sprite Overlay  [H]",    v.hitbox_overlay ? "ON" : "OFF", -1.0f },
            { "Master Audio Volume  [- / =]",         v.muted ? "MUTED" : (std::to_string(v.volume_percent) + "%"),
                                                      v.muted ? 0.0f : static_cast<float>(v.volume_percent) / 100.0f },
        };

        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const int ry = body_y + 14 + i * 37;
            const bool sel = (v.cursor == i);
            draw_row_bg(buf, W, H, body_x + 14, ry, body_w - 28, 32, sel);
            draw_text_shadow(buf, W, H, body_x + 30, ry + 12,
                             (sel ? "> " : "  ") + std::string(rows[static_cast<size_t>(i)].label),
                             sel ? Theme::kAmberBright : Theme::kTextHi, 1);

            const int vx = body_x + 440;
            if (rows[static_cast<size_t>(i)].slider >= 0.0f) {
                draw_slider_bar(buf, W, H, vx, ry + 9, 230, 14,
                                rows[static_cast<size_t>(i)].slider,
                                sel ? Theme::kAmberBright : Theme::kCyan);
                draw_text_shadow(buf, W, H, vx + 244, ry + 12,
                                 rows[static_cast<size_t>(i)].val,
                                 sel ? Theme::kAmberBright : Theme::kTextHi, 1);
            } else {
                draw_text_shadow(buf, W, H, vx, ry + 12,
                                 "< " + rows[static_cast<size_t>(i)].val + " >",
                                 sel ? Theme::kAmberBright : Theme::kCyan, 1);
            }
        }
    } else if (v.active_tab == kPauseTabControls) {
        // Full In-Menu Button Remapper (Autofire + 14 Actions + Reset Defaults = 16 rows, paginated smoothly)
        draw_tactical_card(buf, W, H, body_x, body_y, body_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        draw_text_shadow(buf, W, H, body_x + 16, body_y + 10,
                         "IN-MENU CONTROLS REMAPPER  -  [ENTER/A] Rebind Key or Controller Button   [DEL/Y] Clear",
                         Theme::kAmberBright, 1);

        // Table Header
        const int hdr_y = body_y + 28;
        fill_rect_argb(buf, W, H, body_x + 14, hdr_y, body_w - 28, 20, 0xFF141B2Au);
        draw_text_shadow(buf, W, H, body_x + 26,  hdr_y + 6, "ACTION",         Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 310, hdr_y + 6, "KEYBOARD",       Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 510, hdr_y + 6, "GAMEPAD",        Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 670, hdr_y + 6, "ARCADE STICK",   Theme::kTextDim, 1);

        // Total rows = 16 (row 0 = Autofire Rate, rows 1..14 = 14 BindableActions, row 15 = Reset Defaults)
        constexpr int kTotalCtrlRows = 16;
        constexpr int kVisibleRows = 12;
        int scroll = 0;
        if (v.cursor >= kVisibleRows) scroll = v.cursor - kVisibleRows + 1;
        scroll = std::clamp(scroll, 0, kTotalCtrlRows - kVisibleRows);

        for (int vi = 0; vi < kVisibleRows; ++vi) {
            const int row = scroll + vi;
            const int ry = body_y + 52 + vi * 28;
            const bool sel = (v.cursor == row);
            draw_row_bg(buf, W, H, body_x + 14, ry, body_w - 28, 24, sel);

            if (row == 0) {
                draw_text_shadow(buf, W, H, body_x + 26, ry + 8,
                                 (sel ? "> " : "  ") + std::string("Rapid-Fire Autofire Cadence"),
                                 sel ? Theme::kAmberBright : Theme::kTextHi, 1);
                draw_text_shadow(buf, W, H, body_x + 310, ry + 8,
                                 "< " + std::string(autofire_rate_name(v.autofire_rate)) + " >",
                                 Theme::kCyan, 1);
            } else if (row <= static_cast<int>(kBindableActionCount)) {
                const auto act = static_cast<BindableAction>(row - 1);
                draw_text_shadow(buf, W, H, body_x + 26, ry + 8,
                                 (sel ? "> " : "  ") + std::string(bindable_action_name(act)),
                                 sel ? Theme::kAmberBright : Theme::kTextHi, 1);
                if (v.input_remap) {
                    const auto& b = v.input_remap->binding(act);
                    std::string keys = scancode_display_name(b.key_primary);
                    if (b.key_secondary >= 0) keys += " / " + scancode_display_name(b.key_secondary);
                    draw_text_shadow(buf, W, H, body_x + 310, ry + 8, keys, Theme::kEmerald, 1);
                    draw_text_shadow(buf, W, H, body_x + 510, ry + 8, pad_button_display_name(b.pad_button), Theme::kCyan, 1);
                    draw_text_shadow(buf, W, H, body_x + 670, ry + 8, raw_joy_button_display_name(b.raw_joy_button), Theme::kAmber, 1);
                }
            } else {
                draw_text_shadow(buf, W, H, body_x + 26, ry + 8,
                                 (sel ? "> " : "  ") + std::string("Reset All Controls to Default"),
                                 Theme::kCrimson, 1);
            }
        }

        // Modal capture overlay when listening for a key / controller button press!
        if (v.remapping_active) {
            const int mw = 540, mh = 124;
            const int mx = (W - mw) / 2, my = (H - mh) / 2;
            draw_tactical_card(buf, W, H, mx, my, mw, mh, 0xFF1A140Cu, Theme::kAmberBright, Theme::kAmberBright);
            const auto act = static_cast<BindableAction>(std::clamp(v.remapping_action, 0, static_cast<int>(kBindableActionCount) - 1));
            draw_text_shadow(buf, W, H, mx + 26, my + 20, "REBINDING: " + std::string(bindable_action_name(act)), Theme::kAmberBright, 2);
            draw_text_shadow(buf, W, H, mx + 26, my + 58, "PRESS ANY KEYBOARD KEY, GAMEPAD BUTTON, OR ARCADE STICK BUTTON", Theme::kTextHi, 1);
            draw_text_shadow(buf, W, H, mx + 26, my + 84, "Press [ESC] to cancel without changing.", Theme::kTextMid, 1);
        }
    } else {
        // Tab 5: Illustrated 5-page About This Game Encyclopedia!
        render_about_game_panel(buf, W, H, body_x, body_y, body_w, body_h, v.about_page);
    }

    // Bottom status / controls footer
    fill_rect_argb(buf, W, H, 0, H - 32, W, 29, 0xFF0C101Au);
    if (!v.status_banner.empty()) {
        draw_text_shadow(buf, W, H, 20, H - 22, v.status_banner, Theme::kAmberBright, 1);
    } else {
        draw_text_shadow(buf, W, H, 20, H - 22,
                         "LB/RB or Q/E: Tabs   UP/DN: Select   LEFT/RIGHT: Adjust   ENTER/A: Confirm   ESC/B: Resume",
                         Theme::kTextMid, 1);
    }
}

} // namespace ddp2::ui
