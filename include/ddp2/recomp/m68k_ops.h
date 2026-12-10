#pragma once

#include "ddp2/recomp/m68k_state.h"

#include <cstdint>

namespace ddp2::recomp::ops {

// MC68000 Status Register bit definitions
constexpr uint16_t kFlagC = 0x0001u;
constexpr uint16_t kFlagV = 0x0002u;
constexpr uint16_t kFlagZ = 0x0004u;
constexpr uint16_t kFlagN = 0x0008u;
constexpr uint16_t kFlagX = 0x0010u;
constexpr uint16_t kFlagS = 0x2000u;
constexpr uint16_t kFlagT = 0x8000u;
constexpr uint16_t kSrMask = 0xA71Fu;
constexpr uint16_t kCcrMask = 0x001Fu;

inline uint8_t  lo8(uint32_t v)  { return static_cast<uint8_t>(v & 0xFFu); }
inline uint16_t lo16(uint32_t v) { return static_cast<uint16_t>(v & 0xFFFFu); }
inline int8_t   s8(uint32_t v)   { return static_cast<int8_t>(v & 0xFFu); }
inline int16_t  s16(uint32_t v)  { return static_cast<int16_t>(v & 0xFFFFu); }
inline int32_t  s32(uint32_t v)  { return static_cast<int32_t>(v); }

inline void set_d8(uint32_t& reg, uint8_t val)   { reg = (reg & 0xFFFFFF00u) | val; }
inline void set_d16(uint32_t& reg, uint16_t val) { reg = (reg & 0xFFFF0000u) | val; }
inline void set_d32(uint32_t& reg, uint32_t val) { reg = val; }

// ============================================================================
// SR / Stack Pointer Switching & Exceptions
// ============================================================================

inline void set_sr(M68kState& s, uint16_t new_sr) {
    new_sr &= kSrMask;
    const bool old_sup = (s.sr & kFlagS) != 0;
    const bool new_sup = (new_sr & kFlagS) != 0;
    if (old_sup != new_sup) {
        if (new_sup) {
            s.usp = s.a[7];
            s.a[7] = s.ssp;
        } else {
            s.ssp = s.a[7];
            s.a[7] = s.usp;
        }
    }
    s.sr = new_sr;
}

inline void set_ccr(M68kState& s, uint8_t new_ccr) {
    s.sr = static_cast<uint16_t>((s.sr & ~kCcrMask) | (new_ccr & kCcrMask));
}

inline void push16(M68kState& s, IM68kBus& bus, uint16_t v) {
    s.a[7] -= 2u;
    bus.write16(s.a[7], v);
}

inline void push32(M68kState& s, IM68kBus& bus, uint32_t v) {
    s.a[7] -= 4u;
    bus.write32(s.a[7], v);
}

inline uint16_t pop16(M68kState& s, IM68kBus& bus) {
    const uint16_t v = bus.read16(s.a[7]);
    s.a[7] += 2u;
    return v;
}

inline uint32_t pop32(M68kState& s, IM68kBus& bus) {
    const uint32_t v = bus.read32(s.a[7]);
    s.a[7] += 4u;
    return v;
}

inline void raise_exception(M68kState& s, IM68kBus& bus, uint32_t vector, uint32_t saved_pc, int32_t cycles) {
    const uint16_t old_sr = s.sr;
    set_sr(s, static_cast<uint16_t>((old_sr | kFlagS) & ~kFlagT));
    push32(s, bus, saved_pc & 0xFFFFFFu);
    push16(s, bus, old_sr);
    s.pc = bus.read32(vector * 4u) & 0xFFFFFFu;
    s.stopped = false;
    s.exception_taken = true;
    s.cycles_left -= cycles;
}

inline bool service_pending_interrupt(M68kState& s, IM68kBus& bus) {
    const uint8_t ipm = static_cast<uint8_t>((s.sr >> 8) & 7u);
    if (s.irq_level == 0) return false;
    if (s.irq_level != 7 && s.irq_level <= ipm) return false;

    const uint8_t level = s.irq_level;
    const uint16_t old_sr = s.sr;
    const uint16_t new_sr = static_cast<uint16_t>(((old_sr | kFlagS) & ~(kFlagT | 0x0700u)) | (static_cast<uint16_t>(level) << 8));
    set_sr(s, new_sr);
    push32(s, bus, s.pc & 0xFFFFFFu);
    push16(s, bus, old_sr);
    s.pc = bus.read32((24u + level) * 4u) & 0xFFFFFFu;
    s.stopped = false;
    s.cycles_left -= 44;
    return true;
}

// ============================================================================
// Effective Address Post-Increment / Pre-Decrement (A7 byte step == 2!)
// ============================================================================

inline uint32_t ea_postinc(M68kState& s, int reg, uint32_t size) {
    const uint32_t addr = s.a[reg];
    s.a[reg] += (reg == 7 && size == 1u) ? 2u : size;
    return addr;
}

inline uint32_t ea_predec(M68kState& s, int reg, uint32_t size) {
    s.a[reg] -= (reg == 7 && size == 1u) ? 2u : size;
    return s.a[reg];
}

inline uint32_t ea_index(const M68kState& s, uint32_t base, int32_t disp8,
                         int idx_reg, bool idx_is_addr, bool idx_is_long) {
    const uint32_t raw = idx_is_addr ? s.a[idx_reg] : s.d[idx_reg];
    const int32_t idx = idx_is_long ? static_cast<int32_t>(raw) : static_cast<int32_t>(static_cast<int16_t>(raw & 0xFFFFu));
    return static_cast<uint32_t>(static_cast<int32_t>(base) + disp8 + idx);
}

// ============================================================================
// Condition Code Evaluation (all 16 MC68000 conditions)
// ============================================================================

inline bool eval_cc(uint16_t sr, uint8_t cc) {
    const bool c = (sr & kFlagC) != 0;
    const bool v = (sr & kFlagV) != 0;
    const bool z = (sr & kFlagZ) != 0;
    const bool n = (sr & kFlagN) != 0;
    switch (cc & 0x0Fu) {
        case 0x0: return true;               // T
        case 0x1: return false;              // F
        case 0x2: return !c && !z;           // HI
        case 0x3: return c || z;             // LS
        case 0x4: return !c;                 // CC / HS
        case 0x5: return c;                  // CS / LO
        case 0x6: return !z;                 // NE
        case 0x7: return z;                  // EQ
        case 0x8: return !v;                 // VC
        case 0x9: return v;                  // VS
        case 0xA: return !n;                 // PL
        case 0xB: return n;                  // MI
        case 0xC: return n == v;             // GE
        case 0xD: return n != v;             // LT
        case 0xE: return !z && (n == v);     // GT
        case 0xF: return z || (n != v);      // LE
    }
    return false;
}

// ============================================================================
// Logical / Move / Test Flag Helpers (V=0, C=0, X unchanged)
// ============================================================================

inline void flags_nz00_8(M68kState& s, uint8_t r) {
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
    if (r & 0x80u) f |= kFlagN;
    if (r == 0)    f |= kFlagZ;
    s.sr = f;
}

inline void flags_nz00_16(M68kState& s, uint16_t r) {
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
    if (r & 0x8000u) f |= kFlagN;
    if (r == 0)      f |= kFlagZ;
    s.sr = f;
}

inline void flags_nz00_32(M68kState& s, uint32_t r) {
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
    if (r & 0x80000000u) f |= kFlagN;
    if (r == 0)          f |= kFlagZ;
    s.sr = f;
}

// ============================================================================
// Arithmetic Operations (Exact X, N, Z, V, C)
// ============================================================================

inline uint8_t add8(M68kState& s, uint8_t dst, uint8_t src) {
    const uint32_t r = static_cast<uint32_t>(dst) + static_cast<uint32_t>(src);
    const uint8_t res = static_cast<uint8_t>(r & 0xFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (res & 0x80u) f |= kFlagN;
    if (res == 0)    f |= kFlagZ;
    if (((dst ^ res) & (src ^ res) & 0x80u) != 0) f |= kFlagV;
    if (r > 0xFFu)   f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint16_t add16(M68kState& s, uint16_t dst, uint16_t src) {
    const uint32_t r = static_cast<uint32_t>(dst) + static_cast<uint32_t>(src);
    const uint16_t res = static_cast<uint16_t>(r & 0xFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (res & 0x8000u) f |= kFlagN;
    if (res == 0)      f |= kFlagZ;
    if (((dst ^ res) & (src ^ res) & 0x8000u) != 0) f |= kFlagV;
    if (r > 0xFFFFu)   f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint32_t add32(M68kState& s, uint32_t dst, uint32_t src) {
    const uint64_t r = static_cast<uint64_t>(dst) + static_cast<uint64_t>(src);
    const uint32_t res = static_cast<uint32_t>(r & 0xFFFFFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (res & 0x80000000u) f |= kFlagN;
    if (res == 0)          f |= kFlagZ;
    if (((dst ^ res) & (src ^ res) & 0x80000000u) != 0) f |= kFlagV;
    if (r > 0xFFFFFFFFull) f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint8_t addx8(M68kState& s, uint8_t dst, uint8_t src) {
    const uint32_t x = (s.sr & kFlagX) ? 1u : 0u;
    const uint32_t r = static_cast<uint32_t>(dst) + static_cast<uint32_t>(src) + x;
    const uint8_t res = static_cast<uint8_t>(r & 0xFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x80u) f |= kFlagN;
    if (res != 0)    f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ res) & (src ^ res) & 0x80u) != 0) f |= kFlagV;
    if (r > 0xFFu)   f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint16_t addx16(M68kState& s, uint16_t dst, uint16_t src) {
    const uint32_t x = (s.sr & kFlagX) ? 1u : 0u;
    const uint32_t r = static_cast<uint32_t>(dst) + static_cast<uint32_t>(src) + x;
    const uint16_t res = static_cast<uint16_t>(r & 0xFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x8000u) f |= kFlagN;
    if (res != 0)      f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ res) & (src ^ res) & 0x8000u) != 0) f |= kFlagV;
    if (r > 0xFFFFu)   f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint32_t addx32(M68kState& s, uint32_t dst, uint32_t src) {
    const uint64_t x = (s.sr & kFlagX) ? 1ull : 0ull;
    const uint64_t r = static_cast<uint64_t>(dst) + static_cast<uint64_t>(src) + x;
    const uint32_t res = static_cast<uint32_t>(r & 0xFFFFFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x80000000u) f |= kFlagN;
    if (res != 0)          f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ res) & (src ^ res) & 0x80000000u) != 0) f |= kFlagV;
    if (r > 0xFFFFFFFFull) f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint8_t sub8(M68kState& s, uint8_t dst, uint8_t src, bool set_x = true) {
    const uint32_t r = static_cast<uint32_t>(dst) - static_cast<uint32_t>(src);
    const uint8_t res = static_cast<uint8_t>(r & 0xFFu);
    const uint16_t clear_mask = set_x ? kCcrMask : static_cast<uint16_t>(kFlagN | kFlagZ | kFlagV | kFlagC);
    uint16_t f = s.sr & static_cast<uint16_t>(~clear_mask);
    if (res & 0x80u) f |= kFlagN;
    if (res == 0)    f |= kFlagZ;
    if (((dst ^ src) & (dst ^ res) & 0x80u) != 0) f |= kFlagV;
    if (r & 0x100u)  f |= set_x ? (kFlagC | kFlagX) : kFlagC;
    s.sr = f;
    return res;
}

inline uint16_t sub16(M68kState& s, uint16_t dst, uint16_t src, bool set_x = true) {
    const uint32_t r = static_cast<uint32_t>(dst) - static_cast<uint32_t>(src);
    const uint16_t res = static_cast<uint16_t>(r & 0xFFFFu);
    const uint16_t clear_mask = set_x ? kCcrMask : static_cast<uint16_t>(kFlagN | kFlagZ | kFlagV | kFlagC);
    uint16_t f = s.sr & static_cast<uint16_t>(~clear_mask);
    if (res & 0x8000u) f |= kFlagN;
    if (res == 0)      f |= kFlagZ;
    if (((dst ^ src) & (dst ^ res) & 0x8000u) != 0) f |= kFlagV;
    if (r & 0x10000u)  f |= set_x ? (kFlagC | kFlagX) : kFlagC;
    s.sr = f;
    return res;
}

inline uint32_t sub32(M68kState& s, uint32_t dst, uint32_t src, bool set_x = true) {
    const uint64_t r = static_cast<uint64_t>(dst) - static_cast<uint64_t>(src);
    const uint32_t res = static_cast<uint32_t>(r & 0xFFFFFFFFu);
    const uint16_t clear_mask = set_x ? kCcrMask : static_cast<uint16_t>(kFlagN | kFlagZ | kFlagV | kFlagC);
    uint16_t f = s.sr & static_cast<uint16_t>(~clear_mask);
    if (res & 0x80000000u) f |= kFlagN;
    if (res == 0)          f |= kFlagZ;
    if (((dst ^ src) & (dst ^ res) & 0x80000000u) != 0) f |= kFlagV;
    if (r & 0x100000000ull) f |= set_x ? (kFlagC | kFlagX) : kFlagC;
    s.sr = f;
    return res;
}

inline uint8_t subx8(M68kState& s, uint8_t dst, uint8_t src) {
    const uint32_t x = (s.sr & kFlagX) ? 1u : 0u;
    const uint32_t r = static_cast<uint32_t>(dst) - static_cast<uint32_t>(src) - x;
    const uint8_t res = static_cast<uint8_t>(r & 0xFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x80u) f |= kFlagN;
    if (res != 0)    f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ src) & (dst ^ res) & 0x80u) != 0) f |= kFlagV;
    if (r & 0x100u)  f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint16_t subx16(M68kState& s, uint16_t dst, uint16_t src) {
    const uint32_t x = (s.sr & kFlagX) ? 1u : 0u;
    const uint32_t r = static_cast<uint32_t>(dst) - static_cast<uint32_t>(src) - x;
    const uint16_t res = static_cast<uint16_t>(r & 0xFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x8000u) f |= kFlagN;
    if (res != 0)      f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ src) & (dst ^ res) & 0x8000u) != 0) f |= kFlagV;
    if (r & 0x10000u)  f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline uint32_t subx32(M68kState& s, uint32_t dst, uint32_t src) {
    const uint64_t x = (s.sr & kFlagX) ? 1ull : 0ull;
    const uint64_t r = static_cast<uint64_t>(dst) - static_cast<uint64_t>(src) - x;
    const uint32_t res = static_cast<uint32_t>(r & 0xFFFFFFFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (res & 0x80000000u) f |= kFlagN;
    if (res != 0)          f &= static_cast<uint16_t>(~kFlagZ);
    if (((dst ^ src) & (dst ^ res) & 0x80000000u) != 0) f |= kFlagV;
    if (r & 0x100000000ull) f |= (kFlagC | kFlagX);
    s.sr = f;
    return res;
}

inline void cmp8(M68kState& s, uint8_t dst, uint8_t src)   { (void)sub8(s, dst, src, false); }
inline void cmp16(M68kState& s, uint16_t dst, uint16_t src){ (void)sub16(s, dst, src, false); }
inline void cmp32(M68kState& s, uint32_t dst, uint32_t src){ (void)sub32(s, dst, src, false); }

// ============================================================================
// BCD Operations (Exact Musashi/Hardware Flag Parity)
// ============================================================================

inline uint8_t abcd8(M68kState& s, uint8_t dst, uint8_t src) {
    uint32_t res = (src & 0x0Fu) + (dst & 0x0Fu) + ((s.sr & kFlagX) ? 1u : 0u);
    uint32_t v = ~res;
    if (res > 9u) res += 6u;
    res += (src & 0xF0u) + (dst & 0xF0u);
    const bool carry = res > 0x99u;
    if (carry) res -= 0xA0u;
    v &= res;
    const uint8_t out = static_cast<uint8_t>(res & 0xFFu);
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (carry)        f |= (kFlagC | kFlagX);
    if (v & 0x80u)    f |= kFlagV;
    if (out & 0x80u)  f |= kFlagN;
    if (out != 0)     f &= static_cast<uint16_t>(~kFlagZ);
    s.sr = f;
    return out;
}

inline uint8_t sbcd8(M68kState& s, uint8_t dst, uint8_t src) {
    uint32_t res = (dst & 0x0Fu) - (src & 0x0Fu) - ((s.sr & kFlagX) ? 1u : 0u);
    uint32_t v = ~res;
    if (res > 9u) res -= 6u;
    res += (dst & 0xF0u) - (src & 0xF0u);
    const bool borrow = res > 0x99u;
    if (borrow) res += 0xA0u;
    const uint8_t out = static_cast<uint8_t>(res & 0xFFu);
    v &= out;
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagX | kFlagN | kFlagV | kFlagC));
    if (borrow)       f |= (kFlagC | kFlagX);
    if (v & 0x80u)    f |= kFlagV;
    if (out & 0x80u)  f |= kFlagN;
    if (out != 0)     f &= static_cast<uint16_t>(~kFlagZ);
    s.sr = f;
    return out;
}

