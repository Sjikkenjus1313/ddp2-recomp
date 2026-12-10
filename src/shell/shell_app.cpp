#include "ddp2/shell_app.h"
#include "ddp2/igs023_gfx.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace ddp2 {

namespace {

struct AudioRing {
    std::mutex mtx;
    std::vector<int16_t> fifo;
    size_t read_pos = 0;
    bool muted = false;

    void push(const int16_t* samples, size_t count) {
        std::lock_guard<std::mutex> lock(mtx);
        // Cap buffered latency to ~120ms (44100 * 2 * 0.12 ~= 10584 shorts)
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
        if (!muted && n > 0) {
            std::memcpy(dst, fifo.data() + read_pos, n * sizeof(int16_t));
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
    // Output is H wide (224) x W tall (448): dst(ox, oy) = src(W - 1 - oy, ox)
    for (int oy = 0; oy < W; ++oy) {
        const int sx = W - 1 - oy;
        uint32_t* row = dst_224x448 + static_cast<size_t>(oy) * H;
        for (int ox = 0; ox < H; ++ox) {
            row[ox] = src_448x224[static_cast<size_t>(ox) * W + sx];
        }
    }
}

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

    void merge_into(hw::PgmInputState& in) const {
        constexpr int16_t kDeadzone = 8000;
        if (controller) {
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -kDeadzone) in.p1_up    = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  kDeadzone) in.p1_down  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -kDeadzone) in.p1_left  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  kDeadzone) in.p1_right = true;

            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A) ||
                SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_X))             in.p1_b1 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_B) ||
                SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_Y))             in.p1_b2 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) in.p1_b3 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER))  in.p1_b4 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_START))         in.p1_start = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_BACK))          in.coin1    = true;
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
            const int nb = SDL_JoystickNumButtons(joystick);
            if (nb > 0 && SDL_JoystickGetButton(joystick, 0)) in.p1_b1 = true;
            if (nb > 1 && SDL_JoystickGetButton(joystick, 1)) in.p1_b2 = true;
            if (nb > 2 && SDL_JoystickGetButton(joystick, 2)) in.p1_b3 = true;
            if (nb > 3 && SDL_JoystickGetButton(joystick, 3)) in.p1_b4 = true;
            if (nb > 6 && SDL_JoystickGetButton(joystick, 6)) in.coin1 = true;
            if (nb > 7 && SDL_JoystickGetButton(joystick, 7)) in.p1_start = true;
            if (nb > 8 && SDL_JoystickGetButton(joystick, 8)) in.coin1 = true;
            if (nb > 9 && SDL_JoystickGetButton(joystick, 9)) in.p1_start = true;
        }
    }
};

void update_inputs_from_keyboard(hw::PgmInputState& in, const uint8_t* keys) {
    in.p1_up    = keys[SDL_SCANCODE_UP]    || keys[SDL_SCANCODE_W];
    in.p1_down  = keys[SDL_SCANCODE_DOWN]  || keys[SDL_SCANCODE_S];
    in.p1_left  = keys[SDL_SCANCODE_LEFT]  || keys[SDL_SCANCODE_A];
    in.p1_right = keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D];

    in.p1_b1    = keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_SPACE];
    in.p1_b2    = keys[SDL_SCANCODE_X] || keys[SDL_SCANCODE_K];
    in.p1_b3    = keys[SDL_SCANCODE_C] || keys[SDL_SCANCODE_L];
    in.p1_b4    = keys[SDL_SCANCODE_V];

    in.p1_start = keys[SDL_SCANCODE_1] || keys[SDL_SCANCODE_RETURN];
    in.p2_start = keys[SDL_SCANCODE_2];
    in.coin1    = keys[SDL_SCANCODE_5] || keys[SDL_SCANCODE_TAB];
    in.coin2    = keys[SDL_SCANCODE_6];

    in.test_btn    = keys[SDL_SCANCODE_F2];
    in.service_btn = keys[SDL_SCANCODE_9];
}

} // namespace

