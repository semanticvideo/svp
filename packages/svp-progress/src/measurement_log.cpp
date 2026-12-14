#include "svp/progress/measurement_log.hpp"

#include "svp/progress/original_stderr.hpp"

#include <cstdlib>
#include <string>

#include <unistd.h>

namespace svp::progress {

bool measurement_enabled() noexcept {
  static const bool enabled = [] {
    const char* value = std::getenv("SVP_MEASURE");
    return value != nullptr && std::string_view(value) == "1";
  }();
  return enabled;
}

void measurement_log(std::string_view event, std::string_view payload) {
  if (!measurement_enabled()) return;
  std::string line = "SVP_MEASURE ";
  line.append(event).append(" ").append(payload).append("\n");
  // Native inference can temporarily redirect the process-wide stderr.
  (void)::write(original_stderr().fd(), line.data(), line.size());
}

}  // namespace svp::progress