inline uint8_t nbcd8(M68kState& s, uint8_t dst) {
    return sbcd8(s, 0u, dst);
}

// ============================================================================
// Multiply & Divide
// ============================================================================

inline uint32_t mulu16(M68kState& s, uint16_t dst, uint16_t src) {
    const uint32_t res = static_cast<uint32_t>(dst) * static_cast<uint32_t>(src);
    flags_nz00_32(s, res);
    return res;
}

inline uint32_t muls16(M68kState& s, uint16_t dst, uint16_t src) {
    const uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(dst)) *
                                               static_cast<int32_t>(static_cast<int16_t>(src)));
    flags_nz00_32(s, res);
    return res;
}

inline bool divu16(M68kState& s, IM68kBus& bus, uint32_t& dst_reg, uint16_t src, uint32_t next_pc) {
    if (src == 0) {
        raise_exception(s, bus, 5u, next_pc, 38);
        return false;
    }
    const uint32_t q = dst_reg / src;
    const uint32_t r = dst_reg % src;
    if (q >= 0x10000u) {
        s.sr |= kFlagV;
        return true;
    }
    dst_reg = ((r & 0xFFFFu) << 16) | (q & 0xFFFFu);
    flags_nz00_16(s, static_cast<uint16_t>(q));
    return true;
}

