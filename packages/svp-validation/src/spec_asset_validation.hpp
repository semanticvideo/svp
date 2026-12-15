#pragma once

// Whether every registry and schema the validators read (spec_assets.hpp) is
// installed and parses. An incomplete installation says nothing about the
// package, so it makes the report unreadable instead of the package invalid.

#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// Adds one finding per asset that is missing or is not JSON and marks the
// report unreadable when there is one. False when there is.
[[nodiscard]] bool add_spec_asset_findings(ValidationReport& report,
                                           const ValidationCodeRegistry& registry,
                                           const std::filesystem::path& registry_root,
                                           const std::filesystem::path& schema_root);

}  // namespace svp::validation
