#include "ddp2/hw/pgm_machine.h"
#include "ddp2/crc32.h"
#include "ddp2/hw/state_serializer.h"

extern "C" {
#include "m68k.h"
}

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace {

// Active PgmMachine instance bound to Musashi's global C callbacks
ddp2::hw::PgmMachine* g_active_machine = nullptr;

int musashi_int_ack_cb(int int_level) {
    return g_active_machine ? g_active_machine->on_m68k_int_ack(int_level) : M68K_INT_ACK_AUTOVECTOR;
}

void musashi_instr_hook_cb(unsigned int pc) {
    if (g_active_machine) {
        g_active_machine->on_m68k_instr_hook(static_cast<uint32_t>(pc));
    }
}

} // namespace

// Musashi C memory callbacks (linked directly by m68kcpu.c / m68kops.c / m68kdasm.c)
extern "C" {

unsigned int m68k_read_memory_8(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read8(address) : 0;
}

unsigned int m68k_read_memory_16(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read16(address) : 0;
}

unsigned int m68k_read_memory_32(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read32(address) : 0;
}

void m68k_write_memory_8(unsigned int address, unsigned int value) {
    if (g_active_machine) {
        g_active_machine->bus_write8(address, static_cast<uint8_t>(value));
    }
}

void m68k_write_memory_16(unsigned int address, unsigned int value) {
    if (g_active_machine) {
        g_active_machine->bus_write16(address, static_cast<uint16_t>(value));
    }
}

void m68k_write_memory_32(unsigned int address, unsigned int value) {
    if (g_active_machine) {
        g_active_machine->bus_write32(address, static_cast<uint32_t>(value));
    }
}

unsigned int m68k_read_disassembler_8(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read8(address) : 0;
}

unsigned int m68k_read_disassembler_16(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read16(address) : 0;
}

unsigned int m68k_read_disassembler_32(unsigned int address) {
    return g_active_machine ? g_active_machine->bus_read32(address) : 0;
}

} // extern "C"

namespace ddp2::hw {

PgmMachine::PgmMachine() {
    mainram_.fill(0);
    bus_adapter_.owner = this;
}

PgmMachine::~PgmMachine() {
    if (g_active_machine == this) {
        g_active_machine = nullptr;
    }
}

void PgmMachine::set_recomp_module(const recomp::RecompModuleDescriptor* desc) {
    recomp_cpu_.load_module(desc);
    recomp_cpu_.set_fallback([this](recomp::M68kState& s, recomp::IM68kBus&) -> int {
        return step_musashi_fallback(s);
    });
    cpu_backend_ = (desc && desc->entry_count > 0) ? CpuBackend::Recompiled : CpuBackend::Musashi;
    if (roms_) {
        reset();
    }
}

void PgmMachine::init(const LoadedRomSet& roms) {
    roms_ = &roms;
    video_.attach_roms(&roms.igs023_tiles, &roms.igs023_sprcol, &roms.igs023_sprmask);
    sound_.attach_sample_rom(&roms.ics2115_audio);
    prot_.load_roms(roms.prot_arm_int, roms.prot_arm_ext);

    g_active_machine = this;
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_set_int_ack_callback(musashi_int_ack_cb);
    m68k_set_instr_hook_callback(musashi_instr_hook_cb);

    reset();
}

void PgmMachine::reset() {
    g_active_machine = this;
    mainram_.fill(0);
    video_.reset();
    prot_.reset();
    sound_.reset();
    rtc_.reset();
    rtc_.sync_from_host_clock();

    irq4_line_accum_ = 0;
    frame_count_ = 0;
    m68k_insns_ = 0;
    reached_cart_code_ = false;
    clear_rom_read_overlay();
    traced_pcs_.clear();

    m68k_pulse_reset();
    if (cpu_backend_ == CpuBackend::Recompiled) {
        recomp_cpu_.reset(bus_adapter_);
    }
    update_m68k_irqs();
}

bool PgmMachine::load_nvram(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.read(reinterpret_cast<char*>(mainram_.data()), static_cast<std::streamsize>(mainram_.size()));
    const bool ok = (f.gcount() == static_cast<std::streamsize>(mainram_.size()));
    if (ok) {
        // Hardware-verified DDP2 memory map: Operator SRAM (0x803800) & High-Score table (0x8021CF)
        // live strictly in 0x800000..0x803FFF. Zero transient gameplay BSS/heap (0x804000..0x81FFFF)
        // so cold boot starts just as clean as a Soft Reset with zero stale entities or flags!
        std::fill(mainram_.begin() + 0x04000, mainram_.end(), static_cast<uint8_t>(0));
    }
    return ok;
}

bool PgmMachine::save_nvram(const std::filesystem::path& path) const {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(mainram_.data()), static_cast<std::streamsize>(mainram_.size()));
    return f.good();
}

