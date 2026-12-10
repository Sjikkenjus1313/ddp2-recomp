#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace ddp2::recomp {

enum class EaMode : uint8_t {
    None = 0,
    Dn,       // 0: Dn
    An,       // 1: An
    AnInd,    // 2: (An)
    AnPost,   // 3: (An)+
    AnPre,    // 4: -(An)
    AnDisp,   // 5: (d16, An)
    AnIdx,    // 6: (d8, An, Xn.w/l)
    AbsW,     // 7/0: (xxx).W
    AbsL,     // 7/1: (xxx).L
    PcDisp,   // 7/2: (d16, PC)
    PcIdx,    // 7/3: (d8, PC, Xn.w/l)
    Imm,      // 7/4: #imm
};

struct M68kEa {
    EaMode   mode = EaMode::None;
    uint8_t  reg = 0;           // 0..7 for Dn/An/AnInd/AnPost/AnPre/AnDisp/AnIdx
    int32_t  disp = 0;          // d16, d8, or sign-extended AbsW
    uint32_t imm = 0;           // AbsL or Immediate value
    uint32_t ext_pc = 0;        // Address of the extension word (for PcDisp / PcIdx)
    uint8_t  idx_reg = 0;       // 0..7
    bool     idx_is_addr = false;
    bool     idx_is_long = false;
};

enum class M68kOpKind : uint8_t {
    Invalid = 0,
    // Data movement
    Move, MoveA, MoveQ, MoveM, MoveP, MoveFromSr, MoveToCcr, MoveToSr, MoveUsp,
    Lea, Pea, Exg, Swap, Link, Unlk,
    // Integer arithmetic
    Add, AddA, AddI, AddQ, AddX,
    Sub, SubA, SubI, SubQ, SubX,
    Cmp, CmpA, CmpI, CmpM,
    Neg, NegX, Clr, Ext, Tst,
    MulU, MulS, DivU, DivS, Chk,
    // BCD
    Abcd, Sbcd, Nbcd,
    // Logic
    And, AndI, AndICcr, AndISr,
    Or,  OrI,  OrICcr,  OrISr,
    Eor, EorI, EorICcr, EorISr,
    Not,
    // Shifts & rotates (register/imm/mem)
    Asl, Asr, Lsl, Lsr, Rol, Ror, Roxl, Roxr,
    // Bit ops
    Btst, Bchg, Bclr, Bset,
    // Conditionals & flow control
    Scc, DBcc, Bra, Bsr, Bcc, Jmp, Jsr, Rts, Rtr, Rte,
    // System & traps
    Nop, Reset, Stop, Trap, TrapV, Illegal, Tas,
    LineA, LineF,
};

struct M68kInstr {
    uint32_t   pc = 0;
    uint16_t   op = 0;
    uint8_t    byte_len = 2;
    M68kOpKind kind = M68kOpKind::Invalid;
    uint8_t    size = 0;          // 1, 2, or 4 bytes
    uint8_t    cc = 0;            // 0..15 condition code
    uint8_t    reg_dst = 0;       // Rx (bits 11..9)
    uint8_t    reg_src = 0;       // Ry (bits 2..0)
    M68kEa     src{};
    M68kEa     dst{};
    uint16_t   movem_mask = 0;
    bool       movem_to_reg = false;
    bool       shift_by_reg = false;
    bool       shift_mem = false;
    uint8_t    shift_count = 0;   // 1..8 immediate or Dn index
    bool       bcd_mem = false;   // true = -(Ay),-(Ax); false = Dy,Dx
    bool       usp_to_an = false;
    uint8_t    exg_mode = 0;      // 0=Dx/Dy, 1=Ax/Ay, 2=Dx/Ay
    uint32_t   branch_target = 0; // Resolved target PC for Bra/Bsr/Bcc/DBcc/direct Jmp/Jsr
    bool       has_direct_target = false;
    uint8_t    cycles = 4;

    bool valid = false;
    bool ends_block = false;       // Unconditional transfer or exception (Bra/Jmp/Rts/Rte/Rtr/Trap/Illegal/Stop/LineA/LineF)
    bool branches = false;         // Conditional branch or call that creates CFG edge(s)
    bool is_call = false;          // Bsr / Jsr
    bool is_indirect_jump = false; // Jmp / Jsr through register or indexed EA
};

/// Callback to fetch a big-endian 16-bit instruction word at `addr`. Returns false if out of bounds.
using WordReader = std::function<bool(uint32_t addr, uint16_t& out_word)>;

/// Decode one MC68000 instruction at `pc`.
M68kInstr decode_m68k(uint32_t pc, const WordReader& read16);

/// Human-readable mnemonic name for comments/diagnostics.
const char* op_kind_name(M68kOpKind k);

} // namespace ddp2::recomp
