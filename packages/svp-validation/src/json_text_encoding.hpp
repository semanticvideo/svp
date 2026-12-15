#pragma once

#include <nlohmann/json.hpp>

namespace svp::validation {

// Replaces every invalid UTF-8 sequence in the strings of `json`, at any depth
// and in object keys, with U+FFFD. A finding quotes what a package holds, and
// SQLite text, ZIP entry names and media brands can be any bytes, while JSON
// text is UTF-8 (RFC 8259 section 8.1) and serializing anything else throws.
// The reports' to_json apply this last, so a report serializes wherever it is
// written.
void make_text_valid_utf8(nlohmann::json& json);

}  // namespace svp::validation
