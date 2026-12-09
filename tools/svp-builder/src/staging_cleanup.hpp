#pragma once

// Default staging and the builder's other temporary paths are registered in
// the process's one exit cleanup registry (svp/exec/exit_cleanup.hpp), which
// the forced exit and atexit handler in build_interrupt.cpp empty.

#include "svp/exec/exit_cleanup.hpp"

#include <exception>
#include <filesystem>
#include <iostream>
#include <system_error>

namespace svp::builder {

namespace staging_cleanup_internal {

inline void remove_staging_path(const std::filesystem::path& path) noexcept {
  std::error_code ec;
  std::filesystem::remove_all(path, ec);
  if (ec) {
    std::cerr << "svp-builder: warning: failed to remove staging directory: "
              << ec.message() << "\n";
  }
}

inline void register_auto_staging(const std::filesystem::path& path) {
  svp::exec::register_exit_cleanup(path);
}

inline void unregister_auto_staging(const std::filesystem::path& path) {
  svp::exec::unregister_exit_cleanup(path);
}

inline void cleanup_registered_auto_staging() noexcept {
  try {
    for (const auto& [path, error] : svp::exec::remove_registered_exit_cleanup()) {
      std::cerr << "svp-builder: warning: failed to remove " << path.string() << ": "
                << error.message() << "\n";
    }
  } catch (const std::exception&) {
    // Exiting anyway; nothing more can be done here.
  }
}

}  // namespace staging_cleanup_internal

class StagingCleanupGuard {
 public:
  StagingCleanupGuard(const std::filesystem::path& path, bool user_supplied)
      : path_(path), user_supplied_(user_supplied) {
    if (!user_supplied_) {
      staging_cleanup_internal::register_auto_staging(path_);
    }
  }

  ~StagingCleanupGuard() {
    if (user_supplied_ || cleaned_up_) {
      return;
    }
    cleanup();
  }

  StagingCleanupGuard(const StagingCleanupGuard&) = delete;
  StagingCleanupGuard& operator=(const StagingCleanupGuard&) = delete;

  void cleanup_on_success() {
    cleanup();
  }

  void release() {
    if (!user_supplied_) {
      staging_cleanup_internal::unregister_auto_staging(path_);
    }
    cleaned_up_ = true;
  }

 private:
  void cleanup() {
    if (cleaned_up_) return;
    cleaned_up_ = true;
    if (user_supplied_) return;
    staging_cleanup_internal::unregister_auto_staging(path_);
    staging_cleanup_internal::remove_staging_path(path_);
  }

 private:
  std::filesystem::path path_;
  bool user_supplied_;
  bool cleaned_up_ = false;
};

}  // namespace svp::builder
