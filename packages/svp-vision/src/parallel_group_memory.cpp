#include "svp/vision/parallel_group_memory.hpp"

#ifdef __APPLE__
#include <dispatch/dispatch.h>
#include <sys/sysctl.h>

#include <cstddef>
#endif

namespace svp::vision {

bool memory_allows_parallel_group() {
#ifdef __APPLE__
  int pressure = 0;
  std::size_t pressure_size = sizeof(pressure);
  return ::sysctlbyname("kern.memorystatus_vm_pressure_level", &pressure, &pressure_size,
                        nullptr, 0) != 0 ||
         pressure <= DISPATCH_MEMORYPRESSURE_NORMAL;
#else
  return true;
#endif
}

}  // namespace svp::vision
