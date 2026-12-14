#include "package_draft.hpp"

#include "svp/exec/exit_cleanup.hpp"

#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#include <iostream>
#include <system_error>
#include <utility>

namespace svp::builder {
namespace fs = std::filesystem;

PackageDraft::PackageDraft(fs::path journal_root) : journal_root_(std::move(journal_root)) {}

bool PackageDraft::prepare(const fs::path& output, const fs::path& staging) {
  try {
    if (fs::is_directory(output)) {
      throw std::runtime_error("package destination is a directory: " + output.string());
    }
    // Keep the draft on the destination filesystem. If the recovery journal
    // is on another volume, create it beside the output and have the package
    // writer exclude that private folder from both staging walks.
    const auto parent = fs::absolute(output).parent_path();
    fs::create_directories(parent);
    struct stat destination_info {};
    struct stat journal_info {};
    const auto relative_journal = fs::relative(journal_root_, staging);
    const bool journal_outside_staging = !relative_journal.empty() && *relative_journal.begin() == "..";
    const bool use_journal = journal_outside_staging && ::stat(parent.c_str(), &destination_info) == 0 &&
                             ::stat(journal_root_.c_str(), &journal_info) == 0 &&
                             destination_info.st_dev == journal_info.st_dev;
    const auto& base = use_journal ? journal_root_ : parent;
    // mkdtemp creates an exclusive, owner-only directory. Hide both it and
    // the file from discovery while retaining the validator's .svp suffix.
    auto pattern = (base / ".svp-package-XXXXXX").string();
    if (!::mkdtemp(pattern.data())) {
      throw std::system_error(errno, std::generic_category(), "create private package directory");
    }
    path_ = fs::path(pattern) / ".draft.svp";
    svp::exec::register_exit_cleanup(path_.parent_path());
    return true;
  } catch (const std::exception& error) {
    std::cerr << "svp-builder: " << error.what() << '\n';
    return false;
  }
}

void PackageDraft::published() {
  if (path_.empty()) return;
  const auto directory = path_.parent_path();
  std::error_code error;
  if (fs::remove(directory, error)) {
    svp::exec::unregister_exit_cleanup(directory);
    path_.clear();
  }
}

void PackageDraft::discard() {
  if (path_.empty()) return;
  const auto directory = path_.parent_path();
  std::error_code error;
  fs::remove_all(directory, error);
  if (!error) {
    svp::exec::unregister_exit_cleanup(directory);
    path_.clear();
  }
}

PackageDraft::~PackageDraft() {
  if (path_.empty()) return;
  // libzip rolls back an unsuccessful close. If only publication failed,
  // the completed archive is here instead. Never discard either on failure.
  std::error_code error;
  const auto directory = path_.parent_path();
  if (fs::is_regular_file(path_, error)) {
    std::cerr << "svp-builder: recoverable package retained at " << path_.string() << '\n';
  } else {
    fs::remove(directory, error);
  }
  svp::exec::unregister_exit_cleanup(directory);
}

}  // namespace svp::builder
