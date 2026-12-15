#pragma once

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/canonical_frame_input.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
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