uint16_t PgmMachine::read_port_p1p2() const {
    uint16_t v = 0xFFFFu;
    if (inputs_.p1_start) v &= ~0x0001u;
    if (inputs_.p1_up)    v &= ~0x0002u;
    if (inputs_.p1_down)  v &= ~0x0004u;
    if (inputs_.p1_left)  v &= ~0x0008u;
    if (inputs_.p1_right) v &= ~0x0010u;
    if (inputs_.p1_b1)    v &= ~0x0020u;
    if (inputs_.p1_b2)    v &= ~0x0040u;
    if (inputs_.p1_b3)    v &= ~0x0080u;

    if (inputs_.p2_start) v &= ~0x0100u;
    if (inputs_.p2_up)    v &= ~0x0200u;
    if (inputs_.p2_down)  v &= ~0x0400u;
    if (inputs_.p2_left)  v &= ~0x0800u;
    if (inputs_.p2_right) v &= ~0x1000u;
    if (inputs_.p2_b1)    v &= ~0x2000u;
    if (inputs_.p2_b2)    v &= ~0x4000u;
    if (inputs_.p2_b3)    v &= ~0x8000u;
    return v;
}

uint16_t PgmMachine::read_port_p3p4() const {
    return 0xFFFFu;
}

uint16_t PgmMachine::read_port_service() const {
    uint16_t v = 0xFFFFu;
    if (inputs_.coin1)       v &= ~0x0001u;
    if (inputs_.coin2)       v &= ~0x0002u;
    if (inputs_.test_btn)    v &= ~0x0010u;
    if (inputs_.service_btn) v &= ~0x0020u;
    if (inputs_.p1_b4)       v &= ~0x0100u;
    if (inputs_.p2_b4)       v &= ~0x0200u;
    return v;
}

uint16_t PgmMachine::read_port_dsw() const {
    // Active-LOW DIP switches:
    // bit 0: Service Mode (1=Off, 0=On)
    // bit 1: Music (1=On, 0=Off)
    // bit 2: Voice (1=On, 0=Off)
    // bit 3: Free Play (1=Off, 0=On)
    // bit 4: Stop (1=Off, 0=On)
    // bit 7: Debug (1=Off, 0=On)
    uint16_t v = 0xFFFFu;
    if (inputs_.dip_service)   v &= ~0x0001u;
    if (inputs_.dip_music_off) v &= ~0x0002u;
    if (inputs_.dip_voice_off) v &= ~0x0004u;
    if (inputs_.dip_freeplay)  v &= ~0x0008u;
    if (inputs_.dip_stop)      v &= ~0x0010u;
    return v;
}

// ============================================================================
// IGS PGM 68000 Memory Bus (24-bit address space)
// ============================================================================

void PgmMachine::set_rom_read_overlay(uint32_t base_addr, const uint8_t* data, size_t len) {
    if (!data || len == 0u) {
        clear_rom_read_overlay();
        return;
    }
    const size_t clamped = std::min(len, rom_overlay_data_.size());
    rom_overlay_base_ = base_addr & 0xFFFFFFu;
    rom_overlay_len_  = static_cast<uint32_t>(clamped);
    std::memcpy(rom_overlay_data_.data(), data, clamped);
}

void PgmMachine::clear_rom_read_overlay() {
    rom_overlay_base_ = 0u;
    rom_overlay_len_  = 0u;
}

