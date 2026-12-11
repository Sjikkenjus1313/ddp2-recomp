#include "ddp2/hw/arm7_cpu.h"
#include "ddp2/hw/state_serializer.h"

namespace ddp2::hw {

namespace {

inline uint32_t rotr32(uint32_t v, unsigned n) {
    n &= 31u;
    return n ? ((v >> n) | (v << (32u - n))) : v;
}

inline uint32_t read32_rotated(Arm7Bus* bus, uint32_t addr) {
    const uint32_t aligned = bus->arm_read32(addr & ~3u);
    const unsigned rot = (addr & 3u) * 8u;
    return rotr32(aligned, rot);
}

inline uint32_t read16_rotated(Arm7Bus* bus, uint32_t addr) {
    const uint32_t v = bus->arm_read16(addr & ~1u);
    return (addr & 1u) ? rotr32(v, 8u) : v;
}

} // namespace

Arm7Cpu::Arm7Cpu(Arm7Bus* bus) : bus_(bus) {
    reset();
}

void Arm7Cpu::reset() {
    r_.fill(0);
    usr_r8_14_.fill(0);
    fiq_r8_14_.fill(0);
    irq_r13_14_.fill(0);
    svc_r13_14_.fill(0);
    abt_r13_14_.fill(0);
    und_r13_14_.fill(0);
    spsr_.fill(0);

    cpsr_ = kModeSvc | kFlagI | kFlagF;
    r_[15] = 0x00000000u;
    fiq_line_ = false;
    irq_line_ = false;
    total_insns_ = 0;
}

Arm7Cpu::Bank Arm7Cpu::mode_to_bank(uint32_t mode) {
    switch (mode & 0x1Fu) {
        case kModeFiq: return BankFiq;
        case kModeIrq: return BankIrq;
        case kModeSvc: return BankSvc;
        case kModeAbt: return BankAbt;
        case kModeUnd: return BankUnd;
        default:       return BankUsr; // USR & SYS share bank
    }
}

void Arm7Cpu::switch_mode(uint32_t new_mode) {
    const Bank old_bank = mode_to_bank(cpsr_ & 0x1Fu);
    const Bank new_bank = mode_to_bank(new_mode & 0x1Fu);
    if (old_bank == new_bank) {
        cpsr_ = (cpsr_ & ~0x1Fu) | (new_mode & 0x1Fu);
        return;
    }

    // Save old banked registers
    if (old_bank == BankFiq) {
        for (int i = 0; i < 7; ++i) fiq_r8_14_[i] = r_[8 + i];
        for (int i = 0; i < 5; ++i) r_[8 + i] = usr_r8_14_[i];
    } else {
        if (new_bank == BankFiq) {
            for (int i = 0; i < 5; ++i) usr_r8_14_[i] = r_[8 + i];
        }
        switch (old_bank) {
            case BankUsr: usr_r8_14_[5] = r_[13]; usr_r8_14_[6] = r_[14]; break;
            case BankIrq: irq_r13_14_[0] = r_[13]; irq_r13_14_[1] = r_[14]; break;
            case BankSvc: svc_r13_14_[0] = r_[13]; svc_r13_14_[1] = r_[14]; break;
            case BankAbt: abt_r13_14_[0] = r_[13]; abt_r13_14_[1] = r_[14]; break;
            case BankUnd: und_r13_14_[0] = r_[13]; und_r13_14_[1] = r_[14]; break;
            default: break;
        }
    }

    // Load new banked registers
    switch (new_bank) {
        case BankUsr: r_[13] = usr_r8_14_[5]; r_[14] = usr_r8_14_[6]; break;
        case BankFiq:
            for (int i = 0; i < 7; ++i) r_[8 + i] = fiq_r8_14_[i];
            break;
        case BankIrq: r_[13] = irq_r13_14_[0]; r_[14] = irq_r13_14_[1]; break;
        case BankSvc: r_[13] = svc_r13_14_[0]; r_[14] = svc_r13_14_[1]; break;
        case BankAbt: r_[13] = abt_r13_14_[0]; r_[14] = abt_r13_14_[1]; break;
        case BankUnd: r_[13] = und_r13_14_[0]; r_[14] = und_r13_14_[1]; break;
    }

    cpsr_ = (cpsr_ & ~0x1Fu) | (new_mode & 0x1Fu);
}

void Arm7Cpu::set_cpsr(uint32_t val) {
    // Force 32-bit mode bit (ARM7TDMI has no 26-bit mode)
    const uint32_t safe_mode = (val & 0x1Fu) | 0x10u;
    switch_mode(safe_mode);
    cpsr_ = (val & 0xF00000E0u) | safe_mode;
}

uint32_t Arm7Cpu::get_spsr() const {
    const Bank b = mode_to_bank(cpsr_ & 0x1Fu);
    return (b == BankUsr) ? cpsr_ : spsr_[b];
}

void Arm7Cpu::set_spsr(uint32_t val) {
    const Bank b = mode_to_bank(cpsr_ & 0x1Fu);
    if (b != BankUsr) {
        spsr_[b] = val & 0xF00000FFu;
    }
}

void Arm7Cpu::enter_exception(uint32_t vector, uint32_t new_mode, uint32_t lr_val, bool disable_fiq) {
    const uint32_t old_cpsr = cpsr_;
    switch_mode(new_mode);
    set_spsr(old_cpsr);
    cpsr_ &= ~kFlagT; // Always enter exception handler in 32-bit ARM mode
    cpsr_ |= kFlagI;
    if (disable_fiq) {
        cpsr_ |= kFlagF;
    }
    r_[14] = lr_val;
    r_[15] = vector;
}

bool Arm7Cpu::check_cond(uint32_t cond) const {
    const bool N = (cpsr_ & kFlagN) != 0;
    const bool Z = (cpsr_ & kFlagZ) != 0;
    const bool C = (cpsr_ & kFlagC) != 0;
    const bool V = (cpsr_ & kFlagV) != 0;
    switch (cond) {
        case 0x0: return Z;              // EQ
        case 0x1: return !Z;             // NE
        case 0x2: return C;              // CS / HS
        case 0x3: return !C;             // CC / LO
        case 0x4: return N;              // MI
        case 0x5: return !N;             // PL
        case 0x6: return V;              // VS
        case 0x7: return !V;             // VC
        case 0x8: return C && !Z;        // HI
        case 0x9: return !C || Z;        // LS
        case 0xA: return N == V;         // GE
        case 0xB: return N != V;         // LT
        case 0xC: return !Z && (N == V); // GT
        case 0xD: return Z || (N != V);  // LE
        case 0xE: return true;           // AL
        default:  return false;          // NV
    }
}

uint32_t Arm7Cpu::barrel_shift(uint32_t val, uint32_t shift_type, uint32_t amount,
                               bool imm_shift, bool& carry_out) const {
    carry_out = (cpsr_ & kFlagC) != 0;
    if (!imm_shift && amount == 0) {
        return val;
    }

    switch (shift_type & 3u) {
        case 0: // LSL
            if (amount == 0) return val;
            if (amount < 32) {
                carry_out = ((val >> (32u - amount)) & 1u) != 0;
                return val << amount;
            }
            if (amount == 32) {
                carry_out = (val & 1u) != 0;
                return 0;
            }
            carry_out = false;
            return 0;

        case 1: // LSR
            if (imm_shift && amount == 0) amount = 32;
            if (amount < 32) {
                carry_out = ((val >> (amount - 1u)) & 1u) != 0;
                return val >> amount;
            }
            if (amount == 32) {
                carry_out = (val >> 31) != 0;
                return 0;
            }
            carry_out = false;
            return 0;

        case 2: // ASR
            if (imm_shift && amount == 0) amount = 32;
            if (amount < 32) {
                carry_out = ((val >> (amount - 1u)) & 1u) != 0;
                return static_cast<uint32_t>(static_cast<int32_t>(val) >> amount);
            }
            carry_out = (val >> 31) != 0;
            return carry_out ? 0xFFFFFFFFu : 0x00000000u;

        case 3: // ROR / RRX
            if (imm_shift && amount == 0) {
                const uint32_t old_c = carry_out ? 0x80000000u : 0u;
                carry_out = (val & 1u) != 0;
                return old_c | (val >> 1);
            }
            amount &= 31u;
            if (amount == 0) {
                carry_out = (val >> 31) != 0;
                return val;
            }
            carry_out = ((val >> (amount - 1u)) & 1u) != 0;
            return rotr32(val, amount);
    }
    return val;
}

void Arm7Cpu::set_nz(uint32_t res) {
    cpsr_ &= ~(kFlagN | kFlagZ);
    if (res & 0x80000000u) cpsr_ |= kFlagN;
    if (res == 0)          cpsr_ |= kFlagZ;
}

uint32_t Arm7Cpu::alu_add(uint32_t a, uint32_t b, bool s_bit) {
    const uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b);
    const uint32_t res = static_cast<uint32_t>(sum);
    if (s_bit) {
        cpsr_ &= ~(kFlagN | kFlagZ | kFlagC | kFlagV);
        if (res & 0x80000000u) cpsr_ |= kFlagN;
        if (res == 0)          cpsr_ |= kFlagZ;
        if (sum > 0xFFFFFFFFULL) cpsr_ |= kFlagC;
        if ((~(a ^ b) & (a ^ res)) & 0x80000000u) cpsr_ |= kFlagV;
    }
    return res;
}

