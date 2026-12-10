#pragma once

#include "ddp2/rom_manifest.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ddp2 {

enum class RomVerifyStatus : uint8_t {
    Ok,           // Found, exact size & CRC32 match
    CrcMismatch,  // Found with expected size, but CRC32 differs
    SizeMismatch, // Found, but file size differs
    Missing,      // Not found in any archive or loose file
    ReadError,    // Found, but failed to extract/read
};

const char* verify_status_to_string(RomVerifyStatus status);

struct RomFileReport {
    RomEntrySpec spec;
    RomVerifyStatus status = RomVerifyStatus::Missing;
    std::string source_location; // e.g. "ddp2.zip:v102.u8" or "loose:v102.u8"
    uint32_t actual_size = 0;
    uint32_t actual_crc32 = 0;
    bool matched_by_crc_fallback = false;
    std::string error_detail;
};

struct DetectedRomInventory {
    std::vector<GameVersion> versions;
    std::vector<GameRegion> regions;
    std::vector<PgmBiosVersion> bios_versions;
    std::vector<std::string> scanned_archives;
};

/// Assembled IGS PGM hardware ROM memory regions ready for video/audio/CPU consumption.
struct LoadedRomSet {
    GameVersion version = GameVersion::V102;
    GameRegion region = GameRegion::World;
    PgmBiosVersion bios_version = PgmBiosVersion::V2;
    std::string set_name;
    std::string title;

    // Raw PGM hardware memory regions (matching MAME layout)
    std::vector<uint8_t> maincpu;        // 68000 BE space (word-swapped on load): BIOS @ 0x0, Cart @ 0x100000
    std::vector<uint8_t> igs023_tiles;   // 8x8 TX + 32x32 BG tiles: BIOS @ 0x0, Cart @ 0x180000
    std::vector<uint16_t> igs023_sprcol; // A-ROM 16-bit LE words (8M words = 16 MB)
    std::vector<uint16_t> igs023_sprmask;// B-ROM 16-bit LE words (4M words = 8 MB)
    std::vector<uint8_t> ics2115_audio;  // Audio samples: BIOS @ 0x0, Cart @ 0x400000
    std::vector<uint8_t> prot_arm_int;   // IGS027A internal 16KB ARM7 ROM
    std::vector<uint8_t> prot_arm_ext;   // External ARM7 ROM (raw encrypted copy)

    // Verification & diagnostics
    DetectedRomInventory inventory;
    std::vector<RomFileReport> reports;
    bool all_required_ok = false;
    bool bios_ok = false;
    bool graphics_ok = false;

    // Quick 68000 header diagnostics (big-endian reads from maincpu)
    uint32_t bios_initial_ssp = 0;
    uint32_t bios_initial_pc = 0;
    uint32_t cart_vector_0 = 0;
    uint32_t cart_vector_1 = 0;
    std::string cart_header_ascii;
};

struct LoadOptions {
    std::filesystem::path rom_dir;
    std::optional<GameVersion> requested_version; // auto-select highest available if unset
    std::optional<GameRegion> requested_region;   // auto-select World (or first available) if unset
    std::optional<PgmBiosVersion> requested_bios; // auto-select V2 -> V1 if unset
    bool allow_crc_mismatch = false;              // continue loading even if CRC differs
};

/// Scan a directory for available DDP2 versions, regions, and PGM BIOS revisions.
DetectedRomInventory scan_rom_directory(const std::filesystem::path& rom_dir);

/// Load and CRC32-verify a DoDonPachi II ROM set from `options.rom_dir`.
/// Supports merged, split, non-merged MAME ZIPs (ddp2*.zip, pgm.zip) and loose files.
LoadedRomSet load_and_verify_roms(const LoadOptions& options);

/// Format a human-readable verification report suitable for CLI output.
std::string format_verification_report(const LoadedRomSet& loaded);

} // namespace ddp2
