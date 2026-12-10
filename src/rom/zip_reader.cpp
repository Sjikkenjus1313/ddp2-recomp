#include "ddp2/zip_reader.h"
#include "ddp2/crc32.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>

namespace ddp2 {

namespace {

inline uint16_t rd_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t rd_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t rd_le64(const uint8_t* p) {
    return static_cast<uint64_t>(rd_le32(p))
         | (static_cast<uint64_t>(rd_le32(p + 4)) << 32);
}

std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string extract_basename(const std::string& name) {
    const auto pos = name.find_last_of("/\\");
    return (pos == std::string::npos) ? name : name.substr(pos + 1);
}

// ============================================================================
// RFC 1951 Raw DEFLATE Inflater
// ============================================================================

struct BitReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    uint64_t bit_buf = 0;
    int bit_cnt = 0;

    bool ensure(int n) {
        while (bit_cnt < n) {
            if (pos >= size) {
                return false;
            }
            bit_buf |= static_cast<uint64_t>(data[pos++]) << bit_cnt;
            bit_cnt += 8;
        }
        return true;
    }

    bool read_bits(int n, uint32_t& out) {
        if (n == 0) {
            out = 0;
            return true;
        }
        if (!ensure(n)) {
            return false;
        }
        out = static_cast<uint32_t>(bit_buf & ((1ULL << n) - 1ULL));
        bit_buf >>= n;
        bit_cnt -= n;
        return true;
    }

    void align_byte() {
        const int discard = bit_cnt & 7;
        bit_buf >>= discard;
        bit_cnt -= discard;
    }

    bool read_aligned_bytes(uint8_t* dst, size_t n) {
        align_byte();
        while (n > 0 && bit_cnt >= 8) {
            *dst++ = static_cast<uint8_t>(bit_buf & 0xFFu);
            bit_buf >>= 8;
            bit_cnt -= 8;
            --n;
        }
        if (n > 0) {
            if (pos + n > size) {
                return false;
            }
            std::memcpy(dst, data + pos, n);
            pos += n;
        }
        return true;
    }
};

struct HuffmanTree {
    static constexpr int kMaxBits = 15;
    static constexpr int kMaxSymbols = 288;

    std::array<uint16_t, kMaxBits + 1> count{};
    std::array<uint16_t, kMaxSymbols> symbols{};
    int max_len = 0;

    bool build(const uint8_t* lengths, int num_symbols) {
        count.fill(0);
        max_len = 0;
        for (int i = 0; i < num_symbols; ++i) {
            const int len = lengths[i];
            if (len > kMaxBits) {
                return false;
            }
            if (len > 0) {
                count[len]++;
                if (len > max_len) {
                    max_len = len;
                }
            }
        }
        if (max_len == 0) {
            return true;
        }

        // Check for oversubscribed tree
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0) {
                return false;
            }
        }

        std::array<uint16_t, kMaxBits + 1> offsets{};
        uint16_t sum = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            offsets[len] = sum;
            sum = static_cast<uint16_t>(sum + count[len]);
        }

        for (int sym = 0; sym < num_symbols; ++sym) {
            const int len = lengths[sym];
            if (len > 0) {
                symbols[offsets[len]++] = static_cast<uint16_t>(sym);
            }
        }
        return true;
    }

    bool decode(BitReader& br, uint16_t& out_sym) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= max_len; ++len) {
            uint32_t bit = 0;
            if (!br.read_bits(1, bit)) {
                return false;
            }
            code |= static_cast<int>(bit);
            const int cnt = count[len];
            if (code - cnt < first) {
                out_sym = symbols[index + (code - first)];
                return true;
            }
            index += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return false;
    }
};

bool build_fixed_trees(HuffmanTree& litlen, HuffmanTree& dist) {
    std::array<uint8_t, 288> ll{};
    for (int i = 0; i <= 143; ++i)   ll[i] = 8;
    for (int i = 144; i <= 255; ++i) ll[i] = 9;
    for (int i = 256; i <= 279; ++i) ll[i] = 7;
    for (int i = 280; i <= 287; ++i) ll[i] = 8;

    std::array<uint8_t, 32> dl{};
    dl.fill(5);

    return litlen.build(ll.data(), 288) && dist.build(dl.data(), 32);
}

