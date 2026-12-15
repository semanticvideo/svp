#pragma once

#include <filesystem>
#include <string_view>

namespace svp::builder {

// Where files on their way to a destination wait: an owner-only folder beside
// that destination, named with this prefix plus a unique suffix, so the rename
// that publishes a file stays on one filesystem and is atomic (RC2 §20.5.1).
// Anything that collects sidecars or media from a folder skips folders with
// this prefix.
inline constexpr std::string_view kSvpiDraftDirectoryPrefix = ".svpi-draft-";

// Removed with its contents when the owner goes out of scope, or by the
// process's exit cleanup (svp/exec/exit_cleanup.hpp) if the process ends
// first.
class SvpiDraftDirectory {
 public:
  SvpiDraftDirectory() = default;
  SvpiDraftDirectory(const SvpiDraftDirectory&) = delete;
  SvpiDraftDirectory& operator=(const SvpiDraftDirectory&) = delete;
  ~SvpiDraftDirectory();

  // Creates the folder, and the destination's own folder when it is missing.
  // Called once.
  [[nodiscard]] bool create_beside(const std::filesystem::path& destination);

  [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

 private:
  std::filesystem::path path_;
};

}  // namespace svp::builder
