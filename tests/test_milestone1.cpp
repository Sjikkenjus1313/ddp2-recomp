#include "ddp2/crc32.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/rom_loader.h"
#include "ddp2/rom_manifest.h"
#include "ddp2/zip_reader.h"

#include <cstdio>
#include <cstring>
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

void test_crc32() {
    // Standard IEEE 802.3 CRC32 check value: "123456789" -> 0xCBF43926
    const char* vec = "123456789";
    const uint32_t c = ddp2::crc32_compute(reinterpret_cast<const uint8_t*>(vec), 9);
    CHECK(c == 0xCBF43926u, "Standard CRC32 test vector mismatch");
    CHECK(ddp2::crc32_to_hex(c) == "cbf43926", "crc32_to_hex formatting mismatch");

    // Incremental update matches single-shot
    uint32_t inc = ddp2::crc32_update(0, reinterpret_cast<const uint8_t*>(vec), 4);
    inc = ddp2::crc32_update(inc, reinterpret_cast<const uint8_t*>(vec + 4), 5);
    CHECK(inc == c, "Incremental CRC32 update mismatch");

    // Empty input -> 0x00000000
    CHECK(ddp2::crc32_compute(nullptr, 0) == 0u, "Empty CRC32 should be 0");
}

void test_rom_manifest() {
    // Verify 3 versions x 6 regions = 18 sets
    CHECK(ddp2::get_all_game_sets().size() == 18, "Expected 18 DDP2 MAME sets");

    // Verify ver. 102 World ROM hashes match MAME 0.289 exactly
    const auto m102w = ddp2::build_rom_manifest(
        ddp2::GameVersion::V102, ddp2::GameRegion::World, ddp2::PgmBiosVersion::V2);
    CHECK(m102w.size() == 11, "Expected 11 ROM entries in manifest");

    auto find_crc = [&](const char* name) -> uint32_t {
        for (const auto& e : m102w) {
            if (std::strcmp(e.filename, name) == 0) return e.crc32;
        }
        return 0;
    };
    CHECK(find_crc("pgm_p02s.u20")          == 0x78c15fa2u, "pgm_p02s.u20 CRC mismatch");
    CHECK(find_crc("pgm_t01s.rom")          == 0x1a7123a0u, "pgm_t01s.rom CRC mismatch");
    CHECK(find_crc("pgm_m01s.rom")          == 0x45ae7159u, "pgm_m01s.rom CRC mismatch");
    CHECK(find_crc("v102.u8")               == 0x5a9ea040u, "v102.u8 CRC mismatch");
    CHECK(find_crc("ddp2_igs027a_world.bin")== 0x3654e20bu, "ddp2_igs027a_world.bin CRC mismatch");
    CHECK(find_crc("v100_210.u23")          == 0x06c3dd29u, "v100_210.u23 CRC mismatch");
    CHECK(find_crc("pgm_t1300.u21")         == 0xe748f0cbu, "pgm_t1300.u21 CRC mismatch");
    CHECK(find_crc("pgm_a1300.u1")          == 0xfc87a405u, "pgm_a1300.u1 CRC mismatch");
    CHECK(find_crc("pgm_a1301.u2")          == 0x0c8520dau, "pgm_a1301.u2 CRC mismatch");
    CHECK(find_crc("pgm_b1300.u7")          == 0xef646604u, "pgm_b1300.u7 CRC mismatch");
    CHECK(find_crc("pgm_m1300.u5")          == 0x82d4015du, "pgm_m1300.u5 CRC mismatch");

    // Verify V100 / V101 program CRCs & all 6 region CRCs
    CHECK(ddp2::get_program_rom_spec(ddp2::GameVersion::V100).crc32 == 0x0c8aa8eau, "v100 CRC");
    CHECK(ddp2::get_program_rom_spec(ddp2::GameVersion::V101).crc32 == 0x5e5786fdu, "v101 CRC");
    CHECK(ddp2::get_region_prot_rom_spec(ddp2::GameRegion::China).crc32    == 0x8c566319u, "China prot CRC");
    CHECK(ddp2::get_region_prot_rom_spec(ddp2::GameRegion::Taiwan).crc32   == 0x1dd34bdcu, "Taiwan prot CRC");
    CHECK(ddp2::get_region_prot_rom_spec(ddp2::GameRegion::Japan).crc32    == 0x742d34d2u, "Japan prot CRC");
    CHECK(ddp2::get_region_prot_rom_spec(ddp2::GameRegion::Korea).crc32    == 0xe5a81c17u, "Korea prot CRC");
    CHECK(ddp2::get_region_prot_rom_spec(ddp2::GameRegion::HongKong).crc32 == 0xa7d1caceu, "HK prot CRC");
    CHECK(ddp2::get_bios_cpu_rom_spec(ddp2::PgmBiosVersion::V1).crc32      == 0xe42b166eu, "BIOS v1 CRC");
}

