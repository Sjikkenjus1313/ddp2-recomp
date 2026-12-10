#include "ddp2/rom_loader.h"
#include "ddp2/crc32.h"
#include "ddp2/zip_reader.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace ddp2 {

namespace {

std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

inline uint32_t rd_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24)
         | (static_cast<uint32_t>(p[1]) << 16)
         | (static_cast<uint32_t>(p[2]) << 8)
         |  static_cast<uint32_t>(p[3]);
}

struct ArchivePool {
    struct OpenedArchive {
        std::string label;
        ZipReader reader;
    };
    std::vector<OpenedArchive> archives;
    std::vector<std::filesystem::path> loose_dirs;

    void init(const std::filesystem::path& rom_dir) {
        archives.clear();
        loose_dirs.clear();

        if (!std::filesystem::exists(rom_dir)) {
            return;
        }

        if (std::filesystem::is_regular_file(rom_dir) &&
            to_lower_ascii(rom_dir.extension().string()) == ".zip") {
            // User pointed directly at a .zip file; include its parent directory too
            const auto parent = rom_dir.parent_path();
            add_zip(rom_dir);
            if (!parent.empty() && std::filesystem::exists(parent)) {
                scan_dir(parent);
            }
            return;
        }

        scan_dir(rom_dir);
    }

    void add_zip(const std::filesystem::path& p) {
        const std::string fname = p.filename().string();
        for (const auto& existing : archives) {
            if (to_lower_ascii(existing.label) == to_lower_ascii(fname)) {
                return;
            }
        }
        ZipReader zr;
        if (zr.open(p)) {
            archives.push_back({fname, std::move(zr)});
        }
    }

    void scan_dir(const std::filesystem::path& dir) {
        loose_dirs.push_back(dir);
        for (const char* sub : {"ddp2", "pgm", "roms"}) {
            const auto sub_path = dir / sub;
            if (std::filesystem::is_directory(sub_path)) {
                loose_dirs.push_back(sub_path);
            }
        }

        // Collect all .zip files in dir, prioritizing ddp2*.zip and pgm.zip
        std::vector<std::filesystem::path> zips;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (entry.is_regular_file(ec) &&
                to_lower_ascii(entry.path().extension().string()) == ".zip") {
                zips.push_back(entry.path());
            }
        }
        std::sort(zips.begin(), zips.end(), [](const auto& a, const auto& b) {
            const std::string la = to_lower_ascii(a.filename().string());
            const std::string lb = to_lower_ascii(b.filename().string());
            auto rank = [](const std::string& n) {
                if (n == "ddp2.zip") return 0;
                if (n.rfind("ddp2", 0) == 0) return 1;
                if (n == "pgm.zip") return 2;
                return 3;
            };
            if (rank(la) != rank(lb)) return rank(la) < rank(lb);
            return la < lb;
        });

