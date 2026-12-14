#pragma once

// The interlace create options of one create-batch item, from the batch's
// options. The item's progress sink and distributed execution are added by
// the batch.

#include "svp/builder/interlace.hpp"
#include "svp/builder/interlace_batch.hpp"

#include <filesystem>
#include <string>

namespace svp::builder {

// An SVPI sidecar item written to svpi_output_path.
[[nodiscard]] InterlaceCreateOptions svpi_batch_item_options(
    const BatchCreateOptions& options, const std::filesystem::path& source_path,
    const std::filesystem::path& svpi_output_path, const std::string& staging_dir);

// An embedded SVPI item; the embedded transport build places the output.
[[nodiscard]] InterlaceCreateOptions embedded_batch_item_options(
    const BatchCreateOptions& options, const std::filesystem::path& source_path,
    const std::string& staging_dir);

}  // namespace svp::builder
