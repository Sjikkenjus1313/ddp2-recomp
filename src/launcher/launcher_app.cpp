#include "ddp2/launcher_app.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/shell_app.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace ddp2 {

namespace {

constexpr int kCanvasW = 640;
constexpr int kCanvasH = 460;

// Clean arcade-cabinet color palette (ARGB8888)
constexpr uint32_t kColBg         = 0xFF0B0F18u;
constexpr uint32_t kColPanel      = 0xFF131A28u;
constexpr uint32_t kColPanelAlt   = 0xFF182234u;
constexpr uint32_t kColBorder     = 0xFF2B3B58u;
constexpr uint32_t kColBorderHi   = 0xFFFFB300u;
constexpr uint32_t kColAccent     = 0xFFFFB300u; // Bee-gold highlight
constexpr uint32_t kColTitle      = 0xFFFFD54Fu;
constexpr uint32_t kColText       = 0xFFE6EDF7u;
constexpr uint32_t kColTextDim    = 0xFF7D8DA8u;
constexpr uint32_t kColReadyNat   = 0xFF3DDB6Eu;
constexpr uint32_t kColReadyShell = 0xFF4FC3F7u;
constexpr uint32_t kColMissing    = 0xFF667085u;
constexpr uint32_t kColError      = 0xFFFF5A5Fu;
constexpr uint32_t kColRowSel     = 0xFF23334Eu;
constexpr uint32_t kColBtnLaunch  = 0xFF1F6F43u;
constexpr uint32_t kColBtnLaunchHi= 0xFF2BA85Eu;

void draw_rect_outline(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t col) {
    fill_rect_argb(buf, w, h, x, y, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y + rh - 1, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y, 1, rh, col);
    fill_rect_argb(buf, w, h, x + rw - 1, y, 1, rh, col);
}

const char* version_date(GameVersion v) {
    switch (v) {
        case GameVersion::V102: return "09/10/01";
        case GameVersion::V101: return "07/10/01";
        case GameVersion::V100: return "05/21/01";
    }
    return "";
}

struct LauncherPad {
    SDL_GameController* controller = nullptr;
    SDL_Joystick* joystick = nullptr;
    SDL_JoystickID id = -1;
    std::string name;

    void close() {
        if (controller) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
        } else if (joystick) {
            SDL_JoystickClose(joystick);
        }
        joystick = nullptr;
        id = -1;
        name.clear();
    }

    void try_open(int idx) {
        if (controller || joystick) return;
        if (SDL_IsGameController(idx)) {
            controller = SDL_GameControllerOpen(idx);
            if (controller) {
                joystick = SDL_GameControllerGetJoystick(controller);
                id = SDL_JoystickInstanceID(joystick);
                const char* n = SDL_GameControllerName(controller);
                name = n ? n : "GameController";
            }
        } else {
            joystick = SDL_JoystickOpen(idx);
            if (joystick) {
                id = SDL_JoystickInstanceID(joystick);
                const char* n = SDL_JoystickName(joystick);
                name = n ? n : "USB Joystick";
            }
        }
    }

    void scan_all() {
        const int n = SDL_NumJoysticks();
        for (int i = 0; i < n; ++i) {
            try_open(i);
            if (controller || joystick) break;
        }
    }
};

} // namespace

LauncherApp::LauncherApp(std::filesystem::path rom_dir,
                         const recomp::RecompModuleDescriptor* const* compiled_modules,
                         size_t module_count,
                         LauncherConfig initial_config)
    : rom_dir_(std::move(rom_dir)),
      config_path_(rom_dir_ / "ddp2_config.ini"),
      compiled_modules_(compiled_modules),
      module_count_(module_count),
      config_(initial_config) {}

