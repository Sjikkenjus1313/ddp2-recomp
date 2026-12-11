#include "ddp2/hw/pgm_machine.h"
#include "ddp2/recomp/m68k_decoder.h"
#include "ddp2/recomp/m68k_ops.h"
#include "ddp2/recomp/m68k_recompiler.h"
#include "ddp2/recomp/recomp_runtime.h"

extern "C" {
#include "m68k.h"
}

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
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

struct FlatBus final : public ddp2::recomp::IM68kBus {
    std::vector<uint8_t> mem;
    explicit FlatBus(size_t sz = 0x20000) : mem(sz, 0) {}

    uint8_t read8(uint32_t addr) override {
        const uint32_t a = addr & 0xFFFFFFu;
        return (a < mem.size()) ? mem[a] : 0u;
    }
    uint16_t read16(uint32_t addr) override {
        const uint32_t a = addr & 0xFFFFFEu;
        if (a + 1u >= mem.size()) return 0u;
        return static_cast<uint16_t>((static_cast<uint16_t>(mem[a]) << 8) | mem[a + 1u]);
    }
    uint32_t read32(uint32_t addr) override {
        return (static_cast<uint32_t>(read16(addr)) << 16) | read16(addr + 2u);
    }
    void write8(uint32_t addr, uint8_t val) override {
        const uint32_t a = addr & 0xFFFFFFu;
        if (a < mem.size()) mem[a] = val;
    }
    void write16(uint32_t addr, uint16_t val) override {
        const uint32_t a = addr & 0xFFFFFEu;
        if (a + 1u < mem.size()) {
            mem[a] = static_cast<uint8_t>(val >> 8);
            mem[a + 1u] = static_cast<uint8_t>(val & 0xFFu);
        }
    }
    void write32(uint32_t addr, uint32_t val) override {
        write16(addr, static_cast<uint16_t>(val >> 16));
        write16(addr + 2u, static_cast<uint16_t>(val & 0xFFFFu));
    }

    void put_u16(uint32_t addr, uint16_t v) { write16(addr, v); }
    void put_u32(uint32_t addr, uint32_t v) { write32(addr, v); }
};

// ============================================================================
// Test 1: MC68000 Decoder Completeness & EA ext_pc Accuracy
// ============================================================================

