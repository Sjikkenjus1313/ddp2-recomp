#include "ddp2/hw/ics2115_audio.h"

#define CHIPS_IMPL
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include "z80.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ddp2::hw {

struct PgmSoundSystem::Impl {
    z80_t cpu{};
    uint64_t pins = 0;
};

PgmSoundSystem::PgmSoundSystem() : z80_impl_(std::make_unique<Impl>()) {
    // Hardware-measured ICS2115 volume table
    for (int i = 0; i < 4096; ++i) {
        const uint8_t exp = static_cast<uint8_t>(i >> 8);
        const uint8_t mant = static_cast<uint8_t>(i & 0xFF);
        if (exp == 0) {
            vol_table_[i] = mant >> 7;
        } else {
            vol_table_[i] = static_cast<uint16_t>((((0x100u | mant) << (exp - 1)) + 0xFFu) >> 8);
        }
    }

    // MIL-STD-188-113 u-Law table (matches MAME ics2115_device)
    uint16_t lut[8];
    constexpr uint16_t kLutInit = 33u << 2;
    for (int i = 0; i < 8; ++i) {
        lut[i] = static_cast<uint16_t>((kLutInit << i) - kLutInit);
    }
    for (unsigned i = 0; i < 256u; ++i) {
        const uint8_t exp = static_cast<uint8_t>((~i >> 4) & 0x07u);
        const uint8_t mant = static_cast<uint8_t>(~i & 0x0Fu);
        const int16_t val = static_cast<int16_t>(lut[exp] + (mant << (exp + 3)));
        ulaw_table_[i] = (i & 0x80u) ? static_cast<int16_t>(-val) : val;
    }

    reset();
}

PgmSoundSystem::~PgmSoundSystem() = default;

void PgmSoundSystem::attach_sample_rom(const std::vector<uint8_t>* sample_rom) {
    sample_rom_ = sample_rom;
}

void PgmSoundSystem::reset() {
    z80_ram_.fill(0);
    latches_.fill(0);
    z80_halted_ = true; // PGM boots with Z80 halted until 68000 uploads sound driver & writes 0x5050
    z80_nmi_pending_ = false;
    nmi_count_ = 0;
    z80_impl_->pins = z80_init(&z80_impl_->cpu);
    ics_reset();
}

void PgmSoundSystem::ics_reset() {
    for (auto& v : voices_) {
        v = IcsVoice{};
    }
    for (auto& t : timers_) {
        t = IcsTimer{};
    }
    global_regs_.fill(0);
    reg_select_ = 0;
    osc_select_ = 0;
    active_osc_ = 31;
    irq_enabled_ = 0;
    irq_pending_ = 0;
    irq_on_ = false;
    data_latch_ = 0;
}

void PgmSoundSystem::m68k_latch_write(int idx, uint8_t data) {
    latches_[idx & 3] = data;
    if (idx == 0) {
        z80_nmi_pending_ = true;
        nmi_count_++;
    }
}

void PgmSoundSystem::m68k_z80_reset_write(uint16_t data) {
    if (data == 0x5050u) {
        ics_reset();
        z80_halted_ = false;
        z80_nmi_pending_ = false;
        z80_impl_->pins = z80_reset(&z80_impl_->cpu);
    } else {
        z80_halted_ = true;
    }
}

void PgmSoundSystem::m68k_z80_ctrl_write(uint16_t /*data*/) {
    // Bus request semaphore (0x45D3 before access, 0x0A0A after); Z80 shares RAM synchronously here
}

uint16_t PgmSoundSystem::z80_pc() const {
    return z80_impl_->cpu.pc;
}

int PgmSoundSystem::active_voices() const {
    int cnt = 0;
    for (int i = 0; i <= active_osc_ && i < 32; ++i) {
        if (voices_[i].playing()) ++cnt;
    }
    return cnt;
}

void PgmSoundSystem::ics_recalc_timer(int idx) {
    auto& t = timers_[idx & 1];
    uint64_t period = static_cast<uint64_t>((t.scale & 0x1Fu) + 1u) * static_cast<uint64_t>(t.preset + 1u);
    period <<= (4u + (t.scale >> 5));
    if (period != t.period_ics_ticks) {
        t.period_ics_ticks = period;
        t.countdown = static_cast<int64_t>(period);
        t.enabled = (t.preset != 0 || t.scale != 0);
    }
}

