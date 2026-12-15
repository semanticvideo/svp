#include "svpi_draft_publication.hpp"

#include "svpi_strict_validation_message.hpp"
#include "validation_error_text.hpp"

#include "svp/exec/exit_cleanup.hpp"
#include "svp/package/svpi_writer.hpp"

#include <system_error>

#include <unistd.h>

namespace svp::builder {
namespace {

// A sidecar's private draft: an owner-only directory beside the destination,
// so the rename that publishes the draft stays on one filesystem and replaces
// the destination atomically (RC2 §20.5.1). The draft keeps the .svpi suffix
// the validator reads the format from.
class SvpiDraft {
 public:
  SvpiDraft() = default;
  SvpiDraft(const SvpiDraft&) = delete;
  SvpiDraft& operator=(const SvpiDraft&) = delete;
  ~SvpiDraft() { discard(); }

  bool prepare(const std::filesystem::path& output) {
    std::error_code error;
    const auto parent = std::filesystem::absolute(output, error).parent_path();
    if (error) return false;
    std::filesystem::create_directories(parent, error);
    if (error) return false;
    auto pattern =
        (parent / (std::string{kSvpiDraftDirectoryPrefix} + kMkdtempPlaceholder)).string();
    if (::mkdtemp(pattern.data()) == nullptr) return false;
    directory_ = pattern;
    svp::exec::register_exit_cleanup(directory_);
    path_ = directory_ / kSvpiDraftFileName;
    return true;
  }

  const std::filesystem::path& path() const { return path_; }

  // Replaces `output` with the draft in one rename.
  bool publish(const std::filesystem::path& output) {
    std::error_code error;
    std::filesystem::rename(path_, output, error);
    return !error;
  }

  void discard() {
    if (directory_.empty()) return;
    std::error_code error;
    std::filesystem::remove_all(directory_, error);
    if (!error) {
      svp::exec::unregister_exit_cleanup(directory_);
      directory_.clear();
    }
  }

 private:
  // mkdtemp(3) replaces these with a unique suffix.
  static constexpr const char* kMkdtempPlaceholder = "XXXXXX";
  std::filesystem::path directory_;
  std::filesystem::path path_;
};

}  // namespace

SvpiPublication publish_validated_svpi(
    const std::filesystem::path& output,
    const std::filesystem::path& staging_dir,
    const nlohmann::json& manifest,
    const svp::package::MediaBindingDocument& binding_doc,
    const svp::validation::SvpiValidatorOptions& validator_options,
    const std::function<void()>& on_draft_written) {
  SvpiPublication publication;
  SvpiDraft draft;
  if (!draft.prepare(output) ||
      !svp::package::write_svpi_package(draft.path(), staging_dir, manifest, binding_doc)) {
    publication.error_message = "failed to write SVPI package";
    return publication;
  }
  if (on_draft_written) {
    on_draft_written();
  }

  const auto report = svp::validation::validate_svpi_package(draft.path(), validator_options);
  publication.validation_status = svp::validation::to_string(report.status);
  if (svp::validation::exit_code(report) != 0) {
    publication.outcome = SvpiPublicationOutcome::invalid;
    publication.validation_errors = report.errors;
    publication.error_message = std::string{kSvpiFailedStrictValidation} +
                                validation_errors_text(publication.validation_errors);
    return publication;
  }
  if (!draft.publish(output)) {
    publication.outcome = SvpiPublicationOutcome::not_moved;
    publication.error_message = "failed to move the validated SVPI into place";
    return publication;
  }
  publication.outcome = SvpiPublicationOutcome::published;
  return publication;
}

}  // namespace svp::builder
