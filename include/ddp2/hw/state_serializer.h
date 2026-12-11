#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ddp2::hw {

/// Bounds-safe little-endian binary serializer for deterministic full-machine savestates.
class StateWriter {
public:
    explicit StateWriter(std::vector<uint8_t>& buf) : buf_(buf) {}

    void write_bytes(const void* ptr, size_t len) {
        const auto* p = static_cast<const uint8_t*>(ptr);
        buf_.insert(buf_.end(), p, p + len);
    }

    template <typename T>
    void write_pod(const T& val) {
        static_assert(std::is_trivially_copyable_v<T>);
        write_bytes(&val, sizeof(T));
    }

    template <typename T, size_t N>
    void write_array(const std::array<T, N>& arr) {
        static_assert(std::is_trivially_copyable_v<T>);
        write_bytes(arr.data(), arr.size() * sizeof(T));
    }

private:
    std::vector<uint8_t>& buf_;
};

class StateReader {
public:
    StateReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool ok() const { return ok_; }
    size_t remaining() const { return (pos_ <= size_) ? (size_ - pos_) : 0u; }

    bool read_bytes(void* dst, size_t len) {
        if (!ok_ || pos_ + len > size_) {
            ok_ = false;
            return false;
        }
        std::memcpy(dst, data_ + pos_, len);
        pos_ += len;
        return true;
    }

    template <typename T>
    bool read_pod(T& val) {
        static_assert(std::is_trivially_copyable_v<T>);
        return read_bytes(&val, sizeof(T));
    }

    template <typename T, size_t N>
    bool read_array(std::array<T, N>& arr) {
        static_assert(std::is_trivially_copyable_v<T>);
        return read_bytes(arr.data(), arr.size() * sizeof(T));
    }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
    bool ok_ = true;
};

} // namespace ddp2::hw