void PgmSoundSystem::ics_recalc_irq() {
    bool irq = (irq_pending_ & irq_enabled_) != 0;
    for (int i = 0; !irq && i < 32; ++i) {
        const auto& v = voices_[i];
        if ((v.osc_conf & 0xC0u) == 0xC0u) irq = true;
        if ((v.vol_ctrl & 0xC0u) == 0xC0u) irq = true;
    }
    irq_on_ = irq;
}

void PgmSoundSystem::ics_advance_timers(int ics_ticks) {
    bool changed = false;
    for (int i = 0; i < 2; ++i) {
        auto& t = timers_[i];
        if (!t.enabled || t.period_ics_ticks == 0) continue;
        t.countdown -= ics_ticks;
        if (t.countdown <= 0) {
            t.countdown += static_cast<int64_t>(t.period_ics_ticks);
            if (t.countdown <= 0) t.countdown = static_cast<int64_t>(t.period_ics_ticks);
            irq_pending_ |= static_cast<uint8_t>(1u << i);
            changed = true;
        }
    }
    if (changed) {
        ics_recalc_irq();
    }
}

uint8_t PgmSoundSystem::ics_read(uint8_t offset) {
    switch (offset & 3u) {
        case 0: {
            uint8_t ret = 0;
            if (irq_on_) {
                ret |= 0x80u;
                if (irq_enabled_ && (irq_pending_ & 3u)) {
                    ret |= 0x01u;
                }
                for (int i = 0; i <= active_osc_ && i < 32; ++i) {
                    if (voices_[i].osc_conf & 0x80u) {
                        ret |= 0x02u;
                        break;
                    }
                }
            }
            return ret;
        }
        case 1:
            return reg_select_;
        case 2:
            data_latch_ = ics_reg_read();
            return static_cast<uint8_t>(data_latch_ & 0xFFu);
        case 3:
            data_latch_ = ics_reg_read();
            return static_cast<uint8_t>(data_latch_ >> 8);
    }
    return 0;
}

void PgmSoundSystem::ics_write(uint8_t offset, uint8_t data) {
    switch (offset & 3u) {
        case 1:
            reg_select_ = data;
            break;
        case 2:
            ics_reg_write(data, 0x00FFu);
            break;
        case 3:
            ics_reg_write(static_cast<uint16_t>(data) << 8, 0xFF00u);
            break;
        default:
            break;
    }
}

uint16_t PgmSoundSystem::ics_reg_read() {
    auto& v = voices_[osc_select_ & 31u];
    switch (reg_select_) {
        case 0x00: return static_cast<uint16_t>(v.osc_conf) << 8;
        case 0x01: return v.fc;
        case 0x02: return static_cast<uint16_t>(v.start >> 16);
        case 0x03: return static_cast<uint16_t>(v.start & 0xFFFFu);
        case 0x04: return static_cast<uint16_t>(v.end >> 16);
        case 0x05: return static_cast<uint16_t>(v.end & 0xFFFFu);
        case 0x06: return static_cast<uint16_t>(v.vol_incr) << 8;
        case 0x07: return static_cast<uint16_t>(v.vol_start >> 18);
        case 0x08: return static_cast<uint16_t>(v.vol_end >> 18);
        case 0x09: return static_cast<uint16_t>(v.vol_acc >> 10);
        case 0x0A: return static_cast<uint16_t>(v.acc >> 16);
        case 0x0B: return static_cast<uint16_t>(v.acc & 0xFFFFu);
        case 0x0C: return static_cast<uint16_t>(v.vol_pan) << 8;
        case 0x0D: {
            const uint8_t res = v.vol_ctrl;
            v.vol_ctrl &= 0x7Fu;
            ics_recalc_irq();
            return static_cast<uint16_t>(res) << 8;
        }
        case 0x0E: return static_cast<uint16_t>(active_osc_) << 8;
        case 0x0F: {
            // Oscillator interrupt source poll
            for (int i = 0; i <= active_osc_ && i < 32; ++i) {
                if (voices_[i].osc_conf & 0x80u) {
                    voices_[i].osc_conf &= 0x7Fu;
                    ics_recalc_irq();
                    return static_cast<uint16_t>(i | 0x80u);
                }
                if (voices_[i].vol_ctrl & 0x80u) {
                    voices_[i].vol_ctrl &= 0x7Fu;
                    ics_recalc_irq();
                    return static_cast<uint16_t>(i | 0x40u);
                }
            }
            return 0xFFu;
        }
        case 0x10: return static_cast<uint16_t>(v.osc_ctrl) << 8;
        case 0x11: return static_cast<uint16_t>(v.saddr) << 8;
        case 0x40: // Timer 1 status / clear
            irq_pending_ &= ~0x01u;
            ics_recalc_irq();
            return timers_[0].preset;
        case 0x41: // Timer 2 status / clear
            irq_pending_ &= ~0x02u;
            ics_recalc_irq();
            return timers_[1].preset;
        case 0x43:
            return static_cast<uint16_t>(irq_pending_ & 3u);
        case 0x4A:
            return irq_pending_;
        case 0x4B:
            return 0x80u;
        case 0x4C:
            return 0x01u; // ICS2115 revision
        default:
            if (reg_select_ < 0x20) return v.regs[reg_select_];
            if (reg_select_ >= 0x40 && reg_select_ < 0x80) return global_regs_[reg_select_ - 0x40];
            return 0;
    }
}

