#include "ddp2/recomp/arm7_recompiler.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <queue>
#include <set>
#include <sstream>

namespace ddp2::recomp {

namespace {

constexpr uint32_t kIntBase = 0x00000000u;
constexpr uint32_t kExtBase = 0x08000000u;

struct RomView {
    const std::vector<uint8_t>& int_rom;
    const std::vector<uint8_t>& ext_rom;

    bool in_rom(uint32_t addr, uint32_t size) const {
        if (addr < int_rom.size() && addr + size <= int_rom.size()) return true;
        if (addr >= kExtBase && addr - kExtBase < ext_rom.size() &&
            (addr - kExtBase) + size <= ext_rom.size()) {
            return true;
        }
        return false;
    }

    uint16_t read16(uint32_t addr) const {
        if (addr + 2u <= int_rom.size()) {
            return static_cast<uint16_t>(int_rom[addr]) |
                   (static_cast<uint16_t>(int_rom[addr + 1u]) << 8);
        }
        if (addr >= kExtBase && (addr - kExtBase) + 2u <= ext_rom.size()) {
            const uint32_t off = addr - kExtBase;
            return static_cast<uint16_t>(ext_rom[off]) |
                   (static_cast<uint16_t>(ext_rom[off + 1u]) << 8);
        }
        return 0;
    }

