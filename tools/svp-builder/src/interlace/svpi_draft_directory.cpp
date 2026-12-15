#include "svpi_draft_directory.hpp"

#include "svp/exec/exit_cleanup.hpp"

#include <string>
#include <system_error>

#include <unistd.h>

namespace svp::builder {
namespace {

// mkdtemp(3) replaces these with a unique suffix.
constexpr const char* kMkdtempPlaceholder = "XXXXXX";

}  // namespace

SvpiDraftDirectory::~SvpiDraftDirectory() {
  if (path_.empty()) {
    return;
  }
  std::error_code error;
  std::filesystem::remove_all(path_, error);
  if (!error) {
    svp::exec::unregister_exit_cleanup(path_);
  }
}

bool SvpiDraftDirectory::create_beside(const std::filesystem::path& destination) {
  std::error_code error;
  const auto parent = std::filesystem::absolute(destination, error).parent_path();
  if (error) return false;
  std::filesystem::create_directories(parent, error);
  if (error) return false;
  auto pattern =
      (parent / (std::string{kSvpiDraftDirectoryPrefix} + kMkdtempPlaceholder)).string();
  if (::mkdtemp(pattern.data()) == nullptr) return false;
  path_ = pattern;
  svp::exec::register_exit_cleanup(path_);
  return true;
}

}  // namespace svp::builder
