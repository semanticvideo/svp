#include "svp/exec/exit_cleanup.hpp"

#include <algorithm>
#include <mutex>

namespace svp::exec {
namespace {

struct ExitCleanupRegistry {
  std::mutex mutex;
  std::vector<std::filesystem::path> paths;
};

// Never destroyed: a forced exit or an atexit handler may run after static
// destructors have started.
ExitCleanupRegistry& registry() {
  static ExitCleanupRegistry* instance = new ExitCleanupRegistry();
  return *instance;
}

}  // namespace

void register_exit_cleanup(const std::filesystem::path& path) {
  ExitCleanupRegistry& state = registry();
  const std::lock_guard lock(state.mutex);
  state.paths.push_back(path);
}

void unregister_exit_cleanup(const std::filesystem::path& path) {
  ExitCleanupRegistry& state = registry();
  const std::lock_guard lock(state.mutex);
  state.paths.erase(std::remove(state.paths.begin(), state.paths.end(), path),
                    state.paths.end());
}

std::vector<std::pair<std::filesystem::path, std::error_code>> remove_registered_exit_cleanup() {
  std::vector<std::filesystem::path> paths;
  {
    ExitCleanupRegistry& state = registry();
    const std::lock_guard lock(state.mutex);
    paths.swap(state.paths);
  }
  std::vector<std::pair<std::filesystem::path, std::error_code>> failures;
  for (const std::filesystem::path& path : paths) {
    std::error_code error;
    std::filesystem::remove_all(path, error);
    if (error) {
      failures.emplace_back(path, error);
    }
  }
  return failures;
}

}  // namespace svp::exec
