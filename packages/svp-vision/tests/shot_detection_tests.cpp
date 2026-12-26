// Shot boundary detection (RC2 §5.4, §12.2) from synthetic scan frames: each
// test builds the edit a detector family is about and checks the shots it
// yields.

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/shot_detection/detected_shots.hpp"
#include "svp/vision/shot_detection/frame_comparison.hpp"
#include "svp/vision/shot_detection/shot_boundary_detector.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace dense_scan = svp::vision::dense_scan;
namespace shots = svp::vision::shot_detection;
using shots::CutType;
using Frame = std::vector<std::uint8_t>;

// A 30 fps clock in whole microseconds.
constexpr std::int64_t kFrameUs = 33'333;
// Frames each shot of a test edit lasts: longer than the minimum shot.
constexpr std::size_t kShotFrames = 40;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

// A colourful picture that differs for every `seed`, with a few codes of noise
// that change with `noise`, as a camera gives it. `shift` moves it sideways by
// whole raster cells, as a pan does.
Frame picture(std::size_t seed, std::size_t noise, std::size_t shift = 0) {
  constexpr std::size_t kBase = 30;
  constexpr std::size_t kRange = 200;
  constexpr std::size_t kNoiseCodes = 3;
  Frame frame(dense_scan::kFrameBytes);
  for (std::size_t y = 0; y < static_cast<std::size_t>(dense_scan::kRasterHeight); ++y) {
    for (std::size_t x = 0; x < static_cast<std::size_t>(dense_scan::kRasterWidth); ++x) {
      const std::size_t u = x + shift;
      const std::size_t at = (y * dense_scan::kRasterWidth + x) * dense_scan::kBytesPerPixel;
      const std::size_t grain = (at + noise) % kNoiseCodes;
      frame[at] = static_cast<std::uint8_t>(kBase + (u * 37 + seed * 61) % kRange + grain);
      frame[at + 1] = static_cast<std::uint8_t>(kBase + (y * 53 + seed * 17) % kRange + grain);
      frame[at + 2] = static_cast<std::uint8_t>(kBase + ((u + y) * 29 + seed * 7) % kRange + grain);
    }
  }
  return frame;
}

Frame black() { return Frame(dense_scan::kFrameBytes, 0); }

Frame mix(const Frame& from, const Frame& to, double share) {
  Frame frame(from.size());
  for (std::size_t at = 0; at < frame.size(); ++at) {
    frame[at] = static_cast<std::uint8_t>(std::lround((1.0 - share) * from[at] + share * to[at]));
  }
  return frame;
}

// `count` frames of shot `seed`, their noise numbered on from the frames already there.
void append_shot(std::vector<Frame>& frames, std::size_t seed, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) frames.push_back(picture(seed, frames.size()));
}

struct Detected {
  std::vector<shots::Transition> boundaries;
  std::vector<shots::DetectedShot> shots;
};

Detected detect(const std::vector<Frame>& frames) {
  shots::ShotBoundaryDetector detector(kFrameUs);
  dense_scan::FrameSignalExtractor signals;
  std::vector<std::optional<std::int64_t>> pts;
  for (std::size_t index = 0; index < frames.size(); ++index) {
    const dense_scan::DenseScanFrame frame{.index = index, .rgb = frames[index]};
    detector.add(frame, signals.measure(frame));
    pts.push_back(static_cast<std::int64_t>(index) * kFrameUs);
  }
  Detected detected;
  detected.boundaries = detector.finish();
  detected.shots = shots::make_shots(detected.boundaries, pts, detector.dark_frames(),
                                     static_cast<std::int64_t>(frames.size()) * kFrameUs);
  return detected;
}

void require_one_boundary(const Detected& detected, CutType out, CutType in) {
  require(detected.boundaries.size() == 1,
          "one boundary, not " + std::to_string(detected.boundaries.size()));
  require(detected.boundaries[0].out == out && detected.boundaries[0].in == in,
          "cut types " + std::string(shots::cut_type_name(detected.boundaries[0].out)) + "/" +
              std::string(shots::cut_type_name(detected.boundaries[0].in)));
}

