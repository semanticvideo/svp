#pragma once

#include "durable_io.hpp"

#include <cerrno>
#include <fcntl.h>
#include <paths.h>
#include <stdexcept>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>

namespace svp::bench {

// Use the system temporary directory shared by login sessions. The lock
// belongs to the open descriptor and the kernel releases it on process exit.
// Keep the inode in place so concurrent owners always lock the same file.
inline svp::exec::detail::UniqueFd reserve_worker() {
  constexpr char name[] = _PATH_TMP "svp-bench-worker.lock";
  const auto prior_umask = ::umask(0);
  const int raw = ::open(name, O_RDONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC,
                         S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
  const int error = errno;
  ::umask(prior_umask);
  if (raw < 0)
    throw std::system_error(error, std::generic_category(),
                            "open benchmark worker lock");
  svp::exec::detail::UniqueFd fd(raw);
  struct stat info{};
  if (::fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode))
    throw std::runtime_error("benchmark worker lock is not a regular file");
  if (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno == EWOULDBLOCK)
      throw std::runtime_error(
          "another benchmark holds the worker timing reservation");
    throw std::system_error(errno, std::generic_category(),
                            "reserve benchmark worker");
  }
  return fd;
}

} // namespace svp::bench