uint8_t PgmMachine::bus_read8(uint32_t addr) {
    const uint32_t a = addr & 0xFFFFFFu;

    // 0x000000..0x0FFFFF : PGM 68000 BIOS ROM (128 KB mirrored)
    if (a < 0x100000u) {
        if (roms_ && !roms_->maincpu.empty()) {
            return roms_->maincpu[a & 0x1FFFFu];
        }
        return 0;
    }

    // 0x100000..0x5FFFFF : Cart 68000 Program ROM
    if (a < 0x600000u) {
        if (rom_overlay_len_ != 0u && a >= rom_overlay_base_ && a < rom_overlay_base_ + rom_overlay_len_) {
            return rom_overlay_data_[a - rom_overlay_base_];
        }
        if (roms_ && a < roms_->maincpu.size()) {
            return roms_->maincpu[a];
        }
        return 0;
    }

    // 0x800000..0x8FFFFF : 128 KB Main Work RAM (mirrored every 0x20000)
    if (a >= 0x800000u && a < 0x900000u) {
        return mainram_[a & 0x1FFFFu];
    }

    // 0xC00000..0xC0000F : Sound latches & V3021 RTC (odd byte lanes)
    if (a == 0xC00003u) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(0); }
    if (a == 0xC00005u) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(1); }
    if (a == 0xC00007u) return rtc_.read();
    if (a == 0xC0000Du) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(2); }

    // 0xC10000..0xC1FFFF : 64 KB Z80 RAM
    if (a >= 0xC10000u && a < 0xC20000u) {
        sound_.run_z80_cycles(16);
        return sound_.m68k_ram_read8(static_cast<uint16_t>(a - 0xC10000u));
    }

    // All other regions are 16-bit word-mapped: read enclosing word & extract lane
    const uint16_t w = bus_read16(a & ~1u);
    return (a & 1u) ? static_cast<uint8_t>(w & 0xFFu) : static_cast<uint8_t>(w >> 8);
}

uint16_t PgmMachine::bus_read16(uint32_t addr) {
    const uint32_t a = addr & 0xFFFFFEu;

    // 0x000000..0x0FFFFF : BIOS ROM
    if (a < 0x100000u) {
        if (roms_ && roms_->maincpu.size() >= 0x20000u) {
            const uint32_t off = a & 0x1FFFEu;
            return (static_cast<uint16_t>(roms_->maincpu[off]) << 8) | roms_->maincpu[off + 1];
        }
        return 0;
    }

    // 0x100000..0x5FFFFF : Cart Program ROM
    if (a < 0x600000u) {
        if (rom_overlay_len_ != 0u && a + 1u >= rom_overlay_base_ && a < rom_overlay_base_ + rom_overlay_len_) {
            const uint8_t hi = (a >= rom_overlay_base_ && a < rom_overlay_base_ + rom_overlay_len_)
                                   ? rom_overlay_data_[a - rom_overlay_base_]
                                   : ((roms_ && a < roms_->maincpu.size()) ? roms_->maincpu[a] : 0u);
            const uint8_t lo = (a + 1u >= rom_overlay_base_ && a + 1u < rom_overlay_base_ + rom_overlay_len_)
                                   ? rom_overlay_data_[a + 1u - rom_overlay_base_]
                                   : ((roms_ && a + 1u < roms_->maincpu.size()) ? roms_->maincpu[a + 1u] : 0u);
            return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
        }
        if (roms_ && a + 1 < roms_->maincpu.size()) {
            return (static_cast<uint16_t>(roms_->maincpu[a]) << 8) | roms_->maincpu[a + 1];
        }
        return 0;
    }

    // 0x800000..0x8FFFFF : 128 KB Main Work RAM
    if (a >= 0x800000u && a < 0x900000u) {
        const uint32_t off = a & 0x1FFFEu;
        return (static_cast<uint16_t>(mainram_[off]) << 8) | mainram_[off + 1];
    }

    // 0x900000..0x9FFFFF : IGS023 Video RAM
    if (a >= 0x900000u && a < 0xA00000u) {
        return video_.videoram_read16(a - 0x900000u);
    }

    // 0xA00000..0xA013FF : Palette RAM
    if (a >= 0xA00000u && a < 0xA01400u) {
        return video_.palette_read16(a - 0xA00000u);
    }

    // 0xB00000..0xB0FFFF : IGS023 Video Registers
    if (a >= 0xB00000u && a < 0xB10000u) {
        return video_.videoregs_read16(a - 0xB00000u);
    }

    // 0xC00000..0xC0000F : Sound latches & RTC
    if (a == 0xC00002u) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(0); }
    if (a == 0xC00004u) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(1); }
    if (a == 0xC00006u) return rtc_.read();
    if (a == 0xC0000Cu) { sound_.run_z80_cycles(64); return sound_.m68k_latch_read(2); }

    // 0xC08000..0xC08007 : Input Ports
    if (a == 0xC08000u) return read_port_p1p2();
    if (a == 0xC08002u) return read_port_p3p4();
    if (a == 0xC08004u) return read_port_service();
    if (a == 0xC08006u) return read_port_dsw();

    // 0xC10000..0xC1FFFF : 64 KB Z80 RAM
    if (a >= 0xC10000u && a < 0xC20000u) {
        sound_.run_z80_cycles(16);
        const uint16_t off = static_cast<uint16_t>(a - 0xC10000u);
        return (static_cast<uint16_t>(sound_.m68k_ram_read8(off)) << 8)
             |  sound_.m68k_ram_read8(static_cast<uint16_t>(off + 1));
    }

    // 0xD00000..0xDFFFFF : IGS027A ARM7 Shared RAM (0xD00000+0x20000*n) & Latch (0xD10000+0x20000*n)
    if (a >= 0xD00000u && a < 0xE00000u) {
        if ((a & 0x10000u) == 0u) {
            return prot_.m68k_shareram_read16(a & 0xFFFFu);
        }
        prot_.run_cycles(64);
        return prot_.m68k_latch_read16();
    }

    return 0;
}

