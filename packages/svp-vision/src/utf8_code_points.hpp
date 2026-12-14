#pragma once

// UTF-8 to and from Unicode code points, for the text contract's tokenizer
// (RFC 3629).

#include <cstddef>
#include <string>
#include <string_view>

namespace svp::vision::detail {

// Decoding substitutes this for a byte that does not start a well-formed
// sequence.
inline constexpr char32_t kReplacementCharacter = 0xFFFD;

// The next code point of `utf8` at `index`, advancing `index`. A byte that
// does not start a well-formed sequence (no overlong forms, no surrogates,
// nothing past U+10FFFF) decodes to kReplacementCharacter and advances one
// byte.
[[nodiscard]] char32_t decode_utf8_code_point(std::string_view utf8, std::size_t& index);

// Appends one code point as UTF-8.
void append_utf8(std::string& out, char32_t code_point);

}  // namespace svp::vision::detail
