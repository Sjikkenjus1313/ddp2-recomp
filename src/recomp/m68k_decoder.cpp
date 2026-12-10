#include "ddp2/recomp/m68k_decoder.h"

namespace ddp2::recomp {

namespace {

// EA validity masks (bit N corresponds to mode N, bits 7..11 correspond to mode 7 reg 0..4)
constexpr uint16_t kEaDn     = 1u << 0;
constexpr uint16_t kEaAn     = 1u << 1;
constexpr uint16_t kEaInd    = 1u << 2;
constexpr uint16_t kEaPost   = 1u << 3;
constexpr uint16_t kEaPre    = 1u << 4;
constexpr uint16_t kEaDisp   = 1u << 5;
constexpr uint16_t kEaIdx    = 1u << 6;
constexpr uint16_t kEaAbsW   = 1u << 7;
constexpr uint16_t kEaAbsL   = 1u << 8;
constexpr uint16_t kEaPcDisp = 1u << 9;
constexpr uint16_t kEaPcIdx  = 1u << 10;
constexpr uint16_t kEaImm    = 1u << 11;

constexpr uint16_t kEaAll       = 0x0FFFu;
constexpr uint16_t kEaData      = kEaAll & ~kEaAn;
constexpr uint16_t kEaMem       = kEaAll & ~(kEaDn | kEaAn);
constexpr uint16_t kEaAlterable = kEaDn | kEaAn | kEaInd | kEaPost | kEaPre | kEaDisp | kEaIdx | kEaAbsW | kEaAbsL;
constexpr uint16_t kEaDataAlt   = kEaAlterable & ~kEaAn;
constexpr uint16_t kEaMemAlt    = kEaAlterable & ~(kEaDn | kEaAn);
constexpr uint16_t kEaControl   = kEaInd | kEaDisp | kEaIdx | kEaAbsW | kEaAbsL | kEaPcDisp | kEaPcIdx;
constexpr uint16_t kEaCtrlAlt   = kEaInd | kEaDisp | kEaIdx | kEaAbsW | kEaAbsL;

inline uint16_t ea_bit(uint8_t mode, uint8_t reg) {
    if (mode < 7u) return static_cast<uint16_t>(1u << mode);
    if (reg <= 4u) return static_cast<uint16_t>(1u << (7u + reg));
    return 0u;
}

inline uint8_t ea_extra_cycles(const M68kEa& ea, uint8_t size) {
    const bool is_long = (size == 4u);
    switch (ea.mode) {
        case EaMode::Dn:
        case EaMode::An:     return 0;
        case EaMode::AnInd:  return is_long ? 8 : 4;
        case EaMode::AnPost: return is_long ? 8 : 4;
        case EaMode::AnPre:  return is_long ? 10 : 6;
        case EaMode::AnDisp: return is_long ? 12 : 8;
        case EaMode::AnIdx:  return is_long ? 14 : 10;
        case EaMode::AbsW:   return is_long ? 12 : 8;
        case EaMode::AbsL:   return is_long ? 16 : 12;
        case EaMode::PcDisp: return is_long ? 12 : 8;
        case EaMode::PcIdx:  return is_long ? 14 : 10;
        case EaMode::Imm:    return is_long ? 8 : 4;
        default:             return 0;
    }
}

struct Stream {
    uint32_t cursor;
    const WordReader& reader;
    bool ok = true;

    uint16_t fetch16() {
        uint16_t w = 0;
        if (!ok || !reader(cursor, w)) {
            ok = false;
            return 0;
        }
        cursor += 2u;
        return w;
    }

