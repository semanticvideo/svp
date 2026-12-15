#pragma once

// Checks of recorded face boxes against each other and the policy. A package
// holds a box rounded to six decimals of the frame, not the box the builder
// measured, so every check here accepts what some box that rounds to the
// recorded one would give, and nothing else.

#include "svp/vision/face_capture/face_geometry.hpp"

#include <array>
#include <cstdint>

namespace svp::validation::face_capture {

// [x0, y0, x1, y1] as fractions of the frame, as box_norm and crop_box_norm
// record them.
using NormalizedBox = std::array<double, 4>;
using PixelBox = std::array<std::int64_t, 4>;

// How far a recorded fraction of the frame may be from the measured one: one
// unit of its sixth decimal. Rounding moves it by at most half of that; the
// other half is far more than the arithmetic on both sides can lose. On the
// largest face frame this is under a hundredth of a pixel.
inline constexpr double kNormalizedTolerance = 1e-6;

// Whether the box has a positive width and height.
[[nodiscard]] bool has_area(const NormalizedBox& box);
[[nodiscard]] bool has_area(const PixelBox& box);

// Whether `pixels` is the box on the `raster` (RC2 §13.5.1 rule 4).
[[nodiscard]] bool matches_raster_box(const PixelBox& pixels, const NormalizedBox& box,
                                      const svp::vision::face_capture::FrameSize& face_frame,
                                      const svp::vision::face_capture::FrameSize& raster);

// Whether the box reaches the policy's minimum face height.
[[nodiscard]] bool tall_enough(const NormalizedBox& box,
                               const svp::vision::face_capture::FrameSize& face_frame,
                               const svp::vision::face_capture::FrameSize& source_display);

// Whether two boxes of one frame overlap so much that the policy keeps only
// one of them.
[[nodiscard]] bool is_duplicate(const NormalizedBox& left, const NormalizedBox& right,
                                const svp::vision::face_capture::FrameSize& face_frame);

// Whether the policy may link the two boxes: their overlap and their heights.
[[nodiscard]] bool may_link(const NormalizedBox& earlier, const NormalizedBox& later,
                            const svp::vision::face_capture::FrameSize& face_frame);

// Whether `crop` is the snapshot square of the box (RC2 §13.5.2 Snapshots).
[[nodiscard]] bool matches_snapshot_square(
    const NormalizedBox& crop, const NormalizedBox& box,
    const svp::vision::face_capture::FrameSize& face_frame);

}  // namespace svp::validation::face_capture
