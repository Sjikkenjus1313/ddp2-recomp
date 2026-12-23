#pragma once

#include "ddp2/hw/ics2115_audio.h"
#include "ddp2/hw/igs023_video.h"
#include "ddp2/hw/igs027a_prot.h"
#include "ddp2/hw/v3021_rtc.h"
#include "ddp2/recomp/recomp_runtime.h"
#include "ddp2/rom_loader.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace ddp2::hw {

enum class CpuBackend : uint8_t {
    Musashi = 0,
    Recompiled = 1,
};

/// Active-LOW IGS PGM arcade input state (true = pressed -> bit cleared to 0).
struct PgmInputState {
    // Player 1
    bool p1_start = false;
    bool p1_up = false;
    bool p1_down = false;
    bool p1_left = false;
    bool p1_right = false;
    bool p1_b1 = false; // Shot / Laser
    bool p1_b2 = false; // Bomb
    bool p1_b3 = false; // Energy / C
    bool p1_b4 = false;

    // Player 2
    bool p2_start = false;
    bool p2_up = false;
    bool p2_down = false;
    bool p2_left = false;
    bool p2_right = false;
    bool p2_b1 = false;
    bool p2_b2 = false;
    bool p2_b3 = false;
    bool p2_b4 = false;

    // Service / Coins / DIPs
    bool coin1 = false;
    bool coin2 = false;
    bool test_btn = false;
    bool service_btn = false;
    bool dip_service = false;
    bool dip_music_off = false; // bit 1 active-LOW: true -> Music OFF
    bool dip_voice_off = false; // bit 2 active-LOW: true -> Voice OFF
    bool dip_freeplay = true;   // bit 3 active-LOW: Default Free Play ON
    bool dip_stop = false;      // bit 4 active-LOW: Stop / Hardware Freeze
};

/// Native IGS PGM Motherboard Shell for DoDonPachi II: Bee Storm.
/// Connects:
///  - Statically Recompiled Native MC68000 C++ Runtime (Milestone 3) OR Reference Musashi MC68000 (Milestone 2)
///  - IGS023 Live Video Processor (448x224, 59.1856 Hz, IRQ4/IRQ6, Sprite DMA)
///  - IGS027A (55857F) ARM7 Protection Co-Processor (20 MHz)
///  - Z80 (8.4672 MHz) + ICS2115 WaveFront Audio Synth
///  - V3021 Serial RTC + 128 KB Main Work RAM / NVRAM
class PgmMachine {
public:
    static constexpr double   kFrameRateHz      = 59.185606;
    static constexpr uint32_t kM68kClockHz      = 20000000u;
    static constexpr uint32_t kArm7ClockHz      = 20000000u;
    static constexpr int      kScanlinesPerFrame = 264;
    static constexpr int      kVisibleScanlines  = 224;
    static constexpr int      kIrq4LinePeriod    = 62;

    PgmMachine();
    ~PgmMachine();

    /// Load ROM regions from a verified LoadedRomSet and reset all CPUs/peripherals.
    void init(const LoadedRomSet& roms);
    void reset();

    /// Attach a statically recompiled 68000 module (switches execution to native C++!).
    void set_recomp_module(const recomp::RecompModuleDescriptor* desc);
    CpuBackend cpu_backend() const { return cpu_backend_; }
    recomp::RecompCpu& recomp_cpu() { return recomp_cpu_; }
    const recomp::RecompCpu& recomp_cpu() const { return recomp_cpu_; }
    double native_ratio_percent() const {
        return (cpu_backend_ == CpuBackend::Recompiled) ? recomp_cpu_.native_ratio_percent() : 0.0;
    }

    /// Run one full hardware frame (264 scanlines @ 59.1856 Hz) and render IGS023 framebuffer.
    /// `z80_speed_scale` scales Z80/ICS2115 ticks relative to the 68000 frame (1.0 / gameplay_speed)
    /// so music stays 100% locked to original tempo/pitch during CAVE slowdown OR Death Label turbo!
    void run_frame(double z80_speed_scale = 1.0);

    /// Optional persistent SRAM/NVRAM load & save (128 KB main RAM).
    bool load_nvram(const std::filesystem::path& path);
    bool save_nvram(const std::filesystem::path& path) const;