uint32_t Arm7Cpu::alu_adc(uint32_t a, uint32_t b, bool s_bit) {
    const uint64_t c = (cpsr_ & kFlagC) ? 1ULL : 0ULL;
    const uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) + c;
    const uint32_t res = static_cast<uint32_t>(sum);
    if (s_bit) {
        cpsr_ &= ~(kFlagN | kFlagZ | kFlagC | kFlagV);
        if (res & 0x80000000u) cpsr_ |= kFlagN;
        if (res == 0)          cpsr_ |= kFlagZ;
        if (sum > 0xFFFFFFFFULL) cpsr_ |= kFlagC;
        if ((~(a ^ b) & (a ^ res)) & 0x80000000u) cpsr_ |= kFlagV;
    }
    return res;
}

uint32_t Arm7Cpu::alu_sub(uint32_t a, uint32_t b, bool s_bit) {
    const uint32_t res = a - b;
    if (s_bit) {
        cpsr_ &= ~(kFlagN | kFlagZ | kFlagC | kFlagV);
        if (res & 0x80000000u) cpsr_ |= kFlagN;
        if (res == 0)          cpsr_ |= kFlagZ;
        if (a >= b)            cpsr_ |= kFlagC;
        if (((a ^ b) & (a ^ res)) & 0x80000000u) cpsr_ |= kFlagV;
    }
    return res;
}

uint32_t Arm7Cpu::alu_sbc(uint32_t a, uint32_t b, bool s_bit) {
    const uint64_t borrow = (cpsr_ & kFlagC) ? 0ULL : 1ULL;
    const uint64_t diff = static_cast<uint64_t>(a) - static_cast<uint64_t>(b) - borrow;
    const uint32_t res = static_cast<uint32_t>(diff);
    if (s_bit) {
        cpsr_ &= ~(kFlagN | kFlagZ | kFlagC | kFlagV);
        if (res & 0x80000000u) cpsr_ |= kFlagN;
        if (res == 0)          cpsr_ |= kFlagZ;
        if (static_cast<uint64_t>(a) >= static_cast<uint64_t>(b) + borrow) cpsr_ |= kFlagC;
        if (((a ^ b) & (a ^ res)) & 0x80000000u) cpsr_ |= kFlagV;
    }
    return res;
}