inline bool divs16(M68kState& s, IM68kBus& bus, uint32_t& dst_reg, uint16_t src_u, uint32_t next_pc) {
    const int32_t src = static_cast<int16_t>(src_u);
    if (src == 0) {
        raise_exception(s, bus, 5u, next_pc, 38);
        return false;
    }
    if (dst_reg == 0x80000000u && src == -1) {
        dst_reg = 0;
        flags_nz00_16(s, 0);
        return true;
    }
    const int32_t q = static_cast<int32_t>(dst_reg) / src;
    const int32_t r = static_cast<int32_t>(dst_reg) % src;
    if (q != static_cast<int16_t>(q)) {
        s.sr |= kFlagV;
        return true;
    }
    dst_reg = ((static_cast<uint32_t>(r) & 0xFFFFu) << 16) | (static_cast<uint32_t>(q) & 0xFFFFu);
    flags_nz00_16(s, static_cast<uint16_t>(q));
    return true;
}

// ============================================================================
// Shifts & Rotates (Exact MC68000 count % 64 & V/X/C/N/Z semantics)
// ============================================================================

template <int Bits>
inline uint32_t mask_bits() {
    if constexpr (Bits == 8) return 0xFFu;
    else if constexpr (Bits == 16) return 0xFFFFu;
    else return 0xFFFFFFFFu;
}

