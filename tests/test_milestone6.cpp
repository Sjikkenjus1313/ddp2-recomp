#include "ddp2/about_ui.h"
#include "ddp2/gfx_filter.h"
#include "ddp2/hw/arm7_cpu.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/input_remap.h"
#include "ddp2/launcher_config.h"
#include "ddp2/pause_ui.h"
#include "ddp2/practice.h"
#include "ddp2/recomp/arm7_recompiler.h"
#include "ddp2/replay.h"
#include "ddp2/ui_theme.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#define DDP2_CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::abort(); \
    } \
} while (0)

namespace {

void write_le32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void write_le16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void test_input_remap_ini_roundtrip() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m6_remap.ini";
    ddp2::LauncherConfig cfg;
    cfg.gfx_filter = ddp2::GraphicsFilter::XbrLite2x;
    cfg.input_remap.binding(ddp2::BindableAction::ShotA) = { 10, 11, 2, 5 };
    cfg.input_remap.binding(ddp2::BindableAction::PracticeRestart) = { 21, -1, 9, 4 };
    DDP2_CHECK(ddp2::save_launcher_config(tmp, cfg));

    ddp2::LauncherConfig loaded;
    DDP2_CHECK(ddp2::load_launcher_config(tmp, loaded));
    DDP2_CHECK(loaded.gfx_filter == ddp2::GraphicsFilter::XbrLite2x);
    DDP2_CHECK(loaded.input_remap.binding(ddp2::BindableAction::ShotA).key_primary == 10);
    DDP2_CHECK(loaded.input_remap.binding(ddp2::BindableAction::ShotA).pad_button == 2);
    DDP2_CHECK(loaded.input_remap.binding(ddp2::BindableAction::ShotA).raw_joy_button == 5);
    DDP2_CHECK(loaded.input_remap.binding(ddp2::BindableAction::PracticeRestart).key_primary == 21);

    DDP2_CHECK(ddp2::scancode_display_name(29) == "Z");
    DDP2_CHECK(ddp2::pad_button_display_name(0) == "PAD A");
    DDP2_CHECK(ddp2::raw_joy_button_display_name(3) == "JOY3");

    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    std::puts("[PASS] test_input_remap_ini_roundtrip");
}

void test_graphics_filters_2x() {
    constexpr int W = 32, H = 32;
    std::vector<uint32_t> src(W * H, 0xFF101824u);
    for (int i = 0; i < 32; ++i) {
        src[static_cast<size_t>(i * W + i)] = 0xFFFFE040u;
    }

    std::vector<uint32_t> dst(static_cast<size_t>(W * 2) * (H * 2), 0u);
    for (int f = 0; f < 4; ++f) {
        std::fill(dst.begin(), dst.end(), 0u);
        ddp2::apply_graphics_filter_2x(static_cast<ddp2::GraphicsFilter>(f), src.data(), W, H, dst.data());
        int non_zero = 0;
        for (uint32_t px : dst) {
            if ((px & 0x00FFFFFFu) != 0u) non_zero++;
        }
        DDP2_CHECK(non_zero == (W * 2) * (H * 2));
    }
    std::puts("[PASS] test_graphics_filters_2x");
}

