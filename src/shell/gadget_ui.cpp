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

// 3D Machined Metallic Beveled Plate helper (top specular sheen + gunmetal bevel + bottom shadow)
void draw_metallic_plate(uint32_t* buf, int w, int h, int x, int y, int rw, int rh,
                         uint32_t top_col, uint32_t bot_col, uint32_t rim_hi, uint32_t rim_lo,
                         bool lit_gloss = true) {
    const int sheen_h = std::max(2, rh * 2 / 5);
    fill_vgrad(buf, w, h, x, y, rw, rh, top_col, bot_col);
    if (lit_gloss && rw > 4 && rh > 6) {
        // Subtle metallic specular highlight band along upper face
        for (int yy = y + 2; yy < y + 2 + sheen_h && yy < y + rh - 2; ++yy) {
            const uint32_t a = static_cast<uint32_t>(56 - ((yy - (y + 2)) * 44) / std::max(1, sheen_h));
            for (int xx = x + 2; xx < x + rw - 2; ++xx) {
                put_pixel_blend(buf, w, h, xx, yy, (a << 24) | 0x00FFFFFFu);
            }
        }
    }
    // 3D beveled steel rim (bright top/left highlight, deep bottom/right shadow)
    fill_rect_argb(buf, w, h, x, y, rw, 2, rim_hi);
    fill_rect_argb(buf, w, h, x, y, 2, rh, rim_hi);
    fill_rect_argb(buf, w, h, x, y + rh - 2, rw, 2, rim_lo);
    fill_rect_argb(buf, w, h, x + rw - 2, y, 2, rh, rim_lo);
}

// Unified crisp TrueType text helper for 480x960 HiDPI M2 Sidebars (same font family as Launcher/Pause Menu!)
inline void gad_text(uint32_t* buf, int w, int h, int x, int y,
                     const std::string& text, uint32_t col, HiFontSize sz = HiFontSize::Medium) {
    draw_hi_text(buf, w, h, x, y, text, col, col, sz);
}

// Recessed CRT sub-header strip inside a HiDPI 480x960 tactical card
void draw_card_header_bar(uint32_t* buf, int w, int h, int cx, int cy, int cw,
                          const std::string& label, uint32_t title_col,
                          uint32_t orb_core, uint32_t orb_glow,
                          bool show_orb = true, bool danger = false) {
    const int hx = cx + 6;
    const int hy = cy + 6;
    const int hw = cw - 12;
    const uint32_t top = danger ? 0xFF461820u : 0xFF1D443Au;
    const uint32_t bot = danger ? 0xFF220A0Eu : 0xFF0B1F1Bu;
    fill_vgrad(buf, w, h, hx, hy, hw, 32, top, bot);
    fill_rect_argb(buf, w, h, hx, hy, hw, 1, danger ? 0xFF9E3846u : 0xFF488272u);
    fill_rect_argb(buf, w, h, hx, hy + 32, hw, 2, danger ? 0xFF9E2836u : 0xFF2B6252u);
    draw_hi_text(buf, w, h, hx + 12, hy + 8, label, title_col, title_col, HiFontSize::Large);
    if (show_orb) {
        draw_led_orb(buf, w, h, hx + hw - 18, hy + 16, 6, orb_core, orb_glow);
    }
}

} // namespace

