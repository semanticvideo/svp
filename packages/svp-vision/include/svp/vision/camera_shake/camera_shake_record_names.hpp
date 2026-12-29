#pragma once

// Package names of the camera shake layer (RC2 §10.9), shared by the builder
// that writes it, the package contract that requires it, and the validator
// that checks it.

#include <string_view>

namespace svp::vision::camera_shake {

inline constexpr std::string_view kCameraShakeEntry = "media/video/camera_shake.jsonl";
inline constexpr std::string_view kCameraShakeSummaryEntry =
    "media/video/camera_shake_summary.json";
inline constexpr std::string_view kSummarySchemaVersion = "svp-camera-shake-summary-v1";
inline constexpr std::string_view kProcessorId = "proc_camera_shake_0001";
inline constexpr std::string_view kSpanIdPrefix = "cshk_";
inline constexpr std::string_view kTargetType = "video_stream";

}  // namespace svp::vision::camera_shake
