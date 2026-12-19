#include "ddp2/crc32.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/launcher_app.h"
#include "ddp2/launcher_config.h"
#include "ddp2/recomp/m68k_state.h"
#include "ddp2/rom_loader.h"
#include "ddp2/rom_manifest.h"
#include "ddp2/shell_app.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

void print_usage(const char* prog) {
    std::cout
        << "DoDonPachi II: Bee Storm - Native Statically Recompiled PC Executable (Milestones 3-5)\n\n"
        << "Usage:\n"
        << "  " << prog << " [ROM_DIR] [options]\n\n"
        << "Options:\n"
        << "  --rom-dir <path>         Directory containing ddp2*.zip / pgm.zip\n"
        << "  --launcher               Open Multi-Version & 6-Region Launcher UI (default for interactive runs)\n"
        << "  --direct, --no-launcher  Skip launcher and boot directly into selected set\n"
        << "  --version <100|101|102>  Select DDP2 version (default: auto-detect or saved config)\n"
        << "  --region <reg>           world|japan|hk|korea|taiwan|china\n"
        << "  --bios <v1|v2>           Select PGM BIOS revision\n"
        << "  --landscape              Start in native 448x224 landscape (default: TATE 270 CCW)\n"
        << "  --fullscreen             Start directly in Fullscreen Desktop mode with M2 Side Gadgets\n"
        << "  --no-gadgets             Disable M2-style widescreen side-panel gadgets\n"
        << "  --scale <1..4>           Initial window scale (default: 2)\n"
        << "  --mute                   Start with audio muted\n"
        << "  --no-hud                 Hide compact HUD overlay (toggle anytime with F8)\n"
        << "  --no-freeplay            Disable Free Play DIP switch (use 5/Tab/Back for Coin)\n"
        << "  --miss-trace-out <file>  Record any unlifted fallback PCs for re-lifting to 100% native\n"
        << "  --headless-frames <N>    Run N frames natively headless and report native % + boot status\n"
        << "  --verify-parity <N>      Compare N frames natively vs Musashi reference oracle\n"
        << "  --diff-states <A> <B>    Compare 68000 Main RAM between two .ddp2state files (--inc/--dec/--val N)\n"
        << "  -h, --help               Show this help\n\n"
        << "Controls (Keyboard + GameController / Arcade Stick):\n"
        << "  Arrows/WASD/D-Pad/Stick : Move        Z/J/Space/A : Shot/Laser   V/LShift/X/RT : Rapid Shot\n"
        << "  X/K/B : Bomb (B)        C/L/Y/RB : Energy (C)   5/Tab/Back : Coin 1   1/Enter/Start : P1 Start\n"
        << "  Esc/P/F5 / Guide : Pause & Savestate Menu       Alt+Enter : Fullscreen    M : M2 Side Gadgets\n"
        << "  F1/L3 : Quick-Save      F9/R3 : Quick-Load      [ / ] : Slot 0-9          F10 : Slow-Mo\n"
        << "  F11 : Autofire Rate     H : Hitbox Overlay      G : CRT Scanlines         I : Integer Scaling\n"
        << "  - / = : Volume          F2 : Test   F3 : Reset  F4 : TATE/Landscape       F12 : Screenshot\n";
}

std::filesystem::path default_rom_dir(const char* argv0) {
    std::vector<std::filesystem::path> candidates;
    std::error_code ec;
    if (argv0 && argv0[0] != '\0') {
        const std::filesystem::path exe_dir = std::filesystem::weakly_canonical(argv0, ec).parent_path();
        if (!ec && !exe_dir.empty()) {
            candidates.push_back(exe_dir);
            candidates.push_back(exe_dir / "roms");
        }
    }
    candidates.emplace_back(".");
    candidates.emplace_back("./roms");

    for (const auto& p : candidates) {
        if (std::filesystem::exists(p / "ddp2.zip", ec) ||
            std::filesystem::exists(p / "pgm.zip", ec)) {
            return p;
        }
    }
    return candidates.empty() ? std::filesystem::path(".") : candidates.front();
}

} // namespace