void test_hard_cut_starts_a_shot_at_its_frame() {
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  append_shot(frames, 2, kShotFrames);
  const Detected detected = detect(frames);
  require_one_boundary(detected, CutType::hard_cut, CutType::hard_cut);
  require(detected.boundaries[0].boundary == kShotFrames, "the cut is the first frame of shot 2");

  require(detected.shots.size() == 2, "two shots");
  const shots::DetectedShot& first = detected.shots[0];
  const shots::DetectedShot& second = detected.shots[1];
  require(first.start_us == 0 && first.cut_in == CutType::source_start, "shot 1 starts the source");
  require(first.last_frame == kShotFrames - 1 && first.end_us == second.start_us,
          "shot 1 ends where shot 2 starts");
  require(second.first_frame == kShotFrames &&
              second.start_us == static_cast<std::int64_t>(kShotFrames) * kFrameUs,
          "shot 2 starts at the cut frame's time");
  require(second.cut_out == CutType::source_end &&
              second.end_us == static_cast<std::int64_t>(frames.size()) * kFrameUs,
          "shot 2 ends the source");
  require(first.visual_change_score == 0.0 && second.visual_change_score >= shots::kCutContent,
          "the cut's change is the second shot's");
}

void test_steady_pan_is_one_shot() {
  // Every frame changes a lot, steadily: motion, not a cut or a dissolve.
  constexpr std::size_t kPanFrames = 120;
  std::vector<Frame> frames;
  for (std::size_t i = 0; i < kPanFrames; ++i) frames.push_back(picture(1, i, i));
  const Detected detected = detect(frames);
  require(detected.boundaries.empty(), "a pan has no boundary");
  require(detected.shots.size() == 1, "a pan is one shot");
}

// A pan over smooth colour waves, a cell a frame: every frame changes by at
// least kRunMinContent, steadily, so its frames make one change run longer
// than a transition, as a fast camera move does.
std::vector<Frame> fast_pan(std::size_t frames) {
  constexpr double kPeriodCells = 16.0;
  constexpr double kMid = 128.0;
  constexpr double kAmplitude = 100.0;
  constexpr std::array<double, 3> kChannelPhase{0.0, 2.1, 4.2};
  const double turn = 2.0 * std::acos(-1.0);
  std::vector<Frame> pan;
  for (std::size_t i = 0; i < frames; ++i) {
    Frame frame(dense_scan::kFrameBytes);
    for (std::size_t y = 0; y < static_cast<std::size_t>(dense_scan::kRasterHeight); ++y) {
      for (std::size_t x = 0; x < static_cast<std::size_t>(dense_scan::kRasterWidth); ++x) {
        const double phase = turn * (static_cast<double>(x + i) / kPeriodCells +
                                     static_cast<double>(y) / (2.0 * kPeriodCells));
        const std::size_t at = (y * dense_scan::kRasterWidth + x) * dense_scan::kBytesPerPixel;
        for (std::size_t c = 0; c < kChannelPhase.size(); ++c) {
          frame[at + c] = static_cast<std::uint8_t>(
              std::lround(kMid + kAmplitude * std::sin(phase + kChannelPhase[c])));
        }
      }
    }
    pan.push_back(std::move(frame));
  }
  dense_scan::FrameSignalExtractor signals;
  for (std::size_t i = 0; i < pan.size(); ++i) {
    const double change = shots::content_change(signals.measure({.index = i, .rgb = pan[i]}));
    require(i == 0 || change >= shots::kRunMinContent, "the test pan changes enough");
  }
  return pan;
}

void test_cut_into_and_out_of_fast_motion() {
  constexpr std::size_t kPanFrames = 60;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  const std::size_t into = frames.size();
  for (Frame& frame : fast_pan(kPanFrames)) frames.push_back(std::move(frame));
  const std::size_t out_of = frames.size();
  append_shot(frames, 3, kShotFrames);
  const Detected detected = detect(frames);
  require(detected.boundaries.size() == 2,
          "two cuts beside the motion, not " + std::to_string(detected.boundaries.size()));
  require(detected.boundaries[0].boundary == into && detected.boundaries[1].boundary == out_of,
          "each cut is the first frame of its shot");
  require(detected.boundaries[0].out == CutType::hard_cut &&
              detected.boundaries[1].out == CutType::hard_cut,
          "both are hard cuts");
}