    uint32_t fetch32() {
        const uint32_t hi = fetch16();
        const uint32_t lo = fetch16();
        return (hi << 16) | lo;
    }
};

bool decode_ea(Stream& st, uint8_t mode, uint8_t reg, uint8_t size, uint16_t allowed, M68kEa& out) {
    const uint16_t bit = ea_bit(mode, reg);
    if ((bit & allowed) == 0u) return false;
    if (mode == 1u && size == 1u) return false; // Byte access to An is illegal on 68000

    out = M68kEa{};
    out.reg = reg;

    switch (mode) {
        case 0: out.mode = EaMode::Dn; return true;
        case 1: out.mode = EaMode::An; return true;
        case 2: out.mode = EaMode::AnInd; return true;
        case 3: out.mode = EaMode::AnPost; return true;
        case 4: out.mode = EaMode::AnPre; return true;
        case 5:
            out.mode = EaMode::AnDisp;
            out.disp = static_cast<int16_t>(st.fetch16());
            return st.ok;
        case 6: {
            out.mode = EaMode::AnIdx;
            const uint16_t ext = st.fetch16();
            if (!st.ok) return false;
            out.idx_is_addr = (ext & 0x8000u) != 0;
            out.idx_reg = static_cast<uint8_t>((ext >> 12) & 7u);
            out.idx_is_long = (ext & 0x0800u) != 0;
            out.disp = static_cast<int8_t>(ext & 0xFFu);
            return true;
        }
        case 7:
            switch (reg) {
                case 0:
                    out.mode = EaMode::AbsW;
                    out.disp = static_cast<int16_t>(st.fetch16());
                    return st.ok;
                case 1:
                    out.mode = EaMode::AbsL;
                    out.imm = st.fetch32();
                    return st.ok;
                case 2:
                    out.mode = EaMode::PcDisp;
                    out.ext_pc = st.cursor;
                    out.disp = static_cast<int16_t>(st.fetch16());
                    return st.ok;
                case 3: {
                    out.mode = EaMode::PcIdx;
                    out.ext_pc = st.cursor;
                    const uint16_t ext = st.fetch16();
                    if (!st.ok) return false;
                    out.idx_is_addr = (ext & 0x8000u) != 0;
                    out.idx_reg = static_cast<uint8_t>((ext >> 12) & 7u);
                    out.idx_is_long = (ext & 0x0800u) != 0;
                    out.disp = static_cast<int8_t>(ext & 0xFFu);
                    return true;
                }
                case 4:
                    out.mode = EaMode::Imm;
                    if (size == 1u)      out.imm = st.fetch16() & 0xFFu;
                    else if (size == 2u) out.imm = st.fetch16();
                    else                 out.imm = st.fetch32();
                    return st.ok;
                default:
                    return false;
            }
        default:
            return false;
    }
}

uint8_t decode_size2(uint8_t bits) {
    switch (bits & 3u) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 4;
        default: return 0;
    }
}

M68kOpKind decode_shift_kind(uint8_t type, bool left) {
    switch (type & 3u) {
        case 0: return left ? M68kOpKind::Asl  : M68kOpKind::Asr;
        case 1: return left ? M68kOpKind::Lsl  : M68kOpKind::Lsr;
        case 2: return left ? M68kOpKind::Roxl : M68kOpKind::Roxr;
        case 3: return left ? M68kOpKind::Rol  : M68kOpKind::Ror;
    }
    return M68kOpKind::Invalid;
}

void resolve_jump_target(M68kInstr& ins, const M68kEa& ea) {
    if (ea.mode == EaMode::AbsW) {
        ins.branch_target = static_cast<uint32_t>(ea.disp) & 0xFFFFFFu;
        ins.has_direct_target = true;
    } else if (ea.mode == EaMode::AbsL) {
        ins.branch_target = ea.imm & 0xFFFFFFu;
        ins.has_direct_target = true;
    } else if (ea.mode == EaMode::PcDisp) {
        ins.branch_target = static_cast<uint32_t>(static_cast<int32_t>(ea.ext_pc) + ea.disp) & 0xFFFFFFu;
        ins.has_direct_target = true;
    } else {
        ins.is_indirect_jump = true;
    }
}

} // namespace

