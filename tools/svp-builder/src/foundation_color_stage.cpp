#include "build_pipeline_internal.hpp"

#include "svp/vision/foundation_color_staging.hpp"

#include <cstdint>
#include <exception>

namespace svp::builder {

// The frames sampled for color. Without one the required timeline and color
// sections cannot be written (RC2 §20): the color stage fails, and the error
// stops the build. The timeline stage writes both sections from these frames
// and the shots.
svp::vision::RealFrameSamplingResult run_foundation_color_stage(BuildPipelineContext& context) {
  try {
    return svp::vision::sample_source_colors(
        context.plan, context.options.ffmpeg_path, &context.frame_catalog,
        [&context](int current, int total) {
          if (total > 0) {
            emit_stage_progress(context, ProgressStageId::color,
                                static_cast<std::uint64_t>(current),
                                static_cast<std::uint64_t>(total), "frames");
          }
        });
  } catch (const std::exception& error) {
    emit_stage_failed(context, ProgressStageId::color, error.what());
    throw;
  }
}

}  // namespace svp::builder
