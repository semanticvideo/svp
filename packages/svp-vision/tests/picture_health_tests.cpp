// Picture health spans (RC2 §10.8) from synthetic scan frames: each test
// builds the frames a policy rule is about and checks the spans it yields.

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/picture_health/flash_transitions.hpp"
#include "svp/vision/picture_health/held_picture.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace dense_scan = svp::vision::dense_scan;
namespace picture_health = svp::vision::picture_health;
using picture_health::SpanKind;
using Frame = std::vector<std::uint8_t>;

// A 30 fps clock in whole microseconds, as a 30 fps source with a 1/30 s
// timebase gives.
constexpr std::int64_t kFrameUs = 33'333;
constexpr std::int64_t kSecondUs = 1'000'000;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

std::size_t frames_in(std::int64_t duration_us) {
  return static_cast<std::size_t>((duration_us + kFrameUs - 1) / kFrameUs);
}

Frame flat(std::uint8_t level) { return Frame(dense_scan::kFrameBytes, level); }

// A detailed mid-grey picture, `lift` codes brighter.
Frame still(std::size_t lift) {
  Frame frame(dense_scan::kFrameBytes);
  for (std::size_t at = 0; at < frame.size(); ++at) {
    frame[at] = static_cast<std::uint8_t>(80 + (at * 7) % 96 + lift);
  }
  return frame;
}

// The detailed picture with a few codes of noise that changes with `seed`, as
// a camera gives it: never black, frozen, crushed, clipped, or flashing.
constexpr std::size_t kNoiseCodes = 4;
Frame textured(std::size_t seed) {
  Frame frame = still(0);
  for (std::size_t at = 0; at < frame.size(); ++at) {
    frame[at] = static_cast<std::uint8_t>(frame[at] + (at * 3 + seed) % kNoiseCodes);
  }
  return frame;
}

// `frame` with a `cells_wide` x `cells_high` block of cells set to `level`,
// at the top, from column `left`; columns off the raster are left out.
Frame with_block(Frame frame, int cells_wide, int cells_high, std::uint8_t level, int left = 0) {
  for (int y = 0; y < cells_high; ++y) {
    for (int x = std::max(left, 0); x < std::min(left + cells_wide, dense_scan::kRasterWidth);
         ++x) {
      const auto cell = static_cast<std::size_t>(y * dense_scan::kRasterWidth + x);
      for (std::size_t channel = 0; channel < dense_scan::kBytesPerPixel; ++channel) {
        frame[cell * dense_scan::kBytesPerPixel + channel] = level;
      }
    }
  }
  return frame;
}

// `frame` with `rows` full raster rows from `first_row` set to `level`.
Frame with_rows(Frame frame, int first_row, int rows, std::uint8_t level) {
  const auto begin = static_cast<std::size_t>(first_row * dense_scan::kRasterWidth) *
                     dense_scan::kBytesPerPixel;
  const auto count = static_cast<std::size_t>(rows * dense_scan::kRasterWidth) *
                     dense_scan::kBytesPerPixel;
  std::fill_n(frame.begin() + static_cast<std::ptrdiff_t>(begin), count, level);
  return frame;
}

std::vector<picture_health::PictureSpan> spans_of(const std::vector<Frame>& frames) {
  dense_scan::FrameSignalExtractor signals;
  picture_health::HeldPictureTracker held;
  picture_health::FlashTransitionTracker flashes(picture_health::coincidence_frames(kFrameUs));
  std::vector<picture_health::PictureFrameMeasure> measures;
  std::vector<std::optional<std::int64_t>> times;
  for (std::size_t index = 0; index < frames.size(); ++index) {
    const dense_scan::DenseScanFrame frame{.index = index, .rgb = frames[index]};
    measures.push_back(
        picture_health::measure_picture(frame, signals.measure(frame), held.measure(frame)));
    flashes.add(frame);
    times.emplace_back(static_cast<std::int64_t>(index) * kFrameUs);
  }
  return picture_health::find_picture_spans(
      measures, picture_health::frame_intervals(times, kFrameUs), flashes.transitions());
}

std::vector<picture_health::PictureSpan> of_kind(
    const std::vector<picture_health::PictureSpan>& spans, SpanKind kind) {
  std::vector<picture_health::PictureSpan> found;
  for (const auto& span : spans) {
    if (span.kind == kind) found.push_back(span);
  }
  return found;
}

void append(std::vector<Frame>& frames, std::size_t count,
            const std::function<Frame(std::size_t)>& make) {
  for (std::size_t index = 0; index < count; ++index) frames.push_back(make(frames.size()));
}