void PgmSoundSystem::ics_reg_write(uint16_t data, uint16_t mask) {
    auto& v = voices_[osc_select_ & 31u];
    if (reg_select_ < 0x20) {
        v.regs[reg_select_] = static_cast<uint16_t>((v.regs[reg_select_] & ~mask) | (data & mask));
    } else if (reg_select_ >= 0x40 && reg_select_ < 0x80) {
        auto& g = global_regs_[reg_select_ - 0x40];
        g = static_cast<uint16_t>((g & ~mask) | (data & mask));
    }

    const bool hi = (mask & 0xFF00u) != 0;
    const bool lo = (mask & 0x00FFu) != 0;

    switch (reg_select_) {
        case 0x00:
            if (hi) {
                v.osc_conf = static_cast<uint8_t>((v.osc_conf & 0x80u) | ((data >> 8) & 0x7Fu));
                ics_recalc_irq();
            }
            break;
        case 0x01:
            if (hi) v.fc = static_cast<uint16_t>((v.fc & 0x00FEu) | (data & 0xFF00u));
            if (lo) v.fc = static_cast<uint16_t>((v.fc & 0xFF00u) | (data & 0x00FEu));
            break;
        case 0x02:
            if (hi) v.start = (v.start & 0x00FFFFFFu) | (static_cast<uint32_t>(data & 0xFF00u) << 16);
            if (lo) v.start = (v.start & 0xFF00FFFFu) | (static_cast<uint32_t>(data & 0x00FFu) << 16);
            break;
        case 0x03:
            if (hi) v.start = (v.start & 0xFFFF00FFu) | (data & 0xFF00u);
            break;
        case 0x04:
            if (hi) v.end = (v.end & 0x00FFFFFFu) | (static_cast<uint32_t>(data & 0xFF00u) << 16);
            if (lo) v.end = (v.end & 0xFF00FFFFu) | (static_cast<uint32_t>(data & 0x00FFu) << 16);
            break;
        case 0x05:
            if (hi) v.end = (v.end & 0xFFFF00FFu) | (data & 0xFF00u);
            break;
        case 0x06:
            if (hi) v.vol_incr = static_cast<uint8_t>(data >> 8);
            break;
        case 0x07:
            if (lo) v.vol_start = static_cast<uint32_t>(data & 0xFFu) << 18;
            break;
        case 0x08:
            if (lo) v.vol_end = static_cast<uint32_t>(data & 0xFFu) << 18;
            break;
        case 0x09:
            if (hi) v.vol_regacc = static_cast<uint16_t>((v.vol_regacc & 0x00FFu) | (data & 0xFF00u));
            if (lo) v.vol_regacc = static_cast<uint16_t>((v.vol_regacc & 0xFF00u) | (data & 0x00FFu));
            v.vol_acc = static_cast<uint32_t>(v.vol_regacc) << 10;
            break;
        case 0x0A:
            if (hi) v.acc = (v.acc & 0x00FFFFFFu) | (static_cast<uint32_t>(data & 0xFF00u) << 16);
            if (lo) v.acc = (v.acc & 0xFF00FFFFu) | (static_cast<uint32_t>(data & 0x00FFu) << 16);
            break;
        case 0x0B:
            if (hi) v.acc = (v.acc & 0xFFFF00FFu) | (data & 0xFF00u);
            if (lo) v.acc = (v.acc & 0xFFFFFF00u) | (data & 0x00F8u);
            break;
        case 0x0C:
            if (hi) v.vol_pan = static_cast<uint8_t>(data >> 8);
            break;
        case 0x0D:
            if (hi) {
                v.vol_ctrl = static_cast<uint8_t>((v.vol_ctrl & 0x80u) | ((data >> 8) & 0x7Fu));
                ics_recalc_irq();
            }
            break;
        case 0x0E:
            if (hi) {
                active_osc_ = static_cast<uint8_t>((data >> 8) & 0x1Fu);
            }
            break;
        case 0x10:
            if (hi) {
                const uint8_t d = static_cast<uint8_t>(data >> 8);
                v.osc_ctrl = d & 3u;
                if ((v.osc_ctrl & 1u) != 0) {
                    v.vol_ctrl |= 1u;
                }
            }
            break;
        case 0x11:
            if (hi) v.saddr = static_cast<uint8_t>(data >> 8);
            break;
        case 0x12:
            if (hi) v.vol_mode = static_cast<uint8_t>(data >> 8);
            break;
        case 0x40:
        case 0x41:
            if (lo) {
                timers_[reg_select_ & 1u].preset = static_cast<uint8_t>(data & 0xFFu);
                ics_recalc_timer(reg_select_ & 1u);
            }
            break;
        case 0x42:
        case 0x43:
            if (lo) {
                timers_[reg_select_ & 1u].scale = static_cast<uint8_t>(data & 0xFFu);
                ics_recalc_timer(reg_select_ & 1u);
            }
            break;
        case 0x4A:
            if (lo) {
                irq_enabled_ = static_cast<uint8_t>(data & 0xFFu);
                ics_recalc_irq();
            }
            break;
        case 0x4F:
            if (lo) {
                osc_select_ = static_cast<uint8_t>((data & 0xFFu) % (1u + active_osc_));
            }
            break;
        default:
            break;
    }
}

