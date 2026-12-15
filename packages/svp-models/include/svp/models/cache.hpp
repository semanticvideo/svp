#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace svp::models {

[[nodiscard]] std::filesystem::path default_cache_root();
[[nodiscard]] std::filesystem::path model_cache_root();

// The bundle directory of `model_id` in `cache_root`: <cache_root>/<model_id>
// when it holds a manifest, otherwise the directory whose manifest names the
// model; nullopt when there is neither. The bundle is not verified here.
[[nodiscard]] std::optional<std::filesystem::path> find_model_bundle_dir(
    const std::filesystem::path& cache_root, const std::string& model_id);

}  // namespace svp::models