void test_black_at_head_and_tail() {
  std::vector<Frame> frames;
  append(frames, 10, [](std::size_t) { return flat(0); });
  append(frames, 60, textured);
  append(frames, 1, [](std::size_t) { return flat(0); });
  append(frames, 60, textured);
  append(frames, 15, [](std::size_t) { return flat(12); });
  const auto black = of_kind(spans_of(frames), SpanKind::black);
  require(black.size() == 3, "black at the head, a single black frame, and black at the tail");
  require(black[0].starts_at_head && !black[0].ends_at_tail && black[0].start_us == 0 &&
              black[0].end_us == 10 * kFrameUs,
          "head black spans the first frames");
  require(black[1].frame_count == 1 && !black[1].starts_at_head && !black[1].ends_at_tail,
          "one black frame between pictures is a span of its own");
  require(black[2].ends_at_tail && black[2].end_us == static_cast<std::int64_t>(frames.size()) * kFrameUs,
          "tail black ends with the last frame's nominal duration");
  require(of_kind(spans_of(frames), SpanKind::crushed).empty(), "black is never also crushed");
}

void test_freeze_needs_its_minimum_duration() {
  const std::size_t held = frames_in(picture_health::kFreezeMinimumDurationUs);
  std::vector<Frame> frames;
  append(frames, 20, textured);
  // One frame short of the minimum: the held picture's first frame plus repeats.
  append(frames, held - 1, [](std::size_t) { return still(kNoiseCodes); });
  append(frames, 20, textured);
  append(frames, held + 5, [](std::size_t) { return still(2 * kNoiseCodes); });
  append(frames, 20, textured);
  const auto freezes = of_kind(spans_of(frames), SpanKind::freeze);
  require(freezes.size() == 1, "only the held picture that lasts the minimum is a freeze");
  require(freezes[0].frame_count == held + 5 &&
              freezes[0].start_us == static_cast<std::int64_t>(20 + held - 1 + 20) * kFrameUs,
          "a freeze starts at the first frame of the held picture");
  require(freezes[0].measurements.at("delta_max").get<double>() == 0.0,
          "identical frames differ by nothing");
}

// `transitions` alternating full-field flashes inside one second.
std::vector<Frame> flashing(std::size_t transitions) {
  std::vector<Frame> frames;
  append(frames, 30, textured);
  const std::size_t hold = frames_in(kSecondUs) / (transitions + 1);
  bool bright = false;
  for (std::size_t transition = 0; transition < transitions; ++transition) {
    bright = !bright;
    append(frames, hold, [bright](std::size_t) { return flat(bright ? 230 : 20); });
  }
  append(frames, 30, [bright](std::size_t) { return flat(bright ? 230 : 20); });
  return frames;
}

void test_flash_threshold() {
  const auto allowed = static_cast<std::size_t>(picture_health::kFlashTransitionsAllowed);
  require(of_kind(spans_of(flashing(allowed)), SpanKind::flash).empty(),
          "three flashes in a second are within the threshold");
  const auto spans = of_kind(spans_of(flashing(allowed + 2)), SpanKind::flash);
  require(spans.size() == 1, "more than three flashes in a second make one span");
  require(spans[0].measurements.at("transitions_per_window_max").get<std::size_t>() > allowed,
          "the span records the transitions it counted");
  require(spans[0].measurements.at("field_area_max").get<double>() == 1.0,
          "a full-picture flash covers whole fields");
}

void test_small_flashes_are_not_counted() {
  // A flashing block covering no more than a quarter of a visual field.
  const int wide = picture_health::kFieldCellsWide;
  const int high = (picture_health::kFlashFieldCells - 1) / wide;
  require(wide * high < picture_health::kFlashFieldCells, "the block is below the field area");
  std::vector<Frame> frames;
  for (std::size_t index = 0; index < frames_in(2 * kSecondUs); ++index) {
    frames.push_back(with_block(flat(40), wide, high, index % 4 < 2 ? 250 : 0));
  }
  require(of_kind(spans_of(frames), SpanKind::flash).empty(),
          "flashes within a quarter of a field are not counted");
}

void test_a_slowly_changing_picture_is_not_frozen() {
  // One more cell turns bright each frame, as a drawing grows: each frame
  // differs from the one before by far less than the freeze ceiling, but the
  // picture keeps changing.
  std::vector<Frame> frames;
  append(frames, frames_in(3 * picture_health::kFreezeMinimumDurationUs),
         [](std::size_t index) {
           Frame frame = still(kNoiseCodes);
           std::fill_n(frame.begin(), (index + 1) * dense_scan::kBytesPerPixel, 255);
           return frame;
         });
  require(of_kind(spans_of(frames), SpanKind::freeze).empty(),
          "a picture that keeps changing slowly is not frozen");
}

