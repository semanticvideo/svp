#pragma once

// The build pipeline options interlace create runs with: the SVPI's build
// settings, a temporary .svp in staging_dir, and SVPI publication to the
// requested output. The progress sink is added by interlace create.

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/interlace.hpp"

#include <filesystem>

namespace svp::builder {

[[nodiscard]] BuildPipelineOptions interlace_pipeline_options(
    const InterlaceCreateOptions& options, const std::filesystem::path& staging_dir,
    const std::filesystem::path& temp_svp_path);

}  // namespace svp::builder
