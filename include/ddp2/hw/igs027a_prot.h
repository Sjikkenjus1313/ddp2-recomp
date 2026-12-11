#pragma once

#include "ddp2/hw/arm7_cpu.h"

#include <array>
#include <cstdint>
#include <vector>

namespace ddp2::hw {

/// IGS027A (55857F) ARM7TDMI Protection Co-Processor for DoDonPachi II: Bee Storm.
/// Handles:
/// - Internal 16KB region ROM (ddp2_igs027a_*.bin) @ ARM 0x00000000
/// - External ARM ROM (v100_210.u23 decrypted with pgm_ddp2_decrypt) @ ARM 0x08000000 + live 256-entry XOR table
/// - 64KB Shared RAM (ARM 0x48000000 <-> 68000 0xD00000 with 16-bit lane swap)
/// - 68000 <-> ARM7 Latch (ARM 0x38000000 <-> 68000 0xD10000, triggers ARM7 FIQ)
class Igs027aProt : public Arm7Bus {
public:
    Igs027aProt();

    /// Load internal 16KB ROM and raw encrypted external ROM (`v100_210.u23`), applying `pgm_ddp2_decrypt`.
    void load_roms(const std::vector<uint8_t>& internal_rom,
                   const std::vector<uint8_t>& external_rom_encrypted);

    void reset();

    /// Step the ARM7TDMI protection CPU by `cycles` clock cycles (20 MHz).
    void run_cycles(int cycles);

    // 68000 bus interface (big-endian 16-bit words)
    uint16_t m68k_shareram_read16(uint32_t offset);
    void     m68k_shareram_write16(uint32_t offset, uint16_t data, uint16_t mask = 0xFFFF);
    uint16_t m68k_latch_read16();
    void     m68k_latch_write16(uint16_t data, uint16_t mask = 0xFFFF);

    // Arm7Bus overrides
    uint8_t  arm_read8(uint32_t addr) override;
    uint16_t arm_read16(uint32_t addr) override;
    uint32_t arm_read32(uint32_t addr) override;
    void     arm_write8(uint32_t addr, uint8_t val) override;
    void     arm_write16(uint32_t addr, uint16_t val) override;
    void     arm_write32(uint32_t addr, uint32_t val) override;

    // Diagnostics
    uint32_t arm_pc() const { return cpu_.pc(); }
    bool     arm_thumb() const { return cpu_.thumb_mode(); }
    uint64_t arm_instructions() const { return cpu_.total_instructions(); }
    uint64_t fiq_count() const { return fiq_count_; }
    uint32_t xor_writes() const { return xor_writes_; }

    /// Exact MAME `pgm_ddp2_decrypt` on a 16-bit LE word buffer (exposed for unit tests).
    static void decrypt_ddp2_external_rom(std::vector<uint32_t>& ext_rom_words);

    void save_state(class StateWriter& w) const;
    bool load_state(class StateReader& r);

private:
    Arm7Cpu cpu_;

    std::vector<uint8_t>  internal_rom_; // 16 KB (0x00000000..0x00003FFF)
    std::vector<uint32_t> external_rom_; // 4 MB = 1M dwords (0x08000000..0x083FFFFF)
    std::array<uint8_t, 0x0400>  scratch_ram_{}; // 1 KB  (0x10000000..0x100003FF)
    std::array<uint8_t, 0x10000> arm_ram_{};     // 64 KB (0x18000000..0x1800FFFF)
    std::array<uint32_t, 0x10000 / 4> shareram_{}; // 64 KB (0x48000000..0x4800FFFF)
    std::array<uint8_t, 0x0400>  xor_ram_{};       // 1 KB backing RAM @ 0x50000000..0x500003FF
    std::array<uint32_t, 256>    xor_table_{};     // Expanded XOR table applied to external_rom_

    uint32_t latch_68k_to_arm_ = 0;
    uint32_t latch_arm_to_68k_ = 0;
    uint64_t fiq_count_ = 0;
    uint32_t xor_writes_ = 0;
};

} // namespace ddp2::hw