    uint32_t read32(uint32_t addr) const {
        return static_cast<uint32_t>(read16(addr)) |
               (static_cast<uint32_t>(read16(addr + 2u)) << 16);
    }
};

struct BlockKey {
    uint32_t addr = 0;
    bool thumb = false;
    bool operator<(const BlockKey& o) const {
        if (addr != o.addr) return addr < o.addr;
        return thumb < o.thumb;
    }
};

struct DiscoveredBlock {
    uint32_t start = 0;
    bool     thumb = false;
    std::vector<uint32_t> insns; // 32-bit ARM words or zero-extended 16-bit Thumb halfwords
};

inline uint32_t rotr32(uint32_t v, unsigned n) {
    n &= 31u;
    return n ? ((v >> n) | (v << (32u - n))) : v;
}

inline int32_t sign_extend(uint32_t val, unsigned bits) {
    const uint32_t shift = 32u - bits;
    return static_cast<int32_t>(val << shift) >> shift;
}

std::string hex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08Xu", v);
    return buf;
}

std::string hex8(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", v);
    return buf;
}

// Emit one 32-bit ARM instruction. Returns true if emitted as fast native C++ (no fallback).
bool emit_arm_insn(std::ostringstream& os, uint32_t pc, uint32_t op, bool& ends_block) {
    const uint32_t cond = (op >> 28) & 0xFu;
    if (cond == 0xFu) {
        os << "    cycles += cpu.step_no_irq();\n";
        return false;
    }

    auto open_cond = [&]() {
        if (cond != 0xEu) {
            os << "    if (cpu.eval_cond(" << cond << "u)) {\n";
        }
    };
    auto close_cond = [&]() {
        if (cond != 0xEu) {
            os << "    } else { cpu.set_pc(" << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); cycles += 1; }\n";
        }
    };

    // Branch / Branch with Link: bits[27:25] == 101
    if (((op >> 25) & 7u) == 5u) {
        const bool link = (op & (1u << 24)) != 0;
        const int32_t off = sign_extend(op & 0x00FFFFFFu, 24u) * 4;
        const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 8u) + off);
        if (cond == 0xEu) {
            if (link) os << "    cpu.set_reg(14, " << hex32(pc + 4u) << ");\n";
            os << "    cpu.set_pc(" << hex32(target) << "); cpu.add_executed_insns(1u); return cycles + 3;\n";
        } else {
            os << "    if (cpu.eval_cond(" << cond << "u)) {\n";
            if (link) os << "        cpu.set_reg(14, " << hex32(pc + 4u) << ");\n";
            os << "        cpu.set_pc(" << hex32(target) << "); cpu.add_executed_insns(1u); return cycles + 3;\n";
            os << "    }\n";
            os << "    cpu.set_pc(" << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); return cycles + 1;\n";
        }
        ends_block = true;
        return true;
    }

    // BX Rm: 0x0FFFFFF0 == 0x012FFF10
    if ((op & 0x0FFFFFF0u) == 0x012FFF10u) {
        const uint32_t rm = op & 0xFu;
        if (rm != 15u) {
            open_cond();
            os << "        cpu.op_bx(cpu.reg(" << rm << ")); cpu.add_executed_insns(1u); return cycles + 3;\n";
            if (cond != 0xEu) {
                os << "    }\n    cpu.set_pc(" << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); return cycles + 1;\n";
            }
            ends_block = true;
            return true;
        }
    }

    // Simple Immediate Data Processing (MOV/MVN/ADD/SUB/CMP/AND/ORR/EOR, Rd != 15, Rn != 15)
    if (((op >> 25) & 7u) == 1u) {
        const uint32_t opcode = (op >> 21) & 0xFu;
        const bool s_bit = (op & (1u << 20)) != 0;
        const uint32_t rn = (op >> 16) & 0xFu;
        const uint32_t rd = (op >> 12) & 0xFu;
        const unsigned rot = ((op >> 8) & 0xFu) * 2u;
        const uint32_t imm = rotr32(op & 0xFFu, rot);

        const bool no_pc_dst = (rd != 15u);
        const bool no_pc_src = (rn != 15u);

        // MOV imm (S=0)
        if (opcode == 13u && !s_bit && no_pc_dst) {
            open_cond();
            os << "        cpu.set_reg(" << rd << ", " << hex32(imm) << "); cpu.set_pc(" << hex32(pc + 4u)
               << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
        // MVN imm (S=0)
        if (opcode == 15u && !s_bit && no_pc_dst) {
            open_cond();
            os << "        cpu.set_reg(" << rd << ", " << hex32(~imm) << "); cpu.set_pc(" << hex32(pc + 4u)
               << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
        // ADD imm
        if (opcode == 4u && no_pc_dst && no_pc_src) {
            open_cond();
            os << "        cpu.set_reg(" << rd << ", cpu.op_add(cpu.reg(" << rn << "), " << hex32(imm) << ", "
               << (s_bit ? "true" : "false") << ")); cpu.set_pc(" << hex32(pc + 4u)
               << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
        // SUB imm
        if (opcode == 2u && no_pc_dst && no_pc_src) {
            open_cond();
            os << "        cpu.set_reg(" << rd << ", cpu.op_sub(cpu.reg(" << rn << "), " << hex32(imm) << ", "
               << (s_bit ? "true" : "false") << ")); cpu.set_pc(" << hex32(pc + 4u)
               << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
        // CMP imm (S=1)
        if (opcode == 10u && s_bit && no_pc_src) {
            open_cond();
            os << "        (void)cpu.op_sub(cpu.reg(" << rn << "), " << hex32(imm) << ", true); cpu.set_pc("
               << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
        // AND/EOR/ORR imm (S=0)
        if (!s_bit && no_pc_dst && no_pc_src && (opcode == 0u || opcode == 1u || opcode == 12u)) {
            const char* cop = (opcode == 0u) ? "&" : (opcode == 1u ? "^" : "|");
            open_cond();
            os << "        cpu.set_reg(" << rd << ", cpu.reg(" << rn << ") " << cop << " " << hex32(imm)
               << "); cpu.set_pc(" << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            close_cond();
            return true;
        }
    }

    // Immediate LDR/STR (pre-indexed, no writeback, word, aligned PC-relative or register base)
    if (((op >> 25) & 7u) == 2u) {
        const bool p = (op & (1u << 24)) != 0;
        const bool u = (op & (1u << 23)) != 0;
        const bool b = (op & (1u << 22)) != 0;
        const bool w = (op & (1u << 21)) != 0;
        const bool l = (op & (1u << 20)) != 0;
        const uint32_t rn = (op >> 16) & 0xFu;
        const uint32_t rd = (op >> 12) & 0xFu;
        const uint32_t off12 = op & 0xFFFu;

        if (p && !b && !w && rd != 15u) {
            if (l && rn == 15u) {
                const uint32_t ea = u ? (pc + 8u + off12) : (pc + 8u - off12);
                if ((ea & 3u) == 0u) {
                    open_cond();
                    os << "        cpu.set_reg(" << rd << ", cpu.bus()->arm_read32(" << hex32(ea)
                       << ")); cpu.set_pc(" << hex32(pc + 4u) << "); cpu.add_executed_insns(1u); cycles += 3;\n";
                    close_cond();
                    return true;
                }
            } else if (!l && rn != 15u) {
                const char* sign = u ? "+" : "-";
                open_cond();
                os << "        cpu.bus()->arm_write32((cpu.reg(" << rn << ") " << sign << " " << hex32(off12)
                   << ") & ~3u, cpu.reg(" << rd << ")); cpu.set_pc(" << hex32(pc + 4u)
                   << "); cpu.add_executed_insns(1u); cycles += 2;\n";
                close_cond();
                return true;
            }
        }
    }

    // Exact fallback for all other ARM32 encodings (barrel shift, LDM/STM, MUL, MSR, LDR PC, etc.)
    os << "    cycles += cpu.step_no_irq();\n";
    return false;
}

// Emit one 16-bit Thumb instruction. Returns true if emitted as fast native C++.
bool emit_thumb_insn(std::ostringstream& os, uint32_t pc, uint16_t op, bool& ends_block) {
    // Format 3: MOV / CMP / ADD / SUB immediate (bits[15:13] == 001)
    if ((op >> 13) == 1u) {
        const uint32_t sub = (op >> 11) & 3u;
        const uint32_t rd  = (op >> 8) & 7u;
        const uint32_t imm = op & 0xFFu;
        if (sub == 0u) { // MOV Rd, #imm8
            os << "    cpu.set_reg(" << rd << ", " << imm << "u); cpu.update_nz(" << imm << "u); cpu.set_pc("
               << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            return true;
        }
        if (sub == 1u) { // CMP Rd, #imm8
            os << "    (void)cpu.op_sub(cpu.reg(" << rd << "), " << imm << "u, true); cpu.set_pc("
               << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            return true;
        }
        if (sub == 2u) { // ADD Rd, #imm8
            os << "    cpu.set_reg(" << rd << ", cpu.op_add(cpu.reg(" << rd << "), " << imm << "u, true)); cpu.set_pc("
               << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            return true;
        }
        if (sub == 3u) { // SUB Rd, #imm8
            os << "    cpu.set_reg(" << rd << ", cpu.op_sub(cpu.reg(" << rd << "), " << imm << "u, true)); cpu.set_pc("
               << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); cycles += 1;\n";
            return true;
        }
    }

    // Format 6: PC-relative load: LDR Rd, [PC, #imm8*4] (bits[15:11] == 01001)
    if ((op >> 11) == 0x09u) {
        const uint32_t rd = (op >> 8) & 7u;
        const uint32_t ea = ((pc + 4u) & ~3u) + ((op & 0xFFu) << 2);
        os << "    cpu.set_reg(" << rd << ", cpu.bus()->arm_read32(" << hex32(ea) << ")); cpu.set_pc("
           << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); cycles += 3;\n";
        return true;
    }

    // Format 16: Conditional branch B<cond> label (bits[15:12] == 1101, cond < 14)
    if ((op >> 12) == 0xDu) {
        const uint32_t cond = (op >> 8) & 0xFu;
        if (cond < 0xEu) {
            const int32_t off = sign_extend(op & 0xFFu, 8u) * 2;
            const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 4u) + off);
            os << "    if (cpu.eval_cond(" << cond << "u)) { cpu.set_pc(" << hex32(target)
               << "); cpu.add_executed_insns(1u); return cycles + 3; }\n";
            os << "    cpu.set_pc(" << hex32(pc + 2u) << "); cpu.add_executed_insns(1u); return cycles + 1;\n";
            ends_block = true;
            return true;
        }
    }

    // Format 18: Unconditional branch B label (bits[15:11] == 11100)
    if ((op >> 11) == 0x1Cu) {
        const int32_t off = sign_extend(op & 0x7FFu, 11u) * 2;
        const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 4u) + off);
        os << "    cpu.set_pc(" << hex32(target) << "); cpu.add_executed_insns(1u); return cycles + 3;\n";
        ends_block = true;
        return true;
    }

    // Format 5: BX Rs (bits[15:7] == 010001110)
    if ((op & 0xFF87u) == 0x4700u) {
        const uint32_t rs = (op >> 3) & 0xFu;
        if (rs != 15u) {
            os << "    cpu.op_bx(cpu.reg(" << rs << ")); cpu.add_executed_insns(1u); return cycles + 3;\n";
            ends_block = true;
            return true;
        }
    }

    // Exact fallback for all other Thumb encodings
    os << "    cycles += cpu.step_no_irq();\n";
    return false;
}