uint32_t PgmMachine::bus_read32(uint32_t addr) {
    return (static_cast<uint32_t>(bus_read16(addr)) << 16) | bus_read16(addr + 2u);
}

void PgmMachine::bus_write8(uint32_t addr, uint8_t val) {
    const uint32_t a = addr & 0xFFFFFFu;

    // 0x800000..0x8FFFFF : Main Work RAM
    if (a >= 0x800000u && a < 0x900000u) {
        mainram_[a & 0x1FFFFu] = val;
        return;
    }

    // 0xC00000..0xC0000F : Sound latches & RTC
    if (a == 0xC00003u) { sound_.m68k_latch_write(0, val); sound_.run_z80_cycles(256); return; }
    if (a == 0xC00005u) { sound_.m68k_latch_write(1, val); sound_.run_z80_cycles(64);  return; }
    if (a == 0xC00007u) { rtc_.write(val); return; }
    if (a == 0xC0000Du) { sound_.m68k_latch_write(2, val); sound_.run_z80_cycles(64);  return; }

    // 0xC10000..0xC1FFFF : Z80 RAM
    if (a >= 0xC10000u && a < 0xC20000u) {
        sound_.m68k_ram_write8(static_cast<uint16_t>(a - 0xC10000u), val);
        return;
    }

    // 0xD00000..0xDFFFFF : IGS027A Shared RAM & Latch (byte writes to latch always send `val`)
    if (a >= 0xD00000u && a < 0xE00000u) {
        if ((a & 0x10000u) == 0u) {
            const uint16_t data16 = (a & 1u) ? static_cast<uint16_t>(val) : (static_cast<uint16_t>(val) << 8);
            const uint16_t mask16 = (a & 1u) ? 0x00FFu : 0xFF00u;
            prot_.m68k_shareram_write16(a & 0xFFFEu, data16, mask16);
        } else {
            prot_.m68k_latch_write16(val, 0x00FFu);
            prot_.run_cycles(128);
        }
        return;
    }

    // Masked 16-bit write for word-mapped peripherals
    const uint16_t data16 = (a & 1u) ? static_cast<uint16_t>(val) : (static_cast<uint16_t>(val) << 8);
    const uint16_t mask16 = (a & 1u) ? 0x00FFu : 0xFF00u;
    const uint32_t wa = a & ~1u;

    if (wa >= 0x900000u && wa < 0xA00000u) {
        video_.videoram_write16(wa - 0x900000u, data16, mask16);
    } else if (wa >= 0xA00000u && wa < 0xA01400u) {
        video_.palette_write16(wa - 0xA00000u, data16, mask16);
    } else if (wa >= 0xB00000u && wa < 0xB10000u) {
        video_.videoregs_write16(wa - 0xB00000u, data16, mask16);
        update_m68k_irqs();
    }
}