bool decode_dynamic_trees(BitReader& br, HuffmanTree& litlen, HuffmanTree& dist) {
    uint32_t hlit_raw = 0, hdist_raw = 0, hclen_raw = 0;
    if (!br.read_bits(5, hlit_raw) || !br.read_bits(5, hdist_raw) || !br.read_bits(4, hclen_raw)) {
        return false;
    }
    const int hlit = static_cast<int>(hlit_raw) + 257;
    const int hdist = static_cast<int>(hdist_raw) + 1;
    const int hclen = static_cast<int>(hclen_raw) + 4;
    if (hlit > 286 || hdist > 30) {
        return false;
    }

    static constexpr int kOrder[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    std::array<uint8_t, 19> cl_lengths{};
    for (int i = 0; i < hclen; ++i) {
        uint32_t v = 0;
        if (!br.read_bits(3, v)) {
            return false;
        }
        cl_lengths[kOrder[i]] = static_cast<uint8_t>(v);
    }

    HuffmanTree cl_tree;
    if (!cl_tree.build(cl_lengths.data(), 19)) {
        return false;
    }

    std::array<uint8_t, 286 + 32> lengths{};
    const int total = hlit + hdist;
    int idx = 0;
    while (idx < total) {
        uint16_t sym = 0;
        if (!cl_tree.decode(br, sym)) {
            return false;
        }
        if (sym < 16) {
            lengths[idx++] = static_cast<uint8_t>(sym);
        } else if (sym == 16) {
            if (idx == 0) return false;
            uint32_t rep = 0;
            if (!br.read_bits(2, rep)) return false;
            rep += 3;
            const uint8_t prev = lengths[idx - 1];
            if (idx + static_cast<int>(rep) > total) return false;
            for (uint32_t r = 0; r < rep; ++r) lengths[idx++] = prev;
        } else if (sym == 17) {
            uint32_t rep = 0;
            if (!br.read_bits(3, rep)) return false;
            rep += 3;
            if (idx + static_cast<int>(rep) > total) return false;
            for (uint32_t r = 0; r < rep; ++r) lengths[idx++] = 0;
        } else if (sym == 18) {
            uint32_t rep = 0;
            if (!br.read_bits(7, rep)) return false;
            rep += 11;
            if (idx + static_cast<int>(rep) > total) return false;
            for (uint32_t r = 0; r < rep; ++r) lengths[idx++] = 0;
        } else {
            return false;
        }
    }

    return litlen.build(lengths.data(), hlit) && dist.build(lengths.data() + hlit, hdist);
}

bool decode_huffman_block(BitReader& br, const HuffmanTree& litlen, const HuffmanTree& dist,
                          std::vector<uint8_t>& dst) {
    static constexpr uint16_t kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr uint8_t kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr uint16_t kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
        8193, 12289, 16385, 24577
    };
    static constexpr uint8_t kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        uint16_t sym = 0;
        if (!litlen.decode(br, sym)) {
            return false;
        }
        if (sym < 256) {
            dst.push_back(static_cast<uint8_t>(sym));
        } else if (sym == 256) {
            return true;
        } else if (sym <= 285) {
            const int len_idx = sym - 257;
            uint32_t extra = 0;
            if (!br.read_bits(kLenExtra[len_idx], extra)) {
                return false;
            }
            const size_t length = kLenBase[len_idx] + extra;

            uint16_t dsym = 0;
            if (!dist.decode(br, dsym) || dsym >= 30) {
                return false;
            }
            uint32_t dextra = 0;
            if (!br.read_bits(kDistExtra[dsym], dextra)) {
                return false;
            }
            const size_t distance = kDistBase[dsym] + dextra;
            if (distance == 0 || distance > dst.size()) {
                return false;
            }

            const size_t start = dst.size() - distance;
            dst.reserve(dst.size() + length);
            for (size_t i = 0; i < length; ++i) {
                dst.push_back(dst[start + i]);
            }
        } else {
            return false;
        }
    }
}

} // namespace