bool arm_is_terminator(uint32_t op) {
    const uint32_t bits27_25 = (op >> 25) & 7u;
    if (bits27_25 == 5u) return true; // B / BL
    if ((op & 0x0FFFFFF0u) == 0x012FFF10u) return true; // BX
    if (bits27_25 == 7u && (op & (1u << 24))) return true; // SWI
    // Data processing / LDR / LDM writing to PC (r15)
    if ((bits27_25 == 0u || bits27_25 == 1u) && ((op >> 12) & 0xFu) == 15u) return true;
    if ((bits27_25 == 2u || bits27_25 == 3u) && (op & (1u << 20)) && ((op >> 12) & 0xFu) == 15u) return true;
    if (bits27_25 == 4u && (op & (1u << 20)) && (op & (1u << 15))) return true; // LDM {..., PC}
    return false;
}

bool thumb_is_terminator(uint16_t op) {
    if ((op >> 12) == 0xDu) return true;                 // B<cond> / SWI
    if ((op >> 11) == 0x1Cu) return true;                // Unconditional B
    if ((op >> 11) == 0x1Fu) return true;                // Second half of BL
    if ((op & 0xFF00u) == 0x4700u) return true;          // BX
    if ((op & 0xFE00u) == 0xBC00u && (op & 0x0100u)) return true; // POP {..., PC}
    if ((op >> 10) == 0x11u && ((op & 0x80u) != 0u) && ((op & 7u) == 7u)) return true; // Hi-reg op to PC
    return false;
}

} // namespace

