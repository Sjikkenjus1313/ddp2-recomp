#include "ddp2/shell_app.h"
#include "ddp2/igs023_gfx.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace ddp2 {

namespace {

struct AudioRing {
    std::mutex mtx;
    std::vector<int16_t> fifo;
    size_t read_pos = 0;
    bool muted = false;
    int volume_percent = 100;

    void clear() {
        std::lock_guard<std::mutex> lock(mtx);
        fifo.clear();
        read_pos = 0;
    }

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

void draw_outline_argb(uint32_t* buf, int w, int h, int x, int y, int rw, int rh, uint32_t col) {
    if (rw <= 0 || rh <= 0) return;
    fill_rect_argb(buf, w, h, x, y, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y + rh - 1, rw, 1, col);
    fill_rect_argb(buf, w, h, x, y, 1, rh, col);
    fill_rect_argb(buf, w, h, x + rw - 1, y, 1, rh, col);
}

void draw_hitbox_overlay(uint32_t* buf, int dw, int dh, bool tate,
                         const std::vector<hw::Igs023Video::SpriteBox>& boxes) {
    for (const auto& b : boxes) {
        if (b.w <= 0 || b.h <= 0) continue;
        // Skip full-screen backdrop/effect quads to keep bullets & ships legible
        if (b.w > 160 && b.h > 160) continue;

        int dx = 0, dy = 0, rw = 0, rh = 0;
        if (tate) {
            // dst(ox, oy) = src(447 - oy, ox) -> ox = y, oy = 448 - (x + w)
            dx = b.y;
            dy = hw::Igs023Video::kWidth - (b.x + b.w);
            rw = b.h;
            rh = b.w;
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
            // Small projectiles / bullets / gems: vivid magenta-red box + yellow core dot
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFFFF3864u);
            fill_rect_argb(buf, dw, dh, cx - 1, cy - 1, 3, 3, 0xFFFFF040u);
        } else if (rw <= 72 && rh <= 72) {
            // Ships / mid-size enemies: bright green box + center core crosshair
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFF3DDB6Eu);
            fill_rect_argb(buf, dw, dh, cx - 3, cy, 7, 1, 0xFFFFE040u);
            fill_rect_argb(buf, dw, dh, cx, cy - 3, 1, 7, 0xFFFFE040u);
        } else {
            // Large boss parts / UI panels: subtle cyan frame
            draw_outline_argb(buf, dw, dh, dx, dy, rw, rh, 0xFF4FC3F7u);
        }
    }
}

void draw_input_display(uint32_t* buf, int dw, int dh,
                        const hw::PgmInputState& in, bool rapid_active) {
    const int bx = 4;
    const int by = dh - 24;
    if (by < 26) return;

    // Compact 88x20 translucent pill at bottom-left
    fill_rect_argb(buf, dw, dh, bx, by, 88, 20, 0xD00D121Cu);
    draw_outline_argb(buf, dw, dh, bx, by, 88, 20, 0xFF2B3B58u);

    // 8-way directional cross (3x3 mini blocks at bx+4, by+3)
    const uint32_t col_off = 0xFF2A3448u;
    const uint32_t col_dir = 0xFFFFB300u;
    const int sx = bx + 5;
    const int sy = by + 3;
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 0, 4, 4, in.p1_up    ? col_dir : col_off);
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 10, 4, 4, in.p1_down ? col_dir : col_off);
    fill_rect_argb(buf, dw, dh, sx + 0, sy + 5, 4, 4, in.p1_left  ? col_dir : col_off);
    fill_rect_argb(buf, dw, dh, sx + 10, sy + 5, 4, 4, in.p1_right ? col_dir : col_off);
    fill_rect_argb(buf, dw, dh, sx + 5, sy + 5, 4, 4, 0xFF475569u);

    // Arcade buttons [A] [B] [C] + [R] rapid indicator
    auto draw_btn = [&](int x, const char* lbl, bool active, uint32_t on_col) {
        fill_rect_argb(buf, dw, dh, x, by + 4, 13, 12, active ? on_col : 0xFF1E293Bu);
        draw_outline_argb(buf, dw, dh, x, by + 4, 13, 12, active ? 0xFFFFFFFFu : 0xFF3B4A66u);
        draw_text_argb(buf, dw, dh, x + 4, by + 6, lbl, active ? 0xFF0A0D14u : 0xFF7D8DA8u, 0, 1);
    };
    draw_btn(bx + 24, "A", in.p1_b1, 0xFFFF5A5Fu);
    draw_btn(bx + 40, "B", in.p1_b2, 0xFF3DDB6Eu);
    draw_btn(bx + 56, "C", in.p1_b3, 0xFF4FC3F7u);
    draw_btn(bx + 72, "R", rapid_active, 0xFFFFD54Fu);
}