// ============================================================================
// 32-bit ARM Instruction Execution
// ============================================================================

void Arm7Cpu::exec_data_processing(uint32_t op, uint32_t instr_pc) {
    const bool imm = (op & (1u << 25)) != 0;
    const uint32_t opcode = (op >> 21) & 0xFu;
    const bool s_bit = (op & (1u << 20)) != 0;
    const uint32_t rn = (op >> 16) & 0xFu;
    const uint32_t rd = (op >> 12) & 0xFu;

    // PSR transfer (MRS / MSR): opcode 8..11 with S==0
    if (!s_bit && opcode >= 8 && opcode <= 11) {
        if (!imm && ((op & 0x0FBF0FFFu) == 0x010F0000u)) {
            const bool use_spsr = (op & (1u << 22)) != 0;
            r_[rd] = use_spsr ? get_spsr() : cpsr_;
            return;
        }
        if ((op & 0x0DB0F000u) == 0x0120F000u) {
            const bool use_spsr = (op & (1u << 22)) != 0;
            uint32_t val = 0;
            if (imm) {
                const unsigned rot = ((op >> 8) & 0xFu) * 2u;
                val = rotr32(op & 0xFFu, rot);
            } else {
                const uint32_t rm = op & 0xFu;
                val = (rm == 15) ? (instr_pc + 8u) : r_[rm];
            }
            uint32_t mask = 0;
            if (op & (1u << 19)) mask |= 0xFF000000u; // f
            if (op & (1u << 18)) mask |= 0x00FF0000u; // s
            if (op & (1u << 17)) mask |= 0x0000FF00u; // x
            if (op & (1u << 16)) mask |= 0x000000FFu; // c
            if ((cpsr_ & 0x1Fu) == kModeUsr) {
                mask &= 0xFF000000u;
            }
            if (use_spsr) {
                set_spsr((get_spsr() & ~mask) | (val & mask));
            } else {
                // MSR cannot modify T bit directly on ARMv4T
                mask &= ~kFlagT;
                set_cpsr((cpsr_ & ~mask) | (val & mask));
            }
            return;
        }
    }

    uint32_t op2 = 0;
    bool shifter_carry = (cpsr_ & kFlagC) != 0;
    bool reg_shift = false;

    if (imm) {
        const unsigned rot = ((op >> 8) & 0xFu) * 2u;
        op2 = rotr32(op & 0xFFu, rot);
        if (rot != 0) {
            shifter_carry = (op2 >> 31) != 0;
        }
    } else {
        const uint32_t rm = op & 0xFu;
        const uint32_t shift_type = (op >> 5) & 3u;
        reg_shift = (op & (1u << 4)) != 0;
        const uint32_t rm_val = (rm == 15) ? (instr_pc + (reg_shift ? 12u : 8u)) : r_[rm];
        if (reg_shift) {
            const uint32_t rs = (op >> 8) & 0xFu;
            const uint32_t amount = r_[rs] & 0xFFu;
            op2 = barrel_shift(rm_val, shift_type, amount, false, shifter_carry);
        } else {
            const uint32_t amount = (op >> 7) & 0x1Fu;
            op2 = barrel_shift(rm_val, shift_type, amount, true, shifter_carry);
        }
    }

    const uint32_t rn_val = (rn == 15) ? (instr_pc + (reg_shift ? 12u : 8u)) : r_[rn];

    const bool logical = (opcode == 0x0 || opcode == 0x1 || opcode == 0x8 || opcode == 0x9 ||
                          opcode == 0xC || opcode == 0xD || opcode == 0xE || opcode == 0xF);
    const bool write_rd = !(opcode >= 0x8 && opcode <= 0xB);
    const bool update_flags = s_bit && (rd != 15 || !write_rd);

    uint32_t res = 0;
    switch (opcode) {
        case 0x0: res = rn_val & op2; break;
        case 0x1: res = rn_val ^ op2; break;
        case 0x2: res = alu_sub(rn_val, op2, update_flags); break;
        case 0x3: res = alu_sub(op2, rn_val, update_flags); break;
        case 0x4: res = alu_add(rn_val, op2, update_flags); break;
        case 0x5: res = alu_adc(rn_val, op2, update_flags); break;
        case 0x6: res = alu_sbc(rn_val, op2, update_flags); break;
        case 0x7: res = alu_sbc(op2, rn_val, update_flags); break;
        case 0x8: res = rn_val & op2; break;
        case 0x9: res = rn_val ^ op2; break;
        case 0xA: res = alu_sub(rn_val, op2, true); break;
        case 0xB: res = alu_add(rn_val, op2, true); break;
        case 0xC: res = rn_val | op2; break;
        case 0xD: res = op2; break;
        case 0xE: res = rn_val & ~op2; break;
        case 0xF: res = ~op2; break;
    }

    if (logical && update_flags) {
        set_nz(res);
        if (shifter_carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC;
    }

    if (write_rd) {
        if (rd == 15) {
            if (s_bit && mode_to_bank(cpsr_ & 0x1Fu) != BankUsr) {
                set_cpsr(get_spsr());
            }
            r_[15] = res & ((cpsr_ & kFlagT) ? ~1u : ~3u);
        } else {
            r_[rd] = res;
        }
    }
}

void Arm7Cpu::exec_multiply(uint32_t op) {
    const bool acc = (op & (1u << 21)) != 0;
    const bool s_bit = (op & (1u << 20)) != 0;
    const uint32_t rd = (op >> 16) & 0xFu;
    const uint32_t rn = (op >> 12) & 0xFu;
    const uint32_t rs = (op >> 8) & 0xFu;
    const uint32_t rm = op & 0xFu;

    uint32_t res = r_[rm] * r_[rs];
    if (acc) res += r_[rn];
    r_[rd] = res;
    if (s_bit) set_nz(res);
}

void Arm7Cpu::exec_multiply_long(uint32_t op) {
    const bool is_signed = (op & (1u << 22)) != 0;
    const bool acc = (op & (1u << 21)) != 0;
    const bool s_bit = (op & (1u << 20)) != 0;
    const uint32_t rd_hi = (op >> 16) & 0xFu;
    const uint32_t rd_lo = (op >> 12) & 0xFu;
    const uint32_t rs = (op >> 8) & 0xFu;
    const uint32_t rm = op & 0xFu;

    uint64_t res = 0;
    if (is_signed) {
        res = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(r_[rm])) *
                                    static_cast<int64_t>(static_cast<int32_t>(r_[rs])));
    } else {
        res = static_cast<uint64_t>(r_[rm]) * static_cast<uint64_t>(r_[rs]);
    }
    if (acc) {
        res += (static_cast<uint64_t>(r_[rd_hi]) << 32) | r_[rd_lo];
    }
    r_[rd_lo] = static_cast<uint32_t>(res & 0xFFFFFFFFu);
    r_[rd_hi] = static_cast<uint32_t>(res >> 32);
    if (s_bit) {
        cpsr_ &= ~(kFlagN | kFlagZ);
        if (r_[rd_hi] & 0x80000000u) cpsr_ |= kFlagN;
        if (res == 0)                cpsr_ |= kFlagZ;
    }
}