Arm7RecompReport Arm7Recompiler::recompile(const std::vector<uint8_t>& int_rom,
                                           const std::vector<uint8_t>& ext_rom,
                                           const Arm7RecompOptions& opts) const {
    const auto t0 = std::chrono::steady_clock::now();
    Arm7RecompReport rep{};
    if (int_rom.empty() && ext_rom.empty()) {
        rep.error = "Both ARM7 internal and external ROM buffers are empty.";
        return rep;
    }

    RomView view{ int_rom, ext_rom };
    std::queue<BlockKey> work;
    std::set<BlockKey> visited;

    auto push_seed = [&](uint32_t addr, bool thumb) {
        const uint32_t aligned = thumb ? (addr & ~1u) : (addr & ~3u);
        const uint32_t step_sz = thumb ? 2u : 4u;
        if (!view.in_rom(aligned, step_sz)) return;
        const BlockKey k{ aligned, thumb };
        if (visited.insert(k).second) work.push(k);
    };

    // Standard ARM7TDMI exception vectors in internal ROM (0x00..0x1C)
    for (uint32_t v = 0; v <= 0x1Cu; v += 4u) {
        push_seed(v, false);
    }
    // External ROM entry points
    push_seed(kExtBase, false);
    for (uint32_t s : opts.extra_arm_seeds) push_seed(s, false);
    for (uint32_t s : opts.extra_thumb_seeds) push_seed(s, true);

    // Scan literal pools inside internal ROM for pointers to external ROM (bit 0 => Thumb)
    for (uint32_t a = 0; a + 4u <= int_rom.size(); a += 4u) {
        const uint32_t w = view.read32(a);
        if (w >= kExtBase && w < kExtBase + ext_rom.size()) {
            push_seed(w & ~1u, (w & 1u) != 0u);
        }
    }

    std::map<BlockKey, DiscoveredBlock> blocks;
    constexpr size_t kMaxBlockInsns = 64u;
    constexpr size_t kMaxTotalBlocks = 8192u;

    while (!work.empty() && blocks.size() < kMaxTotalBlocks) {
        const BlockKey key = work.front();
        work.pop();

        DiscoveredBlock blk;
        blk.start = key.addr;
        blk.thumb = key.thumb;

        uint32_t pc = key.addr;
        if (!key.thumb) {
            while (blk.insns.size() < kMaxBlockInsns && view.in_rom(pc, 4u)) {
                const uint32_t op = view.read32(pc);
                blk.insns.push_back(op);

                // Discover direct ARM branch targets
                if (((op >> 25) & 7u) == 5u) {
                    const int32_t off = sign_extend(op & 0x00FFFFFFu, 24u) * 4;
                    const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 8u) + off);
                    push_seed(target, false);
                    if ((op >> 28) != 0xEu || (op & (1u << 24))) {
                        push_seed(pc + 4u, false);
                    }
                    break;
                }
                // Discover PC-relative LDR literal-pool targets (often followed by BX to Thumb!)
                if (((op >> 25) & 7u) == 2u && (op & (1u << 20)) && ((op >> 16) & 0xFu) == 15u) {
                    const uint32_t off12 = op & 0xFFFu;
                    const bool u = (op & (1u << 23)) != 0;
                    const uint32_t ea = u ? (pc + 8u + off12) : (pc + 8u - off12);
                    if (view.in_rom(ea, 4u)) {
                        const uint32_t lit = view.read32(ea);
                        if (lit >= kExtBase && lit < kExtBase + ext_rom.size()) {
                            push_seed(lit & ~1u, (lit & 1u) != 0u);
                        }
                    }
                }
                if (arm_is_terminator(op)) {
                    if ((op >> 28) != 0xEu) push_seed(pc + 4u, false);
                    break;
                }
                pc += 4u;
            }
        } else {
            while (blk.insns.size() < kMaxBlockInsns && view.in_rom(pc, 2u)) {
                const uint16_t op = view.read16(pc);
                blk.insns.push_back(op);

                if ((op >> 12) == 0xDu && ((op >> 8) & 0xFu) < 0xEu) {
                    const int32_t off = sign_extend(op & 0xFFu, 8u) * 2;
                    const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 4u) + off);
                    push_seed(target, true);
                    push_seed(pc + 2u, true);
                    break;
                }
                if ((op >> 11) == 0x1Cu) {
                    const int32_t off = sign_extend(op & 0x7FFu, 11u) * 2;
                    const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 4u) + off);
                    push_seed(target, true);
                    break;
                }
                // Thumb BL pair (prefix 0xF000 + suffix 0xF800)
                if ((op >> 11) == 0x1Eu && view.in_rom(pc + 2u, 2u)) {
                    const uint16_t op2 = view.read16(pc + 2u);
                    if ((op2 >> 11) == 0x1Fu) {
                        const int32_t hi = sign_extend(op & 0x7FFu, 11u) << 12;
                        const uint32_t lo = (op2 & 0x7FFu) << 1;
                        const uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(pc + 4u) + hi + static_cast<int32_t>(lo));
                        push_seed(target, true);
                        push_seed(pc + 4u, true);
                        blk.insns.push_back(op2);
                        break;
                    }
                }
                if (thumb_is_terminator(op)) break;
                pc += 2u;
            }
        }

        if (!blk.insns.empty()) {
            if (blk.thumb) {
                rep.thumb_blocks++;
                rep.thumb_insns += blk.insns.size();
            } else {
                rep.arm_blocks++;
                rep.arm_insns += blk.insns.size();
            }
            blocks.emplace(key, std::move(blk));
        }
    }

    // Emit C++20 translation unit if out_dir provided
    if (!opts.out_dir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(opts.out_dir, ec);
        rep.emitted_cpp = opts.out_dir / ("recomp_arm7_" + opts.region_tag + ".cpp");

        std::ostringstream os;
        os << "// Auto-generated by ddp2_recomp (IGS027A ARM7TDMI Static Recompiler Pass)\n";
        os << "// Region: " << opts.region_tag << "  ARM blocks: " << rep.arm_blocks
           << "  Thumb blocks: " << rep.thumb_blocks << "\n";
        os << "#include \"ddp2/hw/arm7_cpu.h\"\n\n";
        os << "namespace ddp2::recomp::arm7_" << opts.region_tag << " {\n";
        os << "using ddp2::hw::Arm7Cpu;\n\n";

        for (const auto& [key, blk] : blocks) {
            const std::string fn_name = (blk.thumb ? "thumb_" : "arm_") + hex8(blk.start);
            os << "static int " << fn_name << "(Arm7Cpu& cpu) {\n";
            os << "    int cycles = 0;\n";
            uint32_t pc = blk.start;
            bool ended = false;
            for (uint32_t word : blk.insns) {
                const bool fast = blk.thumb
                    ? emit_thumb_insn(os, pc, static_cast<uint16_t>(word), ended)
                    : emit_arm_insn(os, pc, word, ended);
                if (fast) rep.lifted_fast_insns++;
                else rep.fallback_insns++;
                pc += blk.thumb ? 2u : 4u;
                if (ended) break;
            }
            if (!ended) {
                os << "    return cycles;\n";
            }
            os << "}\n\n";
        }

        os << "static const Arm7Cpu::RecompEntry kEntries[] = {\n";
        for (const auto& [key, blk] : blocks) {
            const std::string fn_name = (blk.thumb ? "thumb_" : "arm_") + hex8(blk.start);
            os << "    { " << hex32(blk.start) << ", " << (blk.thumb ? "1u" : "0u")
               << ", &" << fn_name << " },\n";
        }
        os << "};\n\n";

        os << "const Arm7Cpu::RecompModule kModule = {\n";
        os << "    \"" << opts.region_tag << "\",\n";
        os << "    " << hex32(opts.int_crc32) << ",\n";
        os << "    " << hex32(opts.ext_crc32) << ",\n";
        os << "    " << blocks.size() << "u,\n";
        os << "    " << (rep.arm_insns + rep.thumb_insns) << "u,\n";
        os << "    kEntries,\n";
        os << "    " << blocks.size() << "u\n";
        os << "};\n\n";
        os << "} // namespace ddp2::recomp::arm7_" << opts.region_tag << "\n";

        std::ofstream out(rep.emitted_cpp, std::ios::trunc);
        if (!out) {
            rep.error = "Failed to write " + rep.emitted_cpp.string();
            return rep;
        }
        out << os.str();
        if (!out.good()) {
            rep.error = "I/O error writing " + rep.emitted_cpp.string();
            return rep;
        }
    } else {
        // Dry-run stat collection (still count fast vs fallback)
        std::ostringstream dummy;
        for (const auto& [key, blk] : blocks) {
            uint32_t pc = blk.start;
            bool ended = false;
            for (uint32_t word : blk.insns) {
                const bool fast = blk.thumb
                    ? emit_thumb_insn(dummy, pc, static_cast<uint16_t>(word), ended)
                    : emit_arm_insn(dummy, pc, word, ended);
                if (fast) rep.lifted_fast_insns++;
                else rep.fallback_insns++;
                pc += blk.thumb ? 2u : 4u;
                if (ended) break;
            }
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    rep.elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    rep.ok = true;
    return rep;
}

} // namespace ddp2::recomp