void PgmMachine::bus_write16(uint32_t addr, uint16_t val) {
    const uint32_t a = addr & 0xFFFFFEu;

    // 0x700006 : Watchdog NOP
    if (a == 0x700006u) return;

    // 0x800000..0x8FFFFF : Main Work RAM
    if (a >= 0x800000u && a < 0x900000u) {
        const uint32_t off = a & 0x1FFFEu;
        mainram_[off]     = static_cast<uint8_t>(val >> 8);
        mainram_[off + 1] = static_cast<uint8_t>(val & 0xFFu);
        return;
    }

    // 0x900000..0x9FFFFF : IGS023 Video RAM
    if (a >= 0x900000u && a < 0xA00000u) {
        video_.videoram_write16(a - 0x900000u, val, 0xFFFFu);
        return;
    }

    // 0xA00000..0xA013FF : Palette RAM
    if (a >= 0xA00000u && a < 0xA01400u) {
        video_.palette_write16(a - 0xA00000u, val, 0xFFFFu);
        return;
    }

    // 0xB00000..0xB0FFFF : IGS023 Video Registers
    if (a >= 0xB00000u && a < 0xB10000u) {
        video_.videoregs_write16(a - 0xB00000u, val, 0xFFFFu);
        update_m68k_irqs();
        return;
    }

    // 0xC00000..0xC0000F : Sound latches, RTC, Z80 reset/ctrl
    if (a == 0xC00002u) { sound_.m68k_latch_write(0, static_cast<uint8_t>(val & 0xFFu)); sound_.run_z80_cycles(256); return; }
    if (a == 0xC00004u) { sound_.m68k_latch_write(1, static_cast<uint8_t>(val & 0xFFu)); sound_.run_z80_cycles(64);  return; }
    if (a == 0xC00006u) { rtc_.write(static_cast<uint8_t>(val & 0xFFu)); return; }
    if (a == 0xC00008u) { sound_.m68k_z80_reset_write(val); return; }
    if (a == 0xC0000Au) { sound_.m68k_z80_ctrl_write(val); return; }
    if (a == 0xC0000Cu) { sound_.m68k_latch_write(2, static_cast<uint8_t>(val & 0xFFu)); sound_.run_z80_cycles(64);  return; }

    // 0xC08006 : Coin counter (ignored)
    if (a == 0xC08006u) return;

    // 0xC10000..0xC1FFFF : Z80 RAM
    if (a >= 0xC10000u && a < 0xC20000u) {
        const uint16_t off = static_cast<uint16_t>(a - 0xC10000u);
        sound_.m68k_ram_write8(off, static_cast<uint8_t>(val >> 8));
        sound_.m68k_ram_write8(static_cast<uint16_t>(off + 1), static_cast<uint8_t>(val & 0xFFu));
        return;
    }

    // 0xD00000..0xDFFFFF : IGS027A ARM7 Shared RAM & Latch (mirrored every 0x20000)
    if (a >= 0xD00000u && a < 0xE00000u) {
        if ((a & 0x10000u) == 0u) {
            prot_.m68k_shareram_write16(a & 0xFFFFu, val, 0xFFFFu);
        } else {
            prot_.m68k_latch_write16(val, 0xFFFFu);
            prot_.run_cycles(128);
        }
        return;
    }
}

void PgmMachine::bus_write32(uint32_t addr, uint32_t val) {
    bus_write16(addr, static_cast<uint16_t>(val >> 16));
    bus_write16(addr + 2u, static_cast<uint16_t>(val & 0xFFFFu));
}

// ============================================================================
// Interrupts, Hooks, and Scanline-Stepped Frame Scheduler
// ============================================================================