void Arm7Cpu::exec_single_swap(uint32_t op) {
    const bool byte_swap = (op & (1u << 22)) != 0;
    const uint32_t rn = (op >> 16) & 0xFu;
    const uint32_t rd = (op >> 12) & 0xFu;
    const uint32_t rm = op & 0xFu;
    const uint32_t addr = r_[rn];

    if (byte_swap) {
        const uint8_t old = bus_->arm_read8(addr);
        bus_->arm_write8(addr, static_cast<uint8_t>(r_[rm] & 0xFFu));
        r_[rd] = old;
    } else {
        const uint32_t old = read32_rotated(bus_, addr);
        bus_->arm_write32(addr & ~3u, r_[rm]);
        r_[rd] = old;
    }
}

void Arm7Cpu::exec_halfword_transfer(uint32_t op, uint32_t instr_pc) {
    const bool pre   = (op & (1u << 24)) != 0;
    const bool up    = (op & (1u << 23)) != 0;
    const bool imm   = (op & (1u << 22)) != 0;
    const bool wb    = (op & (1u << 21)) != 0;
    const bool load  = (op & (1u << 20)) != 0;
    const uint32_t rn = (op >> 16) & 0xFu;
    const uint32_t rd = (op >> 12) & 0xFu;
    const uint32_t sh = (op >> 5) & 3u;

    const uint32_t offset = imm ? (((op >> 4) & 0xF0u) | (op & 0x0Fu)) : r_[op & 0xFu];
    const uint32_t base = (rn == 15) ? (instr_pc + 8u) : r_[rn];
    const uint32_t new_base = up ? (base + offset) : (base - offset);
    const uint32_t addr = pre ? new_base : base;

    if (load) {
        if ((!pre || wb) && rn != 15) r_[rn] = new_base;
        uint32_t val = 0;
        switch (sh) {
            case 1: val = read16_rotated(bus_, addr); break; // LDRH
            case 2: val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bus_->arm_read8(addr)))); break; // LDRSB
            case 3:
                val = (addr & 1u)
                    ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bus_->arm_read8(addr))))
                    : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(bus_->arm_read16(addr))));
                break; // LDRSH
            default: break;
        }
        if (rd == 15) r_[15] = val & ~3u; else r_[rd] = val;
    } else {
        const uint32_t val = (rd == 15) ? (instr_pc + 12u) : r_[rd];
        if (sh == 1) {
            bus_->arm_write16(addr & ~1u, static_cast<uint16_t>(val & 0xFFFFu));
        }
        if ((!pre || wb) && rn != 15) r_[rn] = new_base;
    }
}

void Arm7Cpu::exec_single_transfer(uint32_t op, uint32_t instr_pc) {
    const bool reg_off = (op & (1u << 25)) != 0;
    const bool pre     = (op & (1u << 24)) != 0;
    const bool up      = (op & (1u << 23)) != 0;
    const bool byte_op = (op & (1u << 22)) != 0;
    const bool wb      = (op & (1u << 21)) != 0;
    const bool load    = (op & (1u << 20)) != 0;
    const uint32_t rn  = (op >> 16) & 0xFu;
    const uint32_t rd  = (op >> 12) & 0xFu;

    uint32_t offset = 0;
    if (!reg_off) {
        offset = op & 0xFFFu;
    } else {
        const uint32_t rm = op & 0xFu;
        const uint32_t shift_type = (op >> 5) & 3u;
        const uint32_t amount = (op >> 7) & 0x1Fu;
        bool dummy_c = false;
        offset = barrel_shift(r_[rm], shift_type, amount, true, dummy_c);
    }

    const uint32_t base = (rn == 15) ? (instr_pc + 8u) : r_[rn];
    const uint32_t new_base = up ? (base + offset) : (base - offset);
    const uint32_t addr = pre ? new_base : base;

    if (load) {
        if ((!pre || wb) && rn != 15) r_[rn] = new_base;
        const uint32_t val = byte_op ? bus_->arm_read8(addr) : read32_rotated(bus_, addr);
        if (rd == 15) r_[15] = val & ~3u; else r_[rd] = val;
    } else {
        const uint32_t val = (rd == 15) ? (instr_pc + 12u) : r_[rd];
        if (byte_op) {
            bus_->arm_write8(addr, static_cast<uint8_t>(val & 0xFFu));
        } else {
            bus_->arm_write32(addr & ~3u, val);
        }
        if ((!pre || wb) && rn != 15) r_[rn] = new_base;
    }
}

