#include "spec_asset_validation.hpp"

#include "spec_assets.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

std::filesystem::path asset_path_for(const SpecAsset& asset,
                                     const std::filesystem::path& registry_root,
                                     const std::filesystem::path& schema_root) {
  switch (asset.kind) {
    case SpecAssetKind::registry:
      return registry_root / std::string{asset.relative_path};
    case SpecAssetKind::schema:
      return schema_root / std::string{asset.relative_path};
  }

  return registry_root / std::string{asset.relative_path};
}

std::string_view unreadable_code_for(SpecAssetKind kind) noexcept {
  switch (kind) {
    case SpecAssetKind::registry:
      return kTempCodeRegistryUnreadable;
    case SpecAssetKind::schema:
      return kTempCodeSchemaUnreadable;
  }

  return kTempCodeRegistryUnreadable;
}

std::string_view invalid_code_for(SpecAssetKind kind) noexcept {
  switch (kind) {
    case SpecAssetKind::registry:
      return kTempCodeRegistryInvalid;
    case SpecAssetKind::schema:
      return kTempCodeSchemaInvalid;
  }

  return kTempCodeRegistryInvalid;
}

}  // namespace

bool add_spec_asset_findings(ValidationReport& report,
                             const ValidationCodeRegistry& registry,
                             const std::filesystem::path& registry_root,
                             const std::filesystem::path& schema_root) {
  bool assets_loaded = true;
  for (const auto& asset : required_rc2_spec_assets()) {
    const auto asset_path = asset_path_for(asset, registry_root, schema_root);
    try {
      load_json_spec_asset(asset_path);
    } catch (const nlohmann::json::exception& error) {
      add_finding(report, make_finding(registry, invalid_code_for(asset.kind),
                                       asset_path.string(), error.what()));
      assets_loaded = false;
    } catch (const std::exception& error) {
      add_finding(report, make_finding(registry, unreadable_code_for(asset.kind),
                                       asset_path.string(), error.what()));
      assets_loaded = false;
    }
  }

  if (!assets_loaded) {
    report.status = ValidationStatus::unreadable;
    report.core_status = ValidationStatus::unreadable;
  }

  return assets_loaded;
}

}  // namespace svp::validation