void PgmSoundSystem::run_z80_cycles(int z80_cycles) {
    if (z80_halted_ || z80_cycles <= 0) {
        return;
    }

    // ICS2115 runs at 4x Z80 clock (33.8688 MHz vs 8.4672 MHz)
    ics_advance_timers(z80_cycles * 4);

    uint64_t pins = z80_impl_->pins;
    for (int i = 0; i < z80_cycles; ++i) {
        if (irq_on_) {
            pins |= Z80_INT;
        } else {
            pins &= ~Z80_INT;
        }

        if (z80_nmi_pending_) {
            pins |= Z80_NMI;
            z80_nmi_pending_ = false;
        } else {
            pins &= ~Z80_NMI;
        }

        pins = z80_tick(&z80_impl_->cpu, pins);

        if (pins & Z80_MREQ) {
            const uint16_t addr = Z80_GET_ADDR(pins);
            if (pins & Z80_RD) {
                Z80_SET_DATA(pins, z80_ram_[addr]);
            } else if (pins & Z80_WR) {
                z80_ram_[addr] = Z80_GET_DATA(pins);
            }
        } else if (pins & Z80_IORQ) {
            if (pins & Z80_M1) {
                // Interrupt acknowledge cycle (IM1 / IM0 vector 0xFF)
                Z80_SET_DATA(pins, 0xFFu);
            } else {
                const uint16_t port = Z80_GET_ADDR(pins);
                if (pins & Z80_RD) {
                    uint8_t val = 0xFFu;
                    if (port >= 0x8000u && port <= 0x8003u) {
                        val = ics_read(static_cast<uint8_t>(port - 0x8000u));
                    } else if (port >= 0x8100u && port <= 0x81FFu) {
                        val = latches_[2];
                    } else if (port >= 0x8200u && port <= 0x82FFu) {
                        val = latches_[0];
                    } else if (port >= 0x8400u && port <= 0x84FFu) {
                        val = latches_[1];
                    }
                    Z80_SET_DATA(pins, val);
                } else if (pins & Z80_WR) {
                    const uint8_t val = Z80_GET_DATA(pins);
                    if (port >= 0x8000u && port <= 0x8003u) {
                        ics_write(static_cast<uint8_t>(port - 0x8000u), val);
                    } else if (port >= 0x8100u && port <= 0x81FFu) {
                        latches_[2] = val;
                    } else if (port >= 0x8200u && port <= 0x82FFu) {
                        latches_[0] = val;
                    } else if (port >= 0x8400u && port <= 0x84FFu) {
                        latches_[1] = val;
                    }
                }
            }
        }
    }
    z80_impl_->pins = pins;
}