void Arm7Cpu::exec_block_transfer(uint32_t op, uint32_t instr_pc) {
    const bool pre   = (op & (1u << 24)) != 0;
    const bool up    = (op & (1u << 23)) != 0;
    const bool s_bit = (op & (1u << 22)) != 0;
    const bool wb    = (op & (1u << 21)) != 0;
    const bool load  = (op & (1u << 20)) != 0;
    const uint32_t rn = (op >> 16) & 0xFu;
    const uint32_t reg_list = op & 0xFFFFu;

    if (reg_list == 0) {
        return;
    }

    int count = 0;
    for (int i = 0; i < 16; ++i) {
        if (reg_list & (1u << i)) ++count;
    }

    const uint32_t base = r_[rn];
    uint32_t start_addr = 0;
    uint32_t final_base = base;

    if (up) {
        start_addr = pre ? (base + 4u) : base;
        final_base = base + static_cast<uint32_t>(count * 4);
    } else {
        final_base = base - static_cast<uint32_t>(count * 4);
        start_addr = pre ? final_base : (final_base + 4u);
    }

    const bool has_pc = (reg_list & (1u << 15)) != 0;
    const bool user_bank_transfer = s_bit && (!load || !has_pc);
    const uint32_t saved_mode = cpsr_ & 0x1Fu;

    if (load) {
        if (wb && !(reg_list & (1u << rn))) {
            r_[rn] = final_base;
        }
        if (user_bank_transfer) switch_mode(kModeUsr);

        uint32_t addr = start_addr & ~3u;
        for (int i = 0; i < 16; ++i) {
            if (reg_list & (1u << i)) {
                const uint32_t val = bus_->arm_read32(addr);
                addr += 4u;
                if (i == 15) {
                    if (s_bit && mode_to_bank(cpsr_ & 0x1Fu) != BankUsr) {
                        set_cpsr(get_spsr());
                    }
                    r_[15] = val & ((cpsr_ & kFlagT) ? ~1u : ~3u);
                } else {
                    r_[i] = val;
                }
            }
        }
        if (user_bank_transfer) switch_mode(saved_mode);
    } else {
        int first_reg = -1;
        for (int i = 0; i < 16; ++i) {
            if (reg_list & (1u << i)) { first_reg = i; break; }
        }
        if (user_bank_transfer) switch_mode(kModeUsr);

        uint32_t addr = start_addr & ~3u;
        for (int i = 0; i < 16; ++i) {
            if (reg_list & (1u << i)) {
                uint32_t val = 0;
                if (i == 15) {
                    val = instr_pc + 12u;
                } else if (i == static_cast<int>(rn) && wb && i != first_reg) {
                    val = final_base;
                } else {
                    val = r_[i];
                }
                bus_->arm_write32(addr, val);
                addr += 4u;
            }
        }
        if (user_bank_transfer) switch_mode(saved_mode);
        if (wb) r_[rn] = final_base;
    }
}

void Arm7Cpu::exec_branch(uint32_t op, uint32_t instr_pc) {
    const bool link = (op & (1u << 24)) != 0;
    int32_t off = static_cast<int32_t>(op & 0x00FFFFFFu);
    if (off & 0x00800000) off |= static_cast<int32_t>(0xFF000000u);
    off <<= 2;
    if (link) {
        r_[14] = instr_pc + 4u;
    }
    r_[15] = static_cast<uint32_t>(static_cast<int32_t>(instr_pc + 8u) + off) & ~3u;
}

int Arm7Cpu::step_arm() {
    const uint32_t instr_pc = r_[15];
    const uint32_t op = bus_->arm_read32(instr_pc);
    r_[15] = instr_pc + 4u;

    const uint32_t cond = op >> 28;
    if (cond != 0xEu && !check_cond(cond)) {
        return 1;
    }

    const uint32_t bits27_25 = (op >> 25) & 7u;
    switch (bits27_25) {
        case 0:
            // BX Rn: switches to Thumb if target bit 0 is set!
            if ((op & 0x0FFFFFF0u) == 0x012FFF10u) {
                const uint32_t rm = op & 0xFu;
                const uint32_t target = (rm == 15) ? (instr_pc + 8u) : r_[rm];
                if (target & 1u) {
                    cpsr_ |= kFlagT;
                    r_[15] = target & ~1u;
                } else {
                    cpsr_ &= ~kFlagT;
                    r_[15] = target & ~3u;
                }
                return 3;
            }
            if ((op & 0x0FC000F0u) == 0x00000090u) {
                exec_multiply(op);
                return 3;
            }
            if ((op & 0x0F8000F0u) == 0x00800090u) {
                exec_multiply_long(op);
                return 4;
            }
            if ((op & 0x0FB00FF0u) == 0x01000090u) {
                exec_single_swap(op);
                return 4;
            }
            if ((op & 0x00000090u) == 0x00000090u && ((op >> 5) & 3u) != 0) {
                exec_halfword_transfer(op, instr_pc);
                return 3;
            }
            exec_data_processing(op, instr_pc);
            return 1;

        case 1:
            exec_data_processing(op, instr_pc);
            return 1;

        case 2:
        case 3:
            if (bits27_25 == 3 && (op & (1u << 4))) {
                enter_exception(0x00000004u, kModeUnd, instr_pc + 4u, false);
                return 3;
            }
            exec_single_transfer(op, instr_pc);
            return 3;

        case 4:
            exec_block_transfer(op, instr_pc);
            return 4;

        case 5:
            exec_branch(op, instr_pc);
            return 3;

        case 6:
            return 1;

        case 7:
            if (op & (1u << 24)) {
                enter_exception(0x00000008u, kModeSvc, instr_pc + 4u, false);
                return 3;
            }
            return 1;
    }

    return 1;
}

// ============================================================================
// 16-bit ARMv4T Thumb Instruction Execution (All 19 Formats)
// ============================================================================

