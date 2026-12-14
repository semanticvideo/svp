#pragma once

#include "worker_preparation.hpp"

namespace svp::builder::workers {

// Register stable pairing ids up front. Each executor advertises its own
// measured slots only once it can run that type of work.
void attach_fleet_executors(const WorkerPreparation& plan, DistributedFleet& fleet,
                            std::vector<std::unique_ptr<svp::exec::Executor>>& owners);

}  // namespace svp::builder::workers