    /// Full hardware savestates (68000/RecompCpu + 128KB RAM + IGS023 + ARM7/IGS027A + Z80/ICS2115 + RTC).
    bool save_state_to_buffer(std::vector<uint8_t>& out) const;
    bool load_state_from_buffer(const uint8_t* data, size_t size);
    bool save_state_file(const std::filesystem::path& path) const;
    bool load_state_file(const std::filesystem::path& path);

    /// Input state
    PgmInputState& inputs() { return inputs_; }
    const PgmInputState& inputs() const { return inputs_; }

    /// Hardware subsystems
    Igs023Video&    video() { return video_; }
    const Igs023Video& video() const { return video_; }
    Igs027aProt&    prot()  { return prot_; }
    const Igs027aProt& prot() const { return prot_; }
    PgmSoundSystem& sound() { return sound_; }
    const PgmSoundSystem& sound() const { return sound_; }
    const std::array<uint8_t, 0x20000>& main_ram() const { return mainram_; }

    /// 68000 Bus Accessors (used by Musashi in M2 and statically recompiled C++ in M3!)
    uint8_t  bus_read8(uint32_t addr);
    uint16_t bus_read16(uint32_t addr);
    uint32_t bus_read32(uint32_t addr);
    void     bus_write8(uint32_t addr, uint8_t val);
    void     bus_write16(uint32_t addr, uint16_t val);
    void     bus_write32(uint32_t addr, uint32_t val);

    /// Temporary 1-frame Cart ROM read overlay (used by Arrange Mode's native stage-script
    /// flying-enemy multiplier to place a non-triggering sentinel right after a replayed 22B record).
    void set_rom_read_overlay(uint32_t base_addr, const uint8_t* data, size_t len);
    void clear_rom_read_overlay();
    bool has_rom_read_overlay() const { return rom_overlay_len_ > 0u; }

    /// Musashi hooks (called by global C trampoline)
    int  on_m68k_int_ack(int int_level);
    void on_m68k_instr_hook(uint32_t pc);

    /// Execution tracing (records unique executed 68000 PCs for Milestone 3 static recompiler!)
    void set_trace_enabled(bool enabled) { trace_enabled_ = enabled; }
    bool trace_enabled() const { return trace_enabled_; }
    bool write_trace_file(const std::filesystem::path& path) const;
    size_t traced_pc_count() const { return traced_pcs_.size(); }

    // Diagnostics
    uint32_t m68k_pc() const;
    uint32_t m68k_sr() const;
    uint64_t frame_count() const { return frame_count_; }
    uint64_t m68k_instructions() const;
    bool     reached_cart_code() const { return reached_cart_code_; }

private:
    struct BusAdapter final : public recomp::IM68kBus {
        PgmMachine* owner = nullptr;
        uint8_t  read8(uint32_t addr) override { return owner->bus_read8(addr); }
        uint16_t read16(uint32_t addr) override { return owner->bus_read16(addr); }
        uint32_t read32(uint32_t addr) override { return owner->bus_read32(addr); }
        void     write8(uint32_t addr, uint8_t val) override { owner->bus_write8(addr, val); }
        void     write16(uint32_t addr, uint16_t val) override { owner->bus_write16(addr, val); }
        void     write32(uint32_t addr, uint32_t val) override { owner->bus_write32(addr, val); }
    };

    void update_m68k_irqs();
    int  step_musashi_fallback(recomp::M68kState& s);
    uint16_t read_port_p1p2() const;
    uint16_t read_port_p3p4() const;
    uint16_t read_port_service() const;
    uint16_t read_port_dsw() const;

    const LoadedRomSet* roms_ = nullptr;
    std::array<uint8_t, 0x20000> mainram_{}; // 128 KB Main Work RAM (big-endian bytes)
    uint32_t rom_overlay_base_ = 0u;
    uint32_t rom_overlay_len_  = 0u;
    std::array<uint8_t, 64> rom_overlay_data_{};

    CpuBackend        cpu_backend_ = CpuBackend::Musashi;
    recomp::RecompCpu recomp_cpu_;
    BusAdapter        bus_adapter_;

    Igs023Video    video_;
    Igs027aProt    prot_;
    PgmSoundSystem sound_;
    V3021Rtc       rtc_;
    PgmInputState  inputs_;

    int      irq4_line_accum_ = 0;
    uint64_t frame_count_ = 0;
    uint64_t m68k_insns_ = 0;
    bool     reached_cart_code_ = false;
    bool     trace_enabled_ = false;
    std::unordered_set<uint32_t> traced_pcs_;
};

} // namespace ddp2::hw
