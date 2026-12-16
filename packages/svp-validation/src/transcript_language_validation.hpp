#pragma once

// The transcript language checks (RC2 §11.2 and §23 rules 15 to 17), from the
// package's own records: the language object, the transcript's status, its
// word count and its speech regions.

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// Reports a package without transcript/transcript.json as nothing here: the
// layout checks own that. A transcript that does not state its asr_status is
// checked only for what it says about itself, never as if it had completed.
void add_transcript_language_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const std::filesystem::path& package_path,
                                      const svp::package::PackageLayout& layout);

}  // namespace svp::validation
