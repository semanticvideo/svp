#include "svp/vision/visual_entity_window_reduction.hpp"

#include "svp/vision/face_capture/face_appearance_builder.hpp"
#include "svp/vision/visual_entity_window_fold.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace svp::vision {
namespace {

// Every face names its frame, so each examined sample must be registered. A
// tracked window's are its tracker's own frames, and registered already
// unless its decode broke off.
void register_face_frames(FrameCatalog& catalog, const face_capture::FaceWindowOutcome& faces,
                          const char* purpose) {
  for (std::size_t index = 0; index < faces.samples.size(); ++index) {
    (void)catalog.register_frame(faces.samples[index].timestamp_us, purpose, index == 0);
  }
}

}  // namespace

VisualEntityPipelineResult reduce_visual_entity_windows(
    const VisualEntityPipelineOptions& options, const VisualEntityPipelinePlan& plan,
    const VisualEntityWindowRuntimeStatus& runtimes, const VisualEntityWindowFrames& frames,
    const std::function<VisualEntityWindowOutcome(std::size_t window_index)>& outcome_of) {
  if (plan.windows.empty()) {
    throw std::logic_error("a visual entity window reduction needs at least one window");
  }
  if (options.faces.has_value() != plan.faces.has_value()) {
    throw std::logic_error("the window plan and its options disagree about faces");
  }
  const bool tracking = visual_tracking_enabled(options.quality);
  std::optional<VisualEntityWindowFold> fold;
  if (tracking) {
    fold.emplace(options, plan, runtimes,
                 frames.registered_while_decoding ? nullptr : frames.catalog);
  } else if (options.on_progress) {
    options.on_progress(0, plan.windows.size());
  }
  std::optional<face_capture::FaceAppearanceBuilder> faces;
  if (plan.faces) {
    faces.emplace(plan.faces->sampling, options.faces->shots, plan.faces->face_frame,
                  plan.face_raster);
  }

  for (std::size_t index = 0; index < plan.windows.size(); ++index) {
    VisualEntityWindowOutcome outcome = outcome_of(index);
    std::optional<face_capture::FaceWindowOutcome> window_faces =
        std::exchange(outcome.faces, std::nullopt);
    if (tracking) {
      fold->append(index, std::move(outcome));
    } else if (options.on_progress) {
      options.on_progress(index + 1, plan.windows.size());
    }
    if (faces) {
      if (!window_faces) {
        throw face_capture::FaceCaptureError("tracking window " + std::to_string(index) +
                                             " came back without its faces");
      }
      if (frames.catalog != nullptr) {
        register_face_frames(*frames.catalog, *window_faces,
                             tracking ? kVisualEntityTrackingFramePurpose
                                      : kFaceCaptureFramePurpose);
      }
      faces->append(index, std::move(*window_faces));
    }
  }

  VisualEntityPipelineResult result;
  if (tracking) result = fold->finish();
  if (faces) result.faces = faces->finish();
  return result;
}

}  // namespace svp::vision
