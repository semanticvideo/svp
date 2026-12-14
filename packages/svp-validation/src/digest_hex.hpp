#pragma once

// Lowercase hexadecimal text of a 32-byte BLAKE3 digest, the form embedding
// digest fields use (RC2 §16.2.1 item 4).

#include <array>
#include <cstdint>
#include <string>

namespace svp::validation {

[[nodiscard]] inline std::string digest_hex(const std::array<std::uint8_t, 32>& digest) {
  static constexpr char kHexDigits[] = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (const auto byte : digest) {
    text.push_back(kHexDigits[byte >> 4]);
    text.push_back(kHexDigits[byte & 0x0f]);
  }
  return text;
}

}  // namespace svp::validation