uint8_t PgmSoundSystem::ics_read_rom(const IcsVoice& v, uint32_t byte_addr) const {
    if (!sample_rom_ || sample_rom_->empty()) return 0;
    const uint32_t full = ((static_cast<uint32_t>(v.saddr) << 20) & 0xFFFFFFu) | (byte_addr & 0xFFFFFu);
    if (full < sample_rom_->size()) {
        return (*sample_rom_)[full];
    }
    return 0;
}

int32_t PgmSoundSystem::ics_get_sample(const IcsVoice& v) const {
    const uint32_t cur = v.acc >> 12;
    const uint32_t nxt = cur + ((v.osc_conf & 0x10u) ? 2u : 1u);

    int32_t s1 = 0, s2 = 0;
    if (v.osc_conf & 0x20u) {
        // u-Law
        s1 = ulaw_table_[ics_read_rom(v, cur)];
        s2 = ulaw_table_[ics_read_rom(v, nxt)];
    } else if ((v.osc_conf & 0x10u) == 0) {
        // Signed 8-bit PCM
        s1 = static_cast<int32_t>(static_cast<int8_t>(ics_read_rom(v, cur))) << 8;
        s2 = static_cast<int32_t>(static_cast<int8_t>(ics_read_rom(v, nxt))) << 8;
    } else {
        // Signed 16-bit LE PCM
        s1 = static_cast<int16_t>(ics_read_rom(v, cur) | (static_cast<uint16_t>(ics_read_rom(v, cur + 1)) << 8));
        s2 = static_cast<int16_t>(ics_read_rom(v, nxt) | (static_cast<uint16_t>(ics_read_rom(v, nxt + 1)) << 8));
    }

    const int32_t fract = static_cast<int32_t>((v.acc & 0xFF8u) >> 3);
    return ((s1 << 9) + ((s2 - s1) * fract)) >> 9;
}

void PgmSoundSystem::mix_audio(int16_t* out_stereo_i16, int num_frames) {
    if (!out_stereo_i16 || num_frames <= 0) return;

    // Native ICS2115 sample rate = 33868800 / ((active_osc + 1) * 32)
    // Scale oscillator phase increment to host output rate (44100 Hz).
    const double native_rate = static_cast<double>(kIcsClockHz) / static_cast<double>((active_osc_ + 1) * 32);
    const double rate_ratio = native_rate / static_cast<double>(kOutputRateHz);

    for (int f = 0; f < num_frames; ++f) {
        int64_t mix_l = 0;
        int64_t mix_r = 0;

        for (int i = 0; i <= active_osc_ && i < 32; ++i) {
            auto& v = voices_[i];
            if (!v.playing()) continue;

            const int32_t raw = ics_get_sample(v);
            const uint32_t vidx = std::min<uint32_t>(4095u, v.vol_acc >> 14);
            const int32_t gain = vol_table_[vidx];
            const int32_t scaled = (raw * gain) >> 14;

            const int32_t pan_r = static_cast<int32_t>(v.vol_pan);
            const int32_t pan_l = 255 - pan_r;
            mix_l += (scaled * pan_l) >> 8;
            mix_r += (scaled * pan_r) >> 8;

            // Advance oscillator phase
            const uint32_t step = static_cast<uint32_t>(static_cast<double>(v.fc << 2) * rate_ratio);
            if ((v.osc_conf & 0x01u) == 0) {
                v.acc += step;
                if (v.acc >= v.end) {
                    if (v.osc_conf & 0x02u) {
                        v.acc = v.start + (v.acc - v.end);
                    } else {
                        v.osc_ctrl |= 1u;
                        if (v.osc_conf & 0x40u) {
                            v.osc_conf |= 0x80u;
                            ics_recalc_irq();
                        }
                    }
                }
            } else {
                if (v.acc <= v.start + step) {
                    if (v.osc_conf & 0x02u) {
                        v.acc = v.end;
                    } else {
                        v.osc_ctrl |= 1u;
                    }
                } else {
                    v.acc -= step;
                }
            }
        }

        // Soft clip & boost to pleasant audible level
        mix_l = std::clamp<int64_t>(mix_l / 2, -32768, 32767);
        mix_r = std::clamp<int64_t>(mix_r / 2, -32768, 32767);
        out_stereo_i16[f * 2 + 0] = static_cast<int16_t>(mix_l);
        out_stereo_i16[f * 2 + 1] = static_cast<int16_t>(mix_r);
    }
}

} // namespace ddp2::hw
