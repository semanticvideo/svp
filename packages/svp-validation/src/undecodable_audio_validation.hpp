#pragma once

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// RC2 §23.8: audio_absence.json lists the source audio streams the builder
// had no decoder for only when there are some. Each entry validates against
// undecodable-audio-stream.schema.json, and the list agrees with the streams
// the package says it extracted.
void add_undecodable_audio_findings(ValidationReport& report,
                                    const ValidationCodeRegistry& registry,
                                    const std::filesystem::path& package_path,
                                    const svp::package::PackageLayout& layout,
                                    const std::filesystem::path& schema_root);

}  // namespace svp::validation
