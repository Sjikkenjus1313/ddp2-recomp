#include "ddp2/launcher_app.h"
#include "ddp2/about_ui.h"
#include "ddp2/app_icon_rgba.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/shell_app.h"
#include "ddp2/ui_theme.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace ddp2 {

namespace {

constexpr int kCanvasW = 860;
constexpr int kCanvasH = 540;

constexpr int kTabPlay     = 0;
constexpr int kTabSettings = 1;
constexpr int kTabAbout    = 2;
constexpr int kTabCount    = 3;

const char* const kTabLabels[kTabCount] = {
    "PLAY  (18 SETS)",
    "SETTINGS",
    "ABOUT THIS GAME"
};

struct LauncherPad {
    SDL_GameController* gc = nullptr;
    SDL_Joystick*       joy = nullptr;
    SDL_JoystickID      id = -1;

    void open_first() {
        close();
        const int n = SDL_NumJoysticks();
        for (int i = 0; i < n; ++i) {
            if (SDL_IsGameController(i)) {
                gc = SDL_GameControllerOpen(i);
                if (gc) {
                    id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
                    return;
                }
            } else {
                joy = SDL_JoystickOpen(i);
                if (joy) {
                    id = SDL_JoystickInstanceID(joy);
                    return;
                }
            }
        }
    }

    void close() {
        if (gc)  { SDL_GameControllerClose(gc); gc = nullptr; }
        if (joy) { SDL_JoystickClose(joy);      joy = nullptr; }
        id = -1;
    }

    void sample_dirs(bool& up, bool& down, bool& left, bool& right) const {
        up = down = left = right = false;
        constexpr int kDead = 16000;
        if (gc) {
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP))    up = true;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  down = true;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  left = true;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) right = true;
            const int16_t lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
            if (ly < -kDead) up = true;
            if (ly >  kDead) down = true;
            if (lx < -kDead) left = true;
            if (lx >  kDead) right = true;
        } else if (joy) {
            if (SDL_JoystickNumHats(joy) > 0) {
                const uint8_t hat = SDL_JoystickGetHat(joy, 0);
                if (hat & SDL_HAT_UP)    up = true;
                if (hat & SDL_HAT_DOWN)  down = true;
                if (hat & SDL_HAT_LEFT)  left = true;
                if (hat & SDL_HAT_RIGHT) right = true;
            }
            if (SDL_JoystickNumAxes(joy) >= 2) {
                const int16_t ax = SDL_JoystickGetAxis(joy, 0);
                const int16_t ay = SDL_JoystickGetAxis(joy, 1);
                if (ay < -kDead) up = true;
                if (ay >  kDead) down = true;
                if (ax < -kDead) left = true;
                if (ax >  kDead) right = true;
            }
        }
    }
};

struct DirRepeater {
    bool prev[4]{ false, false, false, false };
    uint32_t next_ms[4]{ 0, 0, 0, 0 };

    void update(bool u, bool d, bool l, bool r, uint32_t now,
                bool& trig_u, bool& trig_d, bool& trig_l, bool& trig_r) {
        const bool cur[4] = { u, d, l, r };
        bool out[4] = { false, false, false, false };
        for (int i = 0; i < 4; ++i) {
            if (cur[i]) {
                if (!prev[i]) {
                    out[i] = true;
                    next_ms[i] = now + 260u;
                } else if (static_cast<int32_t>(now - next_ms[i]) >= 0) {
                    out[i] = true;
                    next_ms[i] = now + 95u;
                }
            }
            prev[i] = cur[i];
        }
        trig_u = out[0]; trig_d = out[1]; trig_l = out[2]; trig_r = out[3];
    }
};

const char* version_highlight_short(GameVersion v) {
    switch (v) {
        case GameVersion::V102: return "09/10/01  4-Button Option Formation Cycle (Recommended)";
        case GameVersion::V101: return "07/10/01  Summer 2001 Revision (Classic 3-Button)";
        case GameVersion::V100: return "05/21/01  Original Arcade Release (Classic 3-Button)";
    }
    return "";
}

} // namespace

