#include "ddp2/launcher_config.h"
#include "ddp2/recomp/m68k_recompiler.h"
#include "ddp2/recomp/m68k_state.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << "[FAIL] " << __func__ << ":" << __LINE__ << " - "    \
                      << (msg) << "\n";                                       \
            ++g_failures;                                                     \
        }                                                                     \
    } while (0)

void test_launcher_config_roundtrip() {
    const std::filesystem::path ini_path = std::filesystem::temp_directory_path() / "ddp2_m4_test_config.ini";
    std::error_code ec;
    std::filesystem::remove(ini_path, ec);

    ddp2::LauncherConfig orig;
    orig.version = ddp2::GameVersion::V101;
    orig.region = ddp2::GameRegion::Japan;
    orig.bios = ddp2::PgmBiosVersion::V1;
    orig.tate_mode = false;
    orig.scale = 3;
    orig.freeplay = false;
    orig.enable_audio = false;
    orig.show_hud = false;
    orig.prefer_native = true;

    CHECK(ddp2::save_launcher_config(ini_path, orig), "save_launcher_config should succeed");

    ddp2::LauncherConfig loaded;
    CHECK(ddp2::load_launcher_config(ini_path, loaded), "load_launcher_config should succeed");
    CHECK(loaded.version == ddp2::GameVersion::V101, "version roundtrip mismatch");
    CHECK(loaded.region == ddp2::GameRegion::Japan, "region roundtrip mismatch");
    CHECK(loaded.bios == ddp2::PgmBiosVersion::V1, "bios roundtrip mismatch");
    CHECK(loaded.tate_mode == false, "tate_mode roundtrip mismatch");
    CHECK(loaded.scale == 3, "scale roundtrip mismatch");
    CHECK(loaded.freeplay == false, "freeplay roundtrip mismatch");
    CHECK(loaded.enable_audio == false, "enable_audio roundtrip mismatch");
    CHECK(loaded.show_hud == false, "show_hud roundtrip mismatch");
    CHECK(loaded.prefer_native == true, "prefer_native roundtrip mismatch");

    std::filesystem::remove(ini_path, ec);
}

void test_18_set_catalog_and_module_matching() {
    static constexpr ddp2::recomp::DispatchEntry kDummyEntries[] = {
        { 0x100000u, nullptr },
    };
    static constexpr ddp2::recomp::RecompModuleDescriptor kMod102 = {
        "ddp2", 102u, 0x5a9ea040u, 0x78c15fa2u, kDummyEntries, 1u, 3546u, 67565u
    };
    static constexpr ddp2::recomp::RecompModuleDescriptor kMod100 = {
        "ddp2100", 100u, 0x0c8aa8eau, 0x78c15fa2u, kDummyEntries, 1u, 3400u, 65000u
    };
    const ddp2::recomp::RecompModuleDescriptor* mods[] = { &kMod102, &kMod100 };

    // Verify find_recomp_module matches v102 and v100, returns nullptr for unlifted v101
    CHECK(ddp2::recomp::find_recomp_module(mods, 2u, 102u) == &kMod102, "find_recomp_module should match v102");
    CHECK(ddp2::recomp::find_recomp_module(mods, 2u, 100u) == &kMod100, "find_recomp_module should match v100");
    CHECK(ddp2::recomp::find_recomp_module(mods, 2u, 101u) == nullptr, "find_recomp_module should return nullptr for unlifted v101");

    // Simulate ROM directory with v102 + v101 + World + Japan + BIOS V2
    ddp2::DetectedRomInventory inv;
    inv.versions = { ddp2::GameVersion::V102, ddp2::GameVersion::V101 };
    inv.regions  = { ddp2::GameRegion::World, ddp2::GameRegion::Japan };
    inv.bios_versions = { ddp2::PgmBiosVersion::V2 };

    const ddp2::LauncherCatalog cat = ddp2::build_launcher_catalog("R:/DDP2recomp", inv, mods, 2u);
    CHECK(cat.sets.size() == 18u, "Catalog must always contain all 18 official MAME sets (3 versions x 6 regions)");
    CHECK(cat.ready_native_count == 2, "v102 World & v102 Japan should be ReadyNative (shared v102 module)");
    CHECK(cat.ready_shell_count == 2, "v101 World & v101 Japan should be ReadyShell (ROMs present, not lifted yet)");

    // Index 0 = V102 World, Index 1 = V102 Japan, Index 2 = V102 HK (missing region)
    CHECK(cat.sets[0].status == ddp2::SetAvailability::ReadyNative, "V102 World should be ReadyNative");
    CHECK(cat.sets[1].status == ddp2::SetAvailability::ReadyNative, "V102 Japan should be ReadyNative");
    CHECK(cat.sets[2].status == ddp2::SetAvailability::MissingRom, "V102 HK should be MissingRom");
    CHECK(cat.sets[6].status == ddp2::SetAvailability::ReadyShell, "V101 World should be ReadyShell");
    CHECK(cat.sets[12].status == ddp2::SetAvailability::MissingRom, "V100 World should be MissingRom (missing v100_u8.u8)");
}