// ============================================================================
// HiDPI (480x960) Armored Steel + CRT Radar M2 Left Sidebar
// ============================================================================
void render_left_gadget_panel(uint32_t* buf, const LoadedRomSet& roms,
                              const Ddp2LiveTelemetry& tel, const Ddp2StageRecords& rec,
                              int active_slot, const StateSlotMeta& active_slot_meta,
                              PracticeSpeed spd, AutofireRate af, bool hitbox, ScanlineMode crt,
                              bool integer_scale, GameDifficulty diff, DifficultyMode diff_mode,
                              UiLanguage lang, GameMode game_mode) {
    constexpr int W = kGadgetPanelW;
    constexpr int H = kGadgetPanelH;

    // 1. Fiery Burning-City Warzone + Tactical Hex Mesh Backdrop (cached)
    fill_honeycomb_bg(buf, W, H);
    fill_rect_argb(buf, W, H, 0, 0, 3, H, Theme::kSteelMid);
    fill_rect_argb(buf, W, H, W - 3, 0, 3, H, Theme::kSteelDark);
    fill_rect_argb(buf, W, H, W - 2, 0, 2, H, Theme::kSteelLight);

    // 2. Riveted Gunmetal Header Bulkhead + Full-Res 3D Golden Bee Medallion (y: 0..94)
    fill_vgrad(buf, W, H, 0, 0, W, 92, 0xFF2D3640u, 0xFF141A20u);
    fill_vgrad(buf, W, H, 8, 8, W - 16, 76, 0xFF151E25u, 0xFF0C1216u);
    draw_rect_outline_argb(buf, W, H, 8, 8, W - 16, 76, 0xFF42505Eu);
    fill_rect_argb(buf, W, H, 0, 0, W, 3, 0xFF7B8A9Au);
    fill_rect_argb(buf, W, H, 0, 91, W, 3, 0xFF0A0D10u);
    fill_rect_argb(buf, W, H, 0, 94, W, 2, 0xFF4C5A68u);
    draw_hazard_stripes(buf, W, H, 316, 2, 110, 6, 0xFFD99A1Eu, 0xFF1A1E24u, 10);
    draw_steel_rivet(buf, W, H, W - 14, 16, false);
    draw_steel_rivet(buf, W, H, W - 14, 76, false);

    // 3D Golden Hex-Wasp Medallion at native 64x64 detail
    draw_wasp_emblem(buf, W, H, 46, 46, 28);

    // Razor-sharp metallic XLarge title
    draw_hi_text(buf, W, H, 88, 16, "DODONPACHI II", 0xFFFFF8C4u, 0xFFE08814u, HiFontSize::XLarge);

    char sub[64];
    if (game_mode == GameMode::Arcade) {
        std::snprintf(sub, sizeof(sub), "V%u %s  %s:%s",
                      game_version_number(roms.version), region_to_short_code(roms.region),
                      difficulty_mode_short(diff_mode), difficulty_short(diff));
    } else {
        std::snprintf(sub, sizeof(sub), "V%u %s  [%s:%s]",
                      game_version_number(roms.version), region_to_short_code(roms.region),
                      game_mode_short(game_mode), difficulty_short(diff));
    }
    const uint32_t sub_col = (game_mode == GameMode::DeathLabel) ? Theme::kCrimson
                           : (game_mode == GameMode::BlackLabel) ? Theme::kAmberBright
                           : (game_mode == GameMode::Arrange)    ? Theme::kEmerald : Theme::kCyan;
    gad_text(buf, W, H, 88, 56, sub, sub_col, HiFontSize::Medium);

    // Glowing engine status orb + crisp tag
    draw_led_orb(buf, W, H, W - 40, 28, 6,
                 tel.is_native ? 0xFFA4FFD0u : 0xFFFFF2A0u,
                 tel.is_native ? Theme::kEmerald : Theme::kAmber);
    const std::string eng_lbl = tel.is_native ? "NATIVE" : "SHELL";
    const int eng_w = measure_hi_text(eng_lbl, HiFontSize::Medium);
    gad_text(buf, W, H, W - 26 - eng_w, 56, eng_lbl,
             tel.is_native ? Theme::kEmerald : Theme::kAmberBright, HiFontSize::Medium);

    // 3. Card 1: Score & Stage Personal Best Tracker (y: 104..392)
    draw_tactical_card(buf, W, H, 12, 104, W - 24, 288, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
    draw_card_header_bar(buf, W, H, 12, 104, W - 24, tr(StrId::GadScorePb, lang),
                         Theme::kAmberBright, 0xFFFFF2A0u, Theme::kAmber);

    if (tel.ram_calibrated && tel.in_game) {
        gad_text(buf, W, H, 28, 152, tr(StrId::GadTotalScore, lang), Theme::kTextDim, HiFontSize::Medium);
        const std::string sc = format_commas(tel.score);
        draw_hi_text(buf, W, H, 28, 174, sc, 0xFFFFF8C4u, 0xFFE69618u, HiFontSize::XLarge);

        gad_text(buf, W, H, 28, 212, tr(StrId::GadHiScore, lang), Theme::kTextDim, HiFontSize::Medium);
        const std::string hi = format_commas(tel.hiscore);
        gad_text(buf, W, H, 28, 232, hi, Theme::kEmerald, HiFontSize::Large);

        const size_t sidx = static_cast<size_t>(std::clamp(tel.stage, 1, 7) - 1);
        const uint64_t pb = rec.stage_best_score[sidx];
        char st_lbl[48];
        std::snprintf(st_lbl, sizeof(st_lbl), "STAGE %d  NOW / BEST", tel.stage);
        gad_text(buf, W, H, 28, 260, st_lbl, Theme::kCyan, HiFontSize::Medium);
        const std::string sline = format_commas(rec.current_stage_score) + " / " + format_commas(pb);
        gad_text(buf, W, H, 28, 282, sline, Theme::kTextHi, HiFontSize::Medium);

        if (pb > 0) {
            const bool ahead = (rec.current_stage_score >= pb);
            const uint64_t diff_pts = ahead ? (rec.current_stage_score - pb) : (pb - rec.current_stage_score);
            const std::string dstr = (ahead ? "NEW PB! +" : "TO PB -") + format_commas(diff_pts);
            gad_text(buf, W, H, 28, 306, dstr, ahead ? Theme::kEmerald : Theme::kAmberBright, HiFontSize::Medium);
        }

        // Segmented TLB 400M Unlock Gauge
        gad_text(buf, W, H, 28, 334, "STAGE 7 TLB (400M)", Theme::kTextDim, HiFontSize::Medium);
        const float tlb_frac = static_cast<float>(std::min<uint64_t>(tel.score, 400000000ull)) / 400000000.0f;
        draw_slider_bar(buf, W, H, 28, 356, W - 56, 22, tlb_frac,
                        (tel.score >= 400000000ull) ? Theme::kEmerald : Theme::kAmber);
    } else if (tel.ram_calibrated) {
        gad_text(buf, W, H, 28, 154, tr(StrId::GadHiScore, lang), Theme::kTextDim, HiFontSize::Medium);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_hi_text(buf, W, H, 28, 178, hi, 0xFF9BFFCEu, 0xFF28C87Cu, HiFontSize::XLarge);

        gad_text(buf, W, H, 28, 230, "LIVE TELEMETRY: ARMED", Theme::kCyan, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 258, "TITLE / ATTRACT STANDBY", Theme::kTextHi, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 290, "Insert Coin & Press Start", Theme::kTextDim, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 316, "to begin Stage PB & Score", Theme::kTextDim, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 342, "live tracking!", Theme::kTextDim, HiFontSize::Medium);
    } else {
        gad_text(buf, W, H, 28, 154, tr(StrId::GadHiScore, lang), Theme::kTextDim, HiFontSize::Medium);
        const std::string hi = format_commas(rec.all_time_high_score);
        draw_hi_text(buf, W, H, 28, 178, hi, 0xFF9BFFCEu, 0xFF28C87Cu, HiFontSize::XLarge);
        gad_text(buf, W, H, 28, 230, "READY FOR RAM MAP", Theme::kTextHi, HiFontSize::Medium);
    }

    // 4. Card 2: Ship Status, Shot Power, Prominent 3D LIVES, Bombs & Energy (y: 400..676)
    draw_tactical_card(buf, W, H, 12, 400, W - 24, 276, Theme::kBgPanel, Theme::kBorderDim, Theme::kCyan);
    draw_card_header_bar(buf, W, H, 12, 400, W - 24, tr(StrId::GadShotPower, lang),
                         Theme::kCyan, 0xFFA4FAFFu, Theme::kCyan);

    const bool live_ship = tel.ram_calibrated && tel.in_game;
    const int plv = live_ship ? std::clamp(tel.power_level, 1, 5) : 1;
    const int pneed = 5 - plv;
    static constexpr const char* kPwrLabels[5] = { "LV1", "LV2", "LV3", "LV4", "MAX" };
    for (int i = 0; i < 5; ++i) {
        const int bx = 29 + i * 86;
        const bool lit = live_ship && (i < plv);
        const uint32_t top_c = (i == 4) ? 0xFFFF6878u : ((i >= 2) ? 0xFFFFD858u : 0xFF68FFB0u);
        const uint32_t bot_c = (i == 4) ? 0xFFA81426u : ((i >= 2) ? 0xFFA8640Cu : 0xFF14804Au);
        const uint32_t hi_r  = (i == 4) ? 0xFFFFC8CEu : ((i >= 2) ? 0xFFFFF4B8u : 0xFFC0FFE0u);
        const uint32_t lo_r  = (i == 4) ? 0xFF5A0A12u : ((i >= 2) ? 0xFF5A3404u : 0xFF0A4024u);
        if (lit) {
            draw_metallic_plate(buf, W, H, bx, 448, 78, 36, top_c, bot_c, hi_r, lo_r, true);
        } else {
            draw_metallic_plate(buf, W, H, bx, 448, 78, 36, 0xFF182C28u, 0xFF0A1614u,
                                0xFF3E4C58u, 0xFF080E12u, false);
        }
        const char* plbl = kPwrLabels[i];
        const int pw = measure_hi_text(plbl, HiFontSize::Large);
        draw_hi_text(buf, W, H, bx + (78 - pw) / 2, 459, plbl,
                     lit ? 0xFFFFFFFFu : Theme::kTextDim,
                     lit ? 0xFFE8F6F2u : Theme::kTextDim, HiFontSize::Large);
    }

    if (live_ship) {
        char ptxt[48];
        if (pneed <= 0) {
            std::snprintf(ptxt, sizeof(ptxt), "MAX POWER (LV 5/5)  %d HIT", tel.chain_hits);
        } else {
            std::snprintf(ptxt, sizeof(ptxt), "LV %d/5 (+%d TO MAX)   %d HIT", plv, pneed, tel.chain_hits);
        }
        gad_text(buf, W, H, 28, 496, ptxt, (pneed <= 0) ? Theme::kCrimson : Theme::kAmberBright, HiFontSize::Medium);

        // Recessed Armored 3D Gunmetal LIVES Bay — exact 1:1 match with game-screen reserve ship icons!
        const int reserve_ships = std::max(0, tel.lives);
        const bool last_ship = (reserve_ships == 0);
        draw_metallic_plate(buf, W, H, 28, 520, W - 56, 48,
                            last_ship ? 0xFF36141Cu : 0xFF14302Au,
                            last_ship ? 0xFF1A080Cu : 0xFF081612u,
                            last_ship ? 0xFFFF6878u : 0xFF7A8C9Cu,
                            0xFF070C10u, false);
        draw_rect_outline_argb(buf, W, H, 30, 522, W - 60, 44,
                               last_ship ? Theme::kCrimson : Theme::kBorderAmber);
        draw_steel_rivet(buf, W, H, 34, 526, !last_ship);
        draw_steel_rivet(buf, W, H, W - 35, 526, !last_ship);
        gad_text(buf, W, H, 42, 536, tr(StrId::GadLives, lang), Theme::kAmberBright, HiFontSize::Large);
        if (last_ship) {
            gad_text(buf, W, H, 152, 536, "LAST SHIP", Theme::kCrimson, HiFontSize::Large);
        } else {
            const int icons_shown = std::min(reserve_ships, 6);
            for (int s = 0; s < icons_shown; ++s) {
                // True 3D Metallic Miniature Bee Storm Delta Fighter!
                draw_mini_fighter_3d(buf, W, H, 146 + s * 42, 544, 34, 38);
            }
        }
        char scnt[24];
        std::snprintf(scnt, sizeof(scnt), "x%d", reserve_ships);
        const int sw = measure_hi_text(scnt, HiFontSize::Large);
        gad_text(buf, W, H, W - 40 - sw, 536, scnt,
                 last_ship ? Theme::kCrimson : Theme::kEmerald, HiFontSize::Large);

        // 3D Beveled Metallic Bomb Cells (0..5) — Active in Bomb Style; dimmed OFF in Energy Style
        gad_text(buf, W, H, 28, 582, tr(StrId::GadBombs, lang),
                 tel.is_energy_style ? Theme::kTextDim : Theme::kTextHi, HiFontSize::Medium);
        if (tel.is_energy_style) {
            draw_metallic_plate(buf, W, H, 136, 578, 312, 22, 0xFF101C1Au, 0xFF08100Eu,
                                0xFF3A4854u, 0xFF070C10u, false);
            gad_text(buf, W, H, 220, 582, "ENERGY STYLE", Theme::kTextDim, HiFontSize::Medium);
        } else {
            for (int b = 0; b < 5; ++b) {
                const int bbx = 136 + b * 64;
                const bool active = (b < tel.bombs);
                if (active) {
                    draw_metallic_plate(buf, W, H, bbx, 578, 52, 22,
                                        0xFF7CF8FFu, 0xFF168298u, 0xFFE6FFFFu, 0xFF0A3E4Au, true);
                } else {
                    draw_metallic_plate(buf, W, H, bbx, 578, 52, 22,
                                        0xFF162824u, 0xFF091412u, 0xFF384650u, 0xFF060C0Eu, false);
                }
            }
        }

        // 3D Metallic Segmented Energy / Hyper Charge Slider — Active in Energy Style; cleanly OFF in Bomb Style
        gad_text(buf, W, H, 28, 624, tr(StrId::GadEnergy, lang),
                 tel.is_energy_style ? Theme::kTextHi : Theme::kTextDim, HiFontSize::Medium);
        if (tel.is_energy_style) {
            draw_slider_bar(buf, W, H, 136, 618, 312, 24,
                            static_cast<float>(std::clamp(tel.energy_pct, 0, 100)) / 100.0f,
                            (tel.energy_pct >= 100) ? Theme::kAmberBright : Theme::kEmerald);
        } else {
            draw_metallic_plate(buf, W, H, 136, 618, 312, 24, 0xFF101C1Au, 0xFF08100Eu,
                                0xFF3A4854u, 0xFF070C10u, false);
            gad_text(buf, W, H, 232, 623, "BOMB STYLE", Theme::kTextDim, HiFontSize::Medium);
        }

        // Arrange Mode Live FEVER / HYPER BREAK Gauge + Auto-Shield / Top-Graze / Point-Blank / Cancel Badge (y: 648..668)
        if (game_mode == GameMode::Arrange) {
            const bool brk = tel.arrange_break_active;
            gad_text(buf, W, H, 28, 650, brk ? "BREAK!" : "FEVER",
                     brk ? Theme::kCrimson : Theme::kAmberBright, HiFontSize::Medium);
            const uint32_t fcol = brk ? Theme::kCrimson
                                : (tel.arrange_fever_pct >= 60 ? Theme::kAmberBright : Theme::kCyan);
            draw_slider_bar(buf, W, H, 136, 649, 206, 18,
                            static_cast<float>(std::clamp(tel.arrange_fever_pct, 0, 100)) / 100.0f,
                            fcol);
            char abuf[24];
            uint32_t acol = Theme::kAmberBright;
            if (tel.arrange_shield_active) {
                std::snprintf(abuf, sizeof(abuf), "SHIELD");
                acol = Theme::kCyan;
            } else if (tel.arrange_top_graze_active) {
                std::snprintf(abuf, sizeof(abuf), "TOP GRAZE!");
                acol = Theme::kCyan;
            } else if (tel.arrange_pointblank_active) {
                std::snprintf(abuf, sizeof(abuf), "PB +25%%");
                acol = Theme::kEmerald;
            } else {
                std::snprintf(abuf, sizeof(abuf), "Cx%d", std::max(0, tel.arrange_cancels_total));
                acol = (tel.arrange_cancels_total > 0) ? Theme::kAmberBright : Theme::kTextDim;
            }
            const int aw = measure_hi_text(abuf, HiFontSize::Medium);
            gad_text(buf, W, H, std::max(348, W - 32 - aw), 650, abuf, acol, HiFontSize::Medium);
        }
    } else {
        gad_text(buf, W, H, 28, 504, "DDP2 POWER: 5 LEVELS", Theme::kTextHi, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 536, "Start LV1 -> +4 'P' = MAX", Theme::kCyan, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 576, "Lives, Bombs & Energy", Theme::kTextDim, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 608, "display live during play!", Theme::kTextDim, HiFontSize::Medium);
    }

    // 5. Card 3: Active Savestate Slot & Practice QoL Controls (y: 684..948)
    draw_tactical_card(buf, W, H, 12, 684, W - 24, 264, Theme::kBgPanel, Theme::kBorderDim, Theme::kEmerald);
    draw_card_header_bar(buf, W, H, 12, 684, W - 24, tr(StrId::GadSavestatePractice, lang),
                         Theme::kEmerald, 0xFFA4FFD0u, Theme::kEmerald);

    // Glowing Recessed Active Slot Plate
    fill_vgrad(buf, W, H, 28, 730, W - 56, 66, 0xFF3A2A0Eu, 0xFF1E1607u);
    draw_rect_outline_argb(buf, W, H, 28, 730, W - 56, 66, Theme::kAmber);
    draw_rect_outline_argb(buf, W, H, 30, 732, W - 60, 62, 0xFF704A10u);

    char slot_hdr[48];
    std::snprintf(slot_hdr, sizeof(slot_hdr), "ACTIVE SLOT: %d", active_slot);
    gad_text(buf, W, H, 40, 742, slot_hdr, Theme::kAmberBright, HiFontSize::Large);
    if (active_slot_meta.exists) {
        const int sw = measure_hi_text("[SAVED]", HiFontSize::Medium);
        gad_text(buf, W, H, W - 40 - sw, 744, "[SAVED]", Theme::kEmerald, HiFontSize::Medium);
        char sdet[64];
        std::snprintf(sdet, sizeof(sdet), "F:%llu   %s",
                      static_cast<unsigned long long>(active_slot_meta.frame_count),
                      active_slot_meta.timestamp_str.c_str());
        gad_text(buf, W, H, 40, 770, sdet, Theme::kCyan, HiFontSize::Medium);
    } else {
        const int ew = measure_hi_text("[EMPTY]", HiFontSize::Medium);
        gad_text(buf, W, H, W - 40 - ew, 744, "[EMPTY]", Theme::kTextDim, HiFontSize::Medium);
        gad_text(buf, W, H, 40, 770, "Press F1/L3 or ESC Menu", Theme::kTextMid, HiFontSize::Medium);
    }

    char q1[64], q2[64];
    std::snprintf(q1, sizeof(q1), "SPEED: %-4s     AUTO: %-4s",
                  practice_speed_short(spd), autofire_rate_short(af));
    std::snprintf(q2, sizeof(q2), "HB: %-3s    CRT: %-3s    INT: %-3s",
                  hitbox ? "ON" : "OFF",
                  (crt == ScanlineMode::Off) ? "OFF" : (crt == ScanlineMode::Subtle ? "25%" : "50%"),
                  integer_scale ? "ON" : "FIT");
    gad_text(buf, W, H, 28, 812, q1, Theme::kTextHi, HiFontSize::Medium);
    gad_text(buf, W, H, 28, 840, q2, Theme::kCyan, HiFontSize::Medium);
    gad_text(buf, W, H, 28, 876, "ESC/P: Tactical Pause Menu", Theme::kAmberBright, HiFontSize::Medium);
    gad_text(buf, W, H, 28, 906, "F1/L3 Save     F9/R3 Load", Theme::kTextDim, HiFontSize::Medium);
}

// ============================================================================
// HiDPI (480x960) Armored Steel + CRT Radar M2 Right Sidebar
// ============================================================================
void render_right_gadget_panel(uint32_t* buf, const Ddp2LiveTelemetry& tel,
                               const Ddp2StageRecords& rec, const hw::PgmInputState& in,
                               bool rapid_active, int volume_percent, bool muted,
                               int now_playing_track, DifficultyMode diff_mode,
                               GameDifficulty diff, UiLanguage lang, GameMode game_mode) {
    constexpr int W = kGadgetPanelW;
    constexpr int H = kGadgetPanelH;

    // 1. Fiery Burning-City Warzone + Tactical Hex Mesh Backdrop (cached)
    fill_honeycomb_bg(buf, W, H);
    fill_rect_argb(buf, W, H, 0, 0, 2, H, Theme::kSteelLight);
    fill_rect_argb(buf, W, H, 2, 0, 2, H, Theme::kSteelDark);
    fill_rect_argb(buf, W, H, W - 3, 0, 3, H, Theme::kSteelMid);

    // 2. Card 1: Boss / Midboss Vitality Meter (y: 12..228)
    draw_tactical_card(buf, W, H, 12, 12, W - 24, 216,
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
    draw_card_header_bar(buf, W, H, 12, 12, W - 24, boss_hdr,
                         tel.boss_active ? 0xFFFF7A86u : Theme::kAmberBright,
                         tel.boss_active ? 0xFFFFA8B0u : 0xFF708880u,
                         tel.boss_active ? Theme::kCrimson : 0xFF324842u,
                         true, tel.boss_active);

    // Recessed 3D Machined 20-segment beveled vitality bar
    draw_metallic_plate(buf, W, H, 26, 62, 428, 58, 0xFF0A1412u, 0xFF040A08u,
                        tel.boss_active ? Theme::kCrimson : Theme::kSteelLight, 0xFF04080Au, false);
    constexpr int kSegs = 20;
    const int lit_segs = tel.boss_active ? ((tel.boss_hp_pct * kSegs + 99) / 100) : 0;
    for (int i = 0; i < kSegs; ++i) {
        const int sx = 38 + i * 20 + (i >= 10 ? 4 : 0);
        const bool lit = (i < lit_segs);
        if (lit) {
            const uint32_t top_c = (tel.boss_hp_pct <= 25) ? 0xFFFF7A8Au
                                 : (tel.boss_hp_pct <= 60) ? 0xFFFFE884u : 0xFF84FFC0u;
            const uint32_t bot_c = (tel.boss_hp_pct <= 25) ? 0xFFA41222u
                                 : (tel.boss_hp_pct <= 60) ? 0xFFB4640Cu : 0xFF14824Au;
            const uint32_t hi_r  = (tel.boss_hp_pct <= 25) ? 0xFFFFCCD2u
                                 : (tel.boss_hp_pct <= 60) ? 0xFFFFF8C4u : 0xFFD0FFE8u;
            const uint32_t lo_r  = (tel.boss_hp_pct <= 25) ? 0xFF560810u
                                 : (tel.boss_hp_pct <= 60) ? 0xFF5E3204u : 0xFF084224u;
            draw_metallic_plate(buf, W, H, sx, 68, 16, 46, top_c, bot_c, hi_r, lo_r, true);
        } else {
            draw_metallic_plate(buf, W, H, sx, 68, 16, 46, 0xFF162824u, 0xFF081210u,
                                0xFF2E3C46u, 0xFF060C0Eu, false);
        }
    }

    if (tel.boss_active) {
        char btxt[64];
        std::snprintf(btxt, sizeof(btxt), "CORE: %3d%%  (%d / %d)",
                      tel.boss_hp_pct, tel.boss_hp, tel.boss_max_hp);
        gad_text(buf, W, H, 28, 130, btxt,
                 (tel.boss_hp_pct <= 25) ? Theme::kCrimson : Theme::kAmberBright, HiFontSize::Medium);

        if (tel.boss_hp <= 0) {
            gad_text(buf, W, H, 28, 168, tr(StrId::GadBossDestroyed, lang), Theme::kEmerald, HiFontSize::Large);
        } else if (tel.boss_parts_max_hp > 0) {
            // Live Destructible Sub-Parts (Wings / Turrets) Armor Gauge!
            char ptxt[64];
            if (tel.boss_parts_alive > 0 && tel.boss_parts_pct > 0) {
                std::snprintf(ptxt, sizeof(ptxt), "%s (%d): %3d%%",
                              tr(StrId::GadBossParts, lang), tel.boss_parts_alive, tel.boss_parts_pct);
                gad_text(buf, W, H, 28, 160, ptxt, Theme::kCyan, HiFontSize::Medium);
                draw_slider_bar(buf, W, H, 28, 184, W - 56, 20,
                                static_cast<float>(tel.boss_parts_pct) / 100.0f,
                                (tel.boss_parts_pct <= 25) ? Theme::kAmberBright : Theme::kCyan);
            } else {
                gad_text(buf, W, H, 28, 162, "ALL SUB-PARTS DESTROYED!", Theme::kEmerald, HiFontSize::Medium);
                draw_slider_bar(buf, W, H, 28, 186, W - 56, 18, 0.0f, Theme::kEmerald);
            }
        } else {
            char stxt[64];
            uint32_t scol = Theme::kEmerald;
            if (tel.boss_hp_pct <= 20) {
                std::snprintf(stxt, sizeof(stxt), "WARNING: ALMOST DESTROYED!");
                scol = Theme::kCrimson;
            } else {
                std::snprintf(stxt, sizeof(stxt), "ENGAGING TARGET...");
            }
            gad_text(buf, W, H, 28, 170, stxt, scol, HiFontSize::Medium);
        }
    } else if (tel.ram_calibrated) {
        gad_text(buf, W, H, 28, 140, "STANDBY - NO BOSS ACTIVE", Theme::kTextDim, HiFontSize::Medium);
        gad_text(buf, W, H, 28, 174, "Auto-locks on Mid / End Boss", Theme::kCyan, HiFontSize::Medium);
    } else {
        gad_text(buf, W, H, 28, 142, "BOSS HP METER STANDBY", Theme::kAmberBright, HiFontSize::Medium);
    }

    // 3. Card 2: 7-Stage Progress & Per-Stage Personal Bests (y: 236..604)
    draw_tactical_card(buf, W, H, 12, 236, W - 24, 368, Theme::kBgPanel, Theme::kBorderAmber, Theme::kAmber);
    draw_card_header_bar(buf, W, H, 12, 236, W - 24, tr(StrId::GadStageLadder, lang),
                         Theme::kAmberBright, 0, 0, false);
    {
        char dtag[32];
        if (game_mode == GameMode::Arcade) {
            std::snprintf(dtag, sizeof(dtag), "[%s:%s]",
                          difficulty_mode_short(diff_mode), difficulty_short(diff));
        } else {
            std::snprintf(dtag, sizeof(dtag), "[%s:%s]",
                          game_mode_short(game_mode), difficulty_short(diff));
        }
        const int tw = measure_hi_text(dtag, HiFontSize::Medium);
        gad_text(buf, W, H, std::max(270, W - 28 - tw), 252, dtag, Theme::kCyan, HiFontSize::Medium);
    }

    for (int st = 1; st <= 7; ++st) {
        const int ry = 282 + (st - 1) * 44;
        const bool active = tel.ram_calibrated && tel.in_game && (st == tel.stage);
        if (active) {
            fill_vgrad(buf, W, H, 24, ry, W - 48, 38, 0xFF423010u, 0xFF221808u);
            draw_rect_outline_argb(buf, W, H, 24, ry, W - 48, 38, Theme::kAmberBright);
        } else if ((st & 1) == 0) {
            fill_rect_argb(buf, W, H, 24, ry, W - 48, 38, 0xFF102822u);
        }
        char slbl[64];
        std::snprintf(slbl, sizeof(slbl), "%sS%d  %s", active ? "> " : "  ", st, ddp2_stage_name(st));
        gad_text(buf, W, H, 32, ry + 12, slbl, active ? Theme::kAmberBright : Theme::kTextHi, HiFontSize::Medium);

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
        const int pbw = measure_hi_text(pbl, HiFontSize::Medium);
        gad_text(buf, W, H, W - 34 - pbw, ry + 12, pbl, pb > 0 ? Theme::kEmerald : Theme::kTextDim, HiFontSize::Medium);
    }

    // 4. Card 3: Live Arcade Input Monitor + Live "Now Playing" Soundtrack Ticker (y: 612..948)
    draw_tactical_card(buf, W, H, 12, 612, W - 24, 336, Theme::kBgPanel, Theme::kBorderDim, Theme::kCyan);
    draw_card_header_bar(buf, W, H, 12, 612, W - 24, tr(StrId::GadInputMonitor, lang),
                         Theme::kCyan, 0xFFA4FAFFu, Theme::kCyan);

    // Machined Gunmetal 8-Way Arcade Stick Gate (108x108)
    const int gx = 30, gy = 662;
    draw_metallic_plate(buf, W, H, gx, gy, 108, 108, 0xFF1A2A28u, 0xFF0A1412u,
                        Theme::kSteelLight, 0xFF070C10u, false);
    draw_steel_rivet(buf, W, H, gx + 6, gy + 6, false);
    draw_steel_rivet(buf, W, H, gx + 101, gy + 6, false);
    draw_steel_rivet(buf, W, H, gx + 6, gy + 101, false);
    draw_steel_rivet(buf, W, H, gx + 101, gy + 101, false);
    const uint32_t d_off = 0xFF1B2E2Au;
    fill_rect_argb(buf, W, H, gx + 40, gy + 8,  28, 28, in.p1_up    ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 40, gy + 72, 28, 28, in.p1_down  ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 8,  gy + 40, 28, 28, in.p1_left  ? Theme::kAmberBright : d_off);
    fill_rect_argb(buf, W, H, gx + 72, gy + 40, 28, 28, in.p1_right ? Theme::kAmberBright : d_off);
    const int dx = (in.p1_right ? 16 : 0) - (in.p1_left ? 16 : 0);
    const int dy = (in.p1_down  ? 16 : 0) - (in.p1_up   ? 16 : 0);
    // Glowing 3D arcade stick balltop!
    draw_led_orb(buf, W, H, gx + 54 + dx, gy + 54 + dy, 12, 0xFFFF9AA4u, Theme::kCrimson);

    auto draw_big_btn = [&](int bx, int by, const char* lbl, bool active, uint32_t hi_col, uint32_t lo_col) {
        constexpr int kBtnW = 140;
        constexpr int kBtnH = 46;
        if (active) {
            draw_metallic_plate(buf, W, H, bx, by, kBtnW, kBtnH, hi_col, lo_col, 0xFFFFFFFFu, 0xFF101820u, true);
        } else {
            draw_metallic_plate(buf, W, H, bx, by, kBtnW, kBtnH, 0xFF34424Eu, 0xFF161E26u,
                                0xFF6B7886u, 0xFF0A0F14u, true);
        }
        const int lw = measure_hi_text(lbl, HiFontSize::Medium);
        gad_text(buf, W, H, bx + (kBtnW - lw) / 2, by + 16, lbl,
                 active ? 0xFFFFFFFFu : Theme::kTextMid, HiFontSize::Medium);
    };
    draw_big_btn(156, 662, "A: SHOT", in.p1_b1, 0xFFFF7886u, 0xFFB81C2Eu);
    draw_big_btn(308, 662, "B: BOMB", in.p1_b2, 0xFF7CFFB8u, 0xFF1A9658u);
    draw_big_btn(156, 722, "C: ENRG", in.p1_b3, 0xFF78FAFFu, 0xFF188C9Eu);
    draw_big_btn(308, 722, "R: AUTO", rapid_active, 0xFFFFF4A0u, 0xFFC87812u);

    // Live "NOW PLAYING" Official Soundtrack Ticker (SCDC-00126)
    const auto& trk = soundtrack_catalog()[static_cast<size_t>(std::clamp(now_playing_track, 0, kSoundtrackCount - 1))];
    fill_vgrad(buf, W, H, 28, 786, W - 56, 72, 0xFF221A0Cu, 0xFF100E08u);
    draw_rect_outline_argb(buf, W, H, 28, 786, W - 56, 72, Theme::kAmber);
    char np_hdr[48];
    std::snprintf(np_hdr, sizeof(np_hdr), "%s #%02d", tr(StrId::GadNowPlaying, lang), trk.track_num);
    gad_text(buf, W, H, 40, 798, np_hdr, Theme::kAmberBright, HiFontSize::Medium);
    std::string np_title = soundtrack_display_title(now_playing_track, lang);
    if (lang != UiLanguage::Japanese && np_title.size() > 34u) {
        np_title = np_title.substr(0, 33) + ".";
    }
    gad_text(buf, W, H, 40, 826, np_title, Theme::kCyan, HiFontSize::Medium);

    // Clean compact FPS / Turbo / CAVE Slowdown / Volume & Shortcut Footer
    char ftxt[80];
    if (tel.slowdown_pct >= 2) {
        std::snprintf(ftxt, sizeof(ftxt), "FPS: %4.1f  [SLOW -%d%%]  VOL: %s",
                      tel.fps, tel.slowdown_pct,
                      muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
        gad_text(buf, W, H, 28, 874, ftxt, Theme::kAmberBright, HiFontSize::Medium);
    } else if (tel.turbo_pct >= 2) {
        std::snprintf(ftxt, sizeof(ftxt), "FPS: %4.1f [TURBO +%d%%] VOL: %s",
                      tel.fps, tel.turbo_pct,
                      muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
        gad_text(buf, W, H, 28, 874, ftxt, Theme::kCrimson, HiFontSize::Medium);
    } else {
        std::snprintf(ftxt, sizeof(ftxt), "FPS: %4.1f         VOL: %s",
                      tel.fps,
                      muted ? "MUTE" : (std::to_string(volume_percent) + "%").c_str());
        gad_text(buf, W, H, 28, 874, ftxt, Theme::kTextHi, HiFontSize::Medium);
    }
    gad_text(buf, W, H, 28, 906, "ESC: Menu   U: HD   Alt+Ent: Fullscreen", Theme::kTextDim, HiFontSize::Medium);
}

} // namespace ddp2::ui
