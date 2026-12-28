#include "ddp2/launcher_app.h"
#include "ddp2/about_ui.h"
#include "ddp2/app_icon_rgba.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/scoreboard.h"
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
constexpr int kTabRecords  = 2;
constexpr int kTabAbout    = 3;
constexpr int kTabCount    = 4;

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

std::string format_score_commas(uint64_t score) {
    const std::string s = std::to_string(score);
    std::string out;
    out.reserve(s.size() + s.size() / 3);
    const size_t n = s.size();
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && ((n - i) % 3) == 0) out.push_back(',');
        out.push_back(s[i]);
    }
    return out;
}

const char* localized_difficulty_label(GameDifficulty d, UiLanguage lang) {
    switch (d) {
        case GameDifficulty::Easy:     return tr(StrId::DiffEasy, lang);
        case GameDifficulty::Normal:   return tr(StrId::DiffNormal, lang);
        case GameDifficulty::Hard:     return tr(StrId::DiffHard, lang);
        case GameDifficulty::VeryHard: return tr(StrId::DiffVeryHard, lang);
    }
    return difficulty_name(d);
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

    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        std::cerr << "[Launcher] SDL_Init failed: " << SDL_GetError() << "\n";
        return result;
    }

    uint32_t win_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI;
    if (config_.fullscreen) {
        win_flags |= static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    SDL_Window* window = SDL_CreateWindow(
        "DoDonPachi II: Bee Storm (ddp2-recomp) - Tactical Launcher",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1040, 650,
        win_flags);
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
                                         SDL_TEXTUREACCESS_STREAMING, kCanvasW * 2, kCanvasH * 2);
    std::vector<uint32_t> canvas(static_cast<size_t>(kCanvasW * kCanvasH), ui::Theme::kBgDeep);
    std::vector<uint32_t> canvas_2x(static_cast<size_t>(kCanvasW * 2 * kCanvasH * 2), ui::Theme::kBgDeep);

    LauncherPad pad;
    pad.open_first();
    DirRepeater rep;

    int active_tab = kTabPlay;
    int setting_idx = 0;
    int setting_scroll = 0;
    int about_page = 0;
    constexpr int kSettingCount = 22;
    constexpr int kVisibleSettings = 12;

    // Cached scoreboard & per-mode/difficulty stage records for the currently selected ROM set
    std::string loaded_records_key;
    LocalScoreboard cached_scoreboard;
    Ddp2StageRecords cached_stage_records{};
    GameMode records_game_mode = config_.game_mode;
    DifficultyMode records_diff_mode = config_.difficulty_mode;
    GameDifficulty records_diff = config_.difficulty;
    bool records_confirm_reset = false;

    auto refresh_records_for_selected = [&]() {
        if (selected_set < 0 || selected_set >= static_cast<int>(catalog.sets.size())) return;
        const std::string set_name(catalog.sets[static_cast<size_t>(selected_set)].spec.mame_set_name);
        const std::string key = set_name + ":" + stage_records_bucket_key(records_game_mode, records_diff_mode, records_diff);
        if (key == loaded_records_key) return;
        loaded_records_key = key;
        cached_scoreboard = LocalScoreboard{};
        cached_scoreboard.load(rom_dir_ / (set_name + "_scoreboard.ini"));
        cached_stage_records = Ddp2StageRecords{};
        load_stage_records_for(rom_dir_ / (set_name + "_records.ini"),
                               records_diff_mode, records_diff, cached_stage_records, records_game_mode);
    };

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
            case 0: {
                int gm = (static_cast<int>(config_.game_mode) + delta + 4) % 4;
                config_.game_mode = static_cast<GameMode>(gm);
                break;
            }
            case 1: {
                int sd = (static_cast<int>(config_.slowdown_mode) + delta + 4) % 4;
                config_.slowdown_mode = static_cast<SlowdownMode>(sd);
                break;
            }
            case 2: {
                int fp = (static_cast<int>(config_.firepower_mode) + delta + 4) % 4;
                config_.firepower_mode = static_cast<FirepowerMode>(fp);
                break;
            }
            case 3: {
                int d = (static_cast<int>(config_.difficulty) + delta + 4) % 4;
                config_.difficulty = static_cast<GameDifficulty>(d);
                break;
            }
            case 4: {
                int dm = (static_cast<int>(config_.difficulty_mode) + delta + 3) % 3;
                config_.difficulty_mode = static_cast<DifficultyMode>(dm);
                break;
            }
            case 5:
                config_.starting_lives = std::clamp(config_.starting_lives + delta, 1, 5);
                break;
            case 6: {
                int em = (static_cast<int>(config_.extend_mode) + delta + 6) % 6;
                config_.extend_mode = static_cast<ExtendMode>(em);
                break;
            }
            case 7:
                config_.unlock_stage7_tlb = !config_.unlock_stage7_tlb;
                break;
            case 8: {
                int lg = (static_cast<int>(config_.language) + delta + 6) % 6;
                config_.language = static_cast<UiLanguage>(lg);
                break;
            }
            case 9:
                config_.fullscreen = !config_.fullscreen;
                SDL_SetWindowFullscreen(window, config_.fullscreen
                                                    ? static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP)
                                                    : 0u);
                break;
            case 10: config_.tate_mode = !config_.tate_mode; break;
            case 11:
                config_.tate_rotation = (config_.tate_rotation == TateRotation::Ccw270)
                                            ? TateRotation::Cw90
                                            : TateRotation::Ccw270;
                break;
            case 12: config_.arcade_aspect = !config_.arcade_aspect; break;
            case 13: config_.display_zoom_percent = std::clamp(config_.display_zoom_percent + delta * 5, 75, 150); break;
            case 14: {
                int gf = (static_cast<int>(config_.gfx_filter) + delta + 5) % 5;
                config_.gfx_filter = static_cast<GraphicsFilter>(gf);
                break;
            }
            case 15: {
                int sm = (static_cast<int>(config_.scanlines) + delta + 3) % 3;
                config_.scanlines = static_cast<ScanlineMode>(sm);
                break;
            }
            case 16: config_.side_gadgets = !config_.side_gadgets; break;
            case 17: {
                int af = (static_cast<int>(config_.autofire_rate) + delta + 5) % 5;
                config_.autofire_rate = static_cast<AutofireRate>(af);
                break;
            }
            case 18: config_.volume_percent = std::clamp(config_.volume_percent + delta * 10, 0, 100); break;
            case 19: config_.freeplay = !config_.freeplay; break;
            case 20: config_.bios = (config_.bios == PgmBiosVersion::V2) ? PgmBiosVersion::V1 : PgmBiosVersion::V2; break;
            case 21: config_.prefer_native = !config_.prefer_native; break;
            default: break;
        }
        save_launcher_config(config_path_, config_);
    };

    bool running = true;
    SDL_Rect dst_rect{ 0, 0, 1040, 650 };

    while (running) {
        int out_w = 1040, out_h = 650;
        SDL_GetRendererOutputSize(renderer, &out_w, &out_h);
        int log_w = out_w, log_h = out_h;
        SDL_GetWindowSize(window, &log_w, &log_h);
        const double mouse_sx = (log_w > 0) ? (static_cast<double>(out_w) / static_cast<double>(log_w)) : 1.0;
        const double mouse_sy = (log_h > 0) ? (static_cast<double>(out_h) / static_cast<double>(log_h)) : 1.0;
        {
            const double sc = std::min(static_cast<double>(out_w) / kCanvasW,
                                       static_cast<double>(out_h) / kCanvasH);
            const int dw = std::max(1, static_cast<int>(kCanvasW * sc));
            const int dh = std::max(1, static_cast<int>(kCanvasH * sc));
            dst_rect = { (out_w - dw) / 2, (out_h - dh) / 2, dw, dh };
        }

        const uint32_t now = SDL_GetTicks();
        bool nav_u = false, nav_d = false, nav_l = false, nav_r = false;
        bool confirm = false, cancel = false;
        bool rec_cycle_mode = false, rec_reset_press = false;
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
                const bool alt_held = (ev.key.keysym.mod & KMOD_ALT) != 0;
                if ((alt_held && (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER)) ||
                    ev.key.keysym.sym == SDLK_F11) {
                    config_.fullscreen = !config_.fullscreen;
                    SDL_SetWindowFullscreen(window, config_.fullscreen
                                                        ? static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP)
                                                        : 0u);
                    save_launcher_config(config_path_, config_);
                    set_status(config_.fullscreen ? "FULLSCREEN: ON" : "FULLSCREEN: WINDOWED");
                    continue;
                }
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE: cancel = true; break;
                    case SDLK_UP:    case SDLK_w: nav_u = true; break;
                    case SDLK_DOWN:  case SDLK_s: nav_d = true; break;
                    case SDLK_LEFT:  case SDLK_a: nav_l = true; break;
                    case SDLK_RIGHT: case SDLK_d: nav_r = true; break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_z: confirm = true; break;
                    case SDLK_q: tab_delta = -1; break;
                    case SDLK_e: case SDLK_TAB: tab_delta = +1; break;
                    case SDLK_m:
                        if (active_tab == kTabRecords) rec_cycle_mode = true;
                        break;
                    case SDLK_DELETE:
                    case SDLK_BACKSPACE:
                        if (active_tab == kTabRecords) rec_reset_press = true;
                        break;
                    case SDLK_F5:
                        catalog = rescan();
                        loaded_records_key.clear();
                        set_status("ROM DIRECTORY RESCANNED");
                        break;
                    default: break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_A:
                    case SDL_CONTROLLER_BUTTON_START: confirm = true; break;
                    case SDL_CONTROLLER_BUTTON_B:     cancel = true; break;
                    case SDL_CONTROLLER_BUTTON_X:
                        if (active_tab == kTabRecords) rec_reset_press = true;
                        break;
                    case SDL_CONTROLLER_BUTTON_Y:
                        if (active_tab == kTabRecords) rec_cycle_mode = true;
                        break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  tab_delta = -1; break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: tab_delta = +1; break;
                    default: break;
                }
            } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.gc) {
                if (ev.jbutton.button == 0 || ev.jbutton.button == 7) confirm = true;
                else if (ev.jbutton.button == 1) cancel = true;
                else if (ev.jbutton.button == 2 && active_tab == kTabRecords) rec_reset_press = true;
                else if (ev.jbutton.button == 3 && active_tab == kTabRecords) rec_cycle_mode = true;
                else if (ev.jbutton.button == 4) tab_delta = -1;
                else if (ev.jbutton.button == 5) tab_delta = +1;
            } else if (ev.type == SDL_MOUSEWHEEL) {
                if (active_tab == kTabSettings || active_tab == kTabRecords) {
                    if (ev.wheel.y > 0) nav_u = true;
                    else if (ev.wheel.y < 0) nav_d = true;
                } else if (active_tab == kTabAbout) {
                    if (ev.wheel.y > 0) nav_l = true;
                    else if (ev.wheel.y < 0) nav_r = true;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                if (dst_rect.w > 0 && dst_rect.h > 0) {
                    const int px = static_cast<int>(ev.button.x * mouse_sx + 0.5);
                    const int py = static_cast<int>(ev.button.y * mouse_sy + 0.5);
                    const int cx = (px - dst_rect.x) * kCanvasW / dst_rect.w;
                    const int cy = (py - dst_rect.y) * kCanvasH / dst_rect.h;
                    // Top tab bar click (y: 66..98)
                    if (cy >= 66 && cy <= 98 && cx >= 52 && cx <= kCanvasW - 52) {
                        const int tw = (kCanvasW - 104) / kTabCount;
                        const int next_tab = std::clamp((cx - 52) / tw, 0, kTabCount - 1);
                        if (next_tab != active_tab && next_tab == kTabRecords) {
                            records_diff_mode = config_.difficulty_mode;
                            records_diff = config_.difficulty;
                            records_confirm_reset = false;
                            loaded_records_key.clear();
                        }
                        active_tab = next_tab;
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
                        } else if (cx >= 610 && cx <= 836 && cy >= 374 && cy <= 488) {
                            confirm = true; // Click PLAY button
                        }
                    } else if (active_tab == kTabSettings) {
                        if (cy >= 124 && cy < 124 + kVisibleSettings * 29) {
                            const int vis_idx = (cy - 124) / 29;
                            const int idx = setting_scroll + vis_idx;
                            if (idx >= 0 && idx < kSettingCount) {
                                setting_idx = idx;
                                adjust_setting((cx > kCanvasW / 2) ? +1 : -1);
                            }
                        }
                    } else if (active_tab == kTabRecords) {
                        if (cy >= 114 && cy <= 148) {
                            if (cx < kCanvasW / 2) nav_l = true;
                            else nav_r = true;
                        } else if (cx >= 566 && cx <= 824 && cy >= 160 && cy <= 186) {
                            // Click right card header badge to cycle difficulty / mode
                            if (cx >= 710) nav_d = true;
                            else rec_cycle_mode = true;
                        } else if (cx >= 566 && cx <= 824 && cy >= 451 && cy <= 481) {
                            rec_reset_press = true;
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
            const int prev_tab = active_tab;
            active_tab = (active_tab + tab_delta + kTabCount) % kTabCount;
            if (active_tab == kTabRecords && prev_tab != kTabRecords) {
                records_diff_mode = config_.difficulty_mode;
                records_diff = config_.difficulty;
                records_confirm_reset = false;
                loaded_records_key.clear();
            }
        }

        if (cancel) {
            if (active_tab != kTabPlay) {
                records_confirm_reset = false;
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
            if (setting_idx < setting_scroll) setting_scroll = setting_idx;
            if (setting_idx >= setting_scroll + kVisibleSettings) setting_scroll = setting_idx - kVisibleSettings + 1;
            setting_scroll = std::clamp(setting_scroll, 0, std::max(0, kSettingCount - kVisibleSettings));
            if (nav_l) adjust_setting(-1);
            if (nav_r || confirm) adjust_setting(+1);
        } else if (active_tab == kTabRecords) {
            // Left/Right cycles ROM sets; Up/Down cycles Difficulty; M/Y cycles Mode; Del/X/Click resets Stage PBs
            if (!catalog.sets.empty()) {
                const int n = static_cast<int>(catalog.sets.size());
                if (nav_l) { selected_set = (selected_set + n - 1) % n; records_confirm_reset = false; }
                if (nav_r) { selected_set = (selected_set + 1) % n; records_confirm_reset = false; }
                if (nav_u) {
                    records_diff = static_cast<GameDifficulty>((static_cast<int>(records_diff) + 3) % 4);
                    records_confirm_reset = false;
                }
                if (nav_d) {
                    records_diff = static_cast<GameDifficulty>((static_cast<int>(records_diff) + 1) % 4);
                    records_confirm_reset = false;
                }
                if (rec_cycle_mode) {
                    // Cycle across Arcade (OP/RC/COMB) -> Arrange -> Black Label -> Death Label
                    if (records_game_mode == GameMode::Arcade) {
                        const int next_dm = static_cast<int>(records_diff_mode) + 1;
                        if (next_dm < 3) {
                            records_diff_mode = static_cast<DifficultyMode>(next_dm);
                        } else {
                            records_game_mode = GameMode::Arrange;
                            records_diff_mode = DifficultyMode::ArcadeOperator;
                        }
                    } else if (records_game_mode == GameMode::Arrange) {
                        records_game_mode = GameMode::BlackLabel;
                    } else if (records_game_mode == GameMode::BlackLabel) {
                        records_game_mode = GameMode::DeathLabel;
                    } else {
                        records_game_mode = GameMode::Arcade;
                        records_diff_mode = DifficultyMode::ArcadeOperator;
                    }
                    records_confirm_reset = false;
                }
                if (rec_reset_press) {
                    if (!records_confirm_reset) {
                        records_confirm_reset = true;
                        set_status("PRESS DEL / X OR CLICK AGAIN TO RESET STAGE BESTS FOR THIS MODE!");
                    } else {
                        records_confirm_reset = false;
                        const std::string set_name(catalog.sets[static_cast<size_t>(selected_set)].spec.mame_set_name);
                        reset_stage_records_for(rom_dir_ / (set_name + "_records.ini"),
                                                records_diff_mode, records_diff, records_game_mode);
                        loaded_records_key.clear();
                        char msg[96];
                        const char* mtag = (records_game_mode == GameMode::Arcade)
                                               ? difficulty_mode_short(records_diff_mode)
                                               : game_mode_short(records_game_mode);
                        std::snprintf(msg, sizeof(msg), "STAGE BESTS RESET FOR %s [%s:%s]!",
                                      set_name.c_str(), mtag, difficulty_short(records_diff));
                        set_status(msg);
                    }
                }
            }
        } else if (active_tab == kTabAbout) {
            if (nav_l) about_page = (about_page + ui::kAboutPageCount - 1) % ui::kAboutPageCount;
            if (nav_r || confirm) about_page = (about_page + 1) % ui::kAboutPageCount;
        }

        const GameRegion sel_region = (!catalog.sets.empty())
                                          ? catalog.sets[static_cast<size_t>(selected_set)].spec.region
                                          : config_.region;
        const UiLanguage ui_lang = resolve_ui_language(config_.language, sel_region);

        if (active_tab == kTabRecords) {
            refresh_records_for_selected();
        }

        // ====================================================================
        // Render Bee Storm Tactical Launcher UI (Native 1720x1080 HiDPI Pass)
        // ====================================================================
        ui::begin_hidpi_overlay();
        ui::fill_honeycomb_bg(canvas.data(), kCanvasW, kCanvasH);

        // Armored Steel Header Bulkhead with Stylized Bee Storm Logo & LED Status Bay
        char rbuf[48];
        if (module_count_ > 0) {
            std::snprintf(rbuf, sizeof(rbuf), "%d READY (%d NATIVE)",
                          catalog.ready_native_count + catalog.ready_shell_count,
                          catalog.ready_native_count);
        } else {
            std::snprintf(rbuf, sizeof(rbuf), "%d READY (PGM SHELL)",
                          catalog.ready_native_count + catalog.ready_shell_count);
        }
        ui::draw_beestorm_header(canvas.data(), kCanvasW, kCanvasH,
                                 "NATIVE PC STATIC RECOMPILER & IGS PGM RUNTIME   v1.4.1",
                                 rbuf, module_count_ > 0, false);

        // Top 4-Tab Localized Armored Navigation Bar
        const char* tab_labels[kTabCount] = {
            tr(StrId::TabPlay, ui_lang),
            tr(StrId::TabSettings, ui_lang),
            tr(StrId::TabRecords, ui_lang),
            tr(StrId::TabAbout, ui_lang)
        };
        ui::draw_tab_bar(canvas.data(), kCanvasW, kCanvasH, 16, 66, kCanvasW - 32, 32,
                         tab_labels, kTabCount, active_tab);

        if (active_tab == kTabPlay) {
            // 3x6 Version x Region Grid (Armored Riveted Steel + CRT Radar Green + Corner LED Orbs!)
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
                                     kVerTitles[r], (r == 0) ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);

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

                    // Signature glowing 3D machined corner LED orb (matching Nano Banana mockups!)
                    if (is_sel) {
                        ui::draw_led_orb(canvas.data(), kCanvasW, kCanvasH, cx + cell_w - 14, cy + 15, 5,
                                         0xFFFFF4A8u, 0xFFFF9818u);
                    } else if (e.status == SetAvailability::ReadyNative) {
                        ui::draw_led_orb(canvas.data(), kCanvasW, kCanvasH, cx + cell_w - 14, cy + 15, 5,
                                         0xFFFFE680u, 0xFFE68A14u);
                    } else if (e.status == SetAvailability::ReadyShell) {
                        ui::draw_led_orb(canvas.data(), kCanvasW, kCanvasH, cx + cell_w - 14, cy + 15, 5,
                                         0xFF88FAFFu, 0xFF20A8C8u);
                    } else {
                        ui::draw_led_orb(canvas.data(), kCanvasW, kCanvasH, cx + cell_w - 14, cy + 15, 4,
                                         0xFF88323Cu, 0xFF42141Au);
                    }

                    const std::string reg_name = region_to_string(e.spec.region);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 10,
                                         reg_name, is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 23,
                                         e.spec.mame_set_name, is_sel ? ui::Theme::kTextHi : ui::Theme::kTextMid, 1);

                    if (e.status == SetAvailability::ReadyNative) {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       "NATIVE C++", 0xFF0A2A1Eu, ui::Theme::kEmerald, 1);
                    } else if (e.status == SetAvailability::ReadyShell) {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       tr(StrId::ValReady, ui_lang), 0xFF0C282Eu, ui::Theme::kCyan, 1);
                    } else {
                        ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, cx + 10, cy + 38,
                                       tr(StrId::ValMissing, ui_lang), 0xFF2A1016u, ui::Theme::kCrimson, 1);
                    }
                }
            }

            // Bottom Selected Set Briefing CRT Panel + Type-A Fighter Emblem + Armored LAUNCH Plate
            const auto& sel = catalog.sets[static_cast<size_t>(selected_set)];
            const int bot_y = 374;
            const int bot_h = 114;
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, bot_y, 576, bot_h,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderAmber, ui::Theme::kAmber);
            // Glowing Type-A Delta Fighter tactical schematic inside right side of briefing CRT
            ui::draw_briefing_fighter(canvas.data(), kCanvasW, kCanvasH, 552, bot_y + 56);

            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 10,
                                 std::string(sel.spec.title), ui::Theme::kAmberBright, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 25,
                                 version_highlight_short(sel.spec.version), ui::Theme::kTextHi, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 41,
                                 "ENGINE: " + sel.detail,
                                 sel.status == SetAvailability::MissingRom ? ui::Theme::kCrimson : ui::Theme::kEmerald, 1);

            char rules_buf[144];
            std::snprintf(rules_buf, sizeof(rules_buf),
                          "RULES: %s:%s | LIVES x%d | EXT: %s | TLB: %s | LANG: %s",
                          difficulty_mode_short(config_.difficulty_mode),
                          difficulty_short(config_.difficulty),
                          config_.starting_lives,
                          extend_mode_short(config_.extend_mode),
                          config_.unlock_stage7_tlb ? "UNLOCK" : "ARCADE",
                          ui_language_short(ui_lang));
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 59, rules_buf, ui::Theme::kCyan, 1);

            char disp_buf[144];
            std::snprintf(disp_buf, sizeof(disp_buf),
                          "DISPLAY: %s | %s (%s) | %d%% | %s | Side:%s",
                          config_.fullscreen ? "Full" : "Win",
                          config_.tate_mode ? "TATE" : "Land",
                          tate_rotation_short(config_.tate_rotation),
                          config_.display_zoom_percent,
                          graphics_filter_short(config_.gfx_filter),
                          config_.side_gadgets ? "ON" : "OFF");
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 76, disp_buf, ui::Theme::kTextMid, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, bot_y + 93,
                                 "ROM DIR: " + rom_dir_.string(), ui::Theme::kTextDim, 1);

            // Prominent Armored Hazard-Striped LAUNCH GAME Button Plate
            const bool can_play = (sel.status != SetAvailability::MissingRom);
            const std::string btn_lbl = can_play ? tr(StrId::LauncherLaunchGame, ui_lang)
                                                 : tr(StrId::ValMissing, ui_lang);
            ui::draw_launch_plate(canvas.data(), kCanvasW, kCanvasH, 612, bot_y, 224, bot_h,
                                  btn_lbl,
                                  can_play ? "[ENTER / A / START]" : "Add legal ROMs to roms/",
                                  "[F5] Rescan ROM Folder",
                                  can_play);
        } else if (active_tab == kTabSettings) {
            // Spacious scrollable Settings Tab (21 Game Mode, Slowdown, Gameplay, Language, Display & Audio options)
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, 112, kCanvasW - 48, 376,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderDim, ui::Theme::kAmber);

            struct SettingRow { std::string label; std::string value; float slider; };
            std::vector<SettingRow> rows = {
                { tr(StrId::LblGameMode, ui_lang),
                  tr_game_mode(config_.game_mode, ui_lang), -1.0f },
                { tr(StrId::LblCaveSlowdown, ui_lang),
                  tr_slowdown_mode(config_.slowdown_mode, ui_lang), -1.0f },
                { tr(StrId::LblFirepower, ui_lang),
                  firepower_mode_name(config_.firepower_mode), -1.0f },
                { tr(StrId::LblDifficulty, ui_lang),
                  localized_difficulty_label(config_.difficulty, ui_lang), -1.0f },
                { tr(StrId::LblDifficultyMode, ui_lang),
                  difficulty_mode_name(config_.difficulty_mode), -1.0f },
                { tr(StrId::LblStartingLives, ui_lang),
                  std::to_string(config_.starting_lives), -1.0f },
                { tr(StrId::LblExtendBonus, ui_lang),
                  extend_mode_name(config_.extend_mode), -1.0f },
                { tr(StrId::LblStage7Tlb, ui_lang),
                  (config_.unlock_stage7_tlb || config_.game_mode == GameMode::BlackLabel || config_.game_mode == GameMode::DeathLabel)
                      ? tr(StrId::ValOn, ui_lang) : tr(StrId::ValOff, ui_lang), -1.0f },
                { tr(StrId::LblLanguage, ui_lang),
                  std::string(ui_language_name(config_.language)) +
                      (config_.language == UiLanguage::Auto
                           ? (" [" + std::string(ui_language_short(ui_lang)) + "]")
                           : ""),
                  -1.0f },
                { tr(StrId::LblFullscreen, ui_lang),
                  config_.fullscreen ? tr(StrId::ValOn, ui_lang) : tr(StrId::ValOff, ui_lang), -1.0f },
                { tr(StrId::LblOrientation, ui_lang),
                  config_.tate_mode ? "TATE (Vertical Monitor)" : "Landscape (Horizontal)", -1.0f },
                { tr(StrId::LblTateRotation, ui_lang),
                  tate_rotation_name(config_.tate_rotation), -1.0f },
                { tr(StrId::LblArcadeAspect, ui_lang),
                  config_.arcade_aspect
                      ? (config_.tate_mode ? "4:3 Arcade CRT" : "3:4 Arcade CRT")
                      : (config_.tate_mode ? "2:1 Raw Pixel" : "1:2 Raw Pixel"), -1.0f },
                { tr(StrId::LblScreenZoom, ui_lang),
                  std::to_string(config_.display_zoom_percent) + "%",
                  static_cast<float>(config_.display_zoom_percent - 75) / 75.0f },
                { tr(StrId::LblGraphicsFilter, ui_lang),
                  graphics_filter_name(config_.gfx_filter), -1.0f },
                { tr(StrId::LblCrtScanlines, ui_lang),
                  scanline_mode_name(config_.scanlines), -1.0f },
                { tr(StrId::LblM2Sidebars, ui_lang),
                  config_.side_gadgets ? tr(StrId::ValOn, ui_lang) : tr(StrId::ValOff, ui_lang), -1.0f },
                { tr(StrId::LblAutofireRate, ui_lang),
                  autofire_rate_name(config_.autofire_rate), -1.0f },
                { tr(StrId::LblMasterVolume, ui_lang),
                  std::to_string(config_.volume_percent) + "%",
                  static_cast<float>(config_.volume_percent) / 100.0f },
                { tr(StrId::LblFreePlay, ui_lang),
                  config_.freeplay ? tr(StrId::ValOn, ui_lang) : tr(StrId::ValOff, ui_lang), -1.0f },
                { tr(StrId::LblPgmBios, ui_lang),
                  config_.bios == PgmBiosVersion::V2 ? "BIOS V2 (Default)" : "BIOS V1", -1.0f },
                { tr(StrId::LblCpuEngine, ui_lang),
                  config_.prefer_native ? "Native C++20 (When Linked)" : "Reference Shell", -1.0f },
            };

            const int end_i = std::min(kSettingCount, setting_scroll + kVisibleSettings);
            for (int i = setting_scroll; i < end_i; ++i) {
                const int vis = i - setting_scroll;
                const int ry = 124 + vis * 29;
                const bool is_sel = (i == setting_idx);
                if (is_sel) {
                    fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 36, ry, kCanvasW - 86, 25, ui::Theme::kBgSelected);
                    draw_rect_outline_argb(canvas.data(), kCanvasW, kCanvasH, 36, ry, kCanvasW - 86, 25, ui::Theme::kAmber);
                }
                const auto& row = rows[static_cast<size_t>(i)];
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 52, ry + 7,
                                     (is_sel ? "> " : "  ") + row.label,
                                     is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);

                const int vx = 444;
                if (row.slider >= 0.0f) {
                    ui::draw_slider_bar(canvas.data(), kCanvasW, kCanvasH, vx, ry + 6, 188, 12,
                                        row.slider,
                                        is_sel ? ui::Theme::kAmberBright : ui::Theme::kCyan);
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, vx + 202, ry + 7,
                                         row.value,
                                         is_sel ? ui::Theme::kAmberBright : ui::Theme::kTextHi, 1);
                } else {
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, vx, ry + 7,
                                         "< " + row.value + " >",
                                         is_sel ? ui::Theme::kAmberBright : ui::Theme::kCyan, 1);
                }
            }

            // Scrollbar track & thumb on right edge of Settings card
            const int sb_x = kCanvasW - 42;
            const int sb_y = 124;
            const int sb_h = kVisibleSettings * 29 - 4;
            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, sb_x, sb_y, 8, sb_h, 0xFF141A26u);
            const int thumb_h = std::max(28, sb_h * kVisibleSettings / kSettingCount);
            const int max_scroll = std::max(1, kSettingCount - kVisibleSettings);
            const int thumb_y = sb_y + (sb_h - thumb_h) * setting_scroll / max_scroll;
            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, sb_x + 1, thumb_y, 6, thumb_h, ui::Theme::kAmber);

            char pg_buf[48];
            std::snprintf(pg_buf, sizeof(pg_buf), "%d / %d", setting_idx + 1, kSettingCount);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, kCanvasW - 92, 474, pg_buf, ui::Theme::kTextDim, 1);
        } else if (active_tab == kTabRecords) {
            // Top-10 Local Scoreboard, 1CC Clear History & Stage Personal Bests
            const auto& sel = catalog.sets[static_cast<size_t>(selected_set)];

            // Header selector strip (switch ROM set with Left/Right)
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, 112, kCanvasW - 48, 36,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderAmber, ui::Theme::kAmber);
            char hdr_buf[128];
            std::snprintf(hdr_buf, sizeof(hdr_buf), "<  %s  [%s]  (%d / %zu)  >",
                          sel.spec.title, sel.spec.mame_set_name,
                          selected_set + 1, catalog.sets.size());
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 40, 125, hdr_buf, ui::Theme::kAmberBright, 1);

            char stat_buf[64];
            std::snprintf(stat_buf, sizeof(stat_buf), "RUNS:%d  1CC:%d  TLB:%d",
                          cached_scoreboard.total_runs(),
                          cached_scoreboard.total_1cc(),
                          cached_scoreboard.total_tlb());
            ui::draw_badge(canvas.data(), kCanvasW, kCanvasH,
                           kCanvasW - measure_text_argb(stat_buf, 1) - 52, 121,
                           stat_buf, 0xFF10242Eu, ui::Theme::kCyan, 1);

            // Left Card: Top-10 Scoreboard & 1CC History
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 24, 156, 520, 332,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderDim, ui::Theme::kAmber);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 38, 168,
                                 tr(StrId::LauncherRecordsHeader, ui_lang), ui::Theme::kAmberBright, 1);
            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 36, 186, 496, 1, ui::Theme::kBorderDim);

            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 40, 194,
                                 "#   SCORE            STG   DIFF   CLEAR  CHAIN  DATE",
                                 ui::Theme::kTextMid, 1);

            const auto& entries = cached_scoreboard.entries();
            if (entries.empty()) {
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 48, 252,
                                     tr(StrId::LauncherNoRunsYet, ui_lang), ui::Theme::kTextMid, 1);
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 48, 274,
                                     "Complete a run to record your Score, Stage, Difficulty & 1CC badge!",
                                     ui::Theme::kTextDim, 1);
            } else {
                for (size_t i = 0; i < entries.size() && i < 10; ++i) {
                    const auto& e = entries[i];
                    const int ry = 214 + static_cast<int>(i) * 26;
                    if ((i % 2) == 0) {
                        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 36, ry - 3, 496, 22, 0xFF111826u);
                    }
                    const std::string sc_str = format_score_commas(e.score);
                    const char* clear_tag = e.cleared_tlb ? "TLB!" : (e.cleared_1cc ? "1CC" : "---");
                    char line[128];
                    std::snprintf(line, sizeof(line), "%2zu  %-15s  S%-2d   %-4s   %-4s   %4d   %s",
                                  i + 1,
                                  sc_str.c_str(),
                                  e.stage_reached,
                                  difficulty_short(e.difficulty),
                                  clear_tag,
                                  e.max_chain,
                                  e.date_str.empty() ? "----" : e.date_str.c_str());
                    const uint32_t col = (i == 0)
                                             ? ui::Theme::kAmberBright
                                             : (e.cleared_tlb ? ui::Theme::kEmerald
                                                              : (e.cleared_1cc ? ui::Theme::kCyan : ui::Theme::kTextHi));
                    ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 40, ry + 2, line, col, 1);
                }
            }

            // Right Card: Per-Difficulty Stage Personal Bests (S1..S7) + Reset Button
            ui::draw_tactical_card(canvas.data(), kCanvasW, kCanvasH, 554, 156, 282, 332,
                                   ui::Theme::kBgPanel, ui::Theme::kBorderDim, ui::Theme::kCyan);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 566, 168,
                                 tr(StrId::GadStageLadder, ui_lang), ui::Theme::kCyan, 1);
            {
                char dbadge[32];
                const char* mtag = (records_game_mode == GameMode::Arcade)
                                       ? difficulty_mode_short(records_diff_mode)
                                       : game_mode_short(records_game_mode);
                std::snprintf(dbadge, sizeof(dbadge), "%s:%s", mtag, difficulty_short(records_diff));
                const int bw = measure_text_argb(dbadge, 1) + 14;
                ui::draw_badge(canvas.data(), kCanvasW, kCanvasH, 826 - bw, 164,
                               dbadge, 0xFF142434u, ui::Theme::kAmberBright, 1);
            }
            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 566, 186, 258, 1, ui::Theme::kBorderDim);

            {
                char best_line[64];
                std::snprintf(best_line, sizeof(best_line), "BEST: %s",
                              format_score_commas(cached_stage_records.all_time_high_score).c_str());
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 568, 193,
                                     best_line, ui::Theme::kAmberBright, 1);
            }

            for (int st = 1; st <= Ddp2StageRecords::kNumStages; ++st) {
                const int sy = 211 + (st - 1) * 32;
                fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 566, sy, 258, 28,
                               (st % 2 == 1) ? 0xFF111826u : 0xFF0D121Eu);
                char st_hdr[48];
                std::snprintf(st_hdr, sizeof(st_hdr), "S%d  %s", st, ddp2_stage_name(st));
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 574, sy + 4, st_hdr,
                                     (st == 7) ? ui::Theme::kCrimson : ui::Theme::kTextMid, 1);
                const uint64_t pb = cached_stage_records.stage_best_score[static_cast<size_t>(st - 1)];
                const std::string pb_str = (pb > 0) ? format_score_commas(pb) : "----------";
                ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 574, sy + 16, pb_str,
                                     (pb > 0) ? ui::Theme::kEmerald : ui::Theme::kTextDim, 1);
            }

            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH, 568, 439,
                                 "UP/DN: Diff   M/Y: Mode   DEL/X: Reset", ui::Theme::kTextDim, 1);

            const uint32_t btn_bg = records_confirm_reset ? 0xFF3A121Au : 0xFF281E0Eu;
            const uint32_t btn_bd = records_confirm_reset ? ui::Theme::kCrimson : ui::Theme::kAmber;
            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 566, 453, 258, 26, btn_bg);
            draw_rect_outline_argb(canvas.data(), kCanvasW, kCanvasH, 566, 453, 258, 26, btn_bd);
            std::string btn_txt;
            if (records_confirm_reset) {
                btn_txt = "CLICK / PRESS AGAIN TO RESET!";
            } else {
                const char* mtag = (records_game_mode == GameMode::Arcade)
                                       ? difficulty_mode_short(records_diff_mode)
                                       : game_mode_short(records_game_mode);
                btn_txt = std::string(tr(StrId::LblResetStageBests, ui_lang)) + " [" +
                          mtag + ":" + difficulty_short(records_diff) + "]";
            }
            const int btw = measure_text_argb(btn_txt, 1);
            ui::draw_text_shadow(canvas.data(), kCanvasW, kCanvasH,
                                 566 + std::max(6, (258 - btw) / 2), 462,
                                 btn_txt, records_confirm_reset ? ui::Theme::kCrimson : ui::Theme::kAmberBright, 1);
        } else {
            // Illustrated 10-page Localized About This Game Encyclopedia (includes Arrange & Black/Death Label)!
            ui::render_about_game_panel(canvas.data(), kCanvasW, kCanvasH, 24, 112, kCanvasW - 48, 376, about_page, ui_lang);
        }

        // Riveted armored steel footer bar
        if (!status_banner.empty() && static_cast<int32_t>(status_expire_ms - now) > 0) {
            ui::draw_steel_footer(canvas.data(), kCanvasW, kCanvasH, status_banner, ui::Theme::kAmberBright);
        } else {
            ui::draw_steel_footer(canvas.data(), kCanvasW, kCanvasH,
                                  "LB/RB or Q/E: Switch Tab   ARROWS/STICK: Navigate   ENTER/A: Launch/Toggle   ESC/B: Exit",
                                  ui::Theme::kTextMid);
        }

        // Aspect-fit letterboxed present into resizable/fullscreen High-DPI output
        int ren_w = 1040, ren_h = 650;
        SDL_GetRendererOutputSize(renderer, &ren_w, &ren_h);
        const double scale = std::min(static_cast<double>(ren_w) / kCanvasW,
                                      static_cast<double>(ren_h) / kCanvasH);
        const int dw = std::max(1, static_cast<int>(kCanvasW * scale));
        const int dh = std::max(1, static_cast<int>(kCanvasH * scale));
        dst_rect = { (ren_w - dw) / 2, (ren_h - dh) / 2, dw, dh };

        ui::upscale_sharp_2x(canvas.data(), kCanvasW, kCanvasH, canvas_2x.data());
        ui::flush_hidpi_overlay(canvas_2x.data(), kCanvasW * 2, kCanvasH * 2);
        SDL_UpdateTexture(tex, nullptr, canvas_2x.data(), (kCanvasW * 2) * static_cast<int>(sizeof(uint32_t)));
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
        scfg.tate_rotation = config_.tate_rotation;
        scfg.scale = config_.scale;
        scfg.fullscreen = config_.fullscreen;
        scfg.display_zoom_percent = config_.display_zoom_percent;
        scfg.arcade_aspect = config_.arcade_aspect;
        scfg.side_gadgets = config_.side_gadgets;
        scfg.integer_scaling = config_.integer_scaling;
        scfg.gfx_filter = config_.gfx_filter;
        scfg.scanlines = config_.scanlines;
        scfg.autofire_rate = config_.autofire_rate;
        scfg.game_mode = config_.game_mode;
        scfg.slowdown_mode = config_.slowdown_mode;
        scfg.firepower_mode = config_.firepower_mode;
        scfg.hitbox_overlay = config_.hitbox_overlay;
        scfg.enable_audio = config_.enable_audio;
        scfg.volume_percent = config_.volume_percent;
        scfg.show_hud = config_.show_hud;
        scfg.freeplay = config_.freeplay;
        scfg.dip_music_on = config_.dip_music_on;
        scfg.dip_voice_on = config_.dip_voice_on;
        scfg.difficulty = config_.difficulty;
        scfg.difficulty_mode = config_.difficulty_mode;
        scfg.starting_lives = config_.starting_lives;
        scfg.extend_mode = config_.extend_mode;
        scfg.unlock_stage7_tlb = config_.unlock_stage7_tlb;
        scfg.language = config_.language;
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
        // Reload config in case display zoom / filters / difficulty / language / remaps were changed in-game
        load_launcher_config(config_path_, config_);
        if (exit_code == kShellExitQuitToDesktop) {
            return 0;
        }
    }
}

} // namespace ddp2
