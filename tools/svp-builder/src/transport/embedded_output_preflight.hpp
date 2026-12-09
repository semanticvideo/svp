#pragma once

// Checks, before any analysis, that an embedded SVPI build can write its
// output at all, with the same checks the embedding applies at the end
// (embed_svpi_transport): the source must be an ISO BMFF container family
// SVPI embedding supports, and the output must keep that family's suffix
// (transport_output_policy.hpp). A build that fails them would otherwise
// analyze the whole source first.

#include <filesystem>
#include <optional>
#include <string>

namespace svp::builder::detail {

// Why an embedded SVPI build of `source_path` cannot write `output_path`;
// nullopt when it can. `source_path` is the media the build reads (after any
// --max-resolution resize).
[[nodiscard]] std::optional<std::string> embedded_output_refusal(
    const std::filesystem::path& source_path, const std::filesystem::path& output_path);

}  // namespace svp::builder::detail
