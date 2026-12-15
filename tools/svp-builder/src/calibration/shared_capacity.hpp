#pragma once

// Dispatched task types that take another type's capacity measurement
// instead of one of their own.
//
// embed.entity_crop_batch takes embed.keyframe_batch's. Both run the same
// vision model with the same session settings on one input after another, and
// each task alternates one ffmpeg decode with it. So the slots and the
// seconds per item measured for keyframes size crop tasks too, and crops add
// no calibration to a build or to `workers sync`. A measurement only decides
// where work runs and how it is cut, never what it computes.
//
// Memory is not shared. A crop task replays a window of the source, so it
// holds a decoder that grows with the source's frames, and its estimate
// counts that (embed_entity_crop_batch_estimated_peak_mb). The calibrated
// peak below is the keyframes', so crop tasks exceed what the slots were
// sized for, and each starts beside others only where the memory free at that
// moment covers it: on this Mac by engine/local_slot_memory.hpp, on a worker
// by its admission (svp/exec/worker/admission.hpp).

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
