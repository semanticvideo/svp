#pragma once

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/canonical_frame_input.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace svp::vision {

// Decode one bounded, uniformly sampled visual-entity window through a single
// ffmpeg process. The caller owns the exact timestamp plan; decoded frames are
// assigned to those timestamps in presentation order.
[[nodiscard]] DecodedCanonicalFrames decode_visual_entity_window(
    const media::MediaIngestPlan& media_plan,
    const std::filesystem::path& ffmpeg_path,
    int width,
    int height,
    const std::vector<std::int64_t>& timestamps_us,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kVisualEntityTrackingFramePurpose);

// Face frames taken from a window's decode: its outputs 0, stride,
// 2 x stride, ... (`count` of them), each scaled to width x height from the
// same decoded picture the window's own frame comes from.
struct WindowFaceFrames {
  int width = 0;
  int height = 0;
  std::size_t stride = 1;
  std::size_t count = 0;
  // Called with each face frame in order, packed 8-bit RGB valid only during
  // the call. Runs on another thread while the window decodes; an exception
  // ends the decode and is rethrown.
  std::function<void(std::span<const std::uint8_t> rgb)> on_frame;
};

// decode_visual_entity_window and the window's face frames in one read of
// the source. The returned frames are byte-identical to what
// decode_visual_entity_window returns. A decode that ends early gives the
// face frames before the first one it did not supply.
[[nodiscard]] DecodedCanonicalFrames decode_visual_entity_window_with_faces(
    const media::MediaIngestPlan& media_plan,
    const std::filesystem::path& ffmpeg_path,
    int width,
    int height,
    const std::vector<std::int64_t>& timestamps_us,
    const WindowFaceFrames& faces,
    FrameCatalog* frame_catalog = nullptr,
    const std::string& purpose = kVisualEntityTrackingFramePurpose);

// The window's face frames alone, byte-identical to the ones above. Returns
// the source frame's time for each planned face frame, or nothing for one
// that did not decode or has none.
[[nodiscard]] std::vector<std::optional<DecoderFrameTime>> decode_window_face_frames(
    const std::filesystem::path& source_path,
    const std::filesystem::path& ffmpeg_path,
    const std::vector<std::int64_t>& timestamps_us,
    const WindowFaceFrames& faces);

// Outputs of the same window decode, for a caller that needs only some of
// them: the frames at `output_ordinals` (positions in `timestamps_us`,
// strictly ascending), each byte-identical to the frame
// decode_visual_entity_window returns there. ffmpeg stops after the last one
// and only these frames are kept. A decode that ends early, or cannot start,
// returns the frames before the first one it did not supply.
[[nodiscard]] std::vector<ColorRasterFrame> decode_visual_entity_window_outputs(
    const std::filesystem::path& source_path,
    const std::filesystem::path& ffmpeg_path,
    int width,
    int height,
    const std::vector<std::int64_t>& timestamps_us,
    std::span<const std::size_t> output_ordinals);

}  // namespace svp::vision