void PgmMachine::update_m68k_irqs() {
    int level = 0;
    if (video_.irq6_pending())      level = 6;
    else if (video_.irq4_pending()) level = 4;
    if (cpu_backend_ == CpuBackend::Recompiled) {
        recomp_cpu_.set_irq_level(static_cast<uint8_t>(level));
    } else {
        m68k_set_irq(static_cast<unsigned int>(level));
    }
}

int PgmMachine::step_musashi_fallback(recomp::M68kState& s) {
    g_active_machine = this;
    m68k_set_irq(0);
    // Sync architectural state -> Musashi (SR first so A7/USP/ISP swap accurately)
    m68k_set_reg(M68K_REG_SR, s.sr & 0xA71Fu);
    for (int i = 0; i < 8; ++i) {
        m68k_set_reg(static_cast<m68k_register_t>(M68K_REG_D0 + i), s.d[i]);
    }
    for (int i = 0; i < 8; ++i) {
        m68k_set_reg(static_cast<m68k_register_t>(M68K_REG_A0 + i), s.a[i]);
    }
    if (s.sr & 0x2000u) {
        m68k_set_reg(M68K_REG_USP, s.usp);
    } else {
        m68k_set_reg(M68K_REG_ISP, s.ssp);
    }
    m68k_set_reg(M68K_REG_PC, s.pc & 0xFFFFFFu);

    const int used = m68k_execute(1);

    // Sync Musashi -> architectural state
    s.sr = static_cast<uint16_t>(m68k_get_reg(nullptr, M68K_REG_SR) & 0xA71Fu);
    for (int i = 0; i < 8; ++i) {
        s.d[i] = m68k_get_reg(nullptr, static_cast<m68k_register_t>(M68K_REG_D0 + i));
    }
    for (int i = 0; i < 8; ++i) {
        s.a[i] = m68k_get_reg(nullptr, static_cast<m68k_register_t>(M68K_REG_A0 + i));
    }
    if (s.sr & 0x2000u) {
        s.usp = m68k_get_reg(nullptr, M68K_REG_USP);
        s.ssp = s.a[7];
    } else {
        s.ssp = m68k_get_reg(nullptr, M68K_REG_ISP);
        s.usp = s.a[7];
    }
    s.pc = m68k_get_reg(nullptr, M68K_REG_PC) & 0xFFFFFFu;
    return used;
}

int PgmMachine::on_m68k_int_ack(int /*int_level*/) {
    // Hardware keeps IRQ4/IRQ6 asserted until 68K clears enable bit in IGS023 ctrl_w.
    return M68K_INT_ACK_AUTOVECTOR;
}

void PgmMachine::on_m68k_instr_hook(uint32_t pc) {
    m68k_insns_++;
    if (!reached_cart_code_ && pc >= 0x100000u && pc < 0x300000u) {
        reached_cart_code_ = true;
    }
    if (trace_enabled_) {
        traced_pcs_.insert(pc);
    }
}

