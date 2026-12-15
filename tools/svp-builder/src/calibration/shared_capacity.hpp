#pragma once

// Dispatched task types that take another type's capacity measurement
// instead of one of their own.
//
// embed.entity_crop_batch takes embed.keyframe_batch's. Both run the same
// vision model with the same session settings on one input after another, and
// that inference is what limits both: a Mac decodes an entity crop's window
// beside the inference, on its other CPUs. So the slots and the seconds per
// item measured for keyframes size crop tasks too, and crops add no
// calibration to a build or to `workers sync`. A measurement only decides
// where work runs and how it is cut, never what it computes.

#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"
#include "svp/vision/tasks/embed_keyframe_batch_parameters.hpp"

#include <string>
#include <utility>

namespace svp::builder::calibration {

// Adds to one Mac's capacities, by task type, each type that shares a
// measurement `capacities` holds. A type whose measurement is missing is not
// added: it is not dispatched to that Mac.
template <typename Capacities>
void add_shared_capacities(Capacities& capacities) {
  const auto measured = capacities.find(svp::vision::tasks::kEmbedKeyframeBatchTaskType);
  if (measured == capacities.end()) return;
  auto shared = measured->second;
  capacities.insert_or_assign(std::string(svp::vision::tasks::kEmbedEntityCropBatchTaskType),
                              std::move(shared));
}

}  // namespace svp::builder::calibration