void test_inflate_stored_and_fixed() {
    // 1. Raw DEFLATE stored block for "Hello PGM!" (10 bytes)
    const uint8_t stored_block[] = {
        0x01,       // BFINAL=1, BTYPE=00 (stored)
        0x0A, 0x00, // LEN = 10
        0xF5, 0xFF, // NLEN = ~10
        'H','e','l','l','o',' ','P','G','M','!'
    };
    std::vector<uint8_t> out;
    std::string err;
    CHECK(ddp2::inflate_raw(stored_block, sizeof(stored_block), out, 10, &err), "Inflate stored failed: " + err);
    CHECK(out.size() == 10 && std::memcmp(out.data(), "Hello PGM!", 10) == 0, "Inflate stored content mismatch");

    // 2. Raw DEFLATE fixed-Huffman compressed "aaaaaaaaaa" (10 x 'a')
    // zlib.compress(b"aaaaaaaaaa")[2:-4] == 4b 4c 84 01 00
    const uint8_t fixed_a10[] = { 0x4B, 0x4C, 0x84, 0x01, 0x00 };
    CHECK(ddp2::inflate_raw(fixed_a10, sizeof(fixed_a10), out, 10, &err), "Inflate fixed Huffman failed: " + err);
    CHECK(out.size() == 10, "Inflate fixed Huffman size mismatch");
    for (uint8_t b : out) {
        CHECK(b == 'a', "Inflate fixed Huffman byte mismatch");
    }

    // 3. Raw DEFLATE dynamic-Huffman (BTYPE=2) compressed 873-byte string (CRC32 = 0xe08255a2)
    const uint8_t dyn_block[] = {
        0xED, 0x90, 0xDD, 0x52, 0x83, 0x30, 0x10, 0x85, 0x5F, 0x65, 0x1D, 0x7F, 0xA6, 0x15, 0x27, 0x93,
        0x04, 0xF9, 0xD1, 0x2B, 0xDB, 0xA2, 0x18, 0xB5, 0x8A, 0xA2, 0x56, 0xBD, 0x30, 0x03, 0x05, 0x29,
        0xDA, 0x10, 0xA4, 0x84, 0xAA, 0x4F, 0x2F, 0x34, 0x4E, 0x5F, 0xC0, 0xDB, 0x5E, 0x9D, 0xF3, 0xCD,
        0xEE, 0xCE, 0xEC, 0x39, 0x9E, 0xF4, 0x64, 0x11, 0x44, 0xD3, 0x59, 0x0E, 0x8C, 0x1D, 0xC3, 0x30,
        0x4D, 0x21, 0xAC, 0x65, 0x25, 0xA0, 0x37, 0x91, 0xD5, 0x3C, 0x39, 0x80, 0x26, 0xAD, 0x10, 0x10,
        0x4C, 0xFB, 0xC0, 0xFC, 0x10, 0x02, 0x7F, 0x0C, 0xB6, 0x8B, 0x31, 0x36, 0x5A, 0xC2, 0xD4, 0xD4,
        0xE2, 0x0C, 0x0C, 0x36, 0x0A, 0x29, 0x21, 0x16, 0x60, 0x42, 0xCD, 0x43, 0xCB, 0x76, 0xDC, 0x23,
        0x18, 0x0C, 0x47, 0xDE, 0xE9, 0x99, 0x7F, 0xCE, 0x2E, 0x2E, 0xAF, 0xC6, 0xD7, 0x37, 0xC1, 0xED,
        0x5D, 0x78, 0xFF, 0xF0, 0x38, 0x79, 0x7A, 0x7E, 0x81, 0x28, 0x9E, 0x26, 0xE9, 0x5B, 0x36, 0xCB,
        0xDF, 0x3F, 0xE6, 0xA2, 0x90, 0xE5, 0x67, 0xB5, 0xA8, 0x55, 0xB3, 0xFC, 0xFA, 0xFE, 0x81, 0xAD,
        0x93, 0xED, 0x9D, 0xDD, 0xD7, 0xBD, 0xFD, 0x5E, 0x9F, 0x1B, 0x50, 0x66, 0x82, 0x47, 0xC4, 0xC4,
        0x18, 0x29, 0xB2, 0x06, 0x82, 0x14, 0x5D, 0x41, 0xAC, 0x27, 0xCE, 0x0A, 0x6A, 0x0D, 0x54, 0xEF,
        0x09, 0x4D, 0x16, 0x34, 0xED, 0xEB, 0x48, 0xB9, 0x9D, 0x12, 0x4E, 0x6C, 0xF1, 0xE7, 0x31, 0x57,
        0xEE, 0xDA, 0x52, 0xD2, 0x1D, 0x9A, 0x90, 0x24, 0x25, 0xE5, 0x79, 0xB6, 0x68, 0x03, 0x45, 0x7C,
        0xD9, 0xC5, 0x47, 0x71, 0x5E, 0x80, 0xB7, 0xA9, 0x68, 0x53, 0xD1, 0xBF, 0x2B, 0xFA, 0x05
    };
    CHECK(ddp2::inflate_raw(dyn_block, sizeof(dyn_block), out, 873, &err), "Inflate dynamic Huffman failed: " + err);
    CHECK(out.size() == 873, "Inflate dynamic Huffman size mismatch");
    CHECK(ddp2::crc32_compute(out.data(), out.size()) == 0xe08255a2u, "Inflate dynamic Huffman CRC32 mismatch");
}

