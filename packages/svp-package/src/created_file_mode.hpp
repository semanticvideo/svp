#pragma once

#include <filesystem>
#include <optional>

#include <sys/types.h>

namespace svp::package::detail {

// The mode a file gets when created the ordinary way, as std::ofstream and
// fopen create it: read and write for owner, group and others, masked by the
// process umask. Embedded outputs are written to a private (0600) temporary
// file and take this mode just before they are published, so they match the
// .svp and .svpi outputs, which std::ofstream creates directly.
//
// It is measured with an empty probe file created beside `sibling` and removed
// at once, because reading the umask with umask(2) changes it for every thread
// in the process while it is read. Returns nullopt if the probe cannot be made.
[[nodiscard]] std::optional<mode_t> created_file_mode_beside(
    const std::filesystem::path& sibling);

}  // namespace svp::package::detail
