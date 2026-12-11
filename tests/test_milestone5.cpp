#include "ddp2/crc32.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/launcher_config.h"
#include "ddp2/qol.h"
#include "ddp2/rom_loader.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void write_be16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off]     = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>(v & 0xFFu);
}

void write_be32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off]     = static_cast<uint8_t>((v >> 24) & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>(v & 0xFFu);
}

void test_autofire_generator() {
    ddp2::AutofireGenerator gen;

    // Not held -> always false
    for (int i = 0; i < 6; ++i) {
        CHECK(!gen.tick(false, ddp2::AutofireRate::Hz30));
    }

    // Off -> always true while held (behaves as standard button)
    for (int i = 0; i < 6; ++i) {
        CHECK(gen.tick(true, ddp2::AutofireRate::Off));
    }
    gen.reset();

    // 30Hz -> 1 on, 1 off
    const bool exp30[6] = { true, false, true, false, true, false };
    for (int i = 0; i < 6; ++i) {
        CHECK(gen.tick(true, ddp2::AutofireRate::Hz30) == exp30[i]);
    }
    // Releasing resets phase cleanly so next press fires on frame 0
    CHECK(!gen.tick(false, ddp2::AutofireRate::Hz30));
    CHECK(gen.tick(true, ddp2::AutofireRate::Hz30));
    gen.reset();

    // 20Hz -> 1 on, 2 off
    const bool exp20[6] = { true, false, false, true, false, false };
    for (int i = 0; i < 6; ++i) {
        CHECK(gen.tick(true, ddp2::AutofireRate::Hz20) == exp20[i]);
    }
    gen.reset();

    // 15Hz -> 2 on, 2 off
    const bool exp15[8] = { true, true, false, false, true, true, false, false };
    for (int i = 0; i < 8; ++i) {
        CHECK(gen.tick(true, ddp2::AutofireRate::Hz15) == exp15[i]);
    }
    gen.reset();

    // 10Hz -> 3 on, 3 off
    const bool exp10[6] = { true, true, true, false, false, false };
    for (int i = 0; i < 6; ++i) {
        CHECK(gen.tick(true, ddp2::AutofireRate::Hz10) == exp10[i]);
    }
}

void test_config_m5_roundtrip() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m5_config_test.ini";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    ddp2::LauncherConfig saved;
    saved.version = ddp2::GameVersion::V101;
    saved.region = ddp2::GameRegion::Japan;
    saved.tate_mode = false;
    saved.scale = 3;
    saved.fullscreen = true;
    saved.side_gadgets = false;
    saved.integer_scaling = true;
    saved.scanlines = ddp2::ScanlineMode::Arcade;
    saved.autofire_rate = ddp2::AutofireRate::Hz15;
    saved.hitbox_overlay = true;
    saved.volume_percent = 70;
    saved.enable_audio = true;
    saved.freeplay = false;
    saved.show_hud = false;

    CHECK(ddp2::save_launcher_config(tmp, saved));

    ddp2::LauncherConfig loaded;
    CHECK(ddp2::load_launcher_config(tmp, loaded));
    CHECK(loaded.version == ddp2::GameVersion::V101);
    CHECK(loaded.region == ddp2::GameRegion::Japan);
    CHECK(loaded.tate_mode == false);
    CHECK(loaded.scale == 3);
    CHECK(loaded.fullscreen == true);
    CHECK(loaded.side_gadgets == false);
    CHECK(loaded.integer_scaling == true);
    CHECK(loaded.scanlines == ddp2::ScanlineMode::Arcade);
    CHECK(loaded.autofire_rate == ddp2::AutofireRate::Hz15);
    CHECK(loaded.hitbox_overlay == true);
    CHECK(loaded.volume_percent == 70);
    CHECK(loaded.freeplay == false);
    CHECK(loaded.show_hud == false);

    std::filesystem::remove(tmp, ec);
}

