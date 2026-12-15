#include "utf8_code_points.hpp"

#include <cstdint>

namespace svp::vision::detail {
namespace {

constexpr char32_t kLastCodePoint = 0x10FFFF;

}  // namespace

char32_t decode_utf8_code_point(std::string_view utf8, std::size_t& index) {
  const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(utf8[at]); };
  const std::uint8_t lead = byte(index);
  std::size_t length = 0;
  char32_t value = 0;
  char32_t minimum = 0;
  if (lead < 0x80) {
    ++index;
    return lead;
  } else if ((lead & 0xE0) == 0xC0) {
    length = 2;
    value = lead & 0x1F;
    minimum = 0x80;
  } else if ((lead & 0xF0) == 0xE0) {
    length = 3;
    value = lead & 0x0F;
    minimum = 0x800;
  } else if ((lead & 0xF8) == 0xF0) {
    length = 4;
    value = lead & 0x07;
    minimum = 0x10000;
  } else {
    ++index;
    return kReplacementCharacter;
  }
  if (index + length > utf8.size()) {
    ++index;
    return kReplacementCharacter;
  }
  for (std::size_t offset = 1; offset < length; ++offset) {
    const std::uint8_t continuation = byte(index + offset);
    if ((continuation & 0xC0) != 0x80) {
      ++index;
      return kReplacementCharacter;
    }
    value = (value << 6) | (continuation & 0x3F);
  }
  if (value < minimum || value > kLastCodePoint || (value >= 0xD800 && value <= 0xDFFF)) {
    ++index;
    return kReplacementCharacter;
  }
  index += length;
  return value;
}

void append_utf8(std::string& out, char32_t code_point) {
  if (code_point < 0x80) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

}  // namespace svp::vision::detail
