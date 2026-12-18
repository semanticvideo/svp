#pragma once

#include <ctime>
#include <optional>

// The package manifest obtains creation time from libc. Replaying the
// recorded clock input keeps that byte comparison literal. Output timestamps
// in measured TaskResults still come from the monotonic timing clock.
thread_local std::optional<std::time_t> captured_time;

extern "C" std::time_t time(std::time_t *value) {
  timespec now{};
  const auto seconds = captured_time ? *captured_time
                                     : (clock_gettime(CLOCK_REALTIME, &now) == 0
                                            ? now.tv_sec
                                            : std::time_t{-1});
  if (value)
    *value = seconds;
  return seconds;
}