void test_sprite_box_extraction() {
    std::vector<uint8_t> tile(0x1000, 0);
    std::vector<uint16_t> sprcol(0x1000, 0);
    std::vector<uint16_t> sprmask(0x1000, 0);

    ddp2::hw::Igs023Video video;
    video.attach_roms(&tile, &sprcol, &sprmask);
    video.reset();

    // Craft a synthetic sprite in Main RAM (offset 0x0000 -> DMA'd to spritebuffer)
    // Word 0: (xpos=100) | (xzoom=0<<11) | (xgrow=0<<15)
    // Word 1: (ypos=64)  | (yzoom=0<<10) | (ygrow=0<<15)
    // Word 2: (color=3<<8) | (pri=0<<7) | (flip=0<<13)
    // Word 3: low 16 bits of B-ROM offset
    // Word 4: (height=16) | (width_chunks=1<<9)  -> 16x16 sprite
    std::vector<uint8_t> ram(0x20000, 0);
    write_be16(ram, 0, 100u);
    write_be16(ram, 2, 64u);
    write_be16(ram, 4, 3u << 8);
    write_be16(ram, 6, 0x0010u);
    write_be16(ram, 8, static_cast<uint16_t>((1u << 9) | 16u));
    // Terminator at entry 1 (word 4 == 0)

    // Enable sprite DMA via video ctrl reg 0xE000 (bit 0 = 1 enables DMA)
    video.videoregs_write16(0xE000, 0x0001);
    video.on_vblank_start(ram.data(), ram.size());

    const auto boxes = video.active_sprite_boxes();
    CHECK(boxes.size() == 1u);
    if (!boxes.empty()) {
        CHECK(boxes[0].x == 100);
        CHECK(boxes[0].y == 64);
        CHECK(boxes[0].w == 16);
        CHECK(boxes[0].h == 16);
        CHECK(boxes[0].color == 3);
        CHECK(boxes[0].pri == 0);
    }
}

