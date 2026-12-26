#pragma once

// Every threshold of shot boundary detection (RC2 §5.4, §12.2), with the
// reason for its value. The detector reads the dense scan (dense_scan_policy.hpp)
// and implements the PySceneDetect detector families natively: HSV content
// change with an adaptive rolling threshold for cuts, RGB intensity
// thresholding for fades and black, a Y-histogram check for abrupt changes,
// and a minimum shot length. Gradual transitions are recognised as blends: a
// frame of a dissolve is a weighted mix of the frames on either side of it.
// The whole policy is recorded in the timeline processor record. Changing a
// value changes the package: bump kPolicyVersion with it.
//
// Content values are on PySceneDetect's 0..255 scale: the mean, over the scan
// raster, of the absolute hue, saturation and value differences, averaged
// over the three components (hue on its circle). The mean leaves out cells
// that are black in both frames (dense_scan/black_picture.hpp), unless every
// cell is: a title on black, or a picture inside black bars, changes as much
// as what is shown changes, however little of the raster it covers. A
// picture with no black cells is measured over the whole raster, as
// PySceneDetect measures it. Intensities are mean 8-bit RGB codes of the scan
// raster.
//
// Frame counts are given at kReferenceFrameRate, the rate PySceneDetect's
// frame-based defaults were set for, and scaled to the source's own frame
// duration (frames_at_source_rate), so every rule covers the same time at any
// frame rate.

#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace svp::vision::shot_detection {

inline constexpr std::string_view kPolicyVersion = "svp-shot-detection-v1";

// Content values run from 0 (identical) to this (every component opposite).
inline constexpr double kContentScale = 255.0;

// --- Frame rate ---------------------------------------------------------------
// PySceneDetect counts its defaults in frames of typical 30 fps video.
inline constexpr std::int64_t kReferenceFrameRate = 30;
// A source that states no usable frame rate is measured as if it ran at the
// reference rate; the processor record says so.

// --- Cuts: content change over a run of frames -------------------------------
// A frame takes part in a change run when it differs from the frame before by
// at least this much: PySceneDetect AdaptiveDetector's min_content_val.
inline constexpr double kRunMinContent = 15.0;
// A run counts only when it stands out from its surroundings: its mean change
// is at least this many times the mean change of the frames around it
// (AdaptiveDetector's adaptive_threshold), which keeps steady fast motion, a
// pan or a shaking camera, from reading as cuts.
inline constexpr double kAdaptiveRatio = 3.0;
// Frames on each side of the run that set its surroundings (AdaptiveDetector's
// window_width).
inline constexpr std::size_t kAdaptiveWindowReferenceFrames = 2;
// The frames on either side of a run must differ as much as a cut does:
// content at least ContentDetector's default threshold, or a luma histogram
// correlation at or below HistogramDetector's (1 - its 0.05 threshold). One
// check alone misses cuts between shots of the same colours or the same
// brightness distribution.
inline constexpr double kCutContent = 27.0;
inline constexpr double kCutHistogramCorrelation = 0.95;
// Longest run read as one transition: about 0.3 s, which holds the quick
// cross-fades and whip transitions of fast-cut video (3 to 6 frames). Longer
// change is motion or a gradual transition, which the blend test below reads;
// inside it, each frame is a hard cut when its own change stands out from the
// frames around it by kAdaptiveRatio and differs as a cut does, as
// AdaptiveDetector tests every frame: a cut into or out of fast motion.
inline constexpr std::size_t kMaxRunReferenceFrames = 9;
// A run is a hard cut at its largest change when that change is at least
// kAdaptiveRatio times every other change in the run: the same test of
// standing out, applied inside the run, for one cut with motion beside it.

