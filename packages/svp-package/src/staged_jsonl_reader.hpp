#pragma once

// Strict reading of a committed staging JSONL file for index rows that must
// not silently lose a record.

#include <nlohmann/json.hpp>

#include <filesystem>
#include <vector>

namespace svp::package {

// Every nonempty line of `path` as a JSON object, in file order. An absent
// file has no records. Throws std::runtime_error, naming the file and line,
// when a line is not a JSON object or the file cannot be read.
[[nodiscard]] std::vector<nlohmann::json> read_staged_jsonl(const std::filesystem::path& path);

}  // namespace svp::package
