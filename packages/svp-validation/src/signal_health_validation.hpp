#pragma once

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// RC2 §23.9: media/audio/signal_health.jsonl and signal_health_summary.json
// have the shape of their schemas, cover the recorded original audio streams,
// name a processor record, and agree with each other.
void add_signal_health_findings(ValidationReport& report,
                                const ValidationCodeRegistry& registry,
                                const std::filesystem::path& package_path,
                                const svp::package::PackageLayout& layout,
                                const std::filesystem::path& schema_root);

}  // namespace svp::validation