void test_full_machine_savestate_determinism() {
    // Build a minimal synthetic LoadedRomSet with a tiny 68000 BIOS program
    // that increments a 32-bit counter at 0x800100 and updates palette entry 0 every loop.
    ddp2::LoadedRomSet roms;
    roms.set_name = "ddp2_test";
    roms.version = ddp2::GameVersion::V102;
    roms.region = ddp2::GameRegion::World;
    roms.maincpu.assign(0x300000, 0);
    roms.prot_arm_int.assign(0x4000, 0);
    roms.prot_arm_ext.assign(0x20000, 0);
    roms.igs023_tiles.assign(0x40000, 0);
    roms.igs023_sprcol.assign(0x40000, 0);
    roms.igs023_sprmask.assign(0x40000, 0);
    roms.ics2115_audio.assign(0x40000, 0);

    // 68000 Vectors: SSP = 0x0081F000, PC = 0x00000400
    write_be32(roms.maincpu, 0x0000, 0x0081F000u);
    write_be32(roms.maincpu, 0x0004, 0x00000400u);
    // Tiny loop at 0x0400:
    //   0400: 52B9 0080 0100   ADDQ.L #1, ($00800100).L
    //   0406: 33F9 0080 0102 00A0 0000  MOVE.W ($00800102).L, ($00A00000).L
    //   0410: 60EE             BRA.S $0400
    size_t pc = 0x0400;
    write_be16(roms.maincpu, pc, 0x52B9u); pc += 2;
    write_be32(roms.maincpu, pc, 0x00800100u); pc += 4;
    write_be16(roms.maincpu, pc, 0x33F9u); pc += 2;
    write_be32(roms.maincpu, pc, 0x00800102u); pc += 4;
    write_be32(roms.maincpu, pc, 0x00A00000u); pc += 4;
    write_be16(roms.maincpu, pc, 0x60EEu);

    ddp2::hw::PgmMachine mach;
    mach.init(roms);

    // Run 3 warmup frames and capture savestate to both memory and file
    for (int f = 0; f < 3; ++f) mach.run_frame();

    std::vector<uint8_t> state_buf;
    CHECK(mach.save_state_to_buffer(state_buf));
    CHECK(state_buf.size() > 64u);

    const auto tmp_state = std::filesystem::temp_directory_path() / "ddp2_m5_test_slot0.ddp2state";
    std::error_code ec;
    std::filesystem::remove(tmp_state, ec);
    CHECK(mach.save_state_file(tmp_state));

    // Advance 4 frames -> record expected deterministic end state
    for (int f = 0; f < 4; ++f) mach.run_frame();
    const uint64_t expected_frame = mach.frame_count();
    const uint32_t expected_pc = mach.m68k_pc();
    const uint32_t expected_ram_crc = ddp2::crc32_compute(mach.main_ram().data(), mach.main_ram().size());
    const size_t fb_bytes = static_cast<size_t>(ddp2::hw::Igs023Video::kWidth) *
                            ddp2::hw::Igs023Video::kHeight * 4u;
    const uint32_t expected_fb_crc = ddp2::crc32_compute(
        reinterpret_cast<const uint8_t*>(mach.video().framebuffer_argb()), fb_bytes);

    // Advance 5 more frames so machine clearly diverges
    for (int f = 0; f < 5; ++f) mach.run_frame();
    const uint32_t diverged_ram_crc = ddp2::crc32_compute(mach.main_ram().data(), mach.main_ram().size());
    CHECK(diverged_ram_crc != expected_ram_crc);

    // Corrupted CRC32 buffer must be rejected without mutating live machine!
    std::vector<uint8_t> bad_buf = state_buf;
    if (!bad_buf.empty()) {
        bad_buf[bad_buf.size() - 1u] ^= 0x5Au;
    }
    const uint64_t pre_fail_frame = mach.frame_count();
    CHECK(!mach.load_state_from_buffer(bad_buf.data(), bad_buf.size()));
    CHECK(mach.frame_count() == pre_fail_frame);

    // Restore from saved file and run 4 frames -> MUST match expected state bit-for-bit!
    CHECK(mach.load_state_file(tmp_state));
    CHECK(mach.frame_count() == 3u);
    for (int f = 0; f < 4; ++f) mach.run_frame();

    const uint32_t restored_ram_crc = ddp2::crc32_compute(mach.main_ram().data(), mach.main_ram().size());
    const uint32_t restored_fb_crc = ddp2::crc32_compute(
        reinterpret_cast<const uint8_t*>(mach.video().framebuffer_argb()), fb_bytes);

    CHECK(mach.frame_count() == expected_frame);
    CHECK(mach.m68k_pc() == expected_pc);
    CHECK(restored_ram_crc == expected_ram_crc);
    CHECK(restored_fb_crc == expected_fb_crc);

    // Inspect slot header metadata & Main RAM extraction
    ddp2::StateSlotMeta meta{};
    CHECK(ddp2::inspect_state_slot(tmp_state, meta));
    CHECK(meta.exists);
    CHECK(meta.frame_count == 3u);
    CHECK(!meta.timestamp_str.empty());

    std::array<uint8_t, 0x20000> extracted_ram{};
    CHECK(ddp2::extract_state_mainram(tmp_state, extracted_ram));
    // Verify saved state RAM matches reloaded machine RAM right after load
    CHECK(mach.load_state_file(tmp_state));
    CHECK(extracted_ram == mach.main_ram());

    std::filesystem::remove(tmp_state, ec);
}

