#include "ddp2/crc32.h"
#include "ddp2/recomp/arm7_recompiler.h"
#include "ddp2/recomp/m68k_recompiler.h"
#include "ddp2/rom_loader.h"
#include "ddp2/rom_manifest.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

void print_usage(const char* prog) {
    std::cout
        << "DoDonPachi II: Bee Storm - MC68000 & ARM7TDMI -> C++20 Static Recompiler\n\n"
        << "Usage:\n"
        << "  " << prog << " [ROM_DIR] -o <OUTPUT_DIR> [options]\n\n"
        << "Options:\n"
        << "  --rom-dir <path>         Directory containing ddp2*.zip / pgm.zip\n"
        << "  -o, --out <dir>          Output directory for generated C++20 files (default: ./generated)\n"
        << "  --all-versions           Lift ALL detected versions (v102/v101/v100) into one multi-version binary\n"
        << "  --arm7                   Also lift IGS027A ARM7TDMI protection ROMs (ARM32 + Thumb16) to C++20\n"
        << "  --version <100|101|102>  Lift a specific DDP2 version only (default: auto-detect)\n"
        << "  --region <reg>           world|japan|hk|korea|taiwan|china\n"
        << "  --bios <v1|v2>           Select PGM BIOS revision\n"
        << "  --trace <file>           Add runtime 68000 PC trace seeds (repeatable)\n"
        << "  --shards <N>             Number of parallel C++ compilation units per version (default: 32)\n"
        << "  --no-ptr-scan            Disable heuristic ROM pointer-table scanning\n"
        << "  --no-comments            Omit per-instruction disassembly comments (smaller C++ files)\n"
        << "  -h, --help               Show this help\n";
}

std::filesystem::path default_rom_dir() {
    const char* candidates[] = { "./roms", "." };
    for (const char* c : candidates) {
        std::error_code ec;
        std::filesystem::path p(c);
        if (std::filesystem::exists(p / "ddp2.zip", ec) ||
            std::filesystem::exists(p / "pgm.zip", ec)) {
            return p;
        }
    }
    return std::filesystem::path(".");
}

uint32_t version_to_number(ddp2::GameVersion v) {
    switch (v) {
        case ddp2::GameVersion::V100: return 100u;
        case ddp2::GameVersion::V101: return 101u;
        case ddp2::GameVersion::V102: return 102u;
    }
    return 102u;
}

std::string version_to_tag(ddp2::GameVersion v) {
    switch (v) {
        case ddp2::GameVersion::V100: return "v100";
        case ddp2::GameVersion::V101: return "v101";
        case ddp2::GameVersion::V102: return "v102";
    }
    return "v102";
}

} // namespace

