#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace ddp2 {

/// IEEE 802.3 CRC32 (polynomial 0xEDB88320, standard ZIP / MAME CRC32).
uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t size);
uint32_t crc32_compute(const uint8_t* data, size_t size);

/// Format a 32-bit CRC as lowercase 8-character hex (e.g. "5a9ea040").
std::string crc32_to_hex(uint32_t crc);

} // namespace ddp2
