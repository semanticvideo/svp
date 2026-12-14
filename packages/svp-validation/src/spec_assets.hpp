#pragma once

#include <filesystem>
#include <span>
#include <string_view>

namespace svp::validation {

enum class SpecAssetKind {
  registry,
  schema,
};

// The reference model set: the source of truth for embedding contracts
// (RC2 §5.10, §16.1 rule 3).
inline constexpr std::string_view kReferenceModelSetAsset = "reference-model-set.json";

struct SpecAsset {
  std::string_view relative_path;
  SpecAssetKind kind = SpecAssetKind::registry;
};

[[nodiscard]] std::span<const SpecAsset> required_rc2_spec_assets() noexcept;
void load_json_spec_asset(const std::filesystem::path& path);

}  // namespace svp::validation
