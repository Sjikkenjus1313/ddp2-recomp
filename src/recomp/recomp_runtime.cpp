#include "ddp2/recomp/recomp_runtime.h"
#include "ddp2/recomp/m68k_ops.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace ddp2::recomp {

RecompCpu::RecompCpu()
    : bios_table_(kBiosSize / 2u, nullptr),
      cart_table_(kCartSize / 2u, nullptr) {}

void RecompCpu::load_module(const RecompModuleDescriptor* desc) {
    desc_ = desc;
    std::fill(bios_table_.begin(), bios_table_.end(), nullptr);
    std::fill(cart_table_.begin(), cart_table_.end(), nullptr);
    extra_table_.clear();

    if (!desc || !desc->entries) return;

    for (size_t i = 0; i < desc->entry_count; ++i) {
        const uint32_t pc = desc->entries[i].pc & 0xFFFFFFu;
        const RecompFn fn = desc->entries[i].fn;
        if (!fn || (pc & 1u) != 0u) continue;
        if (pc < kBiosSize) {
            bios_table_[pc >> 1] = fn;
        } else if (pc >= kCartBase && pc < kCartBase + kCartSize) {
            cart_table_[(pc - kCartBase) >> 1] = fn;
        } else {
            extra_table_[pc] = fn;
        }
    }
}

void RecompCpu::reset(IM68kBus& bus) {
    state_ = M68kState{};
    state_.sr = 0x2700u;
    state_.a[7] = bus.read32(0x000000u);
    state_.ssp = state_.a[7];
    state_.usp = 0u;
    state_.pc = bus.read32(0x000004u) & 0xFFFFFFu;
    state_.irq_level = 0u;
    state_.stopped = false;
    state_.exception_taken = false;
    missed_pcs_.clear();
}

int RecompCpu::execute_cycles(int cycles, IM68kBus& bus) {
    if (cycles <= 0) return 0;
    state_.cycles_left = cycles;

    while (state_.cycles_left > 0) {
        if (state_.irq_level != 0u) {
            ops::service_pending_interrupt(state_, bus);
            if (state_.cycles_left <= 0) break;
        }

        if (state_.stopped) {
            state_.cycles_left = 0;
            break;
        }

        const uint32_t cur_pc = state_.pc & 0xFFFFFFu;
        const RecompFn fn = lookup(cur_pc);
        if (fn != nullptr) {
            fn(state_, bus);
        } else {
            if (record_misses_) {
                missed_pcs_.insert(cur_pc);
            }
            if (fallback_) {
                const int used = fallback_(state_, bus);
                state_.fallback_insns++;
                state_.cycles_left -= (used > 0 ? used : 4);
            } else {
                // No fallback installed: raise illegal instruction exception cleanly
                ops::raise_exception(state_, bus, 4u, cur_pc, 34);
                break;
            }
        }
    }

    return cycles - state_.cycles_left;
}

bool RecompCpu::write_miss_trace(const std::filesystem::path& path) const {
    std::vector<uint32_t> sorted(missed_pcs_.begin(), missed_pcs_.end());
    std::sort(sorted.begin(), sorted.end());

    std::ofstream f(path);
    if (!f) return false;
    f << "# ddp2_native unlifted fallback PCs (pass to ddp2_recomp --trace)\n";
    f << "# Unique Missed PCs: " << sorted.size() << "\n";
    char buf[32];
    for (uint32_t pc : sorted) {
        std::snprintf(buf, sizeof(buf), "0x%06X\n", pc);
        f << buf;
    }
    return f.good();
}

} // namespace ddp2::recomp
