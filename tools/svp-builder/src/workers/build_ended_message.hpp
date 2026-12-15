#pragma once

// What a distributed build says of workers it stopped getting ready because
// the build ended first, by Ctrl-C or by a failure of its own: in the run
// report's outcome of a worker, and as the end of the worker_supply and
// worker_calibration stages.

namespace svp::builder::workers {

inline constexpr char kBuildEndedBeforeReady[] = "the build ended before it was ready";

}  // namespace svp::builder::workers
