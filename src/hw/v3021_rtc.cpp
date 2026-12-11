#include "ddp2/hw/v3021_rtc.h"

#include <ctime>

namespace ddp2::hw {

namespace {

inline uint8_t to_bcd(int v) {
    v %= 100;
    if (v < 0) v = 0;
    return static_cast<uint8_t>(((v / 10) << 4) | (v % 10));
}

} // namespace

V3021Rtc::V3021Rtc() {
    reset();
    sync_from_host_clock();
    copy_clock_to_ram();
}

void V3021Rtc::reset() {
    io_ = 0;
    addr_ = 0;
    data_ = 0;
    cnt_ = 0;
    mode_ = 0;
    ram_[0] = 0;
    ram_[1] = 0;
}

void V3021Rtc::sync_from_host_clock() {
    const std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    sec_   = to_bcd(tm_buf.tm_sec);
    min_   = to_bcd(tm_buf.tm_min);
    hour_  = to_bcd(tm_buf.tm_hour);
    day_   = to_bcd(tm_buf.tm_mday);
    month_ = to_bcd(tm_buf.tm_mon + 1);
    year_  = to_bcd((tm_buf.tm_year + 1900) % 100);
    wday_  = to_bcd(tm_buf.tm_wday + 1); // 1..7
    wnum_  = to_bcd((tm_buf.tm_yday / 7) + 1);
}

uint8_t V3021Rtc::read() {
    const uint8_t ret = data_ & 1u;
    pulse_cs();
    return ret;
}

void V3021Rtc::write(uint8_t data) {
    io_ = data & 1u;
    pulse_cs();
}

void V3021Rtc::pulse_cs() {
    if (mode_ == 0) {
        addr_ = static_cast<uint8_t>(((addr_ >> 1) | (io_ << 3)) & 0x0Fu);
        if (++cnt_ >= 4) {
            if (addr_ == 0x0Eu) {
                if ((ram_[0] & 0x10u) == 0) {
                    copy_ram_to_clock();
                }
            } else if (addr_ == 0x0Fu) {
                sync_from_host_clock();
                copy_clock_to_ram();
            } else {
                data_ = ram_[addr_ & 0x0Fu];
                mode_ = 1;
            }
            cnt_ = 0;
        }
    } else {
        data_ = static_cast<uint8_t>(((data_ >> 1) | (io_ << 7)) & 0xFFu);
        if (++cnt_ >= 8) {
            if (addr_ != 1 && addr_ <= 9) {
                ram_[addr_ & 0x0Fu] = data_;
            }
            mode_ = 0;
            cnt_ = 0;
        }
    }
}

void V3021Rtc::copy_clock_to_ram() {
    ram_[1] = 0;
    if (ram_[2] != sec_)   ram_[1] |= (1u << 0);
    if (ram_[3] != min_)   ram_[1] |= (1u << 1);
    if (ram_[4] != hour_)  ram_[1] |= (1u << 2);
    if (ram_[5] != day_)   ram_[1] |= (1u << 3);
    if (ram_[6] != month_) ram_[1] |= (1u << 4);
    if (ram_[7] != year_)  ram_[1] |= (1u << 5);
    if (ram_[8] != wday_)  ram_[1] |= (1u << 6);
    if (ram_[9] != wnum_)  ram_[1] |= (1u << 7);

    ram_[2] = sec_;
    ram_[3] = min_;
    ram_[4] = hour_;
    ram_[5] = day_;
    ram_[6] = month_;
    ram_[7] = year_;
    ram_[8] = wday_;
    ram_[9] = wnum_;
}

void V3021Rtc::copy_ram_to_clock() {
    ram_[1] = 0;
    sec_   = ram_[2];
    min_   = ram_[3];
    hour_  = ram_[4];
    day_   = ram_[5];
    month_ = ram_[6];
    year_  = ram_[7];
    wday_  = ram_[8];
    wnum_  = ram_[9];
}

void V3021Rtc::save_state(StateWriter& w) const {
    w.write_pod(io_); w.write_pod(addr_); w.write_pod(data_); w.write_pod(cnt_); w.write_pod(mode_);
    w.write_array(ram_);
    w.write_pod(sec_); w.write_pod(min_); w.write_pod(hour_); w.write_pod(day_);
    w.write_pod(month_); w.write_pod(year_); w.write_pod(wday_); w.write_pod(wnum_);
}

bool V3021Rtc::load_state(StateReader& r) {
    r.read_pod(io_); r.read_pod(addr_); r.read_pod(data_); r.read_pod(cnt_); r.read_pod(mode_);
    r.read_array(ram_);
    r.read_pod(sec_); r.read_pod(min_); r.read_pod(hour_); r.read_pod(day_);
    r.read_pod(month_); r.read_pod(year_); r.read_pod(wday_); r.read_pod(wnum_);
    return r.ok();
}

} // namespace ddp2::hw
