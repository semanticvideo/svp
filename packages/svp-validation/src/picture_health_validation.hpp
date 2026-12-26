#pragma once

// RC2 §23.10: the picture health spans and summary of media/video/ (§10.8).

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>
#include <nlohmann/json_fwd.hpp>

namespace svp::validation {

void add_picture_health_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const nlohmann::json& span_schema,
                                 const nlohmann::json& summary_schema);

}  // namespace svp::validation
