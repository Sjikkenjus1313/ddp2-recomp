#include "ddp2/rom_manifest.h"

#include <algorithm>
#include <cctype>

namespace ddp2 {

namespace {

std::string to_lower(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

// ============================================================================
// Exact MAME 0.289 ROM specifications for DoDonPachi II: Bee Storm (IGS PGM)
// ============================================================================

const RomEntrySpec kBiosCpuV2 = {
    "pgm_p02s.u20", nullptr,
    "PGM 68000 BIOS V2",
    RomMemoryRegion::MainCpu, 0x000000, 0x020000,
    0x78c15fa2u, "885a6558e022602cc6f482ac9667ba9f61e75092",
    true, true
};

const RomEntrySpec kBiosCpuV1 = {
    "pgm_p01s.u20", "pgm_p01s.rom",
    "PGM 68000 BIOS V1",
    RomMemoryRegion::MainCpu, 0x000000, 0x020000,
    0xe42b166eu, "2a9df9ec746b14b74fae48b1a438da14973702ea",
    true, true
};

const std::vector<RomEntrySpec> kBiosCommonRoms = {
    {
        "pgm_t01s.rom", nullptr,
        "PGM BIOS 8x8/32x32 Video Tiles",
        RomMemoryRegion::Igs023Tile, 0x000000, 0x200000,
        0x1a7123a0u, "cc567f577bfbf45427b54d6695b11b74f2578af3",
        false, true
    },
    {
        "pgm_m01s.rom", nullptr,
        "PGM BIOS ICS2115 Audio Samples",
        RomMemoryRegion::Ics2115Audio, 0x000000, 0x200000,
        0x45ae7159u, "d3ed3ff3464557fd0df6b069b2e431528b0ebfa8",
        false, true
    },
};

const RomEntrySpec kProgRoms[3] = {
    // V100 (05/21/01)
    {
        "v100_u8.u8", nullptr,
        "DDP2 68000 Program (ver. 100)",
        RomMemoryRegion::MainCpu, 0x100000, 0x200000,
        0x0c8aa8eau, "57e33224622607a1df8daabf26ba063cf8a6d3fc",
        true, false
    },
    // V101 (07/10/01)
    {
        "v101_16m.u8", nullptr,
        "DDP2 68000 Program (ver. 101)",
        RomMemoryRegion::MainCpu, 0x100000, 0x200000,
        0x5e5786fdu, "c6fc2956b5dc6a97c0d7d808a8c58aa21fa023b9",
        true, false
    },
    // V102 (09/10/01)
    {
        "v102.u8", nullptr,
        "DDP2 68000 Program (ver. 102)",
        RomMemoryRegion::MainCpu, 0x100000, 0x200000,
        0x5a9ea040u, "51eaec46c368f7cfc5245e64896092f52b1193e0",
        true, false
    },
};

const RomEntrySpec kRegionProtRoms[6] = {
    // China (00)
    {
        "ddp2_igs027a_china.bin", nullptr,
        "IGS027A Internal ARM7 ROM (China)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0x8c566319u, "bb001d8ada56bf446f9ab88e00936501652daf11",
        false, false
    },
    // Taiwan (01)
    {
        "ddp2_igs027a_taiwan.bin", nullptr,
        "IGS027A Internal ARM7 ROM (Taiwan)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0x1dd34bdcu, "4f2ee38ee37d5cc63b2a63ef51bd392e4f18d836",
        false, false
    },
    // Japan (02)
    {
        "ddp2_igs027a_japan.bin", nullptr,
        "IGS027A Internal ARM7 ROM (Japan)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0x742d34d2u, "4491c08f3cefef2933ad5a741f4bb05cc2f3e1a0",
        false, false
    },
    // Korea (03)
    {
        "ddp2_igs027a_korea.bin", nullptr,
        "IGS027A Internal ARM7 ROM (Korea)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0xe5a81c17u, "cfe4e28a44a1b3a5c1c9e303941b335dbde7dd8d",
        false, false
    },
    // Hong Kong (04)
    {
        "ddp2_igs027a_hong_kong.bin", nullptr,
        "IGS027A Internal ARM7 ROM (Hong Kong)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0xa7d1caceu, "b9391da52c8234ca0182484f33b5242827c51c76",
        false, false
    },
    // World (05)
    {
        "ddp2_igs027a_world.bin", nullptr,
        "IGS027A Internal ARM7 ROM (World)",
        RomMemoryRegion::ProtArmInt, 0x000000, 0x004000,
        0x3654e20bu, "e00ef1d51efe66354e3eaf4750d9d819c74ddfbf",
        false, false
    },
};

const std::vector<RomEntrySpec> kDdp2CommonRoms = {
    {
        "v100_210.u23", nullptr,
        "IGS027A External ARM7 Protection Data",
        RomMemoryRegion::ProtArmExt, 0x000000, 0x020000,
        0x06c3dd29u, "20c9479f158467fc2037dcf162b6c6be18c91d46",
        false, false
    },
    {
        "pgm_t1300.u21", nullptr,
        "IGS023 Cart 8x8 TX & 32x32 BG Tiles",
        RomMemoryRegion::Igs023Tile, 0x180000, 0x800000,
        0xe748f0cbu, "5843bee3a17c33648ce904af2b98c6a90aff7393",
        false, false
    },
    {
        "pgm_a1300.u1", nullptr,
        "IGS023 Sprite Color ROM A0 (0-8MB)",
        RomMemoryRegion::Igs023SprCol, 0x000000, 0x800000,
        0xfc87a405u, "115c21ecc56997652e527c92654076870bc9fa51",
        false, false
    },
    {
        "pgm_a1301.u2", nullptr,
        "IGS023 Sprite Color ROM A1 (8-16MB)",
        RomMemoryRegion::Igs023SprCol, 0x800000, 0x800000,
        0x0c8520dau, "390317857ae5baa94a4cc042874b00a811f06a63",
        false, false
    },
    {
        "pgm_b1300.u7", nullptr,
        "IGS023 Sprite Mask & Index ROM B0",
        RomMemoryRegion::Igs023SprMask, 0x000000, 0x800000,
        0xef646604u, "d737ff513792962f18df88c2caa9dd71de449079",
        false, false
    },
    {
        "pgm_m1300.u5", nullptr,
        "ICS2115 Cart Audio Samples",
        RomMemoryRegion::Ics2115Audio, 0x400000, 0x400000,
        0x82d4015du, "d4cdc1aec1c97cf23ff7a20ccaad822962e66ffa",
        false, false
    },
};

const std::vector<GameSetSpec> kAllGameSets = {
    { "ddp2",      "DoDonPachi II - Bee Storm (World, ver. 102)",     GameVersion::V102, GameRegion::World    },
    { "ddp2101",   "DoDonPachi II - Bee Storm (World, ver. 101)",     GameVersion::V101, GameRegion::World    },
    { "ddp2100",   "DoDonPachi II - Bee Storm (World, ver. 100)",     GameVersion::V100, GameRegion::World    },
    { "ddp2hk",    "DoDonPachi II - Fung Bou (Hong Kong, ver. 102)",  GameVersion::V102, GameRegion::HongKong },
    { "ddp2101hk", "DoDonPachi II - Fung Bou (Hong Kong, ver. 101)",  GameVersion::V101, GameRegion::HongKong },
    { "ddp2100hk", "DoDonPachi II - Fung Bou (Hong Kong, ver. 100)",  GameVersion::V100, GameRegion::HongKong },
    { "ddp2k",     "DoDonPachi II - Bee Storm (Korea, ver. 102)",     GameVersion::V102, GameRegion::Korea    },
    { "ddp2101k",  "DoDonPachi II - Bee Storm (Korea, ver. 101)",     GameVersion::V101, GameRegion::Korea    },
    { "ddp2100k",  "DoDonPachi II - Bee Storm (Korea, ver. 100)",     GameVersion::V100, GameRegion::Korea    },
    { "ddp2j",     "DoDonPachi II (Japan, ver. 102)",                 GameVersion::V102, GameRegion::Japan    },
    { "ddp2101j",  "DoDonPachi II (Japan, ver. 101)",                 GameVersion::V101, GameRegion::Japan    },
    { "ddp2100j",  "DoDonPachi II (Japan, ver. 100)",                 GameVersion::V100, GameRegion::Japan    },
    { "ddp2t",     "DoDonPachi - Feng Bao (Taiwan, ver. 102)",        GameVersion::V102, GameRegion::Taiwan   },
    { "ddp2101t",  "DoDonPachi - Feng Bao (Taiwan, ver. 101)",        GameVersion::V101, GameRegion::Taiwan   },
    { "ddp2100t",  "DoDonPachi - Feng Bao (Taiwan, ver. 100)",        GameVersion::V100, GameRegion::Taiwan   },
    { "ddp2c",     "DoDonPachi - Feng Bao (China, ver. 102)",         GameVersion::V102, GameRegion::China    },
    { "ddp2101c",  "DoDonPachi - Feng Bao (China, ver. 101)",         GameVersion::V101, GameRegion::China    },
    { "ddp2100c",  "DoDonPachi - Feng Bao (China, ver. 100)",         GameVersion::V100, GameRegion::China    },
};

} // namespace

const char* version_to_string(GameVersion ver) {
    switch (ver) {
        case GameVersion::V100: return "100";
        case GameVersion::V101: return "101";
        case GameVersion::V102: return "102";
    }
    return "unknown";
}

const char* region_to_string(GameRegion reg) {
    switch (reg) {
        case GameRegion::China:    return "China";
        case GameRegion::Taiwan:   return "Taiwan";
        case GameRegion::Japan:    return "Japan";
        case GameRegion::Korea:    return "Korea";
        case GameRegion::HongKong: return "Hong Kong";
        case GameRegion::World:    return "World";
    }
    return "Unknown";
}

const char* region_to_short_code(GameRegion reg) {
    switch (reg) {
        case GameRegion::China:    return "CN";
        case GameRegion::Taiwan:   return "TW";
        case GameRegion::Japan:    return "JP";
        case GameRegion::Korea:    return "KR";
        case GameRegion::HongKong: return "HK";
        case GameRegion::World:    return "WLD";
    }
    return "??";
}

const char* bios_to_string(PgmBiosVersion bios) {
    switch (bios) {
        case PgmBiosVersion::V2: return "PGM BIOS V2";
        case PgmBiosVersion::V1: return "PGM BIOS V1";
    }
    return "Unknown BIOS";
}

const char* memory_region_to_string(RomMemoryRegion r) {
    switch (r) {
        case RomMemoryRegion::MainCpu:       return "maincpu";
        case RomMemoryRegion::Igs023Tile:    return "igs023:tile";
        case RomMemoryRegion::Igs023SprCol:  return "igs023:sprcol";
        case RomMemoryRegion::Igs023SprMask: return "igs023:sprmask";
        case RomMemoryRegion::Ics2115Audio:  return "ics2115";
        case RomMemoryRegion::ProtArmInt:    return "igs027a:int";
        case RomMemoryRegion::ProtArmExt:    return "igs027a:ext";
    }
    return "unknown";
}

std::optional<GameVersion> parse_version(const std::string& s) {
    const std::string low = to_lower(s);
    if (low == "100" || low == "v100") return GameVersion::V100;
    if (low == "101" || low == "v101") return GameVersion::V101;
    if (low == "102" || low == "v102") return GameVersion::V102;
    return std::nullopt;
}

std::optional<GameRegion> parse_region(const std::string& s) {
    const std::string low = to_lower(s);
    if (low == "world" || low == "wld" || low == "w") return GameRegion::World;
    if (low == "japan" || low == "jp"  || low == "j") return GameRegion::Japan;
    if (low == "hong_kong" || low == "hongkong" || low == "hk") return GameRegion::HongKong;
    if (low == "korea" || low == "kr"  || low == "k") return GameRegion::Korea;
    if (low == "taiwan" || low == "tw" || low == "t") return GameRegion::Taiwan;
    if (low == "china" || low == "cn"  || low == "c") return GameRegion::China;
    return std::nullopt;
}

const RomEntrySpec& get_program_rom_spec(GameVersion ver) {
    return kProgRoms[static_cast<size_t>(ver)];
}

const RomEntrySpec& get_region_prot_rom_spec(GameRegion reg) {
    return kRegionProtRoms[static_cast<size_t>(reg)];
}

const RomEntrySpec& get_bios_cpu_rom_spec(PgmBiosVersion bios) {
    return (bios == PgmBiosVersion::V2) ? kBiosCpuV2 : kBiosCpuV1;
}

const std::vector<RomEntrySpec>& get_bios_common_rom_specs() {
    return kBiosCommonRoms;
}

const std::vector<RomEntrySpec>& get_ddp2_common_rom_specs() {
    return kDdp2CommonRoms;
}

const std::vector<GameSetSpec>& get_all_game_sets() {
    return kAllGameSets;
}

const GameSetSpec& get_game_set(GameVersion ver, GameRegion reg) {
    for (const auto& set : kAllGameSets) {
        if (set.version == ver && set.region == reg) {
            return set;
        }
    }
    return kAllGameSets[0];
}

std::vector<RomEntrySpec> build_rom_manifest(GameVersion ver, GameRegion reg, PgmBiosVersion bios) {
    std::vector<RomEntrySpec> list;
    list.reserve(11);
    // PGM BIOS files first (loaded at lower offsets; cart tiles overlay BIOS @ 0x180000)
    list.push_back(get_bios_cpu_rom_spec(bios));
    for (const auto& r : kBiosCommonRoms) {
        list.push_back(r);
    }
    // DDP2 version-specific 68000 program ROM
    list.push_back(get_program_rom_spec(ver));
    // DDP2 region-specific IGS027A internal ARM7 ROM
    list.push_back(get_region_prot_rom_spec(reg));
    // DDP2 common cart ROMs
    for (const auto& r : kDdp2CommonRoms) {
        list.push_back(r);
    }
    return list;
}

} // namespace ddp2