void write_le16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void write_le32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

/// Build a minimal valid ZIP archive with STORED entries for self-contained testing.
bool write_test_zip(const std::filesystem::path& path,
                    const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files) {
    std::vector<uint8_t> zip;
    struct CdRec {
        std::string name;
        uint32_t crc;
        uint32_t size;
        uint32_t lfh_off;
    };
    std::vector<CdRec> cds;

    for (const auto& [name, data] : files) {
        const uint32_t off = static_cast<uint32_t>(zip.size());
        const uint32_t crc = ddp2::crc32_compute(data.data(), data.size());
        const uint32_t sz = static_cast<uint32_t>(data.size());

        write_le32(zip, 0x04034b50u);
        write_le16(zip, 20); // version
        write_le16(zip, 0);  // flags
        write_le16(zip, 0);  // method: STORED
        write_le16(zip, 0);  // time
        write_le16(zip, 0);  // date
        write_le32(zip, crc);
        write_le32(zip, sz);
        write_le32(zip, sz);
        write_le16(zip, static_cast<uint16_t>(name.size()));
        write_le16(zip, 0);
        zip.insert(zip.end(), name.begin(), name.end());
        zip.insert(zip.end(), data.begin(), data.end());

        cds.push_back({name, crc, sz, off});
    }

    const uint32_t cd_off = static_cast<uint32_t>(zip.size());
    for (const auto& r : cds) {
        write_le32(zip, 0x02014b50u);
        write_le16(zip, 20);
        write_le16(zip, 20);
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le32(zip, r.crc);
        write_le32(zip, r.size);
        write_le32(zip, r.size);
        write_le16(zip, static_cast<uint16_t>(r.name.size()));
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le16(zip, 0);
        write_le32(zip, 0);
        write_le32(zip, r.lfh_off);
        zip.insert(zip.end(), r.name.begin(), r.name.end());
    }
    const uint32_t cd_size = static_cast<uint32_t>(zip.size()) - cd_off;

    write_le32(zip, 0x06054b50u);
    write_le16(zip, 0);
    write_le16(zip, 0);
    write_le16(zip, static_cast<uint16_t>(cds.size()));
    write_le16(zip, static_cast<uint16_t>(cds.size()));
    write_le32(zip, cd_size);
    write_le32(zip, cd_off);
    write_le16(zip, 0);

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(zip.data()), static_cast<std::streamsize>(zip.size()));
    return f.good();
}