bool inflate_raw(const uint8_t* src, size_t src_size,
                 std::vector<uint8_t>& dst, size_t expected_size,
                 std::string* err_out) {
    dst.clear();
    if (expected_size > 0 && expected_size <= (256u * 1024u * 1024u)) {
        dst.reserve(expected_size);
    }

    BitReader br;
    br.data = src;
    br.size = src_size;

    HuffmanTree fixed_litlen, fixed_dist;
    bool fixed_built = false;

    uint32_t bfinal = 0;
    do {
        uint32_t btype = 0;
        if (!br.read_bits(1, bfinal) || !br.read_bits(2, btype)) {
            if (err_out) *err_out = "DEFLATE: truncated block header";
            return false;
        }

        if (btype == 0) {
            // Stored (uncompressed) block
            uint8_t hdr[4];
            if (!br.read_aligned_bytes(hdr, 4)) {
                if (err_out) *err_out = "DEFLATE: truncated stored block header";
                return false;
            }
            const uint16_t len = rd_le16(hdr);
            const uint16_t nlen = rd_le16(hdr + 2);
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) {
                if (err_out) *err_out = "DEFLATE: stored block length complement mismatch";
                return false;
            }
            const size_t old_size = dst.size();
            dst.resize(old_size + len);
            if (len > 0 && !br.read_aligned_bytes(dst.data() + old_size, len)) {
                if (err_out) *err_out = "DEFLATE: truncated stored block payload";
                return false;
            }
        } else if (btype == 1) {
            // Fixed Huffman block
            if (!fixed_built) {
                build_fixed_trees(fixed_litlen, fixed_dist);
                fixed_built = true;
            }
            if (!decode_huffman_block(br, fixed_litlen, fixed_dist, dst)) {
                if (err_out) *err_out = "DEFLATE: failed decoding fixed Huffman block";
                return false;
            }
        } else if (btype == 2) {
            // Dynamic Huffman block
            HuffmanTree dyn_litlen, dyn_dist;
            if (!decode_dynamic_trees(br, dyn_litlen, dyn_dist)) {
                if (err_out) *err_out = "DEFLATE: invalid dynamic Huffman tables";
                return false;
            }
            if (!decode_huffman_block(br, dyn_litlen, dyn_dist, dst)) {
                if (err_out) *err_out = "DEFLATE: failed decoding dynamic Huffman block";
                return false;
            }
        } else {
            if (err_out) *err_out = "DEFLATE: reserved block type 3";
            return false;
        }
    } while (!bfinal);

    return true;
}

// ============================================================================
// ZIP Archive Reader
// ============================================================================