// --- Fades and black: RGB intensity thresholding ------------------------------
// A frame is dark when it is a black picture, the dense scan's one definition
// that picture health shares (dense_scan/black_picture.hpp).
// black_frame_ratio counts these frames. Cuts and blends between two dark
// frames are found like any other: a dark picture, such as a title on black
// or a night scene, still changes.
// The frames just before a dark run fade out when they darken steadily for at
// least this many frames and the last of them keeps at most kFadeFloor of the
// brightness the darkening started from; otherwise the picture cut to black.
// The same rule, mirrored, tells a fade in from a cut from black. Four frames
// (about 0.13 s) is a ramp the eye follows, longer than the frame or two a
// codec takes to settle on a cut; halving the brightness keeps a picture that
// only dims a little before a cut to black from counting as a fade.
inline constexpr std::size_t kFadeMinReferenceFrames = 4;
inline constexpr double kFadeFloor = 0.5;
// Black held longer than this (2 s) is a shot of its own, such as a black
// slate or a picture too dark to tell from black, with a boundary where it
// starts and one where it ends; at the head or tail of the source, the one
// boundary between it and the picture. A search for what is shown then finds
// the first and last pictures as shots of their own, and black as black. Editors hold black between
// shots for up to about a second; the margin leaves room for a held fade.
// Shorter black is the middle of one transition, unless a cut or blend
// inside it shows dark pictures of their own (short_dark_runs.hpp).
inline constexpr std::size_t kMaxBlackTransitionReferenceFrames = 60;

// --- Gradual transitions: blends ----------------------------------------------
// Each frame is tested as the end of windows of these lengths, about 0.27,
// 0.53, 1.07 and 2.13 s: every dissolve of up to about 2 s fits a window at
// most twice its length.
inline constexpr std::array<std::size_t, 4> kBlendWindowReferenceFrames{8, 16, 32, 64};
// The frames at the two ends of a window must differ as a cut does.
inline constexpr double kBlendMinContent = kCutContent;
// The frames at a quarter, half and three quarters of the window must each be
// a mix (1 - a) * start + a * end of the end frames: the mean absolute error
// of the best mix is at most this fraction of the mean difference between the
// ends, so the mix explains about two thirds of that difference or more. A
// dissolve frame is such a mix up to compression noise and the scan's area
// averaging; motion fails it, because a moved picture is not a mix of two
// pictures, and its error stays near the whole difference.
inline constexpr double kBlendMaxResidual = 0.35;
// The middle frame must mix the ends substantially, and the mix must not run
// backwards. A window that holds a hard cut has a middle frame equal to one
// end (a share of 0 or 1); a fifth of margin on each side keeps such windows,
// and noise around them, out, while a window placed anywhere over the middle
// three fifths of a dissolve still passes.
inline constexpr double kBlendMinMiddleShare = 0.2;
inline constexpr double kBlendMaxMiddleShare = 0.8;
// A window's change must also stand out from the picture around it: at least
// kAdaptiveRatio times the change over a window of the same length just
// before it or just after it, whichever is steadier, as a cut stands out from
// its surroundings. In a shot that keeps moving a little, such as people
// talking and gesturing, a short window can fit a mix by chance; the change
// beside it is about as large, while the shots beside a dissolve are steady
// next to the dissolve itself. A side between a dark frame and one that is
// not, or that runs past the source, is not measured; a window with neither
// side is kept. A window between a dark frame and one that is not is a fade,
// not a blend.

// A blended transition's boundary, the first frame of the incoming shot, is
// the first frame that holds more of the incoming picture than of the
// outgoing one.
inline constexpr double kBlendBoundaryShare = 0.5;

// --- Shots ----------------------------------------------------------------------
// Transitions closer than this are one transition, and no shot is shorter,
// the first and last included: PySceneDetect's min_scene_len (15 frames,
// 0.5 s at 30 fps).
inline constexpr std::size_t kMinShotReferenceFrames = 15;

// Frames covering the time `reference_frames` covers at kReferenceFrameRate,
// at the source's nominal frame duration; at least one.
[[nodiscard]] std::size_t frames_at_source_rate(
    std::size_t reference_frames, std::optional<std::int64_t> frame_duration_us);

// Every frame count of the policy at one source's frame rate.
struct SourceFrameCounts {
  std::size_t adaptive_window = 0;
  std::size_t max_run = 0;
  std::size_t fade_min = 0;
  std::size_t max_black_transition = 0;
  std::array<std::size_t, kBlendWindowReferenceFrames.size()> blend_windows{};
  std::size_t min_shot = 0;
  // Longest fade ramp measured: with the frame before it, a ramp spans at most
  // the longest blend window, the longest gradual change the policy reads.
  std::size_t longest_fade = 0;
  // Recent frames the detector keeps whole: enough for the longest blend
  // window with a window of the same length on each side, and for a change
  // run with its surroundings.
  std::size_t kept_frames = 0;
};
[[nodiscard]] SourceFrameCounts source_frame_counts(std::optional<std::int64_t> frame_duration_us);

// The policy, for provenance.
[[nodiscard]] nlohmann::json policy_to_json();

}  // namespace svp::vision::shot_detection
