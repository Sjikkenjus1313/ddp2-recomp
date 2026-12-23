#include "ddp2/pause_ui.h"
#include "ddp2/about_ui.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/soundtrack.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ddp2::ui {

namespace {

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

const char* localized_diff(GameDifficulty d, UiLanguage lang) {
    switch (d) {
        case GameDifficulty::Easy:     return tr(StrId::DiffEasy, lang);
        case GameDifficulty::Normal:   return tr(StrId::DiffNormal, lang);
        case GameDifficulty::Hard:     return tr(StrId::DiffHard, lang);
        case GameDifficulty::VeryHard: return tr(StrId::DiffVeryHard, lang);
    }
    return tr(StrId::DiffNormal, lang);
}

} // namespace

void render_pause_menu_v2(uint32_t* buf, const PauseMenuView& v) {
    constexpr int W = kPauseCanvasW;
    constexpr int H = kPauseCanvasH;
    const UiLanguage L = v.resolved_lang;

    fill_honeycomb_bg(buf, W, H);

    // Armored Steel Header Bulkhead
    std::string sub_str;
    if (v.roms) {
        char sub[160];
        std::snprintf(sub, sizeof(sub), "%s  |  %s  |  %s  |  %s",
                      v.roms->title.c_str(),
                      v.native_mode ? "NATIVE C++20" : "PGM SHELL",
                      difficulty_short(v.difficulty),
                      graphics_filter_short(v.gfx_filter));
        sub_str = sub;
    }
    std::string badge_str;
    bool badge_ok = v.native_mode;
    if (v.replay_recording) {
        char rbuf[48];
        std::snprintf(rbuf, sizeof(rbuf), "REC %u F", v.replay_rec_frames);
        badge_str = rbuf;
        badge_ok = false;
    } else if (v.replay_playing) {
        char pbuf[48];
        std::snprintf(pbuf, sizeof(pbuf), "PLAY %u/%u", v.replay_play_frame, v.replay_play_total);
        badge_str = pbuf;
        badge_ok = false;
    } else if (v.practice_mods.invincible_drill) {
        badge_str = "PRACTICE DRILL";
        badge_ok = true;
    } else if (v.game_mode != GameMode::Arcade) {
        badge_str = std::string(game_mode_short(v.game_mode)) + ":" + difficulty_short(v.difficulty);
        badge_ok = (v.game_mode != GameMode::DeathLabel);
    } else {
        badge_str = std::string(difficulty_mode_short(v.difficulty_mode)) + ":" + difficulty_short(v.difficulty);
        badge_ok = (v.difficulty != GameDifficulty::VeryHard);
    }
    draw_beestorm_header(buf, W, H, sub_str, badge_str, badge_ok, true);

    // Top 7-Tab Localized Navigation Strip
    const char* tab_labels[kPauseTabCount] = {
        tr(StrId::PauseTabResume, L),
        tr(StrId::PauseTabStates, L),
        tr(StrId::PauseTabPractice, L),
        tr(StrId::PauseTabGame, L),
        tr(StrId::PauseTabDisplay, L),
        tr(StrId::PauseTabControls, L),
        tr(StrId::PauseTabAbout, L),
    };
    draw_tab_bar(buf, W, H, 18, 60, W - 36, 32, tab_labels, kPauseTabCount, v.active_tab);

    const int body_x = 18;
    const int body_y = 104;
    const int body_w = W - 36;
    const int body_h = H - body_y - 42;

    if (v.active_tab == kPauseTabResume) {
        // Left: 8 Clean Spacious Quick Actions
        const int left_w = 480;
        draw_tactical_card(buf, W, H, body_x, body_y, left_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        std::string qs_lbl = std::string(tr(StrId::ActQuickSave, L)) + " (" + std::to_string(v.active_slot) + ") [F1]";
        std::string ql_lbl = std::string(tr(StrId::ActQuickLoad, L)) + " (" + std::to_string(v.active_slot) + ") [F9]";
        std::string sp_lbl = std::string(tr(StrId::PracSpeed, L)) + ":  < " + practice_speed_short(v.practice_speed) + " >";

        const std::string labels[8] = {
            tr(StrId::ActResumeGame, L),
            qs_lbl,
            ql_lbl,
            sp_lbl,
            tr(StrId::ActOperatorMenu, L),
            tr(StrId::ActSoftReset, L),
            tr(StrId::ActReturnLauncher, L),
            tr(StrId::ActQuitDesktop, L)
        };

        for (int i = 0; i < 8; ++i) {
            const int ry = body_y + 14 + i * 45;
            const bool sel = (v.cursor == i);
            draw_row_bg(buf, W, H, body_x + 14, ry, left_w - 28, 37, sel);
            const uint32_t fg = sel ? Theme::kAmberBright
                              : (i == 7 ? Theme::kCrimson
                               : (i == 6 ? Theme::kAmber : Theme::kTextHi));
            draw_text_shadow(buf, W, H, body_x + 30, ry + 14,
                             (sel ? "> " : "  ") + labels[i], fg, 1);
        }

        // Right: Live Run Telemetry Briefing Card
        const int rx = body_x + left_w + 14;
        const int rw = body_w - left_w - 14;
        draw_tactical_card(buf, W, H, rx, body_y, rw, body_h, Theme::kBgPanel, Theme::kBorderAmber, Theme::kCyan);
        draw_text_shadow(buf, W, H, rx + 16, body_y + 14, "LIVE RUN SNAPSHOT", Theme::kAmberBright, 1);

        int ty = body_y + 38;
        auto kv = [&](const char* k, const std::string& val, uint32_t col) {
            draw_text_shadow(buf, W, H, rx + 16, ty, k, Theme::kTextDim, 1);
            draw_text_shadow(buf, W, H, rx + 132, ty, val, col, 1);
            ty += 21;
        };

        kv("STATUS",       v.telemetry.in_game ? "IN COMBAT" : "ATTRACT / MENU",
                           v.telemetry.in_game ? Theme::kEmerald : Theme::kTextMid);
        kv("MODE",         std::string(game_mode_short(v.game_mode)) + " / " +
                               difficulty_short(v.difficulty) + " / SLOW:" + slowdown_mode_short(v.slowdown_mode),
                           (v.game_mode == GameMode::DeathLabel) ? Theme::kCrimson
                           : (v.game_mode == GameMode::BlackLabel) ? Theme::kAmberBright
                           : (v.game_mode == GameMode::Arrange) ? Theme::kEmerald : Theme::kCyan);
        kv("STAGE",        v.telemetry.stage > 0
                               ? ("STAGE " + std::to_string(v.telemetry.stage) + " - " + ddp2_stage_name(v.telemetry.stage)).substr(0, 22)
                               : "---", Theme::kAmberBright);
        kv("SCORE",        fmt_score(v.telemetry.score), Theme::kTextHi);
        const std::string lives_str = (v.telemetry.lives <= 0)
            ? std::string("0 (LAST)")
            : (std::to_string(v.telemetry.lives) + " RES");
        const std::string weapon_str = v.telemetry.is_energy_style
            ? ("ENERGY " + std::to_string(v.telemetry.energy_pct) + "%")
            : (std::to_string(v.telemetry.bombs) + " BOMBS");
        kv("LIVES / BOMBS", lives_str + "  /  " + weapon_str, Theme::kCyan);
        kv("ACTIVE SLOT",  "SLOT " + std::to_string(v.active_slot) +
                           (v.slots[static_cast<size_t>(v.active_slot)].exists ? " [SAVED]" : " [EMPTY]"),
                           v.slots[static_cast<size_t>(v.active_slot)].exists ? Theme::kEmerald : Theme::kTextDim);
        kv("UPSCALER",     graphics_filter_name(v.gfx_filter), Theme::kCyan);

        const auto& ost = soundtrack_catalog()[static_cast<size_t>(std::clamp(v.now_playing_track, 0, kSoundtrackCount - 1))];
        char np[64];
        std::snprintf(np, sizeof(np), "TRK %02d: %.18s", ost.track_num, ost.title_en);
        kv("NOW PLAYING",  np, Theme::kEmerald);

        draw_tactical_card(buf, W, H, rx + 14, body_y + body_h - 104, rw - 28, 88, 0xFF101622u, Theme::kBorderDim, 0);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 94, "QUICK TIPS", Theme::kAmber, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 76, "- GAMEPLAY tab: Difficulty, Lives,", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 62, "  Extends, Language & OST Jukebox!", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 46, "- ABOUT p.6/p.7: Practice & Secrets", Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, rx + 24, body_y + body_h - 30, "- LB/RB or Q/E switches tabs fast", Theme::kTextMid, 1);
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
            draw_hi_text(buf, W, H, sx + 14, sy + 11, title,
                         sel ? 0xFFFFF8C4u : 0xFFFFFFFFu,
                         sel ? 0xFFE69618u : 0xFFA4B8C4u,
                         HiFontSize::Medium);

            if (is_active) {
                draw_badge(buf, W, H, sx + 110, sy + 10, "ACTIVE", 0xFF33260Eu, Theme::kAmberBright, 1);
            }
            if (meta.exists) {
                draw_badge(buf, W, H, sx + col_w - 78, sy + 10, tr(StrId::ValSaved, L), 0xFF102A1Du, Theme::kEmerald, 1);
                char info[96];
                std::snprintf(info, sizeof(info), "%s   |   %llu KB",
                              meta.timestamp.c_str(),
                              static_cast<unsigned long long>((meta.size_bytes + 1023u) / 1024u));
                draw_text_shadow(buf, W, H, sx + 14, sy + 38, info, Theme::kTextMid, 1);
            } else {
                draw_badge(buf, W, H, sx + col_w - 78, sy + 10, tr(StrId::ValEmpty, L), 0xFF1C202Cu, Theme::kTextDim, 1);
                draw_text_shadow(buf, W, H, sx + 14, sy + 38, "Press [S / X] to save current game state", Theme::kTextDim, 1);
            }
        }
    } else if (v.active_tab == kPauseTabPractice) {
        // Left Pane: 10 Stage/Boss Practice Presets | Right Pane: Live Training Tools + Replays
        const int left_w = 434;
        const int right_x = body_x + left_w + 12;
        const int right_w = body_w - left_w - 12;

        draw_tactical_card(buf, W, H, body_x, body_y, left_w, body_h, Theme::kBgPanel,
                           v.practice_pane == 0 ? Theme::kAmber : Theme::kBorderDim, Theme::kAmber);
        draw_text_shadow(buf, W, H, body_x + 12, body_y + 8,
                         tr(StrId::PracBookmarksHdr, L),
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
                draw_badge(buf, W, H, body_x + left_w - (pinned ? 86 : 80), ry + 6,
                           pinned ? tr(StrId::ValPinned, L) : tr(StrId::ValSaved, L),
                           pinned ? 0xFF34240Cu : 0xFF102A1Du,
                           pinned ? Theme::kAmberBright : Theme::kEmerald, 1);
            } else {
                draw_text_shadow(buf, W, H, body_x + left_w - 72, ry + 11, tr(StrId::ValEmpty, L), Theme::kTextDim, 1);
            }
        }

        draw_tactical_card(buf, W, H, right_x, body_y, right_w, body_h, Theme::kBgPanel,
                           v.practice_pane == 1 ? Theme::kCyan : Theme::kBorderDim, Theme::kCyan);
        draw_text_shadow(buf, W, H, right_x + 12, body_y + 10,
                         tr(StrId::PracToolsHdr, L),
                         v.practice_pane == 1 ? Theme::kCyan : Theme::kTextMid, 1);

        std::string rec_lbl = v.replay_recording
            ? (std::string(tr(StrId::PracStopRec, L)) + " (" + std::to_string(v.replay_rec_frames) + "f)")
            : std::string(tr(StrId::PracStartRec, L));
        std::string inv_lbl = std::string(tr(StrId::PracInvincible, L)) + ":  " +
            (v.practice_mods.invincible_drill ? std::string("[") + tr(StrId::ValOn, L) + "]" : std::string("[") + tr(StrId::ValOff, L) + "]");
        std::string play_lbl = v.replay_playing
            ? ("Stop Replay (" + std::to_string(v.replay_play_frame) + "/" + std::to_string(v.replay_play_total) + ")")
            : std::string(tr(StrId::PracGrantMaxPow, L));

        const std::string tool_labels[6] = {
            rec_lbl,
            play_lbl,
            tr(StrId::PracRefillBombs, L),
            tr(StrId::PracGrantLives, L),
            inv_lbl,
            std::string(tr(StrId::PracSpeed, L)) + ": < " + std::string(practice_speed_short(v.practice_speed)) + " >"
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

        const int rep_hdr_y = body_y + 230;
        draw_text_shadow(buf, W, H, right_x + 12, rep_hdr_y, tr(StrId::PracSavedReplays, L), Theme::kAmber, 1);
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
    } else if (v.active_tab == kPauseTabGame) {
        // V1.3 GAMEPLAY, GAME MODES (ARRANGE / BLACK LABEL / DEATH LABEL), CAVE SLOWDOWN & SCOREBOARD TAB
        const int left_w = 478;
        const int right_x = body_x + left_w + 12;
        const int right_w = body_w - left_w - 12;

        // Left Card: 11 Gameplay, Game Mode, Slowdown, Localization & Stage PB Reset Controls
        draw_tactical_card(buf, W, H, body_x, body_y, left_w, body_h, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
        draw_text_shadow(buf, W, H, body_x + 14, body_y + 8, tr(StrId::LauncherSettingsGameplay, L), Theme::kAmberBright, 1);

        const auto& jtk = soundtrack_catalog()[static_cast<size_t>(std::clamp(v.jukebox_track, 0, kSoundtrackCount - 1))];
        char jb_val[64];
        std::snprintf(jb_val, sizeof(jb_val), "TRK %02d: %.18s", jtk.track_num, jtk.title_en);

        char rst_val[64];
        if (v.confirm_reset_bests) {
            std::snprintf(rst_val, sizeof(rst_val), "PRESS AGAIN TO CONFIRM!");
        } else if (v.game_mode == GameMode::Arcade) {
            std::snprintf(rst_val, sizeof(rst_val), "[%s:%s] [ENTER/A]",
                          difficulty_mode_short(v.difficulty_mode), difficulty_short(v.difficulty));
        } else {
            std::snprintf(rst_val, sizeof(rst_val), "[%s:%s] [ENTER/A]",
                          game_mode_short(v.game_mode), difficulty_short(v.difficulty));
        }

        const uint32_t gm_col = (v.game_mode == GameMode::DeathLabel) ? Theme::kCrimson
                              : (v.game_mode == GameMode::BlackLabel) ? Theme::kAmberBright
                              : (v.game_mode == GameMode::Arrange)    ? Theme::kEmerald : Theme::kCyan;

        struct GameRow { const char* lbl; std::string val; uint32_t col; };
        const GameRow rows[12] = {
            { tr(StrId::LblGameMode, L),        tr_game_mode(v.game_mode, L), gm_col },
            { tr(StrId::LblCaveSlowdown, L),    tr_slowdown_mode(v.slowdown_mode, L), Theme::kCyan },
            { tr(StrId::LblFirepower, L),       firepower_mode_name(v.firepower_mode),
              (v.firepower_mode == FirepowerMode::Overdrive) ? Theme::kCrimson
              : (v.firepower_mode == FirepowerMode::Arcade) ? Theme::kTextMid : Theme::kEmerald },
            { tr(StrId::LblDifficulty, L),      localized_diff(v.difficulty, L),
              (v.difficulty == GameDifficulty::VeryHard) ? Theme::kCrimson
              : (v.difficulty == GameDifficulty::Hard) ? Theme::kAmberBright : Theme::kEmerald },
            { tr(StrId::LblDifficultyMode, L),  difficulty_mode_name(v.difficulty_mode),
              (v.difficulty_mode == DifficultyMode::ArcadeOperator) ? Theme::kCyan
              : (v.difficulty_mode == DifficultyMode::RecompOverdrive) ? Theme::kAmberBright : Theme::kEmerald },
            { tr(StrId::LblStartingLives, L),   std::to_string(v.starting_lives), Theme::kCyan },
            { tr(StrId::LblExtendBonus, L),     extend_mode_name(v.extend_mode), Theme::kEmerald },
            { tr(StrId::LblStage7Tlb, L),       (v.unlock_stage7_tlb || v.game_mode == GameMode::BlackLabel || v.game_mode == GameMode::DeathLabel)
                                                    ? tr(StrId::ValOn, L) : tr(StrId::ValOff, L),
              (v.unlock_stage7_tlb || v.game_mode == GameMode::BlackLabel || v.game_mode == GameMode::DeathLabel)
                  ? Theme::kAmberBright : Theme::kTextDim },
            { tr(StrId::LblLanguage, L),        ui_language_name(v.language_pref), Theme::kCyan },
            { tr(StrId::LblSoundtrack, L),      jb_val, Theme::kAmber },
            { tr(StrId::LblJukeboxPlay, L),     "SEND Z80 CMD [ENTER/A]", Theme::kEmerald },
            { tr(StrId::LblResetStageBests, L), rst_val, v.confirm_reset_bests ? Theme::kCrimson : Theme::kAmber },
        };

        for (int i = 0; i < 12; ++i) {
            const int ry = body_y + 24 + i * 27;
            const bool sel = (v.cursor == i);
            draw_row_bg(buf, W, H, body_x + 12, ry, left_w - 24, 24, sel);
            draw_text_shadow(buf, W, H, body_x + 18, ry + 7,
                             (sel ? "> " : "  ") + std::string(rows[i].lbl),
                             sel ? Theme::kAmberBright : Theme::kTextHi, 1);
            const bool is_action = (i >= 10);
            const uint32_t vcol = (i == 11 && v.confirm_reset_bests)
                                      ? Theme::kCrimson
                                      : (sel ? Theme::kAmberBright : rows[i].col);
            draw_text_shadow(buf, W, H, body_x + 196, ry + 7,
                             (is_action ? "" : "< ") + rows[i].val + (is_action ? "" : " >"),
                             vcol, 1);
        }

        // Bottom note inside left card
        if (v.game_mode == GameMode::Arrange) {
            char arr_note[96];
            std::snprintf(arr_note, sizeof(arr_note),
                          "ARRANGE: LV5 Start, Top-Graze Energy, +40%% Boss HP | Custom WAVs: %d/20",
                          v.arrange_wav_count);
            draw_text_shadow(buf, W, H, body_x + 14, body_y + body_h - 18, arr_note, Theme::kEmerald, 1);
        } else if (v.game_mode == GameMode::BlackLabel || v.game_mode == GameMode::DeathLabel) {
            draw_text_shadow(buf, W, H, body_x + 14, body_y + body_h - 18,
                             "BL/DL: ARM7 Extra Bullets (59.19 FPS) + Ship-Aware Firepower!", Theme::kAmberBright, 1);
        } else {
            draw_text_shadow(buf, W, H, body_x + 14, body_y + body_h - 18,
                             "Stage PBs are saved separately per Game Mode & Difficulty!", Theme::kCyan, 1);
        }

        // Right Top Card: Soundtrack Info (SCDC-00126)
        const int top_h = 136;
        draw_tactical_card(buf, W, H, right_x, body_y, right_w, top_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kCyan);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 10, "SOUNDTRACK JUKEBOX (SCDC-00126)", Theme::kCyan, 1);
        char trk_hdr[96];
        std::snprintf(trk_hdr, sizeof(trk_hdr), "TRK %02d / 20  (%s)", jtk.track_num, jtk.duration);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 30, trk_hdr, Theme::kAmberBright, 1);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 48, jtk.title_en, Theme::kTextHi, 1);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 68, jtk.title_jp, Theme::kAmber, 1);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 92, std::string("Scene: ") + jtk.scene, Theme::kTextMid, 1);
        draw_text_shadow(buf, W, H, right_x + 14, body_y + 110, "Music: Eddie You & Andrew Persons Lin", Theme::kTextDim, 1);

        // Right Bottom Card: Local Top-5 Scoreboard Summary
        const int sb_y = body_y + top_h + 12;
        const int sb_h = body_h - top_h - 12;
        draw_tactical_card(buf, W, H, right_x, sb_y, right_w, sb_h, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
        draw_text_shadow(buf, W, H, right_x + 14, sb_y + 10, tr(StrId::LauncherRecordsHeader, L), Theme::kAmberBright, 1);

        if (!v.scoreboard || v.scoreboard->entries().empty()) {
            draw_text_shadow(buf, W, H, right_x + 14, sb_y + 42, "No finished runs recorded yet.", Theme::kTextDim, 1);
            draw_text_shadow(buf, W, H, right_x + 14, sb_y + 62, "Complete a run (or Game Over) to", Theme::kTextMid, 1);
            draw_text_shadow(buf, W, H, right_x + 14, sb_y + 78, "log your Score, Stage & 1CC badge!", Theme::kTextMid, 1);
        } else {
            char stat[64];
            std::snprintf(stat, sizeof(stat), "RUNS: %d   1CC: %d   TLB: %d",
                          v.scoreboard->total_runs(), v.scoreboard->total_1cc(), v.scoreboard->total_tlb());
            draw_text_shadow(buf, W, H, right_x + 14, sb_y + 28, stat, Theme::kCyan, 1);
            const int show_n = std::min<int>(5, static_cast<int>(v.scoreboard->entries().size()));
            for (int i = 0; i < show_n; ++i) {
                const auto& e = v.scoreboard->entries()[static_cast<size_t>(i)];
                const int ey = sb_y + 50 + i * 34;
                fill_rect_argb(buf, W, H, right_x + 10, ey, right_w - 20, 29, (i == 0) ? 0xFF231D10u : Theme::kBgCard);
                draw_rect_outline_argb(buf, W, H, right_x + 10, ey, right_w - 20, 29, (i == 0) ? Theme::kAmber : Theme::kBorderDim);
                char line[96];
                std::snprintf(line, sizeof(line), "#%d  %-10s S%d %s:%s",
                              i + 1, fmt_score(e.score).c_str(), e.stage_reached,
                              game_mode_short(e.game_mode), difficulty_short(e.difficulty));
                draw_text_shadow(buf, W, H, right_x + 16, ey + 5, line, (i == 0) ? Theme::kAmberBright : Theme::kTextHi, 1);
                std::string tags = e.date_str;
                if (e.cleared_1cc) tags += " [1CC]";
                if (e.cleared_tlb) tags += " [TLB]";
                draw_text_shadow(buf, W, H, right_x + 16, ey + 17, tags, e.cleared_1cc ? Theme::kEmerald : Theme::kTextDim, 1);
            }
        }
    } else if (v.active_tab == kPauseTabDisplay) {
        // Clean 11-row Display & Audio Settings Tab (includes TATE Rotation 270 CCW / 90 CW)
        draw_tactical_card(buf, W, H, body_x, body_y, body_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        struct DispRow { const char* label; std::string val; float slider; };
        std::vector<DispRow> rows = {
            { tr(StrId::LblFullscreen, L),      v.fullscreen ? tr(StrId::ValOn, L) : tr(StrId::ValOff, L), -1.0f },
            { tr(StrId::LblOrientation, L),     v.tate_mode ? "TATE (Vertical)" : "Landscape (Horiz)", -1.0f },
            { tr(StrId::LblTateRotation, L),    tate_rotation_name(v.tate_rotation), -1.0f },
            { tr(StrId::LblArcadeAspect, L),    v.arcade_aspect
                                                    ? (v.tate_mode ? "4:3 Arcade CRT" : "3:4 Arcade CRT")
                                                    : (v.tate_mode ? "2:1 Raw Pixel" : "1:2 Raw Pixel"), -1.0f },
            { tr(StrId::LblScreenZoom, L),      std::to_string(v.display_zoom_percent) + "%",
                                                static_cast<float>(v.display_zoom_percent - 75) / 75.0f },
            { tr(StrId::LblGraphicsFilter, L),  graphics_filter_name(v.gfx_filter), -1.0f },
            { tr(StrId::LblCrtScanlines, L),    scanline_mode_name(v.scanlines), -1.0f },
            { tr(StrId::LblIntegerScale, L),    v.integer_scaling ? tr(StrId::ValOn, L) : tr(StrId::ValOff, L), -1.0f },
            { tr(StrId::LblM2Sidebars, L),      v.side_gadgets ? tr(StrId::ValOn, L) : tr(StrId::ValOff, L), -1.0f },
            { tr(StrId::LblHitboxOverlay, L),   v.hitbox_overlay ? tr(StrId::ValOn, L) : tr(StrId::ValOff, L), -1.0f },
            { tr(StrId::LblMasterVolume, L),    v.muted ? "MUTED" : (std::to_string(v.volume_percent) + "%"),
                                                v.muted ? 0.0f : static_cast<float>(v.volume_percent) / 100.0f },
        };

        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const int ry = body_y + 10 + i * 34;
            const bool sel = (v.cursor == i);
            draw_row_bg(buf, W, H, body_x + 14, ry, body_w - 28, 30, sel);
            draw_text_shadow(buf, W, H, body_x + 30, ry + 11,
                             (sel ? "> " : "  ") + std::string(rows[static_cast<size_t>(i)].label),
                             sel ? Theme::kAmberBright : Theme::kTextHi, 1);

            const int vx = body_x + 430;
            if (rows[static_cast<size_t>(i)].slider >= 0.0f) {
                draw_slider_bar(buf, W, H, vx, ry + 8, 230, 14,
                                rows[static_cast<size_t>(i)].slider,
                                sel ? Theme::kAmberBright : Theme::kCyan);
                draw_text_shadow(buf, W, H, vx + 244, ry + 11,
                                 rows[static_cast<size_t>(i)].val,
                                 sel ? Theme::kAmberBright : Theme::kTextHi, 1);
            } else {
                draw_text_shadow(buf, W, H, vx, ry + 11,
                                 "< " + rows[static_cast<size_t>(i)].val + " >",
                                 sel ? Theme::kAmberBright : Theme::kCyan, 1);
            }
        }
    } else if (v.active_tab == kPauseTabControls) {
        // Full In-Menu Button Remapper (Autofire + 14 Actions + Reset Defaults = 16 rows)
        draw_tactical_card(buf, W, H, body_x, body_y, body_w, body_h, Theme::kBgPanel, Theme::kBorderDim, Theme::kAmber);

        draw_text_shadow(buf, W, H, body_x + 16, body_y + 10,
                         tr(StrId::CtrlHeaderHint, L),
                         Theme::kAmberBright, 1);

        const int hdr_y = body_y + 28;
        fill_rect_argb(buf, W, H, body_x + 14, hdr_y, body_w - 28, 20, 0xFF141B2Au);
        draw_text_shadow(buf, W, H, body_x + 26,  hdr_y + 6, tr(StrId::CtrlColAction, L),      Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 310, hdr_y + 6, tr(StrId::CtrlColKeyboard, L),    Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 510, hdr_y + 6, tr(StrId::CtrlColGamepad, L),     Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, body_x + 670, hdr_y + 6, tr(StrId::CtrlColArcadeStick, L), Theme::kTextDim, 1);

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
                                 (sel ? "> " : "  ") + std::string(tr(StrId::LblAutofireRate, L)),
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
                                 (sel ? "> " : "  ") + std::string(tr(StrId::CtrlResetDefaults, L)),
                                 Theme::kCrimson, 1);
            }
        }

        if (v.remapping_active) {
            const int mw = 540, mh = 124;
            const int mx = (W - mw) / 2, my = (H - mh) / 2;
            clear_hidpi_overlay_rect(mx, my, mw, mh);
            draw_tactical_card(buf, W, H, mx, my, mw, mh, 0xFF1A140Cu, Theme::kAmberBright, Theme::kAmberBright);
            const auto act = static_cast<BindableAction>(std::clamp(v.remapping_action, 0, static_cast<int>(kBindableActionCount) - 1));
            draw_hi_text(buf, W, H, mx + 26, my + 20, "REBINDING: " + std::string(bindable_action_name(act)),
                         0xFFFFF8C4u, 0xFFE69618u, HiFontSize::Large);
            draw_text_shadow(buf, W, H, mx + 26, my + 58, "PRESS ANY KEYBOARD KEY, GAMEPAD BUTTON, OR ARCADE STICK BUTTON", Theme::kTextHi, 1);
            draw_text_shadow(buf, W, H, mx + 26, my + 84, "Press [ESC] to cancel without changing.", Theme::kTextMid, 1);
        }
    } else {
        // ABOUT THIS GAME (10 Illustrated Localized Encyclopedia Pages!)
        render_about_game_panel(buf, W, H, body_x, body_y, body_w, body_h, v.about_page, L);
    }

    // Bottom Armored Steel Status / Navigation Footer Bar
    if (!v.status_banner.empty()) {
        draw_steel_footer(buf, W, H, v.status_banner, Theme::kEmerald);
    } else {
        draw_steel_footer(buf, W, H, tr(StrId::PauseFooterHint, L), Theme::kTextMid);
    }
}

} // namespace ddp2::ui
