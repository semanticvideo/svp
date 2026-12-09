#include "created_file_mode.hpp"

#include <string>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace svp::package::detail {
namespace {

// The mode fopen (and so std::ofstream) requests for a new file; the kernel
// masks it with the process umask.
constexpr mode_t kOrdinaryFileCreationMode =
    S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;

constexpr const char* kProbeSuffix = ".mode-probe";

}  // namespace

std::optional<mode_t> created_file_mode_beside(
    const std::filesystem::path& sibling) {
  const std::string probe = sibling.string() + kProbeSuffix;
  const int descriptor = ::open(probe.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                                kOrdinaryFileCreationMode);
  if (descriptor < 0) {
    return std::nullopt;
  }
  ::unlink(probe.c_str());
  struct stat status {};
  const bool measured = ::fstat(descriptor, &status) == 0;
  ::close(descriptor);
  if (!measured) {
    return std::nullopt;
  }
  return status.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO);
}

}  // namespace svp::package::detail
