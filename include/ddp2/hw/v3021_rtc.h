#pragma once

#include "ddp2/hw/state_serializer.h"

#include <array>
#include <cstdint>

namespace ddp2::hw {

/// EM Microelectronic V3021 Serial Real-Time Clock (used on IGS PGM @ 0xC00007).
class V3021Rtc {
public:
    V3021Rtc();

    void reset();

    /// Parallel-mapped single-bit read/write matching IGS PGM hardware & MAME v3021_device.
    uint8_t read();
    void write(uint8_t data);

    /// Sync internal BCD clock registers from host local time.
    void sync_from_host_clock();

    void save_state(StateWriter& w) const;
    bool load_state(StateReader& r);

private:
    void pulse_cs();
    void copy_clock_to_ram();
    void copy_ram_to_clock();

    uint8_t io_ = 0;
    uint8_t addr_ = 0;
    uint8_t data_ = 0;
    uint8_t cnt_ = 0;
    uint8_t mode_ = 0; // 0 = shifting 4-bit address, 1 = shifting 8-bit data
    std::array<uint8_t, 16> ram_{};

    // BCD clock fields
    uint8_t sec_ = 0;
    uint8_t min_ = 0;
    uint8_t hour_ = 0;
    uint8_t day_ = 1;
    uint8_t month_ = 1;
    uint8_t year_ = 1;
    uint8_t wday_ = 1;
    uint8_t wnum_ = 1;
};

} // namespace ddp2::hw