int Arm7Cpu::step_thumb() {
    const uint32_t instr_pc = r_[15];
    const uint16_t op = bus_->arm_read16(instr_pc & ~1u);
    r_[15] = instr_pc + 2u;

    const uint32_t top4 = (op >> 12) & 0xFu;

    switch (top4) {
        case 0x0:
        case 0x1: {
            if ((op & 0xF800u) == 0x1800u) {
                // Format 2: ADD / SUB (reg or imm3)
                const bool is_imm = (op & (1u << 10)) != 0;
                const bool is_sub = (op & (1u << 9)) != 0;
                const uint32_t rn_imm = (op >> 6) & 7u;
                const uint32_t rs = (op >> 3) & 7u;
                const uint32_t rd = op & 7u;
                const uint32_t rhs = is_imm ? rn_imm : r_[rn_imm];
                r_[rd] = is_sub ? alu_sub(r_[rs], rhs, true) : alu_add(r_[rs], rhs, true);
                return 1;
            }
            // Format 1: Move shifted register (LSL / LSR / ASR #imm5)
            const uint32_t shift_type = (op >> 11) & 3u;
            const uint32_t imm5 = (op >> 6) & 0x1Fu;
            const uint32_t rs = (op >> 3) & 7u;
            const uint32_t rd = op & 7u;
            bool carry = (cpsr_ & kFlagC) != 0;
            const uint32_t res = barrel_shift(r_[rs], shift_type, imm5, true, carry);
            r_[rd] = res;
            set_nz(res);
            if (carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC;
            return 1;
        }

        case 0x2:
        case 0x3: {
            // Format 3: MOV / CMP / ADD / SUB #imm8
            const uint32_t subop = (op >> 11) & 3u;
            const uint32_t rd = (op >> 8) & 7u;
            const uint32_t imm8 = op & 0xFFu;
            switch (subop) {
                case 0: r_[rd] = imm8; set_nz(imm8); break;             // MOV
                case 1: (void)alu_sub(r_[rd], imm8, true); break;       // CMP
                case 2: r_[rd] = alu_add(r_[rd], imm8, true); break;    // ADD
                case 3: r_[rd] = alu_sub(r_[rd], imm8, true); break;    // SUB
            }
            return 1;
        }

        case 0x4: {
            if ((op & 0xFC00u) == 0x4000u) {
                // Format 4: ALU operations
                const uint32_t alu_op = (op >> 6) & 0xFu;
                const uint32_t rs = (op >> 3) & 7u;
                const uint32_t rd = op & 7u;
                bool carry = (cpsr_ & kFlagC) != 0;
                switch (alu_op) {
                    case 0x0: r_[rd] &= r_[rs]; set_nz(r_[rd]); break; // AND
                    case 0x1: r_[rd] ^= r_[rs]; set_nz(r_[rd]); break; // EOR
                    case 0x2: r_[rd] = barrel_shift(r_[rd], 0, r_[rs] & 0xFFu, false, carry); set_nz(r_[rd]); if (carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC; break; // LSL
                    case 0x3: r_[rd] = barrel_shift(r_[rd], 1, r_[rs] & 0xFFu, false, carry); set_nz(r_[rd]); if (carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC; break; // LSR
                    case 0x4: r_[rd] = barrel_shift(r_[rd], 2, r_[rs] & 0xFFu, false, carry); set_nz(r_[rd]); if (carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC; break; // ASR
                    case 0x5: r_[rd] = alu_adc(r_[rd], r_[rs], true); break; // ADC
                    case 0x6: r_[rd] = alu_sbc(r_[rd], r_[rs], true); break; // SBC
                    case 0x7: r_[rd] = barrel_shift(r_[rd], 3, r_[rs] & 0xFFu, false, carry); set_nz(r_[rd]); if (carry) cpsr_ |= kFlagC; else cpsr_ &= ~kFlagC; break; // ROR
                    case 0x8: set_nz(r_[rd] & r_[rs]); break;                // TST
                    case 0x9: r_[rd] = alu_sub(0u, r_[rs], true); break;     // NEG
                    case 0xA: (void)alu_sub(r_[rd], r_[rs], true); break;    // CMP
                    case 0xB: (void)alu_add(r_[rd], r_[rs], true); break;    // CMN
                    case 0xC: r_[rd] |= r_[rs]; set_nz(r_[rd]); break;       // ORR
                    case 0xD: r_[rd] *= r_[rs]; set_nz(r_[rd]); break;       // MUL
                    case 0xE: r_[rd] &= ~r_[rs]; set_nz(r_[rd]); break;      // BIC
                    case 0xF: r_[rd] = ~r_[rs]; set_nz(r_[rd]); break;       // MVN
                }
                return 1;
            }
            if ((op & 0xFC00u) == 0x4400u) {
                // Format 5: Hi register ops / BX
                const uint32_t hi_op = (op >> 8) & 3u;
                const uint32_t h1 = (op >> 7) & 1u;
                const uint32_t h2 = (op >> 6) & 1u;
                const uint32_t rs = ((op >> 3) & 7u) | (h2 << 3);
                const uint32_t rd = (op & 7u) | (h1 << 3);
                const uint32_t rs_val = (rs == 15) ? (instr_pc + 4u) : r_[rs];
                const uint32_t rd_val = (rd == 15) ? (instr_pc + 4u) : r_[rd];
                switch (hi_op) {
                    case 0: // ADD
                        if (rd == 15) r_[15] = (rd_val + rs_val) & ~1u;
                        else r_[rd] = rd_val + rs_val;
                        break;
                    case 1: // CMP
                        (void)alu_sub(rd_val, rs_val, true);
                        break;
                    case 2: // MOV
                        if (rd == 15) r_[15] = rs_val & ~1u;
                        else r_[rd] = rs_val;
                        break;
                    case 3: // BX
                        if (rs_val & 1u) {
                            cpsr_ |= kFlagT;
                            r_[15] = rs_val & ~1u;
                        } else {
                            cpsr_ &= ~kFlagT;
                            r_[15] = rs_val & ~3u;
                        }
                        return 3;
                }
                return 1;
            }
            // Format 6: PC-relative load (LDR Rd, [PC, #imm8*4])
            const uint32_t rd = (op >> 8) & 7u;
            const uint32_t addr = ((instr_pc + 4u) & ~3u) + ((op & 0xFFu) << 2);
            r_[rd] = bus_->arm_read32(addr);
            return 3;
        }

        case 0x5: {
            // Format 7 & 8: Load/store with register offset
            const uint32_t ro = (op >> 6) & 7u;
            const uint32_t rb = (op >> 3) & 7u;
            const uint32_t rd = op & 7u;
            const uint32_t addr = r_[rb] + r_[ro];
            const uint32_t mode = (op >> 9) & 7u;
            switch (mode) {
                case 0: bus_->arm_write32(addr & ~3u, r_[rd]); break; // STR
                case 1: bus_->arm_write16(addr & ~1u, static_cast<uint16_t>(r_[rd])); break; // STRH
                case 2: bus_->arm_write8(addr, static_cast<uint8_t>(r_[rd])); break; // STRB
                case 3: r_[rd] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bus_->arm_read8(addr)))); break; // LDSB
                case 4: r_[rd] = read32_rotated(bus_, addr); break; // LDR
                case 5: r_[rd] = read16_rotated(bus_, addr); break; // LDRH
                case 6: r_[rd] = bus_->arm_read8(addr); break;      // LDRB
                case 7:
                    r_[rd] = (addr & 1u)
                        ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bus_->arm_read8(addr))))
                        : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(bus_->arm_read16(addr))));
                    break; // LDSH
            }
            return 3;
        }

        case 0x6:
        case 0x7: {
            // Format 9: Load/store with immediate offset
            const bool byte_op = (op & (1u << 12)) != 0;
            const bool load = (op & (1u << 11)) != 0;
            const uint32_t imm5 = (op >> 6) & 0x1Fu;
            const uint32_t rb = (op >> 3) & 7u;
            const uint32_t rd = op & 7u;
            const uint32_t addr = r_[rb] + (byte_op ? imm5 : (imm5 << 2));
            if (load) {
                r_[rd] = byte_op ? bus_->arm_read8(addr) : read32_rotated(bus_, addr);
            } else {
                if (byte_op) bus_->arm_write8(addr, static_cast<uint8_t>(r_[rd]));
                else bus_->arm_write32(addr & ~3u, r_[rd]);
            }
            return 3;
        }

        case 0x8: {
            // Format 10: Load/store halfword immediate
            const bool load = (op & (1u << 11)) != 0;
            const uint32_t imm5 = (op >> 6) & 0x1Fu;
            const uint32_t rb = (op >> 3) & 7u;
            const uint32_t rd = op & 7u;
            const uint32_t addr = r_[rb] + (imm5 << 1);
            if (load) r_[rd] = read16_rotated(bus_, addr);
            else bus_->arm_write16(addr & ~1u, static_cast<uint16_t>(r_[rd]));
            return 3;
        }

        case 0x9: {
            // Format 11: SP-relative load/store
            const bool load = (op & (1u << 11)) != 0;
            const uint32_t rd = (op >> 8) & 7u;
            const uint32_t addr = r_[13] + ((op & 0xFFu) << 2);
            if (load) r_[rd] = read32_rotated(bus_, addr);
            else bus_->arm_write32(addr & ~3u, r_[rd]);
            return 3;
        }

        case 0xA: {
            // Format 12: Load address (ADD Rd, PC/SP, #imm8*4)
            const bool use_sp = (op & (1u << 11)) != 0;
            const uint32_t rd = (op >> 8) & 7u;
            const uint32_t base = use_sp ? r_[13] : ((instr_pc + 4u) & ~3u);
            r_[rd] = base + ((op & 0xFFu) << 2);
            return 1;
        }

        case 0xB: {
            if ((op & 0xFF00u) == 0xB000u) {
                // Format 13: Add offset to SP
                const bool sub = (op & 0x0080u) != 0;
                const uint32_t imm = (op & 0x7Fu) << 2;
                r_[13] = sub ? (r_[13] - imm) : (r_[13] + imm);
                return 1;
            }
            if ((op & 0xF600u) == 0xB400u) {
                // Format 14: PUSH / POP
                const bool load = (op & (1u << 11)) != 0;
                const bool pc_lr = (op & (1u << 8)) != 0;
                const uint32_t rlist = op & 0xFFu;
                if (load) {
                    uint32_t sp = r_[13];
                    for (int i = 0; i < 8; ++i) {
                        if (rlist & (1u << i)) {
                            r_[i] = bus_->arm_read32(sp & ~3u);
                            sp += 4u;
                        }
                    }
                    if (pc_lr) {
                        const uint32_t val = bus_->arm_read32(sp & ~3u);
                        sp += 4u;
                        r_[15] = val & ~1u; // ARMv4T POP {PC} stays in Thumb
                    }
                    r_[13] = sp;
                } else {
                    int cnt = pc_lr ? 1 : 0;
                    for (int i = 0; i < 8; ++i) if (rlist & (1u << i)) ++cnt;
                    uint32_t sp = r_[13] - static_cast<uint32_t>(cnt * 4);
                    r_[13] = sp;
                    for (int i = 0; i < 8; ++i) {
                        if (rlist & (1u << i)) {
                            bus_->arm_write32(sp & ~3u, r_[i]);
                            sp += 4u;
                        }
                    }
                    if (pc_lr) {
                        bus_->arm_write32(sp & ~3u, r_[14]);
                    }
                }
                return 4;
            }
            return 1;
        }

        case 0xC: {
            // Format 15: Multiple load/store (STMIA / LDMIA)
            const bool load = (op & (1u << 11)) != 0;
            const uint32_t rb = (op >> 8) & 7u;
            const uint32_t rlist = op & 0xFFu;
            uint32_t addr = r_[rb];
            if (load) {
                for (int i = 0; i < 8; ++i) {
                    if (rlist & (1u << i)) {
                        r_[i] = bus_->arm_read32(addr & ~3u);
                        addr += 4u;
                    }
                }
                if (!(rlist & (1u << rb))) {
                    r_[rb] = addr;
                }
            } else {
                for (int i = 0; i < 8; ++i) {
                    if (rlist & (1u << i)) {
                        bus_->arm_write32(addr & ~3u, r_[i]);
                        addr += 4u;
                    }
                }
                r_[rb] = addr;
            }
            return 4;
        }

        case 0xD: {
            const uint32_t cond = (op >> 8) & 0xFu;
            if (cond == 0xFu) {
                // Format 17: SWI
                enter_exception(0x00000008u, kModeSvc, instr_pc + 2u, false);
                return 3;
            }
            if (cond < 0xEu) {
                // Format 16: Conditional branch
                if (check_cond(cond)) {
                    const int32_t off = static_cast<int32_t>(static_cast<int8_t>(op & 0xFFu)) << 1;
                    r_[15] = static_cast<uint32_t>(static_cast<int32_t>(instr_pc + 4u) + off) & ~1u;
                    return 3;
                }
            }
            return 1;
        }

        case 0xE: {
            // Format 18: Unconditional branch
            if ((op & 0xF800u) == 0xE000u) {
                int32_t off = static_cast<int32_t>(op & 0x7FFu);
                if (off & 0x400) off |= static_cast<int32_t>(0xFFFFF800u);
                off <<= 1;
                r_[15] = static_cast<uint32_t>(static_cast<int32_t>(instr_pc + 4u) + off) & ~1u;
                return 3;
            }
            return 1;
        }

        case 0xF: {
            // Format 19: Long branch with link (BL prefix + suffix)
            const bool is_suffix = (op & (1u << 11)) != 0;
            const uint32_t imm11 = op & 0x7FFu;
            if (!is_suffix) {
                int32_t off = static_cast<int32_t>(imm11);
                if (off & 0x400) off |= static_cast<int32_t>(0xFFFFF800u);
                r_[14] = static_cast<uint32_t>(static_cast<int32_t>(instr_pc + 4u) + (off << 12));
                return 1;
            } else {
                const uint32_t target = r_[14] + (imm11 << 1);
                r_[14] = (instr_pc + 2u) | 1u;
                r_[15] = target & ~1u;
                return 3;
            }
        }
    }

    return 1;
}