        for (const auto& zp : zips) {
            add_zip(zp);
        }
    }

    bool has_rom_spec(const RomEntrySpec& spec) const {
        // Check loose files
        for (const auto& dir : loose_dirs) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(dir / spec.filename, ec)) {
                return true;
            }
            if (spec.alt_filename && std::filesystem::is_regular_file(dir / spec.alt_filename, ec)) {
                return true;
            }
        }
        // Check archives by name or CRC32
        for (const auto& arc : archives) {
            if (arc.reader.find_by_name(spec.filename) >= 0) return true;
            if (spec.alt_filename && arc.reader.find_by_name(spec.alt_filename) >= 0) return true;
            if (arc.reader.find_by_crc(spec.crc32, spec.size) >= 0) return true;
        }
        return false;
    }

    bool load_rom(const RomEntrySpec& spec, std::vector<uint8_t>& out_data,
                  std::string& out_source, bool& out_crc_fallback, std::string& out_err) const {
        out_crc_fallback = false;

        // 1. Check loose files (exact filename or legacy alias)
        for (const auto& dir : loose_dirs) {
            std::error_code ec;
            for (const char* candidate : {spec.filename, spec.alt_filename}) {
                if (!candidate) continue;
                const auto p = dir / candidate;
                if (std::filesystem::is_regular_file(p, ec)) {
                    std::ifstream f(p, std::ios::binary | std::ios::ate);
                    if (!f) {
                        out_err = "Could not open loose file " + p.string();
                        return false;
                    }
                    const auto sz = f.tellg();
                    out_data.resize(static_cast<size_t>(sz));
                    f.seekg(0, std::ios::beg);
                    if (sz > 0 && !f.read(reinterpret_cast<char*>(out_data.data()), sz)) {
                        out_err = "Failed reading loose file " + p.string();
                        return false;
                    }
                    out_source = "file:" + p.filename().string();
                    return true;
                }
            }
        }

        // 2. Check ZIP archives by canonical filename or legacy alias
        // Prefer pgm.zip for BIOS ROMs and ddp2*.zip for cart ROMs
        auto search_archives = [&](bool preferred_only) -> bool {
            for (const auto& arc : archives) {
                const bool is_pgm_zip = (to_lower_ascii(arc.label) == "pgm.zip");
                if (preferred_only && (spec.is_bios != is_pgm_zip)) {
                    continue;
                }
                int idx = arc.reader.find_by_name(spec.filename);
                if (idx < 0 && spec.alt_filename) {
                    idx = arc.reader.find_by_name(spec.alt_filename);
                }
                if (idx >= 0) {
                    if (!arc.reader.extract(static_cast<size_t>(idx), out_data, &out_err)) {
                        out_source = arc.label + ":" + arc.reader.entries()[idx].name;
                        return false;
                    }
                    out_source = arc.label + ":" + arc.reader.entries()[idx].name;
                    return true;
                }
            }
            return false;
        };

        if (search_archives(true)) return true;
        if (!out_err.empty()) return false;
        if (search_archives(false)) return true;
        if (!out_err.empty()) return false;

        // 3. Fallback: match by exact CRC32 + size inside any scanned ZIP (handles renamed sets)
        for (const auto& arc : archives) {
            const int idx = arc.reader.find_by_crc(spec.crc32, spec.size);
            if (idx >= 0) {
                if (!arc.reader.extract(static_cast<size_t>(idx), out_data, &out_err)) {
                    out_source = arc.label + ":" + arc.reader.entries()[idx].name;
                    return false;
                }
                out_source = arc.label + ":" + arc.reader.entries()[idx].name;
                out_crc_fallback = true;
                return true;
            }
        }

        return false;
    }
};

void place_rom_bytes(LoadedRomSet& dst, const RomEntrySpec& spec, const std::vector<uint8_t>& raw) {
    auto copy_into_u8 = [&](std::vector<uint8_t>& target, uint32_t offset, bool swap16) {
        if (offset >= target.size()) return;
        const size_t n = std::min<size_t>(raw.size(), target.size() - offset);
        if (!swap16) {
            std::memcpy(target.data() + offset, raw.data(), n);
        } else {
            // MAME ROM_LOAD16_WORD_SWAP: swap adjacent bytes within each 16-bit word
            // so 68000 big-endian words are stored in native MSB-first byte order.
            const size_t pairs = n / 2;
            for (size_t i = 0; i < pairs; ++i) {
                target[offset + i * 2 + 0] = raw[i * 2 + 1];
                target[offset + i * 2 + 1] = raw[i * 2 + 0];
            }
            if (n & 1u) {
                target[offset + n - 1] = raw[n - 1];
            }
        }
    };

    auto copy_into_u16_le = [&](std::vector<uint16_t>& target, uint32_t byte_offset) {
        const size_t word_offset = byte_offset / 2;
        if (word_offset >= target.size()) return;
        const size_t words = std::min<size_t>(raw.size() / 2, target.size() - word_offset);
        for (size_t i = 0; i < words; ++i) {
            target[word_offset + i] = static_cast<uint16_t>(raw[i * 2])
                                    | (static_cast<uint16_t>(raw[i * 2 + 1]) << 8);
        }
    };

    switch (spec.region) {
        case RomMemoryRegion::MainCpu:
            copy_into_u8(dst.maincpu, spec.offset, spec.word_swap_16);
            break;
        case RomMemoryRegion::Igs023Tile:
            copy_into_u8(dst.igs023_tiles, spec.offset, false);
            break;
        case RomMemoryRegion::Igs023SprCol:
            copy_into_u16_le(dst.igs023_sprcol, spec.offset);
            break;
        case RomMemoryRegion::Igs023SprMask:
            copy_into_u16_le(dst.igs023_sprmask, spec.offset);
            break;
        case RomMemoryRegion::Ics2115Audio:
            copy_into_u8(dst.ics2115_audio, spec.offset, false);
            break;
        case RomMemoryRegion::ProtArmInt:
            copy_into_u8(dst.prot_arm_int, spec.offset, false);
            break;
        case RomMemoryRegion::ProtArmExt:
            copy_into_u8(dst.prot_arm_ext, spec.offset, false);
            break;
    }
}

