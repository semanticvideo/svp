#include "svp/vision/real_frame_color_sampling.hpp"

#include "svp/vision/canonical_frame_input.hpp"

namespace svp::vision {

RealFrameSamplingResult build_real_frame_color_sampling_input(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    FrameCatalog* frame_catalog,
    FrameProgressCallback on_progress) {
  RealFrameSamplingResult result;

  const DecodedCanonicalFrames decoded =
      decode_frames_at_resolution(
          plan, ffmpeg_path,
          plan.canonical_raster.width,
          plan.canonical_raster.height,
          kColorDecodedFrameCount,
          frame_catalog,
          kColorFramePurpose,
          on_progress);

  result.real_decoding_attempted = decoded.decoding_attempted;
  result.real_decoding_succeeded = decoded.decoding_succeeded;
  result.frames_attempted = decoded.frames_attempted;
  result.frames_decoded = decoded.frames_decoded;
  result.frames_missed = decoded.frames_missed;
  result.skipped_reason = decoded.skipped_reason;

  if (!decoded.decoding_succeeded) {
    return result;
  }

  // Shots and scenes come from shot detection over every frame, not from
  // these samples (timeline_stage in the builder).
  result.input.frames = std::move(decoded.frames);
  return result;
}

}  // namespace svp::vision
