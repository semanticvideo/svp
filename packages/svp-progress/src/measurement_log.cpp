#include "svp/progress/measurement_log.hpp"

#include "svp/progress/measurement_queue.hpp"
#include "svp/progress/original_stderr.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <string>
#include <utility>

#include <pthread.h>
#include <unistd.h>

namespace svp::progress {
namespace {

MeasurementQueue& stderr_measurements() {
  // A detached writer must keep its destination and queue alive if an exit
  // handler runs while stderr is still blocked.
  static auto* const queue = [] {
    auto* pending = new MeasurementQueue;
    std::atexit([] { stderr_measurements().finish(); });
    return pending;
  }();
  return *queue;
}

}  // namespace

bool measurement_enabled() noexcept {
  static const bool enabled = [] {
    const char* value = std::getenv("SVP_MEASURE");
    return value != nullptr && std::string_view(value) == "1";
  }();
  return enabled;
}

bool capacity_measurement_enabled() noexcept {
  static const bool enabled = [] {
    const char* value = std::getenv("SVP_MEASURE_CAPACITY");
    return value != nullptr && std::string_view(value) == "1";
  }();
  return measurement_enabled() || enabled;
}

void measurement_log(std::string_view event, std::string_view payload) {
  if (event == "capacity" ? !capacity_measurement_enabled() : !measurement_enabled()) return;
  std::string line = "SVP_MEASURE ";
  line.append(event).append(" ").append(payload).append("\n");
  const auto size = line.size();
  // Save the original descriptor on the calling thread, before inference
  // code can temporarily redirect the process-wide stderr.
  const int destination = original_stderr().fd();
  stderr_measurements().submit(size, [destination, line = std::move(line)] {
    // A consumer closing its pipe should drop the diagnostic stream instead
    // of terminating the build. This mask applies only to the writer thread.
    static thread_local const bool safe_pipe = [] {
      sigset_t signals;
      sigemptyset(&signals);
      sigaddset(&signals, SIGPIPE);
      return ::pthread_sigmask(SIG_BLOCK, &signals, nullptr) == 0;
    }();
    if (!safe_pipe) return false;
    std::string_view left(line);
    while (!left.empty()) {
      const auto written = ::write(destination, left.data(), left.size());
      if (written < 0 && errno == EINTR) continue;
      if (written <= 0) return false;
      left.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
  });
}

}  // namespace svp::progress
