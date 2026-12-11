#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace ddp2::hw {

/// IGS PGM Sound Subsystem: Z80 (8.4672 MHz) + ICS2115 WaveFront 32-voice Synth (33.8688 MHz).
class PgmSoundSystem {
public:
    static constexpr uint32_t kIcsClockHz   = 33868800u;
    static constexpr uint32_t kZ80ClockHz   = 8467200u;  // 33.8688 MHz / 4
    static constexpr int      kOutputRateHz = 44100;

    PgmSoundSystem();
    ~PgmSoundSystem();

    /// Attach combined ICS2115 sample ROM (8 MB: BIOS @ 0x000000, Cart @ 0x400000).
    void attach_sample_rom(const std::vector<uint8_t>* sample_rom);

    void reset();

    // 68000 bus interface
    uint8_t m68k_ram_read8(uint16_t offset) const { return z80_ram_[offset]; }
    void    m68k_ram_write8(uint16_t offset, uint8_t data) { z80_ram_[offset] = data; }

    uint8_t m68k_latch_read(int idx) const { return latches_[idx & 3]; }
    void    m68k_latch_write(int idx, uint8_t data);

    /// 68000 writes 0x5050 to unhalt+reset Z80/ICS2115, other values halt Z80 during upload.
    void    m68k_z80_reset_write(uint16_t data);
    void    m68k_z80_ctrl_write(uint16_t data);

    /// Advance Z80 + ICS2115 timers by `z80_cycles` ticks (at 8.4672 MHz).
    void run_z80_cycles(int z80_cycles);

    /// Mix `num_frames` stereo int16 samples at `kOutputRateHz` into `out_stereo_i16` (2 * num_frames shorts).
    void mix_audio(int16_t* out_stereo_i16, int num_frames);

    // Diagnostics
    bool     z80_halted() const { return z80_halted_; }
    uint16_t z80_pc() const;
    int      active_voices() const;
    uint64_t z80_nmi_count() const { return nmi_count_; }

    // Direct ICS2115 register access (exposed for unit tests)
    uint8_t ics_read(uint8_t offset);
    void    ics_write(uint8_t offset, uint8_t data);

    void save_state(class StateWriter& w) const;
    bool load_state(class StateReader& r);

private:
    struct Impl;
    std::unique_ptr<Impl> z80_impl_;

    // Bit positions matching MAME `ics2115.h` bitfields (LSB = bit 0):
    // osc_ctrl: bit0=done, bit1=stop
    // osc_conf: bit0=ulaw, bit1=sixteenbit, bit3=loop, bit4=loop_bidir, bit5=irq, bit6=invert, bit7=irq_pending
    // vol_ctrl: bit0=done, bit1=stop, bit2=rollover, bit3=loop, bit4=loop_bidir, bit5=irq, bit6=invert, bit7=irq_pending
    struct IcsVoice {
        uint8_t  osc_conf = 0x02;
        uint8_t  osc_ctrl = 0x02;
        uint8_t  vol_ctrl = 0x01;
        uint16_t fc = 0;
        int32_t  osc_left = 0;
        uint32_t acc = 0;       // 20.12 fixed point sample address
        uint32_t start = 0;     // loop start (20.12)
        uint32_t end = 0;       // loop end (20.12)
        uint8_t  saddr = 0;     // static upper address bits [27:20]

        int32_t  vol_left = 0;
        int32_t  vol_add = 0;
        int32_t  vol_start = 0;
        int32_t  vol_end = 0;
        int32_t  vol_acc = 0;
        uint16_t vol_regacc = 0;
        uint8_t  vol_incr = 0;
        uint8_t  vol_pan = 0x7F;
        uint8_t  vol_mode = 0;
        std::array<uint16_t, 32> regs{};

        bool playing() const { return (osc_ctrl & 0x03u) == 0; }
        bool update_oscillator();
        bool update_volume_envelope();
    };

    struct IcsTimer {
        uint8_t  preset = 0;
        uint8_t  scale = 0;
        uint64_t period_ics_ticks = 0;
        int64_t  countdown = 0;
        bool     enabled = false;
    };

    void ics_reset();
    uint16_t ics_reg_read();
    void     ics_reg_write(uint16_t data, uint16_t mask);
    void     ics_recalc_timer(int idx);
    void     ics_recalc_irq();
    void     ics_advance_timers(int ics_ticks);
    int32_t  ics_get_sample(const IcsVoice& v) const;
    uint8_t  ics_read_rom(const IcsVoice& v, uint32_t byte_addr) const;
    void     ics_render_native_sample(int32_t& out_l, int32_t& out_r);

    const std::vector<uint8_t>* sample_rom_ = nullptr;
    std::array<uint8_t, 0x10000> z80_ram_{};
    std::array<uint8_t, 4> latches_{};

    bool z80_halted_ = true;
    bool z80_nmi_pending_ = false;
    uint64_t nmi_count_ = 0;

    // ICS2115 state
    std::array<IcsVoice, 32> voices_{};
    std::array<IcsTimer, 2> timers_{};
    std::array<uint16_t, 64> global_regs_{};
    uint8_t reg_select_ = 0;
    uint8_t osc_select_ = 0;
    uint8_t active_osc_ = 31;
    uint8_t irq_enabled_ = 0;
    uint8_t irq_pending_ = 0;
    bool    irq_on_ = false;
    uint16_t data_latch_ = 0;

    // Native-to-44100 Hz linear resampler state
    double  resample_phase_ = 0.0;
    int32_t prev_l_ = 0;
    int32_t prev_r_ = 0;
    int32_t curr_l_ = 0;
    int32_t curr_r_ = 0;

    // Precomputed ICS2115 lookup tables
    std::array<int16_t, 256>   ulaw_table_{};
    std::array<uint16_t, 4096> vol_table_{};
    std::array<uint16_t, 256>  panlaw_table_{};
};

} // namespace ddp2::hw