void PgmMachine::run_frame(double z80_speed_scale) {
    g_active_machine = this;

    // 20 MHz 68000 + 20 MHz ARM7 + 8.4672 MHz Z80 over 264 scanlines @ 59.185606 Hz
    // Interleave all 3 CPUs in tight sub-line slices (4 slices/line) so 68K <-> ARM7
    // and 68K <-> Z80 handshakes complete with hardware-like latency.
    constexpr int kM68kCyclesPerLine = 1280;
    constexpr int kArm7CyclesPerLine = 1280;
    constexpr int kZ80CyclesPerLine  = 544;
    constexpr int kSlicesPerLine     = 4;
    constexpr int kM68kSlice         = kM68kCyclesPerLine / kSlicesPerLine;
    constexpr int kArm7Slice         = kArm7CyclesPerLine / kSlicesPerLine;
    const double  clamped_z80_scale  = std::clamp(z80_speed_scale, 0.35, 3.5);
    const double  z80_slice_f        = (static_cast<double>(kZ80CyclesPerLine) / kSlicesPerLine) * clamped_z80_scale;
    double        z80_accum          = 0.0;

    for (int line = 0; line < kScanlinesPerFrame; ++line) {
        video_.set_vpos(static_cast<uint16_t>(line));

        // Continuous 62-scanline IRQ4 divider
        if (++irq4_line_accum_ >= kIrq4LinePeriod) {
            irq4_line_accum_ -= kIrq4LinePeriod;
            video_.trigger_irq4_tick();
            update_m68k_irqs();
        }

        // VBlank rising edge at line 224:
        // 1. Render the completed visible frame (lines 0..223) BEFORE VBlank IRQ6
        //    updates scroll/palettes/VRAM for the next frame.
        // 2. Latch Sprite DMA + decode spritelist for the next frame and assert IRQ6.
        if (line == kVisibleScanlines) {
            video_.render_frame();
            video_.on_vblank_start(mainram_.data(), mainram_.size());
            update_m68k_irqs();
        }

        for (int s = 0; s < kSlicesPerLine; ++s) {
            if (cpu_backend_ == CpuBackend::Recompiled) {
                recomp_cpu_.execute_cycles(kM68kSlice, bus_adapter_);
                const uint32_t pc = recomp_cpu_.state().pc;
                if (!reached_cart_code_ && pc >= 0x100000u && pc < 0x300000u) {
                    reached_cart_code_ = true;
                }
            } else {
                m68k_execute(kM68kSlice);
            }
            prot_.run_cycles(kArm7Slice);
            z80_accum += z80_slice_f;
            const int z_ticks = static_cast<int>(z80_accum);
            z80_accum -= static_cast<double>(z_ticks);
            if (z_ticks > 0) {
                sound_.run_z80_cycles(z_ticks);
            }
        }
    }

    frame_count_++;
}

uint32_t PgmMachine::m68k_pc() const {
    if (cpu_backend_ == CpuBackend::Recompiled) {
        return recomp_cpu_.state().pc & 0xFFFFFFu;
    }
    return static_cast<uint32_t>(m68k_get_reg(nullptr, M68K_REG_PC));
}

uint32_t PgmMachine::m68k_sr() const {
    if (cpu_backend_ == CpuBackend::Recompiled) {
        return recomp_cpu_.state().sr;
    }
    return static_cast<uint32_t>(m68k_get_reg(nullptr, M68K_REG_SR));
}

uint64_t PgmMachine::m68k_instructions() const {
    if (cpu_backend_ == CpuBackend::Recompiled) {
        return recomp_cpu_.state().native_insns + recomp_cpu_.state().fallback_insns;
    }
    return m68k_insns_;
}

bool PgmMachine::write_trace_file(const std::filesystem::path& path) const {
    std::vector<uint32_t> sorted(traced_pcs_.begin(), traced_pcs_.end());
    std::sort(sorted.begin(), sorted.end());

    std::ofstream f(path);
    if (!f) return false;
    f << "# ddp2-recomp 68000 Execution PC Trace\n";
    f << "# Frames: " << frame_count_ << "  Unique PCs: " << sorted.size() << "\n";
    char buf[32];
    for (uint32_t pc : sorted) {
        std::snprintf(buf, sizeof(buf), "0x%06X\n", pc);
        f << buf;
    }
    return f.good();
}

namespace {

struct SavestateHeader {
    char     magic[8];
    uint32_t version;
    uint32_t payload_size;
    uint32_t payload_crc32;
};

constexpr char     kStateMagic[8] = { 'D', 'D', 'P', '2', 'S', 'T', '0', '1' };
constexpr uint32_t kStateVersion  = 1u;

} // namespace

