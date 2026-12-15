#include "svpi_draft_publication.hpp"

#include "svpi_strict_validation_message.hpp"
#include "validation_error_text.hpp"

#include "svp/package/svpi_writer.hpp"

#include <system_error>

namespace svp::builder {
namespace {

// The sidecar a publication with media puts back when the media cannot be
// moved.
constexpr const char* kPreviousSvpiFileName = ".previous.svpi";

bool replace_file(const std::filesystem::path& file, const std::filesystem::path& destination) {
  std::error_code error;
  std::filesystem::rename(file, destination, error);
  return !error;
}

// Replaces the sidecar and the media, or neither. The sidecar moves first and
// is the one put back when the media cannot follow, because a copy of it is
// far smaller than a copy of the media.
bool replace_sidecar_and_media(const std::filesystem::path& draft,
                               const std::filesystem::path& output,
                               const SvpiCompanionMedia& media,
                               const std::filesystem::path& draft_directory) {
  const auto previous = draft_directory / kPreviousSvpiFileName;
  std::error_code error;
  const bool replaces_sidecar = std::filesystem::exists(output, error);
  if (error) return false;
  if (replaces_sidecar) {
    std::filesystem::copy_file(output, previous, error);
    if (error) return false;
  }
  if (!replace_file(draft, output)) return false;
  if (replace_file(media.staged, media.destination)) return true;
  if (replaces_sidecar) {
    (void)replace_file(previous, output);
  } else {
    std::filesystem::remove(output, error);
  }
  return false;
}

}  // namespace

SvpiPublication publish_validated_svpi(
    const std::filesystem::path& output,
    const std::filesystem::path& staging_dir,
    const nlohmann::json& manifest,
    const svp::package::MediaBindingDocument& binding_doc,
    const svp::validation::SvpiValidatorOptions& validator_options,
    const std::function<void()>& on_draft_written,
    const std::optional<SvpiCompanionMedia>& media) {
  SvpiPublication publication;
  SvpiDraftDirectory directory;
  const bool prepared = directory.create_beside(output);
  const auto draft = directory.path() / kSvpiDraftFileName;
  if (!prepared ||
      !svp::package::write_svpi_package(draft, staging_dir, manifest, binding_doc)) {
    publication.error_message = "failed to write SVPI package";
    return publication;
  }
  if (on_draft_written) {
    on_draft_written();
  }

  const auto report = svp::validation::validate_svpi_package(draft, validator_options);
  publication.validation_status = svp::validation::to_string(report.status);
  if (svp::validation::exit_code(report) != 0) {
    publication.outcome = SvpiPublicationOutcome::invalid;
    publication.validation_errors = report.errors;
    publication.error_message = std::string{kSvpiFailedStrictValidation} +
                                validation_errors_text(publication.validation_errors);
    return publication;
  }
  if (!(media ? replace_sidecar_and_media(draft, output, *media, directory.path())
              : replace_file(draft, output))) {
    publication.outcome = SvpiPublicationOutcome::not_moved;
    publication.error_message = media ? "failed to move the validated SVPI and its media into place"
                                      : "failed to move the validated SVPI into place";
    return publication;
  }
  publication.outcome = SvpiPublicationOutcome::published;
  return publication;
}

}  // namespace svp::builder