void test_m2_gadgets_and_stage_records() {
    const auto rec_path = std::filesystem::temp_directory_path() / "ddp2_m5_records_test.ini";
    std::error_code ec;
    std::filesystem::remove(rec_path, ec);

    // Build synthetic machine with known RAM offsets for Score, Stage, Power, Boss HP
    ddp2::LoadedRomSet roms;
    roms.set_name = "ddp2_test";
    roms.maincpu.assign(0x300000, 0);
    roms.prot_arm_int.assign(0x4000, 0);
    roms.prot_arm_ext.assign(0x20000, 0);
    roms.igs023_tiles.assign(0x40000, 0);
    roms.igs023_sprcol.assign(0x40000, 0);
    roms.igs023_sprmask.assign(0x40000, 0);
    roms.ics2115_audio.assign(0x40000, 0);
    write_be32(roms.maincpu, 0x0000, 0x0081F000u);
    write_be32(roms.maincpu, 0x0004, 0x00000400u);
    write_be16(roms.maincpu, 0x0400, 0x60FEu); // BRA.S $0400

    ddp2::hw::PgmMachine mach;
    mach.init(roms);

    ddp2::Ddp2RamMap map{};
    map.calibrated = true;
    map.score_off = 0x1000u;
    map.stage_off = 0x1004u;
    map.stage_base = 1;
    map.power_off = 0x1005u;
    map.bombs_off = 0x1006u;
    map.boss_hp_off = 0x1008u;

    ddp2::Ddp2TelemetryTracker tracker;
    tracker.init(map, rec_path);

    // Stage 1, Power Lv 2 (raw=1 -> 2 to MAX), Score 150,000, Boss HP 4000 (peak)
    mach.bus_write32(0x801000u, 150000u);
    mach.bus_write8(0x801004u, 0u);  // Stage 1
    mach.bus_write8(0x801005u, 1u);  // Power Lv 2
    mach.bus_write8(0x801006u, 4u);  // 4 Bombs
    mach.bus_write16(0x801008u, 4000u);
    tracker.update(mach, 59.2, true);

    CHECK(tracker.telemetry().score == 150000u);
    CHECK(tracker.telemetry().stage == 1);
    CHECK(tracker.telemetry().power_level == 2);
    CHECK(tracker.telemetry().power_to_max == 2);
    CHECK(tracker.telemetry().bombs == 4);
    CHECK(tracker.telemetry().boss_active);
    CHECK(tracker.telemetry().boss_hp_pct == 100);

    // Damage boss to 1000/4000 -> 25% vitality, pick up 2 power-ups -> MAX (Lv 4)
    mach.bus_write16(0x801008u, 1000u);
    mach.bus_write8(0x801005u, 3u);
    mach.bus_write32(0x801000u, 250000u);
    tracker.update(mach, 59.2, true);
    CHECK(tracker.telemetry().boss_hp_pct == 25);
    CHECK(tracker.telemetry().power_level == 4);
    CHECK(tracker.telemetry().power_to_max == 0);
    CHECK(tracker.records().stage_best_score[0] == 250000u);

    // Advance to Stage 2 and earn 80,000 in Stage 2 (total 330,000)
    mach.bus_write8(0x801004u, 1u);
    mach.bus_write32(0x801000u, 330000u);
    tracker.update(mach, 59.2, true);
    CHECK(tracker.telemetry().stage == 2);
    CHECK(tracker.records().stage_best_score[0] == 250000u);
    CHECK(tracker.records().all_time_high_score == 330000u);

    tracker.flush_records();
    ddp2::Ddp2StageRecords reloaded{};
    CHECK(ddp2::load_stage_records(rec_path, reloaded));
    CHECK(reloaded.all_time_high_score == 330000u);
    CHECK(reloaded.stage_best_score[0] == 250000u);

    std::filesystem::remove(rec_path, ec);
}

} // namespace

int main() {
    test_autofire_generator();
    test_config_m5_roundtrip();
    test_sprite_box_extraction();
    test_full_machine_savestate_determinism();
    test_m2_gadgets_and_stage_records();

    if (g_failures > 0) {
        std::cerr << "Milestone 5 QoL tests FAILED with " << g_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "All Milestone 5 Shmup QoL tests passed!\n";
    return 0;
}