void test_replay_and_practice_presets() {
    ddp2::LoadedRomSet roms;
    roms.set_name = "ddp2_test";
    roms.version = ddp2::GameVersion::V102;
    roms.region = ddp2::GameRegion::World;
    roms.maincpu.assign(0x300000u, 0u);
    roms.maincpu[0] = 0x00; roms.maincpu[1] = 0x82; roms.maincpu[2] = 0x00; roms.maincpu[3] = 0x00;
    roms.maincpu[4] = 0x00; roms.maincpu[5] = 0x00; roms.maincpu[6] = 0x04; roms.maincpu[7] = 0x00;
    roms.maincpu[0x400] = 0x52; roms.maincpu[0x401] = 0x80;
    roms.maincpu[0x402] = 0x60; roms.maincpu[0x403] = 0xFC;
    roms.prot_arm_int.assign(0x4000u, 0u);
    roms.prot_arm_ext.assign(0x20000u, 0u);
    write_le32(roms.prot_arm_int, 0, 0xEAFFFFFEu);

    ddp2::hw::PgmMachine m;
    m.init(roms);
    m.run_frame();

    ddp2::practice_apply_max_power(m);
    ddp2::practice_refill_bombs_and_energy(m);
    ddp2::practice_apply_full_lives(m);
    DDP2_CHECK(m.main_ram()[0x1260Bu] == 3u);
    DDP2_CHECK(m.main_ram()[0x1260Fu] == 5u);
    DDP2_CHECK(m.main_ram()[0x15A72u] == 5u);

    const auto pdir = std::filesystem::temp_directory_path() / "ddp2_m6_practice";
    std::error_code ec;
    std::filesystem::remove_all(pdir, ec);
    DDP2_CHECK(ddp2::capture_practice_preset(m, pdir, "ddp2_test", 2));
    auto scanned = ddp2::scan_practice_presets(pdir, "ddp2_test");
    DDP2_CHECK(scanned[2].captured);
    DDP2_CHECK(!scanned[0].captured);
    m.bus_write8(0x81260Bu, 0u);
    DDP2_CHECK(ddp2::load_practice_preset(m, pdir, "ddp2_test", 2));
    DDP2_CHECK(m.main_ram()[0x1260Bu] == 3u);
    std::filesystem::remove_all(pdir, ec);

    const auto rdir = std::filesystem::temp_directory_path() / "ddp2_m6_replays";
    std::filesystem::remove_all(rdir, ec);
    const auto rpath = rdir / "test_run.ddp2rep";

    ddp2::ReplayRecorder rec;
    DDP2_CHECK(rec.start(m, "ddp2_test", ddp2::GameVersion::V102, ddp2::GameRegion::World));
    for (int f = 0; f < 5; ++f) {
        m.inputs().p1_b1 = (f % 2 == 0);
        m.inputs().p1_right = (f >= 2);
        rec.record_frame(m.inputs(), f == 3, ddp2::AutofireRate::Hz30);
        m.run_frame();
    }
    const uint64_t expected_fc = m.frame_count();
    DDP2_CHECK(rec.stop_and_save(rpath, 12345678u));

    const auto list = ddp2::scan_replays(rdir);
    DDP2_CHECK(list.size() == 1u);
    DDP2_CHECK(list[0].frame_count == 5u);
    DDP2_CHECK(list[0].final_score == 12345678u);

    ddp2::ReplayPlayer player;
    std::string err;
    DDP2_CHECK(player.load_and_start(rpath, m, &err));
    int replayed = 0;
    while (true) {
        bool rapid = false;
        ddp2::AutofireRate rate = ddp2::AutofireRate::Off;
        if (!player.next_frame(m.inputs(), rapid, rate)) break;
        if (replayed == 3) DDP2_CHECK(rapid && rate == ddp2::AutofireRate::Hz30);
        m.run_frame();
        replayed++;
    }
    DDP2_CHECK(replayed == 5);
    DDP2_CHECK(m.frame_count() == expected_fc);

    {
        std::fstream cf(rpath, std::ios::binary | std::ios::in | std::ios::out);
        cf.seekg(-1, std::ios::end);
        char b = 0;
        cf.read(&b, 1);
        b ^= 0x55;
        cf.seekp(-1, std::ios::end);
        cf.write(&b, 1);
    }
    DDP2_CHECK(!player.load_and_start(rpath, m, &err));

    std::filesystem::remove_all(rdir, ec);
    std::puts("[PASS] test_replay_and_practice_presets");
}

struct MiniArmBus final : public ddp2::hw::Arm7Bus {
    std::vector<uint8_t> rom;
    std::vector<uint8_t> ext;
    std::vector<uint8_t> ram;

    MiniArmBus() : rom(0x4000u, 0u), ext(0x20000u, 0u), ram(0x1000u, 0u) {}

    uint8_t arm_read8(uint32_t addr) override {
        if (addr < rom.size()) return rom[addr];
        if (addr >= 0x08000000u && addr - 0x08000000u < ext.size()) return ext[addr - 0x08000000u];
        if (addr >= 0x10000000u && addr - 0x10000000u < ram.size()) return ram[addr - 0x10000000u];
        return 0;
    }
    uint16_t arm_read16(uint32_t addr) override {
        return static_cast<uint16_t>(arm_read8(addr)) | (static_cast<uint16_t>(arm_read8(addr + 1)) << 8);
    }
    uint32_t arm_read32(uint32_t addr) override {
        return static_cast<uint32_t>(arm_read16(addr)) | (static_cast<uint32_t>(arm_read16(addr + 2)) << 16);
    }
    void arm_write8(uint32_t addr, uint8_t val) override {
        if (addr >= 0x10000000u && addr - 0x10000000u < ram.size()) ram[addr - 0x10000000u] = val;
    }
    void arm_write16(uint32_t addr, uint16_t val) override {
        arm_write8(addr, static_cast<uint8_t>(val & 0xFFu));
        arm_write8(addr + 1, static_cast<uint8_t>(val >> 8));
    }
    void arm_write32(uint32_t addr, uint32_t val) override {
        arm_write16(addr, static_cast<uint16_t>(val & 0xFFFFu));
        arm_write16(addr + 2, static_cast<uint16_t>(val >> 16));
    }
};

