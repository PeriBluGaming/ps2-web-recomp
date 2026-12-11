#pragma once

// SHA-256 (FIPS 180-4), for telling revisions of a game's executables apart.

#include <cstddef>
#include <cstdint>
#include <string>

namespace ps2 {

class Sha256 {
public:
    Sha256();
    void update(const void *data, std::size_t size);
    // Lower-case hex digest; the object is spent afterwards.
    std::string hex();

private:
    void block(const std::uint8_t *p);
    std::uint32_t h_[8];
    std::uint8_t buffer_[64];
    std::size_t used_ = 0;
    std::uint64_t bytes_ = 0;
};

std::string sha256_hex(const void *data, std::size_t size);

}
