#include "ddp2/about_ui.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ddp2::ui {

const char* about_page_title(int page_idx) {
    switch (page_idx) {
        case 0: return "1/8  HISTORY & DEVELOPERS";
        case 1: return "2/8  SHIPS & COMBAT STYLES";
        case 2: return "3/8  SCORING, CHAIN & STAGE 7 TLB";
        case 3: return "4/8  ROM VERSIONS (100/101/102) & REGIONS";
        case 4: return "5/8  IGS PGM HARDWARE & RECOMPILATION";
        case 5: return "6/8  PRACTICE MODE, REPLAYS & PRO TIPS";
        case 6: return "7/8  SECRETS, HIDDEN 1UP, BEES & OST";
        case 7: return "8/8  DIFFICULTY: ARCADE OPERATOR vs RECOMP";
        default: return "ABOUT THIS GAME";
    }
}

void render_about_game_panel(uint32_t* buf, int w, int h,
                             int x, int y, int rw, int rh,
                             int page_idx) {
    page_idx = std::clamp(page_idx, 0, kAboutPageCount - 1);

    // Sub-header pill strip showing all 5 encyclopedia pages
    const int hdr_h = 34;
    draw_tactical_card(buf, w, h, x, y, rw, hdr_h, 0xFF131926u, Theme::kBorderAmber, Theme::kAmber);
    draw_text_shadow(buf, w, h, x + 14, y + 11, about_page_title(page_idx), Theme::kAmberBright, 1);

    // Page indicator dots on right side of sub-header
    const std::string nav_hint = "< LEFT / RIGHT PAGE >";
    const int hint_w = static_cast<int>(nav_hint.size()) * 6;
    draw_text_shadow(buf, w, h, x + rw - hint_w - 14, y + 11, nav_hint, Theme::kTextMid, 1);

    const int cy = y + hdr_h + 12;
    const int ch = rh - hdr_h - 12;

    if (page_idx == 0) {
        // PAGE 1: HISTORY & DEVELOPERS
        const int left_w = rw - 176;
        draw_tactical_card(buf, w, h, x, cy, left_w, ch, Theme::kBgCard, Theme::kBorderDim, Theme::kAmber);

        int ty = cy + 16;
        draw_hi_text(buf, w, h, x + 16, ty, "DODONPACHI II: BEE STORM (2001)",
                     0xFFFFF8C4u, 0xFFE08C18u, HiFontSize::Large);
        ty += 28;
        draw_text_shadow(buf, w, h, x + 16, ty, "THE ONLY DONPACHI NOT DEVELOPED BY CAVE - AND THE GAME THAT SAVED THEM!", Theme::kCyan, 1);
        ty += 22;

        const char* story[] = {
            "- Developed in Taiwan by IGS (International Games System) on their custom",
            "  PolyGame Master (PGM) arcade board under an official license from CAVE.",
            "- Published in Japan by Capcom (2001), reaching #8 on Game Machine's charts.",
            "- Historical Turning Point: In 2001 CAVE was preparing to exit the arcade",
            "  business after Progear. Bee Storm's smash arcade hit convinced CAVE to",
            "  stay - and adopt IGS's PGM hardware for DoDonPachi DaiOuJou, Ketsui,",
            "  and Espgaluda!",
            "",
            "KEY IGS DEVELOPMENT TEAM:",
            "  Director : WHY                 Producer : Vee",
            "  Program  : Laisam, Hawk Chen   Designer : Yan [Bastard]",
            "  Art Team : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB",
        };
        for (const char* line : story) {
            const uint32_t col = (line[0] == 'K') ? Theme::kAmberBright
                               : (line[0] == ' ') ? Theme::kTextHi
                                                  : Theme::kTextMid;
            draw_text_shadow(buf, w, h, x + 18, ty, line, col, 1);
            ty += 16;
        }

        // Right decorative tactical card with Hex-Wasp Emblem & quick facts
        const int rx = x + left_w + 12;
        const int rbw = rw - left_w - 12;
        draw_tactical_card(buf, w, h, rx, cy, rbw, ch, 0xFF101520u, Theme::kBorderAmber, Theme::kAmberBright);
        draw_wasp_emblem(buf, w, h, rx + rbw / 2, cy + 72, 46);
        draw_badge(buf, w, h, rx + 24, cy + 132, "IGS PGM 2001", 0xFF2B2210u, Theme::kAmberBright, 1);
        int fy = cy + 162;
        const char* facts[] = {
            "GENRE : Bullet Hell",
            "STAGES: 6 + Secret 7",
            "LOOPS : 1 Loop Only",
            "MODES : Combat,",
            "        Practice (4 St),",
            "        Internet Rank",
            "SETS  : 3 Ver x 6 Reg",
        };
        for (const char* f : facts) {
            draw_text_shadow(buf, w, h, rx + 12, fy, f, Theme::kTextMid, 1);
            fy += 15;
        }
    } else if (page_idx == 1) {
        // PAGE 2: SHIPS & COMBAT STYLES (with live vector ship diagrams!)
        const int ship_h = 152;
        const int gap = 12;
        const int card_w = (rw - gap * 2) / 3;

        struct ShipCard {
            const char* name;
            const char* arc;
            const char* speed;
            const char* diff;
            uint32_t col;
        };
        const ShipCard ships[3] = {
            { "TYPE-A  (RED)",   "270 DEG WIDE", "SLOW",   "EASY",   Theme::kCrimson },
            { "TYPE-B  (BLUE)",  " 90 DEG BEAM", "FAST",   "HARD",   Theme::kCyan    },
            { "TYPE-C  (GREEN)", "180 DEG DUAL", "MEDIUM", "NORMAL", Theme::kEmerald },
        };
        for (int i = 0; i < 3; ++i) {
            const int sx = x + i * (card_w + gap);
            draw_ship_diagram(buf, w, h, sx, cy, card_w, 96, i);
            draw_tactical_card(buf, w, h, sx, cy + 98, card_w, ship_h - 98, Theme::kBgCard, Theme::kBorderDim, 0);
            draw_text_shadow(buf, w, h, sx + 10, cy + 106, ships[i].name, ships[i].col, 1);
            draw_text_shadow(buf, w, h, sx + 10, cy + 120, std::string("ARC: ") + ships[i].arc, Theme::kTextHi, 1);
            draw_text_shadow(buf, w, h, sx + 10, cy + 134, std::string("SPD: ") + ships[i].speed + " / " + ships[i].diff, Theme::kTextMid, 1);
        }

        // Bottom 2 cards: Bomb Style vs Energy Style
        const int by = cy + ship_h + 12;
        const int bh = std::max(96, ch - ship_h - 12);
        const int half_w = (rw - gap) / 2;

        draw_tactical_card(buf, w, h, x, by, half_w, bh, 0xFF1A1418u, Theme::kCrimson, Theme::kCrimson);
        draw_text_shadow(buf, w, h, x + 14, by + 12, "BOMB STYLE (CLASSIC)", Theme::kCrimson, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 28, "- Starts with 5 stock Spread Bombs.", Theme::kTextHi, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 44, "- Cancels ALL onscreen bullets into", Theme::kTextMid, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 58, "  bonus score items + invulnerability.", Theme::kTextMid, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 74, "- Great for beginners & survival 1CC!", Theme::kAmberBright, 1);

        const int ex = x + half_w + gap;
        draw_tactical_card(buf, w, h, ex, by, half_w, bh, 0xFF111C26u, Theme::kCyan, Theme::kCyan);
        draw_text_shadow(buf, w, h, ex + 14, by + 12, "ENERGY STYLE (GRAZE / SCORING)", Theme::kCyan, 1);
        draw_text_shadow(buf, w, h, ex + 14, by + 28, "- No stock bombs: GRAZE bullets to fill", Theme::kTextHi, 1);
        draw_text_shadow(buf, w, h, ex + 14, by + 44, "  the Energy Bar & unleash Hyper Laser!", Theme::kTextMid, 1);
        draw_text_shadow(buf, w, h, ex + 14, by + 58, "- Pro Tip: You can refill Energy DURING", Theme::kAmberBright, 1);
        draw_text_shadow(buf, w, h, ex + 14, by + 74, "  an Energy Bomb! Bomb pickups = +50k.", Theme::kTextMid, 1);
    } else if (page_idx == 2) {
        // PAGE 3: SCORING, CHAINING & STAGE 7 TLB
        const int top_h = 152;
        draw_tactical_card(buf, w, h, x, cy, rw, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kAmber);
        int ty = cy + 14;
        draw_text_shadow(buf, w, h, x + 16, ty, "COMBO CHAINING, BEE MEDALS & TRUE LAST BOSS (HIBACHI)", Theme::kAmberBright, 1);
        ty += 20;
        const char* lines[] = {
            "- DECAYING HIT CHAIN: Unlike CAVE's DoDonPachi (where a missed link drops",
            "  your chain straight to zero), Bee Storm's chain rapidly ticks DOWN instead,",
            "  giving you a brief rescue window to destroy the next enemy and save it!",
            "- ENERGY LASER CHAINING: Firing the Energy Style Hyper Laser on bosses or",
            "  dense waves rockets your Hit Chain upward - essential for 400M+ scores.",
            "- BEE MEDALS: Hidden in destructible ground targets; worth a flat 20,000 pts.",
            "- SECRET STAGE 7 (THE TRUTH - HIBACHI): Reach 400,000,000 points in Combat",
            "  or Internet Rank mode to unlock the secret 7th stage & true final boss!",
        };
        for (const char* l : lines) {
            draw_text_shadow(buf, w, h, x + 16, ty, l, Theme::kTextHi, 1);
            ty += 15;
        }

        // Bottom 7-stage visual ladder card
        const int by = cy + top_h + 12;
        const int bh = std::max(96, ch - top_h - 12);
        draw_tactical_card(buf, w, h, x, by, rw, bh, 0xFF101520u, Theme::kBorderAmber, Theme::kCrimson);
        draw_text_shadow(buf, w, h, x + 14, by + 12, "7-STAGE CAMPAIGN LADDER (NO 2ND LOOP - 400M UNLOCKS STAGE 7 TLB)", Theme::kAmberBright, 1);

        const char* stages[7] = {
            "ST1: Waking of Insects",
            "ST2: Attack",
            "ST3: Soar",
            "ST4: Invasion",
            "ST5: Imprisonment",
            "ST6: The End",
            "ST7: The Truth [TLB @ 400M]"
        };
        for (int i = 0; i < 7; ++i) {
            const int col_idx = (i < 4) ? 0 : 1;
            const int row_idx = (i < 4) ? i : (i - 4);
            const int sx = x + 18 + col_idx * (rw / 2 - 12);
            const int sy = by + 32 + row_idx * 17;
            const uint32_t col = (i == 6) ? Theme::kCrimson : Theme::kTextMid;
            draw_text_shadow(buf, w, h, sx, sy, stages[i], col, 1);
        }
        // TLB 400M visual progress meter sample
        draw_text_shadow(buf, w, h, x + rw / 2 + 6, by + 84, "TLB UNLOCK TARGET: 400,000,000 PTS", Theme::kAmber, 1);
        draw_slider_bar(buf, w, h, x + rw / 2 + 6, by + 98, rw / 2 - 24, 12, 0.78f, Theme::kAmber);
    } else if (page_idx == 3) {
        // PAGE 4: ROM VERSIONS (100/101/102) & 6 REGIONS
        const int top_h = 158;
        draw_tactical_card(buf, w, h, x, cy, rw, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kAmberBright);
        draw_text_shadow(buf, w, h, x + 14, cy + 12, "THREE ARCADE PROGRAM REVISIONS (SUPPORTED BY DDP2-RECOMP)", Theme::kAmberBright, 1);

        struct VerInfo {
            const char* tag;
            const char* rom;
            const char* desc1;
            const char* desc2;
            uint32_t col;
        };
        const VerInfo vers[3] = {
            { "VER. 102 (RECOMMENDED)", "v102.u8 (09/10/01)",
              "Adds 4th Action Button (D / Start): CYCLE OPTION FORMATIONS mid-flight",
              "(Type-A -> Type-B -> Type-C)! Plus sprite recolors & enemy spawn tweaks.", Theme::kEmerald },
            { "VER. 101", "v101_16m.u8 (07/10/01)",
              "Intermediate summer 2001 arcade revision with early balance updates.",
              "Classic 3-button layout (Shot/Laser, Bomb/Energy, Autofire C).", Theme::kCyan },
            { "VER. 100 (ORIGINAL)", "v100_u8.u8 (05/21/01)",
              "Initial arcade release (3-button layout, original enemy spawns &",
              "sprite palettes before the ver. 102 Option-Cycle upgrade).", Theme::kAmber },
        };
        int vy = cy + 32;
        for (const auto& v : vers) {
            draw_badge(buf, w, h, x + 14, vy, v.tag, 0xFF0E1420u, v.col, 1);
            draw_text_shadow(buf, w, h, x + 184, vy + 3, v.rom, Theme::kTextDim, 1);
            draw_text_shadow(buf, w, h, x + 18, vy + 18, v.desc1, Theme::kTextHi, 1);
            draw_text_shadow(buf, w, h, x + 18, vy + 30, v.desc2, Theme::kTextMid, 1);
            vy += 42;
        }

        // Bottom card: 6 Regions via IGS027A ARM7 protection chip
        const int by = cy + top_h + 10;
        const int bh = std::max(88, ch - top_h - 10);
        draw_tactical_card(buf, w, h, x, by, rw, bh, 0xFF101520u, Theme::kCyan, Theme::kCyan);
        draw_text_shadow(buf, w, h, x + 14, by + 12, "6 OFFICIAL REGIONS (CONTROLLED BY IGS027A ARM7 PROTECTION MCU)", Theme::kCyan, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 30, "Each region cartridge embeds a unique 16 KB internal ARM7 ROM that sets", Theme::kTextHi, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 44, "language, title screen, stage titles, and boss names (3 ver x 6 reg = 18 sets):", Theme::kTextMid, 1);

        const char* regs[6] = { "WORLD (EN)", "JAPAN (JP)", "HONG KONG (ZH)", "KOREA (KO)", "TAIWAN (ZH)", "CHINA (ZH)" };
        const int pill_w = (rw - 28) / 6;
        for (int i = 0; i < 6; ++i) {
            draw_badge(buf, w, h, x + 14 + i * pill_w, by + 64, regs[i], 0xFF182236u, Theme::kAmberBright, 1);
        }
    } else if (page_idx == 4) {
        // PAGE 5: IGS PGM HARDWARE & STATIC RECOMPILATION
        const int diag_h = 158;
        draw_pgm_architecture_diagram(buf, w, h, x, cy, rw, diag_h);

        const int by = cy + diag_h + 12;
        const int bh = std::max(90, ch - diag_h - 12);
        draw_tactical_card(buf, w, h, x, by, rw, bh, Theme::kBgCard, Theme::kBorderDim, Theme::kEmerald);
        int ty = by + 12;
        draw_text_shadow(buf, w, h, x + 14, ty, "HOW DDP2-RECOMP WORKS (CLEAN-ROOM + STATIC RECOMPILATION)", Theme::kEmerald, 1);
        ty += 18;
        const char* hw_lines[] = {
            "- MC68000 -> C++20: ddp2_recomp lifts all 67,500+ game instructions into native",
            "  C++20 code (100.000% frame-exact parity verified against Musashi reference).",
            "- ARM7TDMI Pass: Optional --arm7 pass statically lifts IGS027A ARM32 + Thumb16",
            "  protection blocks into native C++20 alongside the 68000 program.",
            "- LEGAL NOTICE: Zero ROMs or BIOSes are included. Supply your own legal MAME",
            "  dumps (pgm.zip + ddp2.zip) to play and compile your personal native binary.",
        };
        for (const char* l : hw_lines) {
            draw_text_shadow(buf, w, h, x + 14, ty, l, Theme::kTextMid, 1);
            ty += 14;
        }
    } else if (page_idx == 5) {
        // PAGE 6: PRACTICE / TRAINING MODE & REPLAYS
        const int half_w = (rw - 12) / 2;

        // Left Card: Easy 3-Step Practice Mode Guide
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kBorderAmber, Theme::kAmberBright);
        int ty = cy + 14;
        draw_text_shadow(buf, w, h, x + 14, ty, "HOW PRACTICE & TRAINING MODE WORKS", Theme::kAmberBright, 1);
        ty += 22;

        const char* p_lines[] = {
            "STEP 1 - BOOKMARK A STAGE OR BOSS:",
            "  Play normally to any tough section or boss.",
            "  Open Pause [ESC] -> PRACTICE tab, pick a row",
            "  (e.g. ST2B Boss) and press [S] or [Pad X].",
            "  Badge changes: EMPTY -> SAVED.",
            "",
            "STEP 2 - WARP & PIN FOR INSTANT DRILLS:",
            "  Highlight any SAVED row and press [ENTER/A].",
            "  You warp straight there and it marks PINNED!",
            "",
            "STEP 3 - 1-BUTTON INSTANT RETRY:",
            "  Press [R] or [Pad LB] ANYTIME during play to",
            "  instantly restart your PINNED spot in 1 frame!",
            "",
            "TRAINING TOOLS (Right side of PRACTICE tab):",
            "  Grant LV4 Power, 5 Bombs/Energy, 5 Lives,",
            "  Invincible Drill Mode, & 50%/25% Slow-Mo!",
        };
        for (const char* l : p_lines) {
            const uint32_t col = (l[0] == 'S' || l[0] == 'T') ? Theme::kAmberBright : Theme::kTextMid;
            draw_text_shadow(buf, w, h, x + 14, ty, l, col, 1);
            ty += 15;
        }

        // Right Card: Replays & Quick Tips
        const int rx = x + half_w + 12;
        const int top_h = 128;
        draw_tactical_card(buf, w, h, rx, cy, half_w, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kCyan);
        int ry = cy + 14;
        draw_text_shadow(buf, w, h, rx + 14, ry, "DETERMINISTIC REPLAYS (.ddp2rep)", Theme::kCyan, 1);
        ry += 20;
        const char* r_lines[] = {
            "- In Pause -> PRACTICE, select 'Start Recording'",
            "  to capture a frame-exact replay of your run.",
            "- Stop recording anytime to save a .ddp2rep file",
            "  with CRC32 verification.",
            "- Select any saved replay below to watch it play",
            "  back identically! Load a state to take over.",
        };
        for (const char* l : r_lines) {
            draw_text_shadow(buf, w, h, rx + 14, ry, l, Theme::kTextMid, 1);
            ry += 15;
        }

        const int by = cy + top_h + 12;
        const int bh = std::max(100, ch - top_h - 12);
        draw_tactical_card(buf, w, h, rx, by, half_w, bh, 0xFF101520u, Theme::kEmerald, Theme::kEmerald);
        int ly = by + 14;
        draw_text_shadow(buf, w, h, rx + 14, ly, "QUICK HOTKEYS & DISPLAY TIPS", Theme::kEmerald, 1);
        ly += 20;
        const char* tip_lines[] = {
            "- [ESC / P / Guide] : Tactical Pause Menu",
            "- [F1 / L3] & [F9 / R3] : Quick-Save / Load",
            "- [R / LB] : Instant Retry Pinned Practice",
            "- [U] : Cycle HD Filter (Sharp/Scale2x/xBR/CRT)",
            "- [Alt+Enter] : Fullscreen   [F4] : TATE/Land",
            "- [F2] : Operator Menu (DIPs & ROM Settings)",
            "- [H] : Hitbox Overlay   [M] : M2 Sidebars",
        };
        for (const char* l : tip_lines) {
            draw_text_shadow(buf, w, h, rx + 14, ly, l, Theme::kTextMid, 1);
            ly += 15;
        }
    } else if (page_idx == 6) {
        // PAGE 7: SECRETS, HIDDEN 1UP, BEES & OFFICIAL SOUNDTRACK
        const int half_w = (rw - 12) / 2;

        // Left Card: Hidden Secrets & Unlockables
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kBorderAmber, Theme::kAmberBright);
        int ty = cy + 14;
        draw_text_shadow(buf, w, h, x + 14, ty, "HIDDEN SECRETS & UNLOCKABLES", Theme::kAmberBright, 1);
        ty += 22;

        const char* sec_lines[] = {
            "STAGE 4 HIDDEN 1UP (ONLY EXTEND IN GAME):",
            "  Bee Storm has NO arcade score extends by default!",
            "  In Stage 4, destroy EVERY fence post in the first",
            "  series of fences (posts only, walls optional),",
            "  then destroy the hidden spider behind the wall",
            "  to drop the game's sole hidden 1UP item!",
            "",
            "HIDDEN GOLDEN BEE ICONS:",
            "  Sweep your focused Laser over hidden spots in",
            "  every stage to uncover Golden Bees for huge chain",
            "  and end-of-stage bonus multipliers.",
            "",
            "JAPAN vs WORLD REGION SECRET (STAGES 4 & 5):",
            "  Japan ROMs spawn Orange Hex Turrets (no item drop,",
            "  ideal for grazing). World/Korea turn them Green!",
            "",
            "STAGE 7 HIBACHI TLB (400M OR MENU UNLOCK):",
            "  Score 400M+ by Stage 6 clear - OR toggle",
            "  'Stage 7 Hibachi Unlock' in Pause -> GAMEPLAY!",
        };
        for (const char* l : sec_lines) {
            const uint32_t col = (l[0] != ' ' && l[0] != '\0') ? Theme::kAmberBright : Theme::kTextMid;
            draw_text_shadow(buf, w, h, x + 14, ty, l, col, 1);
            ty += 14;
        }

        // Right Card: Official SCDC-00126 Soundtrack Credits & Track Highlights
        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kCyan, Theme::kCyan);
        int ry = cy + 14;
        draw_text_shadow(buf, w, h, rx + 14, ry, "OFFICIAL SOUNDTRACK (SCDC-00126)", Theme::kCyan, 1);
        ry += 18;
        draw_text_shadow(buf, w, h, rx + 14, ry, "Composers: Eddie You & Andrew Persons Lin (IGS)", Theme::kAmber, 1);
        ry += 18;

        const char* ost_lines[] = {
            "01  Opening Demo                 11  Imprisonment (St5)",
            "02  Mode Select                  12  PANIC (Armed Bee)",
            "03  Airship Select               13  End (Stage 6)",
            "04  Awakening ~ NIGHTMARE (St1)  14  DEEP BLUE (Matrix)",
            "05  Move Out (Stage 2)           15  Conspiracy (Fake)",
            "06  DEEP FEAR (Patrol Bee)       16  Truth (Stage 7)",
            "07  Flight (Stage 3)             17  UNKNOWN (Hibachi)",
            "08  DRAGNET (Hex Comb)           18  Truth (True End)",
            "09  Invasion (Stage 4)           19  Staff Roll",
            "10  SNARE (Crazy Bee)            20  Name Entry",
        };
        for (const char* l : ost_lines) {
            draw_text_shadow(buf, w, h, rx + 14, ry, l, Theme::kTextMid, 1);
            ry += 15;
        }
        ry += 10;
        draw_text_shadow(buf, w, h, rx + 14, ry, "LIVE 'NOW PLAYING' GADGET:", Theme::kEmerald, 1);
        ry += 16;
        draw_text_shadow(buf, w, h, rx + 14, ry, "Displayed live on the Right M2 Sidebar during play,", Theme::kTextDim, 1);
        ry += 14;
        draw_text_shadow(buf, w, h, rx + 14, ry, "plus a 20-track Sound Test in Pause -> GAMEPLAY!", Theme::kTextDim, 1);
    } else {
        // PAGE 8: DIFFICULTY MODES — ARCADE OPERATOR vs RECOMP OVERDRIVE
        const int half_w = (rw - 12) / 2;

        // Left Card: Original 2001 IGS Arcade Operator Mode
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kCyan, Theme::kCyan);
        int ty = cy + 14;
        draw_text_shadow(buf, w, h, x + 14, ty, "ARCADE OPERATOR MODE (2001 IGS ROM)", Theme::kCyan, 1);
        ty += 20;

        const char* op_lines[] = {
            "Writes directly to the real IGS PGM Operator",
            "Menu setting in SRAM (0x803807) - zero hacks!",
            "Always locked at 59.19 FPS with pure music.",
            "",
            "EASY (ROM 0x00):",
            "  Slower bullet speeds, lighter enemy fire,",
            "  and gentler internal arcade rank.",
            "",
            "NORMAL (ROM 0x01 - Arcade Default):",
            "  100% authentic factory arcade cabinet feel.",
            "",
            "HARD (ROM 0x02):",
            "  Faster bullets, denser enemy patterns,",
            "  and higher internal arcade rank.",
            "",
            "VERY HARD / HARDEST (ROM 0x03):",
            "  Maximum original IGS bullet speed, shot",
            "  density, and rank progression.",
        };
        for (const char* l : op_lines) {
            const uint32_t col = (l[0] != ' ' && l[0] != '\0' && (l[0] == 'E' || l[0] == 'N' || l[0] == 'H' || l[0] == 'V'))
                                     ? Theme::kAmberBright
                                     : Theme::kTextMid;
            draw_text_shadow(buf, w, h, x + 14, ty, l, col, 1);
            ty += 15;
        }

        // Right Card: Recomp Overdrive Mode & Combined Mode
        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kBorderAmber, Theme::kAmberBright);
        int ry = cy + 14;
        draw_text_shadow(buf, w, h, rx + 14, ry, "RECOMP OVERDRIVE & COMBINED MODES", Theme::kAmberBright, 1);
        ry += 20;

        const char* rc_lines[] = {
            "RECOMP (Overdrive): Keeps ROM patterns on",
            "Normal (0x01) and adds custom combat balance:",
            "",
            "EASY (Novice):",
            "  Enemy/Boss HP -25%, start at Power LV 2,",
            "  and Energy gauge fills +25% faster.",
            "NORMAL (Pure):",
            "  100% pure arcade (zero RAM modifications).",
            "HARD (Veteran):",
            "  Enemy/Boss HP +25%, Energy fills -15%.",
            "VERY HARD (Maniac):",
            "  Enemy/Boss HP +50%, Energy fills -30%,",
            "  and start Bomb Style with 2 stock bombs.",
            "",
            "COMBINED (Operator + Recomp):",
            "  Stacks IGS Operator bullet patterns/rank",
            "  AND Recomp Overdrive rules together!",
            "  (Lives 1-5 & Extends work in ALL modes!)",
        };
        for (const char* l : rc_lines) {
            const uint32_t col = (l[0] != ' ' && l[0] != '\0' && (l[0] == 'E' || l[0] == 'N' || l[0] == 'H' || l[0] == 'V' || l[0] == 'C'))
                                     ? Theme::kEmerald
                                     : Theme::kTextMid;
            draw_text_shadow(buf, w, h, rx + 14, ry, l, col, 1);
            ry += 15;
        }
    }
}

} // namespace ddp2::ui