void test_multi_version_recompiler_emission() {
    std::vector<uint8_t> rom(0x400, 0);
    auto put32 = [&](uint32_t off, uint32_t v) {
        rom[off + 0] = static_cast<uint8_t>(v >> 24);
        rom[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        rom[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        rom[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    put32(0x0000, 0x00820000u);
    put32(0x0004, 0x00000100u);
    rom[0x0100] = 0x4Eu; rom[0x0101] = 0x71u; // NOP
    rom[0x0102] = 0x4Eu; rom[0x0103] = 0x75u; // RTS

    const std::filesystem::path tmp_out = std::filesystem::temp_directory_path() / "ddp2_m4_multi_gen";
    std::error_code ec;
    std::filesystem::remove_all(tmp_out, ec);

    std::vector<ddp2::recomp::RomSegment> segs = { { 0x000000u, rom.data(), rom.size() } };
    std::vector<std::string> tags;
    std::vector<std::string> all_files;
    std::string err;

    for (auto [tag, vnum] : std::vector<std::pair<std::string, uint32_t>>{ {"v102", 102u}, {"v100", 100u} }) {
        ddp2::recomp::RecompOptions opts;
        opts.set_name = (vnum == 102u) ? "ddp2" : "ddp2100";
        opts.module_tag = tag;
        opts.version_number = vnum;
        opts.num_shards = 1;
        opts.scan_pointer_tables = false;
        opts.emit_standalone_dispatch = false;

        ddp2::recomp::RecompStats st{};
        CHECK(ddp2::recomp::recompile_m68k_to_cpp(segs, tmp_out, opts, st, err),
              "Multi-version recompile_m68k_to_cpp should succeed");
        tags.push_back(tag);
        all_files.insert(all_files.end(), st.emitted_files.begin(), st.emitted_files.end());
    }

    CHECK(ddp2::recomp::write_multi_module_registry(tmp_out, tags, all_files, err),
          "write_multi_module_registry should succeed");
    CHECK(std::filesystem::exists(tmp_out / "recomp_v102_unit_00.cpp"), "v102 shard should exist");
    CHECK(std::filesystem::exists(tmp_out / "recomp_v100_unit_00.cpp"), "v100 shard should exist");
    CHECK(std::filesystem::exists(tmp_out / "recomp_v102_module.cpp"), "v102 module table should exist");
    CHECK(std::filesystem::exists(tmp_out / "recomp_v100_module.cpp"), "v100 module table should exist");

    std::ifstream disp(tmp_out / "recomp_dispatch.cpp");
    std::string content((std::istreambuf_iterator<char>(disp)), std::istreambuf_iterator<char>());
    CHECK(content.find("get_module_v102()") != std::string::npos, "Registry must reference v102 module");
    CHECK(content.find("get_module_v100()") != std::string::npos, "Registry must reference v100 module");
    CHECK(content.find("out_count = 2u;") != std::string::npos, "Registry must report 2 compiled modules");

    std::filesystem::remove_all(tmp_out, ec);
}

} // namespace

int main() {
    test_launcher_config_roundtrip();
    test_18_set_catalog_and_module_matching();
    test_multi_version_recompiler_emission();

    if (g_failures == 0) {
        std::cout << "[PASS] All Milestone 4 multi-version launcher & registry tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