int main(int argc, char** argv) {
    ddp2::LoadOptions load_opts;
    ddp2::ShellConfig shell_cfg;
    ddp2::LauncherConfig launcher_cfg;
    bool rom_dir_set = false;
    bool direct_launch = false;
    int headless_frames = 0;
    int verify_parity_frames = 0;

    std::filesystem::path diff_a, diff_b;
    std::string diff_mode = "all";
    uint32_t diff_val = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--diff-states" && i + 2 < argc) {
            diff_a = argv[++i];
            diff_b = argv[++i];
        } else if (arg == "--inc") {
            diff_mode = "inc";
        } else if (arg == "--dec") {
            diff_mode = "dec";
        } else if (arg == "--val" && i + 1 < argc) {
            diff_mode = "val";
            diff_val = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 0));
        } else if (arg == "--rom-dir" && i + 1 < argc) {
            load_opts.rom_dir = argv[++i];
            rom_dir_set = true;
        } else if (arg == "--launcher") {
            direct_launch = false;
        } else if (arg == "--direct" || arg == "--no-launcher") {
            direct_launch = true;
        } else if (arg == "--version" && i + 1 < argc) {
            auto v = ddp2::parse_version(argv[++i]);
            if (!v) { std::cerr << "Invalid --version\n"; return 2; }
            load_opts.requested_version = *v;
            launcher_cfg.version = *v;
        } else if (arg == "--region" && i + 1 < argc) {
            auto r = ddp2::parse_region(argv[++i]);
            if (!r) { std::cerr << "Invalid --region\n"; return 2; }
            load_opts.requested_region = *r;
            launcher_cfg.region = *r;
        } else if (arg == "--bios" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "v1" || b == "1") { load_opts.requested_bios = ddp2::PgmBiosVersion::V1; launcher_cfg.bios = ddp2::PgmBiosVersion::V1; }
            else if (b == "v2" || b == "2") { load_opts.requested_bios = ddp2::PgmBiosVersion::V2; launcher_cfg.bios = ddp2::PgmBiosVersion::V2; }
            else { std::cerr << "Invalid --bios\n"; return 2; }
        } else if (arg == "--tate") {
            shell_cfg.tate_mode = true;
            launcher_cfg.tate_mode = true;
        } else if (arg == "--landscape") {
            shell_cfg.tate_mode = false;
            launcher_cfg.tate_mode = false;
        } else if (arg == "--fullscreen") {
            shell_cfg.fullscreen = true;
            launcher_cfg.fullscreen = true;
        } else if (arg == "--no-gadgets") {
            shell_cfg.side_gadgets = false;
            launcher_cfg.side_gadgets = false;
        } else if (arg == "--scale" && i + 1 < argc) {
            shell_cfg.scale = std::atoi(argv[++i]);
            launcher_cfg.scale = shell_cfg.scale;
        } else if (arg == "--mute") {
            shell_cfg.enable_audio = false;
            launcher_cfg.enable_audio = false;
        } else if (arg == "--no-hud") {
            shell_cfg.show_hud = false;
            launcher_cfg.show_hud = false;
        } else if (arg == "--no-freeplay") {
            shell_cfg.freeplay = false;
            launcher_cfg.freeplay = false;
        } else if (arg == "--miss-trace-out" && i + 1 < argc) {
            shell_cfg.miss_trace_out_path = argv[++i];
        } else if (arg == "--headless-frames" && i + 1 < argc) {
            headless_frames = std::atoi(argv[++i]);
        } else if (arg == "--verify-parity" && i + 1 < argc) {
            verify_parity_frames = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg[0] != '-' && !rom_dir_set) {
            load_opts.rom_dir = arg;
            rom_dir_set = true;
        } else {
            std::cerr << "Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    if (!diff_a.empty() && !diff_b.empty()) {
        return ddp2::run_savestate_ram_diff(diff_a, diff_b, diff_mode, diff_val);
    }

    if (!rom_dir_set) {
        load_opts.rom_dir = default_rom_dir(argv[0]);
    }

    size_t mod_count = 0;
    const ddp2::recomp::RecompModuleDescriptor* const* mods = ddp2::recomp::get_compiled_recomp_modules(mod_count);

    // Interactive Multi-Version & 6-Region Launcher (default when running GUI without --direct)
    if (!direct_launch && headless_frames <= 0 && verify_parity_frames <= 0) {
        ddp2::LauncherApp launcher(load_opts.rom_dir, mods, mod_count, launcher_cfg);
        return launcher.run_session(shell_cfg.miss_trace_out_path, shell_cfg.trace_out_path);
    }

    const ddp2::LoadedRomSet loaded = ddp2::load_and_verify_roms(load_opts);
    std::cout << ddp2::format_verification_report(loaded) << std::flush;

    if (!loaded.all_required_ok) {
        std::cerr << "Error: Required ROMs are missing or failed CRC32 verification.\n";
        return 1;
    }

    const uint32_t vnum = ddp2::game_version_number(loaded.version);
    const ddp2::recomp::RecompModuleDescriptor* mod =
        ddp2::recomp::find_recomp_module(mods, mod_count, vnum, 0u);
    if (!mod) {
        mod = ddp2::recomp::get_compiled_recomp_module();
    }
    if (!mod || mod->entry_count == 0) {
        std::cerr << "Error: No compiled MC68000 recompiler module linked for ver. " << vnum << ".\n";
        return 1;
    }

    std::cout << "[Native Recomp] Loaded compiled module: set=" << mod->set_name
              << "  ver=" << mod->version_number
              << "  functions=" << mod->function_count
              << "  blocks=" << mod->entry_count
              << "  insns=" << mod->instruction_count << "\n";

    shell_cfg.recomp_module = mod;
    shell_cfg.rom_dir = load_opts.rom_dir;
    shell_cfg.nvram_path = load_opts.rom_dir / (loaded.set_name + ".nv");
    shell_cfg.states_dir = load_opts.rom_dir / "states";

    if (verify_parity_frames > 0) {
        std::cout << "[Parity Check] Running " << verify_parity_frames
                  << " frames: Musashi Reference vs Native Recompiled C++...\n";

        struct Checkpoint {
            int frame = 0;
            uint32_t fb_crc = 0;
            int sprites = 0;
            uint32_t arm_pc = 0;
            bool arm_thumb = false;
        };
        auto is_checkpoint = [&](int f) {
            return f == 1 || f == 30 || f == 60 || f == 120 || f == 180 || f == verify_parity_frames;
        };
        const size_t fb_bytes = static_cast<size_t>(ddp2::hw::Igs023Video::kWidth) *
                                ddp2::hw::Igs023Video::kHeight * 4u;

        // Pass 1: Reference Musashi
        std::vector<Checkpoint> ref_pts;
        {
            ddp2::hw::PgmMachine ref_mach;
            ref_mach.init(loaded);
            ref_mach.inputs().dip_freeplay = shell_cfg.freeplay;
            for (int f = 1; f <= verify_parity_frames; ++f) {
                ref_mach.run_frame();
                if (is_checkpoint(f)) {
                    ref_pts.push_back({
                        f,
                        ddp2::crc32_compute(reinterpret_cast<const uint8_t*>(ref_mach.video().framebuffer_argb()), fb_bytes),
                        ref_mach.video().last_sprite_count(),
                        ref_mach.prot().arm_pc(),
                        ref_mach.prot().arm_thumb()
                    });
                }
            }
        }

        // Pass 2: Statically Recompiled Native C++
        ddp2::hw::PgmMachine native_mach;
        native_mach.init(loaded);
        native_mach.set_recomp_module(mod);
        native_mach.inputs().dip_freeplay = shell_cfg.freeplay;
        if (!shell_cfg.miss_trace_out_path.empty()) {
            native_mach.recomp_cpu().set_record_misses(true);
        }

        size_t cp_idx = 0;
        for (int f = 1; f <= verify_parity_frames; ++f) {
            native_mach.run_frame();
            if (is_checkpoint(f) && cp_idx < ref_pts.size()) {
                const auto& ref = ref_pts[cp_idx++];
                const uint32_t nat_crc = ddp2::crc32_compute(
                    reinterpret_cast<const uint8_t*>(native_mach.video().framebuffer_argb()), fb_bytes);
                std::printf("  Frame %4d | NAT: %6.2f%% (fb=%08X spr=%3d arm=%08X%c) | REF: (fb=%08X spr=%3d arm=%08X%c) | %s\n",
                            f,
                            native_mach.native_ratio_percent(),
                            nat_crc, native_mach.video().last_sprite_count(),
                            native_mach.prot().arm_pc(), native_mach.prot().arm_thumb() ? 'T' : 'A',
                            ref.fb_crc, ref.sprites,
                            ref.arm_pc, ref.arm_thumb ? 'T' : 'A',
                            (nat_crc == ref.fb_crc) ? "EXACT FB MATCH" : "RUNNING");
                std::fflush(stdout);
            }
        }
        std::printf("[Parity Check] Summary: Native=%.3f%% (native=%llu, fallback=%llu, unique_misses=%zu)\n",
                    native_mach.native_ratio_percent(),
                    static_cast<unsigned long long>(native_mach.recomp_cpu().state().native_insns),
                    static_cast<unsigned long long>(native_mach.recomp_cpu().state().fallback_insns),
                    native_mach.recomp_cpu().missed_pc_count());
        if (!shell_cfg.miss_trace_out_path.empty()) {
            native_mach.recomp_cpu().write_miss_trace(shell_cfg.miss_trace_out_path);
        }
        return native_mach.reached_cart_code() ? 0 : 1;
    }

    if (headless_frames > 0) {
        std::cout << "[Native Headless] Running " << headless_frames << " frames...\n";
        ddp2::hw::PgmMachine mach;
        mach.init(loaded);
        mach.set_recomp_module(mod);
        mach.inputs().dip_freeplay = shell_cfg.freeplay;
        if (!shell_cfg.miss_trace_out_path.empty()) {
            mach.recomp_cpu().set_record_misses(true);
        }

        for (int f = 1; f <= headless_frames; ++f) {
            mach.run_frame();
            if (f == 1 || f == 30 || f == 60 || f == 120 || f == 180 || f == headless_frames) {
                std::printf("  Frame %4d | NAT:%6.2f%% | 68K PC=0x%06X (%s) | ARM=0x%08X(%c) FIQ=%llu | Z80 %s PC=0x%04X | SPR=%d\n",
                            f,
                            mach.native_ratio_percent(),
                            mach.m68k_pc() & 0xFFFFFFu,
                            mach.reached_cart_code() ? "CART" : "BIOS",
                            mach.prot().arm_pc(),
                            mach.prot().arm_thumb() ? 'T' : 'A',
                            static_cast<unsigned long long>(mach.prot().fiq_count()),
                            mach.sound().z80_halted() ? "HALT" : "RUN ",
                            mach.sound().z80_pc(),
                            mach.video().last_sprite_count());
                std::fflush(stdout);
            }
        }
        if (!shell_cfg.miss_trace_out_path.empty()) {
            mach.recomp_cpu().write_miss_trace(shell_cfg.miss_trace_out_path);
            std::cout << "[Recomp] Wrote " << mach.recomp_cpu().missed_pc_count()
                      << " fallback PCs to " << shell_cfg.miss_trace_out_path.string() << "\n";
        }
        return mach.reached_cart_code() ? 0 : 1;
    }

    ddp2::ShellApp app(loaded, shell_cfg);
    const int rc = app.run();
    return (rc == ddp2::kShellExitQuitToDesktop) ? 0 : rc;
}
