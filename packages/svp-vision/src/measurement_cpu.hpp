#pragma once

#include <cstdint>
#include <ctime>
#include <sys/resource.h>

namespace svp::vision::measurement {

struct Cpu {
  std::int64_t user_us = 0;
  std::int64_t system_us = 0;
};

inline Cpu cpu(int who) {
  rusage usage{};
  if (getrusage(who, &usage) != 0) return {};
  const auto micros = [](const timeval& value) {
    return static_cast<std::int64_t>(value.tv_sec) * 1'000'000 + value.tv_usec;
  };
  return {micros(usage.ru_utime), micros(usage.ru_stime)};
}

inline std::int64_t caller_cpu_us() {
  timespec usage{};
  if (::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &usage) != 0) return -1;
  return static_cast<std::int64_t>(usage.tv_sec) * 1'000'000 + usage.tv_nsec / 1'000;
}

}  // namespace svp::vision::measurement
