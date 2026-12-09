#pragma once

// Temporary paths a process removes if it ends before their owners do.
//
// An owner of a temporary file or directory that registers here does so when
// it creates the path and unregisters it when it removes it. A process that
// ends without running those owners' destructors (svp-builder's forced exit
// after a second interrupt or the interrupt grace period, build_interrupt.hpp;
// or std::exit, which runs atexit handlers but no destructor of a live stack
// object) calls remove_registered_exit_cleanup() first, which removes every
// path still registered. A path whose owner does not register is not removed.
// There is one registry per process, shared by every library that links
// svp-exec. Thread-safe.

#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

namespace svp::exec {

void register_exit_cleanup(const std::filesystem::path& path);

// Forgets every registration of `path`; its owner removes it.
void unregister_exit_cleanup(const std::filesystem::path& path);

// Removes every registered path (recursively) and empties the registry.
// Returns the paths that could not be removed, with why.
[[nodiscard]] std::vector<std::pair<std::filesystem::path, std::error_code>>
remove_registered_exit_cleanup();

}  // namespace svp::exec
