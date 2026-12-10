#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

struct ZipEntryInfo {
    std::string name;             // Path inside archive
    std::string basename;         // Filename portion (after last '/')
    uint16_t compression_method = 0; // 0 = Stored, 8 = Deflate
    uint32_t crc32 = 0;
    uint64_t compressed_size = 0;
    uint64_t uncompressed_size = 0;
    uint64_t local_header_offset = 0;
};

/// Self-contained, dependency-free ZIP archive reader supporting:
/// - Standard ZIP32 and ZIP64 End of Central Directory
/// - Method 0 (STORED) and Method 8 (DEFLATE, RFC 1951)
/// - Case-insensitive filename lookup and CRC32 lookup
class ZipReader {
public:
    ZipReader() = default;

    /// Open a ZIP archive and parse its Central Directory.
    bool open(const std::filesystem::path& path, std::string* err_out = nullptr);

    bool is_open() const { return !entries_.empty() || opened_; }
    const std::filesystem::path& path() const { return path_; }
    const std::vector<ZipEntryInfo>& entries() const { return entries_; }

    /// Find entry index by filename (case-insensitive, matches basename or full path).
    /// Returns -1 if not found.
    int find_by_name(const std::string& filename) const;

    /// Find entry index by header CRC32 (and optionally uncompressed size).
    /// Returns -1 if not found.
    int find_by_crc(uint32_t crc32, uint64_t expected_size = 0) const;

    /// Extract entry data into `out_data`, verifying uncompressed size and CRC32.
    bool extract(size_t entry_index, std::vector<uint8_t>& out_data, std::string* err_out = nullptr) const;

private:
    std::filesystem::path path_;
    std::vector<ZipEntryInfo> entries_;
    bool opened_ = false;
};

/// Raw RFC 1951 DEFLATE decompression (exposed for direct unit testing).
bool inflate_raw(const uint8_t* src, size_t src_size,
                 std::vector<uint8_t>& dst, size_t expected_size,
                 std::string* err_out = nullptr);

} // namespace ddp2