ShellApp::ShellApp(const LoadedRomSet& roms, const ShellConfig& config)
    : roms_(roms),
      config_(config),
      tate_mode_(config.tate_mode),
      show_hud_(config.show_hud),
      muted_(!config.enable_audio),
      scale_(std::clamp(config.scale, 1, 4)) {
    machine_.init(roms_);
    if (config_.recomp_module) {
        machine_.set_recomp_module(config_.recomp_module);
    }
    machine_.inputs().dip_freeplay = config.freeplay;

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

ShellApp::~ShellApp() {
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
                            + (is_native ? "Native Recompiled (M3) [" : "Native PGM Shell (M2) [")
                            + roms_.set_name + "]";
    SDL_Window* window = SDL_CreateWindow(
        title.c_str(),
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        win_w, win_h,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        pad.close();
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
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

    // Two streaming textures: 448x224 landscape and 224x448 TATE
    SDL_Texture* tex_land = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kWidth, hw::Igs023Video::kHeight
    );
    SDL_Texture* tex_tate = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
        hw::Igs023Video::kHeight, hw::Igs023Video::kWidth
    );

    // Optional SDL2 Audio device
    AudioRing audio_ring;
    audio_ring.muted = muted_;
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

    std::vector<uint32_t> display_buf(static_cast<size_t>(hw::Igs023Video::kWidth) * hw::Igs023Video::kHeight);
    constexpr int kAudioSamplesPerFrame = static_cast<int>(hw::PgmSoundSystem::kOutputRateHz / hw::PgmMachine::kFrameRateHz + 0.5);
    std::vector<int16_t> frame_audio(static_cast<size_t>(kAudioSamplesPerFrame) * 2);

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
    const double target_frame_sec = 1.0 / hw::PgmMachine::kFrameRateHz;
    uint64_t next_frame_tick = SDL_GetPerformanceCounter();
    uint64_t fps_timer = next_frame_tick;
    int fps_frames = 0;
    double measured_fps = 0.0;
    int shot_num = 1;

    bool running = true;
    bool step_one_frame = false;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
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
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        running = false;
                        break;
                    case SDLK_F3:
                        machine_.reset();
                        break;
                    case SDLK_F4:
                        tate_mode_ = !tate_mode_;
                        compute_window_dims(win_w, win_h);
                        SDL_SetWindowSize(window, win_w, win_h);
                        break;
                    case SDLK_F5:
                        paused_ = !paused_;
                        break;
                    case SDLK_F6:
                        muted_ = !muted_;
                        audio_ring.muted = muted_;
                        break;
                    case SDLK_F7:
                        if (paused_) step_one_frame = true;
                        break;
                    case SDLK_F8:
                        show_hud_ = !show_hud_;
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
                            std::printf("[Shell] Saved screenshot: %s\n", fname);
                            std::fflush(stdout);
                        }
                        break;
                    }
                    default:
                        break;
                }
            }
        }

        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        update_inputs_from_keyboard(machine_.inputs(), keys);
        pad.merge_into(machine_.inputs());

        if (!paused_ || step_one_frame) {
            step_one_frame = false;
            machine_.run_frame();
            if (audio_dev != 0) {
                machine_.sound().mix_audio(frame_audio.data(), kAudioSamplesPerFrame);
                audio_ring.push(frame_audio.data(), frame_audio.size());
            }
            fps_frames++;
        }

        // Prepare display texture (TATE 224x448 or Landscape 448x224)
        const int dw = tate_mode_ ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
        const int dh = tate_mode_ ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
        if (tate_mode_) {
            rotate_270_ccw(machine_.video().framebuffer_argb(), display_buf.data());
        } else {
            std::memcpy(display_buf.data(), machine_.video().framebuffer_argb(),
                        display_buf.size() * sizeof(uint32_t));
        }

        // Optional compact telemetry overlay bar (toggle with F8)
        if (show_hud_) {
            fill_rect_argb(display_buf.data(), dw, dh, 0, 0, dw, 22, 0xE010141Eu);
            char line1[128], line2[128];
            if (is_native) {
                std::snprintf(line1, sizeof(line1), "FPS:%4.1f NAT:%5.1f%% %s",
                              measured_fps,
                              machine_.native_ratio_percent(),
                              machine_.reached_cart_code() ? "CART" : "BIOS");
            } else {
                std::snprintf(line1, sizeof(line1), "FPS:%4.1f F:%llu %s",
                              measured_fps,
                              static_cast<unsigned long long>(machine_.frame_count()),
                              machine_.reached_cart_code() ? "CART" : "BIOS");
            }
            std::snprintf(line2, sizeof(line2), "68K:%06X A:%08X%c S:%d",
                          machine_.m68k_pc() & 0xFFFFFFu,
                          machine_.prot().arm_pc(),
                          machine_.prot().arm_thumb() ? 'T' : 'A',
                          machine_.video().last_sprite_count());
            draw_text_argb(display_buf.data(), dw, dh, 4, 2, line1,
                           machine_.reached_cart_code() ? 0xFF4CD964u : 0xFFF5A623u, 0, 1);
            draw_text_argb(display_buf.data(), dw, dh, 4, 12, line2, 0xFF4FC3F7u, 0, 1);
        }

        SDL_Texture* active_tex = tate_mode_ ? tex_tate : tex_land;
        SDL_UpdateTexture(active_tex, nullptr, display_buf.data(), dw * static_cast<int>(sizeof(uint32_t)));

        // Aspect-preserving letterbox/pillarbox destination rect
        int cur_w = 0, cur_h = 0;
        SDL_GetRendererOutputSize(renderer, &cur_w, &cur_h);
        const double src_aspect = static_cast<double>(dw) / static_cast<double>(dh);
        const double dst_aspect = static_cast<double>(cur_w) / static_cast<double>(std::max(1, cur_h));
        SDL_Rect dst_rect{};
        if (dst_aspect > src_aspect) {
            dst_rect.h = cur_h;
            dst_rect.w = static_cast<int>(cur_h * src_aspect + 0.5);
            dst_rect.x = (cur_w - dst_rect.w) / 2;
            dst_rect.y = 0;
        } else {
            dst_rect.w = cur_w;
            dst_rect.h = static_cast<int>(cur_w / src_aspect + 0.5);
            dst_rect.x = 0;
            dst_rect.y = (cur_h - dst_rect.h) / 2;
        }

        SDL_SetRenderDrawColor(renderer, 8, 10, 14, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, active_tex, nullptr, &dst_rect);
        SDL_RenderPresent(renderer);

        // Accurate 59.1856 Hz frame pacing
        next_frame_tick += static_cast<uint64_t>(target_frame_sec * static_cast<double>(perf_freq));
        const uint64_t now = SDL_GetPerformanceCounter();
        if (now < next_frame_tick) {
            const double remain_ms = static_cast<double>(next_frame_tick - now) * 1000.0 / static_cast<double>(perf_freq);
            if (remain_ms > 1.5) {
                SDL_Delay(static_cast<uint32_t>(remain_ms - 1.0));
            }
        } else if (now - next_frame_tick > perf_freq / 4) {
            // Resync if window was dragged/paused
            next_frame_tick = now;
        }

        const double fps_elapsed = static_cast<double>(now - fps_timer) / static_cast<double>(perf_freq);
        if (fps_elapsed >= 0.5) {
            measured_fps = static_cast<double>(fps_frames) / fps_elapsed;
            fps_frames = 0;
            fps_timer = now;
        }
    }

    if (audio_dev != 0) {
        SDL_CloseAudioDevice(audio_dev);
    }
    pad.close();
    SDL_DestroyTexture(tex_tate);
    SDL_DestroyTexture(tex_land);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

} // namespace ddp2
