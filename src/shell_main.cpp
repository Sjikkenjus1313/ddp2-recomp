#include "ddp2/hw/pgm_machine.h"
#include "ddp2/launcher_app.h"
#include "ddp2/launcher_config.h"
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
        << "DoDonPachi II: Bee Storm (IGS PGM) - Native PGM Shell (Milestones 2-5)\n\n"
        << "Usage:\n"
        << "  " << prog << " [ROM_DIR] [options]\n\n"
        << "Options:\n"
        << "  --rom-dir <path>         Directory containing ddp2*.zip / pgm.zip\n"
        << "  --launcher               Open Multi-Version & 6-Region Launcher UI\n"
        << "  --version <100|101|102>  Select DDP2 version (default: auto-detect)\n"
        << "  --region <reg>           world|japan|hk|korea|taiwan|china\n"
        << "  --bios <v1|v2>           Select PGM BIOS revision\n"
        << "  --landscape              Start in native 448x224 landscape (default: TATE 270 CCW)\n"
        << "  --scale <1..4>           Initial window scale (default: 2)\n"
        << "  --mute                   Start with audio muted\n"
        << "  --no-hud                 Hide telemetry + input display (toggle anytime with F8)\n"
        << "  --no-freeplay            Disable Free Play DIP switch (use 5/Tab for Coin)\n"
        << "  --trace-out <file>       Record executed 68000 PCs for Milestone 3 recompiler\n"
        << "  --headless-frames <N>    Run N frames headless and print boot diagnostics\n"
        << "  -h, --help               Show this help\n\n"
        << "Controls:\n"
        << "  Arrows/WASD : Move      Z/J/Space : Shot/Laser   V/LShift : Rapid Shot  X/K : Bomb   C/L : Energy\n"
        << "  5/Tab : Coin 1          1/Enter : P1 Start       F1/L3 : Quick-Save     F9/R3 : Quick-Load\n"
        << "  [ / ] : Slot 0-9        F10 : Slow-Mo            F11 : Autofire         H : Hitbox Overlay\n"
        << "  G : CRT Scanlines       I : Integer Scale        -/= : Volume           Alt+Enter : Fullscreen\n"
        << "  F2 : Test  F3 : Reset  F4 : TATE  F5/F7 : Pause/Step  F6 : Mute  F8 : HUD  F12 : Screenshot\n";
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
    launcher_cfg.prefer_native = false;
    bool rom_dir_set = false;
    bool direct_launch = false;
    int headless_frames = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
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
        } else if (arg == "--trace-out" && i + 1 < argc) {
            shell_cfg.trace_out_path = argv[++i];
        } else if (arg == "--headless-frames" && i + 1 < argc) {
            headless_frames = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg[0] != '-' && !rom_dir_set) {
            load_opts.rom_dir = arg;
            rom_dir_set = true;
        } else {
            std::cerr << "Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    if (!rom_dir_set) {
        load_opts.rom_dir = default_rom_dir(argv[0]);
    }

    if (!direct_launch && headless_frames <= 0) {
        ddp2::LauncherApp launcher(load_opts.rom_dir, nullptr, 0u, launcher_cfg);
        return launcher.run_session({}, shell_cfg.trace_out_path);
    }

    const ddp2::LoadedRomSet loaded = ddp2::load_and_verify_roms(load_opts);
    std::cout << ddp2::format_verification_report(loaded) << std::flush;

    if (!loaded.all_required_ok) {
        std::cerr << "Error: Cannot boot PGM shell because required ROMs are missing or failed CRC32 verification.\n";
        return 1;
    }

    shell_cfg.rom_dir = load_opts.rom_dir;
    shell_cfg.nvram_path = load_opts.rom_dir / (loaded.set_name + ".nv");
    shell_cfg.states_dir = load_opts.rom_dir / "states";

    if (headless_frames > 0) {
        std::cout << "[Headless Boot Check] Running " << headless_frames << " frames...\n";
        ddp2::hw::PgmMachine mach;
        mach.init(loaded);
        mach.inputs().dip_freeplay = shell_cfg.freeplay;
        if (!shell_cfg.trace_out_path.empty()) {
            mach.set_trace_enabled(true);
        }

        for (int f = 1; f <= headless_frames; ++f) {
            mach.run_frame();
            if (f == 1 || f == 10 || f == 30 || f == 60 || f == 120 || f == 180 || f == headless_frames) {
                std::printf("  Frame %4d | 68K PC=0x%06X SR=0x%04X (%s) | ARM PC=0x%08X(%c) XOR=%u FIQ=%llu | Z80 %s PC=0x%04X NMI=%llu | IRQ4=%llu IRQ6=%llu SPR=%d\n",
                            f,
                            mach.m68k_pc() & 0xFFFFFFu,
                            mach.m68k_sr() & 0xFFFFu,
                            mach.reached_cart_code() ? "CART" : "BIOS",
                            mach.prot().arm_pc(),
                            mach.prot().arm_thumb() ? 'T' : 'A',
                            mach.prot().xor_writes(),
                            static_cast<unsigned long long>(mach.prot().fiq_count()),
                            mach.sound().z80_halted() ? "HALT" : "RUN ",
                            mach.sound().z80_pc(),
                            static_cast<unsigned long long>(mach.sound().z80_nmi_count()),
                            static_cast<unsigned long long>(mach.video().irq4_count()),
                            static_cast<unsigned long long>(mach.video().irq6_count()),
                            mach.video().last_sprite_count());
                std::fflush(stdout);
            }
        }
        if (!shell_cfg.trace_out_path.empty()) {
            mach.write_trace_file(shell_cfg.trace_out_path);
            std::cout << "[Trace] Wrote " << mach.traced_pc_count()
                      << " unique 68000 PCs to " << shell_cfg.trace_out_path.string() << "\n";
        }
        return mach.reached_cart_code() ? 0 : 1;
    }

    ddp2::ShellApp app(loaded, shell_cfg);
    const int rc = app.run();
    return (rc == ddp2::kShellExitQuitToDesktop) ? 0 : rc;
}
