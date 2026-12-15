#pragma once

// The one way an SVPI reaches its destination: interlace create, extract and
// complete-identity all publish through a private draft that passed strict
// validation (RC2 §20.5.1).

#include "svp/package/media_binding.hpp"
#include "svp/validation/report.hpp"
#include "svp/validation/svpi_validator.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

// The draft is this file in a folder of this name plus a unique suffix,
// beside the destination. It keeps the .svpi extension the validator reads
// the format from, so anything that collects sidecars from a folder skips
// folders with this prefix.
inline constexpr std::string_view kSvpiDraftDirectoryPrefix = ".svpi-draft-";
inline constexpr std::string_view kSvpiDraftFileName = ".draft.svpi";

enum class SvpiPublicationOutcome {
  published,
  // The draft could not be written.
  not_written,
  // The draft failed strict validation.
  invalid,
  // The validated draft could not be moved over the destination.
  not_moved,
};

struct SvpiPublication {
  SvpiPublicationOutcome outcome = SvpiPublicationOutcome::not_written;
  // Why nothing was published, the validation errors included; empty when
  // the sidecar was published.
  std::string error_message;
  // The draft's validation status; empty when it was not written.
  std::string validation_status;
  // The error findings of an invalid draft.
  std::vector<svp::validation::ValidationFinding> validation_errors;
};

// Writes the sidecar as a draft, calls `on_draft_written`, validates the
// draft, and renames it over `output` only when it is strictly valid. Any
// other outcome discards the draft and leaves `output` as it was.
[[nodiscard]] SvpiPublication publish_validated_svpi(
    const std::filesystem::path& output,
    const std::filesystem::path& staging_dir,
    const nlohmann::json& manifest,
    const svp::package::MediaBindingDocument& binding_doc,
    const svp::validation::SvpiValidatorOptions& validator_options,
    const std::function<void()>& on_draft_written = {});

}  // namespace svp::builder