M68kInstr decode_m68k(uint32_t pc, const WordReader& read16) {
    M68kInstr ins{};
    ins.pc = pc & 0xFFFFFFu;

    Stream st{ ins.pc, read16, true };
    const uint16_t op = st.fetch16();
    if (!st.ok) return ins;
    ins.op = op;

    const uint8_t group = static_cast<uint8_t>((op >> 12) & 0x0Fu);
    const uint8_t rx    = static_cast<uint8_t>((op >> 9) & 7u);
    const uint8_t ry    = static_cast<uint8_t>(op & 7u);
    const uint8_t mode  = static_cast<uint8_t>((op >> 3) & 7u);
    ins.reg_dst = rx;
    ins.reg_src = ry;

    auto finish = [&](bool ok) -> M68kInstr {
        if (!ok || !st.ok) {
            ins.valid = false;
            ins.kind = M68kOpKind::Invalid;
            return ins;
        }
        ins.valid = true;
        ins.byte_len = static_cast<uint8_t>(st.cursor - ins.pc);
        return ins;
    };

    switch (group) {
        // ====================================================================
        // Group 0: Bit ops, MOVEP, Immediate ALU (ORI/ANDI/SUBI/ADDI/EORI/CMPI)
        // ====================================================================
        case 0x0: {
            // Dynamic bit ops & MOVEP: bit 8 == 1
            if (op & 0x0100u) {
                if (mode == 1u) {
                    // MOVEP
                    ins.kind = M68kOpKind::MoveP;
                    ins.size = (op & 0x0040u) ? 4u : 2u;
                    ins.movem_to_reg = (op & 0x0080u) == 0u; // bit 7 == 0: mem->reg, 1: reg->mem
                    ins.src.mode = EaMode::AnDisp;
                    ins.src.reg = ry;
                    ins.src.disp = static_cast<int16_t>(st.fetch16());
                    ins.cycles = (ins.size == 4u) ? 24 : 16;
                    return finish(st.ok);
                }
                const uint8_t btype = static_cast<uint8_t>((op >> 6) & 3u);
                static constexpr M68kOpKind kBitOps[4] = {
                    M68kOpKind::Btst, M68kOpKind::Bchg, M68kOpKind::Bclr, M68kOpKind::Bset
                };
                ins.kind = kBitOps[btype];
                ins.src.mode = EaMode::Dn;
                ins.src.reg = rx;
                const uint16_t allow = (btype == 0u) ? kEaData : kEaDataAlt;
                ins.size = (mode == 0u) ? 4u : 1u;
                if (!decode_ea(st, mode, ry, ins.size, allow, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>((mode == 0u ? 8 : 8) + ea_extra_cycles(ins.dst, 1));
                return finish(true);
            }

            // Static bit ops: 0000 1000 tt mmm rrr
            if ((op & 0x0F00u) == 0x0800u) {
                const uint8_t btype = static_cast<uint8_t>((op >> 6) & 3u);
                static constexpr M68kOpKind kBitOps[4] = {
                    M68kOpKind::Btst, M68kOpKind::Bchg, M68kOpKind::Bclr, M68kOpKind::Bset
                };
                ins.kind = kBitOps[btype];
                ins.src.mode = EaMode::Imm;
                ins.src.imm = st.fetch16() & 0xFFu;
                if (!st.ok) return finish(false);
                // Note: BTST #imm allows data except #imm itself (mode 7/4 invalid)
                const uint16_t allow = (btype == 0u) ? (kEaData & ~kEaImm) : kEaDataAlt;
                ins.size = (mode == 0u) ? 4u : 1u;
                if (!decode_ea(st, mode, ry, ins.size, allow, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(12 + ea_extra_cycles(ins.dst, 1));
                return finish(true);
            }

            // Immediate ALU: ORI(0), ANDI(1), SUBI(2), ADDI(3), EORI(5), CMPI(6)
            const uint8_t subop = static_cast<uint8_t>((op >> 9) & 7u);
            if (subop == 4u || subop == 7u) return finish(false);

            // Special CCR / SR forms for ORI(0), ANDI(1), EORI(5)
            if ((op & 0x00FFu) == 0x003Cu && (subop == 0u || subop == 1u || subop == 5u)) {
                ins.kind = (subop == 0u) ? M68kOpKind::OrICcr : (subop == 1u ? M68kOpKind::AndICcr : M68kOpKind::EorICcr);
                ins.size = 1;
                ins.src.mode = EaMode::Imm;
                ins.src.imm = st.fetch16() & 0xFFu;
                ins.cycles = 20;
                return finish(st.ok);
            }
            if ((op & 0x00FFu) == 0x007Cu && (subop == 0u || subop == 1u || subop == 5u)) {
                ins.kind = (subop == 0u) ? M68kOpKind::OrISr : (subop == 1u ? M68kOpKind::AndISr : M68kOpKind::EorISr);
                ins.size = 2;
                ins.src.mode = EaMode::Imm;
                ins.src.imm = st.fetch16();
                ins.cycles = 20;
                return finish(st.ok);
            }

            ins.size = decode_size2(static_cast<uint8_t>((op >> 6) & 3u));
            if (ins.size == 0u) return finish(false);

            static constexpr M68kOpKind kImmOps[8] = {
                M68kOpKind::OrI, M68kOpKind::AndI, M68kOpKind::SubI, M68kOpKind::AddI,
                M68kOpKind::Invalid, M68kOpKind::EorI, M68kOpKind::CmpI, M68kOpKind::Invalid
            };
            ins.kind = kImmOps[subop];
            ins.src.mode = EaMode::Imm;
            if (ins.size == 1u)      ins.src.imm = st.fetch16() & 0xFFu;
            else if (ins.size == 2u) ins.src.imm = st.fetch16();
            else                     ins.src.imm = st.fetch32();
            if (!st.ok) return finish(false);

            if (!decode_ea(st, mode, ry, ins.size, kEaDataAlt, ins.dst)) return finish(false);
            ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 16 : 8) + ea_extra_cycles(ins.dst, ins.size));
            return finish(true);
        }

        // ====================================================================
        // Groups 1, 2, 3: MOVE.B, MOVE.L/MOVEA.L, MOVE.W/MOVEA.W
        // ====================================================================
        case 0x1:
        case 0x2:
        case 0x3: {
            ins.size = (group == 0x1) ? 1u : ((group == 0x3) ? 2u : 4u);
            const uint8_t dst_mode = static_cast<uint8_t>((op >> 6) & 7u);
            const uint8_t dst_reg  = rx;

            // Source EA comes first in instruction stream
            if (!decode_ea(st, mode, ry, ins.size, kEaAll, ins.src)) return finish(false);

            if (dst_mode == 1u) {
                if (ins.size == 1u) return finish(false); // MOVEA.B does not exist
                ins.kind = M68kOpKind::MoveA;
                ins.dst.mode = EaMode::An;
                ins.dst.reg = dst_reg;
            } else {
                ins.kind = M68kOpKind::Move;
                if (!decode_ea(st, dst_mode, dst_reg, ins.size, kEaDataAlt, ins.dst)) return finish(false);
            }
            ins.cycles = static_cast<uint8_t>(4 + ea_extra_cycles(ins.src, ins.size) + ea_extra_cycles(ins.dst, ins.size));
            return finish(true);
        }

        // ====================================================================
        // Group 4: Miscellaneous (LEA, PEA, MOVEM, JMP, JSR, RTS, RTE, CLR, NEG, TST, SWAP, EXT, LINK, UNLK, TRAP, ...)
        // ====================================================================
        case 0x4: {
            // CHK.W <ea>, Dn : 0100 rrr 110 mmm rrr
            if ((op & 0xF1C0u) == 0x4180u) {
                ins.kind = M68kOpKind::Chk;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(10 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            // LEA <ea>, An : 0100 rrr 111 mmm rrr
            if ((op & 0xF1C0u) == 0x41C0u) {
                ins.kind = M68kOpKind::Lea;
                ins.size = 4;
                if (!decode_ea(st, mode, ry, 4, kEaControl, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(4 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }

            // Fixed-bit misc opcodes
            if (op == 0x4AFCu) {
                ins.kind = M68kOpKind::Illegal;
                ins.ends_block = true;
                ins.cycles = 34;
                return finish(true);
            }
            if ((op & 0xFFF0u) == 0x4E40u) {
                ins.kind = M68kOpKind::Trap;
                ins.src.imm = op & 0x0Fu;
                ins.ends_block = true;
                ins.cycles = 34;
                return finish(true);
            }
            if ((op & 0xFFF8u) == 0x4E50u) {
                ins.kind = M68kOpKind::Link;
                ins.size = 2;
                ins.src.disp = static_cast<int16_t>(st.fetch16());
                ins.cycles = 16;
                return finish(st.ok);
            }
            if ((op & 0xFFF8u) == 0x4E58u) {
                ins.kind = M68kOpKind::Unlk;
                ins.cycles = 12;
                return finish(true);
            }
            if ((op & 0xFFF0u) == 0x4E60u) {
                ins.kind = M68kOpKind::MoveUsp;
                ins.usp_to_an = (op & 0x0008u) != 0u;
                ins.cycles = 4;
                return finish(true);
            }
            if (op == 0x4E70u) { ins.kind = M68kOpKind::Reset; ins.cycles = 132; return finish(true); }
            if (op == 0x4E71u) { ins.kind = M68kOpKind::Nop;   ins.cycles = 4;   return finish(true); }
            if (op == 0x4E72u) {
                ins.kind = M68kOpKind::Stop;
                ins.src.imm = st.fetch16();
                ins.ends_block = true;
                ins.cycles = 4;
                return finish(st.ok);
            }
            if (op == 0x4E73u) { ins.kind = M68kOpKind::Rte;   ins.ends_block = true; ins.cycles = 20; return finish(true); }
            if (op == 0x4E75u) { ins.kind = M68kOpKind::Rts;   ins.ends_block = true; ins.cycles = 16; return finish(true); }
            if (op == 0x4E76u) { ins.kind = M68kOpKind::TrapV; ins.cycles = 4;        return finish(true); }
            if (op == 0x4E77u) { ins.kind = M68kOpKind::Rtr;   ins.ends_block = true; ins.cycles = 20; return finish(true); }

            // JSR / JMP : 0100 1110 10/11 mmm rrr
            if ((op & 0xFFC0u) == 0x4E80u) {
                ins.kind = M68kOpKind::Jsr;
                ins.is_call = true;
                ins.branches = true;
                if (!decode_ea(st, mode, ry, 4, kEaControl, ins.src)) return finish(false);
                resolve_jump_target(ins, ins.src);
                ins.cycles = static_cast<uint8_t>(16 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if ((op & 0xFFC0u) == 0x4EC0u) {
                ins.kind = M68kOpKind::Jmp;
                ins.ends_block = true;
                ins.branches = true;
                if (!decode_ea(st, mode, ry, 4, kEaControl, ins.src)) return finish(false);
                resolve_jump_target(ins, ins.src);
                ins.cycles = static_cast<uint8_t>(8 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }

            // MOVE from SR (40C0), MOVE to CCR (44C0), MOVE to SR (46C0)
            if ((op & 0xFFC0u) == 0x40C0u) {
                ins.kind = M68kOpKind::MoveFromSr;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(6 + ea_extra_cycles(ins.dst, 2));
                return finish(true);
            }
            if ((op & 0xFFC0u) == 0x44C0u) {
                ins.kind = M68kOpKind::MoveToCcr;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(12 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if ((op & 0xFFC0u) == 0x46C0u) {
                ins.kind = M68kOpKind::MoveToSr;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(12 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }

            // NBCD (4800), SWAP (4840..4847), PEA (4840..487F), EXT.W (4880..4887), EXT.L (48C0..48C7)
            if ((op & 0xFFC0u) == 0x4800u) {
                ins.kind = M68kOpKind::Nbcd;
                ins.size = 1;
                if (!decode_ea(st, mode, ry, 1, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(6 + ea_extra_cycles(ins.dst, 1));
                return finish(true);
            }
            if ((op & 0xFFF8u) == 0x4840u) {
                ins.kind = M68kOpKind::Swap;
                ins.size = 4;
                ins.cycles = 4;
                return finish(true);
            }
            if ((op & 0xFFC0u) == 0x4840u) {
                ins.kind = M68kOpKind::Pea;
                ins.size = 4;
                if (!decode_ea(st, mode, ry, 4, kEaControl, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(12 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if ((op & 0xFFF8u) == 0x4880u) {
                ins.kind = M68kOpKind::Ext;
                ins.size = 2; // byte -> word
                ins.cycles = 4;
                return finish(true);
            }
            if ((op & 0xFFF8u) == 0x48C0u) {
                ins.kind = M68kOpKind::Ext;
                ins.size = 4; // word -> long
                ins.cycles = 4;
                return finish(true);
            }

            // MOVEM : 0100 1d00 1s mmm rrr (d=0 reg->mem, d=1 mem->reg; s=0 .W, s=1 .L)
            if ((op & 0xFB80u) == 0x4880u) {
                ins.kind = M68kOpKind::MoveM;
                ins.movem_to_reg = (op & 0x0400u) != 0u;
                ins.size = (op & 0x0040u) ? 4u : 2u;
                ins.movem_mask = st.fetch16();
                if (!st.ok) return finish(false);
                const uint16_t allow = ins.movem_to_reg ? (kEaControl | kEaPost) : (kEaCtrlAlt | kEaPre);
                if (!decode_ea(st, mode, ry, ins.size, allow, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(12 + ea_extra_cycles(ins.src, ins.size));
                return finish(true);
            }

            // TAS (4AC0..4AFF) & TST (4A00..4ABF)
            if ((op & 0xFFC0u) == 0x4AC0u) {
                ins.kind = M68kOpKind::Tas;
                ins.size = 1;
                if (!decode_ea(st, mode, ry, 1, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(10 + ea_extra_cycles(ins.dst, 1));
                return finish(true);
            }
            if ((op & 0xFF00u) == 0x4A00u) {
                ins.kind = M68kOpKind::Tst;
                ins.size = decode_size2(static_cast<uint8_t>((op >> 6) & 3u));
                if (ins.size == 0u) return finish(false);
                if (!decode_ea(st, mode, ry, ins.size, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(4 + ea_extra_cycles(ins.dst, ins.size));
                return finish(true);
            }

            // NEGX (4000), CLR (4200), NEG (4400), NOT (4600)
            if ((op & 0xF900u) == 0x4000u) {
                const uint8_t sub = static_cast<uint8_t>((op >> 9) & 3u);
                static constexpr M68kOpKind kUnary[4] = {
                    M68kOpKind::NegX, M68kOpKind::Clr, M68kOpKind::Neg, M68kOpKind::Not
                };
                ins.kind = kUnary[sub];
                ins.size = decode_size2(static_cast<uint8_t>((op >> 6) & 3u));
                if (ins.size == 0u) return finish(false);
                if (!decode_ea(st, mode, ry, ins.size, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 4) + ea_extra_cycles(ins.dst, ins.size));
                return finish(true);
            }

            return finish(false);
        }

        // ====================================================================
        // Group 5: ADDQ, SUBQ, Scc, DBcc
        // ====================================================================
        case 0x5: {
            if ((op & 0x00C0u) == 0x00C0u) {
                ins.cc = static_cast<uint8_t>((op >> 8) & 0x0Fu);
                if (mode == 1u) {
                    // DBcc Dn, disp16
                    ins.kind = M68kOpKind::DBcc;
                    const uint32_t disp_pc = st.cursor;
                    const int16_t disp = static_cast<int16_t>(st.fetch16());
                    if (!st.ok) return finish(false);
                    ins.branch_target = static_cast<uint32_t>(static_cast<int32_t>(disp_pc) + disp) & 0xFFFFFFu;
                    ins.has_direct_target = true;
                    ins.branches = true;
                    ins.cycles = 10;
                    return finish(true);
                }
                // Scc <ea>
                ins.kind = M68kOpKind::Scc;
                ins.size = 1;
                if (!decode_ea(st, mode, ry, 1, kEaDataAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(6 + ea_extra_cycles(ins.dst, 1));
                return finish(true);
            }

            // ADDQ / SUBQ
            ins.kind = (op & 0x0100u) ? M68kOpKind::SubQ : M68kOpKind::AddQ;
            ins.size = decode_size2(static_cast<uint8_t>((op >> 6) & 3u));
            if (ins.size == 0u) return finish(false);
            ins.src.mode = EaMode::Imm;
            ins.src.imm = (rx == 0u) ? 8u : rx;
            const uint16_t allow = (ins.size == 1u) ? kEaDataAlt : kEaAlterable;
            if (!decode_ea(st, mode, ry, ins.size, allow, ins.dst)) return finish(false);
            ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 8 : 4) + ea_extra_cycles(ins.dst, ins.size));
            return finish(true);
        }

        // ====================================================================
        // Group 6: BRA, BSR, Bcc
        // ====================================================================
        case 0x6: {
            ins.cc = static_cast<uint8_t>((op >> 8) & 0x0Fu);
            const uint32_t base_pc = st.cursor; // PC + 2
            int32_t disp = static_cast<int8_t>(op & 0xFFu);
            if (disp == 0) {
                disp = static_cast<int16_t>(st.fetch16());
                if (!st.ok) return finish(false);
            } else if (static_cast<uint8_t>(op & 0xFFu) == 0xFFu) {
                // 32-bit displacement is 68020+ only; reject on pure 68000
                return finish(false);
            }
            ins.branch_target = static_cast<uint32_t>(static_cast<int32_t>(base_pc) + disp) & 0xFFFFFFu;
            ins.has_direct_target = true;
            ins.branches = true;

            if (ins.cc == 0x0u) {
                ins.kind = M68kOpKind::Bra;
                ins.ends_block = true;
                ins.cycles = 10;
            } else if (ins.cc == 0x1u) {
                ins.kind = M68kOpKind::Bsr;
                ins.is_call = true;
                ins.cycles = 18;
            } else {
                ins.kind = M68kOpKind::Bcc;
                ins.cycles = 10;
            }
            return finish(true);
        }

        // ====================================================================
        // Group 7: MOVEQ
        // ====================================================================
        case 0x7: {
            if (op & 0x0100u) return finish(false);
            ins.kind = M68kOpKind::MoveQ;
            ins.size = 4;
            ins.src.mode = EaMode::Imm;
            ins.src.imm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(op & 0xFFu)));
            ins.cycles = 4;
            return finish(true);
        }

        // ====================================================================
        // Group 8: OR, DIVU, DIVS, SBCD
        // ====================================================================
        case 0x8: {
            const uint8_t opmode = static_cast<uint8_t>((op >> 6) & 7u);
            if (opmode == 3u) {
                ins.kind = M68kOpKind::DivU;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(140 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if (opmode == 7u) {
                ins.kind = M68kOpKind::DivS;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(158 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if (opmode == 4u && (mode == 0u || mode == 1u)) {
                ins.kind = M68kOpKind::Sbcd;
                ins.size = 1;
                ins.bcd_mem = (mode == 1u);
                ins.cycles = ins.bcd_mem ? 18 : 6;
                return finish(true);
            }
            ins.kind = M68kOpKind::Or;
            ins.size = decode_size2(opmode & 3u);
            if (ins.size == 0u) return finish(false);
            if (opmode < 3u) {
                // <ea> | Dn -> Dn
                if (!decode_ea(st, mode, ry, ins.size, kEaData, ins.src)) return finish(false);
                ins.dst.mode = EaMode::Dn;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 4) + ea_extra_cycles(ins.src, ins.size));
            } else {
                // Dn | <ea> -> <ea>
                ins.src.mode = EaMode::Dn;
                ins.src.reg = rx;
                if (!decode_ea(st, mode, ry, ins.size, kEaMemAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 12 : 8) + ea_extra_cycles(ins.dst, ins.size));
            }
            return finish(true);
        }

        // ====================================================================
        // Group 9 & D: SUB/SUBA/SUBX and ADD/ADDA/ADDX
        // ====================================================================
        case 0x9:
        case 0xD: {
            const bool is_add = (group == 0xD);
            const uint8_t opmode = static_cast<uint8_t>((op >> 6) & 7u);
            if (opmode == 3u || opmode == 7u) {
                ins.kind = is_add ? M68kOpKind::AddA : M68kOpKind::SubA;
                ins.size = (opmode == 7u) ? 4u : 2u;
                if (!decode_ea(st, mode, ry, ins.size, kEaAll, ins.src)) return finish(false);
                ins.dst.mode = EaMode::An;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 8) + ea_extra_cycles(ins.src, ins.size));
                return finish(true);
            }
            if ((opmode >= 4u && opmode <= 6u) && (mode == 0u || mode == 1u)) {
                ins.kind = is_add ? M68kOpKind::AddX : M68kOpKind::SubX;
                ins.size = decode_size2(opmode & 3u);
                ins.bcd_mem = (mode == 1u);
                ins.cycles = ins.bcd_mem ? (ins.size == 4u ? 30 : 18) : (ins.size == 4u ? 8 : 4);
                return finish(true);
            }
            ins.kind = is_add ? M68kOpKind::Add : M68kOpKind::Sub;
            ins.size = decode_size2(opmode & 3u);
            if (ins.size == 0u) return finish(false);
            if (opmode < 3u) {
                const uint16_t allow = (ins.size == 1u) ? kEaData : kEaAll;
                if (!decode_ea(st, mode, ry, ins.size, allow, ins.src)) return finish(false);
                ins.dst.mode = EaMode::Dn;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 4) + ea_extra_cycles(ins.src, ins.size));
            } else {
                ins.src.mode = EaMode::Dn;
                ins.src.reg = rx;
                if (!decode_ea(st, mode, ry, ins.size, kEaMemAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 12 : 8) + ea_extra_cycles(ins.dst, ins.size));
            }
            return finish(true);
        }

        // ====================================================================
        // Group A / F: Line-A / Line-F traps
        // ====================================================================
        case 0xA:
            ins.kind = M68kOpKind::LineA;
            ins.ends_block = true;
            ins.cycles = 34;
            return finish(true);

        case 0xF:
            ins.kind = M68kOpKind::LineF;
            ins.ends_block = true;
            ins.cycles = 34;
            return finish(true);

        // ====================================================================
        // Group B: CMP, CMPA, CMPM, EOR
        // ====================================================================
        case 0xB: {
            const uint8_t opmode = static_cast<uint8_t>((op >> 6) & 7u);
            if (opmode == 3u || opmode == 7u) {
                ins.kind = M68kOpKind::CmpA;
                ins.size = (opmode == 7u) ? 4u : 2u;
                if (!decode_ea(st, mode, ry, ins.size, kEaAll, ins.src)) return finish(false);
                ins.dst.mode = EaMode::An;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>(6 + ea_extra_cycles(ins.src, ins.size));
                return finish(true);
            }
            if (opmode < 3u) {
                ins.kind = M68kOpKind::Cmp;
                ins.size = decode_size2(opmode);
                const uint16_t allow = (ins.size == 1u) ? kEaData : kEaAll;
                if (!decode_ea(st, mode, ry, ins.size, allow, ins.src)) return finish(false);
                ins.dst.mode = EaMode::Dn;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 4) + ea_extra_cycles(ins.src, ins.size));
                return finish(true);
            }
            if (mode == 1u) {
                ins.kind = M68kOpKind::CmpM;
                ins.size = decode_size2(opmode & 3u);
                ins.cycles = (ins.size == 4u) ? 20 : 12;
                return finish(true);
            }
            ins.kind = M68kOpKind::Eor;
            ins.size = decode_size2(opmode & 3u);
            ins.src.mode = EaMode::Dn;
            ins.src.reg = rx;
            if (!decode_ea(st, mode, ry, ins.size, kEaDataAlt, ins.dst)) return finish(false);
            ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 8 : 4) + ea_extra_cycles(ins.dst, ins.size));
            return finish(true);
        }

        // ====================================================================
        // Group C: AND, MULU, MULS, ABCD, EXG
        // ====================================================================
        case 0xC: {
            const uint8_t opmode = static_cast<uint8_t>((op >> 6) & 7u);
            if (opmode == 3u) {
                ins.kind = M68kOpKind::MulU;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(70 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if (opmode == 7u) {
                ins.kind = M68kOpKind::MulS;
                ins.size = 2;
                if (!decode_ea(st, mode, ry, 2, kEaData, ins.src)) return finish(false);
                ins.cycles = static_cast<uint8_t>(70 + ea_extra_cycles(ins.src, 2));
                return finish(true);
            }
            if (opmode == 4u && (mode == 0u || mode == 1u)) {
                ins.kind = M68kOpKind::Abcd;
                ins.size = 1;
                ins.bcd_mem = (mode == 1u);
                ins.cycles = ins.bcd_mem ? 18 : 6;
                return finish(true);
            }
            if ((op & 0x01F8u) == 0x0140u) { ins.kind = M68kOpKind::Exg; ins.exg_mode = 0; ins.cycles = 6; return finish(true); }
            if ((op & 0x01F8u) == 0x0148u) { ins.kind = M68kOpKind::Exg; ins.exg_mode = 1; ins.cycles = 6; return finish(true); }
            if ((op & 0x01F8u) == 0x0188u) { ins.kind = M68kOpKind::Exg; ins.exg_mode = 2; ins.cycles = 6; return finish(true); }

            ins.kind = M68kOpKind::And;
            ins.size = decode_size2(opmode & 3u);
            if (ins.size == 0u) return finish(false);
            if (opmode < 3u) {
                if (!decode_ea(st, mode, ry, ins.size, kEaData, ins.src)) return finish(false);
                ins.dst.mode = EaMode::Dn;
                ins.dst.reg = rx;
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 6 : 4) + ea_extra_cycles(ins.src, ins.size));
            } else {
                ins.src.mode = EaMode::Dn;
                ins.src.reg = rx;
                if (!decode_ea(st, mode, ry, ins.size, kEaMemAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 12 : 8) + ea_extra_cycles(ins.dst, ins.size));
            }
            return finish(true);
        }

        // ====================================================================
        // Group E: Shifts & Rotates (ASL/ASR/LSL/LSR/ROXL/ROXR/ROL/ROR)
        // ====================================================================
        case 0xE: {
            const bool left = (op & 0x0100u) != 0u;
            if ((op & 0x00C0u) == 0x00C0u) {
                // Memory word shift by 1: 1110 0tt d 11 mmm rrr
                if (op & 0x0800u) return finish(false);
                const uint8_t stype = static_cast<uint8_t>((op >> 9) & 3u);
                ins.kind = decode_shift_kind(stype, left);
                ins.size = 2;
                ins.shift_mem = true;
                ins.shift_count = 1;
                if (!decode_ea(st, mode, ry, 2, kEaMemAlt, ins.dst)) return finish(false);
                ins.cycles = static_cast<uint8_t>(8 + ea_extra_cycles(ins.dst, 2));
                return finish(true);
            }
            // Register shift: 1110 ccc d ss i tt rrr
            ins.size = decode_size2(static_cast<uint8_t>((op >> 6) & 3u));
            if (ins.size == 0u) return finish(false);
            const uint8_t stype = static_cast<uint8_t>((op >> 3) & 3u);
            ins.kind = decode_shift_kind(stype, left);
            ins.shift_by_reg = (op & 0x0020u) != 0u;
            ins.shift_count = ins.shift_by_reg ? rx : ((rx == 0u) ? 8u : rx);
            ins.cycles = static_cast<uint8_t>((ins.size == 4u ? 8 : 6) + (ins.shift_by_reg ? 6 : 2 * ins.shift_count));
            return finish(true);
        }
    }

    return finish(false);
}

const char* op_kind_name(M68kOpKind k) {
    switch (k) {
        case M68kOpKind::Move:       return "MOVE";
        case M68kOpKind::MoveA:      return "MOVEA";
        case M68kOpKind::MoveQ:      return "MOVEQ";
        case M68kOpKind::MoveM:      return "MOVEM";
        case M68kOpKind::MoveP:      return "MOVEP";
        case M68kOpKind::MoveFromSr: return "MOVE_FROM_SR";
        case M68kOpKind::MoveToCcr:  return "MOVE_TO_CCR";
        case M68kOpKind::MoveToSr:   return "MOVE_TO_SR";
        case M68kOpKind::MoveUsp:    return "MOVE_USP";
        case M68kOpKind::Lea:        return "LEA";
        case M68kOpKind::Pea:        return "PEA";
        case M68kOpKind::Exg:        return "EXG";
        case M68kOpKind::Swap:       return "SWAP";
        case M68kOpKind::Link:       return "LINK";
        case M68kOpKind::Unlk:       return "UNLK";
        case M68kOpKind::Add:        return "ADD";
        case M68kOpKind::AddA:       return "ADDA";
        case M68kOpKind::AddI:       return "ADDI";
        case M68kOpKind::AddQ:       return "ADDQ";
        case M68kOpKind::AddX:       return "ADDX";
        case M68kOpKind::Sub:        return "SUB";
        case M68kOpKind::SubA:       return "SUBA";
        case M68kOpKind::SubI:       return "SUBI";
        case M68kOpKind::SubQ:       return "SUBQ";
        case M68kOpKind::SubX:       return "SUBX";
        case M68kOpKind::Cmp:        return "CMP";
        case M68kOpKind::CmpA:       return "CMPA";
        case M68kOpKind::CmpI:       return "CMPI";
        case M68kOpKind::CmpM:       return "CMPM";
        case M68kOpKind::Neg:        return "NEG";
        case M68kOpKind::NegX:       return "NEGX";
        case M68kOpKind::Clr:        return "CLR";
        case M68kOpKind::Ext:        return "EXT";
        case M68kOpKind::Tst:        return "TST";
        case M68kOpKind::MulU:       return "MULU";
        case M68kOpKind::MulS:       return "MULS";
        case M68kOpKind::DivU:       return "DIVU";
        case M68kOpKind::DivS:       return "DIVS";
        case M68kOpKind::Chk:        return "CHK";
        case M68kOpKind::Abcd:       return "ABCD";
        case M68kOpKind::Sbcd:       return "SBCD";
        case M68kOpKind::Nbcd:       return "NBCD";
        case M68kOpKind::And:        return "AND";
        case M68kOpKind::AndI:       return "ANDI";
        case M68kOpKind::AndICcr:    return "ANDI_CCR";
        case M68kOpKind::AndISr:     return "ANDI_SR";
        case M68kOpKind::Or:         return "OR";
        case M68kOpKind::OrI:        return "ORI";
        case M68kOpKind::OrICcr:     return "ORI_CCR";
        case M68kOpKind::OrISr:      return "ORI_SR";
        case M68kOpKind::Eor:        return "EOR";
        case M68kOpKind::EorI:       return "EORI";
        case M68kOpKind::EorICcr:    return "EORI_CCR";
        case M68kOpKind::EorISr:     return "EORI_SR";
        case M68kOpKind::Not:        return "NOT";
        case M68kOpKind::Asl:        return "ASL";
        case M68kOpKind::Asr:        return "ASR";
        case M68kOpKind::Lsl:        return "LSL";
        case M68kOpKind::Lsr:        return "LSR";
        case M68kOpKind::Rol:        return "ROL";
        case M68kOpKind::Ror:        return "ROR";
        case M68kOpKind::Roxl:       return "ROXL";
        case M68kOpKind::Roxr:       return "ROXR";
        case M68kOpKind::Btst:       return "BTST";
        case M68kOpKind::Bchg:       return "BCHG";
        case M68kOpKind::Bclr:       return "BCLR";
        case M68kOpKind::Bset:       return "BSET";
        case M68kOpKind::Scc:        return "Scc";
        case M68kOpKind::DBcc:       return "DBcc";
        case M68kOpKind::Bra:        return "BRA";
        case M68kOpKind::Bsr:        return "BSR";
        case M68kOpKind::Bcc:        return "Bcc";
        case M68kOpKind::Jmp:        return "JMP";
        case M68kOpKind::Jsr:        return "JSR";
        case M68kOpKind::Rts:        return "RTS";
        case M68kOpKind::Rtr:        return "RTR";
        case M68kOpKind::Rte:        return "RTE";
        case M68kOpKind::Nop:        return "NOP";
        case M68kOpKind::Reset:      return "RESET";
        case M68kOpKind::Stop:       return "STOP";
        case M68kOpKind::Trap:       return "TRAP";
        case M68kOpKind::TrapV:      return "TRAPV";
        case M68kOpKind::Illegal:    return "ILLEGAL";
        case M68kOpKind::Tas:        return "TAS";
        case M68kOpKind::LineA:      return "LINEA";
        case M68kOpKind::LineF:      return "LINEF";
        default:                     return "INVALID";
    }
}

} // namespace ddp2::recomp