bool ZipReader::open(const std::filesystem::path& path, std::string* err_out) {
    path_ = path;
    entries_.clear();
    opened_ = false;

    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) {
        if (err_out) *err_out = "Failed to open ZIP file: " + path.string();
        return false;
    }

    const std::streamoff file_size_off = f.tellg();
    if (file_size_off < 22) {
        if (err_out) *err_out = "File too small to be a ZIP archive";
        return false;
    }
    const uint64_t file_size = static_cast<uint64_t>(file_size_off);

    // Search for End of Central Directory (EOCD: 0x06054b50) within trailing 65KB+22
    const uint64_t search_len = std::min<uint64_t>(file_size, 65535u + 22u);
    std::vector<uint8_t> tail(static_cast<size_t>(search_len));
    f.seekg(static_cast<std::streamoff>(file_size - search_len), std::ios::beg);
    if (!f.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(search_len))) {
        if (err_out) *err_out = "Failed to read ZIP tail";
        return false;
    }

    int64_t eocd_rel = -1;
    for (int64_t i = static_cast<int64_t>(search_len) - 22; i >= 0; --i) {
        if (rd_le32(tail.data() + i) == 0x06054b50u) {
            const uint16_t comment_len = rd_le16(tail.data() + i + 20);
            if (static_cast<uint64_t>(i + 22 + comment_len) == search_len) {
                eocd_rel = i;
                break;
            }
        }
    }
    if (eocd_rel < 0) {
        if (err_out) *err_out = "ZIP End of Central Directory not found";
        return false;
    }

    const uint8_t* eocd = tail.data() + eocd_rel;
    uint64_t cd_entries = rd_le16(eocd + 10);
    uint64_t cd_size = rd_le32(eocd + 12);
    uint64_t cd_offset = rd_le32(eocd + 16);

    // Check for ZIP64 EOCD Locator immediately preceding EOCD
    if ((cd_entries == 0xFFFFu || cd_size == 0xFFFFFFFFu || cd_offset == 0xFFFFFFFFu) && eocd_rel >= 20) {
        const uint8_t* loc = eocd - 20;
        if (rd_le32(loc) == 0x07064b50u) {
            const uint64_t z64_eocd_off = rd_le64(loc + 8);
            if (z64_eocd_off + 56 <= file_size) {
                uint8_t z64[56];
                f.seekg(static_cast<std::streamoff>(z64_eocd_off), std::ios::beg);
                if (f.read(reinterpret_cast<char*>(z64), 56) && rd_le32(z64) == 0x06064b50u) {
                    cd_entries = rd_le64(z64 + 32);
                    cd_size = rd_le64(z64 + 40);
                    cd_offset = rd_le64(z64 + 48);
                }
            }
        }
    }

    if (cd_offset + cd_size > file_size) {
        if (err_out) *err_out = "ZIP Central Directory exceeds file size";
        return false;
    }

    std::vector<uint8_t> cd(static_cast<size_t>(cd_size));
    f.seekg(static_cast<std::streamoff>(cd_offset), std::ios::beg);
    if (cd_size > 0 && !f.read(reinterpret_cast<char*>(cd.data()), static_cast<std::streamsize>(cd_size))) {
        if (err_out) *err_out = "Failed to read ZIP Central Directory";
        return false;
    }

    entries_.reserve(static_cast<size_t>(std::min<uint64_t>(cd_entries, 4096u)));

    size_t off = 0;
    for (uint64_t i = 0; i < cd_entries && off + 46 <= cd.size(); ++i) {
        const uint8_t* p = cd.data() + off;
        if (rd_le32(p) != 0x02014b50u) {
            break;
        }
        const uint16_t method = rd_le16(p + 10);
        const uint32_t crc = rd_le32(p + 16);
        uint64_t comp_size = rd_le32(p + 20);
        uint64_t uncomp_size = rd_le32(p + 24);
        const uint16_t name_len = rd_le16(p + 28);
        const uint16_t extra_len = rd_le16(p + 30);
        const uint16_t comment_len = rd_le16(p + 32);
        uint64_t lfh_offset = rd_le32(p + 42);

        if (off + 46 + name_len + extra_len + comment_len > cd.size()) {
            break;
        }

        std::string name(reinterpret_cast<const char*>(p + 46), name_len);

        // Parse ZIP64 extended information extra field (tag 0x0001) if needed
        if (comp_size == 0xFFFFFFFFu || uncomp_size == 0xFFFFFFFFu || lfh_offset == 0xFFFFFFFFu) {
            const uint8_t* ex = p + 46 + name_len;
            size_t ex_pos = 0;
            while (ex_pos + 4 <= extra_len) {
                const uint16_t tag = rd_le16(ex + ex_pos);
                const uint16_t sz = rd_le16(ex + ex_pos + 2);
                ex_pos += 4;
                if (ex_pos + sz > extra_len) break;
                if (tag == 0x0001u) {
                    size_t zpos = 0;
                    if (uncomp_size == 0xFFFFFFFFu && zpos + 8 <= sz) {
                        uncomp_size = rd_le64(ex + ex_pos + zpos);
                        zpos += 8;
                    }
                    if (comp_size == 0xFFFFFFFFu && zpos + 8 <= sz) {
                        comp_size = rd_le64(ex + ex_pos + zpos);
                        zpos += 8;
                    }
                    if (lfh_offset == 0xFFFFFFFFu && zpos + 8 <= sz) {
                        lfh_offset = rd_le64(ex + ex_pos + zpos);
                        zpos += 8;
                    }
                    break;
                }
                ex_pos += sz;
            }
        }

        ZipEntryInfo info;
        info.name = std::move(name);
        info.basename = extract_basename(info.name);
        info.compression_method = method;
        info.crc32 = crc;
        info.compressed_size = comp_size;
        info.uncompressed_size = uncomp_size;
        info.local_header_offset = lfh_offset;
        entries_.push_back(std::move(info));

        off += 46 + name_len + extra_len + comment_len;
    }

    opened_ = true;
    return true;
}

