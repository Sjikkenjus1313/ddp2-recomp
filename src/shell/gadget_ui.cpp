#include "ddp2/gadget_ui.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/launcher_config.h"
#include "ddp2/soundtrack.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ddp2::ui {

namespace {

std::string format_commas(uint64_t val) {
    std::string raw = std::to_string(val);
    std::string out;
    const size_t n = raw.size();
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && ((n - i) % 3u == 0u)) out.push_back(',');
        out.push_back(raw[i]);
    }
    return out;
}

// Miniature glowing fighter icon for the M2 Left Sidebar LIVES display (11x9)
void draw_mini_ship_icon(uint32_t* buf, int w, int h, int x, int y, uint32_t body_col, uint32_t wing_col) {
    fill_rect_argb(buf, w, h, x + 5, y + 0, 1, 2, 0xFFFFFFFFu); // Nose tip
    fill_rect_argb(buf, w, h, x + 4, y + 2, 3, 5, body_col);    // Fuselage
    fill_rect_argb(buf, w, h, x + 2, y + 4, 7, 2, wing_col);    // Mid wings
    fill_rect_argb(buf, w, h, x + 0, y + 6, 11, 2, wing_col);   // Swept wingtips
    fill_rect_argb(buf, w, h, x + 4, y + 7, 3, 2, Theme::kCrimson); // Thruster glow
}

// Draw a recessed CRT sub-header strip inside a tactical card
void draw_card_header_bar(uint32_t* buf, int w, int h, int cx, int cy, int cw,
                          const std::string& label, uint32_t title_col,
                          uint32_t orb_core, uint32_t orb_glow,
                          bool show_orb = true, bool danger = false) {
    const int hx = cx + 4;
    const int hy = cy + 4;
    const int hw = cw - 8;
    const uint32_t top = danger ? 0xFF3A141Au : 0xFF16342Du;
    const uint32_t bot = danger ? 0xFF220A0Eu : 0xFF0B1F1Bu;
    fill_vgrad(buf, w, h, hx, hy, hw, 15, top, bot);
    fill_rect_argb(buf, w, h, hx, hy + 15, hw, 1, danger ? 0xFF8C2430u : 0xFF28584Au);
    draw_text_shadow(buf, w, h, hx + 6, hy + 4, label, title_col, 1);
    if (show_orb) {
        draw_led_orb(buf, w, h, hx + hw - 9, hy + 7, 3, orb_core, orb_glow);
    }
}

} // namespace

