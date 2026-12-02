#pragma once

// The shared libraries this program linked that macOS does not provide: every
// image loaded when the program started, other than the executable, that is
// not under /usr/lib or /System (ONNX Runtime, for svp-builder). Libraries
// opened later with dlopen are not listed. A runtime made of svp-builder
// alone (runtime_source.hpp, builder_only) carries them, or svp-builder
// could not start on a worker.

#include <filesystem>
#include <vector>

namespace svp::exec::worker::detail {

// Real paths, without duplicates, in load order.
[[nodiscard]] std::vector<std::filesystem::path> loaded_program_libraries();

}  // namespace svp::exec::worker::detail
