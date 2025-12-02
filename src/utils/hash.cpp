#include <cstdint>
#include <cstddef>

uint32_t calculate_hash(const uint8_t* data, size_t size) {
    uint32_t hash = 0;
    for (size_t i = 0; i < size; ++i) {
        hash = (hash * 31) + data[i];
    }
    return hash;
}