int ZipReader::find_by_name(const std::string& filename) const {
    const std::string target = to_lower_ascii(filename);
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (to_lower_ascii(entries_[i].name) == target ||
            to_lower_ascii(entries_[i].basename) == target) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int ZipReader::find_by_crc(uint32_t crc32, uint64_t expected_size) const {
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].crc32 == crc32 &&
            (expected_size == 0 || entries_[i].uncompressed_size == expected_size)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ZipReader::extract(size_t entry_index, std::vector<uint8_t>& out_data, std::string* err_out) const {
    if (entry_index >= entries_.size()) {
        if (err_out) *err_out = "ZIP entry index out of bounds";
        return false;
    }

    const auto& entry = entries_[entry_index];
    std::ifstream f(path_, std::ios::binary);
    if (!f) {
        if (err_out) *err_out = "Failed to reopen ZIP file";
        return false;
    }

    uint8_t lfh[30];
    f.seekg(static_cast<std::streamoff>(entry.local_header_offset), std::ios::beg);
    if (!f.read(reinterpret_cast<char*>(lfh), 30) || rd_le32(lfh) != 0x04034b50u) {
        if (err_out) *err_out = "Invalid ZIP Local File Header for " + entry.name;
        return false;
    }

    const uint16_t name_len = rd_le16(lfh + 26);
    const uint16_t extra_len = rd_le16(lfh + 28);
    const uint64_t data_offset = entry.local_header_offset + 30 + name_len + extra_len;

    f.seekg(static_cast<std::streamoff>(data_offset), std::ios::beg);

    if (entry.compression_method == 0) {
        // STORED
        out_data.resize(static_cast<size_t>(entry.uncompressed_size));
        if (!out_data.empty() &&
            !f.read(reinterpret_cast<char*>(out_data.data()), static_cast<std::streamsize>(out_data.size()))) {
            if (err_out) *err_out = "Truncated STORED entry: " + entry.name;
            return false;
        }
    } else if (entry.compression_method == 8) {
        // DEFLATE
        std::vector<uint8_t> comp(static_cast<size_t>(entry.compressed_size));
        if (!comp.empty() &&
            !f.read(reinterpret_cast<char*>(comp.data()), static_cast<std::streamsize>(comp.size()))) {
            if (err_out) *err_out = "Truncated DEFLATE entry: " + entry.name;
            return false;
        }
        if (!inflate_raw(comp.data(), comp.size(), out_data,
                         static_cast<size_t>(entry.uncompressed_size), err_out)) {
            return false;
        }
    } else {
        if (err_out) {
            *err_out = "Unsupported ZIP compression method " + std::to_string(entry.compression_method)
                     + " for " + entry.name;
        }
        return false;
    }

    if (out_data.size() != entry.uncompressed_size) {
        if (err_out) {
            *err_out = "Decompressed size mismatch for " + entry.name;
        }
        return false;
    }

    const uint32_t actual_crc = crc32_compute(out_data.data(), out_data.size());
    if (actual_crc != entry.crc32) {
        if (err_out) {
            *err_out = "ZIP archive CRC mismatch for " + entry.name + " (got "
                     + crc32_to_hex(actual_crc) + ", header " + crc32_to_hex(entry.crc32) + ")";
        }
        return false;
    }

    return true;
}

} // namespace ddp2
