#pragma once

// A frame record's `source_identity` (RC2 §12.1): which source frames stand
// behind it, and that its pts_us is the time that was asked for. The builder
// writes it and the validator checks it through these names.

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/frame_catalog.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <string_view>

namespace svp::package {

inline constexpr std::string_view kFrameSourceIdentityField = "source_identity";
// Changes with the meaning of any field below.
inline constexpr std::string_view kFrameSourceIdentityVersion = "frame_source_identity_v1";
inline constexpr std::string_view kFramePtsBasisRequested = "requested_sample_time";

// The stages a source frame may be listed for, in ascending order.
inline constexpr std::array<std::string_view, 6> kFrameSamplingStages{
    svp::vision::kCanonicalFramePurpose,  svp::vision::kColorFramePurpose,
    svp::vision::kFaceCaptureFramePurpose, svp::vision::kOcrFramePurpose,
    svp::vision::kShotBoundaryFramePurpose, svp::vision::kVisualEntityTrackingFramePurpose};

// {"version","pts_us_basis","source_frames":[{"pts","timebase","pts_us",
// "sampled_by":[...]}]}, the frames in ascending pts. A source frame that is
// not known, or not one of the primary video stream, is left out, so the list
// may be empty.
[[nodiscard]] nlohmann::json frame_source_identity(const svp::vision::FrameCatalogEntry& entry,
                                                   const svp::media::MediaIngestPlan& plan);

}  // namespace svp::package
