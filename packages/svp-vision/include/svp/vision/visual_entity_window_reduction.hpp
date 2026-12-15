#pragma once

// The reduction of a run's windows, in window order, wherever they were
// computed: tracking through VisualEntityWindowFold
// (visual_entity_window_fold.hpp) and faces through
// face_capture::FaceAppearanceBuilder. Every ID is assigned here.

#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/visual_entity_pipeline.hpp"
#include "svp/vision/visual_entity_window.hpp"

#include <cstddef>
#include <functional>

namespace svp::vision {

// Where the windows' frames get registered.
struct VisualEntityWindowFrames {
  // Receives the windows' decoded frames; may be null.
  FrameCatalog* catalog = nullptr;
  // True when tracked windows registered their frames as they decoded.
  bool registered_while_decoding = false;
};

// `outcome_of` is asked for each window once, in window order, and only after
// the window before it was reduced, so one window is held at a time. Throws
// what it throws, and face_capture::FaceCaptureError when options.faces is
// set and a window's faces are missing or do not fit the plan. `plan` must
// have at least one window.
[[nodiscard]] VisualEntityPipelineResult reduce_visual_entity_windows(
    const VisualEntityPipelineOptions& options, const VisualEntityPipelinePlan& plan,
    const VisualEntityWindowRuntimeStatus& runtimes, const VisualEntityWindowFrames& frames,
    const std::function<VisualEntityWindowOutcome(std::size_t window_index)>& outcome_of);

}  // namespace svp::vision
