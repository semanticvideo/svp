#pragma once

#include <chrono>
#include <string_view>

namespace svp::progress {

inline auto measurement_wall_us() {
  using namespace std::chrono;
  return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

// A process opts in with SVP_MEASURE=1. Check before collecting or formatting.
bool measurement_enabled() noexcept;
void measurement_log(std::string_view event, std::string_view payload);

}  // namespace svp::progress
