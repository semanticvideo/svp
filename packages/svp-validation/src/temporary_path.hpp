#pragma once

#include <filesystem>
#include <string_view>

namespace svp::validation {

// A path in the system temporary directory that no file has yet: the prefix,
// a random part, and the extension (with its dot). Throws when no free name
// is found.
[[nodiscard]] std::filesystem::path unique_temporary_path(std::string_view name_prefix,
                                                          std::string_view extension);

}  // namespace svp::validation
