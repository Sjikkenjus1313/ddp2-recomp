#include "ddp2/recomp/m68k_recompiler.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace ddp2::recomp {

namespace {

// ============================================================================
// Segmented Big-Endian ROM Reader
// ============================================================================

class SegmentSpace {
public:
    explicit SegmentSpace(const std::vector<RomSegment>& segs) : segs_(segs) {}

    bool contains(uint32_t addr, uint32_t len = 2u) const {
        const uint32_t a = addr & 0xFFFFFFu;
        if ((a & 1u) != 0u) return false;
        for (const auto& s : segs_) {
            if (a >= s.base_addr && static_cast<uint64_t>(a - s.base_addr) + len <= s.size) {
                return true;
            }
        }
        return false;
    }

    bool read16(uint32_t addr, uint16_t& out) const {
        const uint32_t a = addr & 0xFFFFFFu;
        for (const auto& s : segs_) {
            if (a >= s.base_addr && static_cast<uint64_t>(a - s.base_addr) + 2u <= s.size) {
                const size_t off = static_cast<size_t>(a - s.base_addr);
                out = static_cast<uint16_t>((static_cast<uint16_t>(s.data[off]) << 8) | s.data[off + 1]);
                return true;
            }
        }
        return false;
    }

    bool read32(uint32_t addr, uint32_t& out) const {
        uint16_t hi = 0, lo = 0;
        if (!read16(addr, hi) || !read16(addr + 2u, lo)) return false;
        out = (static_cast<uint32_t>(hi) << 16) | lo;
        return true;
    }

