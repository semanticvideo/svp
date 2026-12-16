#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace svp::media {

// `path` as one shell word.
[[nodiscard]] std::string shell_quote(const std::filesystem::path& path);

// What a shell command writes to standard output. Throws, naming `tool`, when
// the command can't run or exits non-zero.
[[nodiscard]] std::string read_command_output(const std::string& command,
                                              std::string_view tool);

}  // namespace svp::media
