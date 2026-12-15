#include "embedded_sidecar_copy.hpp"

#include "svp/package/embedded_svpi.hpp"
#include "svp/package/package_probe.hpp"
#include "temporary_path.hpp"

#include <stdexcept>

namespace svp::validation {

std::optional<TemporaryFile> copy_of_embedded_sidecar(const std::filesystem::path& package_path) {
  const auto probe = svp::package::probe_package(package_path);
  if (probe.has_svpi_extension || !probe.iso_bmff.signature_present) {
    return std::nullopt;
  }
  TemporaryFile copy{unique_temporary_path("svp-validator-sidecar-", ".svpi")};
  const auto extracted =
      svp::package::extract_embedded_svpi(package_path, copy.path(), /*overwrite_output=*/true);
  if (!extracted.success) {
    throw std::runtime_error("the embedded SVPI could not be read: " + extracted.error_message);
  }
  return copy;
}

}  // namespace svp::validation