void test_decoder_completeness() {
    FlatBus bus(0x10000);
    // Assemble a variety of tricky 68000 instructions at 0x1000..
    uint32_t p = 0x1000u;
    auto emit16 = [&](uint16_t w) { bus.put_u16(p, w); p += 2u; };
    auto emit32 = [&](uint32_t v) { bus.put_u32(p, v); p += 4u; };

    const uint32_t pc_moveq = p; emit16(0x70FFu);                           // MOVEQ #-1, D0
    const uint32_t pc_movel = p; emit16(0x23FBu); emit16(0x0810u); emit32(0x00801234u); // MOVE.L (16,PC,D0.L), $00801234.L
    const uint32_t pc_movem = p; emit16(0x48E7u); emit16(0xFFFEu);          // MOVEM.L D0-D7/A0-A6, -(A7)
    const uint32_t pc_dbra  = p; emit16(0x51C8u); emit16(0xFFFCu);          // DBF D0, pc_dbra - 2
    const uint32_t pc_jmp   = p; emit16(0x4EFBu); emit16(0x0002u);          // JMP (2,PC,D0.W)
    const uint32_t pc_btst  = p; emit16(0x083Au); emit16(0x0003u); emit16(0x0010u); // BTST #3, (16,PC)
    const uint32_t pc_movep = p; emit16(0x01C8u); emit16(0x0004u);          // MOVEP.L D0, 4(A0)
    const uint32_t pc_divu  = p; emit16(0x80FCu); emit16(0x000Au);          // DIVU.W #10, D0
    const uint32_t pc_abcd  = p; emit16(0xC101u);                           // ABCD D1, D0
    const uint32_t pc_roxl  = p; emit16(0xE390u);                           // ROXL.L #1, D0
    const uint32_t pc_rts   = p; emit16(0x4E75u);                           // RTS

    ddp2::recomp::WordReader rd = [&](uint32_t a, uint16_t& w) -> bool {
        if (a + 1u >= bus.mem.size()) return false;
        w = bus.read16(a);
        return true;
    };

    auto i0 = ddp2::recomp::decode_m68k(pc_moveq, rd);
    CHECK(i0.valid && i0.kind == ddp2::recomp::M68kOpKind::MoveQ && i0.src.imm == 0xFFFFFFFFu, "MOVEQ decode");

    auto i1 = ddp2::recomp::decode_m68k(pc_movel, rd);
    CHECK(i1.valid && i1.kind == ddp2::recomp::M68kOpKind::Move && i1.size == 4u && i1.byte_len == 8u, "MOVE.L (d8,PC,Xn), abs.l decode");
    CHECK(i1.src.mode == ddp2::recomp::EaMode::PcIdx && i1.src.ext_pc == pc_movel + 2u && i1.src.idx_is_long, "MOVE.L PC-idx ext_pc");
    CHECK(i1.dst.mode == ddp2::recomp::EaMode::AbsL && i1.dst.imm == 0x00801234u, "MOVE.L AbsL dst");

    auto i2 = ddp2::recomp::decode_m68k(pc_movem, rd);
    CHECK(i2.valid && i2.kind == ddp2::recomp::M68kOpKind::MoveM && !i2.movem_to_reg && i2.movem_mask == 0xFFFEu, "MOVEM push decode");

    auto i3 = ddp2::recomp::decode_m68k(pc_dbra, rd);
    CHECK(i3.valid && i3.kind == ddp2::recomp::M68kOpKind::DBcc && i3.cc == 1u && i3.branch_target == pc_dbra - 2u, "DBRA target decode");

    auto i4 = ddp2::recomp::decode_m68k(pc_jmp, rd);
    CHECK(i4.valid && i4.kind == ddp2::recomp::M68kOpKind::Jmp && i4.is_indirect_jump && i4.ends_block, "JMP PC-idx decode");

    auto i5 = ddp2::recomp::decode_m68k(pc_btst, rd);
    CHECK(i5.valid && i5.kind == ddp2::recomp::M68kOpKind::Btst && i5.src.imm == 3u && i5.dst.ext_pc == pc_btst + 4u, "BTST #imm,(d16,PC) ext_pc==pc+4");

    auto i6 = ddp2::recomp::decode_m68k(pc_movep, rd);
    CHECK(i6.valid && i6.kind == ddp2::recomp::M68kOpKind::MoveP && i6.size == 4u && !i6.movem_to_reg, "MOVEP.L decode");

    auto i7 = ddp2::recomp::decode_m68k(pc_divu, rd);
    CHECK(i7.valid && i7.kind == ddp2::recomp::M68kOpKind::DivU && i7.src.imm == 10u, "DIVU decode");

    auto i8 = ddp2::recomp::decode_m68k(pc_abcd, rd);
    CHECK(i8.valid && i8.kind == ddp2::recomp::M68kOpKind::Abcd && !i8.bcd_mem, "ABCD decode");

    auto i9 = ddp2::recomp::decode_m68k(pc_roxl, rd);
    CHECK(i9.valid && i9.kind == ddp2::recomp::M68kOpKind::Roxl && i9.size == 4u && i9.shift_count == 1u, "ROXL decode");

    auto i10 = ddp2::recomp::decode_m68k(pc_rts, rd);
    CHECK(i10.valid && i10.kind == ddp2::recomp::M68kOpKind::Rts && i10.ends_block, "RTS decode");
}

// ============================================================================
// Test 2: MC68000 Runtime Ops Exact Flag & Arithmetic Verification
// ============================================================================