void draw_scanlines_overlay(SDL_Renderer* renderer, const SDL_Rect& dst_rect,
                            bool tate, ScanlineMode mode) {
    if (mode == ScanlineMode::Off || dst_rect.w <= 0 || dst_rect.h <= 0) return;
    const uint8_t alpha = (mode == ScanlineMode::Arcade) ? 128u : 64u;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);

    // Hardware PGM CRT has 224 physical scanlines (horizontal in landscape, vertical in TATE)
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

    void merge_into(hw::PgmInputState& in, bool& rapid_fire_held) const {
        constexpr int16_t kDeadzone = 8000;
        if (controller) {
            const int16_t lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int16_t ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
            const int16_t rt = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -kDeadzone) in.p1_up    = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  kDeadzone) in.p1_down  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -kDeadzone) in.p1_left  = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  kDeadzone) in.p1_right = true;

            // A = Manual Shot / Hold for Laser; X or RT = Rapid-Fire Shot A (acts as Shot when AF=OFF)
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A))             in.p1_b1 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_X) || rt > 10000) rapid_fire_held = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_B))             in.p1_b2 = true;
            if (SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_Y) ||
                SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) in.p1_b3 = true;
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
            if (nb > 3 && SDL_JoystickGetButton(joystick, 3)) rapid_fire_held = true;
            if (nb > 6 && SDL_JoystickGetButton(joystick, 6)) in.coin1 = true;
            if (nb > 7 && SDL_JoystickGetButton(joystick, 7)) in.p1_start = true;
            if (nb > 8 && SDL_JoystickGetButton(joystick, 8)) in.coin1 = true;
            if (nb > 9 && SDL_JoystickGetButton(joystick, 9)) in.p1_start = true;
        }
    }
};