bool PgmMachine::save_state_to_buffer(std::vector<uint8_t>& out) const {
    // Capture canonical MC68000 architectural state (works identically for Recompiled & Musashi!)
    recomp::M68kState cpu_state{};
    if (cpu_backend_ == CpuBackend::Recompiled) {
        cpu_state = recomp_cpu_.state();
    } else {
        cpu_state.sr = static_cast<uint16_t>(m68k_get_reg(nullptr, M68K_REG_SR) & 0xA71Fu);
        for (int i = 0; i < 8; ++i) {
            cpu_state.d[i] = m68k_get_reg(nullptr, static_cast<m68k_register_t>(M68K_REG_D0 + i));
            cpu_state.a[i] = m68k_get_reg(nullptr, static_cast<m68k_register_t>(M68K_REG_A0 + i));
        }
        if (cpu_state.sr & 0x2000u) {
            cpu_state.usp = m68k_get_reg(nullptr, M68K_REG_USP);
            cpu_state.ssp = cpu_state.a[7];
        } else {
            cpu_state.ssp = m68k_get_reg(nullptr, M68K_REG_ISP);
            cpu_state.usp = cpu_state.a[7];
        }
        cpu_state.pc = m68k_get_reg(nullptr, M68K_REG_PC) & 0xFFFFFFu;
        cpu_state.irq_level = video_.irq6_pending() ? 6u : (video_.irq4_pending() ? 4u : 0u);
    }

    std::vector<uint8_t> payload;
    payload.reserve(400u * 1024u);
    StateWriter w(payload);

    w.write_pod(cpu_state);
    w.write_array(mainram_);
    w.write_pod(irq4_line_accum_);
    w.write_pod(frame_count_);
    w.write_pod(reached_cart_code_);
    video_.save_state(w);
    prot_.save_state(w);
    sound_.save_state(w);
    rtc_.save_state(w);

    SavestateHeader hdr{};
    std::memcpy(hdr.magic, kStateMagic, sizeof(kStateMagic));
    hdr.version = kStateVersion;
    hdr.payload_size = static_cast<uint32_t>(payload.size());
    hdr.payload_crc32 = crc32_compute(payload.data(), payload.size());

    out.clear();
    out.resize(sizeof(hdr) + payload.size());
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    std::memcpy(out.data() + sizeof(hdr), payload.data(), payload.size());
    return true;
}

bool PgmMachine::load_state_from_buffer(const uint8_t* data, size_t size) {
    if (!data || size < sizeof(SavestateHeader)) return false;

    SavestateHeader hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));
    if (std::memcmp(hdr.magic, kStateMagic, sizeof(kStateMagic)) != 0) return false;
    if (hdr.version != kStateVersion) return false;
    if (sizeof(hdr) + hdr.payload_size != size) return false;

    const uint8_t* payload = data + sizeof(hdr);
    const uint32_t actual_crc = crc32_compute(payload, hdr.payload_size);
    if (actual_crc != hdr.payload_crc32) return false;

    StateReader r(payload, hdr.payload_size);
    recomp::M68kState cpu_state{};
    if (!r.read_pod(cpu_state)) return false;
    if (!r.read_array(mainram_)) return false;
    if (!r.read_pod(irq4_line_accum_)) return false;
    if (!r.read_pod(frame_count_)) return false;
    if (!r.read_pod(reached_cart_code_)) return false;
    if (!video_.load_state(r)) return false;
    if (!prot_.load_state(r)) return false;
    if (!sound_.load_state(r)) return false;
    if (!rtc_.load_state(r)) return false;

    // Restore 68000 state to BOTH RecompCpu and Musashi so states stay portable across backends
    recomp_cpu_.state() = cpu_state;

    g_active_machine = this;
    m68k_set_reg(M68K_REG_SR, cpu_state.sr & 0xA71Fu);
    for (int i = 0; i < 8; ++i) {
        m68k_set_reg(static_cast<m68k_register_t>(M68K_REG_D0 + i), cpu_state.d[i]);
        m68k_set_reg(static_cast<m68k_register_t>(M68K_REG_A0 + i), cpu_state.a[i]);
    }
    if (cpu_state.sr & 0x2000u) {
        m68k_set_reg(M68K_REG_USP, cpu_state.usp);
    } else {
        m68k_set_reg(M68K_REG_ISP, cpu_state.ssp);
    }
    m68k_set_reg(M68K_REG_PC, cpu_state.pc & 0xFFFFFFu);
    clear_rom_read_overlay();
    update_m68k_irqs();
    return true;
}

bool PgmMachine::save_state_file(const std::filesystem::path& path) const {
    std::vector<uint8_t> buf;
    if (!save_state_to_buffer(buf)) return false;

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return f.good();
}

bool PgmMachine::load_state_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamsize sz = f.tellg();
    if (sz <= 0) return false;
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!f.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
    return load_state_from_buffer(buf.data(), buf.size());
}

} // namespace ddp2::hw