void test_dissolve_is_one_transition_at_its_middle() {
  constexpr std::size_t kDissolveFrames = 30;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  for (std::size_t k = 0; k < kDissolveFrames; ++k) {
    const double share = static_cast<double>(k + 1) / (kDissolveFrames + 1);
    frames.push_back(mix(picture(1, frames.size()), picture(2, frames.size()), share));
  }
  append_shot(frames, 2, kShotFrames);
  const Detected detected = detect(frames);
  require_one_boundary(detected, CutType::cross_dissolve, CutType::cross_dissolve);
  const std::size_t boundary = detected.boundaries[0].boundary;
  const std::size_t middle = kShotFrames + kDissolveFrames / 2;
  require(boundary + 1 >= middle && boundary <= middle + 1,
          "the dissolve's boundary is its middle frame, not " + std::to_string(boundary));
}

void test_gentle_steady_change_is_one_shot() {
  // The picture drifts from one look to the next without pause, slowly enough
  // that no frame changes like a cut, as people moving and talking or light
  // changing do: each stretch of the drift is a mix of its ends, but the
  // change beside it is as large, so it is no dissolve.
  constexpr std::size_t kLegs = 12;
  constexpr std::size_t kLegFrames = 12;
  std::vector<Frame> frames;
  for (std::size_t leg = 0; leg < kLegs; ++leg) {
    for (std::size_t k = 0; k < kLegFrames; ++k) {
      const double share = static_cast<double>(k) / kLegFrames;
      frames.push_back(mix(picture(leg + 1, frames.size()), picture(leg + 2, frames.size()), share));
    }
  }
  const std::size_t window = shots::source_frame_counts(kFrameUs).blend_windows.front();
  const Frame& start = frames[0];
  const Frame& end = frames[window];
  dense_scan::FrameSignalExtractor signals;
  (void)signals.measure({.index = 0, .rgb = start});
  const double window_change = shots::content_change(signals.measure({.index = 1, .rgb = end}));
  require(window_change >= shots::kBlendMinContent, "the drift changes enough to be tested");
  const Detected detected = detect(frames);
  require(detected.boundaries.empty(),
          "a gentle steady change has no boundary, not " +
              std::to_string(detected.boundaries.size()));
  require(detected.shots.size() == 1, "a gentle steady change is one shot");
}

void test_fade_through_black() {
  constexpr std::size_t kFadeFrames = 15;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  for (std::size_t k = 1; k <= kFadeFrames; ++k) {
    frames.push_back(mix(picture(1, frames.size()), black(), static_cast<double>(k) / kFadeFrames));
  }
  const std::size_t dark_first = frames.size();
  for (std::size_t k = 0; k < kFadeFrames; ++k) frames.push_back(black());
  const std::size_t dark_last = frames.size() - 1;
  for (std::size_t k = 0; k < kFadeFrames; ++k) {
    frames.push_back(mix(black(), picture(2, frames.size()), static_cast<double>(k) / kFadeFrames));
  }
  append_shot(frames, 2, kShotFrames);
  const Detected detected = detect(frames);
  require_one_boundary(detected, CutType::fade, CutType::fade);
  const std::size_t boundary = detected.boundaries[0].boundary;
  require(boundary > dark_first && boundary < dark_last, "a fade's boundary is in its black");
  require(shots::black_frame_ratio(detected.shots[0]) > 0.0 && shots::black_frame_ratio(detected.shots[1]) > 0.0,
          "both shots hold part of the black");
}

void test_cut_through_black() {
  constexpr std::size_t kBlackFrames = 15;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  for (std::size_t k = 0; k < kBlackFrames; ++k) frames.push_back(black());
  append_shot(frames, 2, kShotFrames);
  const Detected detected = detect(frames);
  require_one_boundary(detected, CutType::black, CutType::black);
  require(detected.boundaries[0].boundary == kShotFrames + kBlackFrames / 2,
          "a black gap's boundary is its middle frame");
}