void test_m68k_ops_accuracy() {
    using namespace ddp2::recomp;
    using namespace ddp2::recomp::ops;

    FlatBus bus;
    M68kState s{};
    s.sr = 0x2700u;

    // ADD8 overflow + carry
    CHECK(add8(s, 0x7Fu, 0x01u) == 0x80u, "ADD8 0x7F+1");
    CHECK((s.sr & kCcrMask) == (kFlagN | kFlagV), "ADD8 signed overflow flags");

    CHECK(add8(s, 0xFFu, 0x01u) == 0x00u, "ADD8 0xFF+1");
    CHECK((s.sr & kCcrMask) == (kFlagZ | kFlagC | kFlagX), "ADD8 zero+carry+extend");

    // ADDX sticky Z behavior
    s.sr = 0x2700u | kFlagZ | kFlagX;
    CHECK(addx16(s, 0xFFFFu, 0x0000u) == 0x0000u, "ADDX16 0xFFFF+0+X");
    CHECK((s.sr & kFlagZ) != 0 && (s.sr & kFlagC) != 0 && (s.sr & kFlagX) != 0, "ADDX preserves Z when result==0");
    CHECK(addx16(s, 0x0001u, 0x0000u) == 0x0002u, "ADDX16 1+0+X");
    CHECK((s.sr & kFlagZ) == 0, "ADDX clears Z when result!=0");

    // SUB32 & CMP32 (CMP must not touch X!)
    s.sr = 0x2700u | kFlagX;
    cmp32(s, 10u, 20u);
    CHECK((s.sr & kFlagC) != 0 && (s.sr & kFlagN) != 0 && (s.sr & kFlagX) != 0, "CMP32 preserves X");
    s.sr = 0x2700u;
    cmp32(s, 10u, 20u);
    CHECK((s.sr & kFlagX) == 0, "CMP32 leaves X=0");

    // BCD: ABCD & SBCD
    s.sr = 0x2700u | kFlagZ;
    CHECK(abcd8(s, 0x49u, 0x51u) == 0x00u, "ABCD 49+51 == 00 with carry");
    CHECK((s.sr & kFlagC) != 0 && (s.sr & kFlagX) != 0 && (s.sr & kFlagZ) != 0, "ABCD flags");
    s.sr = 0x2700u | kFlagZ;
    CHECK(sbcd8(s, 0x10u, 0x01u) == 0x09u, "SBCD 10-01 == 09");
    CHECK((s.sr & kFlagC) == 0 && (s.sr & kFlagZ) == 0, "SBCD flags");

    // MULU / MULS / DIVU / DIVS (including overflow & 0x80000000 / -1)
    CHECK(mulu16(s, 0xFFFFu, 0xFFFFu) == 0xFFFE0001u, "MULU max");
    CHECK(muls16(s, 0xFFFEu, 0x0003u) == 0xFFFFFFFAu, "MULS -2*3 == -6");
    uint32_t d = 100u;
    CHECK(divu16(s, bus, d, 7u, 0x1004u) && (d & 0xFFFFu) == 14u && (d >> 16) == 2u, "DIVU 100/7");
    d = 0x80000000u;
    CHECK(divs16(s, bus, d, 0xFFFFu, 0x1004u) && d == 0u && (s.sr & kFlagZ) != 0, "DIVS 0x80000000/-1 == 0");
    d = 0x12345678u;
    s.sr = 0x2700u;
    CHECK(divu16(s, bus, d, 1u, 0x1004u) && d == 0x12345678u && (s.sr & kFlagV) != 0, "DIVU overflow sets V & preserves Dn");

    // ASL V-flag detects MSB change at ANY intermediate step
    s.sr = 0x2700u;
    CHECK(shift_asl<8>(s, 0x40u, 2u) == 0x00u, "ASL.B 0x40 << 2 == 0");
    CHECK((s.sr & kFlagV) != 0 && (s.sr & kFlagC) != 0 && (s.sr & kFlagZ) != 0, "ASL.B V=1,C=1,Z=1");

    // ROXL / ROXR through X
    s.sr = 0x2700u | kFlagX;
    CHECK(shift_roxl<8>(s, 0x00u, 1u) == 0x01u && (s.sr & kFlagX) == 0 && (s.sr & kFlagC) == 0, "ROXL pulls in X");
    s.sr = 0x2700u | kFlagX;
    CHECK(shift_roxr<8>(s, 0x00u, 0u) == 0x00u && (s.sr & kFlagC) != 0, "ROXR count=0 copies X to C");

    // Stack pointer A7 byte predec/postinc steps by 2, and SR.S swaps USP/SSP
    s.sr = 0x2700u;
    s.a[7] = 0x00810000u;
    s.usp = 0x00808000u;
    CHECK(ea_predec(s, 7, 1u) == 0x0080FFFEu && s.a[7] == 0x0080FFFEu, "-(A7).B steps by 2");
    CHECK(ea_postinc(s, 7, 1u) == 0x0080FFFEu && s.a[7] == 0x00810000u, "(A7)+.B steps by 2");
    set_sr(s, 0x0000u);
    CHECK(s.a[7] == 0x00808000u && s.ssp == 0x00810000u, "SR S=1->0 swaps A7 with USP");
    set_sr(s, 0x2700u);
    CHECK(s.a[7] == 0x00810000u && s.usp == 0x00808000u, "SR S=0->1 restores SSP to A7");
}

// ============================================================================
// Test 3: Static Recompiler CFG Discovery, Jump-Table Lifting & C++ Emission
// ============================================================================

