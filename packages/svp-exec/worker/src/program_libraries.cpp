#include "program_libraries.hpp"

#include <mach-o/dyld.h>
#include <mach-o/loader.h>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <system_error>

namespace svp::exec::worker::detail {
namespace {

// Where macOS keeps its own libraries; a worker Mac has them already.
constexpr std::string_view kOsLibraryPrefixes[] = {"/usr/lib/", "/System/"};

bool is_os_library(std::string_view path) {
  return std::any_of(std::begin(kOsLibraryPrefixes), std::end(kOsLibraryPrefixes),
                     [&](std::string_view prefix) { return path.starts_with(prefix); });
}

std::vector<std::filesystem::path> list_loaded_libraries() {
  std::vector<std::filesystem::path> libraries;
  const std::uint32_t count = _dyld_image_count();
  for (std::uint32_t index = 0; index < count; ++index) {
    const mach_header* header = _dyld_get_image_header(index);
    const char* name = _dyld_get_image_name(index);
    if (header == nullptr || name == nullptr || header->filetype == MH_EXECUTE ||
        is_os_library(name)) {
      continue;
    }
    // A path that cannot be resolved is kept as loaded, so reading it
    // fails loudly instead of leaving the library out.
    std::error_code error;
    std::filesystem::path real = std::filesystem::canonical(name, error);
    if (error) {
      real = name;
    }
    if (is_os_library(real.string())) {
      continue;
    }
    if (std::find(libraries.begin(), libraries.end(), real) == libraries.end()) {
      libraries.push_back(real);
    }
  }
  return libraries;
}

// Taken while the program starts, before main: the libraries it links. A
// library opened later with dlopen (sherpa-onnx, found wherever it is
// installed) is never listed, so the runtime is the same whenever it is
// located.
const std::vector<std::filesystem::path>& libraries_at_launch() {
  static const std::vector<std::filesystem::path> libraries = list_loaded_libraries();
  return libraries;
}

[[maybe_unused]] const std::vector<std::filesystem::path>& kLibrariesAtLaunch =
    libraries_at_launch();

}  // namespace

std::vector<std::filesystem::path> loaded_program_libraries() {
  return libraries_at_launch();
}

}  // namespace svp::exec::worker::detail
