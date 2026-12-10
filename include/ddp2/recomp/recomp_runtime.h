#pragma once

#include "ddp2/recomp/m68k_state.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ddp2::recomp {

/// Callback executed when `RecompCpu` reaches an unlifted PC (e.g., RAM code or unindexed jump target).
/// Executes 1 instruction and returns cycles consumed.
using FallbackStepFn = std::function<int(M68kState& s, IM68kBus& bus)>;

/// High-speed O(1) runtime dispatcher for statically recompiled MC68000 native C++ code.
class RecompCpu {
public:
    static constexpr uint32_t kBiosSize = 0x20000u;  // 128 KB (64K halfword entries)
    static constexpr uint32_t kCartBase = 0x100000u;
    static constexpr uint32_t kCartSize = 0x400000u; // Up to 4 MB Cart ROM (2M halfword entries)

    RecompCpu();

    /// Populate the O(1) dispatch tables from a compiled RecompModuleDescriptor.
    void load_module(const RecompModuleDescriptor* desc);

    /// Attach a 1-instruction fallback handler (e.g., Musashi) for dynamic/RAM PCs.
    void set_fallback(FallbackStepFn fn) { fallback_ = std::move(fn); }

    /// Reset architectural CPU state from vector table at 0x000000 (SSP) and 0x000004 (PC).
    void reset(IM68kBus& bus);

    /// Execute up to `cycles` MC68000 cycles natively (with seamless interrupt & fallback handling).
    int execute_cycles(int cycles, IM68kBus& bus);

    /// Set active autovectored IRQ level (0 = none, 1..7 = level).
    void set_irq_level(uint8_t level) { state_.irq_level = level & 7u; }

    /// Direct O(1) lookup of a compiled native function for `pc`.
    inline RecompFn lookup(uint32_t pc) const {
        const uint32_t a = pc & 0xFFFFFFu;
        if ((a & 1u) != 0u) return nullptr;
        if (a < kBiosSize) {
            return bios_table_[a >> 1];
        }
        if (a >= kCartBase && a < kCartBase + kCartSize) {
            return cart_table_[(a - kCartBase) >> 1];
        }
        auto it = extra_table_.find(a);
        return (it != extra_table_.end()) ? it->second : nullptr;
    }

    /// Accessors & telemetry
    M68kState& state() { return state_; }
    const M68kState& state() const { return state_; }
    const RecompModuleDescriptor* module() const { return desc_; }
    bool has_module() const { return desc_ != nullptr && desc_->entry_count > 0; }

    double native_ratio_percent() const {
        const uint64_t total = state_.native_insns + state_.fallback_insns;
        if (total == 0) return 100.0;
        return 100.0 * static_cast<double>(state_.native_insns) / static_cast<double>(total);
    }

    /// Miss-PC recording (feed back into `ddp2_recomp --trace` to achieve 100.00% native coverage!)
    void set_record_misses(bool enabled) { record_misses_ = enabled; }
    size_t missed_pc_count() const { return missed_pcs_.size(); }
    bool write_miss_trace(const std::filesystem::path& path) const;

private:
    M68kState state_{};
    const RecompModuleDescriptor* desc_ = nullptr;
    std::vector<RecompFn> bios_table_;
    std::vector<RecompFn> cart_table_;
    std::unordered_map<uint32_t, RecompFn> extra_table_;
    FallbackStepFn fallback_;

    bool record_misses_ = false;
    std::unordered_set<uint32_t> missed_pcs_;
};

} // namespace ddp2::recomp