void test_static_recompiler_pipeline() {
    // Build a synthetic 68000 ROM containing:
    //  - Vector table (SSP=0x820000, Reset PC=0x000400, IRQ6=0x000460)
    //  - Entry @ 0x0400: calls subroutine @ 0x0430, then PC-relative jump table @ 0x0410 -> BRA.W targets!
    std::vector<uint8_t> rom(0x1000, 0);
    auto put16 = [&](uint32_t off, uint16_t v) {
        rom[off + 0] = static_cast<uint8_t>(v >> 8);
        rom[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto put32 = [&](uint32_t off, uint32_t v) {
        put16(off, static_cast<uint16_t>(v >> 16));
        put16(off + 2, static_cast<uint16_t>(v & 0xFFFFu));
    };

    put32(0x0000, 0x00820000u); // SSP
    put32(0x0004, 0x00000400u); // Reset PC
    put32(0x0078, 0x00000460u); // Level 6 Autovector (IRQ6)

    // 0x0400: MOVEQ #0, D0 (7000)
    // 0x0402: BSR.S +0x2C (612C -> 0x0430)
    // 0x0404: JMP (2,PC,D0.W) (4EFB 0002 -> table @ 0x0408)
    // 0x0408: BRA.W +0x36 (6000 0036 -> 0x0440)
    // 0x040C: BRA.W +0x42 (6000 0042 -> 0x0450)
    put16(0x0400, 0x7000u);
    put16(0x0402, 0x612Cu);
    put16(0x0404, 0x4EFBu); put16(0x0406, 0x0002u);
    put16(0x0408, 0x6000u); put16(0x040A, 0x0036u); // -> 0x040A + 0x36 = 0x0440
    put16(0x040C, 0x6000u); put16(0x040E, 0x0042u); // -> 0x040E + 0x42 = 0x0450

    // 0x0430: ADDQ.L #4, D0 (5880); RTS (4E75)
    put16(0x0430, 0x5880u);
    put16(0x0432, 0x4E75u);

    // 0x0440: MOVEQ #1, D1 (7201); BRA.S -2 (60FE)
    put16(0x0440, 0x7201u);
    put16(0x0442, 0x60FEu);

    // 0x0450: MOVEQ #2, D1 (7202); BRA.S -2 (60FE)
    put16(0x0450, 0x7202u);
    put16(0x0452, 0x60FEu);

    // 0x0460 (IRQ6): ADDQ.L #1, D7 (5E87); RTE (4E73)
    put16(0x0460, 0x5E87u);
    put16(0x0462, 0x4E73u);

    const std::filesystem::path tmp_out = std::filesystem::temp_directory_path() / "ddp2_m3_unit_gen";
    std::error_code ec;
    std::filesystem::remove_all(tmp_out, ec);

    std::vector<ddp2::recomp::RomSegment> segs = { { 0x000000u, rom.data(), rom.size() } };
    ddp2::recomp::RecompOptions opts;
    opts.set_name = "m3_unit_test";
    opts.num_shards = 2;
    opts.scan_pointer_tables = false;

    ddp2::recomp::RecompStats stats{};
    std::string err;
    const bool ok = ddp2::recomp::recompile_m68k_to_cpp(segs, tmp_out, opts, stats, err);
    CHECK(ok, "recompile_m68k_to_cpp should succeed");
    CHECK(stats.jump_table_targets >= 2u, "Recompiler should auto-discover PC-relative BRA.W jump table targets");
    CHECK(stats.basic_block_count >= 6u, "Recompiler should lift entry, BSR callee, jump-table cases, and IRQ6");
    CHECK(std::filesystem::exists(tmp_out / "recomp_dispatch.cpp"), "recomp_dispatch.cpp should be generated");
    CHECK(std::filesystem::exists(tmp_out / "recomp_sources.cmake"), "recomp_sources.cmake should be generated");
    CHECK(std::filesystem::exists(tmp_out / "recomp_unit_00.cpp"), "recomp_unit_00.cpp should be generated");

    // Verify module file contains both jump-table target blocks 0x0440 and 0x0450 and IRQ6 0x0460
    std::ifstream disp(tmp_out / "recomp_module.cpp");
    std::string content((std::istreambuf_iterator<char>(disp)), std::istreambuf_iterator<char>());
    CHECK(content.find("0x000440u") != std::string::npos, "Dispatch table should include jump-table target 0x0440");
    CHECK(content.find("0x000450u") != std::string::npos, "Dispatch table should include jump-table target 0x0450");
    CHECK(content.find("0x000460u") != std::string::npos, "Dispatch table should include IRQ6 vector 0x0460");

    std::filesystem::remove_all(tmp_out, ec);
}

// ============================================================================
// Test 4: RecompCpu Runtime Execution + IRQ6 Preemption + PgmMachine Integration
// ============================================================================

void test_recomp_runtime_and_pgm_integration() {
    using namespace ddp2::recomp;
    using namespace ddp2::recomp::ops;

    // Hand-compiled native block matching our synthetic PgmMachine cart test:
    //   0x000100: JMP $00100000.L
    //   0x100000: MOVE.W #$03E0, $00A007FE ; BRA.S $100008
    //   0x100008: BRA.S $100008 (yields on slice end)
    //   0x000200 (IRQ6): ADDQ.L #1, D7 ; CLR.W $00B0E000 ; RTE
    static auto fn_bios = [](M68kState& s, IM68kBus&) {
        s.cycles_left -= 12;
        s.native_insns++;
        s.pc = 0x100000u;
    };
    static auto fn_cart = [](M68kState& s, IM68kBus& bus) {
        if (s.pc == 0x100000u) {
            bus.write16(0x00A007FEu, 0x03E0u); // Green palette 0x3FF
            bus.write16(0x00B0E000u, 0x0008u); // Enable IRQ6
            set_sr(s, 0x2000u);                // Unmask interrupts!
            s.cycles_left -= 24;
            s.native_insns += 3;
            s.pc = 0x100008u;
            return;
        }
        s.cycles_left -= 10;
        s.native_insns++;
        if (s.cycles_left <= 0) { s.pc = 0x100008u; return; }
        s.pc = 0x100008u;
    };
    static auto fn_irq6 = [](M68kState& s, IM68kBus& bus) {
        s.d[7] += 1u;
        bus.write16(0x00B0E000u, 0x0000u); // Ack/disable IRQ6
        const uint16_t new_sr = pop16(s, bus);
        const uint32_t new_pc = pop32(s, bus) & 0xFFFFFFu;
        set_sr(s, new_sr);
        s.cycles_left -= 32;
        s.native_insns += 3;
        s.pc = new_pc;
    };

    static constexpr DispatchEntry kEntries[] = {
        { 0x000100u, +fn_bios },
        { 0x000200u, +fn_irq6 },
        { 0x100000u, +fn_cart },
        { 0x100008u, +fn_cart },
    };
    static constexpr RecompModuleDescriptor kMod = {
        "synthetic_m3", 102u, 0u, 0u, kEntries, 4u, 3u, 7u
    };

    ddp2::LoadedRomSet roms;
    roms.maincpu.assign(ddp2::kMainCpuRegionSize, 0);
    roms.igs023_tiles.assign(ddp2::kIgs023TileSize, 0xFFu);
    roms.igs023_sprcol.assign(64, 0xFFFFu);
    roms.igs023_sprmask.assign(64, 0xFFFFu);
    roms.ics2115_audio.assign(0x10000, 0);
    roms.prot_arm_int.assign(0x4000, 0);
    roms.prot_arm_ext.assign(0x20000, 0);

    auto put_be32 = [&](uint32_t addr, uint32_t v) {
        roms.maincpu[addr + 0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        roms.maincpu[addr + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        roms.maincpu[addr + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        roms.maincpu[addr + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    put_be32(0x000000u, 0x00820000u); // SSP
    put_be32(0x000004u, 0x00000100u); // Reset PC
    put_be32(0x000078u, 0x00000200u); // Level 6 Autovector (IRQ6)

    ddp2::hw::PgmMachine mach;
    mach.init(roms);
    mach.set_recomp_module(&kMod);
    CHECK(mach.cpu_backend() == ddp2::hw::CpuBackend::Recompiled, "PgmMachine should switch to Recompiled backend");

    mach.run_frame();
    CHECK(mach.reached_cart_code(), "Native RecompCpu should reach Cart code");
    CHECK(mach.video().framebuffer_argb()[0] == 0xFF00FF00u, "Native RecompCpu palette write should render green frame");
    CHECK(mach.recomp_cpu().state().d[7] == 1u, "Native RecompCpu should service VBlank IRQ6 and return cleanly via RTE");
    CHECK(mach.recomp_cpu().state().fallback_insns == 0u, "Native execution should use 0 fallback instructions");
    CHECK(mach.native_ratio_percent() == 100.0, "Native ratio should be 100.0%");
}

} // namespace

int main() {
    test_decoder_completeness();
    test_m68k_ops_accuracy();
    test_static_recompiler_pipeline();
    test_recomp_runtime_and_pgm_integration();

    if (g_failures == 0) {
        std::cout << "[PASS] All Milestone 3 static recompiler & native runtime unit tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
