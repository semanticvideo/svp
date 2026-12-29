#pragma once

// Package names of the picture health layer (RC2 §10.8), shared by the
// builder that writes it, the package contract that requires it, and the
// validator that checks it.

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace svp::vision::picture_health {

inline constexpr std::string_view kPictureHealthEntry = "media/video/picture_health.jsonl";
inline constexpr std::string_view kPictureHealthSummaryEntry =
    "media/video/picture_health_summary.json";
inline constexpr std::string_view kSummarySchemaVersion = "svp-picture-health-summary-v1";
inline constexpr std::string_view kProcessorId = "proc_picture_health_0001";
inline constexpr std::string_view kSpanIdPrefix = "pich_";
inline constexpr std::string_view kTargetType = "video_stream";

// Span kinds, in the order spans that start together are written.
enum class SpanKind { black, freeze, flash, crushed, clipped };
inline constexpr std::array<std::string_view, 5> kSpanKindNames{"black", "freeze", "flash",
                                                               "crushed", "clipped"};

[[nodiscard]] constexpr std::string_view span_kind_name(SpanKind kind) {
  return kSpanKindNames[static_cast<std::size_t>(kind)];
}

// The measured values each kind of span records in `measurements`, all of
// them and no others.
namespace measurement {
inline constexpr std::array<std::string_view, 2> kBlack{"black_area_min", "luma_max"};
inline constexpr std::array<std::string_view, 1> kFreeze{"delta_max"};
inline constexpr std::array<std::string_view, 4> kFlash{
    "transition_count", "transitions_per_window_max", "luminance_change_max", "field_area_max"};
inline constexpr std::array<std::string_view, 2> kCrushed{"crushed_area_max",
                                                          "crushed_area_mean"};
inline constexpr std::array<std::string_view, 2> kClipped{"clipped_area_max",
                                                          "clipped_area_mean"};
}  // namespace measurement

[[nodiscard]] constexpr std::span<const std::string_view> measurement_names(SpanKind kind) {
  switch (kind) {
    case SpanKind::black: return measurement::kBlack;
    case SpanKind::freeze: return measurement::kFreeze;
    case SpanKind::flash: return measurement::kFlash;
    case SpanKind::crushed: return measurement::kCrushed;
    case SpanKind::clipped: return measurement::kClipped;
  }
  return {};
}

}  // namespace svp::vision::picture_health