static int test_lifted_arm_block(ddp2::hw::Arm7Cpu& cpu) {
    cpu.set_reg(0, 42u);
    cpu.set_reg(1, cpu.op_add(cpu.reg(0), 8u, true));
    cpu.set_pc(0x00000008u);
    cpu.add_executed_insns(2u);
    return 2;
}

void test_arm7_static_recompiler_and_dispatch() {
    MiniArmBus bus;
    write_le32(bus.rom, 0x00, 0xE3A0002Au);
    write_le32(bus.rom, 0x04, 0xE2901008u);
    write_le32(bus.rom, 0x08, 0xEAFFFFFEu);
    write_le32(bus.rom, 0x40, 0x08000001u);
    write_le16(bus.ext, 0x00, 0x2207u);
    write_le16(bus.ext, 0x02, 0x3205u);
    write_le16(bus.ext, 0x04, 0xE7FEu);

    const auto out_dir = std::filesystem::temp_directory_path() / "ddp2_m6_arm7";
    std::error_code ec;
    std::filesystem::remove_all(out_dir, ec);

    ddp2::recomp::Arm7Recompiler recomp;
    ddp2::recomp::Arm7RecompOptions opts;
    opts.region_tag = "test";
    opts.out_dir = out_dir;
    const auto rep = recomp.recompile(bus.rom, bus.ext, opts);
    DDP2_CHECK(rep.ok);
    DDP2_CHECK(rep.arm_blocks >= 2u);
    DDP2_CHECK(rep.thumb_blocks >= 1u);
    DDP2_CHECK(rep.lifted_fast_insns >= 5u);
    DDP2_CHECK(std::filesystem::exists(rep.emitted_cpp));

    ddp2::hw::Arm7Cpu cpu_interp(&bus);
    cpu_interp.run(2);

    ddp2::hw::Arm7Cpu cpu_recomp(&bus);
    static const ddp2::hw::Arm7Cpu::RecompEntry kEnt[] = {
        { 0x00000000u, 0u, &test_lifted_arm_block }
    };
    static const ddp2::hw::Arm7Cpu::RecompModule kMod = {
        "test", 0u, 0u, 1u, 2u, kEnt, 1u
    };
    cpu_recomp.set_recomp_module(&kMod);
    cpu_recomp.run(2);

    DDP2_CHECK(cpu_recomp.recomp_block_hits() == 1u);
    DDP2_CHECK(cpu_recomp.reg(0) == cpu_interp.reg(0) && cpu_recomp.reg(0) == 42u);
    DDP2_CHECK(cpu_recomp.reg(1) == cpu_interp.reg(1) && cpu_recomp.reg(1) == 50u);
    DDP2_CHECK(cpu_recomp.pc() == cpu_interp.pc());
    DDP2_CHECK(cpu_recomp.cpsr() == cpu_interp.cpsr());

    std::filesystem::remove_all(out_dir, ec);
    std::puts("[PASS] test_arm7_static_recompiler_and_dispatch");
}

void test_tactical_ui_and_about_rendering() {
    std::vector<uint32_t> canvas(static_cast<size_t>(ddp2::ui::kPauseCanvasW) * ddp2::ui::kPauseCanvasH, 0u);
    ddp2::InputRemapConfig remap;
    ddp2::ui::PauseMenuView view{};
    view.input_remap = &remap;
    view.display_zoom_percent = 111;
    view.gfx_filter = ddp2::GraphicsFilter::XbrLite2x;

    for (int tab = 0; tab < ddp2::ui::kPauseTabCount; ++tab) {
        view.active_tab = tab;
        if (tab == ddp2::ui::kPauseTabAbout) {
            for (int p = 0; p < ddp2::ui::kAboutPageCount; ++p) {
                view.about_page = p;
                ddp2::ui::render_pause_menu_v2(canvas.data(), view);
                DDP2_CHECK(canvas[100] != 0u);
            }
        } else {
            ddp2::ui::render_pause_menu_v2(canvas.data(), view);
            DDP2_CHECK(canvas[100] != 0u);
        }
    }
    view.active_tab = ddp2::ui::kPauseTabControls;
    view.remapping_active = true;
    view.remapping_action = 4;
    ddp2::ui::render_pause_menu_v2(canvas.data(), view);
    std::puts("[PASS] test_tactical_ui_and_about_rendering");
}

} // namespace

int main() {
    test_input_remap_ini_roundtrip();
    test_graphics_filters_2x();
    test_replay_and_practice_presets();
    test_arm7_static_recompiler_and_dispatch();
    test_tactical_ui_and_about_rendering();
    std::puts("ALL MILESTONE 6 TESTS PASSED!");
    return 0;
}