void test_motion_is_not_a_flash() {
  // A dark object a field high crosses the detailed picture again and again,
  // darkening and then brightening each area it passes, once per crossing.
  constexpr int kObjectWide = 16;
  constexpr int kCellsPerFrame = 2;
  constexpr int kPath = dense_scan::kRasterWidth + kObjectWide;
  std::vector<Frame> frames;
  append(frames, frames_in(3 * kSecondUs), [](std::size_t index) {
    const int left = static_cast<int>(index) * kCellsPerFrame % kPath - kObjectWide;
    return with_block(textured(index), kObjectWide, picture_health::kFieldCellsHigh, 0, left);
  });
  require(of_kind(spans_of(frames), SpanKind::flash).empty(),
          "an object moving across the picture is not a flash");
}

void test_a_pan_is_not_a_flash() {
  // High-contrast vertical stripes slide sideways a cell a frame, as a pan
  // over a detailed picture: every cell keeps darkening and brightening, but
  // each field always holds the same share of dark and light.
  constexpr int kPeriod = picture_health::kFieldCellsWide / 3;
  static_assert(picture_health::kFieldCellsWide % kPeriod == 0);
  constexpr int kDarkColumns = kPeriod / 2;
  std::vector<Frame> frames;
  append(frames, frames_in(3 * kSecondUs), [](std::size_t index) {
    Frame frame = flat(0);
    for (int y = 0; y < dense_scan::kRasterHeight; ++y) {
      for (int x = 0; x < dense_scan::kRasterWidth; ++x) {
        const bool dark = (x + static_cast<int>(index)) % kPeriod < kDarkColumns;
        const auto cell = static_cast<std::size_t>(y * dense_scan::kRasterWidth + x);
        std::fill_n(frame.begin() + static_cast<std::ptrdiff_t>(cell * dense_scan::kBytesPerPixel),
                    dense_scan::kBytesPerPixel, dark ? 20 : 220);
      }
    }
    return frame;
  });
  require(of_kind(spans_of(frames), SpanKind::flash).empty(),
          "a pan over a detailed picture is not a flash");
}

void test_exposure_needs_a_field_for_its_duration() {
  const int wide = picture_health::kFieldCellsWide;
  const int high = picture_health::kFieldCellsHigh;
  const std::size_t long_enough = frames_in(picture_health::kExposureMinimumDurationUs);
  std::vector<Frame> frames;
  append(frames, 10, textured);
  append(frames, long_enough + 3, [&](std::size_t seed) {
    return with_block(textured(seed), wide, high, 255);
  });
  append(frames, 10, textured);
  append(frames, long_enough - 2, [&](std::size_t seed) {
    return with_block(textured(seed), wide, high, 0);
  });
  append(frames, 10, textured);
  append(frames, long_enough + 3, [&](std::size_t seed) {
    return with_block(textured(seed), wide, high - 1, 255);
  });
  append(frames, 10, textured);
  // Letterbox bars: far more crushed cells than a field holds, but no field
  // fits inside a bar.
  append(frames, long_enough + 3, [&](std::size_t seed) {
    const Frame top = with_rows(textured(seed), 0, high - 1, 0);
    return with_rows(top, dense_scan::kRasterHeight - (high - 1), high - 1, 0);
  });
  const auto spans = spans_of(frames);
  const auto clipped = of_kind(spans, SpanKind::clipped);
  require(clipped.size() == 1 && clipped[0].frame_count == long_enough + 3,
          "a clipped field for long enough is one span; a smaller area is none");
  require(clipped[0].measurements.at("clipped_area_max").get<double>() ==
              static_cast<double>(wide * high) / dense_scan::kRasterCells,
          "the span records the clipped area");
  require(of_kind(spans, SpanKind::crushed).empty(),
          "a crushed field too short and bars narrower than a field are no span");
}

void test_untimed_frames_belong_to_no_span() {
  const std::vector<std::optional<std::int64_t>> times{0, kFrameUs, std::nullopt, 3 * kFrameUs};
  const auto intervals = picture_health::frame_intervals(times, std::nullopt);
  require(!intervals[2], "a frame without a time has no interval");
  require(intervals[1]->end_us == 3 * kFrameUs, "a frame lasts until the next timed frame");
  require(intervals[3]->end_us == 5 * kFrameUs,
          "without a nominal duration the last frame lasts the gap before it");
}

}  // namespace

int main() {
  try {
    test_black_at_head_and_tail();
    test_freeze_needs_its_minimum_duration();
    test_flash_threshold();
    test_small_flashes_are_not_counted();
    test_a_slowly_changing_picture_is_not_frozen();
    test_motion_is_not_a_flash();
    test_a_pan_is_not_a_flash();
    test_exposure_needs_a_field_for_its_duration();
    test_untimed_frames_belong_to_no_span();
  } catch (const std::exception& error) {
    std::cerr << "picture health test failed: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