void test_zip_reader_and_loader() {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "ddp2_m1_unit_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    // Build synthetic ddp2.zip with v102.u8 (with known 68K word-swapped bytes) & ddp2_igs027a_world.bin
    std::vector<uint8_t> fake_v102(0x200000, 0x00);
    // Store 0x12345678 in word-swapped ROM order -> [0x34, 0x12, 0x78, 0x56]
    fake_v102[0] = 0x34; fake_v102[1] = 0x12;
    fake_v102[2] = 0x78; fake_v102[3] = 0x56;

    std::vector<uint8_t> fake_prot(0x4000, 0xAA);
    const auto ddp2_zip = tmp_dir / "ddp2.zip";
    CHECK(write_test_zip(ddp2_zip, {{"v102.u8", fake_v102}, {"ddp2_igs027a_world.bin", fake_prot}}),
          "Failed creating synthetic ddp2.zip");

    ddp2::ZipReader zr;
    std::string err;
    CHECK(zr.open(ddp2_zip, &err), "ZipReader failed to open synthetic ZIP: " + err);
    CHECK(zr.entries().size() == 2, "Expected 2 entries in synthetic ZIP");
    const int idx = zr.find_by_name("V102.U8"); // case-insensitive check
    CHECK(idx >= 0, "Case-insensitive ZIP lookup failed");

    std::vector<uint8_t> extracted;
    CHECK(zr.extract(static_cast<size_t>(idx), extracted, &err), "ZIP extract failed: " + err);
    CHECK(extracted == fake_v102, "Extracted bytes differ from input");

    // Test ROM loader auto-detection & word-swap (with allow_crc_mismatch=true for synthetic data)
    ddp2::LoadOptions opts;
    opts.rom_dir = tmp_dir;
    opts.allow_crc_mismatch = true;
    const auto loaded = ddp2::load_and_verify_roms(opts);
    CHECK(loaded.version == ddp2::GameVersion::V102, "Auto-detected version should be V102");
    CHECK(loaded.region == ddp2::GameRegion::World, "Auto-detected region should be World");
    CHECK(!loaded.all_required_ok, "Synthetic ROMs must NOT falsely pass CRC verification");
    // Verify 16-bit word-swap placed 0x12345678 big-endian at maincpu[0x100000..0x100003]
    CHECK(loaded.cart_vector_0 == 0x12345678u, "68000 ROM_LOAD16_WORD_SWAP verification failed");

    std::filesystem::remove_all(tmp_dir, ec);
}