std::string extract_printable_ascii(const uint8_t* data, size_t len) {
    std::string out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        const uint8_t c = data[i];
        if (c >= 0x20 && c <= 0x7E) {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != ' ') {
            out.push_back(' ');
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace

const char* verify_status_to_string(RomVerifyStatus status) {
    switch (status) {
        case RomVerifyStatus::Ok:           return "OK";
        case RomVerifyStatus::CrcMismatch:  return "CRC MISMATCH";
        case RomVerifyStatus::SizeMismatch: return "SIZE MISMATCH";
        case RomVerifyStatus::Missing:      return "MISSING";
        case RomVerifyStatus::ReadError:    return "READ ERROR";
    }
    return "UNKNOWN";
}

DetectedRomInventory scan_rom_directory(const std::filesystem::path& rom_dir) {
    ArchivePool pool;
    pool.init(rom_dir);

    DetectedRomInventory inv;
    for (const auto& arc : pool.archives) {
        inv.scanned_archives.push_back(arc.label);
    }

    for (GameVersion v : {GameVersion::V102, GameVersion::V101, GameVersion::V100}) {
        if (pool.has_rom_spec(get_program_rom_spec(v))) {
            inv.versions.push_back(v);
        }
    }
    for (GameRegion r : {GameRegion::World, GameRegion::Japan, GameRegion::HongKong,
                         GameRegion::Korea, GameRegion::Taiwan, GameRegion::China}) {
        if (pool.has_rom_spec(get_region_prot_rom_spec(r))) {
            inv.regions.push_back(r);
        }
    }
    for (PgmBiosVersion b : {PgmBiosVersion::V2, PgmBiosVersion::V1}) {
        if (pool.has_rom_spec(get_bios_cpu_rom_spec(b))) {
            inv.bios_versions.push_back(b);
        }
    }
    return inv;
}

LoadedRomSet load_and_verify_roms(const LoadOptions& options) {
    LoadedRomSet result;
    ArchivePool pool;
    pool.init(options.rom_dir);

    // Build inventory
    for (const auto& arc : pool.archives) {
        result.inventory.scanned_archives.push_back(arc.label);
    }
    for (GameVersion v : {GameVersion::V102, GameVersion::V101, GameVersion::V100}) {
        if (pool.has_rom_spec(get_program_rom_spec(v))) {
            result.inventory.versions.push_back(v);
        }
    }
    for (GameRegion r : {GameRegion::World, GameRegion::Japan, GameRegion::HongKong,
                         GameRegion::Korea, GameRegion::Taiwan, GameRegion::China}) {
        if (pool.has_rom_spec(get_region_prot_rom_spec(r))) {
            result.inventory.regions.push_back(r);
        }
    }
    for (PgmBiosVersion b : {PgmBiosVersion::V2, PgmBiosVersion::V1}) {
        if (pool.has_rom_spec(get_bios_cpu_rom_spec(b))) {
            result.inventory.bios_versions.push_back(b);
        }
    }

    // Resolve version, region, and BIOS
    if (options.requested_version.has_value()) {
        result.version = *options.requested_version;
    } else if (!result.inventory.versions.empty()) {
        result.version = result.inventory.versions.front(); // Highest detected (102 -> 101 -> 100)
    } else {
        result.version = GameVersion::V102;
    }

    if (options.requested_region.has_value()) {
        result.region = *options.requested_region;
    } else if (!result.inventory.regions.empty()) {
        result.region = result.inventory.regions.front(); // World preferred
    } else {
        result.region = GameRegion::World;
    }

    if (options.requested_bios.has_value()) {
        result.bios_version = *options.requested_bios;
    } else if (!result.inventory.bios_versions.empty()) {
        result.bios_version = result.inventory.bios_versions.front(); // V2 preferred, V1 fallback
    } else {
        result.bios_version = PgmBiosVersion::V2;
    }

    const auto& set_spec = get_game_set(result.version, result.region);
    result.set_name = set_spec.mame_set_name;
    result.title = set_spec.title;

    // Allocate hardware memory regions
    result.maincpu.assign(kMainCpuRegionSize, 0);
    result.igs023_tiles.assign(kIgs023TileSize, 0);
    result.igs023_sprcol.assign(kIgs023SprColSize / 2, 0xFFFFu);
    result.igs023_sprmask.assign(kIgs023SprMaskSize / 2, 0xFFFFu);
    result.ics2115_audio.assign(kIcs2115AudioSize, 0);
    result.prot_arm_int.assign(kProtArmIntSize, 0);
    result.prot_arm_ext.assign(kProtArmExtSize, 0);

    const auto manifest = build_rom_manifest(result.version, result.region, result.bios_version);
    result.reports.reserve(manifest.size());

    bool all_ok = true;
    bool bios_ok = true;
    bool gfx_ok = true;

    for (const auto& spec : manifest) {
        RomFileReport rep;
        rep.spec = spec;

        std::vector<uint8_t> raw;
        std::string source;
        std::string err;
        bool crc_fallback = false;

        if (!pool.load_rom(spec, raw, source, crc_fallback, err)) {
            rep.source_location = source;
            if (!err.empty()) {
                rep.status = RomVerifyStatus::ReadError;
                rep.error_detail = err;
            } else {
                rep.status = RomVerifyStatus::Missing;
            }
            all_ok = false;
            if (spec.is_bios) bios_ok = false;
            if (spec.region == RomMemoryRegion::Igs023Tile ||
                spec.region == RomMemoryRegion::Igs023SprCol ||
                spec.region == RomMemoryRegion::Igs023SprMask) {
                gfx_ok = false;
            }
            result.reports.push_back(std::move(rep));
            continue;
        }

        rep.source_location = source;
        rep.matched_by_crc_fallback = crc_fallback;
        rep.actual_size = static_cast<uint32_t>(raw.size());
        rep.actual_crc32 = crc32_compute(raw.data(), raw.size());

        if (rep.actual_size != spec.size) {
            rep.status = RomVerifyStatus::SizeMismatch;
            all_ok = false;
            if (spec.is_bios) bios_ok = false;
        } else if (rep.actual_crc32 != spec.crc32) {
            rep.status = RomVerifyStatus::CrcMismatch;
            all_ok = false;
            if (spec.is_bios) bios_ok = false;
        } else {
            rep.status = RomVerifyStatus::Ok;
        }

        if (rep.status == RomVerifyStatus::Ok ||
            (options.allow_crc_mismatch && rep.status == RomVerifyStatus::CrcMismatch)) {
            place_rom_bytes(result, spec, raw);
        } else if (spec.region == RomMemoryRegion::Igs023Tile ||
                   spec.region == RomMemoryRegion::Igs023SprCol ||
                   spec.region == RomMemoryRegion::Igs023SprMask) {
            gfx_ok = false;
        }

        result.reports.push_back(std::move(rep));
    }

    result.all_required_ok = all_ok;
    result.bios_ok = bios_ok;
    result.graphics_ok = gfx_ok;

    // Extract 68000 reset vectors (BIOS @ 0x000000) & cart header info (@ 0x100000)
    if (result.maincpu.size() >= 0x100100) {
        result.bios_initial_ssp = rd_be32(result.maincpu.data() + 0x000000);
        result.bios_initial_pc  = rd_be32(result.maincpu.data() + 0x000004);
        result.cart_vector_0    = rd_be32(result.maincpu.data() + 0x100000);
        result.cart_vector_1    = rd_be32(result.maincpu.data() + 0x100004);
        result.cart_header_ascii = extract_printable_ascii(result.maincpu.data() + 0x100000, 0x80);
    }

    return result;
}

std::string format_verification_report(const LoadedRomSet& loaded) {
    std::ostringstream oss;
    oss << "================================================================================\n";
    oss << " DoDonPachi II: Bee Storm (IGS PGM) - ROM Loader & CRC32 Verification Report\n";
    oss << "================================================================================\n";
    oss << " Selected Set : " << loaded.set_name << " - " << loaded.title << "\n";
    oss << " Version      : ver. " << version_to_string(loaded.version)
        << "   Region: " << region_to_string(loaded.region)
        << " (" << region_to_short_code(loaded.region) << ")"
        << "   BIOS: " << bios_to_string(loaded.bios_version) << "\n";

    oss << " Detected Ver : ";
    if (loaded.inventory.versions.empty()) {
        oss << "(none)";
    } else {
        for (size_t i = 0; i < loaded.inventory.versions.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << "v" << version_to_string(loaded.inventory.versions[i]);
        }
    }
    oss << "   Detected Regions: ";
    if (loaded.inventory.regions.empty()) {
        oss << "(none)";
    } else {
        for (size_t i = 0; i < loaded.inventory.regions.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << region_to_string(loaded.inventory.regions[i]);
        }
    }
    oss << "\n";

    oss << " Archives     : ";
    if (loaded.inventory.scanned_archives.empty()) {
        oss << "(none - loose files only)";
    } else {
        for (size_t i = 0; i < loaded.inventory.scanned_archives.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << loaded.inventory.scanned_archives[i];
        }
    }
    oss << "\n--------------------------------------------------------------------------------\n";
    oss << " STATUS          FILENAME                    REGION          SIZE       CRC32\n";
    oss << "--------------------------------------------------------------------------------\n";

    for (const auto& r : loaded.reports) {
        char line[256];
        std::string crc_info;
        if (r.status == RomVerifyStatus::Ok) {
            crc_info = crc32_to_hex(r.actual_crc32);
        } else if (r.status == RomVerifyStatus::Missing) {
            crc_info = "expected " + crc32_to_hex(r.spec.crc32);
        } else {
            crc_info = crc32_to_hex(r.actual_crc32) + " (exp " + crc32_to_hex(r.spec.crc32) + ")";
        }

        std::snprintf(line, sizeof(line), " [%-13s] %-27s %-14s %8uB  %s",
                      verify_status_to_string(r.status),
                      r.spec.filename,
                      memory_region_to_string(r.spec.region),
                      r.status == RomVerifyStatus::Missing ? r.spec.size : r.actual_size,
                      crc_info.c_str());
        oss << line;
        if (!r.source_location.empty()) {
            oss << "  <- " << r.source_location;
        }
        if (r.matched_by_crc_fallback) {
            oss << " [CRC-match]";
        }
        if (!r.error_detail.empty()) {
            oss << " (" << r.error_detail << ")";
        }
        oss << "\n";
    }

    oss << "--------------------------------------------------------------------------------\n";
    char vec_buf[160];
    std::snprintf(vec_buf, sizeof(vec_buf),
                  " 68000 BIOS Vectors : SSP = 0x%08X   PC = 0x%08X\n"
                  " 68000 Cart Header  : [0x100000] = 0x%08X  [0x100004] = 0x%08X\n",
                  loaded.bios_initial_ssp, loaded.bios_initial_pc,
                  loaded.cart_vector_0, loaded.cart_vector_1);
    oss << vec_buf;
    if (!loaded.cart_header_ascii.empty()) {
        oss << " Cart ASCII String  : \"" << loaded.cart_header_ascii.substr(0, 60) << "\"\n";
    }
    oss << " Overall Status     : "
        << (loaded.all_required_ok ? "ALL ROMS VERIFIED OK" : "INCOMPLETE / VERIFICATION ERRORS")
        << "\n";
    oss << "================================================================================\n";
    return oss.str();
}

} // namespace ddp2