int Arm7Cpu::step_no_irq() {
    if (!bus_) return 1;
    total_insns_++;
    if (cpsr_ & kFlagT) {
        return step_thumb();
    }
    return step_arm();
}

int Arm7Cpu::step() {
    if (!bus_) return 1;

    // Check pending exceptions (FIQ has higher priority than IRQ)
    // On ARM7TDMI, both ARM and Thumb save LR = next_instr_pc + 4 for IRQ/FIQ
    // so the standard handler's `SUBS PC, LR, #4` returns to `next_instr_pc`.
    if (fiq_line_ && !(cpsr_ & kFlagF)) {
        enter_exception(0x0000001Cu, kModeFiq, r_[15] + 4u, true);
        return 3;
    }
    if (irq_line_ && !(cpsr_ & kFlagI)) {
        enter_exception(0x00000018u, kModeIrq, r_[15] + 4u, false);
        return 3;
    }

    return step_no_irq();
}

int Arm7Cpu::run(int cycles) {
    int spent = 0;
    if (!recomp_mod_ || !recomp_mod_->entries || recomp_mod_->entry_count == 0) {
        while (spent < cycles) {
            spent += step();
        }
        return spent;
    }

    while (spent < cycles) {
        if ((fiq_line_ && !(cpsr_ & kFlagF)) || (irq_line_ && !(cpsr_ & kFlagI))) {
            spent += step();
            continue;
        }
        const uint32_t pc_now = r_[15];
        const uint8_t is_thumb = (cpsr_ & kFlagT) ? 1u : 0u;
        const uint64_t key = (static_cast<uint64_t>(pc_now) << 1) | is_thumb;

        // Binary search sorted (addr, thumb) table
        size_t lo = 0, hi = recomp_mod_->entry_count;
        RecompBlockFn fn = nullptr;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2u;
            const auto& e = recomp_mod_->entries[mid];
            const uint64_t ek = (static_cast<uint64_t>(e.addr) << 1) | (e.thumb ? 1u : 0u);
            if (ek == key) { fn = e.fn; break; }
            if (ek < key) lo = mid + 1u;
            else hi = mid;
        }

        if (fn) {
            recomp_hits_++;
            spent += fn(*this);
        } else {
            recomp_misses_++;
            spent += step_no_irq();
        }
    }
    return spent;
}

void Arm7Cpu::save_state(StateWriter& w) const {
    w.write_array(r_);
    w.write_pod(cpsr_);
    w.write_array(usr_r8_14_);
    w.write_array(fiq_r8_14_);
    w.write_array(irq_r13_14_);
    w.write_array(svc_r13_14_);
    w.write_array(abt_r13_14_);
    w.write_array(und_r13_14_);
    w.write_array(spsr_);
    w.write_pod(fiq_line_);
    w.write_pod(irq_line_);
    w.write_pod(total_insns_);
}

bool Arm7Cpu::load_state(StateReader& r) {
    r.read_array(r_);
    r.read_pod(cpsr_);
    r.read_array(usr_r8_14_);
    r.read_array(fiq_r8_14_);
    r.read_array(irq_r13_14_);
    r.read_array(svc_r13_14_);
    r.read_array(abt_r13_14_);
    r.read_array(und_r13_14_);
    r.read_array(spsr_);
    r.read_pod(fiq_line_);
    r.read_pod(irq_line_);
    r.read_pod(total_insns_);
    return r.ok();
}

} // namespace ddp2::hw