void test_igs023_tile_and_sprite_decoders() {
    // 1. Test 8x8 4bpp TX tile (packed LSB: low nibble = even x, high nibble = odd x)
    std::vector<uint8_t> tile_rom(0x1000, 0x00);
    // Tile 0, byte 0 = 0xA3 -> pixel(0,0) = 3, pixel(1,0) = 10
    tile_rom[0] = 0xA3u;
    // Tile 0, byte 1 = 0xF5 -> pixel(2,0) = 5, pixel(3,0) = 15 (transparent)
    tile_rom[1] = 0xF5u;
    uint8_t tx_out[64];
    ddp2::decode_tx_tile_8x8(tile_rom, 0, tx_out);
    CHECK(tx_out[0] == 3u,  "TX pixel 0 mismatch");
    CHECK(tx_out[1] == 10u, "TX pixel 1 mismatch");
    CHECK(tx_out[2] == 5u,  "TX pixel 2 mismatch");
    CHECK(tx_out[3] == 15u, "TX pixel 3 mismatch");

    // 2. Test 32x32 5bpp BG tile (reverse bits = LSB-first 5-bit stream)
    // Encode 8 known 5-bit pixels: p = {1, 2, 3, 4, 5, 6, 7, 31} into 5 bytes (40 bits LSB-first)
    const uint8_t expected_bg8[8] = {1, 2, 3, 4, 5, 6, 7, 31};
    uint64_t packed40 = 0;
    for (int i = 0; i < 8; ++i) {
        packed40 |= (static_cast<uint64_t>(expected_bg8[i]) << (i * 5));
    }
    for (int b = 0; b < 5; ++b) {
        tile_rom[ddp2::kBgTileBytes + b] = static_cast<uint8_t>((packed40 >> (b * 8)) & 0xFFu);
    }
    uint8_t bg_out[1024];
    ddp2::decode_bg_tile_32x32(tile_rom, 1, bg_out);
    for (int i = 0; i < 8; ++i) {
        CHECK(bg_out[i] == expected_bg8[i], "BG 5bpp pixel mismatch at index " + std::to_string(i));
    }

    // 3. Test IGS023 Sprite decoder (A-ROM 5bpp 3-pixels/word + B-ROM 16-bit mask) & Auto-Scanner
    // Build a 16x2 sprite at B-ROM word 0 with 4 opaque pixels (bits 0,1,2,3 = 0 -> mask = 0xFFF0 on row 0, 0xFFFF on row 1)
    // Opaque pixels = 4 -> consumes ceil(4/3) = 2 A-ROM words (word 0 holds pix 0,1,2; word 1 holds pix 3)
    // Next sprite starts at B-ROM word 4 with A-ROM word 2 -> raw_a = 2 << 2 = 8
    std::vector<uint16_t> adata(64, 0xFFFFu);
    // Word 0: pix0 = 7, pix1 = 12, pix2 = 25 -> 7 | (12 << 5) | (25 << 10)
    adata[0] = static_cast<uint16_t>(7u | (12u << 5) | (25u << 10) | 0x8000u);
    // Word 1: pix3 = 19
    adata[1] = static_cast<uint16_t>(19u | 0x8000u);

    std::vector<uint16_t> bdata(64, 0xFFFFu);
    // Sprite 0 header @ word 0: a_word = 0 -> raw_a = 0
    bdata[0] = 0x0000u;
    bdata[1] = 0x0000u;
    // Sprite 0 body (1 chunk x 2 rows = 2 words)
    bdata[2] = 0xFFF0u; // row 0: pixels 0..3 opaque, 4..15 transparent
    bdata[3] = 0xFFFFu; // row 1: all transparent
    // Sprite 1 header @ word 4: a_word = 2 -> raw_a = 8
    bdata[4] = 0x0008u;
    bdata[5] = 0x0000u;
    // Sprite 1 body (1 chunk x 2 rows = 2 words, 3 opaque pixels -> 1 A-ROM word -> next a_word = 3 -> raw_a = 12)
    bdata[6] = 0xFFF8u; // 3 opaque pixels
    bdata[7] = 0xFFFFu;
    // Terminator header @ word 8: a_word = 3 -> raw_a = 12
    bdata[8] = 0x000Cu;
    bdata[9] = 0x0000u;

    std::vector<uint8_t> spr_px;
    uint32_t a_off = 999, next_b = 0;
    const uint32_t opaque = ddp2::decode_sprite_raw(adata, bdata, 0, 1, 2, spr_px, &a_off, &next_b);
    CHECK(opaque == 4u, "Sprite opaque count should be 4");
    CHECK(a_off == 0u, "Sprite A-ROM offset should be 0");
    CHECK(next_b == 4u, "Sprite next B-ROM offset should be 4");
    CHECK(spr_px.size() == 32, "Sprite buffer should be 16x2 = 32 pixels");
    CHECK(spr_px[0] == 7u && spr_px[1] == 12u && spr_px[2] == 25u && spr_px[3] == 19u,
          "Decoded sprite pixel color indices mismatch");
    CHECK(spr_px[4] == 0xFFu && spr_px[16] == 0xFFu, "Sprite transparent pixels should be 0xFF");

    // Verify auto-scanner finds both Sprite 0 and Sprite 1 accurately
    const auto scanned = ddp2::scan_bdata_sprites(adata, bdata, 16);
    CHECK(scanned.size() == 2, "Auto-scanner should discover exactly 2 synthetic sprites");
    if (scanned.size() >= 2) {
        CHECK(scanned[0].b_word_offset == 0 && scanned[0].opaque_pixels == 4 && scanned[0].mask_words == 2,
              "Scanned sprite 0 metadata mismatch");
        CHECK(scanned[1].b_word_offset == 4 && scanned[1].a_word_offset == 2 && scanned[1].opaque_pixels == 3,
              "Scanned sprite 1 metadata mismatch");
    }

    // Verify PGM xRGB555 -> ARGB8888 conversion
    CHECK(ddp2::pgm_rgb555_to_argb8888(0x7FFF) == 0xFFFFFFFFu, "RGB555 white mismatch");
    CHECK(ddp2::pgm_rgb555_to_argb8888(0x7C00) == 0xFFFF0000u, "RGB555 pure red mismatch");
    CHECK(ddp2::pgm_rgb555_to_argb8888(0x03E0) == 0xFF00FF00u, "RGB555 pure green mismatch");
    CHECK(ddp2::pgm_rgb555_to_argb8888(0x001F) == 0xFF0000FFu, "RGB555 pure blue mismatch");
}

} // namespace

int main() {
    test_crc32();
    test_rom_manifest();
    test_inflate_stored_and_fixed();
    test_zip_reader_and_loader();
    test_igs023_tile_and_sprite_decoders();

    if (g_failures == 0) {
        std::cout << "[PASS] All Milestone 1 unit tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