    const std::vector<RomSegment>& segments() const { return segs_; }

private:
    const std::vector<RomSegment>& segs_;
};

// Heuristic sanity check for pointer-table target validation:
// checks that `pc` starts a clean sequence of >= 3 valid, plausible MC68000 instructions.
bool looks_like_valid_code(uint32_t pc, const SegmentSpace& space, const WordReader& reader) {
    if (!space.contains(pc, 2u)) return false;
    uint32_t cur = pc;
    for (int i = 0; i < 4; ++i) {
        const M68kInstr ins = decode_m68k(cur, reader);
        if (!ins.valid) return false;
        // Reject Line-A/Line-F/Illegal/Reset/Stop as accidental zero/FFFF data
        if (ins.kind == M68kOpKind::LineA || ins.kind == M68kOpKind::LineF ||
            ins.kind == M68kOpKind::Illegal || ins.kind == M68kOpKind::Reset ||
            ins.kind == M68kOpKind::Stop) {
            return false;
        }
        if (ins.op == 0x0000u || ins.op == 0xFFFFu) return false;
        if (ins.ends_block) {
            // Valid immediate RTS/BRA/JMP/RTE stub is fine
            return (ins.kind == M68kOpKind::Rts || ins.kind == M68kOpKind::Rte ||
                    ins.kind == M68kOpKind::Bra || ins.kind == M68kOpKind::Jmp);
        }
        cur = (cur + ins.byte_len) & 0xFFFFFFu;
    }
    return true;
}

std::string hex6(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%06X", v & 0xFFFFFFu);
    return std::string(buf);
}

std::string hex8(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08Xu", v);
    return std::string(buf);
}

std::string hex4(uint16_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%04Xu", v);
    return std::string(buf);
}

// ============================================================================
// Basic Block & Function IR
// ============================================================================

struct BasicBlock {
    uint32_t start_pc = 0;
    uint32_t end_pc = 0; // Exclusive
    std::vector<M68kInstr> instrs;
    std::vector<uint32_t> local_succs; // Intra-function / direct branch successors
};

struct RecompFunction {
    uint32_t entry_pc = 0;
    std::vector<uint32_t> block_pcs; // Sorted ascending
};

// ============================================================================
// C++20 Code Emitter Helpers
// ============================================================================

const char* size_ctype(uint8_t size) {
    if (size == 1u) return "uint8_t";
    if (size == 2u) return "uint16_t";
    return "uint32_t";
}

const char* bus_read_fn(uint8_t size) {
    if (size == 1u) return "bus.read8";
    if (size == 2u) return "bus.read16";
    return "bus.read32";
}

const char* bus_write_fn(uint8_t size) {
    if (size == 1u) return "bus.write8";
    if (size == 2u) return "bus.write16";
    return "bus.write32";
}

const char* set_d_fn(uint8_t size) {
    if (size == 1u) return "set_d8";
    if (size == 2u) return "set_d16";
    return "set_d32";
}

const char* mask_d_expr(uint8_t reg, uint8_t size) {
    static char bufs[4][48];
    static int slot = 0;
    char* b = bufs[(slot++) & 3];
    if (size == 1u)      std::snprintf(b, 48, "lo8(s.d[%u])", reg);
    else if (size == 2u) std::snprintf(b, 48, "lo16(s.d[%u])", reg);
    else                 std::snprintf(b, 48, "s.d[%u]", reg);
    return b;
}

std::string emit_ea_addr_expr(const M68kEa& ea, uint8_t size) {
    char buf[160];
    switch (ea.mode) {
        case EaMode::AnInd:
            std::snprintf(buf, sizeof(buf), "s.a[%u]", ea.reg);
            return buf;
        case EaMode::AnPost:
            std::snprintf(buf, sizeof(buf), "ea_postinc(s, %u, %uu)", ea.reg, size);
            return buf;
        case EaMode::AnPre:
            std::snprintf(buf, sizeof(buf), "ea_predec(s, %u, %uu)", ea.reg, size);
            return buf;
        case EaMode::AnDisp:
            std::snprintf(buf, sizeof(buf), "(s.a[%u] + static_cast<uint32_t>(%d))", ea.reg, ea.disp);
            return buf;
        case EaMode::AnIdx:
            std::snprintf(buf, sizeof(buf), "ea_index(s, s.a[%u], %d, %u, %s, %s)",
                          ea.reg, ea.disp, ea.idx_reg,
                          ea.idx_is_addr ? "true" : "false",
                          ea.idx_is_long ? "true" : "false");
            return buf;
        case EaMode::AbsW:
            std::snprintf(buf, sizeof(buf), "static_cast<uint32_t>(%d)", ea.disp);
            return buf;
        case EaMode::AbsL:
            std::snprintf(buf, sizeof(buf), "0x%08Xu", ea.imm);
            return buf;
        case EaMode::PcDisp:
            std::snprintf(buf, sizeof(buf), "0x%08Xu",
                          static_cast<uint32_t>(static_cast<int32_t>(ea.ext_pc) + ea.disp) & 0xFFFFFFu);
            return buf;
        case EaMode::PcIdx:
            std::snprintf(buf, sizeof(buf), "ea_index(s, 0x%06Xu, %d, %u, %s, %s)",
                          ea.ext_pc, ea.disp, ea.idx_reg,
                          ea.idx_is_addr ? "true" : "false",
                          ea.idx_is_long ? "true" : "false");
            return buf;
        default:
            return "0u";
    }
}

std::string emit_ea_read_expr(const M68kEa& ea, uint8_t size) {
    char buf[192];
    switch (ea.mode) {
        case EaMode::Dn:
            return mask_d_expr(ea.reg, size);
        case EaMode::An:
            if (size == 2u) { std::snprintf(buf, sizeof(buf), "lo16(s.a[%u])", ea.reg); return buf; }
            std::snprintf(buf, sizeof(buf), "s.a[%u]", ea.reg);
            return buf;
        case EaMode::Imm:
            if (size == 1u)      std::snprintf(buf, sizeof(buf), "static_cast<uint8_t>(0x%02Xu)", ea.imm & 0xFFu);
            else if (size == 2u) std::snprintf(buf, sizeof(buf), "static_cast<uint16_t>(0x%04Xu)", ea.imm & 0xFFFFu);
            else                 std::snprintf(buf, sizeof(buf), "0x%08Xu", ea.imm);
            return buf;
        default: {
            const std::string addr = emit_ea_addr_expr(ea, size);
            std::snprintf(buf, sizeof(buf), "%s(%s)", bus_read_fn(size), addr.c_str());
            return buf;
        }
    }
}

// Emits a write of `val_expr` to `ea` (computes address once for memory EAs).
void emit_ea_write(std::ostream& out, const M68kEa& ea, uint8_t size, const std::string& val_expr) {
    if (ea.mode == EaMode::Dn) {
        out << "        " << set_d_fn(size) << "(s.d[" << int(ea.reg) << "], " << val_expr << ");\n";
    } else if (ea.mode == EaMode::An) {
        if (size == 2u) {
            out << "        s.a[" << int(ea.reg) << "] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(" << val_expr << ")));\n";
        } else {
            out << "        s.a[" << int(ea.reg) << "] = " << val_expr << ";\n";
        }
    } else {
        out << "        " << bus_write_fn(size) << "(" << emit_ea_addr_expr(ea, size) << ", " << val_expr << ");\n";
    }
}

// Emits read-modify-write on `ea`: binds `v` (of type size_ctype(size)), applies `body(v)` which
// must compute `r`, and writes `r` back to the SAME address without double-evaluating `(An)+`/`-(An)`.
void emit_ea_rmw(std::ostream& out, const M68kEa& ea, uint8_t size, const std::string& compute_r_from_v) {
    const char* ct = size_ctype(size);
    out << "        {\n";
    if (ea.mode == EaMode::Dn) {
        out << "            const " << ct << " v = " << mask_d_expr(ea.reg, size) << ";\n";
        out << "            const " << ct << " r = " << compute_r_from_v << ";\n";
        out << "            " << set_d_fn(size) << "(s.d[" << int(ea.reg) << "], r);\n";
    } else if (ea.mode == EaMode::An) {
        out << "            const uint32_t v = s.a[" << int(ea.reg) << "];\n";
        out << "            const uint32_t r = " << compute_r_from_v << ";\n";
        out << "            s.a[" << int(ea.reg) << "] = r;\n";
    } else {
        out << "            const uint32_t ea = " << emit_ea_addr_expr(ea, size) << ";\n";
        out << "            const " << ct << " v = " << bus_read_fn(size) << "(ea);\n";
        out << "            const " << ct << " r = " << compute_r_from_v << ";\n";
        out << "            " << bus_write_fn(size) << "(ea, r);\n";
    }
    out << "        }\n";
}

void emit_branch_transfer(std::ostream& out,
                          uint32_t current_pc,
                          uint32_t target_pc,
                          const std::unordered_set<uint32_t>& fn_blocks,
                          const char* indent) {
    if (fn_blocks.count(target_pc)) {
        // Yield on loop back-edges when cycle slice is exhausted so IRQ4/IRQ6 & ARM7/Z80 stay interleaved
        if (target_pc <= current_pc) {
            out << indent << "if (s.cycles_left <= 0) { s.pc = 0x" << hex6(target_pc) << "u; return; }\n";
        }
        out << indent << "goto L_" << hex6(target_pc) << ";\n";
    } else {
        out << indent << "s.pc = 0x" << hex6(target_pc) << "u; return;\n";
    }
}

void emit_privilege_check(std::ostream& out, uint32_t pc) {
    out << "        if ((s.sr & kFlagS) == 0u) { raise_exception(s, bus, 8u, 0x" << hex6(pc) << "u, 34); return; }\n";
}

void emit_instruction(std::ostream& out,
                      const M68kInstr& ins,
                      const std::unordered_set<uint32_t>& fn_blocks,
                      bool emit_comments) {
    const uint32_t next_pc = (ins.pc + ins.byte_len) & 0xFFFFFFu;

    if (emit_comments) {
        out << "        /* 0x" << hex6(ins.pc) << ": " << op_kind_name(ins.kind)
            << " (op=" << hex4(ins.op) << ") */\n";
    }
    out << "        s.cycles_left -= " << int(ins.cycles) << "; s.native_insns++;\n";

    auto size_suffix = [&]() -> const char* {
        if (ins.size == 1u) return "8";
        if (ins.size == 2u) return "16";
        return "32";
    };
    auto size_bits = [&]() -> int {
        return static_cast<int>(ins.size) * 8;
    };

    switch (ins.kind) {
        case M68kOpKind::Move: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const " << ct << " v = " << emit_ea_read_expr(ins.src, ins.size) << ";\n";
            emit_ea_write(out, ins.dst, ins.size, "v");
            out << "            flags_nz00_" << size_suffix() << "(s, v);\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::MoveA: {
            if (ins.size == 2u) {
                out << "        s.a[" << int(ins.dst.reg) << "] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>("
                    << emit_ea_read_expr(ins.src, 2u) << ")));\n";
            } else {
                out << "        s.a[" << int(ins.dst.reg) << "] = " << emit_ea_read_expr(ins.src, 4u) << ";\n";
            }
            break;
        }
        case M68kOpKind::MoveQ: {
            out << "        s.d[" << int(ins.reg_dst) << "] = " << hex8(ins.src.imm) << ";\n";
            out << "        flags_nz00_32(s, " << hex8(ins.src.imm) << ");\n";
            break;
        }
        case M68kOpKind::MoveFromSr: {
            emit_ea_write(out, ins.dst, 2u, "s.sr");
            break;
        }
        case M68kOpKind::MoveToCcr: {
            out << "        set_ccr(s, static_cast<uint8_t>(" << emit_ea_read_expr(ins.src, 2u) << " & 0xFFu));\n";
            break;
        }
        case M68kOpKind::MoveToSr: {
            emit_privilege_check(out, ins.pc);
            out << "        set_sr(s, " << emit_ea_read_expr(ins.src, 2u) << ");\n";
            // Return immediately so pending interrupts (e.g. IRQ4/IRQ6) fire right away if IPM lowered!
            out << "        s.pc = 0x" << hex6(next_pc) << "u; return;\n";
            break;
        }
        case M68kOpKind::MoveUsp: {
            emit_privilege_check(out, ins.pc);
            if (ins.usp_to_an) {
                out << "        s.a[" << int(ins.reg_src) << "] = s.usp;\n";
            } else {
                out << "        s.usp = s.a[" << int(ins.reg_src) << "];\n";
            }
            break;
        }
        case M68kOpKind::MoveM: {
            const uint16_t mask = ins.movem_mask;
            out << "        {\n";
            if (!ins.movem_to_reg) {
                // Register -> Memory
                if (ins.src.mode == EaMode::AnPre) {
                    out << "            uint32_t ea = s.a[" << int(ins.src.reg) << "];\n";
                    for (int bit = 0; bit < 16; ++bit) {
                        if ((mask & (1u << bit)) == 0u) continue;
                        const int r = 15 - bit;
                        out << "            ea -= " << int(ins.size) << "u;\n";
                        if (r >= 8) {
                            const int areg = r - 8;
                            if (ins.size == 2u) out << "            bus.write16(ea, lo16(s.a[" << areg << "]));\n";
                            else                out << "            bus.write32(ea, s.a[" << areg << "]);\n";
                        } else {
                            if (ins.size == 2u) out << "            bus.write16(ea, lo16(s.d[" << r << "]));\n";
                            else                out << "            bus.write32(ea, s.d[" << r << "]);\n";
                        }
                        out << "            s.cycles_left -= " << (ins.size == 4u ? 8 : 4) << ";\n";
                    }
                    out << "            s.a[" << int(ins.src.reg) << "] = ea;\n";
                } else {
                    out << "            uint32_t ea = " << emit_ea_addr_expr(ins.src, ins.size) << ";\n";
                    for (int bit = 0; bit < 16; ++bit) {
                        if ((mask & (1u << bit)) == 0u) continue;
                        if (bit >= 8) {
                            const int areg = bit - 8;
                            if (ins.size == 2u) out << "            bus.write16(ea, lo16(s.a[" << areg << "]));\n";
                            else                out << "            bus.write32(ea, s.a[" << areg << "]);\n";
                        } else {
                            if (ins.size == 2u) out << "            bus.write16(ea, lo16(s.d[" << bit << "]));\n";
                            else                out << "            bus.write32(ea, s.d[" << bit << "]);\n";
                        }
                        out << "            ea += " << int(ins.size) << "u; s.cycles_left -= " << (ins.size == 4u ? 8 : 4) << ";\n";
                    }
                }
            } else {
                // Memory -> Register (word loads are sign-extended to 32 bits!)
                if (ins.src.mode == EaMode::AnPost) {
                    out << "            uint32_t ea = s.a[" << int(ins.src.reg) << "];\n";
                } else {
                    out << "            uint32_t ea = " << emit_ea_addr_expr(ins.src, ins.size) << ";\n";
                }
                for (int bit = 0; bit < 16; ++bit) {
                    if ((mask & (1u << bit)) == 0u) continue;
                    std::string read_expr = (ins.size == 2u)
                        ? "static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(bus.read16(ea))))"
                        : "bus.read32(ea)";
                    if (bit >= 8) {
                        out << "            s.a[" << (bit - 8) << "] = " << read_expr << ";\n";
                    } else {
                        out << "            s.d[" << bit << "] = " << read_expr << ";\n";
                    }
                    out << "            ea += " << int(ins.size) << "u; s.cycles_left -= " << (ins.size == 4u ? 8 : 4) << ";\n";
                }
                if (ins.src.mode == EaMode::AnPost) {
                    // Only write back incremented An if An itself was NOT loaded from memory
                    if ((mask & (1u << (8 + ins.src.reg))) == 0u) {
                        out << "            s.a[" << int(ins.src.reg) << "] = ea;\n";
                    }
                }
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::MoveP: {
            out << "        {\n";
            out << "            const uint32_t ea = " << emit_ea_addr_expr(ins.src, ins.size) << ";\n";
            if (ins.movem_to_reg) {
                if (ins.size == 2u) out << "            set_d16(s.d[" << int(ins.reg_dst) << "], movep_read16(bus, ea));\n";
                else                out << "            s.d[" << int(ins.reg_dst) << "] = movep_read32(bus, ea);\n";
            } else {
                if (ins.size == 2u) out << "            movep_write16(bus, ea, lo16(s.d[" << int(ins.reg_dst) << "]));\n";
                else                out << "            movep_write32(bus, ea, s.d[" << int(ins.reg_dst) << "]);\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Lea: {
            out << "        s.a[" << int(ins.reg_dst) << "] = " << emit_ea_addr_expr(ins.src, 4u) << ";\n";
            break;
        }
        case M68kOpKind::Pea: {
            out << "        push32(s, bus, " << emit_ea_addr_expr(ins.src, 4u) << ");\n";
            break;
        }
        case M68kOpKind::Exg: {
            out << "        {\n";
            if (ins.exg_mode == 0u) {
                out << "            const uint32_t t = s.d[" << int(ins.reg_dst) << "]; s.d[" << int(ins.reg_dst)
                    << "] = s.d[" << int(ins.reg_src) << "]; s.d[" << int(ins.reg_src) << "] = t;\n";
            } else if (ins.exg_mode == 1u) {
                out << "            const uint32_t t = s.a[" << int(ins.reg_dst) << "]; s.a[" << int(ins.reg_dst)
                    << "] = s.a[" << int(ins.reg_src) << "]; s.a[" << int(ins.reg_src) << "] = t;\n";
            } else {
                out << "            const uint32_t t = s.d[" << int(ins.reg_dst) << "]; s.d[" << int(ins.reg_dst)
                    << "] = s.a[" << int(ins.reg_src) << "]; s.a[" << int(ins.reg_src) << "] = t;\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Swap: {
            out << "        {\n";
            out << "            const uint32_t v = s.d[" << int(ins.reg_src) << "];\n";
            out << "            const uint32_t r = (v >> 16) | (v << 16);\n";
            out << "            s.d[" << int(ins.reg_src) << "] = r;\n";
            out << "            flags_nz00_32(s, r);\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::Link: {
            out << "        push32(s, bus, s.a[" << int(ins.reg_src) << "]);\n";
            out << "        s.a[" << int(ins.reg_src) << "] = s.a[7];\n";
            out << "        s.a[7] = static_cast<uint32_t>(static_cast<int32_t>(s.a[7]) + " << ins.src.disp << ");\n";
            break;
        }
        case M68kOpKind::Unlk: {
            out << "        s.a[7] = s.a[" << int(ins.reg_src) << "];\n";
            out << "        s.a[" << int(ins.reg_src) << "] = pop32(s, bus);\n";
            break;
        }
        case M68kOpKind::Add:
        case M68kOpKind::AddI: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const " << ct << " src = " << emit_ea_read_expr(ins.src, ins.size) << ";\n";
            emit_ea_rmw(out, ins.dst, ins.size, std::string("add") + size_suffix() + "(s, v, src)");
            out << "        }\n";
            break;
        }
        case M68kOpKind::AddA: {
            if (ins.size == 2u) {
                out << "        s.a[" << int(ins.dst.reg) << "] += static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>("
                    << emit_ea_read_expr(ins.src, 2u) << ")));\n";
            } else {
                out << "        s.a[" << int(ins.dst.reg) << "] += " << emit_ea_read_expr(ins.src, 4u) << ";\n";
            }
            break;
        }
        case M68kOpKind::AddQ: {
            if (ins.dst.mode == EaMode::An) {
                // ADDQ to An always operates on full 32-bit An and does NOT affect flags
                out << "        s.a[" << int(ins.dst.reg) << "] += " << ins.src.imm << "u;\n";
            } else {
                char expr[64];
                std::snprintf(expr, sizeof(expr), "add%s(s, v, static_cast<%s>(%uu))",
                              size_suffix(), size_ctype(ins.size), ins.src.imm);
                emit_ea_rmw(out, ins.dst, ins.size, expr);
            }
            break;
        }
        case M68kOpKind::AddX: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            if (!ins.bcd_mem) {
                out << "            const " << ct << " src = " << mask_d_expr(ins.reg_src, ins.size) << ";\n";
                out << "            const " << ct << " dst = " << mask_d_expr(ins.reg_dst, ins.size) << ";\n";
                out << "            " << set_d_fn(ins.size) << "(s.d[" << int(ins.reg_dst) << "], addx"
                    << size_suffix() << "(s, dst, src));\n";
            } else {
                out << "            const uint32_t ea_s = ea_predec(s, " << int(ins.reg_src) << ", " << int(ins.size) << "u);\n";
                out << "            const " << ct << " src = " << bus_read_fn(ins.size) << "(ea_s);\n";
                out << "            const uint32_t ea_d = ea_predec(s, " << int(ins.reg_dst) << ", " << int(ins.size) << "u);\n";
                out << "            const " << ct << " dst = " << bus_read_fn(ins.size) << "(ea_d);\n";
                out << "            " << bus_write_fn(ins.size) << "(ea_d, addx" << size_suffix() << "(s, dst, src));\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Sub:
        case M68kOpKind::SubI: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const " << ct << " src = " << emit_ea_read_expr(ins.src, ins.size) << ";\n";
            emit_ea_rmw(out, ins.dst, ins.size, std::string("sub") + size_suffix() + "(s, v, src)");
            out << "        }\n";
            break;
        }
        case M68kOpKind::SubA: {
            if (ins.size == 2u) {
                out << "        s.a[" << int(ins.dst.reg) << "] -= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>("
                    << emit_ea_read_expr(ins.src, 2u) << ")));\n";
            } else {
                out << "        s.a[" << int(ins.dst.reg) << "] -= " << emit_ea_read_expr(ins.src, 4u) << ";\n";
            }
            break;
        }
        case M68kOpKind::SubQ: {
            if (ins.dst.mode == EaMode::An) {
                out << "        s.a[" << int(ins.dst.reg) << "] -= " << ins.src.imm << "u;\n";
            } else {
                char expr[64];
                std::snprintf(expr, sizeof(expr), "sub%s(s, v, static_cast<%s>(%uu))",
                              size_suffix(), size_ctype(ins.size), ins.src.imm);
                emit_ea_rmw(out, ins.dst, ins.size, expr);
            }
            break;
        }
        case M68kOpKind::SubX: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            if (!ins.bcd_mem) {
                out << "            const " << ct << " src = " << mask_d_expr(ins.reg_src, ins.size) << ";\n";
                out << "            const " << ct << " dst = " << mask_d_expr(ins.reg_dst, ins.size) << ";\n";
                out << "            " << set_d_fn(ins.size) << "(s.d[" << int(ins.reg_dst) << "], subx"
                    << size_suffix() << "(s, dst, src));\n";
            } else {
                out << "            const uint32_t ea_s = ea_predec(s, " << int(ins.reg_src) << ", " << int(ins.size) << "u);\n";
                out << "            const " << ct << " src = " << bus_read_fn(ins.size) << "(ea_s);\n";
                out << "            const uint32_t ea_d = ea_predec(s, " << int(ins.reg_dst) << ", " << int(ins.size) << "u);\n";
                out << "            const " << ct << " dst = " << bus_read_fn(ins.size) << "(ea_d);\n";
                out << "            " << bus_write_fn(ins.size) << "(ea_d, subx" << size_suffix() << "(s, dst, src));\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Cmp:
        case M68kOpKind::CmpI: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const " << ct << " src = " << emit_ea_read_expr(ins.src, ins.size) << ";\n";
            out << "            const " << ct << " dst = " << emit_ea_read_expr(ins.dst, ins.size) << ";\n";
            out << "            cmp" << size_suffix() << "(s, dst, src);\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::CmpA: {
            out << "        {\n";
            if (ins.size == 2u) {
                out << "            const uint32_t src = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>("
                    << emit_ea_read_expr(ins.src, 2u) << ")));\n";
            } else {
                out << "            const uint32_t src = " << emit_ea_read_expr(ins.src, 4u) << ";\n";
            }
            out << "            cmp32(s, s.a[" << int(ins.dst.reg) << "], src);\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::CmpM: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const uint32_t ea_s = ea_postinc(s, " << int(ins.reg_src) << ", " << int(ins.size) << "u);\n";
            out << "            const " << ct << " src = " << bus_read_fn(ins.size) << "(ea_s);\n";
            out << "            const uint32_t ea_d = ea_postinc(s, " << int(ins.reg_dst) << ", " << int(ins.size) << "u);\n";
            out << "            const " << ct << " dst = " << bus_read_fn(ins.size) << "(ea_d);\n";
            out << "            cmp" << size_suffix() << "(s, dst, src);\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::Neg: {
            emit_ea_rmw(out, ins.dst, ins.size, std::string("sub") + size_suffix() + "(s, 0u, v)");
            break;
        }
        case M68kOpKind::NegX: {
            emit_ea_rmw(out, ins.dst, ins.size, std::string("subx") + size_suffix() + "(s, 0u, v)");
            break;
        }
        case M68kOpKind::Clr: {
            // Note: on 68000 CLR reads before writing (irrelevant for RAM, safe for memory-mapped regs if needed)
            emit_ea_write(out, ins.dst, ins.size, "0u");
            out << "        flags_nz00_8(s, 0u);\n";
            break;
        }
        case M68kOpKind::Not: {
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            if (ins.dst.mode == EaMode::Dn) {
                out << "            const " << ct << " r = static_cast<" << ct << ">(~" << mask_d_expr(ins.dst.reg, ins.size) << ");\n";
                out << "            " << set_d_fn(ins.size) << "(s.d[" << int(ins.dst.reg) << "], r);\n";
                out << "            flags_nz00_" << size_suffix() << "(s, r);\n";
            } else {
                out << "            const uint32_t ea = " << emit_ea_addr_expr(ins.dst, ins.size) << ";\n";
                out << "            const " << ct << " r = static_cast<" << ct << ">(~" << bus_read_fn(ins.size) << "(ea));\n";
                out << "            " << bus_write_fn(ins.size) << "(ea, r);\n";
                out << "            flags_nz00_" << size_suffix() << "(s, r);\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Ext: {
            if (ins.size == 2u) {
                out << "        {\n";
                out << "            const uint16_t r = static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(s.d[" << int(ins.reg_src) << "] & 0xFFu)));\n";
                out << "            set_d16(s.d[" << int(ins.reg_src) << "], r);\n";
                out << "            flags_nz00_16(s, r);\n";
                out << "        }\n";
            } else {
                out << "        {\n";
                out << "            const uint32_t r = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(s.d[" << int(ins.reg_src) << "] & 0xFFFFu)));\n";
                out << "            s.d[" << int(ins.reg_src) << "] = r;\n";
                out << "            flags_nz00_32(s, r);\n";
                out << "        }\n";
            }
            break;
        }
        case M68kOpKind::Tst: {
            out << "        flags_nz00_" << size_suffix() << "(s, " << emit_ea_read_expr(ins.dst, ins.size) << ");\n";
            break;
        }
        case M68kOpKind::Tas: {
            out << "        {\n";
            if (ins.dst.mode == EaMode::Dn) {
                out << "            const uint8_t v = lo8(s.d[" << int(ins.dst.reg) << "]);\n";
                out << "            flags_nz00_8(s, v);\n";
                out << "            set_d8(s.d[" << int(ins.dst.reg) << "], static_cast<uint8_t>(v | 0x80u));\n";
            } else {
                out << "            const uint32_t ea = " << emit_ea_addr_expr(ins.dst, 1u) << ";\n";
                out << "            const uint8_t v = bus.read8(ea);\n";
                out << "            flags_nz00_8(s, v);\n";
                out << "            bus.write8(ea, static_cast<uint8_t>(v | 0x80u));\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::MulU: {
            out << "        s.d[" << int(ins.reg_dst) << "] = mulu16(s, lo16(s.d[" << int(ins.reg_dst)
                << "]), " << emit_ea_read_expr(ins.src, 2u) << ");\n";
            break;
        }
        case M68kOpKind::MulS: {
            out << "        s.d[" << int(ins.reg_dst) << "] = muls16(s, lo16(s.d[" << int(ins.reg_dst)
                << "]), " << emit_ea_read_expr(ins.src, 2u) << ");\n";
            break;
        }
        case M68kOpKind::DivU: {
            out << "        if (!divu16(s, bus, s.d[" << int(ins.reg_dst) << "], "
                << emit_ea_read_expr(ins.src, 2u) << ", 0x" << hex6(next_pc) << "u)) return;\n";
            break;
        }
        case M68kOpKind::DivS: {
            out << "        if (!divs16(s, bus, s.d[" << int(ins.reg_dst) << "], "
                << emit_ea_read_expr(ins.src, 2u) << ", 0x" << hex6(next_pc) << "u)) return;\n";
            break;
        }
        case M68kOpKind::Chk: {
            out << "        if (!chk16(s, bus, s16(s.d[" << int(ins.reg_dst) << "]), s16("
                << emit_ea_read_expr(ins.src, 2u) << "), 0x" << hex6(next_pc) << "u)) return;\n";
            break;
        }
        case M68kOpKind::Abcd:
        case M68kOpKind::Sbcd: {
            const char* fn = (ins.kind == M68kOpKind::Abcd) ? "abcd8" : "sbcd8";
            out << "        {\n";
            if (!ins.bcd_mem) {
                out << "            set_d8(s.d[" << int(ins.reg_dst) << "], " << fn
                    << "(s, lo8(s.d[" << int(ins.reg_dst) << "]), lo8(s.d[" << int(ins.reg_src) << "])));\n";
            } else {
                out << "            const uint32_t ea_s = ea_predec(s, " << int(ins.reg_src) << ", 1u);\n";
                out << "            const uint8_t src = bus.read8(ea_s);\n";
                out << "            const uint32_t ea_d = ea_predec(s, " << int(ins.reg_dst) << ", 1u);\n";
                out << "            const uint8_t dst = bus.read8(ea_d);\n";
                out << "            bus.write8(ea_d, " << fn << "(s, dst, src));\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Nbcd: {
            emit_ea_rmw(out, ins.dst, 1u, "nbcd8(s, v)");
            break;
        }
        case M68kOpKind::And:
        case M68kOpKind::AndI:
        case M68kOpKind::Or:
        case M68kOpKind::OrI:
        case M68kOpKind::Eor:
        case M68kOpKind::EorI: {
            const char* op_ch = (ins.kind == M68kOpKind::And || ins.kind == M68kOpKind::AndI) ? "&" :
                                (ins.kind == M68kOpKind::Or  || ins.kind == M68kOpKind::OrI)  ? "|" : "^";
            const char* ct = size_ctype(ins.size);
            out << "        {\n";
            out << "            const " << ct << " src = " << emit_ea_read_expr(ins.src, ins.size) << ";\n";
            if (ins.dst.mode == EaMode::Dn) {
                out << "            const " << ct << " r = static_cast<" << ct << ">(" << mask_d_expr(ins.dst.reg, ins.size)
                    << " " << op_ch << " src);\n";
                out << "            " << set_d_fn(ins.size) << "(s.d[" << int(ins.dst.reg) << "], r);\n";
                out << "            flags_nz00_" << size_suffix() << "(s, r);\n";
            } else {
                out << "            const uint32_t ea = " << emit_ea_addr_expr(ins.dst, ins.size) << ";\n";
                out << "            const " << ct << " r = static_cast<" << ct << ">(" << bus_read_fn(ins.size)
                    << "(ea) " << op_ch << " src);\n";
                out << "            " << bus_write_fn(ins.size) << "(ea, r);\n";
                out << "            flags_nz00_" << size_suffix() << "(s, r);\n";
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::AndICcr:
            out << "        set_ccr(s, static_cast<uint8_t>((s.sr & 0x1Fu) & " << hex4(static_cast<uint16_t>(ins.src.imm & 0xFFu)) << "));\n";
            break;
        case M68kOpKind::OrICcr:
            out << "        set_ccr(s, static_cast<uint8_t>((s.sr & 0x1Fu) | " << hex4(static_cast<uint16_t>(ins.src.imm & 0xFFu)) << "));\n";
            break;
        case M68kOpKind::EorICcr:
            out << "        set_ccr(s, static_cast<uint8_t>((s.sr & 0x1Fu) ^ " << hex4(static_cast<uint16_t>(ins.src.imm & 0xFFu)) << "));\n";
            break;
        case M68kOpKind::AndISr:
            emit_privilege_check(out, ins.pc);
            out << "        set_sr(s, static_cast<uint16_t>(s.sr & " << hex4(static_cast<uint16_t>(ins.src.imm)) << "));\n";
            out << "        s.pc = 0x" << hex6(next_pc) << "u; return;\n";
            break;
        case M68kOpKind::OrISr:
            emit_privilege_check(out, ins.pc);
            out << "        set_sr(s, static_cast<uint16_t>(s.sr | " << hex4(static_cast<uint16_t>(ins.src.imm)) << "));\n";
            out << "        s.pc = 0x" << hex6(next_pc) << "u; return;\n";
            break;
        case M68kOpKind::EorISr:
            emit_privilege_check(out, ins.pc);
            out << "        set_sr(s, static_cast<uint16_t>(s.sr ^ " << hex4(static_cast<uint16_t>(ins.src.imm)) << "));\n";
            out << "        s.pc = 0x" << hex6(next_pc) << "u; return;\n";
            break;
        case M68kOpKind::Asl:
        case M68kOpKind::Asr:
        case M68kOpKind::Lsl:
        case M68kOpKind::Lsr:
        case M68kOpKind::Rol:
        case M68kOpKind::Ror:
        case M68kOpKind::Roxl:
        case M68kOpKind::Roxr: {
            const char* fn = nullptr;
            switch (ins.kind) {
                case M68kOpKind::Asl:  fn = "shift_asl";  break;
                case M68kOpKind::Asr:  fn = "shift_asr";  break;
                case M68kOpKind::Lsl:  fn = "shift_lsl";  break;
                case M68kOpKind::Lsr:  fn = "shift_lsr";  break;
                case M68kOpKind::Rol:  fn = "shift_rol";  break;
                case M68kOpKind::Ror:  fn = "shift_ror";  break;
                case M68kOpKind::Roxl: fn = "shift_roxl"; break;
                case M68kOpKind::Roxr: fn = "shift_roxr"; break;
                default: break;
            }
            if (ins.shift_mem) {
                char expr[64];
                std::snprintf(expr, sizeof(expr), "static_cast<uint16_t>(%s<16>(s, v, 1u))", fn);
                emit_ea_rmw(out, ins.dst, 2u, expr);
            } else {
                const int bits = size_bits();
                out << "        {\n";
                if (ins.shift_by_reg) {
                    out << "            const uint32_t cnt = s.d[" << int(ins.shift_count) << "] & 63u;\n";
                } else {
                    out << "            const uint32_t cnt = " << int(ins.shift_count) << "u;\n";
                }
                out << "            const uint32_t r = " << fn << "<" << bits << ">(s, "
                    << mask_d_expr(ins.reg_src, ins.size) << ", cnt);\n";
                out << "            " << set_d_fn(ins.size) << "(s.d[" << int(ins.reg_src)
                    << "], static_cast<" << size_ctype(ins.size) << ">(r));\n";
                out << "        }\n";
            }
            break;
        }
        case M68kOpKind::Btst:
        case M68kOpKind::Bchg:
        case M68kOpKind::Bclr:
        case M68kOpKind::Bset: {
            out << "        {\n";
            if (ins.src.mode == EaMode::Dn) {
                out << "            const uint32_t bit_raw = s.d[" << int(ins.src.reg) << "];\n";
            } else {
                out << "            const uint32_t bit_raw = " << ins.src.imm << "u;\n";
            }
            if (ins.dst.mode == EaMode::Dn) {
                out << "            const uint32_t mask = 1u << (bit_raw & 31u);\n";
                out << "            set_z_from_bit(s, (s.d[" << int(ins.dst.reg) << "] & mask) != 0u);\n";
                if (ins.kind == M68kOpKind::Bchg)      out << "            s.d[" << int(ins.dst.reg) << "] ^= mask;\n";
                else if (ins.kind == M68kOpKind::Bclr) out << "            s.d[" << int(ins.dst.reg) << "] &= ~mask;\n";
                else if (ins.kind == M68kOpKind::Bset) out << "            s.d[" << int(ins.dst.reg) << "] |= mask;\n";
            } else {
                out << "            const uint8_t mask = static_cast<uint8_t>(1u << (bit_raw & 7u));\n";
                if (ins.kind == M68kOpKind::Btst) {
                    out << "            const uint8_t v = " << emit_ea_read_expr(ins.dst, 1u) << ";\n";
                    out << "            set_z_from_bit(s, (v & mask) != 0u);\n";
                } else {
                    out << "            const uint32_t ea = " << emit_ea_addr_expr(ins.dst, 1u) << ";\n";
                    out << "            const uint8_t v = bus.read8(ea);\n";
                    out << "            set_z_from_bit(s, (v & mask) != 0u);\n";
                    if (ins.kind == M68kOpKind::Bchg)      out << "            bus.write8(ea, static_cast<uint8_t>(v ^ mask));\n";
                    else if (ins.kind == M68kOpKind::Bclr) out << "            bus.write8(ea, static_cast<uint8_t>(v & ~mask));\n";
                    else if (ins.kind == M68kOpKind::Bset) out << "            bus.write8(ea, static_cast<uint8_t>(v | mask));\n";
                }
            }
            out << "        }\n";
            break;
        }
        case M68kOpKind::Scc: {
            out << "        {\n";
            out << "            const uint8_t v = eval_cc(s.sr, " << int(ins.cc) << "u) ? 0xFFu : 0x00u;\n";
            emit_ea_write(out, ins.dst, 1u, "v");
            out << "        }\n";
            break;
        }
        case M68kOpKind::DBcc: {
            out << "        if (!eval_cc(s.sr, " << int(ins.cc) << "u)) {\n";
            out << "            const uint16_t cnt = static_cast<uint16_t>((s.d[" << int(ins.reg_src) << "] - 1u) & 0xFFFFu);\n";
            out << "            set_d16(s.d[" << int(ins.reg_src) << "], cnt);\n";
            out << "            if (cnt != 0xFFFFu) {\n";
            emit_branch_transfer(out, ins.pc, ins.branch_target, fn_blocks, "                ");
            out << "            }\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::Bra: {
            emit_branch_transfer(out, ins.pc, ins.branch_target, fn_blocks, "        ");
            break;
        }
        case M68kOpKind::Bcc: {
            out << "        if (eval_cc(s.sr, " << int(ins.cc) << "u)) {\n";
            emit_branch_transfer(out, ins.pc, ins.branch_target, fn_blocks, "            ");
            out << "        }\n";
            break;
        }
        case M68kOpKind::Bsr: {
            out << "        push32(s, bus, 0x" << hex6(next_pc) << "u);\n";
            out << "        s.pc = 0x" << hex6(ins.branch_target) << "u; return;\n";
            break;
        }
        case M68kOpKind::Jmp: {
            if (ins.has_direct_target) {
                emit_branch_transfer(out, ins.pc, ins.branch_target, fn_blocks, "        ");
            } else {
                out << "        s.pc = " << emit_ea_addr_expr(ins.src, 4u) << " & 0xFFFFFFu; return;\n";
            }
            break;
        }
        case M68kOpKind::Jsr: {
            if (ins.has_direct_target) {
                out << "        push32(s, bus, 0x" << hex6(next_pc) << "u);\n";
                out << "        s.pc = 0x" << hex6(ins.branch_target) << "u; return;\n";
            } else {
                // Compute target EA BEFORE pushing return PC (critical if EA uses A7!)
                out << "        {\n";
                out << "            const uint32_t target = " << emit_ea_addr_expr(ins.src, 4u) << " & 0xFFFFFFu;\n";
                out << "            push32(s, bus, 0x" << hex6(next_pc) << "u);\n";
                out << "            s.pc = target; return;\n";
                out << "        }\n";
            }
            break;
        }
        case M68kOpKind::Rts: {
            out << "        s.pc = pop32(s, bus) & 0xFFFFFFu; return;\n";
            break;
        }
        case M68kOpKind::Rtr: {
            out << "        set_ccr(s, static_cast<uint8_t>(pop16(s, bus) & 0xFFu));\n";
            out << "        s.pc = pop32(s, bus) & 0xFFFFFFu; return;\n";
            break;
        }
        case M68kOpKind::Rte: {
            emit_privilege_check(out, ins.pc);
            out << "        {\n";
            out << "            const uint16_t new_sr = pop16(s, bus);\n";
            out << "            const uint32_t new_pc = pop32(s, bus) & 0xFFFFFFu;\n";
            out << "            set_sr(s, new_sr);\n";
            out << "            s.pc = new_pc; return;\n";
            out << "        }\n";
            break;
        }
        case M68kOpKind::Nop:
            break;
        case M68kOpKind::Reset:
            emit_privilege_check(out, ins.pc);
            break;
        case M68kOpKind::Stop:
            emit_privilege_check(out, ins.pc);
            out << "        set_sr(s, " << hex4(static_cast<uint16_t>(ins.src.imm)) << ");\n";
            out << "        s.stopped = true; s.cycles_left = 0;\n";
            out << "        s.pc = 0x" << hex6(next_pc) << "u; return;\n";
            break;
        case M68kOpKind::Trap:
            out << "        raise_exception(s, bus, " << (32u + (ins.src.imm & 0x0Fu)) << "u, 0x" << hex6(next_pc) << "u, 34); return;\n";
            break;
        case M68kOpKind::TrapV:
            out << "        if (s.sr & kFlagV) { raise_exception(s, bus, 7u, 0x" << hex6(next_pc) << "u, 34); return; }\n";
            break;
        case M68kOpKind::Illegal:
            out << "        raise_exception(s, bus, 4u, 0x" << hex6(ins.pc) << "u, 34); return;\n";
            break;
        case M68kOpKind::LineA:
            out << "        raise_exception(s, bus, 10u, 0x" << hex6(ins.pc) << "u, 34); return;\n";
            break;
        case M68kOpKind::LineF:
            out << "        raise_exception(s, bus, 11u, 0x" << hex6(ins.pc) << "u, 34); return;\n";
            break;
        default:
            out << "        raise_exception(s, bus, 4u, 0x" << hex6(ins.pc) << "u, 34); return;\n";
            break;
    }
}

} // namespace

// ============================================================================
// Trace Seed Loader
// ============================================================================

bool load_trace_seeds(const std::filesystem::path& path, std::vector<uint32_t>& out_pcs) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        const size_t pos = line.find_first_not_of(" \t\r\n");
        if (pos == std::string::npos || line[pos] == '#') continue;
        char* endp = nullptr;
        const unsigned long val = std::strtoul(line.c_str() + pos, &endp, 0);
        if (endp != line.c_str() + pos) {
            out_pcs.push_back(static_cast<uint32_t>(val & 0xFFFFFFu));
        }
    }
    return true;
}

// ============================================================================
// Main Static Recompiler Pipeline
// ============================================================================

bool recompile_m68k_to_cpp(const std::vector<RomSegment>& segments,
                           const std::filesystem::path& output_dir,
                           const RecompOptions& opts,
                           RecompStats& out_stats,
                           std::string& out_error) {
    out_stats = RecompStats{};
    out_error.clear();

    if (segments.empty()) {
        out_error = "No ROM segments supplied to recompiler";
        return false;
    }

    SegmentSpace space(segments);
    WordReader reader = [&](uint32_t addr, uint16_t& w) -> bool {
        return space.read16(addr, w);
    };

    // ------------------------------------------------------------------------
    // Phase 1: Seed Collection + Recursive-Descent CFG + Jump/Pointer Tables
    // ------------------------------------------------------------------------
    std::set<uint32_t> block_leaders;
    std::queue<uint32_t> worklist;
    std::unordered_set<uint32_t> explored_leaders;

    auto add_seed = [&](uint32_t pc) {
        pc &= 0xFFFFFFu;
        if ((pc & 1u) != 0u || !space.contains(pc, 2u)) return;
        block_leaders.insert(pc);
        if (explored_leaders.insert(pc).second) {
            worklist.push(pc);
        }
    };

    // 1a. Hardware vector table at 0x000004..0x0003FC (skipping SSP at 0x000000)
    for (uint32_t v = 1; v < 256; ++v) {
        uint32_t vec_pc = 0;
        if (space.read32(v * 4u, vec_pc)) {
            if (space.contains(vec_pc, 2u)) {
                add_seed(vec_pc);
            }
        }
    }
    // 1b. Cart reset vector at 0x100004 (and any cart header vectors)
    {
        uint32_t cart_entry = 0;
        if (space.read32(0x100004u, cart_entry) && space.contains(cart_entry, 2u)) {
            add_seed(cart_entry);
        }
    }
    // 1c. User-supplied / trace seeds
    for (uint32_t pc : opts.extra_seeds) {
        add_seed(pc);
    }
    out_stats.seed_count = block_leaders.size();

    // 1d. Optional pointer-table scanner on executable ROM segments (finds enemy/bullet/state tables!)
    if (opts.scan_pointer_tables) {
        for (const auto& seg : segments) {
            // Only scan cart-sized segments (>= 64 KB) for 32-bit ROM code pointer tables
            if (seg.size < 0x10000u) continue;
            const uint32_t seg_start = seg.base_addr;
            const uint32_t seg_end   = seg.base_addr + static_cast<uint32_t>(seg.size);

            std::vector<uint32_t> run;
            for (uint32_t addr = seg_start; addr + 4u <= seg_end; addr += 4u) {
                uint32_t ptr = 0;
                space.read32(addr, ptr);
                const bool in_seg = (ptr >= seg_start && ptr < seg_end && (ptr & 1u) == 0u);
                if (in_seg && looks_like_valid_code(ptr, space, reader)) {
                    run.push_back(ptr);
                } else {
                    if (run.size() >= 3u) {
                        for (uint32_t target : run) {
                            if (block_leaders.find(target) == block_leaders.end()) {
                                out_stats.pointer_table_targets++;
                            }
                            add_seed(target);
                        }
                    }
                    run.clear();
                }
            }
            if (run.size() >= 3u) {
                for (uint32_t target : run) {
                    if (block_leaders.find(target) == block_leaders.end()) {
                        out_stats.pointer_table_targets++;
                    }
                    add_seed(target);
                }
            }
        }
    }

    // Decoded instruction cache by PC
    std::map<uint32_t, M68kInstr> decoded;

    // 1e. Recursive-descent worklist + PC-relative jump-table detector
    constexpr int kMaxInstrsPerBlock = 64;
    while (!worklist.empty()) {
        uint32_t pc = worklist.front();
        worklist.pop();

        int linear_insns = 0;
        int zero_ori_run = 0;

        while (space.contains(pc, 2u)) {
            if (decoded.count(pc)) {
                break;
            }
            const M68kInstr ins = decode_m68k(pc, reader);
            if (!ins.valid) {
                break;
            }
            // Stop falling through into zero-padded ROM space (two consecutive 0000 0000 = ORI.B #0,D0)
            if (ins.op == 0x0000u && ins.kind == M68kOpKind::OrI && ins.src.imm == 0u) {
                if (++zero_ori_run >= 2) {
                    break;
                }
            } else {
                zero_ori_run = 0;
            }

            decoded.emplace(pc, ins);
            const uint32_t next_pc = (pc + ins.byte_len) & 0xFFFFFFu;

            // Direct branch / call target
            if (ins.has_direct_target && space.contains(ins.branch_target, 2u)) {
                add_seed(ins.branch_target);
                if (ins.is_call || ins.kind == M68kOpKind::Bcc || ins.kind == M68kOpKind::DBcc) {
                    add_seed(next_pc);
                }
            }

            // Detect PC-relative switch / jump tables:
            //   Pattern 1: JMP (d8,PC,Xn) followed by a table of BRA.W / BRA.S / JMP stubs
            //   Pattern 2: MOVE.W (d8,PC,Xn),Dn ; JMP (d8,PC,Dn) (16-bit relative offset table)
            if (ins.is_indirect_jump && ins.src.mode == EaMode::PcIdx) {
                const uint32_t tbl = static_cast<uint32_t>(static_cast<int32_t>(ins.src.ext_pc) + ins.src.disp) & 0xFFFFFFu;
                // Try contiguous BRA.W (4 bytes) / BRA.S (2 bytes) / JMP.L (6 bytes) stub table
                uint32_t probe = tbl;
                for (int k = 0; k < 128 && space.contains(probe, 2u); ++k) {
                    const M68kInstr stub = decode_m68k(probe, reader);
                    if (!stub.valid) break;
                    if ((stub.kind == M68kOpKind::Bra || stub.kind == M68kOpKind::Jmp) &&
                        stub.has_direct_target && space.contains(stub.branch_target, 2u)) {
                        if (block_leaders.find(probe) == block_leaders.end()) {
                            out_stats.jump_table_targets++;
                        }
                        add_seed(probe);
                        add_seed(stub.branch_target);
                        probe = (probe + stub.byte_len) & 0xFFFFFFu;
                    } else {
                        break;
                    }
                }
                // Try contiguous 16-bit signed relative offset table at `tbl`
                if (probe == tbl) {
                    for (int k = 0; k < 128 && space.contains(tbl + static_cast<uint32_t>(k * 2), 2u); ++k) {
                        uint16_t raw_off = 0;
                        space.read16(tbl + static_cast<uint32_t>(k * 2), raw_off);
                        const int16_t rel = static_cast<int16_t>(raw_off);
                        if ((rel & 1) != 0) break;
                        const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(tbl) + rel) & 0xFFFFFFu;
                        if (!looks_like_valid_code(target, space, reader)) break;
                        if (block_leaders.find(target) == block_leaders.end()) {
                            out_stats.jump_table_targets++;
                        }
                        add_seed(target);
                    }
                }
            }

            if (ins.ends_block) {
                // TRAP/STOP/LineA/LineF return to next_pc via RTE or interrupt wakeup
                if (ins.kind == M68kOpKind::Trap || ins.kind == M68kOpKind::Stop ||
                    ins.kind == M68kOpKind::LineA || ins.kind == M68kOpKind::LineF) {
                    add_seed(next_pc);
                }
                break;
            }
            // Also break at next instruction if it modifies SR (interrupt-enable boundary)
            if (ins.kind == M68kOpKind::MoveToSr || ins.kind == M68kOpKind::AndISr ||
                ins.kind == M68kOpKind::OrISr || ins.kind == M68kOpKind::EorISr) {
                add_seed(next_pc);
            }
            // Cap straight-line block length so no generated C++ function can ever become huge
            if (++linear_insns >= kMaxInstrsPerBlock) {
                add_seed(next_pc);
                break;
            }
            pc = next_pc;
        }
    }

    // ------------------------------------------------------------------------
    // Phase 2: Build Basic Blocks
    // ------------------------------------------------------------------------
    std::map<uint32_t, BasicBlock> blocks;

    for (uint32_t leader : block_leaders) {
        if (!decoded.count(leader)) continue;
        BasicBlock bb;
        bb.start_pc = leader;

        uint32_t cur = leader;
        while (true) {
            auto it = decoded.find(cur);
            if (it == decoded.end()) break;
            const M68kInstr& ins = it->second;
            bb.instrs.push_back(ins);
            const uint32_t next_pc = (cur + ins.byte_len) & 0xFFFFFFu;
            bb.end_pc = next_pc;

            if (ins.has_direct_target && !ins.is_call && decoded.count(ins.branch_target)) {
                bb.local_succs.push_back(ins.branch_target);
            }
            if (ins.ends_block) {
                break;
            }
            // End block after call, conditional branch, or SR write
            if (ins.is_call || ins.kind == M68kOpKind::Bcc || ins.kind == M68kOpKind::DBcc ||
                ins.kind == M68kOpKind::MoveToSr || ins.kind == M68kOpKind::AndISr ||
                ins.kind == M68kOpKind::OrISr || ins.kind == M68kOpKind::EorISr) {
                if (decoded.count(next_pc)) {
                    bb.local_succs.push_back(next_pc);
                }
                break;
            }
            // Split if next_pc is another block leader
            if (block_leaders.count(next_pc)) {
                bb.local_succs.push_back(next_pc);
                break;
            }
            cur = next_pc;
        }

        if (!bb.instrs.empty()) {
            out_stats.instruction_count += bb.instrs.size();
            out_stats.total_code_bytes  += (bb.end_pc - bb.start_pc);
            blocks.emplace(bb.start_pc, std::move(bb));
        }
    }
    out_stats.basic_block_count = blocks.size();

    // ------------------------------------------------------------------------
    // Phase 3: Group Connected Basic Blocks into Compact Functions
    // ------------------------------------------------------------------------
    std::vector<RecompFunction> functions;
    std::unordered_set<uint32_t> assigned;
    const size_t max_blk = static_cast<size_t>(std::max(1, opts.max_blocks_per_fn));
    constexpr size_t kMaxInstrsPerFn = 256u;

    for (const auto& [start_pc, _] : blocks) {
        if (assigned.count(start_pc)) continue;

        RecompFunction fn;
        fn.entry_pc = start_pc;
        size_t fn_insns = 0;
        std::queue<uint32_t> q;
        q.push(start_pc);
        assigned.insert(start_pc);

        while (!q.empty() && fn.block_pcs.size() < max_blk) {
            const uint32_t bpc = q.front();
            q.pop();
            const auto& bb = blocks.at(bpc);
            fn.block_pcs.push_back(bpc);
            fn_insns += bb.instrs.size();

            if (fn_insns >= kMaxInstrsPerFn) continue;

            for (uint32_t succ : bb.local_succs) {
                if (fn.block_pcs.size() + q.size() >= max_blk) break;
                if (blocks.count(succ) && assigned.insert(succ).second) {
                    q.push(succ);
                }
            }
        }
        std::sort(fn.block_pcs.begin(), fn.block_pcs.end());
        functions.push_back(std::move(fn));
    }
    out_stats.function_count = functions.size();

    // ------------------------------------------------------------------------
    // Phase 4: Emit Sharded C++20 Compilation Units + Dispatch Table + CMake
    // ------------------------------------------------------------------------
    std::error_code ec;
    std::filesystem::create_directories(output_dir, ec);
    if (ec) {
        out_error = "Failed to create output directory: " + ec.message();
        return false;
    }

    const std::string tag = opts.module_tag.empty() ? "main" : opts.module_tag;
    const std::string ns_name = "gen_" + tag;
    const std::string file_prefix = (tag == "main") ? "recomp" : ("recomp_" + tag);

    const size_t num_shards = std::max<size_t>(1u, std::min<size_t>(static_cast<size_t>(std::max(1, opts.num_shards)),
                                                                    std::max<size_t>(1u, functions.size())));
    out_stats.shard_count = num_shards;

    std::vector<std::string> emitted_files;
    emitted_files.reserve(num_shards + 1u);

    for (size_t shard = 0; shard < num_shards; ++shard) {
        char fname[96];
        std::snprintf(fname, sizeof(fname), "%s_unit_%02zu.cpp", file_prefix.c_str(), shard);
        emitted_files.emplace_back(fname);

        std::ofstream out(output_dir / fname, std::ios::trunc);
        if (!out) {
            out_error = std::string("Failed to open output file: ") + fname;
            return false;
        }

        out << "// Auto-generated by ddp2_recomp (MC68000 -> C++20 Static Recompiler)\n";
        out << "// Set: " << opts.set_name << "  Tag: " << tag << "  Shard " << shard << "/" << num_shards << "\n\n";
        out << "#if defined(__GNUC__) || defined(__clang__)\n";
        out << "#pragma GCC diagnostic ignored \"-Wunused-label\"\n";
        out << "#pragma GCC diagnostic ignored \"-Wunused-parameter\"\n";
        out << "#endif\n\n";
        out << "#include \"ddp2/recomp/m68k_ops.h\"\n\n";
        out << "namespace ddp2::recomp::" << ns_name << " {\n\n";
        out << "using namespace ddp2::recomp::ops;\n\n";

        for (size_t fi = shard; fi < functions.size(); fi += num_shards) {
            const auto& fn = functions[fi];
            std::unordered_set<uint32_t> fn_block_set(fn.block_pcs.begin(), fn.block_pcs.end());

            out << "void fn_" << hex6(fn.entry_pc) << "(M68kState& s, IM68kBus& bus) {\n";
            if (fn.block_pcs.size() > 1u) {
                out << "    switch (s.pc) {\n";
                for (uint32_t bpc : fn.block_pcs) {
                    out << "        case 0x" << hex6(bpc) << "u: goto L_" << hex6(bpc) << ";\n";
                }
                out << "        default: return;\n";
                out << "    }\n";
            }

            for (size_t bi = 0; bi < fn.block_pcs.size(); ++bi) {
                const uint32_t bpc = fn.block_pcs[bi];
                const auto& bb = blocks.at(bpc);

                out << "L_" << hex6(bpc) << ":\n";
                for (const auto& ins : bb.instrs) {
                    emit_instruction(out, ins, fn_block_set, opts.emit_comments);
                }

                // If block did not end with an unconditional terminator, emit explicit fallthrough
                const auto& last = bb.instrs.back();
                const bool explicit_return = last.ends_block || last.is_call ||
                                             last.kind == M68kOpKind::MoveToSr ||
                                             last.kind == M68kOpKind::AndISr ||
                                             last.kind == M68kOpKind::OrISr ||
                                             last.kind == M68kOpKind::EorISr;
                if (!explicit_return) {
                    const uint32_t fallthrough_pc = bb.end_pc & 0xFFFFFFu;
                    const bool next_is_fallthrough = (bi + 1u < fn.block_pcs.size() && fn.block_pcs[bi + 1u] == fallthrough_pc);
                    if (!next_is_fallthrough) {
                        emit_branch_transfer(out, last.pc, fallthrough_pc, fn_block_set, "        ");
                    }
                }
            }
            out << "}\n\n";
        }

        out << "} // namespace ddp2::recomp::" << ns_name << "\n";
    }

    // Emit per-module table file (<file_prefix>_module.cpp) exporting get_module_<tag>()
    const std::string mod_file = file_prefix + "_module.cpp";
    emitted_files.push_back(mod_file);
    {
        std::ofstream disp(output_dir / mod_file, std::ios::trunc);
        if (!disp) {
            out_error = "Failed to open " + mod_file;
            return false;
        }
        disp << "// Auto-generated by ddp2_recomp (Module Dispatch Table: " << tag << ")\n\n";
        disp << "#include \"ddp2/recomp/m68k_state.h\"\n\n";
        disp << "namespace ddp2::recomp::" << ns_name << " {\n";
        for (const auto& fn : functions) {
            disp << "void fn_" << hex6(fn.entry_pc) << "(M68kState& s, IM68kBus& bus);\n";
        }
        disp << "} // namespace ddp2::recomp::" << ns_name << "\n\n";

        disp << "namespace ddp2::recomp {\n\n";
        disp << "namespace {\n";
        disp << "static const DispatchEntry kEntries_" << tag << "[] = {\n";
        size_t total_entries = 0;
        for (const auto& fn : functions) {
            const std::string fn_sym = ns_name + "::fn_" + hex6(fn.entry_pc);
            for (uint32_t bpc : fn.block_pcs) {
                disp << "    { 0x" << hex6(bpc) << "u, &" << fn_sym << " },\n";
                total_entries++;
            }
        }
        if (total_entries == 0) {
            disp << "    { 0u, nullptr },\n";
        }
        disp << "};\n\n";

        disp << "static const RecompModuleDescriptor kDesc_" << tag << " = {\n";
        disp << "    \"" << opts.set_name << "\",\n";
        disp << "    " << opts.version_number << "u,\n";
        disp << "    " << hex8(opts.cart_crc32) << ",\n";
        disp << "    " << hex8(opts.bios_crc32) << ",\n";
        disp << "    kEntries_" << tag << ",\n";
        disp << "    " << total_entries << "u,\n";
        disp << "    " << out_stats.function_count << "u,\n";
        disp << "    " << out_stats.instruction_count << "u,\n";
        disp << "};\n";
        disp << "} // namespace\n\n";
        disp << "const RecompModuleDescriptor* get_module_" << tag << "() {\n";
        disp << "    return &kDesc_" << tag << ";\n";
        disp << "}\n\n";
        disp << "} // namespace ddp2::recomp\n";
    }

    out_stats.emitted_files = emitted_files;

    if (opts.emit_standalone_dispatch) {
        if (!write_multi_module_registry(output_dir, { tag }, emitted_files, out_error)) {
            return false;
        }
    }

    return true;
}

bool write_multi_module_registry(const std::filesystem::path& output_dir,
                                 const std::vector<std::string>& module_tags,
                                 const std::vector<std::string>& all_source_files,
                                 std::string& out_error) {
    out_error.clear();
    if (module_tags.empty()) {
        out_error = "No module tags provided for recomp_dispatch.cpp";
        return false;
    }

    // Emit unified recomp_dispatch.cpp
    {
        std::ofstream disp(output_dir / "recomp_dispatch.cpp", std::ios::trunc);
        if (!disp) {
            out_error = "Failed to open recomp_dispatch.cpp";
            return false;
        }
        disp << "// Auto-generated by ddp2_recomp (Multi-Version Module Registry)\n\n";
        disp << "#include \"ddp2/recomp/m68k_state.h\"\n\n";
        disp << "namespace ddp2::recomp {\n\n";
        for (const auto& tag : module_tags) {
            disp << "const RecompModuleDescriptor* get_module_" << tag << "();\n";
        }
        disp << "\nconst RecompModuleDescriptor* const* get_compiled_recomp_modules(size_t& out_count) {\n";
        disp << "    static const RecompModuleDescriptor* kModules[] = {\n";
        for (const auto& tag : module_tags) {
            disp << "        get_module_" << tag << "(),\n";
        }
        disp << "    };\n";
        disp << "    out_count = " << module_tags.size() << "u;\n";
        disp << "    return kModules;\n";
        disp << "}\n\n";
        disp << "const RecompModuleDescriptor* get_compiled_recomp_module() {\n";
        disp << "    return get_module_" << module_tags.front() << "();\n";
        disp << "}\n\n";
        disp << "} // namespace ddp2::recomp\n";
    }

    // Emit recomp_sources.cmake
    {
        std::ofstream cm(output_dir / "recomp_sources.cmake", std::ios::trunc);
        if (!cm) {
            out_error = "Failed to open recomp_sources.cmake";
            return false;
        }
        cm << "# Auto-generated by ddp2_recomp\n";
        cm << "set(DDP2_RECOMP_GENERATED_SOURCES\n";
        cm << "    \"${CMAKE_CURRENT_LIST_DIR}/recomp_dispatch.cpp\"\n";
        for (const auto& sf : all_source_files) {
            cm << "    \"${CMAKE_CURRENT_LIST_DIR}/" << sf << "\"\n";
        }
        cm << ")\n";
    }
    return true;
}

} // namespace ddp2::recomp