template <int Bits>
inline uint32_t msb_bit() {
    return 1u << (Bits - 1);
}

template <int Bits>
inline uint32_t shift_asl(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    bool v_flag = false;
    bool c_flag = false;
    uint32_t cur = val;
    for (uint32_t i = 0; i < count; ++i) {
        const bool old_sign = (cur & msb) != 0;
        c_flag = old_sign;
        cur = (cur << 1) & m;
        const bool new_sign = (cur & msb) != 0;
        if (old_sign != new_sign) v_flag = true;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (v_flag)    f |= kFlagV;
    if (c_flag)    f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_asr(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    const uint32_t sign = val & msb;
    bool c_flag = false;
    uint32_t cur = val;
    for (uint32_t i = 0; i < count; ++i) {
        c_flag = (cur & 1u) != 0;
        cur = (cur >> 1) | sign;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (c_flag)    f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_lsl(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    bool c_flag = false;
    uint32_t cur = val;
    if (count <= static_cast<uint32_t>(Bits)) {
        c_flag = ((val >> (Bits - count)) & 1u) != 0;
        cur = (count == static_cast<uint32_t>(Bits)) ? 0u : ((val << count) & m);
    } else {
        c_flag = false;
        cur = 0u;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (c_flag)    f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_lsr(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    bool c_flag = false;
    uint32_t cur = val;
    if (count <= static_cast<uint32_t>(Bits)) {
        c_flag = ((val >> (count - 1u)) & 1u) != 0;
        cur = (count == static_cast<uint32_t>(Bits)) ? 0u : (val >> count);
    } else {
        c_flag = false;
        cur = 0u;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (c_flag)    f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_rol(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
    if (count == 0) {
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    const uint32_t r = count % static_cast<uint32_t>(Bits);
    const uint32_t cur = (r == 0) ? val : (((val << r) | (val >> (Bits - r))) & m);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (cur & 1u)  f |= kFlagC;
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_ror(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
    if (count == 0) {
        if (val & msb) f |= kFlagN;
        if (val == 0)  f |= kFlagZ;
        s.sr = f;
        return val;
    }
    const uint32_t r = count % static_cast<uint32_t>(Bits);
    const uint32_t cur = (r == 0) ? val : (((val >> r) | (val << (Bits - r))) & m);
    if (cur & msb) f |= (kFlagN | kFlagC);
    if (cur == 0)  f |= kFlagZ;
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_roxl(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    bool x = (s.sr & kFlagX) != 0;
    uint32_t cur = val;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (cur & msb) f |= kFlagN;
        if (cur == 0)  f |= kFlagZ;
        if (x)         f |= kFlagC;
        s.sr = f;
        return cur;
    }
    const uint32_t steps = count % static_cast<uint32_t>(Bits + 1);
    for (uint32_t i = 0; i < steps; ++i) {
        const bool out = (cur & msb) != 0;
        cur = ((cur << 1) | (x ? 1u : 0u)) & m;
        x = out;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (x)         f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

template <int Bits>
inline uint32_t shift_roxr(M68kState& s, uint32_t val, uint32_t count) {
    const uint32_t m = mask_bits<Bits>();
    const uint32_t msb = msb_bit<Bits>();
    val &= m;
    count &= 63u;
    bool x = (s.sr & kFlagX) != 0;
    uint32_t cur = val;
    if (count == 0) {
        uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (cur & msb) f |= kFlagN;
        if (cur == 0)  f |= kFlagZ;
        if (x)         f |= kFlagC;
        s.sr = f;
        return cur;
    }
    const uint32_t steps = count % static_cast<uint32_t>(Bits + 1);
    for (uint32_t i = 0; i < steps; ++i) {
        const bool out = (cur & 1u) != 0;
        cur = (cur >> 1) | (x ? msb : 0u);
        x = out;
    }
    uint16_t f = s.sr & static_cast<uint16_t>(~kCcrMask);
    if (cur & msb) f |= kFlagN;
    if (cur == 0)  f |= kFlagZ;
    if (x)         f |= (kFlagC | kFlagX);
    s.sr = f;
    return cur;
}

// ============================================================================
// Bit Operations (BTST / BCHG / BCLR / BSET)
// ============================================================================

inline void set_z_from_bit(M68kState& s, bool bit_is_one) {
    if (bit_is_one) s.sr &= static_cast<uint16_t>(~kFlagZ);
    else            s.sr |= kFlagZ;
}

// ============================================================================
// CHK (16-bit signed bounds check)
// ============================================================================

inline bool chk16(M68kState& s, IM68kBus& bus, int16_t src, int16_t bound, uint32_t next_pc) {
    uint16_t f = s.sr & static_cast<uint16_t>(~(kFlagZ | kFlagV | kFlagC));
    if (src == 0) f |= kFlagZ;
    s.sr = f;
    if (src >= 0 && src <= bound) {
        return true;
    }
    if (src < 0) s.sr |= kFlagN;
    else         s.sr &= static_cast<uint16_t>(~kFlagN);
    raise_exception(s, bus, 6u, next_pc, 40);
    return false;
}

// ============================================================================
// MOVEP (16/32-bit big-endian alternate-byte peripheral transfer)
// ============================================================================

inline uint16_t movep_read16(IM68kBus& bus, uint32_t addr) {
    return static_cast<uint16_t>((static_cast<uint16_t>(bus.read8(addr)) << 8) |
                                 bus.read8(addr + 2u));
}

inline uint32_t movep_read32(IM68kBus& bus, uint32_t addr) {
    return (static_cast<uint32_t>(bus.read8(addr))      << 24) |
           (static_cast<uint32_t>(bus.read8(addr + 2u)) << 16) |
           (static_cast<uint32_t>(bus.read8(addr + 4u)) <<  8) |
            static_cast<uint32_t>(bus.read8(addr + 6u));
}

inline void movep_write16(IM68kBus& bus, uint32_t addr, uint16_t val) {
    bus.write8(addr,      static_cast<uint8_t>(val >> 8));
    bus.write8(addr + 2u, static_cast<uint8_t>(val & 0xFFu));
}

inline void movep_write32(IM68kBus& bus, uint32_t addr, uint32_t val) {
    bus.write8(addr,      static_cast<uint8_t>(val >> 24));
    bus.write8(addr + 2u, static_cast<uint8_t>((val >> 16) & 0xFFu));
    bus.write8(addr + 4u, static_cast<uint8_t>((val >>  8) & 0xFFu));
    bus.write8(addr + 6u, static_cast<uint8_t>(val & 0xFFu));
}

} // namespace ddp2::recomp::ops