// ============================================================================
// Armored Steel + CRT Radar M2 ShotTriggers-Style Left Sidebar (240x480)
// ============================================================================
void render_left_gadget_panel(uint32_t* buf, const LoadedRomSet& roms,
                              const Ddp2LiveTelemetry& tel, const Ddp2StageRecords& rec,
                              int active_slot, const StateSlotMeta& active_slot_meta,
                              PracticeSpeed spd, AutofireRate af, bool hitbox, ScanlineMode crt,
                              bool integer_scale, GameDifficulty diff, DifficultyMode diff_mode,
                              UiLanguage lang) {
    constexpr int W = kGadgetPanelW;
    constexpr int H = kGadgetPanelH;

    // 1. Fiery Burning-City Warzone + Tactical Hex Mesh Backdrop
    fill_honeycomb_bg(buf, W, H);
    // Vertical armored edge rails
    fill_rect_argb(buf, W, H, 0, 0, 2, H, Theme::kSteelMid);
    fill_rect_argb(buf, W, H, W - 2, 0, 2, H, Theme::kSteelDark);
    fill_rect_argb(buf, W, H, W - 1, 0, 1, H, Theme::kSteelLight);

    // 2. Riveted Gunmetal Header Bulkhead + 3D Golden Bee Medallion (y: 0..48)
    fill_vgrad(buf, W, H, 0, 0, W, 47, 0xFF2D3640u, 0xFF141A20u);
    fill_vgrad(buf, W, H, 4, 4, W - 8, 39, 0xFF151E25u, 0xFF0C1216u);
    draw_rect_outline_argb(buf, W, H, 4, 4, W - 8, 39, 0xFF42505Eu);
    fill_rect_argb(buf, W, H, 0, 0, W, 2, 0xFF7B8A9Au);
    fill_rect_argb(buf, W, H, 0, 46, W, 2, 0xFF0A0D10u);
    fill_rect_argb(buf, W, H, 0, 48, W, 1, 0xFF4C5A68u);
    draw_hazard_stripes(buf, W, H, 156, 1, 56, 3, 0xFFD99A1Eu, 0xFF1A1E24u, 6);
    draw_steel_rivet(buf, W, H, W - 7, 8, false);
    draw_steel_rivet(buf, W, H, W - 7, 39, false);

    // 3D Golden Hex-Wasp Medallion on left of bulkhead
    draw_wasp_emblem(buf, W, H, 22, 24, 13);

    // Smooth anti-aliased metallic title
    draw_hi_text(buf, W, H, 42, 8, "DODONPACHI II", 0xFFFFF4A8u, 0xFFE08814u, HiFontSize::Medium);

    char sub[64];
    std::snprintf(sub, sizeof(sub), "V%u %s %s:%s",
                  game_version_number(roms.version), region_to_short_code(roms.region),
                  difficulty_mode_short(diff_mode), difficulty_short(diff));
    draw_text_shadow(buf, W, H, 42, 28, sub, Theme::kCyan, 1);

    // Compact glowing engine pill + LED orb
    draw_led_orb(buf, W, H, W - 20, 15, 3,
                 tel.is_native ? 0xFFA4FFD0u : 0xFFFFF2A0u,
                 tel.is_native ? Theme::kEmerald : Theme::kAmber);
    draw_text_shadow(buf, W, H, 186, 28, tel.is_native ? "NATIVE" : "SHELL",
                     tel.is_native ? Theme::kEmerald : Theme::kAmberBright, 1);

    // 3. Card 1: Score & Stage Personal Best Tracker (y: 52..196)
    draw_tactical_card(buf, W, H, 6, 52, W - 12, 144, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
    draw_card_header_bar(buf, W, H, 6, 52, W - 12, tr(StrId::GadScorePb, lang),
                         Theme::kAmberBright, 0xFFFFF2A0u, Theme::kAmber);

    if (tel.ram_calibrated && tel.in_game) {
        draw_text_shadow(buf, W, H, 14, 75, tr(StrId::GadTotalScore, lang), Theme::kTextDim, 1);
        const std::string sc = format_commas(tel.score);
        draw_hi_text(buf, W, H, 14, 86, sc, 0xFFFFF8C4u, 0xFFE69618u, HiFontSize::Medium);

        draw_text_shadow(buf, W, H, 14, 105, tr(StrId::GadHiScore, lang), Theme::kTextDim, 1);
        const std::string hi = format_commas(tel.hiscore);
        draw_text_shadow(buf, W, H, 14, 115, hi, Theme::kEmerald, 1);

        const size_t sidx = static_cast<size_t>(std::clamp(tel.stage, 1, 7) - 1);
        const uint64_t pb = rec.stage_best_score[sidx];
        char st_lbl[48];
        std::snprintf(st_lbl, sizeof(st_lbl), "STAGE %d  NOW / BEST", tel.stage);
        draw_text_shadow(buf, W, H, 14, 128, st_lbl, Theme::kCyan, 1);
        const std::string sline = format_commas(rec.current_stage_score) + " / " + format_commas(pb);
        draw_text_shadow(buf, W, H, 14, 139, sline, Theme::kTextHi, 1);

        if (pb > 0) {
            const bool ahead = (rec.current_stage_score >= pb);
            const uint64_t diff_pts = ahead ? (rec.current_stage_score - pb) : (pb - rec.current_stage_score);
            const std::string dstr = (ahead ? "NEW PB! +" : "TO PB -") + format_commas(diff_pts);
            draw_text_shadow(buf, W, H, 14, 151, dstr, ahead ? Theme::kEmerald : Theme::kAmberBright, 1);
        }

        // Segmented TLB 400M Unlock Gauge
        draw_text_shadow(buf, W, H, 14, 165, "STAGE 7 TLB (400M)", Theme::kTextDim, 1);
        const float tlb_frac = static_cast<float>(std::min<uint64_t>(tel.score, 400000000ull)) / 400000000.0f;
        draw_slider_bar(buf, W, H, 14, 176, W - 28, 12, tlb_frac,
                        (tel.score >= 400000000ull) ? Theme::kEmerald : Theme::kAmber);
    } else if (tel.ram_calibrated) {
        draw_text_shadow(buf, W, H, 14, 76, tr(StrId::GadHiScore, lang), Theme::kTextDim, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_hi_text(buf, W, H, 14, 88, hi, 0xFF9BFFCEu, 0xFF28C87Cu, HiFontSize::Medium);

        draw_text_shadow(buf, W, H, 14, 114, "LIVE TELEMETRY: ARMED", Theme::kCyan, 1);
        draw_text_shadow(buf, W, H, 14, 128, "TITLE / ATTRACT STANDBY", Theme::kTextHi, 1);
        draw_text_shadow(buf, W, H, 14, 144, "Insert Coin & Press Start", Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, 14, 158, "to begin Stage PB & Score", Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, 14, 172, "live tracking!", Theme::kTextDim, 1);
    } else {
        draw_text_shadow(buf, W, H, 14, 76, tr(StrId::GadHiScore, lang), Theme::kTextDim, 1);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_hi_text(buf, W, H, 14, 88, hi, 0xFF9BFFCEu, 0xFF28C87Cu, HiFontSize::Medium);
        draw_text_shadow(buf, W, H, 14, 114, "READY FOR RAM MAP", Theme::kTextHi, 1);
    }

    // 4. Card 2: Ship Status, Shot Power, Prominent LIVES, Bombs & Energy (y: 200..338)
    draw_tactical_card(buf, W, H, 6, 200, W - 12, 138, Theme::kBgPanel, Theme::kBorderDim, Theme::kCyan);
    draw_card_header_bar(buf, W, H, 6, 200, W - 12, tr(StrId::GadShotPower, lang),
                         Theme::kCyan, 0xFFA4FAFFu, Theme::kCyan);

    const bool live_ship = tel.ram_calibrated && tel.in_game;
    const int plv = live_ship ? tel.power_level : 1;
    const int pneed = 4 - plv;
    for (int i = 0; i < 4; ++i) {
        const int bx = 14 + i * 54;
        const bool lit = live_ship && (i < plv);
        const uint32_t top_c = (i == 3) ? 0xFFFF6878u : ((i == 2) ? 0xFFFFD858u : 0xFF68FFB0u);
        const uint32_t bot_c = (i == 3) ? 0xFFB81C2Eu : ((i == 2) ? 0xFFB87410u : 0xFF1A9658u);
        if (lit) {
            fill_vgrad(buf, W, H, bx, 223, 50, 18, top_c, bot_c);
            draw_rect_outline_argb(buf, W, H, bx, 223, 50, 18, 0xFFFFFFFFu);
        } else {
            fill_vgrad(buf, W, H, bx, 223, 50, 18, 0xFF142824u, 0xFF0A1714u);
            draw_rect_outline_argb(buf, W, H, bx, 223, 50, 18, Theme::kBorderDim);
        }
        const char* plbl = (i == 3) ? "MAX" : (i == 2 ? "LV3" : (i == 1 ? "LV2" : "LV1"));
        const int pw = measure_text_argb(plbl, 1);
        if (lit) {
            draw_text_argb(buf, W, H, bx + (50 - pw) / 2, 228, plbl, 0xFF09100Eu, 0, 1);
        } else {
            draw_text_shadow(buf, W, H, bx + (50 - pw) / 2, 228, plbl, Theme::kTextDim, 1);
        }
    }

    if (live_ship) {
        char ptxt[48];
        if (pneed <= 0) {
            std::snprintf(ptxt, sizeof(ptxt), "MAX POWER (LV 4/4)  %d HIT", tel.chain_hits);
        } else {
            std::snprintf(ptxt, sizeof(ptxt), "LV %d/4 (+%d TO MAX) %d HIT", plv, pneed, tel.chain_hits);
        }
        draw_text_shadow(buf, W, H, 14, 246, ptxt, (pneed <= 0) ? Theme::kCrimson : Theme::kAmberBright, 1);

        // Recessed Armored LIVES Bay with miniature fighter icons
        const int total_ships = tel.lives + 1;
        fill_vgrad(buf, W, H, 14, 260, W - 28, 22,
                   (total_ships <= 1) ? 0xFF34141Cu : 0xFF122C26u,
                   (total_ships <= 1) ? 0xFF1C0A0Eu : 0xFF081814u);
        draw_rect_outline_argb(buf, W, H, 14, 260, W - 28, 22,
                               (total_ships <= 1) ? Theme::kCrimson : Theme::kAmber);
        draw_text_shadow(buf, W, H, 20, 267, tr(StrId::GadLives, lang), Theme::kAmberBright, 1);
        const int icons_shown = std::min(total_ships, 6);
        for (int s = 0; s < icons_shown; ++s) {
            draw_mini_ship_icon(buf, W, H, 72 + s * 17, 266,
                                (total_ships <= 1) ? Theme::kCrimson : Theme::kAmberBright,
                                (total_ships <= 1) ? 0xFFFF8888u : Theme::kCyan);
        }
        char scnt[24];
        std::snprintf(scnt, sizeof(scnt), "x%d", total_ships);
        draw_text_shadow(buf, W, H, 198, 267, scnt,
                         (total_ships <= 1) ? Theme::kCrimson : Theme::kEmerald, 1);

        // Beveled Bomb Cells (0..5)
        draw_text_shadow(buf, W, H, 14, 290, tr(StrId::GadBombs, lang), Theme::kTextDim, 1);
        for (int b = 0; b < 5; ++b) {
            const int bbx = 68 + b * 30;
            const bool active = (b < tel.bombs);
            fill_vgrad(buf, W, H, bbx, 289, 24, 11,
                       active ? 0xFF68F4FFu : 0xFF142824u,
                       active ? 0xFF1A96A8u : 0xFF0A1614u);
            draw_rect_outline_argb(buf, W, H, bbx, 289, 24, 11,
                                   active ? 0xFFD8FFFFu : Theme::kBorderDim);
        }

        // Segmented Energy / Hyper Charge Slider
        draw_text_shadow(buf, W, H, 14, 311, tr(StrId::GadEnergy, lang), Theme::kTextDim, 1);
        draw_slider_bar(buf, W, H, 68, 309, 156, 12,
                        static_cast<float>(std::clamp(tel.energy_pct, 0, 100)) / 100.0f,
                        (tel.energy_pct >= 100) ? Theme::kAmberBright : Theme::kEmerald);
    } else {
        draw_text_shadow(buf, W, H, 14, 252, "DDP2 POWER: 4 LEVELS", Theme::kTextHi, 1);
        draw_text_shadow(buf, W, H, 14, 268, "Start LV1 -> +3 'P' = MAX", Theme::kCyan, 1);
        draw_text_shadow(buf, W, H, 14, 288, "Lives, Bombs & Energy", Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, 14, 304, "display live during play!", Theme::kTextDim, 1);
    }

    // 5. Card 3: Active Savestate Slot & Practice QoL Controls (y: 342..474)
    draw_tactical_card(buf, W, H, 6, 342, W - 12, 132, Theme::kBgPanel, Theme::kBorderDim, Theme::kEmerald);
    draw_card_header_bar(buf, W, H, 6, 342, W - 12, tr(StrId::GadSavestatePractice, lang),
                         Theme::kEmerald, 0xFFA4FFD0u, Theme::kEmerald);

    // Glowing Recessed Active Slot Plate
    fill_vgrad(buf, W, H, 14, 365, W - 28, 33, 0xFF3A2A0Eu, 0xFF1E1607u);
    draw_rect_outline_argb(buf, W, H, 14, 365, W - 28, 33, Theme::kAmber);
    draw_rect_outline_argb(buf, W, H, 15, 366, W - 30, 31, 0xFF704A10u);

    char slot_hdr[48];
    std::snprintf(slot_hdr, sizeof(slot_hdr), "ACTIVE SLOT: %d", active_slot);
    draw_text_shadow(buf, W, H, 20, 371, slot_hdr, Theme::kAmberBright, 1);
    if (active_slot_meta.exists) {
        draw_text_shadow(buf, W, H, 148, 371, "[SAVED]", Theme::kEmerald, 1);
        char sdet[48];
        std::snprintf(sdet, sizeof(sdet), "F:%llu  %s",
                      static_cast<unsigned long long>(active_slot_meta.frame_count),
                      active_slot_meta.timestamp_str.c_str());
        draw_text_shadow(buf, W, H, 20, 384, sdet, Theme::kCyan, 1);
    } else {
        draw_text_shadow(buf, W, H, 148, 371, "[EMPTY]", Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, 20, 384, "Press F1/L3 or ESC Menu", Theme::kTextMid, 1);
    }

    char q1[64], q2[64];
    std::snprintf(q1, sizeof(q1), "SPEED: %-4s   AUTO: %-4s",
                  practice_speed_short(spd), autofire_rate_short(af));
    std::snprintf(q2, sizeof(q2), "HB:%-3s  CRT:%-3s  INT:%-3s",
                  hitbox ? "ON" : "OFF",
                  (crt == ScanlineMode::Off) ? "OFF" : (crt == ScanlineMode::Subtle ? "25%" : "50%"),
                  integer_scale ? "ON" : "FIT");
    draw_text_shadow(buf, W, H, 14, 405, q1, Theme::kTextHi, 1);
    draw_text_shadow(buf, W, H, 14, 419, q2, Theme::kCyan, 1);
    draw_text_shadow(buf, W, H, 14, 437, "ESC/P: Tactical Pause Menu", Theme::kAmberBright, 1);
    draw_text_shadow(buf, W, H, 14, 452, "F1/L3 Save   F9/R3 Load", Theme::kTextDim, 1);
}

// ============================================================================
// Armored Steel + CRT Radar M2 ShotTriggers-Style Right Sidebar (240x480)
// ============================================================================
void render_right_gadget_panel(uint32_t* buf, const Ddp2LiveTelemetry& tel,
                               const Ddp2StageRecords& rec, const hw::PgmInputState& in,
                               bool rapid_active, int volume_percent, bool muted,
                               int now_playing_track, DifficultyMode diff_mode,
                               GameDifficulty diff, UiLanguage lang) {
    constexpr int W = kGadgetPanelW;
    constexpr int H = kGadgetPanelH;

    // 1. Fiery Burning-City Warzone + Tactical Hex Mesh Backdrop
    fill_honeycomb_bg(buf, W, H);
    fill_rect_argb(buf, W, H, 0, 0, 1, H, Theme::kSteelLight);
    fill_rect_argb(buf, W, H, 1, 0, 1, H, Theme::kSteelDark);
    fill_rect_argb(buf, W, H, W - 2, 0, 2, H, Theme::kSteelMid);

    // 2. Card 1: Boss / Midboss Vitality Meter (y: 6..114)
    draw_tactical_card(buf, W, H, 6, 6, W - 12, 108,
                       tel.boss_active ? 0xFF1E1418u : Theme::kBgPanel,
                       tel.boss_active ? Theme::kCrimson : Theme::kBorderDim,
                       tel.boss_active ? Theme::kCrimson : Theme::kAmber);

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
    draw_card_header_bar(buf, W, H, 6, 6, W - 12, boss_hdr,
                         tel.boss_active ? 0xFFFF7A86u : Theme::kAmberBright,
                         tel.boss_active ? 0xFFFFA8B0u : 0xFF708880u,
                         tel.boss_active ? Theme::kCrimson : 0xFF324842u,
                         true, tel.boss_active);

    // Recessed 20-segment beveled vitality bar
    fill_rect_argb(buf, W, H, 13, 30, 214, 30, 0xFF06100Eu);
    draw_rect_outline_argb(buf, W, H, 13, 30, 214, 30,
                           tel.boss_active ? Theme::kCrimson : Theme::kBorderDim);
    constexpr int kSegs = 20;
    const int lit_segs = tel.boss_active ? ((tel.boss_hp_pct * kSegs + 99) / 100) : 0;
    for (int i = 0; i < kSegs; ++i) {
        const int sx = 19 + i * 10 + (i >= 10 ? 2 : 0); // subtle 4px midpoint tactical notch
        const bool lit = (i < lit_segs);
        if (lit) {
            const uint32_t top_c = (tel.boss_hp_pct <= 25) ? 0xFFFF7080u
                                 : (tel.boss_hp_pct <= 60) ? 0xFFFFE57Cu : 0xFF7CFFB8u;
            const uint32_t bot_c = (tel.boss_hp_pct <= 25) ? 0xFFB81828u
                                 : (tel.boss_hp_pct <= 60) ? 0xFFC87810u : 0xFF1A9658u;
            fill_vgrad(buf, W, H, sx, 33, 8, 24, top_c, bot_c);
        } else {
            fill_vgrad(buf, W, H, sx, 33, 8, 24, 0xFF142420u, 0xFF0A1412u);
        }
    }

    if (tel.boss_active) {
        char btxt[64];
        std::snprintf(btxt, sizeof(btxt), "VITALITY: %3d%% (%d/%d)",
                      tel.boss_hp_pct, tel.boss_hp, tel.boss_max_hp);
        draw_text_shadow(buf, W, H, 14, 68, btxt,
                         (tel.boss_hp_pct <= 25) ? Theme::kCrimson : Theme::kAmberBright, 1);
        char stxt[64];
        uint32_t scol = Theme::kEmerald;
        if (tel.boss_hp <= 0) {
            std::snprintf(stxt, sizeof(stxt), "PHASE TRANSITION...");
            scol = Theme::kAmberBright;
        } else if (tel.boss_hp_pct <= 20) {
            std::snprintf(stxt, sizeof(stxt), "WARNING: ALMOST DESTROYED!");
            scol = Theme::kCrimson;
        } else if (tel.boss_parts_alive > 0) {
            std::snprintf(stxt, sizeof(stxt), "CORE LOCKED  (PARTS: %d)", tel.boss_parts_alive);
        } else {
            std::snprintf(stxt, sizeof(stxt), "ENGAGING TARGET...");
        }
        draw_text_shadow(buf, W, H, 14, 86, stxt, scol, 1);
    } else if (tel.ram_calibrated) {
        draw_text_shadow(buf, W, H, 14, 68, "STANDBY - NO BOSS ACTIVE", Theme::kTextDim, 1);
        draw_text_shadow(buf, W, H, 14, 86, "Auto-locks on Mid/End Boss", Theme::kCyan, 1);
    } else {
        draw_text_shadow(buf, W, H, 14, 70, "BOSS HP METER STANDBY", Theme::kAmberBright, 1);
    }

    // 3. Card 2: 7-Stage Progress & Per-Stage Personal Bests (y: 118..302)
    draw_tactical_card(buf, W, H, 6, 118, W - 12, 184, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
    draw_card_header_bar(buf, W, H, 6, 118, W - 12, tr(StrId::GadStageLadder, lang),
                         Theme::kAmberBright, 0, 0, false);
    {
        char dtag[32];
        std::snprintf(dtag, sizeof(dtag), "[%s:%s]",
                      difficulty_mode_short(diff_mode), difficulty_short(diff));
        const int tw = measure_text_argb(dtag, 1);
        draw_text_shadow(buf, W, H, std::max(132, W - 14 - tw), 126, dtag, Theme::kCyan, 1);
    }

    for (int st = 1; st <= 7; ++st) {
        const int ry = 140 + (st - 1) * 22;
        const bool active = tel.ram_calibrated && tel.in_game && (st == tel.stage);
        if (active) {
            fill_vgrad(buf, W, H, 12, ry, W - 24, 20, 0xFF423010u, 0xFF221808u);
            draw_rect_outline_argb(buf, W, H, 12, ry, W - 24, 20, Theme::kAmberBright);
        } else if ((st & 1) == 0) {
            fill_rect_argb(buf, W, H, 12, ry, W - 24, 20, 0xFF102822u);
        }
        char slbl[48];
        std::snprintf(slbl, sizeof(slbl), "%sS%d %.16s", active ? ">" : " ", st, ddp2_stage_name(st));
        draw_text_shadow(buf, W, H, 15, ry + 6, slbl, active ? Theme::kAmberBright : Theme::kTextHi, 1);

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
        const int pbw = measure_text_argb(pbl, 1);
        draw_text_shadow(buf, W, H, W - 16 - pbw, ry + 6, pbl, pb > 0 ? Theme::kEmerald : Theme::kTextDim, 1);
    }

    // 4. Card 3: Live Arcade Input Monitor + Live "Now Playing" Soundtrack Ticker (y: 306..474)
    draw_tactical_card(buf, W, H, 6, 306, W - 12, 168, Theme::kBgPanel, Theme::kBorderDim, Theme::kCyan);
    draw_card_header_bar(buf, W, H, 6, 306, W - 12, tr(StrId::GadInputMonitor, lang),
                         Theme::kCyan, 0xFFA4FAFFu, Theme::kCyan);

    // Machined Gunmetal 8-Way Arcade Stick Gate
    const int gx = 16, gy = 330;
    fill_vgrad(buf, W, H, gx, gy, 54, 54, 0xFF182624u, 0xFF0A1412u);
    draw_rect_outline_argb(buf, W, H, gx, gy, 54, 54, Theme::kSteelLight);
    draw_rect_outline_argb(buf, W, H, gx + 1, gy + 1, 52, 52, 0xFF0A1014u);
    const uint32_t d_off = 0xFF1B2E2Au;
    fill_rect_argb(buf, W, H, gx + 20, gy + 4,  14, 14, in.p1_up    ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 20, gy + 36, 14, 14, in.p1_down  ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 4,  gy + 20, 14, 14, in.p1_left  ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 36, gy + 20, 14, 14, in.p1_right ? Theme::kAmberBright : d_off);
    const int dx = (in.p1_right ? 8 : 0) - (in.p1_left ? 8 : 0);
    const int dy = (in.p1_down  ? 8 : 0) - (in.p1_up   ? 8 : 0);
    // Glowing 3D arcade stick balltop!
    draw_led_orb(buf, W, H, gx + 27 + dx, gy + 27 + dy, 6, 0xFFFF9AA4u, Theme::kCrimson);

    auto draw_big_btn = [&](int bx, int by, const char* lbl, bool active, uint32_t hi_col, uint32_t lo_col) {
        if (active) {
            fill_vgrad(buf, W, H, bx, by, 68, 23, hi_col, lo_col);
            draw_rect_outline_argb(buf, W, H, bx, by, 68, 23, 0xFFFFFFFFu);
            draw_text_argb(buf, W, H, bx + 8, by + 8, lbl, 0xFF080E0Cu, 0, 1);
        } else {
            fill_vgrad(buf, W, H, bx, by, 68, 23, 0xFF28343Cu, 0xFF141C22u);
            draw_rect_outline_argb(buf, W, H, bx, by, 68, 23, Theme::kBorderDim);
            draw_text_shadow(buf, W, H, bx + 8, by + 8, lbl, Theme::kTextMid, 1);
        }
    };
    draw_big_btn(80,  330, "A: SHOT", in.p1_b1, 0xFFFF7886u, 0xFFB81C2Eu);
    draw_big_btn(154, 330, "B: BOMB", in.p1_b2, 0xFF7CFFB8u, 0xFF1A9658u);
    draw_big_btn(80,  360, "C: ENRG", in.p1_b3, 0xFF78FAFFu, 0xFF188C9Eu);
    draw_big_btn(154, 360, "R: AUTO", rapid_active, 0xFFFFF4A0u, 0xFFC87812u);

    // Live "NOW PLAYING" Official Soundtrack Ticker (SCDC-00126)
    const auto& trk = soundtrack_catalog()[static_cast<size_t>(std::clamp(now_playing_track, 0, kSoundtrackCount - 1))];
    fill_vgrad(buf, W, H, 14, 392, W - 28, 36, 0xFF221A0Cu, 0xFF100E08u);
    draw_rect_outline_argb(buf, W, H, 14, 392, W - 28, 36, Theme::kAmber);
    char np_hdr[48];
    std::snprintf(np_hdr, sizeof(np_hdr), "%s #%02d", tr(StrId::GadNowPlaying, lang), trk.track_num);
    draw_text_shadow(buf, W, H, 20, 397, np_hdr, Theme::kAmberBright, 1);
    std::string np_title = soundtrack_display_title(now_playing_track, lang);
    if (lang != UiLanguage::Japanese && np_title.size() > 31u) {
        np_title = np_title.substr(0, 30) + ".";
    }
    draw_text_shadow(buf, W, H, 20, 412, np_title, Theme::kCyan, 1);

    // Clean compact FPS / Volume & Shortcut Footer
    char ftxt[64];
    std::snprintf(ftxt, sizeof(ftxt), "FPS:%4.1f     VOL:%s",
                  tel.fps,
                  muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
    draw_text_shadow(buf, W, H, 14, 437, ftxt, Theme::kTextHi, 1);
    draw_text_shadow(buf, W, H, 14, 453, "ESC:Menu  U:HD  Alt+Ent:Full", Theme::kTextDim, 1);
}

} // namespace ddp2::ui
