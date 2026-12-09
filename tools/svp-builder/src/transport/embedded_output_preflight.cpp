#include "embedded_output_preflight.hpp"

#include "transport_output_policy.hpp"

#include "svp/package/iso_bmff_container.hpp"

#include <system_error>

namespace svp::builder::detail {

std::optional<std::string> embedded_output_refusal(const std::filesystem::path& source_path,
                                                   const std::filesystem::path& output_path) {
  std::error_code error;
  if (!std::filesystem::exists(source_path, error)) {
    return std::nullopt;  // the build reports a missing source, as for every format
  }
  const svp::package::IsoBmffContainerInfo container =
      svp::package::inspect_iso_bmff_container(source_path);
  if (!container.structure_valid || !container.supported) {
    return source_path.string() + " cannot carry an embedded SVPI: " + container.diagnostic +
           " Build an SVPI sidecar with --output-format svpi instead.";
  }
  std::string error_message;
  if (!transport_output_path_matches_container(output_path, container.kind, error_message)) {
    return error_message;
  }
  return std::nullopt;
}

}  // namespace svp::builder::detail
