#pragma once

// Every threshold of the picture health observations (RC2 §10.8), with the
// reason for its value. They decide which measured spans are written, never a
// verdict about the picture: each span carries its own measured values, and
// the whole policy is recorded in picture_health_summary.json and in the
// processor record, so a reader can tell what a span means and what was not
// reported. Changing a value changes the package: bump kPolicyVersion with it.
//
// Luma thresholds are 8-bit full-range luma codes of the scan raster
// (frame_signals.hpp: BT.709 Y' of gamma-encoded RGB, 0..255). Areas are
// counted in scan raster cells (dense_scan_policy.hpp). Durations are
// microseconds.

#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string_view>

namespace svp::vision::picture_health {

inline constexpr std::string_view kPolicyVersion = "svp-picture-health-v1";

// --- Black -----------------------------------------------------------------
// FFmpeg blackdetect's defaults: a pixel is black at or below 10% of the luma
// range (pix_th 0.10; 10% of 255 is 25.5, so codes up to 25) and a picture is
// black when 98% of it is (pic_th 0.98).
inline constexpr int kBlackLumaCeilingCode = 25;
inline constexpr int kBlackAreaPercent = 98;
// Every black run is reported, however short: a single black frame between two
// shots and black at the head or tail are the observations this layer exists
// for, and black frames, unlike repeated ones, do not arise from normal frame
// rate conversion.
inline constexpr std::int64_t kBlackMinimumDurationUs = 0;

// --- Freeze ----------------------------------------------------------------
// FFmpeg freezedetect's defaults: a frame repeats the held picture when its
// mean absolute difference from the held picture's first frame is at most
// -60 dB of full scale (0.001), and a freeze lasts at least 2 seconds. The
// difference is measured on the scan raster, whose area averaging hides
// changes within a raster cell, so a picture whose only change is fine detail
// or a small moving inset can measure as held where freezedetect at full
// resolution sees a change. Shorter runs of repeated frames are normal
// (frame-rate conversion, animation on twos). A still picture and a frozen one
// measure the same: the span records that the picture did not change.
inline constexpr double kFreezeDeltaCeiling = 0.001;
inline constexpr std::int64_t kFreezeMinimumDurationUs = 2'000'000;

// --- Flash (WCAG 2.3.1 general flash threshold) -----------------------------
// A transition is a change in relative luminance of at least 10% of the
// maximum where the darker state is below 0.80; a flash is a pair of opposing
// transitions. More than three flashes in any one second is more than six
// transitions in a window of one second.
inline constexpr double kFlashLuminanceChange = 0.10;
inline constexpr double kFlashDarkerLuminanceCeiling = 0.80;
inline constexpr std::int64_t kFlashWindowUs = 1'000'000;
inline constexpr int kFlashTransitionsAllowed = 6;
// The cells of one field transition must all change within this long. A
// window holds the transitions that start less than one window after its
// first, so kFlashTransitionsAllowed + 1 transitions fit in one window only
// if the kFlashTransitionsAllowed gaps between them add up to less than the
// window: on average less than window / allowed apart. A change that takes
// longer than that to spread over a field cannot be one of them; a limit
// keeps motion across a detailed picture, whose cells change at unrelated
// moments, from adding up to a transition.
inline constexpr std::int64_t kFlashCoincidenceUs = kFlashWindowUs / kFlashTransitionsAllowed;
// WCAG's 10-degree visual field: 341 x 256 pixels of a 1024 x 768 screen,
// one third of the picture each way. WCAG allows flashes that cover no more
// than 25% of any such field, so a transition counts when it covers more.
// Red flashes (WCAG's second threshold) are not measured.
inline constexpr int kVisualFieldScreenWidth = 1024;
inline constexpr int kVisualFieldScreenHeight = 768;
inline constexpr int kVisualFieldWidth = 341;
inline constexpr int kVisualFieldHeight = 256;
inline constexpr int kFlashFieldAreaPercent = 25;

// The visual field in scan cells, rounded to the nearest cell.
inline constexpr int kFieldCellsWide =
    (dense_scan::kRasterWidth * kVisualFieldWidth + kVisualFieldScreenWidth / 2) /
    kVisualFieldScreenWidth;
inline constexpr int kFieldCellsHigh =
    (dense_scan::kRasterHeight * kVisualFieldHeight + kVisualFieldScreenHeight / 2) /
    kVisualFieldScreenHeight;
inline constexpr int kFieldCells = kFieldCellsWide * kFieldCellsHigh;
// The fewest cells that make more than 25% of a field.
inline constexpr int kFlashFieldCells = kFieldCells * kFlashFieldAreaPercent / 100 + 1;
// A field's transition must also move the field's mean relative luminance, in
// its direction, at least as far as the smallest counted flash moves it:
// kFlashFieldCells cells by kFlashLuminanceChange, the rest unchanged. When
// the camera pans over a detailed picture, or an object moves through the
// field, some cells darken while others brighten, so the field as a whole
// does not; a flash darkens or brightens the field.
inline constexpr double kFlashFieldMeanChange =
    kFlashFieldCells * kFlashLuminanceChange / kFieldCells;

// --- Exposure ----------------------------------------------------------------
// Crushed and clipped cells sit within two codes of the 8-bit floor or
// ceiling. Full-range conversion maps the source's black and white levels to
// codes 0 and 255, and scaling rounds them by at most a code or two, so a cell
// this close to either end holds no measurable detail; a cell further away
// does.
inline constexpr int kCrushedLumaCeilingCode = 2;
inline constexpr int kClippedLumaFloorCode = 253;
// A frame is crushed or clipped when every cell of at least one 10-degree
// visual field placement (the WCAG field above, visual_field.hpp) is: an
// area the viewer's central vision takes in at once. Bars of letterboxed or
// pillarboxed video are narrower than a field and do not count.
// Crushed or clipped for at least one second, the WCAG flash window: anything
// shorter is a transient (a camera flash, a bright cut) that the flash
// observation covers, not an exposure.
inline constexpr std::int64_t kExposureMinimumDurationUs = 1'000'000;

static_assert(kFieldCells > 0 && kFieldCells <= static_cast<int>(dense_scan::kRasterCells));

// The policy as recorded in picture_health_summary.json and provenance.
[[nodiscard]] nlohmann::json policy_to_json();

}  // namespace svp::vision::picture_health
