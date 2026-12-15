#pragma once

// A sidecar as a ZIP file of its own. Reading single entries works inside an
// ISO BMFF container too, but the checks that open the ZIP by path (block
// streams, the SQLite copy, face snapshots) need this.

#include "sqlite_index_access.hpp"

#include <filesystem>
#include <optional>

namespace svp::validation {

// A copy of the sidecar that the container at `package_path` embeds; empty
// for a plain .svpi, which needs none. Throws std::runtime_error when the
// sidecar cannot be read.
[[nodiscard]] std::optional<TemporaryFile> copy_of_embedded_sidecar(
    const std::filesystem::path& package_path);

}  // namespace svp::validation
