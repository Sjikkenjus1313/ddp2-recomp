#include "ddp2/hw/igs027a_prot.h"
#include "ddp2/hw/state_serializer.h"

#include <algorithm>
#include <cstring>

namespace ddp2::hw {

namespace {

inline uint32_t rd_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline void wr_le16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

inline void wr_le32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

} // namespace

Igs027aProt::Igs027aProt() : cpu_(this) {
    internal_rom_.assign(0x4000, 0);
    external_rom_.assign(0x400000 / 4, 0);
    reset();
}

void Igs027aProt::decrypt_ddp2_external_rom(std::vector<uint32_t>& ext_rom_words) {
    // Exact MAME `pgm_ddp2_decrypt` operating on 16-bit LE words over first 0x200000 bytes
    auto* words16 = reinterpret_cast<uint16_t*>(ext_rom_words.data());
    const uint32_t num_words16 = static_cast<uint32_t>(std::min<size_t>(ext_rom_words.size() * 2, 0x200000 / 2));

    for (uint32_t i = 0; i < num_words16; ++i) {
        uint16_t x = words16[i];
        if ((i & 0x000480u) != 0x000080u) x ^= 0x0001u; // IGS27_CRYPT1_ALT2
        if ((i & 0x000042u) != 0x000042u) x ^= 0x0008u; // IGS27_CRYPT4_ALT
        if ((i & 0x008100u) == 0x008000u) x ^= 0x0010u; // IGS27_CRYPT5
        if ((i & 0x002004u) != 0x000004u) x ^= 0x0020u; // IGS27_CRYPT6
        if ((i & 0x001800u) != 0x000000u) x ^= 0x0040u; // IGS27_CRYPT7_ALT
        if ((i & 0x000820u) == 0x000820u) x ^= 0x0080u; // IGS27_CRYPT8_ALT
        words16[i] = x;
    }
}

void Igs027aProt::load_roms(const std::vector<uint8_t>& internal_rom,
                            const std::vector<uint8_t>& external_rom_encrypted) {
    internal_rom_.assign(0x4000, 0);
    if (!internal_rom.empty()) {
        std::memcpy(internal_rom_.data(), internal_rom.data(),
                    std::min<size_t>(internal_rom.size(), internal_rom_.size()));
    }

    external_rom_.assign(0x400000 / 4, 0);
    if (!external_rom_encrypted.empty()) {
        const size_t nbytes = std::min<size_t>(external_rom_encrypted.size(), external_rom_.size() * 4);
        for (size_t i = 0; i + 3 < nbytes; i += 4) {
            external_rom_[i / 4] = rd_le32(external_rom_encrypted.data() + i);
        }
    }

    decrypt_ddp2_external_rom(external_rom_);
    reset();
}

void Igs027aProt::reset() {
    scratch_ram_.fill(0);
    arm_ram_.fill(0);
    shareram_.fill(0);
    xor_ram_.fill(0);
    xor_table_.fill(0);
    latch_68k_to_arm_ = 0;
    latch_arm_to_68k_ = 0;
    fiq_count_ = 0;
    xor_writes_ = 0;
    cpu_.reset();
}

void Igs027aProt::run_cycles(int cycles) {
    cpu_.run(cycles);
}

// ============================================================================
// 68000 Bus Interface (Big-Endian 16-bit Words)
// ============================================================================

uint16_t Igs027aProt::m68k_shareram_read16(uint32_t offset) {
    // MAME: share16[BYTE_XOR_LE(word_offset)] — on little-endian hosts BYTE_XOR_LE is a no-op,
    // so even 68K words map to the low 16 bits of each 32-bit LE ARM7 word and odd words to high 16 bits.
    const uint32_t word_off = (offset >> 1) & 0x7FFFu;
    const uint32_t dword_idx = word_off >> 1;
    const uint32_t val32 = shareram_[dword_idx];
    return ((word_off & 1u) == 0u)
        ? static_cast<uint16_t>(val32 & 0xFFFFu)
        : static_cast<uint16_t>(val32 >> 16);
}

void Igs027aProt::m68k_shareram_write16(uint32_t offset, uint16_t data, uint16_t mask) {
    const uint32_t word_off = (offset >> 1) & 0x7FFFu;
    const uint32_t dword_idx = word_off >> 1;
    uint32_t& slot = shareram_[dword_idx];
    if ((word_off & 1u) == 0u) {
        const uint32_t m32 = static_cast<uint32_t>(mask);
        slot = (slot & ~m32) | (static_cast<uint32_t>(data) & m32);
    } else {
        const uint32_t m32 = static_cast<uint32_t>(mask) << 16;
        slot = (slot & ~m32) | ((static_cast<uint32_t>(data) << 16) & m32);
    }
}

uint16_t Igs027aProt::m68k_latch_read16() {
    return static_cast<uint16_t>(latch_arm_to_68k_ & 0xFFFFu);
}

void Igs027aProt::m68k_latch_write16(uint16_t data, uint16_t mask) {
    const uint32_t m32 = mask;
    latch_68k_to_arm_ = (latch_68k_to_arm_ & ~m32) | (static_cast<uint32_t>(data) & m32);
    cpu_.set_fiq(true);
    fiq_count_++;
}

// ============================================================================
// ARM7 Bus Interface (32-bit Little-Endian, _55857F_arm7_map)
// ============================================================================

uint32_t Igs027aProt::arm_read32(uint32_t addr) {
    const uint32_t a = addr & ~3u;
    if (a < 0x00004000u) {
        return rd_le32(internal_rom_.data() + a);
    }
    if (a >= 0x08000000u && a < 0x08400000u) {
        const uint32_t word_idx = (a - 0x08000000u) >> 2;
        return external_rom_[word_idx] ^ xor_table_[word_idx & 0xFFu];
    }
    if (a >= 0x10000000u && a < 0x10000400u) {
        return rd_le32(scratch_ram_.data() + (a - 0x10000000u));
    }
    if (a >= 0x18000000u && a < 0x18010000u) {
        return rd_le32(arm_ram_.data() + (a - 0x18000000u));
    }
    if (a == 0x38000000u) {
        cpu_.set_fiq(false);
        return latch_68k_to_arm_;
    }
    if (a >= 0x48000000u && a < 0x48010000u) {
        return shareram_[(a - 0x48000000u) >> 2];
    }
    if (a >= 0x50000000u && a < 0x50000400u) {
        return rd_le32(xor_ram_.data() + (a - 0x50000000u));
    }
    return 0;
}

uint16_t Igs027aProt::arm_read16(uint32_t addr) {
    const uint32_t w = arm_read32(addr & ~3u);
    return static_cast<uint16_t>((w >> ((addr & 2u) * 8u)) & 0xFFFFu);
}

uint8_t Igs027aProt::arm_read8(uint32_t addr) {
    const uint32_t w = arm_read32(addr & ~3u);
    return static_cast<uint8_t>((w >> ((addr & 3u) * 8u)) & 0xFFu);
}

void Igs027aProt::arm_write32(uint32_t addr, uint32_t val) {
    const uint32_t a = addr & ~3u;
    if (a >= 0x10000000u && a < 0x10000400u) {
        wr_le32(scratch_ram_.data() + (a - 0x10000000u), val);
    } else if (a >= 0x18000000u && a < 0x18010000u) {
        wr_le32(arm_ram_.data() + (a - 0x18000000u), val);
    } else if (a == 0x38000000u) {
        latch_arm_to_68k_ = val;
    } else if (a >= 0x48000000u && a < 0x48010000u) {
        shareram_[(a - 0x48000000u) >> 2] = val;
    } else if (a >= 0x50000000u && a < 0x50000400u) {
        const uint32_t off = a - 0x50000000u;
        wr_le32(xor_ram_.data() + off, val);
        const uint8_t b = static_cast<uint8_t>(val & 0xFFu);
        xor_table_[off >> 2] = (static_cast<uint32_t>(b) << 24) | (static_cast<uint32_t>(b) << 8);
        xor_writes_++;
    }
}

void Igs027aProt::arm_write16(uint32_t addr, uint16_t val) {
    const uint32_t a = addr & ~1u;
    if (a >= 0x10000000u && a < 0x10000400u) {
        wr_le16(scratch_ram_.data() + (a - 0x10000000u), val);
    } else if (a >= 0x18000000u && a < 0x18010000u) {
        wr_le16(arm_ram_.data() + (a - 0x18000000u), val);
    } else if (a >= 0x48000000u && a < 0x48010000u) {
        uint32_t& slot = shareram_[(a - 0x48000000u) >> 2];
        const unsigned shift = (a & 2u) * 8u;
        slot = (slot & ~(0xFFFFu << shift)) | (static_cast<uint32_t>(val) << shift);
    } else if (a >= 0x50000000u && a < 0x50000400u) {
        const uint32_t off = a - 0x50000000u;
        wr_le16(xor_ram_.data() + off, val);
        if ((off & 3u) == 0u) {
            const uint8_t b = static_cast<uint8_t>(val & 0xFFu);
            xor_table_[off >> 2] = (static_cast<uint32_t>(b) << 24) | (static_cast<uint32_t>(b) << 8);
            xor_writes_++;
        }
    } else if (a == 0x38000000u) {
        latch_arm_to_68k_ = (latch_arm_to_68k_ & ~0xFFFFu) | val;
    }
}

void Igs027aProt::arm_write8(uint32_t addr, uint8_t val) {
    if (addr >= 0x10000000u && addr < 0x10000400u) {
        scratch_ram_[addr - 0x10000000u] = val;
    } else if (addr >= 0x18000000u && addr < 0x18010000u) {
        arm_ram_[addr - 0x18000000u] = val;
    } else if (addr >= 0x48000000u && addr < 0x48010000u) {
        uint32_t& slot = shareram_[(addr - 0x48000000u) >> 2];
        const unsigned shift = (addr & 3u) * 8u;
        slot = (slot & ~(0xFFu << shift)) | (static_cast<uint32_t>(val) << shift);
    } else if (addr >= 0x50000000u && addr < 0x50000400u) {
        const uint32_t off = addr - 0x50000000u;
        xor_ram_[off] = val;
        if ((off & 3u) == 0u) {
            xor_table_[off >> 2] = (static_cast<uint32_t>(val) << 24) | (static_cast<uint32_t>(val) << 8);
            xor_writes_++;
        }
    } else if (addr == 0x38000000u) {
        latch_arm_to_68k_ = (latch_arm_to_68k_ & ~0xFFu) | val;
    }
}

void Igs027aProt::save_state(StateWriter& w) const {
    cpu_.save_state(w);
    w.write_array(scratch_ram_);
    w.write_array(arm_ram_);
    w.write_array(shareram_);
    w.write_array(xor_ram_);
    w.write_array(xor_table_);
    w.write_pod(latch_68k_to_arm_);
    w.write_pod(latch_arm_to_68k_);
    w.write_pod(fiq_count_);
    w.write_pod(xor_writes_);
}

bool Igs027aProt::load_state(StateReader& r) {
    if (!cpu_.load_state(r)) return false;
    r.read_array(scratch_ram_);
    r.read_array(arm_ram_);
    r.read_array(shareram_);
    r.read_array(xor_ram_);
    r.read_array(xor_table_);
    r.read_pod(latch_68k_to_arm_);
    r.read_pod(latch_arm_to_68k_);
    r.read_pod(fiq_count_);
    r.read_pod(xor_writes_);
    return r.ok();
}

} // namespace ddp2::hw
