#include "svp/models/cache.hpp"

#include "svp/models/manifest.hpp"

#include <cstdlib>
#include <string>
#include <string_view>

namespace svp::models {
namespace {

constexpr std::string_view kManifestFileName = "model.svpmodel.json";

std::filesystem::path home_directory() {
  if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home);
  }

#if defined(_WIN32)
  if (const char* profile = std::getenv("USERPROFILE");
      profile != nullptr && profile[0] != '\0') {
    return std::filesystem::path(profile);
  }
#endif

  return {};
}

}  // namespace

std::filesystem::path default_cache_root() {
  if (const char* override_root = std::getenv("SVP_CACHE_DIR");
      override_root != nullptr && override_root[0] != '\0') {
    return std::filesystem::path(override_root);
  }

#if defined(_WIN32)
  if (const char* local_app_data = std::getenv("LOCALAPPDATA");
      local_app_data != nullptr && local_app_data[0] != '\0') {
    return std::filesystem::path(local_app_data) / "SVP" / "Cache" / "v1";
  }
  return home_directory() / "AppData" / "Local" / "SVP" / "Cache" / "v1";
#elif defined(__APPLE__)
  return home_directory() / "Library" / "Caches" / "org.svp" / "cache" / "v1";
#else
  if (const char* xdg_cache_home = std::getenv("XDG_CACHE_HOME");
      xdg_cache_home != nullptr && xdg_cache_home[0] != '\0') {
    return std::filesystem::path(xdg_cache_home) / "svp" / "v1";
  }
  return home_directory() / ".cache" / "svp" / "v1";
#endif
}

std::filesystem::path model_cache_root() {
  if (const char* override_root = std::getenv("SVP_MODEL_CACHE_DIR");
      override_root != nullptr && override_root[0] != '\0') {
    return std::filesystem::path(override_root);
  }
  if (const char* cache_override = std::getenv("SVP_CACHE_DIR");
      cache_override != nullptr && cache_override[0] != '\0') {
    return std::filesystem::path(cache_override) / "models";
  }

#if defined(__APPLE__)
  return home_directory() / "Library" / "Application Support" / "SVP" /
         "Models" / "v1";
#else
  return default_cache_root() / "models";
#endif
}

std::optional<std::filesystem::path> find_model_bundle_dir(
    const std::filesystem::path& cache_root, const std::string& model_id) {
  if (cache_root.empty() || !std::filesystem::exists(cache_root)) {
    return std::nullopt;
  }
  const std::filesystem::path model_dir = cache_root / model_id;
  if (std::filesystem::exists(model_dir / kManifestFileName)) {
    return model_dir;
  }
  for (const auto& entry : std::filesystem::directory_iterator(cache_root)) {
    if (!entry.is_directory()) continue;
    const std::filesystem::path manifest_path = entry.path() / kManifestFileName;
    if (!std::filesystem::exists(manifest_path)) continue;
    try {
      if (load_model_bundle_manifest(manifest_path).model_id == model_id) {
        return entry.path();
      }
    } catch (...) {
      // A directory whose manifest does not load is not this model's bundle.
    }
  }
  return std::nullopt;
}

}  // namespace svp::models