LauncherApp::LauncherApp(std::filesystem::path rom_dir,
                         const recomp::RecompModuleDescriptor* const* compiled_modules,
                         size_t module_count,
                         LauncherConfig initial_config)
    : rom_dir_(std::move(rom_dir)),
      config_path_(rom_dir_ / "ddp2_config.ini"),
      compiled_modules_(compiled_modules),
      module_count_(module_count),
      config_(std::move(initial_config)) {}

LauncherSelection LauncherApp::run_once() {
    LauncherSelection result{};
    result.config = config_;

    auto rescan = [&]() -> LauncherCatalog {
        const DetectedRomInventory inv = scan_rom_directory(rom_dir_);
        return build_launcher_catalog(rom_dir_, inv, compiled_modules_, module_count_);
    };

    LauncherCatalog catalog = rescan();

    // Locate initial selection index (0..17: 3 versions x 6 regions)
    int selected_set = 0;
    for (int i = 0; i < static_cast<int>(catalog.sets.size()); ++i) {
        if (catalog.sets[static_cast<size_t>(i)].spec.version == config_.version &&
            catalog.sets[static_cast<size_t>(i)].spec.region  == config_.region) {
            selected_set = i;
            break;
        }
    }
    // If initial set is missing, jump to first ready set
    if (!catalog.sets.empty() && catalog.sets[static_cast<size_t>(selected_set)].status == SetAvailability::MissingRom) {
        for (int i = 0; i < static_cast<int>(catalog.sets.size()); ++i) {
            if (catalog.sets[static_cast<size_t>(i)].status != SetAvailability::MissingRom) {
                selected_set = i;
                break;
            }
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        std::cerr << "[Launcher] SDL_Init failed: " << SDL_GetError() << "\n";
        return result;
    }

    SDL_Window* window = SDL_CreateWindow(
        "DoDonPachi II: Bee Storm (ddp2-recomp) - Tactical Launcher",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1040, 650,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN);
    if (!window) {
        SDL_Quit();
        return result;
    }
    if (SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(
            const_cast<uint8_t*>(kAppIconRgba), kAppIconWidth, kAppIconHeight,
            32, kAppIconWidth * 4,
            0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u)) {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        SDL_DestroyWindow(window);
        SDL_Quit();
        return result;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, kCanvasW, kCanvasH);
    std::vector<uint32_t> canvas(static_cast<size_t>(kCanvasW * kCanvasH), ui::Theme::kBgDeep);

    LauncherPad pad;
    pad.open_first();
    DirRepeater rep;

    int active_tab = kTabPlay;
    int setting_idx = 0;
    int about_page = 0;
    constexpr int kSettingCount = 12;

    std::string status_banner;
    uint32_t status_expire_ms = 0;

    auto set_status = [&](const std::string& msg) {
        status_banner = msg;
        status_expire_ms = SDL_GetTicks() + 3000u;
    };

    auto try_launch = [&]() -> bool {
        if (selected_set < 0 || selected_set >= static_cast<int>(catalog.sets.size())) return false;
        const auto& entry = catalog.sets[static_cast<size_t>(selected_set)];
        if (entry.status == SetAvailability::MissingRom) {
            set_status("CANNOT LAUNCH: " + entry.detail);
            return false;
        }
        config_.version = entry.spec.version;
        config_.region  = entry.spec.region;
        save_launcher_config(config_path_, config_);
        result.launch_requested = true;
        result.config = config_;
        result.selected_module = (config_.prefer_native && entry.native_module) ? entry.native_module : nullptr;
        return true;
    };

    auto adjust_setting = [&](int delta) {
        switch (setting_idx) {
            case 0: config_.fullscreen = !config_.fullscreen; break;
            case 1: config_.tate_mode = !config_.tate_mode; break;
            case 2: config_.arcade_aspect = !config_.arcade_aspect; break;
            case 3: config_.display_zoom_percent = std::clamp(config_.display_zoom_percent + delta * 5, 75, 150); break;
            case 4: {
                int gf = (static_cast<int>(config_.gfx_filter) + delta + 4) % 4;
                config_.gfx_filter = static_cast<GraphicsFilter>(gf);
                break;
            }
            case 5: {
                int sm = (static_cast<int>(config_.scanlines) + delta + 3) % 3;
                config_.scanlines = static_cast<ScanlineMode>(sm);
                break;
            }
            case 6: config_.side_gadgets = !config_.side_gadgets; break;
            case 7: {
                int af = (static_cast<int>(config_.autofire_rate) + delta + 5) % 5;
                config_.autofire_rate = static_cast<AutofireRate>(af);
                break;
            }
            case 8: config_.volume_percent = std::clamp(config_.volume_percent + delta * 10, 0, 100); break;
            case 9: config_.freeplay = !config_.freeplay; break;
            case 10: config_.bios = (config_.bios == PgmBiosVersion::V2) ? PgmBiosVersion::V1 : PgmBiosVersion::V2; break;
            case 11: config_.prefer_native = !config_.prefer_native; break;
            default: break;
        }
        save_launcher_config(config_path_, config_);
    };

    bool running = true;
    SDL_Rect dst_rect{ 0, 0, 1040, 650 };

    while (running) {
        const uint32_t now = SDL_GetTicks();
        bool nav_u = false, nav_d = false, nav_l = false, nav_r = false;
        bool confirm = false, cancel = false;
        int tab_delta = 0;

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_CONTROLLERDEVICEADDED || ev.type == SDL_JOYDEVICEADDED) {
                if (!pad.gc && !pad.joy) pad.open_first();
            } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED || ev.type == SDL_JOYDEVICEREMOVED) {
                if (ev.cdevice.which == pad.id) pad.open_first();
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE: cancel = true; break;
                    case SDLK_UP:    case SDLK_w: nav_u = true; break;
                    case SDLK_DOWN:  case SDLK_s: nav_d = true; break;
                    case SDLK_LEFT:  case SDLK_a: nav_l = true; break;
                    case SDLK_RIGHT: case SDLK_d: nav_r = true; break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_z: confirm = true; break;
                    case SDLK_q: tab_delta = -1; break;
                    case SDLK_e: case SDLK_TAB: tab_delta = +1; break;
                    case SDLK_F5:
                        catalog = rescan();
                        set_status("ROM DIRECTORY RESCANNED");
                        break;
                    default: break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_A:
                    case SDL_CONTROLLER_BUTTON_START: confirm = true; break;
                    case SDL_CONTROLLER_BUTTON_B:     cancel = true; break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  tab_delta = -1; break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: tab_delta = +1; break;
                    default: break;
                }
            } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.gc) {
                if (ev.jbutton.button == 0 || ev.jbutton.button == 7) confirm = true;
                else if (ev.jbutton.button == 1) cancel = true;
                else if (ev.jbutton.button == 4) tab_delta = -1;
                else if (ev.jbutton.button == 5) tab_delta = +1;
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                if (dst_rect.w > 0 && dst_rect.h > 0) {
                    const int cx = (ev.button.x - dst_rect.x) * kCanvasW / dst_rect.w;
                    const int cy = (ev.button.y - dst_rect.y) * kCanvasH / dst_rect.h;
                    // Top tab bar click (y: 66..98)
                    if (cy >= 66 && cy <= 98 && cx >= 52 && cx <= kCanvasW - 52) {
                        const int tw = (kCanvasW - 104) / kTabCount;
                        active_tab = std::clamp((cx - 52) / tw, 0, kTabCount - 1);
                    } else if (active_tab == kTabPlay) {
                        // 3x6 grid click (x: 24..836, y: 120..366)
                        if (cx >= 24 && cx < 836 && cy >= 120 && cy < 366) {
                            const int row = (cy - 120) / 82;
                            const int col = (cx - 24) / 135;
                            if (row >= 0 && row < 3 && col >= 0 && col < 6) {
                                const int idx = row * 6 + col;
                                if (idx == selected_set && ev.button.clicks >= 2) {
                                    confirm = true;
                                } else {
                                    selected_set = idx;
                                }
                            }
                        } else if (cx >= 610 && cx <= 836 && cy >= 390 && cy <= 466) {
                            confirm = true; // Click PLAY button
                        }
                    } else if (active_tab == kTabSettings) {
                        if (cy >= 124 && cy < 480) {
                            const int idx = (cy - 124) / 29;
                            if (idx >= 0 && idx < kSettingCount) {
                                setting_idx = idx;
                                adjust_setting((cx > kCanvasW / 2) ? +1 : -1);
                            }
                        }
                    } else if (active_tab == kTabAbout) {
                        if (cy >= 114 && cy <= 148) {
                            if (cx < kCanvasW / 2) nav_l = true;
                            else nav_r = true;
                        }
                    }
                }
            }
        }

        // Poll gamepad/joystick directions with smooth auto-repeat
        bool pu = false, pd = false, pl = false, pr = false;
        pad.sample_dirs(pu, pd, pl, pr);
        bool ru = false, rd = false, rl = false, rr = false;
        rep.update(pu, pd, pl, pr, now, ru, rd, rl, rr);
        nav_u = nav_u || ru; nav_d = nav_d || rd; nav_l = nav_l || rl; nav_r = nav_r || rr;

        if (tab_delta != 0) {
            active_tab = (active_tab + tab_delta + kTabCount) % kTabCount;
        }

        if (cancel) {
            if (active_tab != kTabPlay) {
                active_tab = kTabPlay;
            } else {
                save_launcher_config(config_path_, config_);
                running = false;
            }
        }

        if (active_tab == kTabPlay) {
            int row = selected_set / 6;
            int col = selected_set % 6;
            if (nav_u) row = (row + 2) % 3;
            if (nav_d) row = (row + 1) % 3;
            if (nav_l) col = (col + 5) % 6;
            if (nav_r) col = (col + 1) % 6;
            selected_set = row * 6 + col;
            if (confirm) {
                if (try_launch()) running = false;
            }
        } else if (active_tab == kTabSettings) {
            if (nav_u) setting_idx = (setting_idx + kSettingCount - 1) % kSettingCount;
            if (nav_d) setting_idx = (setting_idx + 1) % kSettingCount;
            if (nav_l) adjust_setting(-1);
            if (nav_r || confirm) adjust_setting(+1);
        } else if (active_tab == kTabAbout) {
            if (nav_l) about_page = (about_page + ui::kAboutPageCount - 1) % ui::kAboutPageCount;
            if (nav_r || confirm) about_page = (about_page + 1) % ui::kAboutPageCount;
        }

        // ====================================================================
        // Render Bee Storm Tactical Launcher UI
        // ====================================================================
        ui::fill_honeycomb_bg(canvas.data(), kCanvasW, kCanvasH);

        // Header banner
        ui::fill_vgrad(canvas.data(), kCanvasW, kCanvasH, 0, 3, kCanvasW, 56, 0xFF1A1610u, 0xFF0E121Cu);
        ui::draw_wasp_emblem(canvas.data(), kCanvasW, kCanvasH, 34, 31, 20);
        ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 66, 12,
                             "DODONPACHI II : BEE STORM", ui::Theme::kAmberBright, 2);
        ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 66, 36,
                             "NATIVE PC STATIC RECOMPILER & IGS PGM RUNTIME   v1.1", ui::Theme::kTextMid, 1);

        // Ready counter badge on top right
        char rbuf[48];
        if (module_count_ > 0) {
            std::snprintf(rbuf, sizeof(rbuf), "%d READY (%d NATIVE)",
                          catalog.ready_native_count + catalog.ready_shell_count,
                          catalog.ready_native_count);
        } else {
            std::snprintf(rbuf, sizeof(rbuf), "%d READY (PGM SHELL)",
                          catalog.ready_native_count + catalog.ready_shell_count);
        }
        const int badge_x = kCanvasW - (static_cast<int>(std::strlen(rbuf)) * 6 + 26);
        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, badge_x, 20, rbuf,
                       module_count_ > 0 ? 0xFF14281Eu : 0xFF102230u,
                       module_count_ > 0 ? ui::Theme::kEmerald : ui::Theme::kCyan, 1);

        // Top 3-Tab Navigation Bar
        ui::draw_tab_bar(canvas.data(), kCanvasW, kCanvasH, 16, 66, kCanvasW - 32, 32,
                         kTabLabels, kTabCount, active_tab);

        if (active_tab == kTabPlay) {
            // 3x6 Version x Region Grid (Spacious, ultra-clear!)
            static constexpr const char* kVerTitles[3] = {
                "VER. 102  (RECOMMENDED - 4-BTN OPTION CYCLE)",
                "VER. 101  (SUMMER 2001 REVISION)",
                "VER. 100  (ORIGINAL MAY 2001 RELEASE)"
            };
            const int grid_x = 24;
            const int cell_w = 132;
            const int cell_gap = 4;

            for (int r = 0; r < 3; ++r) {
                const int ry = 110 + r * 84;
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, grid_x, ry,
                                     kVerTitles[r], (r == 0) ? ui::Theme::kAmberBright : ui::Theme::kTextMid, 1);

                for (int c = 0; c < 6; ++c) {
                    const int idx = r * 6 + c;
                    const auto& e = catalog.sets[static_cast<size_t>(idx)];
                    const int cx = grid_x + c * (cell_w + cell_gap);
                    const int cy = ry + 14;
                    const int ch = 60;
                    const bool is_sel = (idx == selected_set);

                    uint32_t bg = ui::Theme::kBgCard;
                    uint32_t border = ui::Theme::kBorderDim;
                    uint32_t accent = 0;
                    if (is_sel) {
                        bg = ui::Theme::kBgSelected;
                        border = ui::Theme::kAmberBright;
                        accent = ui::Theme::kAmberBright;
                    } else if (e.status == SetAvailability::ReadyNative) {
                        accent = ui::Theme::kEmerald;
                    } else if (e.status == SetAvailability::ReadyShell) {
                        accent = ui::Theme::kCyan;
                    }

                    ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, cx, cy, cell_w, ch, bg, border, accent);

                    const std::string reg_name = region_to_string(e.spec.region);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 10,
                                         reg_name, is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 23,
                                         e.spec.mame_set_name, ui::Theme::kTextDim, 1);

                    if (e.status == SetAvailability::ReadyNative) {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       "NATIVE C++", 0xFF102A1Du, ui::Theme::kEmerald, 1);
                    } else if (e.status == SetAvailability::ReadyShell) {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       "READY", 0xFF102230u, ui::Theme::kCyan, 1);
                    } else {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       "MISSING", 0xFF281216u, ui::Theme::kCrimson, 1);
                    }
                }
            }

            // Bottom Selected Set Briefing Card + Big PLAY Button
            const auto& sel = catalog.sets[static_cast<size_t>(selected_set)];
            const int bot_y = 374;
            const int bot_h = 114;
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, bot_y, 576, bot_h,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderAmber, ui::Theme::kAmber);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 12,
                                 std::string(sel.spec.title), ui::Theme::kAmberBright, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 28,
                                 version_highlight_short(sel.spec.version), ui::Theme::kTextHi, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 46,
                                 "ENGINE: " + sel.detail,
                                 sel.status == SetAvailability::MissingRom ? ui::Theme::kCrimson : ui::Theme::kEmerald, 1);

            char disp_buf[128];
            std::snprintf(disp_buf, sizeof(disp_buf), "DISPLAY: %s | %s | Zoom %d%% | Filter: %s | Gadgets: %s",
                          config_.fullscreen ? "Fullscreen" : "Windowed",
                          config_.tate_mode ? "TATE" : "Land",
                          config_.display_zoom_percent,
                          graphics_filter_short(config_.gfx_filter),
                          config_.side_gadgets ? "ON" : "OFF");
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 68, disp_buf, ui::Theme::kTextMid, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 88,
                                 "ROM DIR: " + rom_dir_.string(), ui::Theme::kTextDim, 1);

            // Prominent LAUNCH button card
            const bool can_play = (sel.status != SetAvailability::MissingRom);
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 612, bot_y, 224, bot_h,
                                   can_play ? 0xFF2E220Eu : 0xFF1E1418u,
                                   can_play ? ui::Theme::kAmberBright : ui::Theme::kCrimson,
                                   can_play ? ui::Theme::kAmberBright : ui::Theme::kCrimson);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 668, bot_y + 30,
                                 can_play ? "LAUNCH" : "MISSING", can_play ? ui::Theme::kAmberBright : ui::Theme::kCrimson, 2);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 640, bot_y + 66,
                                 can_play ? "[ENTER / A / START]" : "Add legal ROMs to roms/",
                                 ui::Theme::kTextHi, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 652, bot_y + 84,
                                 "[F5] Rescan ROM Folder", ui::Theme::kTextMid, 1);
        } else if (active_tab == kTabSettings) {
            // Spacious, decluttered Settings Tab
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, 112, kCanvasW - 48, 376,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderDim, ui::Theme::kAmber);

            struct SettingRow { const char* label; std::string value; float slider; };
            std::vector<SettingRow> rows = {
                { "Fullscreen Desktop Mode",  config_.fullscreen ? "ON" : "OFF", -1.0f },
                { "Screen Orientation",       config_.tate_mode ? "TATE (Vertical)" : "Landscape", -1.0f },
                { "Aspect Ratio",             config_.arcade_aspect ? "3:4 Arcade CRT" : "1:2 Raw Pixel", -1.0f },
                { "Screen Size Zoom (X360)",  std::to_string(config_.display_zoom_percent) + "%",
                                              static_cast<float>(config_.display_zoom_percent - 75) / 75.0f },
                { "HD Graphics Filter",       graphics_filter_name(config_.gfx_filter), -1.0f },
                { "CRT Scanlines",            scanline_mode_name(config_.scanlines), -1.0f },
                { "M2 Side-Panel Gadgets",    config_.side_gadgets ? "ON (Widescreen)" : "OFF", -1.0f },
                { "Rapid-Fire Autofire Rate", autofire_rate_name(config_.autofire_rate), -1.0f },
                { "Master Audio Volume",      std::to_string(config_.volume_percent) + "%",
                                              static_cast<float>(config_.volume_percent) / 100.0f },
                { "Hardware Free Play DIP",   config_.freeplay ? "ON (Free Play)" : "OFF (Coin)", -1.0f },
                { "PGM System BIOS",          config_.bios == PgmBiosVersion::V2 ? "BIOS V2 (Default)" : "BIOS V1", -1.0f },
                { "CPU Execution Engine",     config_.prefer_native ? "Native C++20 (When Linked)" : "Reference Shell", -1.0f },
            };

            for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
                const int ry = 124 + i * 29;
                const bool is_sel = (i == setting_idx);
                if (is_sel) {
                    fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 36, ry, kCanvasW - 72, 25, ui::Theme::kBgSelected);
                    draw_rect_outline_argb(canvas.data(), kCanvasW, kCanvasH, 36, ry, kCanvasW - 72, 25, ui::Theme::kAmber);
                }
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 52, ry + 8,
                                     (is_sel ? "> " : "  ") + std::string(rows[static_cast<size_t>(i)].label),
                                     is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);

                const int vx = 450;
                if (rows[static_cast<size_t>(i)].slider >= 0.0f) {
                    ui::draw_slider_bar(canvas.data(), kCanvasW, kCanvasH, vx, ry + 6, 200, 12,
                                        rows[static_cast<size_t>(i)].slider,
                                        is_sel ? ui::Theme::kAmberBright : ui::Theme::kCyan);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, vx + 214, ry + 8,
                                         rows[static_cast<size_t>(i)].value,
                                         is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);
                } else {
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, vx, ry + 8,
                                         "< " + rows[static_cast<size_t>(i)].value + " >",
                                         is_sel ? ui::Theme::kAmberBright : ui::Theme::kCyan, 1);
                }
            }
        } else {
            // Illustrated 5-page About This Game Encyclopedia!
            ui::render_about_game_panel(canvas.data(), kCanvasW, kCanvasH, 24, 112, kCanvasW - 48, 376, about_page);
        }

        // Status banner or clean footer
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 0, kCanvasH - 34, kCanvasW, 31, 0xFF0C101Au);
        if (!status_banner.empty() && static_cast<int32_t>(status_expire_ms - now) > 0) {
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 24, kCanvasH - 23,
                                 status_banner, ui::Theme::kAmberBright, 1);
        } else {
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 24, kCanvasH - 23,
                                 "LB/RB or Q/E: Switch Tab   ARROWS/STICK: Navigate   ENTER/A: Launch/Toggle   ESC/B: Exit",
                                 ui::Theme::kTextMid, 1);
        }

        // Aspect-fit letterboxed present into resizable window
        int win_w = 1040, win_h = 650;
        SDL_GetWindowSize(window, &win_w, &win_h);
        const double scale = std::min(static_cast<double>(win_w) / kCanvasW,
                                      static_cast<double>(win_h) / kCanvasH);
        const int dw = std::max(1, static_cast<int>(kCanvasW * scale));
        const int dh = std::max(1, static_cast<int>(kCanvasH * scale));
        dst_rect = { (win_w - dw) / 2, (win_h - dh) / 2, dw, dh };

        SDL_UpdateTexture(tex, nullptr, canvas.data(), kCanvasW * static_cast<int>(sizeof(uint32_t)));
        SDL_SetRenderDrawColor(renderer, 7, 9, 15, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, tex, nullptr, &dst_rect);
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }

    pad.close();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

