#include "ddp2/hw/arm7_cpu.h"
#include "ddp2/hw/ics2115_audio.h"
#include "ddp2/hw/igs023_video.h"
#include "ddp2/hw/igs027a_prot.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/hw/v3021_rtc.h"

#include <cstring>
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

void test_v3021_rtc() {
    ddp2::hw::V3021Rtc rtc;
    // Write command 0xF (copy clock to RAM), 4 bits LSB-first
    for (int i = 0; i < 4; ++i) {
        rtc.write(1u);
    }
    // Select register 7 (Year, BCD 00..99): 0b0111 LSB-first = 1,1,1,0
    rtc.write(1u);
    rtc.write(1u);
    rtc.write(1u);
    rtc.write(0u);
    // Shift out 8 bits LSB-first
    uint8_t year_bcd = 0;
    for (int i = 0; i < 8; ++i) {
        year_bcd |= static_cast<uint8_t>((rtc.read() & 1u) << i);
    }
    const uint8_t hi = year_bcd >> 4;
    const uint8_t lo = year_bcd & 0x0Fu;
    CHECK(hi <= 9 && lo <= 9, "V3021 year register should be valid BCD");
}

void test_arm7_and_igs027a() {
    // 1. Test ARM7 basic ALU, branch, load/store, LDM/STM, MUL, and FIQ via Igs027aProt
    ddp2::hw::Igs027aProt prot;

    // Build a tiny ARM7 program at internal ROM 0x00000000:
    //   0x00: MOV R0, #0x48000000  (0xE3A00209 -> 0x48 << 24 = 9 rotated right by 4 -> rot=2? Let's use 0x48 ROR 8 = rot=4: 0xE3A00448!)
    //   0x04: MOV R1, #0x42        (0xE3A01042)
    //   0x08: ADD R2, R1, #0x10    (0xE2812010 -> R2 = 0x52)
    //   0x0C: MUL R3, R1, R2       (0xE0030291 -> R3 = 0x42 * 0x52 = 0x1524)
    //   0x10: STR R3, [R0]         (0xE5803000 -> shareram[0] = 0x00001524)
    //   0x14: B   0x14             (0xEAFFFFFE -> spin)
    //   0x1C (FIQ vector):
    //         MOV R8, #0x38000000  (0xE3A08438)
    //         LDR R9, [R8]         (0xE5989000 -> read 68K latch, clears FIQ!)
    //         ADD R9, R9, #1       (0xE2899001)
    //         STR R9, [R8]         (0xE5889000 -> write back to ARM->68K latch)
    //         SUBS PC, LR, #4      (0xE25EF004 -> return from FIQ)
    std::vector<uint8_t> int_rom(0x4000, 0);
    auto put_u32 = [&](size_t off, uint32_t v) {
        int_rom[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        int_rom[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        int_rom[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        int_rom[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };

    put_u32(0x00, 0xE3A00448u); // MOV R0, #0x48000000
    put_u32(0x04, 0xE3A01042u); // MOV R1, #0x42
    put_u32(0x08, 0xE2812010u); // ADD R2, R1, #0x10
    put_u32(0x0C, 0xE0030291u); // MUL R3, R1, R2
    put_u32(0x10, 0xE5803000u); // STR R3, [R0]
    put_u32(0x14, 0xE321F013u); // MSR CPSR_c, #0x13 (SVC mode, FIQ+IRQ enabled!)
    put_u32(0x18, 0xEAFFFFFEu); // B .
    // FIQ vector @ 0x1C
    put_u32(0x1C, 0xE3A08438u); // MOV R8, #0x38000000
    put_u32(0x20, 0xE5989000u); // LDR R9, [R8]
    put_u32(0x24, 0xE2899001u); // ADD R9, R9, #1
    put_u32(0x28, 0xE5889000u); // STR R9, [R8]
    put_u32(0x2C, 0xE25EF004u); // SUBS PC, LR, #4

    std::vector<uint8_t> ext_rom(0x20000, 0);
    prot.load_roms(int_rom, ext_rom);
    prot.run_cycles(40);

    // Verify 68000 shared RAM read (even 68K word = low 16 bits of ARM7 LE dword, odd = high 16 bits):
    // ARM7 wrote 0x00001524 to 0x48000000 -> 68K word @ 0x0 = 0x1524, word @ 0x2 = 0x0000!
    CHECK(prot.m68k_shareram_read16(0x0) == 0x1524u, "Shared RAM low word mismatch (MUL/STR)");
    CHECK(prot.m68k_shareram_read16(0x2) == 0x0000u, "Shared RAM high word mismatch");

    // Verify 68000 -> ARM7 FIQ latch handshake!
    prot.m68k_latch_write16(0x1234u);
    prot.run_cycles(40);
    CHECK(prot.m68k_latch_read16() == 0x1235u, "ARM7 FIQ latch round-trip mismatch");

    // Verify XOR table writes @ 0x50000000 affect external ROM reads @ 0x08000000 AND read back raw RAM
    const uint32_t before_xor = prot.arm_read32(0x08000000u);
    prot.arm_write8(0x50000000u, 0xA5u);
    const uint32_t after_xor = prot.arm_read32(0x08000000u);
    CHECK((before_xor ^ after_xor) == 0xA500A500u, "IGS027A XOR table mask mismatch");
    CHECK(prot.arm_read8(0x50000000u) == 0xA5u, "IGS027A 0x50000000 backing RAM readback mismatch");

    // 2. Test ARM -> Thumb switch via BX, Thumb ALU/STR/BL/PUSH/POP, and Thumb -> ARM return
    ddp2::hw::Igs027aProt thumb_prot;
    std::vector<uint8_t> t_rom(0x4000, 0);
    auto put32 = [&](size_t off, uint32_t v) {
        t_rom[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        t_rom[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        t_rom[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        t_rom[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };
    auto put16 = [&](size_t off, uint16_t v) {
        t_rom[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        t_rom[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    };
    // ARM @ 0x00:
    //   MOV R0, #0x48000000
    //   MOV SP, #0x18001000  (0x18 ROR 8 -> 0xE3A0D418, ADD SP, SP, #0x1000 -> 0xE28DDA01)
    //   MOV R1, #0x41        (Thumb entry @ 0x40 | 1)
    //   BX  R1
    put32(0x00, 0xE3A00448u);
    put32(0x04, 0xE3A0D418u);
    put32(0x08, 0xE28DDA01u);
    put32(0x0C, 0xE3A01041u);
    put32(0x10, 0xE12FFF11u); // BX R1 -> enter Thumb at 0x40!
    // Thumb @ 0x40:
    //   0x40: MOV R2, #0x15      (0x2215)
    //   0x42: ADD R2, #0x20      (0x3220 -> R2 = 0x35)
    //   0x44: PUSH {R2}          (0xB404)
    //   0x46: MOV R2, #0         (0x2200)
    //   0x48: POP {R3}           (0xBC08 -> R3 = 0x35)
    //   0x4A: LSL R3, R3, #2     (0x009B -> R3 = 0xD4)
    //   0x4C: STR R3, [R0, #0]   (0x6003 -> shareram[0] = 0xD4)
    //   0x4E: B   0x4E           (0xE7FE -> spin in Thumb)
    put16(0x40, 0x2215u);
    put16(0x42, 0x3220u);
    put16(0x44, 0xB404u);
    put16(0x46, 0x2200u);
    put16(0x48, 0xBC08u);
    put16(0x4A, 0x009Bu);
    put16(0x4C, 0x6003u);
    put16(0x4E, 0xE7FEu);

    thumb_prot.load_roms(t_rom, ext_rom);
    thumb_prot.run_cycles(60);
    CHECK(thumb_prot.arm_thumb(), "ARM7TDMI should be in Thumb state after BX with bit0=1");
    CHECK(thumb_prot.m68k_shareram_read16(0x0) == 0x00D4u, "Thumb ALU/PUSH/POP/STR result mismatch");
}

void test_igs023_live_video() {
    std::vector<uint8_t> tile_rom(0x2000, 0xFFu); // all transparent by default
    std::vector<uint16_t> adata(64, 0xFFFFu);
    std::vector<uint16_t> bdata(64, 0xFFFFu);

    // Tile 1 (8x8 TX): byte 0 = 0x21 -> pixel(0,0)=1, pixel(1,0)=2
    tile_rom[ddp2::kTxTileBytes + 0] = 0x21u;

    ddp2::hw::Igs023Video vid;
    vid.attach_roms(&tile_rom, &adata, &bdata);

    // Set background fill color 0x3FF to pure blue (0x001F), TX pal 0 pen 1 to pure red (0x7C00)
    vid.palette_write16(0x3FFu * 2u, 0x001Fu);
    vid.palette_write16((0x800u + 1u) * 2u, 0x7C00u);

    // Place TX tile 1 at (0,0) in TX videoram (0x4000)
    vid.videoram_write16(0x4000u, 1u);
    vid.videoram_write16(0x4002u, 0u);

    vid.render_frame();
    const uint32_t* fb = vid.framebuffer_argb();
    CHECK(fb[0] == 0xFFFF0000u, "TX tile pixel (0,0) should be pure red");
    CHECK(fb[10] == 0xFF0000FFu, "Background clear pixel should use palette 0x3FF (pure blue)");

    // Verify IRQ6 enable/assert/clear semantics
    vid.videoregs_write16(0xE000u, 0x0008u); // Enable IRQ6
    std::vector<uint8_t> fake_ram(0x1000, 0);
    vid.on_vblank_start(fake_ram.data(), fake_ram.size());
    CHECK(vid.irq6_pending(), "IRQ6 should assert on VBlank when enabled");
    vid.videoregs_write16(0xE000u, 0x0000u); // Clear enable -> clears pending
    CHECK(!vid.irq6_pending(), "IRQ6 should clear when enable bit is cleared");

    // Verify IGS023 reverse sprite draw order (higher-index sprite draws ON TOP of lower-index sprite)
    // Sprite mask @ bdata[0..2]: header aoffset=0 (words 0,1 = 0,0), mask word 2 = 0xFFFE (pixel 0 opaque)
    bdata[0] = 0x0000u; bdata[1] = 0x0000u; bdata[2] = 0xFFFEu;
    // Sprite 0 color: pen 1 (pal 0 -> index 1 = green 0x03E0)
    // Sprite 1 color: pen 2 (pal 1 -> index 33 = blue 0x001F), using same mask with aoffset=1 -> pen 1 at pal 1 = index 33
    adata[0] = 0x0001u; // pixel 0 = pen 1
    vid.palette_write16(1u * 2u, 0x03E0u);  // pal 0 pen 1 = green
    vid.palette_write16(33u * 2u, 0x001Fu); // pal 1 pen 1 = blue

    // Build 2 overlapping 16x1 sprites at (20, 20) in Main RAM (big-endian):
    // Sprite 0: pal 0 (green), Sprite 1: pal 1 (blue), Sprite 2: terminator (word4 = 0)
    auto put_be16 = [&](size_t off, uint16_t v) {
        fake_ram[off + 0] = static_cast<uint8_t>(v >> 8);
        fake_ram[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    // Sprite 0 @ 0x0000: x=20, y=20, pal=0, pri=0, offs=0, width=1 (<<9=0x0200), height=1 -> 0x0201
    put_be16(0x00, 20u); put_be16(0x02, 20u); put_be16(0x04, 0x0000u); put_be16(0x06, 0x0000u); put_be16(0x08, 0x0201u);
    // Sprite 1 @ 0x000A: x=20, y=20, pal=1 (0x0100), pri=0, offs=0, width=1, height=1 -> 0x0201
    put_be16(0x0A, 20u); put_be16(0x0C, 20u); put_be16(0x0E, 0x0100u); put_be16(0x10, 0x0000u); put_be16(0x12, 0x0201u);
    // Terminator @ 0x0014
    put_be16(0x1C, 0x0000u);

    vid.videoregs_write16(0xE000u, 0x0001u); // Enable Sprite DMA
    vid.on_vblank_start(fake_ram.data(), fake_ram.size());
    vid.render_frame();
    const uint32_t spr_px = vid.framebuffer_argb()[20u * ddp2::hw::Igs023Video::kWidth + 20u];
    CHECK(spr_px == 0xFF0000FFu, "Higher-index sprite (Sprite 1 = blue) must render on top of Sprite 0 (green)");
}

void test_z80_and_ics2115() {
    ddp2::hw::PgmSoundSystem snd;
    std::vector<uint8_t> sample_rom(0x10000, 0x40u);
    snd.attach_sample_rom(&sample_rom);

    // Upload tiny Z80 program at 0x0000:
    //   0x0000: LD BC, 0x8100   (01 00 81)
    //   0x0003: LD A, 0x5A      (3E 5A)
    //   0x0005: OUT (C), A      (ED 79)  -> writes 0x5A to soundlatch[2]!
    //   0x0007: JR -2           (18 FE)
    const uint8_t prog[] = { 0x01, 0x00, 0x81, 0x3E, 0x5A, 0xED, 0x79, 0x18, 0xFE };
    for (size_t i = 0; i < sizeof(prog); ++i) {
        snd.m68k_ram_write8(static_cast<uint16_t>(i), prog[i]);
    }
    CHECK(snd.z80_halted(), "Z80 should start halted");
    snd.m68k_z80_reset_write(0x5050u);
    CHECK(!snd.z80_halted(), "Writing 0x5050 should unhalt and reset Z80");

    snd.run_z80_cycles(100);
    CHECK(snd.m68k_latch_read(2) == 0x5Au, "Z80 OUT (0x8100) should populate 68K soundlatch[2]");

    // Verify ICS2115 timer IRQ triggers when enabled
    snd.ics_write(1, 0x40); snd.ics_write(2, 0x01); // Timer 1 preset = 1
    snd.ics_write(1, 0x42); snd.ics_write(2, 0x00); // Timer 1 scale = 0 -> period = 1 * 2 * 16 = 32 ticks
    snd.ics_write(1, 0x4A); snd.ics_write(2, 0x01); // Enable Timer 1 IRQ
    snd.run_z80_cycles(64); // 256 ICS ticks -> Timer 1 fires
    CHECK((snd.ics_read(0) & 0x81u) == 0x81u, "ICS2115 status should report Timer 1 IRQ pending");

    // Verify ICS2115 reg 0x0D high byte always returns bit 0 = 1 (required by PGM Z80 sound driver polling loop)
    snd.ics_write(1, 0x0D);
    CHECK((snd.ics_read(3) & 0x01u) == 0x01u, "ICS2115 reg 0x0D high byte bit 0 must be set");
    // Verify ICS2115 reg 0x0F high byte returns 0xFF when no voice IRQ is pending
    snd.ics_write(1, 0x0F);
    CHECK(snd.ics_read(3) == 0xFFu, "ICS2115 reg 0x0F high byte must return 0xFF when idle");

    // Verify back-to-back 68K -> Z80 NMI delivery (soundlatch[0] write -> NMI @ 0x0066 -> read 0x8200 -> echo to 0x8100)
    //   0x0000: LD SP, 0xF000 (31 00 F0)
    //   0x0003: JR -2         (18 FE)
    //   0x0066: LD BC, 0x8200 (01 00 82)
    //   0x0069: IN A, (C)     (ED 78)
    //   0x006B: INC A         (3C)
    //   0x006C: LD BC, 0x8100 (01 00 81)
    //   0x006F: OUT (C), A    (ED 79)
    //   0x0071: RETN          (ED 45)
    ddp2::hw::PgmSoundSystem nmi_snd;
    const uint8_t main_prog[] = { 0x31, 0x00, 0xF0, 0x18, 0xFE };
    const uint8_t nmi_isr[]   = { 0x01, 0x00, 0x82, 0xED, 0x78, 0x3C, 0x01, 0x00, 0x81, 0xED, 0x79, 0xED, 0x45 };
    for (size_t i = 0; i < sizeof(main_prog); ++i) nmi_snd.m68k_ram_write8(static_cast<uint16_t>(i), main_prog[i]);
    for (size_t i = 0; i < sizeof(nmi_isr); ++i)   nmi_snd.m68k_ram_write8(static_cast<uint16_t>(0x0066u + i), nmi_isr[i]);
    nmi_snd.m68k_z80_reset_write(0x5050u);
    nmi_snd.run_z80_cycles(64);
    nmi_snd.m68k_latch_write(0, 0x41u);
    nmi_snd.run_z80_cycles(256);
    CHECK(nmi_snd.m68k_latch_read(2) == 0x42u, "First Z80 NMI should read latch 0 and echo latch 0 + 1");
    nmi_snd.m68k_latch_write(0, 0x7Eu);
    nmi_snd.run_z80_cycles(256);
    CHECK(nmi_snd.m68k_latch_read(2) == 0x7Fu, "Second consecutive Z80 NMI should re-trigger cleanly");
}

void test_pgm_machine_68k_boot() {
    // Build a synthetic LoadedRomSet with a minimal 68000 BIOS that jumps to Cart 0x100000
    // and writes a palette color + enables VBlank IRQ6!
    ddp2::LoadedRomSet roms;
    roms.maincpu.assign(ddp2::kMainCpuRegionSize, 0);
    roms.igs023_tiles.assign(ddp2::kIgs023TileSize, 0xFFu);
    roms.igs023_sprcol.assign(64, 0xFFFFu);
    roms.igs023_sprmask.assign(64, 0xFFFFu);
    roms.ics2115_audio.assign(0x10000, 0);
    roms.prot_arm_int.assign(0x4000, 0);
    roms.prot_arm_ext.assign(0x20000, 0);

    auto put_be16 = [&](uint32_t addr, uint16_t v) {
        roms.maincpu[addr + 0] = static_cast<uint8_t>(v >> 8);
        roms.maincpu[addr + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto put_be32 = [&](uint32_t addr, uint32_t v) {
        put_be16(addr, static_cast<uint16_t>(v >> 16));
        put_be16(addr + 2, static_cast<uint16_t>(v & 0xFFFFu));
    };

    // 68000 Reset vectors: SSP = 0x00820000, PC = 0x00000100
    put_be32(0x000000, 0x00820000u);
    put_be32(0x000004, 0x00000100u);
    // BIOS @ 0x000100: JMP $00100000.L (4EF9 0010 0000)
    put_be16(0x000100, 0x4EF9u);
    put_be32(0x000102, 0x00100000u);

    // Cart @ 0x100000:
    //   MOVE.W #$03E0, $00A007FE  (write green to palette 0x3FF!)
    //   33FC 03E0 00A0 07FE
    put_be16(0x100000, 0x33FCu);
    put_be16(0x100002, 0x03E0u);
    put_be32(0x100004, 0x00A007FEu);
    //   BRA.S -2 (60FE -> spin)
    put_be16(0x100008, 0x60FEu);

    ddp2::hw::PgmMachine mach;
    mach.init(roms);
    mach.set_trace_enabled(true);
    mach.run_frame();

    CHECK(mach.reached_cart_code(), "68000 should have jumped from BIOS into Cart ROM");
    CHECK(mach.m68k_pc() == 0x100008u, "68000 should reach spin loop at 0x100008");
    CHECK(mach.video().framebuffer_argb()[0] == 0xFF00FF00u,
          "Cart 68000 write to palette 0x3FF should render green frame");
    CHECK(mach.traced_pc_count() >= 3, "Execution tracer should capture executed 68000 PCs");
}

} // namespace

int main() {
    test_v3021_rtc();
    test_arm7_and_igs027a();
    test_igs023_live_video();
    test_z80_and_ics2115();
    test_pgm_machine_68k_boot();

    if (g_failures == 0) {
        std::cout << "[PASS] All Milestone 2 hardware shell unit tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed.\n";
    return 1;
}