int main(int argc, char** argv) {
    ddp2::LoadOptions load_opts;
    ddp2::recomp::RecompOptions base_opts;
    std::filesystem::path out_dir = "generated";
    std::vector<std::filesystem::path> trace_files;
    bool rom_dir_set = false;
    bool all_versions = false;
    bool lift_arm7 = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--rom-dir" && i + 1 < argc) {
            load_opts.rom_dir = argv[++i];
            rom_dir_set = true;
        } else if ((arg == "-o" || arg == "--out") && i + 1 < argc) {
            out_dir = argv[++i];
        } else if (arg == "--all-versions") {
            all_versions = true;
        } else if (arg == "--arm7") {
            lift_arm7 = true;
        } else if (arg == "--version" && i + 1 < argc) {
            auto v = ddp2::parse_version(argv[++i]);
            if (!v) { std::cerr << "Invalid --version\n"; return 2; }
            load_opts.requested_version = *v;
        } else if (arg == "--region" && i + 1 < argc) {
            auto r = ddp2::parse_region(argv[++i]);
            if (!r) { std::cerr << "Invalid --region\n"; return 2; }
            load_opts.requested_region = *r;
        } else if (arg == "--bios" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "v1" || b == "1") load_opts.requested_bios = ddp2::PgmBiosVersion::V1;
            else if (b == "v2" || b == "2") load_opts.requested_bios = ddp2::PgmBiosVersion::V2;
            else { std::cerr << "Invalid --bios\n"; return 2; }
        } else if (arg == "--trace" && i + 1 < argc) {
            trace_files.emplace_back(argv[++i]);
        } else if (arg == "--shards" && i + 1 < argc) {
            base_opts.num_shards = std::atoi(argv[++i]);
        } else if (arg == "--no-ptr-scan") {
            base_opts.scan_pointer_tables = false;
        } else if (arg == "--no-comments") {
            base_opts.emit_comments = false;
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
        load_opts.rom_dir = default_rom_dir();
    }

    for (const auto& tf : trace_files) {
        const size_t before = base_opts.extra_seeds.size();
        if (ddp2::recomp::load_trace_seeds(tf, base_opts.extra_seeds)) {
            std::cout << "[Recomp] Loaded " << (base_opts.extra_seeds.size() - before)
                      << " trace seed PCs from " << tf.string() << "\n";
        } else {
            std::cerr << "[Recomp] Warning: Could not read trace file " << tf.string() << "\n";
        }
    }

    // Decide which versions to lift (highest first so v102 is default module when present)
    std::vector<ddp2::GameVersion> target_versions;
    if (all_versions && !load_opts.requested_version.has_value()) {
        const auto inv = ddp2::scan_rom_directory(load_opts.rom_dir);
        target_versions = inv.versions;
        std::sort(target_versions.begin(), target_versions.end(),
                  [](ddp2::GameVersion a, ddp2::GameVersion b) { return static_cast<int>(a) > static_cast<int>(b); });
    }
    if (target_versions.empty()) {
        // Single-version auto-detect or explicit --version
        const ddp2::LoadedRomSet probe = ddp2::load_and_verify_roms(load_opts);
        if (!probe.all_required_ok) {
            std::cout << ddp2::format_verification_report(probe) << std::flush;
            std::cerr << "Error: Cannot recompile because required ROMs are missing or failed CRC32 verification.\n";
            return 1;
        }
        target_versions.push_back(probe.version);
    }

    std::vector<std::string> module_tags;
    std::vector<std::string> all_sources;

    for (ddp2::GameVersion ver : target_versions) {
        ddp2::LoadOptions v_opts = load_opts;
        v_opts.requested_version = ver;
        const ddp2::LoadedRomSet loaded = ddp2::load_and_verify_roms(v_opts);
        std::cout << ddp2::format_verification_report(loaded) << std::flush;

        if (!loaded.all_required_ok) {
            std::cerr << "[Recomp] Skipping ver. " << version_to_number(ver)
                      << " (required ROMs missing or CRC mismatch)\n";
            continue;
        }

        std::vector<ddp2::recomp::RomSegment> segments;
        ddp2::recomp::RecompOptions recomp_opts = base_opts;
        recomp_opts.set_name = loaded.set_name;
        recomp_opts.version_number = version_to_number(ver);
        recomp_opts.module_tag = version_to_tag(ver);
        recomp_opts.emit_standalone_dispatch = false;

        if (loaded.maincpu.size() >= 0x20000u) {
            segments.push_back({ 0x000000u, loaded.maincpu.data(), 0x20000u });
            recomp_opts.bios_crc32 = ddp2::crc32_compute(loaded.maincpu.data(), 0x20000u);
        }
        if (loaded.maincpu.size() > 0x100000u) {
            const size_t cart_sz = std::min<size_t>(0x200000u, loaded.maincpu.size() - 0x100000u);
            segments.push_back({ 0x100000u, loaded.maincpu.data() + 0x100000u, cart_sz });
            recomp_opts.cart_crc32 = ddp2::crc32_compute(loaded.maincpu.data() + 0x100000u, cart_sz);
        }

        const auto t0 = std::chrono::steady_clock::now();
        ddp2::recomp::RecompStats stats{};
        std::string err;
        if (!ddp2::recomp::recompile_m68k_to_cpp(segments, out_dir, recomp_opts, stats, err)) {
            std::cerr << "[Recomp] Error: " << err << "\n";
            return 1;
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

        module_tags.push_back(recomp_opts.module_tag);
        all_sources.insert(all_sources.end(), stats.emitted_files.begin(), stats.emitted_files.end());

        std::cout << "================================================================================\n";
        std::cout << " MC68000 -> C++20 Static Recompilation Report (ver. " << recomp_opts.version_number << ")\n";
        std::cout << "================================================================================\n";
        std::cout << " Target Set            : " << recomp_opts.set_name << " (tag: " << recomp_opts.module_tag << ")\n";
        std::cout << " Output Directory      : " << out_dir.string() << "\n";
        std::cout << " Entry Seeds           : " << stats.seed_count << "\n";
        std::cout << " Jump-Table Targets    : " << stats.jump_table_targets << "\n";
        std::cout << " Pointer-Table Targets : " << stats.pointer_table_targets << "\n";
        std::cout << " Basic Blocks Lifted   : " << stats.basic_block_count << "\n";
        std::cout << " C++ Functions Emitted : " << stats.function_count << "\n";
        std::cout << " 68000 Insn Lifted     : " << stats.instruction_count << " ("
                  << (stats.total_code_bytes / 1024u) << " KB of machine code)\n";
        std::cout << " Compilation Shards    : " << stats.shard_count << " files + module table\n";
        std::printf(" Elapsed Time          : %.1f ms\n", ms);
        std::cout << "================================================================================\n";
    }

    if (module_tags.empty()) {
        std::cerr << "[Recomp] Error: No versions were successfully recompiled.\n";
        return 1;
    }

    std::string reg_err;
    if (!ddp2::recomp::write_multi_module_registry(out_dir, module_tags, all_sources, reg_err)) {
        std::cerr << "[Recomp] Error emitting registry: " << reg_err << "\n";
        return 1;
    }

    std::cout << "[Recomp] Emitted unified multi-version registry for " << module_tags.size()
              << " version(s) -> " << (out_dir / "recomp_dispatch.cpp").string() << "\n";

    if (lift_arm7) {
        const ddp2::LoadedRomSet arm_probe = ddp2::load_and_verify_roms(load_opts);
        if (arm_probe.all_required_ok && !arm_probe.prot_arm_int.empty()) {
            ddp2::recomp::Arm7Recompiler arm_recomp;
            ddp2::recomp::Arm7RecompOptions aopts;
            aopts.region_tag = ddp2::region_to_short_code(arm_probe.region);
            for (char& ch : aopts.region_tag) {
                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            aopts.out_dir = out_dir;
            aopts.int_crc32 = ddp2::crc32_compute(arm_probe.prot_arm_int.data(), arm_probe.prot_arm_int.size());
            if (!arm_probe.prot_arm_ext.empty()) {
                aopts.ext_crc32 = ddp2::crc32_compute(arm_probe.prot_arm_ext.data(), arm_probe.prot_arm_ext.size());
            }
            const auto arep = arm_recomp.recompile(arm_probe.prot_arm_int, arm_probe.prot_arm_ext, aopts);
            if (arep.ok) {
                std::cout << "================================================================================\n";
                std::cout << " IGS027A ARM7TDMI -> C++20 Static Recompilation Report (" << aopts.region_tag << ")\n";
                std::cout << "================================================================================\n";
                std::cout << " ARM32 Blocks / Insns  : " << arep.arm_blocks << " blocks / " << arep.arm_insns << " insns\n";
                std::cout << " Thumb16 Blocks / Insns: " << arep.thumb_blocks << " blocks / " << arep.thumb_insns << " insns\n";
                std::cout << " Native Fast / Fallback: " << arep.lifted_fast_insns << " fast / " << arep.fallback_insns << " fallback\n";
                std::cout << " Output File           : " << arep.emitted_cpp.string() << "\n";
                std::printf(" Elapsed Time          : %.1f ms\n", arep.elapsed_ms);
                std::cout << "================================================================================\n";
            } else {
                std::cerr << "[ARM7 Recomp] Warning: " << arep.error << "\n";
            }
        }
    }
    return 0;
}