void test_long_black_is_a_shot_of_its_own() {
  const std::size_t black_frames =
      shots::frames_at_source_rate(shots::kMaxBlackTransitionReferenceFrames, kFrameUs) + 1;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  for (std::size_t k = 0; k < black_frames; ++k) frames.push_back(black());
  append_shot(frames, 2, kShotFrames);
  const Detected detected = detect(frames);
  require(detected.boundaries.size() == 2, "black longer than a transition has two boundaries");
  require(detected.boundaries[0].boundary == kShotFrames &&
              detected.boundaries[1].boundary == kShotFrames + black_frames,
          "the black shot runs from its first black frame to its last");
  require(detected.shots.size() == 3 && shots::black_frame_ratio(detected.shots[1]) == 1.0 &&
              shots::black_frame_ratio(detected.shots[0]) == 0.0,
          "the black is its own shot");
}

void test_black_head_and_tail_belong_to_the_shot() {
  constexpr std::size_t kBlackFrames = 10;
  std::vector<Frame> frames;
  for (std::size_t k = 0; k < kBlackFrames; ++k) frames.push_back(black());
  append_shot(frames, 1, kShotFrames);
  for (std::size_t k = 0; k < kBlackFrames; ++k) frames.push_back(black());
  const Detected detected = detect(frames);
  require(detected.boundaries.empty(), "black at the head and tail is no transition");
  require(detected.shots.size() == 1, "one shot");
  const double expected = static_cast<double>(2 * kBlackFrames) / static_cast<double>(frames.size());
  require(shots::black_frame_ratio(detected.shots[0]) == expected, "the shot's black frames are counted");
}

void test_no_shot_is_shorter_than_the_minimum() {
  const std::size_t short_shot =
      shots::frames_at_source_rate(shots::kMinShotReferenceFrames, kFrameUs) / 2;
  std::vector<Frame> frames;
  append_shot(frames, 1, kShotFrames);
  append_shot(frames, 2, short_shot);
  append_shot(frames, 3, kShotFrames);
  const Detected detected = detect(frames);
  require(detected.boundaries.size() == 1, "cuts closer than the minimum shot are one");

  std::vector<Frame> short_tail;
  append_shot(short_tail, 1, kShotFrames);
  append_shot(short_tail, 2, short_shot);
  require(detect(short_tail).boundaries.empty(), "the last shot is not shorter than the minimum");
}

void test_boundary_moves_to_the_next_timed_frame() {
  constexpr std::size_t kFrames = 60;
  constexpr std::size_t kCut = 20;
  std::vector<std::optional<std::int64_t>> pts;
  for (std::size_t i = 0; i < kFrames; ++i) pts.push_back(static_cast<std::int64_t>(i) * kFrameUs);
  pts[kCut].reset();
  const std::vector<shots::Transition> boundaries{{.first = kCut,
                                                   .last = kCut,
                                                   .boundary = kCut,
                                                   .out = CutType::hard_cut,
                                                   .in = CutType::hard_cut,
                                                   .change = shots::kCutContent}};
  const std::vector<shots::DetectedShot> detected = shots::make_shots(
      boundaries, pts, std::vector<bool>(kFrames, false), kFrames * kFrameUs);
  require(detected.size() == 2 && detected[1].first_frame == kCut + 1,
          "a shot starts at the first timed frame of its boundary");
  require(detected[0].last_frame == kCut - 1, "the frame without a time ends no shot");
}

}  // namespace

int main() {
  const std::vector<std::pair<const char*, std::function<void()>>> tests{
      {"hard cut", test_hard_cut_starts_a_shot_at_its_frame},
      {"steady pan", test_steady_pan_is_one_shot},
      {"cuts beside fast motion", test_cut_into_and_out_of_fast_motion},
      {"dissolve", test_dissolve_is_one_transition_at_its_middle},
      {"gentle steady change", test_gentle_steady_change_is_one_shot},
      {"fade through black", test_fade_through_black},
      {"cut through black", test_cut_through_black},
      {"long black", test_long_black_is_a_shot_of_its_own},
      {"black head and tail", test_black_head_and_tail_belong_to_the_shot},
      {"minimum shot", test_no_shot_is_shorter_than_the_minimum},
      {"untimed boundary", test_boundary_moves_to_the_next_timed_frame},
  };
  int failed = 0;
  for (const auto& [name, test] : tests) {
    try {
      test();
      std::cout << "  " << name << " passed\n";
    } catch (const std::exception& error) {
      std::cerr << "  " << name << " FAILED: " << error.what() << "\n";
      ++failed;
    }
  }
  return failed == 0 ? 0 : 1;
}
