// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_lanes.hpp"

#include "svp/models/thread_plan.hpp"

#include <algorithm>
#include <cstdint>

#ifdef __APPLE__
#include <dispatch/dispatch.h>
#include <sys/sysctl.h>
#endif

namespace svp::vision {

bool entity_crop_memory_allows_parallel_group() {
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

std::size_t local_entity_crop_lanes(int inference_intra_op_threads) {
  if (!entity_crop_memory_allows_parallel_group()) return 1;
  const auto host = svp::models::detect_host_cpu_topology();
  if (inference_intra_op_threads == svp::models::kRuntimeChoosesThreadCount) {
    inference_intra_op_threads = svp::models::onnx_runtime_default_pool_threads(host);
  }
  const std::int64_t helpers = std::max(0, inference_intra_op_threads - 1);
  return static_cast<std::size_t>(
      std::max<std::int64_t>(1, static_cast<std::int64_t>(host.logical_cpus) - helpers));
}

}  // namespace svp::vision
