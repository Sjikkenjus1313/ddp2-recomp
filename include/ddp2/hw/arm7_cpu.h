#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ddp2::hw {

/// Memory bus interface for the ARM7TDMI CPU core (32-bit little-endian).
class Arm7Bus {
public:
    virtual ~Arm7Bus() = default;
    virtual uint8_t  arm_read8(uint32_t addr) = 0;
    virtual uint16_t arm_read16(uint32_t addr) = 0;
    virtual uint32_t arm_read32(uint32_t addr) = 0;
    virtual void arm_write8(uint32_t addr, uint8_t val) = 0;
    virtual void arm_write16(uint32_t addr, uint16_t val) = 0;
    virtual void arm_write32(uint32_t addr, uint32_t val) = 0;
};

/// Clean ARMv4T / ARM7TDMI (32-bit ARM + 16-bit Thumb) CPU interpreter for the IGS027A protection chip.
class Arm7Cpu {
public:
    static constexpr uint32_t kModeUsr = 0x10u;
    static constexpr uint32_t kModeFiq = 0x11u;
    static constexpr uint32_t kModeIrq = 0x12u;
    static constexpr uint32_t kModeSvc = 0x13u;
    static constexpr uint32_t kModeAbt = 0x17u;
    static constexpr uint32_t kModeUnd = 0x1Bu;
    static constexpr uint32_t kModeSys = 0x1Fu;

    static constexpr uint32_t kFlagN = 1u << 31;
    static constexpr uint32_t kFlagZ = 1u << 30;
    static constexpr uint32_t kFlagC = 1u << 29;
    static constexpr uint32_t kFlagV = 1u << 28;
    static constexpr uint32_t kFlagI = 1u << 7;
    static constexpr uint32_t kFlagF = 1u << 6;
    static constexpr uint32_t kFlagT = 1u << 5; // Thumb state bit

    explicit Arm7Cpu(Arm7Bus* bus = nullptr);

    void set_bus(Arm7Bus* bus) { bus_ = bus; }
    void reset();

    /// Assert or clear FIQ / IRQ lines.
    void set_fiq(bool asserted) { fiq_line_ = asserted; }
    void set_irq(bool asserted) { irq_line_ = asserted; }
    bool fiq_line() const { return fiq_line_; }

    /// Execute up to `cycles` ARM7 clock cycles; returns actual cycles executed.
    int run(int cycles);

    /// Execute a single instruction (ARM or Thumb, checking pending FIQ/IRQ first); returns cycle cost.
    int step();

    // Register accessors (for diagnostics, unit tests & statically lifted ARM7 blocks)
    uint32_t reg(int idx) const { return r_[idx & 15]; }
    void set_reg(int idx, uint32_t val) { r_[idx & 15] = val; }
    uint32_t& reg_ref(int idx) { return r_[idx & 15]; }
    uint32_t pc() const { return r_[15]; }
    void set_pc(uint32_t val) { r_[15] = val; }
    uint32_t cpsr() const { return cpsr_; }
    bool thumb_mode() const { return (cpsr_ & kFlagT) != 0; }
    void set_cpsr(uint32_t val);
    Arm7Bus* bus() const { return bus_; }
    uint64_t total_instructions() const { return total_insns_; }
    void add_executed_insns(uint64_t n) { total_insns_ += n; }

    // Helpers invoked by statically recompiled ARM7/Thumb C++20 basic blocks
    bool eval_cond(uint32_t cond) const { return check_cond(cond); }
    void update_nz(uint32_t res) { set_nz(res); }
    uint32_t op_add(uint32_t a, uint32_t b, bool s) { return alu_add(a, b, s); }
    uint32_t op_sub(uint32_t a, uint32_t b, bool s) { return alu_sub(a, b, s); }
    void op_bx(uint32_t target) {
        if (target & 1u) {
            cpsr_ |= kFlagT;
            r_[15] = target & ~1u;
        } else {
            cpsr_ &= ~kFlagT;
            r_[15] = target & ~3u;
        }
    }
    int step_no_irq();

    // Optional statically recompiled ARM7TDMI module (Milestone 6)
    using RecompBlockFn = int (*)(Arm7Cpu& cpu);
    struct RecompEntry {
        uint32_t      addr;
        uint8_t       thumb;
        RecompBlockFn fn;
    };
    struct RecompModule {
        const char*        region_name;
        uint32_t           int_crc32;
        uint32_t           ext_crc32;
        size_t             block_count;
        size_t             insn_count;
        const RecompEntry* entries;
        size_t             entry_count;
    };

    void set_recomp_module(const RecompModule* mod) { recomp_mod_ = mod; }
    const RecompModule* recomp_module() const { return recomp_mod_; }
    uint64_t recomp_block_hits() const { return recomp_hits_; }
    uint64_t recomp_fallback_steps() const { return recomp_misses_; }

    void save_state(class StateWriter& w) const;
    bool load_state(class StateReader& r);

private:
    enum Bank : int {
        BankUsr = 0,
        BankFiq = 1,
        BankIrq = 2,
        BankSvc = 3,
        BankAbt = 4,
        BankUnd = 5,
    };

    static Bank mode_to_bank(uint32_t mode);
    void switch_mode(uint32_t new_mode);
    uint32_t get_spsr() const;
    void set_spsr(uint32_t val);
    void enter_exception(uint32_t vector, uint32_t new_mode, uint32_t lr_val, bool disable_fiq);

    bool check_cond(uint32_t cond) const;
    uint32_t barrel_shift(uint32_t val, uint32_t shift_type, uint32_t amount, bool imm_shift, bool& carry_out) const;
    void set_nz(uint32_t res);
    uint32_t alu_add(uint32_t a, uint32_t b, bool s_bit);
    uint32_t alu_adc(uint32_t a, uint32_t b, bool s_bit);
    uint32_t alu_sub(uint32_t a, uint32_t b, bool s_bit);
    uint32_t alu_sbc(uint32_t a, uint32_t b, bool s_bit);

    // 32-bit ARM execution
    int  step_arm();
    void exec_data_processing(uint32_t op, uint32_t instr_pc);
    void exec_multiply(uint32_t op);
    void exec_multiply_long(uint32_t op);
    void exec_single_swap(uint32_t op);
    void exec_halfword_transfer(uint32_t op, uint32_t instr_pc);
    void exec_single_transfer(uint32_t op, uint32_t instr_pc);
    void exec_block_transfer(uint32_t op, uint32_t instr_pc);
    void exec_branch(uint32_t op, uint32_t instr_pc);

    // 16-bit Thumb execution
    int  step_thumb();

    Arm7Bus* bus_ = nullptr;

    std::array<uint32_t, 16> r_{};
    uint32_t cpsr_ = kModeSvc | kFlagI | kFlagF;

    // Banked registers
    std::array<uint32_t, 7> usr_r8_14_{}; // R8..R14 for USR/SYS
    std::array<uint32_t, 7> fiq_r8_14_{}; // R8_fiq..R14_fiq
    std::array<uint32_t, 2> irq_r13_14_{};
    std::array<uint32_t, 2> svc_r13_14_{};
    std::array<uint32_t, 2> abt_r13_14_{};
    std::array<uint32_t, 2> und_r13_14_{};
    std::array<uint32_t, 6> spsr_{}; // indexed by Bank

    bool fiq_line_ = false;
    bool irq_line_ = false;
    uint64_t total_insns_ = 0;

    const RecompModule* recomp_mod_ = nullptr;
    uint64_t recomp_hits_ = 0;
    uint64_t recomp_misses_ = 0;
};

} // namespace ddp2::hw