LauncherSelection LauncherApp::run_once() {
    LauncherSelection result{};
    result.config = config_;

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "Launcher SDL_Init failed: %s\n", SDL_GetError());
        return result;
    }

    LauncherPad pad;
    pad.scan_all();

    SDL_Window* window = SDL_CreateWindow(
        "DoDonPachi II: Bee Storm - Native PC Launcher",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        960, 690,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        pad.close();
        SDL_Quit();
        return result;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        SDL_DestroyWindow(window);
        pad.close();
        SDL_Quit();
        return result;
    }

    SDL_Texture* tex = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kCanvasW, kCanvasH
    );

    // Scan ROM inventory & build 18-set matrix
    LauncherCatalog catalog = build_launcher_catalog(
        rom_dir_, scan_rom_directory(rom_dir_), compiled_modules_, module_count_);

    // Version order in catalog: 0=V102, 1=V101, 2=V100
    // Region order in catalog:  0=World, 1=Japan, 2=HongKong, 3=Korea, 4=Taiwan, 5=China
    static constexpr GameVersion kVerTab[3] = { GameVersion::V102, GameVersion::V101, GameVersion::V100 };
    static constexpr GameRegion  kRegRow[6] = {
        GameRegion::World, GameRegion::Japan, GameRegion::HongKong,
        GameRegion::Korea, GameRegion::Taiwan, GameRegion::China
    };

    int sel_ver_idx = 0;
    int sel_reg_idx = 0;
    for (int i = 0; i < 3; ++i) if (kVerTab[i] == config_.version) sel_ver_idx = i;
    for (int i = 0; i < 6; ++i) if (kRegRow[i] == config_.region)  sel_reg_idx = i;

    // Auto-snap to first available ready set if saved selection is missing
    auto get_entry = [&](int vi, int ri) -> const SetEntryStatus& {
        return catalog.sets[static_cast<size_t>(vi * 6 + ri)];
    };
    if (get_entry(sel_ver_idx, sel_reg_idx).status == SetAvailability::MissingRom) {
        for (int vi = 0; vi < 3; ++vi) {
            bool found = false;
            for (int ri = 0; ri < 6; ++ri) {
                if (get_entry(vi, ri).status != SetAvailability::MissingRom) {
                    sel_ver_idx = vi;
                    sel_reg_idx = ri;
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }

    // Pane 0 = Regions (0..5), Pane 1 = Options (0..10)
    int active_pane = 0;
    int sel_opt_idx = 0;
    constexpr int kNumOpts = 12;
    std::string status_banner;
    uint32_t status_color = kColTextDim;

    auto sync_config_from_selection = [&]() {
        config_.version = kVerTab[sel_ver_idx];
        config_.region  = kRegRow[sel_reg_idx];
    };

    auto adjust_option = [&](int idx, int delta) {
        switch (idx) {
            case 0: config_.tate_mode = !config_.tate_mode; break;
            case 1: {
                // 0..3 -> Window 1x..4x, 4 -> Fullscreen
                int mode = config_.fullscreen ? 4 : (std::clamp(config_.scale, 1, 4) - 1);
                mode = (mode + delta + 5) % 5;
                if (mode == 4) {
                    config_.fullscreen = true;
                } else {
                    config_.fullscreen = false;
                    config_.scale = mode + 1;
                }
                break;
            }
            case 2:
                config_.display_zoom_percent = std::clamp(config_.display_zoom_percent + delta, 75, 150);
                break;
            case 3:
                config_.arcade_aspect = !config_.arcade_aspect;
                break;
            case 4: config_.side_gadgets = !config_.side_gadgets; break;
            case 5: {
                const int m = (static_cast<int>(config_.scanlines) + delta + 3) % 3;
                config_.scanlines = static_cast<ScanlineMode>(m);
                break;
            }
            case 6: {
                const int r = (static_cast<int>(config_.autofire_rate) + delta + 5) % 5;
                config_.autofire_rate = static_cast<AutofireRate>(r);
                break;
            }
            case 7: config_.hitbox_overlay = !config_.hitbox_overlay; break;
            case 8: {
                // Step volume 0 (Muted) -> 10% .. 100%
                int v = config_.enable_audio ? config_.volume_percent : 0;
                v += delta * 10;
                if (v < 0) v = 100;
                if (v > 100) v = 0;
                config_.enable_audio = (v > 0);
                config_.volume_percent = (v > 0) ? v : 100;
                break;
            }
            case 9:
                config_.bios = (config_.bios == PgmBiosVersion::V2) ? PgmBiosVersion::V1 : PgmBiosVersion::V2;
                break;
            case 10: config_.freeplay = !config_.freeplay; break;
            case 11: config_.prefer_native = !config_.prefer_native; break;
            default: break;
        }
    };

    auto try_launch = [&]() -> bool {
        sync_config_from_selection();
        const auto& e = get_entry(sel_ver_idx, sel_reg_idx);
        if (e.status == SetAvailability::MissingRom) {
            status_banner = "Cannot launch " + std::string(e.spec.mame_set_name) + ": " + e.detail;
            status_color = kColError;
            return false;
        }
        save_launcher_config(config_path_, config_);
        result.launch_requested = true;
        result.config = config_;
        result.selected_module = config_.prefer_native ? e.native_module : nullptr;
        return true;
    };

    std::vector<uint32_t> canvas(static_cast<size_t>(kCanvasW) * kCanvasH, kColBg);
    bool running = true;
    int prev_axis_x = 0, prev_axis_y = 0;
    uint32_t last_stick_ms = 0;

    while (running) {
        // Compute current aspect-preserving viewport for mouse hit-testing
        int win_w = 0, win_h = 0;
        SDL_GetRendererOutputSize(renderer, &win_w, &win_h);
        const double src_aspect = static_cast<double>(kCanvasW) / static_cast<double>(kCanvasH);
        const double dst_aspect = static_cast<double>(win_w) / static_cast<double>(std::max(1, win_h));
        SDL_Rect dst_rect{};
        if (dst_aspect > src_aspect) {
            dst_rect.h = win_h;
            dst_rect.w = static_cast<int>(win_h * src_aspect + 0.5);
            dst_rect.x = (win_w - dst_rect.w) / 2;
            dst_rect.y = 0;
        } else {
            dst_rect.w = win_w;
            dst_rect.h = static_cast<int>(win_w / src_aspect + 0.5);
            dst_rect.x = 0;
            dst_rect.y = (win_h - dst_rect.h) / 2;
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_CONTROLLERDEVICEADDED || ev.type == SDL_JOYDEVICEADDED) {
                pad.try_open(ev.jdevice.which);
            } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED || ev.type == SDL_JOYDEVICEREMOVED) {
                if (ev.jdevice.which == pad.id) {
                    pad.close();
                    pad.scan_all();
                }
            } else if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        running = false;
                        break;
                    case SDLK_q:
                    case SDLK_PAGEUP:
                        sel_ver_idx = (sel_ver_idx + 2) % 3;
                        status_banner.clear();
                        break;
                    case SDLK_e:
                    case SDLK_PAGEDOWN:
                        sel_ver_idx = (sel_ver_idx + 1) % 3;
                        status_banner.clear();
                        break;
                    case SDLK_TAB:
                        active_pane = 1 - active_pane;
                        break;
                    case SDLK_UP:
                    case SDLK_w:
                        if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 5) % 6;
                        else                  sel_opt_idx = (sel_opt_idx + kNumOpts - 1) % kNumOpts;
                        status_banner.clear();
                        break;
                    case SDLK_DOWN:
                    case SDLK_s:
                        if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 1) % 6;
                        else                  sel_opt_idx = (sel_opt_idx + 1) % kNumOpts;
                        status_banner.clear();
                        break;
                    case SDLK_LEFT:
                    case SDLK_a:
                        if (active_pane == 1) adjust_option(sel_opt_idx, -1);
                        else                  active_pane = 1;
                        break;
                    case SDLK_RIGHT:
                    case SDLK_d:
                        if (active_pane == 1) adjust_option(sel_opt_idx, +1);
                        else                  active_pane = 1;
                        break;
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                    case SDLK_SPACE:
                        if (active_pane == 1 && ev.key.keysym.sym == SDLK_SPACE) {
                            adjust_option(sel_opt_idx, +1);
                        } else if (try_launch()) {
                            running = false;
                        }
                        break;
                    case SDLK_F5:
                        catalog = build_launcher_catalog(
                            rom_dir_, scan_rom_directory(rom_dir_), compiled_modules_, module_count_);
                        status_banner = "Rescanned ROM directory (" + std::to_string(catalog.ready_native_count) +
                                        " native, " + std::to_string(catalog.ready_shell_count) + " shell ready)";
                        status_color = kColReadyShell;
                        break;
                    default:
                        break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP:
                        if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 5) % 6;
                        else                  sel_opt_idx = (sel_opt_idx + kNumOpts - 1) % kNumOpts;
                        status_banner.clear();
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
                        if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 1) % 6;
                        else                  sel_opt_idx = (sel_opt_idx + 1) % kNumOpts;
                        status_banner.clear();
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
                        if (active_pane == 1) adjust_option(sel_opt_idx, -1);
                        else                  active_pane = 1;
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
                        if (active_pane == 1) adjust_option(sel_opt_idx, +1);
                        else                  active_pane = 1;
                        break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                        sel_ver_idx = (sel_ver_idx + 2) % 3;
                        status_banner.clear();
                        break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                        sel_ver_idx = (sel_ver_idx + 1) % 3;
                        status_banner.clear();
                        break;
                    case SDL_CONTROLLER_BUTTON_X:
                    case SDL_CONTROLLER_BUTTON_Y:
                        active_pane = 1 - active_pane;
                        break;
                    case SDL_CONTROLLER_BUTTON_A:
                        if (active_pane == 1) adjust_option(sel_opt_idx, +1);
                        else if (try_launch()) running = false;
                        break;
                    case SDL_CONTROLLER_BUTTON_START:
                        if (try_launch()) running = false;
                        break;
                    case SDL_CONTROLLER_BUTTON_B:
                    case SDL_CONTROLLER_BUTTON_BACK:
                        if (active_pane == 1) active_pane = 0;
                        else running = false;
                        break;
                    default:
                        break;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                if (dst_rect.w > 0 && dst_rect.h > 0) {
                    const int cx = (ev.button.x - dst_rect.x) * kCanvasW / dst_rect.w;
                    const int cy = (ev.button.y - dst_rect.y) * kCanvasH / dst_rect.h;
                    // Version tabs (y: 62..94)
                    if (cy >= 62 && cy < 94) {
                        for (int i = 0; i < 3; ++i) {
                            const int tx = 16 + i * 204;
                            if (cx >= tx && cx < tx + 196) {
                                sel_ver_idx = i;
                                active_pane = 0;
                                status_banner.clear();
                            }
                        }
                    }
                    // Region rows (x: 16..340, y: 122..326)
                    if (cx >= 16 && cx < 340 && cy >= 122 && cy < 122 + 6 * 34) {
                        sel_reg_idx = (cy - 122) / 34;
                        active_pane = 0;
                        status_banner.clear();
                        if (ev.button.clicks >= 2 && try_launch()) running = false;
                    }
                    // Option rows (x: 356..624, y: 120..324)
                    if (cx >= 356 && cx < 624 && cy >= 120 && cy < 120 + kNumOpts * 17) {
                        sel_opt_idx = (cy - 120) / 17;
                        active_pane = 1;
                        adjust_option(sel_opt_idx, +1);
                    }
                    // Launch button (x: 356..624, y: 392..428)
                    if (cx >= 356 && cx < 624 && cy >= 392 && cy < 428) {
                        if (try_launch()) running = false;
                    }
                }
            } else if (ev.type == SDL_JOYBUTTONDOWN && !pad.controller && pad.joystick) {
                switch (ev.jbutton.button) {
                    case 0:
                        if (active_pane == 1) adjust_option(sel_opt_idx, +1);
                        else if (try_launch()) running = false;
                        break;
                    case 1:
                        if (active_pane == 1) active_pane = 0;
                        else running = false;
                        break;
                    case 2:
                    case 3:
                        active_pane = 1 - active_pane;
                        break;
                    case 4:
                        sel_ver_idx = (sel_ver_idx + 2) % 3;
                        status_banner.clear();
                        break;
                    case 5:
                        sel_ver_idx = (sel_ver_idx + 1) % 3;
                        status_banner.clear();
                        break;
                    case 7:
                    case 9:
                        if (try_launch()) running = false;
                        break;
                    default: break;
                }
            }
        }

        // Left analog stick & raw USB joystick navigation with smooth repeat debounce
        {
            int ax = 0, ay = 0;
            if (pad.controller) {
                const int16_t lx = SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_LEFTX);
                const int16_t ly = SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_LEFTY);
                if (lx < -14000) ax = -1;
                else if (lx > 14000) ax = 1;
                if (ly < -14000) ay = -1;
                else if (ly > 14000) ay = 1;
            } else if (pad.joystick) {
                if (SDL_JoystickNumHats(pad.joystick) > 0) {
                    const uint8_t hat = SDL_JoystickGetHat(pad.joystick, 0);
                    if (hat & SDL_HAT_LEFT)  ax = -1;
                    if (hat & SDL_HAT_RIGHT) ax = 1;
                    if (hat & SDL_HAT_UP)    ay = -1;
                    if (hat & SDL_HAT_DOWN)  ay = 1;
                }
                if (SDL_JoystickNumAxes(pad.joystick) >= 2) {
                    const int16_t lx = SDL_JoystickGetAxis(pad.joystick, 0);
                    const int16_t ly = SDL_JoystickGetAxis(pad.joystick, 1);
                    if (lx < -14000) ax = -1;
                    else if (lx > 14000) ax = 1;
                    if (ly < -14000) ay = -1;
                    else if (ly > 14000) ay = 1;
                }
            }
            const uint32_t now_ms = SDL_GetTicks();
            const uint32_t repeat_ms = (active_pane == 1 && sel_opt_idx == 2) ? 75u : 180u;
            if ((ax != 0 || ay != 0) && (ax != prev_axis_x || ay != prev_axis_y || now_ms - last_stick_ms > repeat_ms)) {
                if (ay < 0) {
                    if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 5) % 6;
                    else                  sel_opt_idx = (sel_opt_idx + kNumOpts - 1) % kNumOpts;
                } else if (ay > 0) {
                    if (active_pane == 0) sel_reg_idx = (sel_reg_idx + 1) % 6;
                    else                  sel_opt_idx = (sel_opt_idx + 1) % kNumOpts;
                } else if (ax != 0) {
                    if (active_pane == 1) adjust_option(sel_opt_idx, ax);
                    else                  active_pane = 1;
                }
                last_stick_ms = now_ms;
            }
            prev_axis_x = ax;
            prev_axis_y = ay;
        }

        // ====================================================================
        // Render Launcher Canvas (640x460)
        // ====================================================================
        std::fill(canvas.begin(), canvas.end(), kColBg);

        // Top Header Bar
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 0, 0, kCanvasW, 52, kColPanel);
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 0, 51, kCanvasW, 2, kColAccent);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 10,
                       "DODONPACHI II: BEE STORM", kColTitle, 0, 2);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 30,
                       "NATIVE PC RECOMPILATION  |  MULTI-VERSION & 6-REGION LAUNCHER", kColTextDim, 0, 1);

        // Controller & ROM Dir badge (top-right)
        char top_right[96];
        if (!pad.name.empty()) {
            std::snprintf(top_right, sizeof(top_right), "PAD: %.22s", pad.name.c_str());
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 460, 12, top_right, kColReadyNat, 0, 1);
        } else {
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 480, 12, "INPUT: KEYBOARD", kColTextDim, 0, 1);
        }
        std::snprintf(top_right, sizeof(top_right), "SETS: %d NAT / %d EMU",
                      catalog.ready_native_count, catalog.ready_shell_count);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 460, 28, top_right, kColReadyShell, 0, 1);

        // Version Tabs (v102, v101, v100)
        for (int vi = 0; vi < 3; ++vi) {
            const int tx = 16 + vi * 204;
            const bool active = (vi == sel_ver_idx);
            int ver_nat = 0, ver_emu = 0;
            for (int ri = 0; ri < 6; ++ri) {
                const auto st = get_entry(vi, ri).status;
                if (st == SetAvailability::ReadyNative) ver_nat++;
                else if (st == SetAvailability::ReadyShell) ver_emu++;
            }

            fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, tx, 62, 196, 32, active ? kColRowSel : kColPanel);
            draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, tx, 62, 196, 32, active ? kColBorderHi : kColBorder);

            char tlabel[48];
            std::snprintf(tlabel, sizeof(tlabel), "VER. %u (%s)", game_version_number(kVerTab[vi]), version_date(kVerTab[vi]));
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, tx + 10, 68, tlabel, active ? kColTitle : kColText, 0, 1);

            const char* badge = (ver_nat > 0) ? "[NATIVE C++]" : ((ver_emu > 0) ? "[SHELL EMU]" : "[NO ROM]");
            const uint32_t bcol = (ver_nat > 0) ? kColReadyNat : ((ver_emu > 0) ? kColReadyShell : kColMissing);
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, tx + 10, 81, badge, bcol, 0, 1);

            char rcnt[24];
            std::snprintf(rcnt, sizeof(rcnt), "%d/6 REG", ver_nat + ver_emu);
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, tx + 132, 81, rcnt, kColTextDim, 0, 1);
        }

        // Left Pane: 6-Region List
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 106,
                       "SELECT REGION (6 ARCADE REGIONS)", active_pane == 0 ? kColAccent : kColTextDim, 0, 1);
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 16, 118, 324, 212, kColPanel);
        draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 16, 118, 324, 212,
                          active_pane == 0 ? kColBorderHi : kColBorder);

        for (int ri = 0; ri < 6; ++ri) {
            const auto& e = get_entry(sel_ver_idx, ri);
            const int ry = 122 + ri * 34;
            const bool sel = (ri == sel_reg_idx);
            if (sel) {
                fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 20, ry, 316, 30, kColRowSel);
                draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 20, ry, 316, 30,
                                  active_pane == 0 ? kColAccent : kColBorder);
            } else if ((ri & 1) == 1) {
                fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 20, ry, 316, 30, kColPanelAlt);
            }

            const bool ready = (e.status != SetAvailability::MissingRom);
            char rtitle[64];
            std::snprintf(rtitle, sizeof(rtitle), "%s %-10s (%s)",
                          sel ? ">" : " ",
                          region_to_string(kRegRow[ri]),
                          e.spec.mame_set_name);
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 26, ry + 6, rtitle,
                           ready ? (sel ? kColTitle : kColText) : kColMissing, 0, 1);

            const char* pill = (e.status == SetAvailability::ReadyNative) ? "NATIVE C++"
                             : (e.status == SetAvailability::ReadyShell)  ? "SHELL EMU"
                                                                          : "MISSING";
            const uint32_t pcol = (e.status == SetAvailability::ReadyNative) ? kColReadyNat
                                : (e.status == SetAvailability::ReadyShell)  ? kColReadyShell
                                                                             : kColMissing;
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 252, ry + 11, pill, pcol, 0, 1);

            // Region sub-line
            char sub[48];
            std::snprintf(sub, sizeof(sub), "IGS027A: %-3s  68K: v%u",
                          region_to_short_code(kRegRow[ri]), game_version_number(kVerTab[sel_ver_idx]));
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 38, ry + 18, sub, kColTextDim, 0, 1);
        }

        // Right Pane: Launch Options
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 356, 106,
                       "LAUNCH SETTINGS (SAVED TO INI)", active_pane == 1 ? kColAccent : kColTextDim, 0, 1);
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 356, 118, 268, 212, kColPanel);
        draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 356, 118, 268, 212,
                          active_pane == 1 ? kColBorderHi : kColBorder);

        const char* opt_names[kNumOpts] = {
            "Orientation", "Display Mode", "Screen Zoom", "Aspect Ratio",
            "M2 Gadgets", "CRT Scanlines", "Autofire (A)", "Hitbox Overlay",
            "Audio Volume", "PGM BIOS", "Free Play DIP", "CPU Backend"
        };
        char opt_vals[kNumOpts][32];
        std::snprintf(opt_vals[0], 32, "%s", config_.tate_mode ? "TATE (270 CCW)" : "Landscape");
        if (config_.fullscreen) {
            std::snprintf(opt_vals[1], 32, "Fullscreen");
        } else {
            std::snprintf(opt_vals[1], 32, "Window %dx", config_.scale);
        }
        std::snprintf(opt_vals[2], 32, "%d%% (Aspect Lock)", config_.display_zoom_percent);
        std::snprintf(opt_vals[3], 32, "%s", config_.arcade_aspect ? "3:4 Arcade CRT" : "1:2 Raw Pixel");
        std::snprintf(opt_vals[4], 32, "%s", config_.side_gadgets ? "ON (Sidebars)" : "OFF");
        std::snprintf(opt_vals[5], 32, "%s", scanline_mode_name(config_.scanlines));
        std::snprintf(opt_vals[6], 32, "%s", autofire_rate_short(config_.autofire_rate));
        std::snprintf(opt_vals[7], 32, "%s", config_.hitbox_overlay ? "ON (Sprites)" : "OFF");
        if (config_.enable_audio) {
            std::snprintf(opt_vals[8], 32, "%d%% (44.1kHz)", config_.volume_percent);
        } else {
            std::snprintf(opt_vals[8], 32, "Muted");
        }
        std::snprintf(opt_vals[9], 32, "%s", config_.bios == PgmBiosVersion::V2 ? "PGM BIOS V2" : "PGM BIOS V1");
        std::snprintf(opt_vals[10], 32, "%s", config_.freeplay ? "ON (Free)" : "OFF (Coins)");
        std::snprintf(opt_vals[11], 32, "%s", config_.prefer_native ? "Native Recomp" : "Musashi Ref");

        for (int oi = 0; oi < kNumOpts; ++oi) {
            const int oy = 120 + oi * 17;
            const bool sel = (active_pane == 1 && oi == sel_opt_idx);
            if (sel) {
                fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 360, oy, 260, 16, kColRowSel);
                draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 360, oy, 260, 16, kColAccent);
            }
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 366, oy + 4, opt_names[oi],
                           sel ? kColTitle : kColTextDim, 0, 1);
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 468, oy + 4, opt_vals[oi],
                           sel ? kColReadyNat : kColText, 0, 1);
        }

        // Bottom Details Card
        const auto& cur = get_entry(sel_ver_idx, sel_reg_idx);
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 16, 340, 608, 44, kColPanel);
        draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 16, 340, 608, 44, kColBorder);

        char det1[128], det2[128];
        std::snprintf(det1, sizeof(det1), "SELECTED: %s", cur.spec.title);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 24, 348, det1, kColTitle, 0, 1);
        if (!status_banner.empty()) {
            std::snprintf(det2, sizeof(det2), "%s", status_banner.c_str());
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 24, 364, det2, status_color, 0, 1);
        } else {
            std::snprintf(det2, sizeof(det2), "STATUS: %s  |  DIR: %s",
                          cur.detail.c_str(), rom_dir_.string().c_str());
            const uint32_t dcol = (cur.status == SetAvailability::ReadyNative) ? kColReadyNat
                                : (cur.status == SetAvailability::ReadyShell)  ? kColReadyShell
                                                                               : kColError;
            draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 24, 364, det2, dcol, 0, 1);
        }

        // Launch Button & Hints (left hint column strictly <= x=344 so zero overlap with button at x=356)
        const bool can_launch = (cur.status != SetAvailability::MissingRom);
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 356, 392, 268, 36,
                       can_launch ? kColBtnLaunchHi : kColPanelAlt);
        draw_rect_outline(canvas.data(), kCanvasW, kCanvasH, 356, 392, 268, 36,
                          can_launch ? kColReadyNat : kColBorder);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 378, 404,
                       can_launch ? "LAUNCH GAME (ENTER / A / START)" : "SELECT A READY SET TO LAUNCH",
                       can_launch ? 0xFFFFFFFFu : kColMissing, 0, 1);

        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 396,
                       "UP/DN: Select  TAB/X: Pane  Q/E or LB/RB: Version", kColTextDim, 0, 1);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 412,
                       "LEFT/RIGHT: Option  F5: Rescan  ESC/B: Quit", kColTextDim, 0, 1);

        // Footer bar
        fill_rect_argb(canvas.data(), kCanvasW, kCanvasH, 0, 438, kCanvasW, 22, kColPanel);
        draw_text_argb(canvas.data(), kCanvasW, kCanvasH, 16, 445,
                       "IN-GAME: ESC/P Pause & Save Menu  Alt+Enter Fullscreen  F1/L3 Save  F9/R3 Load  H Hitbox",
                       kColTextDim, 0, 1);

        SDL_UpdateTexture(tex, nullptr, canvas.data(), kCanvasW * static_cast<int>(sizeof(uint32_t)));
        SDL_SetRenderDrawColor(renderer, 11, 15, 24, 255);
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
        scfg.scanlines = config_.scanlines;
        scfg.autofire_rate = config_.autofire_rate;
        scfg.hitbox_overlay = config_.hitbox_overlay;
        scfg.enable_audio = config_.enable_audio;
        scfg.volume_percent = config_.volume_percent;
        scfg.show_hud = config_.show_hud;
        scfg.freeplay = config_.freeplay;
        scfg.dip_music_on = config_.dip_music_on;
        scfg.dip_voice_on = config_.dip_voice_on;
        scfg.rom_dir = rom_dir_;
        scfg.nvram_path = rom_dir_ / (loaded.set_name + ".nv");
        scfg.states_dir = rom_dir_ / "states";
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
        app.run();
        // Reload config in case display zoom / fullscreen / DIPs were changed in-game
        load_launcher_config(config_path_, config_);
        // When user exits in-game, loop returns cleanly to Launcher UI!
    }
}

} // namespace ddp2
