#pragma once

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace svp::audio {

// Whether a planned package path is relative and cannot climb out of the
// staging root.
[[nodiscard]] bool is_safe_output_ref(const std::string& output_ref);

[[nodiscard]] std::filesystem::path staged_path_for_ref(
    const std::filesystem::path& staging_root, const std::string& output_ref);

void write_json_file(const std::filesystem::path& path, const nlohmann::json& value);

void write_jsonl_file(const std::filesystem::path& path,
                      const std::vector<nlohmann::json>& records);

}  // namespace svp::audio
