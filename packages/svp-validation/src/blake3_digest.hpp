#pragma once

// The 32-byte BLAKE3 digest of bytes in memory.

#include <blake3.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace svp::validation {

[[nodiscard]] inline std::array<std::uint8_t, 32> blake3_of(std::span<const std::byte> bytes) {
  blake3_hasher hasher;
  blake3_hasher_init(&hasher);
  blake3_hasher_update(&hasher, bytes.data(), bytes.size());
  std::array<std::uint8_t, 32> digest{};
  blake3_hasher_finalize(&hasher, digest.data(), digest.size());
  return digest;
}

}  // namespace svp::validation
