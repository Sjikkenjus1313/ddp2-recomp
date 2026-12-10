#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ddp2 {

/// Supported DoDonPachi II: Bee Storm program revisions.
enum class GameVersion : uint8_t {
    V100 = 0, // 05/21/01 — v100_u8.u8
    V101 = 1, // 07/10/01 — v101_16m.u8
    V102 = 2, // 09/10/01 — v102.u8
};

/// Supported DoDonPachi II: Bee Storm regions (determined by IGS027A internal ARM7 ROM).
enum class GameRegion : uint8_t {
    China    = 0, // 00 — ddp2_igs027a_china.bin
    Taiwan   = 1, // 01 — ddp2_igs027a_taiwan.bin
    Japan    = 2, // 02 — ddp2_igs027a_japan.bin
    Korea    = 3, // 03 — ddp2_igs027a_korea.bin
    HongKong = 4, // 04 — ddp2_igs027a_hong_kong.bin
    World    = 5, // 05 — ddp2_igs027a_world.bin
};

/// PGM Motherboard BIOS revision.
enum class PgmBiosVersion : uint8_t {
    V2 = 0, // pgm_p02s.u20 (preferred)
    V1 = 1, // pgm_p01s.u20 / pgm_p01s.rom (fallback)
};

/// Target hardware memory region in the IGS PGM architecture.
enum class RomMemoryRegion : uint8_t {
    MainCpu,       // 68000 address space (0x600000 bytes: BIOS @ 0x000000, Cart @ 0x100000)
    Igs023Tile,    // IGS023 TX 8x8 + BG 32x32 tiles (0xA00000 bytes: BIOS @ 0x000000, Cart @ 0x180000)
    Igs023SprCol,  // IGS023 A-ROM sprite color data (0x1000000 bytes, 16-bit LE words)
    Igs023SprMask, // IGS023 B-ROM sprite mask/index data (0x800000 bytes, 16-bit LE words)
    Ics2115Audio,  // ICS2115 WaveFront sample ROM (0x800000 bytes: BIOS @ 0x000000, Cart @ 0x400000)
    ProtArmInt,    // IGS027A internal ARM7 ROM (0x4000 bytes)
    ProtArmExt,    // External encrypted ARM7 data ROM (0x400000 region, 0x20000 loaded @ 0)
};

struct RomEntrySpec {
    const char* filename;         // Canonical MAME filename
    const char* alt_filename;     // Optional legacy alias (e.g., pgm_p01s.rom)
    const char* description;      // Human-readable role
    RomMemoryRegion region;       // Target PGM memory region
    uint32_t offset;              // Byte offset within region
    uint32_t size;                // Expected file size in bytes
    uint32_t crc32;               // Expected MAME IEEE 802.3 CRC32
    const char* sha1;             // Expected SHA-1 (reference)
    bool word_swap_16;            // True for MAME ROM_LOAD16_WORD_SWAP (68000 ROMs)
    bool is_bios;                 // True if sourced from pgm.zip
};

/// Metadata for each of the 18 MAME sets (3 versions x 6 regions).
struct GameSetSpec {
    const char* mame_set_name;    // e.g. "ddp2", "ddp2101j", "ddp2100hk"
    const char* title;            // Full arcade title
    GameVersion version;
    GameRegion region;
};

// Region sizes matching MAME's PGM hardware memory map
constexpr uint32_t kMainCpuRegionSize   = 0x600000;  // 6 MB
constexpr uint32_t kIgs023TileSize      = 0xA00000;  // 10 MB
constexpr uint32_t kIgs023SprColSize    = 0x1000000; // 16 MB
constexpr uint32_t kIgs023SprMaskSize   = 0x800000;  // 8 MB
constexpr uint32_t kIcs2115AudioSize    = 0x800000;  // 8 MB
constexpr uint32_t kProtArmIntSize      = 0x004000;  // 16 KB
constexpr uint32_t kProtArmExtSize      = 0x400000;  // 4 MB

// String / parsing helpers
const char* version_to_string(GameVersion ver);
const char* region_to_string(GameRegion reg);
const char* region_to_short_code(GameRegion reg);
const char* bios_to_string(PgmBiosVersion bios);
const char* memory_region_to_string(RomMemoryRegion r);

std::optional<GameVersion> parse_version(const std::string& s);
std::optional<GameRegion> parse_region(const std::string& s);

/// Lookup ROM descriptors
const RomEntrySpec& get_program_rom_spec(GameVersion ver);
const RomEntrySpec& get_region_prot_rom_spec(GameRegion reg);
const RomEntrySpec& get_bios_cpu_rom_spec(PgmBiosVersion bios);
const std::vector<RomEntrySpec>& get_bios_common_rom_specs();
const std::vector<RomEntrySpec>& get_ddp2_common_rom_specs();

/// Lookup all 18 MAME set descriptors or find a specific (version, region) pair.
const std::vector<GameSetSpec>& get_all_game_sets();
const GameSetSpec& get_game_set(GameVersion ver, GameRegion reg);

/// Build the full ordered list of ROMs required for a (version, region, bios) configuration.
std::vector<RomEntrySpec> build_rom_manifest(GameVersion ver, GameRegion reg, PgmBiosVersion bios);

} // namespace ddp2
