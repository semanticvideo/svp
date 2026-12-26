#pragma once

// Every threshold of the camera shake observations (RC2 §10.9), with the
// reason for its value. The camera's motion is measured on the dense scan's
// motion raster (dense_scan_policy.hpp), split into an intentional path and
// jitter, and reported as spans that record what was measured; the limit only
// marks which spans reach it. The whole policy is recorded in
// camera_shake_summary.json and in the processor record. Changing a value
// changes the package: bump kPolicyVersion with it.
//
// Distances on the raster are raster pixels. Every tolerance below was set
// on the raster size in dense_scan_policy.hpp; a raster of another size needs
// them set again.

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace svp::vision::camera_shake {

inline constexpr std::string_view kPolicyVersion = "svp-camera-shake-v1";

// --- Points to track ---------------------------------------------------------
// Points are picked per cell of a grid over the raster, at most a few per
// cell, so every part of the picture gets a say in the camera's motion: a
// subject in sharp focus carries most of a picture's detail and would
// otherwise outvote the defocused background it moves against. 16 x 9 cells
// are square on a 16:9 raster.
inline constexpr int kGridCellsWide = 16;
inline constexpr int kGridCellsHigh = 9;
inline constexpr int kPointsPerCell = 3;
// A corner is kept when its strength is at least this share of the strongest
// corner in its cell (Shi-Tomasi quality level). The share is low so that a
// soft background, such as a defocused wall, still gives points.
inline constexpr double kCornerQuality = 0.002;
inline constexpr double kPointSpacingPx = 5.0;
inline constexpr int kCornerBlockPx = 3;

// --- Tracking ----------------------------------------------------------------
// Pyramidal Lucas-Kanade: a 15 px window over 3 pyramid levels follows a
// point that moves up to about 15 * 2^3 = 120 px (over a third of the raster
// width) between frames, more than any camera moves in a frame.
inline constexpr int kTrackWindowPx = 15;
inline constexpr int kTrackPyramidLevels = 3;
inline constexpr int kTrackIterations = 30;
inline constexpr double kTrackPrecisionPx = 0.01;
// A point is tracked forward and back again; one that does not return to
// within half a pixel of where it started was lost, as at an edge that
// slides along itself or behind something that moves.
inline constexpr double kRoundTripLimitPx = 0.5;

// --- Camera motion between two frames ----------------------------------------
// The camera's motion is the similarity motion (shift, scale and rotation of
// the whole picture) that the most tracked points follow, found by RANSAC
// within a quarter pixel.
inline constexpr double kFitTolerancePx = 0.25;
inline constexpr int kFitIterations = 2000;
inline constexpr double kFitConfidence = 0.999;
// A subject that moves a fraction of a pixel a frame stays within that
// tolerance of a still background from one frame to the next, and a sharp
// subject carries more points than a plain wall, so it would pull the fit
// along. The points are therefore also tracked back to the frame this long
// before, and the fit takes only the points that follow one similarity
// motion over that span within the same tolerance: the background. A
// subject is left out once it moves more than the tolerance over the span,
// a quarter pixel in a third of a second, about 4 arc minutes a second in
// the viewing geometry below, well under the deliberate motion of a shot
// (kDeliberateMotionArcminPerSecond). A longer span leaves out slower
// subjects but loses more points to a moving camera's parallax. When the
// earlier frame is too far back (the first frames of the scan), shows
// another picture (a cut), or fewer than kMinimumTrackedPoints points follow
// one motion over the span, the fit takes every tracked point.
inline constexpr std::int64_t kBackgroundSpanUs = 333'333;
// Frames back to the earlier frame: the span at the stream's stated frame
// rate, at least one frame; 0 (no span) for a stream with no stated rate.
[[nodiscard]] std::size_t background_span_frames(std::optional<std::int64_t> frame_duration_us);
// The motion is measured when at least two thirds of the tracked points
// follow it to within one pixel: then no other motion of the picture is
// followed by even half as many points. A frame where it is not, such as an
// on-screen panel sliding over half a screen recording, or too few points,
// has no measured motion; its motion is taken from the measured frames on
// either side (camera_path.hpp). The looser tolerance lets a moving camera's
// parallax, which no single similarity motion fits exactly, still count.
inline constexpr double kAgreementTolerancePx = 1.0;
inline constexpr std::size_t kAgreementNumerator = 2;
inline constexpr std::size_t kAgreementDenominator = 3;
// Below this many tracked points a handful of tracks would decide the motion.
inline constexpr std::size_t kMinimumTrackedPoints = 16;

// --- Viewing geometry ----------------------------------------------------------
// Displacements are compared with what a viewer sees through the viewing
// geometry WCAG uses for its 10-degree visual field (picture_health_policy.hpp):
// 341 pixels of a 1024-pixel-wide screen subtend 10 degrees, so the picture is
// about 30 degrees wide, about what a viewer sees of a television at three
// picture heights. The picture's height subtends its width's angle divided by
// its display aspect ratio.
inline constexpr double kVisualFieldDegrees = 10.0;
inline constexpr double kPictureWidthDegrees =
    kVisualFieldDegrees * picture_health::kVisualFieldScreenWidth /
    picture_health::kVisualFieldWidth;
inline constexpr double kArcminPerDegree = 60.0;

// --- Intentional path and jitter -----------------------------------------------
// The intentional path is fitted to the camera path around each frame by a
// quadratic in time, weighted by a tricube kernel over a window of 1.5
// seconds centred on the frame (local regression, Cleveland 1979). A
// quadratic follows a camera that holds still, moves steadily, or speeds up
// and slows down into and out of a move, the three kinds of segment
// Grundmann, Kwatra and Essa (CVPR 2011) build an intentional camera path
// from, so easing into a pan is not jitter. Jitter is the path's distance
// from the fit. Over this window a 0.5 Hz sway stays almost all in the
// intentional path, a third of a 1 Hz sway's amplitude is jitter, and from
// 1.5 Hz up nine tenths or more is: hand shake spans about 1 to 20 Hz, most
// visibly 3 to 9 Hz, in the image stabilisation literature. A pan eased in
// over a second at 3 percent of the width a second keeps its jitter under a
// fifth of the shake limit; a much faster move started or stopped within
// half a second can reach it. Near either end of a measured stretch the
// window shrinks to stay centred.
inline constexpr std::int64_t kSmoothingWindowUs = 1'500'000;
inline constexpr int kPathFitDegree = 2;
// Jitter is judged by its root-mean-square over one second centred on each
// frame: long enough to hold a full cycle of the slowest jitter the fit
// leaves, short enough to place shake within a second.
inline constexpr std::int64_t kRmsWindowUs = 1'000'000;
// A stretch shorter than one jitter window has no measured motion.
inline constexpr std::int64_t kMinimumStretchUs = kRmsWindowUs;

// --- Shake limit ---------------------------------------------------------------
// A frame's jitter reaches the limit when its root-mean-square displacement
// over the jitter window centred on it is at least one arc minute: the
// smallest displacement a viewer at rest sees, which video stability
// assessment takes as the threshold of visible jitter (Huang, Zhang and
// Zhao, CN105812788A, after Peli and Garcia-Perez, Experimental Brain
// Research 2003). Spans record the measured jitter whether or not it
// reaches the limit.
inline constexpr double kShakeLimitArcmin = 1.0;

// --- Dominant motion of a shot ---------------------------------------------------
// A shot's camera is static unless its intentional path carries the picture
// at least 20 arc minutes a second, on average over the shot's measured
// frames, along one motion: pan, tilt, zoom or roll. That is the classical
// limit at which motion is seen without a still reference (Aubert, 1886:
// about 10 to 20 arc minutes a second, against 1 to 2 with one); slower
// motion is seen only against the edge of the frame, as the drift of a
// handheld camera holding its framing. Zoom and roll are measured by how far
// they move the middle of the picture's side edges.
inline constexpr double kDeliberateMotionArcminPerSecond = 20.0;

// The policy as recorded in the summary and the processor record.
[[nodiscard]] nlohmann::json policy_to_json();

}  // namespace svp::vision::camera_shake
