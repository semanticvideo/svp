#include "svp/progress/measurement_file.hpp"

#include "measurement_capture_policy.hpp"
#include "svp/progress/measurement_log.hpp"

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <mutex>
#include <random>
#include <string_view>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/acl.h>
#elif defined(__linux__)
#include <sys/xattr.h>
#endif

namespace svp::progress {
namespace {

// Bound the aggregate disk cost of an opt-in capture even when a build runs
// many nested schedulers. A caller can opt into larger traces explicitly.
constexpr std::size_t kDefaultCaptureBudgetBytes = 256 * 1024 * 1024;

std::size_t capture_budget() {
  static const std::size_t limit = [] {
    const char* configured = std::getenv("SVP_MEASURE_MAX_BYTES");
    if (!configured) return kDefaultCaptureBudgetBytes;
    const std::string_view value(configured);
    std::size_t bytes{};
    const auto [end, error] = std::from_chars(value.begin(), value.end(), bytes);
    return error == std::errc{} && end == value.end() ? bytes : 0;
  }();
  return limit;
}

std::atomic<std::size_t>& capture_remaining() {
  static std::atomic<std::size_t> remaining(capture_budget());
  return remaining;
}

std::unique_lock<std::timed_mutex> lock_capture_disk() {
  // Keep this lock alive through process exit because a stalled diagnostic
  // writer may be detached. New writers do not queue behind a stalled disk.
  static auto* const disk = new std::timed_mutex;
  std::unique_lock lock(*disk, std::defer_lock);
  if (!detail::capture_disk_stalled.load(std::memory_order_relaxed) &&
      !lock.try_lock_for(detail::kCaptureDrainLimit)) {
    detail::capture_disk_stalled.store(true, std::memory_order_relaxed);
  }
  return lock;
}

bool space_for(int directory, std::size_t bytes) {
  // Keep a capture budget's worth of filesystem space available to the build.
  struct statvfs info {};
  if (::fstatvfs(directory, &info) != 0 || info.f_frsize == 0) return false;
  const auto blocks = [&](std::size_t size) {
    return size / info.f_frsize + (size % info.f_frsize != 0);
  };
  const auto reserve = blocks(capture_budget());
  return info.f_bavail >= reserve && info.f_bavail - reserve >= blocks(bytes);
}

bool without_extended_acl(int descriptor) {
#if defined(__APPLE__)
  acl_t acl = ::acl_get_fd_np(descriptor, ACL_TYPE_EXTENDED);
  if (!acl) return errno == ENOENT;
  acl_entry_t entry{};
  const int result = ::acl_get_entry(acl, ACL_FIRST_ENTRY, &entry);
  const int error = errno;
  ::acl_free(acl);
  return result == -1 && error == EINVAL;
#elif defined(__linux__)
  const auto absent = [&](const char* name) {
    return ::fgetxattr(descriptor, name, nullptr, 0) < 0 &&
           (errno == ENODATA || errno == ENOTSUP);
  };
  return absent("system.posix_acl_access") && absent("system.posix_acl_default");
#else
  return false;
#endif
}

}  // namespace

MeasurementFile::~MeasurementFile() { close(); }

void MeasurementFile::close() noexcept {
  if (stream_) {
    std::fclose(stream_);
    stream_ = nullptr;
  }
  if (directory_ < 0) return;
  if (!pending_name_.empty()) ::unlinkat(directory_, pending_name_.c_str(), 0);
  ::close(directory_);
  directory_ = -1;
}

bool MeasurementFile::available() noexcept {
  return measurement_enabled() && std::getenv("SVP_MEASURE_DIR") &&
         !detail::capture_disk_stalled.load(std::memory_order_relaxed) &&
         capture_remaining().load(std::memory_order_relaxed) != 0;
}

bool MeasurementFile::open() {
  if (!available() || directory_ >= 0) return false;
  const char* dir = std::getenv("SVP_MEASURE_DIR");
  if (!dir || *dir != '/') return false;
  const auto disk = lock_capture_disk();
  if (!disk.owns_lock()) return false;
  std::string checked_path(dir);
  while (checked_path.size() > 1 && checked_path.back() == '/') checked_path.pop_back();
  directory_ = ::open(checked_path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (directory_ < 0) return false;
  struct stat info {};
  if (::fstat(directory_, &info) != 0 || info.st_uid != ::geteuid() ||
      (info.st_mode & (S_IRWXG | S_IRWXO)) || !without_extended_acl(directory_) ||
      !space_for(directory_, 0)) return false;

  std::random_device random;
  auto name = "capture-" + std::to_string(random()) + "-" + std::to_string(random());
  auto pending = "." + name + ".tmp";
  const int fd = ::openat(directory_, pending.c_str(),
                          O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC | O_WRONLY, 0600);
  if (fd < 0) return false;
  name_ = std::move(name);
  pending_name_ = std::move(pending);
  stream_ = ::fdopen(fd, "wb");
  if (!stream_) ::close(fd);
  return stream_ != nullptr && std::setvbuf(stream_, nullptr, _IONBF, 0) == 0;
}

bool MeasurementFile::append(std::span<const std::byte> data) {
  if (!stream_ || failed_) return false;
  if (data.empty()) return true;
  // Check free space and debit the same process's writers together.
  const auto disk = lock_capture_disk();
  if (!disk.owns_lock()) {
    failed_ = true;
    return false;
  }
  const auto available = capture_remaining().load(std::memory_order_relaxed);
  if (data.size() > available || !space_for(directory_, data.size())) {
    failed_ = true;
    return false;
  }
  capture_remaining().store(available - data.size(), std::memory_order_relaxed);
  failed_ = std::fwrite(data.data(), 1, data.size(), stream_) != data.size();
  return !failed_;
}

bool MeasurementFile::finish() {
  if (!stream_) return false;
  const auto disk = lock_capture_disk();
  if (!disk.owns_lock()) return false;
  const int result = std::fclose(stream_);
  stream_ = nullptr;
  return !failed_ && result == 0 &&
         ::linkat(directory_, pending_name_.c_str(), directory_, name_.c_str(), 0) == 0;
}

}  // namespace svp::progress