void update_inputs_from_keyboard(hw::PgmInputState& in, bool& rapid_fire_held, const uint8_t* keys) {
    in.p1_up    = keys[SDL_SCANCODE_UP]    || keys[SDL_SCANCODE_W];
    in.p1_down  = keys[SDL_SCANCODE_DOWN]  || keys[SDL_SCANCODE_S];
    in.p1_left  = keys[SDL_SCANCODE_LEFT]  || keys[SDL_SCANCODE_A];
    in.p1_right = keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D];

    in.p1_b1    = keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_SPACE];
    in.p1_b2    = keys[SDL_SCANCODE_X] || keys[SDL_SCANCODE_K];
    in.p1_b3    = keys[SDL_SCANCODE_C] || keys[SDL_SCANCODE_L];
    in.p1_b4    = keys[SDL_SCANCODE_N];
    rapid_fire_held = keys[SDL_SCANCODE_V] || keys[SDL_SCANCODE_LSHIFT];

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
      integer_scaling_(config.integer_scaling),
      scanlines_(config.scanlines),
      autofire_rate_(config.autofire_rate),
      hitbox_overlay_(config.hitbox_overlay),
      show_hud_(config.show_hud),
      muted_(!config.enable_audio),
      volume_percent_(std::clamp(config.volume_percent, 0, 100)),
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
                            + (is_native ? "Native Recompiled [" : "PGM Shell [")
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

    std::vector<uint32_t> display_buf(static_cast<size_t>(hw::Igs023Video::kWidth) * hw::Igs023Video::kHeight);
    constexpr int kAudioSamplesPerFrame = static_cast<int>(hw::PgmSoundSystem::kOutputRateHz / hw::PgmMachine::kFrameRateHz + 0.5);
    std::vector<int16_t> frame_audio(static_cast<size_t>(kAudioSamplesPerFrame) * 2);

    const uint64_t perf_freq = SDL_GetPerformanceFrequency();
    const double base_frame_sec = 1.0 / hw::PgmMachine::kFrameRateHz;
    uint64_t next_frame_tick = SDL_GetPerformanceCounter();
    uint64_t fps_timer = next_frame_tick;
    int fps_frames = 0;
    double measured_fps = 0.0;
    int shot_num = 1;

    AutofireGenerator autofire_gen;
    std::string toast_msg;
    uint32_t toast_color = 0xFFFFD54Fu;
    uint32_t toast_until_ms = 0;

    auto show_toast = [&](const std::string& msg, uint32_t col = 0xFFFFD54Fu) {
        toast_msg = msg;
        toast_color = col;
        toast_until_ms = SDL_GetTicks() + 1800u;
    };

    auto do_save_state = [&]() {
        const auto p = slot_path(state_slot_);
        std::error_code ec;
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        if (machine_.save_state_file(p)) {
            show_toast("SAVED STATE SLOT " + std::to_string(state_slot_), 0xFF3DDB6Eu);
            std::printf("[State] Saved slot %d -> %s\n", state_slot_, p.string().c_str());
            std::fflush(stdout);
        } else {
            show_toast("SAVE FAILED (SLOT " + std::to_string(state_slot_) + ")", 0xFFFF5A5Fu);
        }
    };

    auto do_load_state = [&]() {
        const auto p = slot_path(state_slot_);
        if (machine_.load_state_file(p)) {
            audio_ring.clear();
            autofire_gen.reset();
            next_frame_tick = SDL_GetPerformanceCounter();
            show_toast("LOADED STATE SLOT " + std::to_string(state_slot_), 0xFF4FC3F7u);
            std::printf("[State] Loaded slot %d <- %s\n", state_slot_, p.string().c_str());
            std::fflush(stdout);
        } else {
            show_toast("NO STATE IN SLOT " + std::to_string(state_slot_), 0xFFFF5A5Fu);
        }
    };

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
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSTICK) {
                    do_save_state();
                } else if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
                    do_load_state();
                }
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                const bool alt_held = (ev.key.keysym.mod & KMOD_ALT) != 0;
                if (alt_held && (ev.key.keysym.sym == SDLK_RETURN || ev.key.keysym.sym == SDLK_KP_ENTER)) {
                    fullscreen_ = !fullscreen_;
                    SDL_SetWindowFullscreen(window, fullscreen_ ? static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u);
                    show_toast(fullscreen_ ? "FULLSCREEN: ON" : "FULLSCREEN: WINDOWED");
                    continue;
                }
                switch (ev.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        running = false;
                        break;
                    case SDLK_F1:
                        do_save_state();
                        break;
                    case SDLK_F9:
                        do_load_state();
                        break;
                    case SDLK_LEFTBRACKET:
                        state_slot_ = (state_slot_ + 9) % 10;
                        show_toast("STATE SLOT: " + std::to_string(state_slot_));
                        break;
                    case SDLK_RIGHTBRACKET:
                        state_slot_ = (state_slot_ + 1) % 10;
                        show_toast("STATE SLOT: " + std::to_string(state_slot_));
                        break;
                    case SDLK_F3:
                        machine_.reset();
                        audio_ring.clear();
                        autofire_gen.reset();
                        show_toast("MACHINE RESET", 0xFFFFB300u);
                        break;
                    case SDLK_F4:
                        tate_mode_ = !tate_mode_;
                        if (!fullscreen_) {
                            compute_window_dims(win_w, win_h);
                            SDL_SetWindowSize(window, win_w, win_h);
                        }
                        show_toast(tate_mode_ ? "DISPLAY: TATE (270 CCW)" : "DISPLAY: LANDSCAPE");
                        break;
                    case SDLK_F5:
                        paused_ = !paused_;
                        if (paused_) audio_ring.clear();
                        show_toast(paused_ ? "PAUSED (F7: STEP)" : "RESUMED");
                        break;
                    case SDLK_F6:
                        muted_ = !muted_;
                        audio_ring.muted = muted_;
                        show_toast(muted_ ? "AUDIO: MUTED" : ("AUDIO: " + std::to_string(volume_percent_) + "%"));
                        break;
                    case SDLK_F7:
                        if (paused_) {
                            step_one_frame = true;
                        }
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
                                   hitbox_overlay_ ? 0xFF3DDB6Eu : 0xFFFFD54Fu);
                        break;
                    case SDLK_g:
                        scanlines_ = static_cast<ScanlineMode>((static_cast<uint8_t>(scanlines_) + 1u) % 3u);
                        show_toast(std::string("SCANLINES: ") + scanline_mode_name(scanlines_));
                        break;
                    case SDLK_i:
                        integer_scaling_ = !integer_scaling_;
                        show_toast(integer_scaling_ ? "INTEGER SCALING: ON" : "INTEGER SCALING: FIT");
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
                        const int sw = tate_mode_ ? hw::Igs023Video::kHeight : hw::Igs023Video::kWidth;
                        const int sh = tate_mode_ ? hw::Igs023Video::kWidth  : hw::Igs023Video::kHeight;
                        SDL_Surface* surf = SDL_CreateRGBSurfaceFrom(
                            display_buf.data(), sw, sh, 32, sw * 4,
                            0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u
                        );
                        if (surf) {
                            SDL_SaveBMP(surf, fname);
                            SDL_FreeSurface(surf);
                            show_toast(std::string("SHOT: ") + fname, 0xFF3DDB6Eu);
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
        bool rapid_fire_held = false;
        update_inputs_from_keyboard(machine_.inputs(), rapid_fire_held, keys);
        pad.merge_into(machine_.inputs(), rapid_fire_held);

        if (!paused_ || step_one_frame) {
            const bool stepped = step_one_frame;
            step_one_frame = false;
            if (autofire_gen.tick(rapid_fire_held, autofire_rate_)) {
                machine_.inputs().p1_b1 = true;
            }
            machine_.run_frame();
            if (audio_dev != 0) {
                machine_.sound().mix_audio(frame_audio.data(), kAudioSamplesPerFrame);
                // Keep audio crisp during normal speed; avoid choppy stretch during slow-mo/step
                if (!stepped && practice_speed_ == PracticeSpeed::Full) {
                    audio_ring.push(frame_audio.data(), frame_audio.size());
                }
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

        // Live Hitbox / Sprite Bounding Box Overlay (toggle H)
        if (hitbox_overlay_) {
            draw_hitbox_overlay(display_buf.data(), dw, dh, tate_mode_,
                                machine_.video().active_sprite_boxes());
        }

        // Optional compact telemetry bar + live Shmup Input Display (toggle F8)
        if (show_hud_) {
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
            if (tate_mode_) {
                std::snprintf(line2, sizeof(line2), "S%d AF:%-4s V:%3s %s",
                              state_slot_,
                              autofire_rate_short(autofire_rate_),
                              muted_ ? "MUT" : std::to_string(volume_percent_).c_str(),
                              hitbox_overlay_ ? "HB" : "");
            } else {
                std::snprintf(line2, sizeof(line2), "SLOT:%d AF:%-4s VOL:%3s%% SPR:%3d VOX:%2d %s",
                              state_slot_,
                              autofire_rate_short(autofire_rate_),
                              muted_ ? "MUT" : std::to_string(volume_percent_).c_str(),
                              machine_.video().last_sprite_count(),
                              machine_.sound().active_voices(),
                              hitbox_overlay_ ? "[HITBOX]" : "");
            }
            draw_text_argb(display_buf.data(), dw, dh, 4, 2, line1,
                           paused_ ? 0xFFF5A623u : (machine_.reached_cart_code() ? 0xFF4CD964u : 0xFFF5A623u), 0, 1);
            draw_text_argb(display_buf.data(), dw, dh, 4, 12, line2, 0xFF4FC3F7u, 0, 1);

            draw_input_display(display_buf.data(), dw, dh, machine_.inputs(), rapid_fire_held);
        }

        // Timed Toast Notification Banner (savestate, autofire, slow-mo, scanlines, volume)
        if (!toast_msg.empty() && SDL_GetTicks() < toast_until_ms) {
            const int tw = std::min(dw - 8, static_cast<int>(toast_msg.size()) * 6 + 12);
            const int tx = (dw - tw) / 2;
            const int ty = show_hud_ ? 26 : 6;
            fill_rect_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, 0xE8101828u);
            draw_outline_argb(display_buf.data(), dw, dh, tx, ty, tw, 15, toast_color);
            draw_text_argb(display_buf.data(), dw, dh, tx + 6, ty + 4, toast_msg.c_str(), toast_color, 0, 1);
        }

        SDL_Texture* active_tex = tate_mode_ ? tex_tate : tex_land;
        SDL_UpdateTexture(active_tex, nullptr, display_buf.data(), dw * static_cast<int>(sizeof(uint32_t)));

        // Destination viewport: Exact Integer Scaling or Aspect-Preserving Fit
        int cur_w = 0, cur_h = 0;
        SDL_GetRendererOutputSize(renderer, &cur_w, &cur_h);
        SDL_Rect dst_rect{};
        if (integer_scaling_ && cur_w >= dw && cur_h >= dh) {
            const int mult = std::max(1, std::min(cur_w / dw, cur_h / dh));
            dst_rect.w = dw * mult;
            dst_rect.h = dh * mult;
            dst_rect.x = (cur_w - dst_rect.w) / 2;
            dst_rect.y = (cur_h - dst_rect.h) / 2;
        } else {
            const double src_aspect = static_cast<double>(dw) / static_cast<double>(dh);
            const double dst_aspect = static_cast<double>(cur_w) / static_cast<double>(std::max(1, cur_h));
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
        }

        SDL_SetRenderDrawColor(renderer, 8, 10, 14, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, active_tex, nullptr, &dst_rect);
        draw_scanlines_overlay(renderer, dst_rect, tate_mode_, scanlines_);
        SDL_RenderPresent(renderer);

        // Accurate 59.1856 Hz frame pacing (scaled by Practice Slow-Motion multiplier)
        const double speed_mul = (practice_speed_ == PracticeSpeed::Half)    ? 2.0
                               : (practice_speed_ == PracticeSpeed::Quarter) ? 4.0 : 1.0;
        next_frame_tick += static_cast<uint64_t>(base_frame_sec * speed_mul * static_cast<double>(perf_freq));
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