int LauncherApp::run_session(const std::filesystem::path& miss_trace_out_path,
                             const std::filesystem::path& trace_out_path) {
    load_launcher_config(config_path_, config_);

    while (true) {
        const LauncherSelection sel = run_once();
        if (!sel.launch_requested) {
            return 0;
        }
        config_ = sel.config;

        LoadOptions load_opts;
        load_opts.rom_dir = rom_dir_;
        load_opts.requested_version = config_.version;
        load_opts.requested_region  = config_.region;
        load_opts.requested_bios    = config_.bios;

        const LoadedRomSet loaded = load_and_verify_roms(load_opts);
        std::cout << format_verification_report(loaded) << std::flush;
        if (!loaded.all_required_ok) {
            std::cerr << "[Launcher] Selected set failed verification; returning to launcher.\n";
            continue;
        }

        ShellConfig scfg;
        scfg.tate_mode = config_.tate_mode;
        scfg.scale = config_.scale;
        scfg.fullscreen = config_.fullscreen;
        scfg.display_zoom_percent = config_.display_zoom_percent;
        scfg.arcade_aspect = config_.arcade_aspect;
        scfg.side_gadgets = config_.side_gadgets;
        scfg.integer_scaling = config_.integer_scaling;
        scfg.gfx_filter = config_.gfx_filter;
        scfg.scanlines = config_.scanlines;
        scfg.autofire_rate = config_.autofire_rate;
        scfg.hitbox_overlay = config_.hitbox_overlay;
        scfg.enable_audio = config_.enable_audio;
        scfg.volume_percent = config_.volume_percent;
        scfg.show_hud = config_.show_hud;
        scfg.freeplay = config_.freeplay;
        scfg.dip_music_on = config_.dip_music_on;
        scfg.dip_voice_on = config_.dip_voice_on;
        scfg.input_remap = config_.input_remap;
        scfg.rom_dir = rom_dir_;
        scfg.nvram_path = rom_dir_ / (loaded.set_name + ".nv");
        scfg.states_dir = rom_dir_ / "states";
        scfg.practice_dir = rom_dir_ / "practice";
        scfg.replays_dir = rom_dir_ / "replays";
        scfg.config_ini_path = config_path_;
        scfg.trace_out_path = trace_out_path;
        scfg.miss_trace_out_path = miss_trace_out_path;
        scfg.recomp_module = sel.selected_module;

        if (scfg.recomp_module) {
            std::cout << "[Launcher] Launching " << loaded.set_name << " in NATIVE RECOMPILED C++ mode ("
                      << scfg.recomp_module->function_count << " fns / "
                      << scfg.recomp_module->instruction_count << " insns)\n";
        } else {
            std::cout << "[Launcher] Launching " << loaded.set_name << " in MUSASHI REFERENCE SHELL mode\n";
        }

        ShellApp app(loaded, scfg);
        const int exit_code = app.run();
        // Reload config in case display zoom / filters / remaps / DIPs were changed in-game
        load_launcher_config(config_path_, config_);
        if (exit_code == kShellExitQuitToDesktop) {
            return 0;
        }
    }
}

} // namespace ddp2
