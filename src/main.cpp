#include "ddp2/rom_loader.h"
#include "ddp2/rom_manifest.h"
#include "ddp2/viewer_app.h"

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

void print_usage(const char* prog) {
    std::cout
        << "DoDonPachi II: Bee Storm (IGS PGM) - Native Recomp Milestone 1 Tool\n"
        << "Multi-version ROM Loader, CRC32 Verifier & SDL2 IGS023 Tile/Sprite Viewer\n\n"
        << "Usage:\n"
        << "  " << prog << " [ROM_DIR] [options]\n\n"
        << "Options:\n"
        << "  --rom-dir <path>       Directory containing ddp2.zip / pgm.zip (or loose ROMs)\n"
        << "  --version <100|101|102> Select DDP2 program version (default: auto-detect highest)\n"
        << "  --region <reg>         Select region: world|japan|hk|korea|taiwan|china\n"
        << "  --bios <v1|v2>         Select PGM BIOS revision (default: auto v2 -> v1)\n"
        << "  --mode <m>             Start viewer in: tx | bg | sprites | dashboard\n"
        << "  --tate                 Start viewer in TATE (270 deg CCW vertical) orientation\n"
        << "  --verify-only          Run CRC32 verification report and exit (no SDL window)\n"
        << "  --allow-crc-mismatch   Load ROMs into viewer even if CRC32 mismatches\n"
        << "  --list-sets            Print all 18 supported MAME DDP2 sets and exit\n"
        << "  -h, --help             Show this help\n\n"
        << "Examples (Windows MSYS2 UCRT64):\n"
        << "  ./build/ddp2_viewer.exe \"R:/DDP2recomp\"\n"
        << "  ./build/ddp2_viewer.exe \"R:/DDP2recomp\" --verify-only\n"
        << "  ./build/ddp2_viewer.exe \"R:/DDP2recomp\" --mode sprites --tate\n";
}

void print_supported_sets() {
    std::cout << "Supported DoDonPachi II: Bee Storm ROM Sets (3 Versions x 6 Regions = 18 Sets):\n";
    std::cout << "--------------------------------------------------------------------------------\n";
    for (const auto& s : ddp2::get_all_game_sets()) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "  %-10s | v%-3s | %-9s | %s\n",
                      s.mame_set_name,
                      ddp2::version_to_string(s.version),
                      ddp2::region_to_string(s.region),
                      s.title);
        std::cout << buf;
    }
}

std::filesystem::path default_rom_dir() {
    // Check common local working folders automatically for convenience
    const char* candidates[] = {
        "R:/DDP2recomp",
        "/r/DDP2recomp",
        "./roms",
        "."
    };
    for (const char* c : candidates) {
        std::error_code ec;
        std::filesystem::path p(c);
        if (std::filesystem::exists(p / "ddp2.zip", ec) ||
            std::filesystem::exists(p / "pgm.zip", ec) ||
            std::filesystem::exists(p / "v102.u8", ec)) {
            return p;
        }
    }
    return std::filesystem::path(".");
}

} // namespace

int main(int argc, char** argv) {
    ddp2::LoadOptions load_opts;
    ddp2::ViewerConfig viewer_cfg;
    bool verify_only = false;
    bool rom_dir_specified = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--list-sets") {
            print_supported_sets();
            return 0;
        } else if (arg == "--verify-only") {
            verify_only = true;
        } else if (arg == "--allow-crc-mismatch") {
            load_opts.allow_crc_mismatch = true;
        } else if (arg == "--tate") {
            viewer_cfg.start_tate = true;
        } else if (arg == "--rom-dir" && i + 1 < argc) {
            load_opts.rom_dir = argv[++i];
            rom_dir_specified = true;
        } else if (arg == "--version" && i + 1 < argc) {
            auto v = ddp2::parse_version(argv[++i]);
            if (!v.has_value()) {
                std::cerr << "Error: Invalid --version (expected 100, 101, or 102)\n";
                return 2;
            }
            load_opts.requested_version = *v;
        } else if (arg == "--region" && i + 1 < argc) {
            auto r = ddp2::parse_region(argv[++i]);
            if (!r.has_value()) {
                std::cerr << "Error: Invalid --region (expected world|japan|hk|korea|taiwan|china)\n";
                return 2;
            }
            load_opts.requested_region = *r;
        } else if (arg == "--bios" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "v1" || b == "1") {
                load_opts.requested_bios = ddp2::PgmBiosVersion::V1;
            } else if (b == "v2" || b == "2") {
                load_opts.requested_bios = ddp2::PgmBiosVersion::V2;
            } else {
                std::cerr << "Error: Invalid --bios (expected v1 or v2)\n";
                return 2;
            }
        } else if (arg == "--mode" && i + 1 < argc) {
            const std::string m = argv[++i];
            if (m == "tx")             viewer_cfg.initial_mode = 0;
            else if (m == "bg")        viewer_cfg.initial_mode = 1;
            else if (m == "sprites")   viewer_cfg.initial_mode = 2;
            else if (m == "dashboard") viewer_cfg.initial_mode = 3;
            else {
                std::cerr << "Error: Invalid --mode (expected tx|bg|sprites|dashboard)\n";
                return 2;
            }
        } else if (!arg.empty() && arg[0] != '-' && !rom_dir_specified) {
            load_opts.rom_dir = arg;
            rom_dir_specified = true;
        } else {
            std::cerr << "Error: Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    if (!rom_dir_specified) {
        load_opts.rom_dir = default_rom_dir();
    }

    std::cout << "Scanning ROM directory: " << load_opts.rom_dir.string() << "\n";
    const ddp2::LoadedRomSet loaded = ddp2::load_and_verify_roms(load_opts);
    std::cout << ddp2::format_verification_report(loaded) << std::flush;

    if (verify_only) {
        return loaded.all_required_ok ? 0 : 1;
    }

    if (!loaded.graphics_ok) {
        std::cerr << "Warning: One or more IGS023 graphics ROMs are missing or failed verification.\n"
                  << "Opening viewer on ROM Verification Dashboard so you can inspect missing files.\n";
        viewer_cfg.initial_mode = 3;
    }

    ddp2::ViewerApp app(loaded, viewer_cfg);
    return app.run();
}
