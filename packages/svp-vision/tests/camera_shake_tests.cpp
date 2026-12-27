// Camera shake (RC2 §10.9) and a shot's dominant camera motion (§12.2): the
// frame motion measured on synthetic motion rasters with a known shift, and
// the path, spans, and shot motion that known frame motions give.

#include "svp/vision/camera_shake/camera_path.hpp"
#include "svp/vision/camera_shake/camera_shake_analysis.hpp"
#include "svp/vision/camera_shake/camera_shake_policy.hpp"
#include "svp/vision/camera_shake/frame_motion.hpp"
#include "svp/vision/camera_shake/motion_batches.hpp"
#include "svp/vision/camera_shake/shake_spans.hpp"
#include "svp/vision/camera_shake/shot_camera_motion.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace camera_shake = svp::vision::camera_shake;
namespace dense_scan = svp::vision::dense_scan;
namespace picture_health = svp::vision::picture_health;
using Raster = std::vector<std::uint8_t>;

constexpr std::int64_t kFrameUs = 33'333;
constexpr double kFramesPerSecond = 1'000'000.0 / kFrameUs;
constexpr int kWidth = dense_scan::kMotionRasterWidth;
constexpr int kHeight = dense_scan::kMotionRasterHeight;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

// A detailed scene larger than the raster, so a moved view still shows it.
cv::Mat scene() {
  cv::Mat image(kHeight * 2, kWidth * 2, CV_8UC1);
  cv::RNG random(7);
  random.fill(image, cv::RNG::UNIFORM, 0, 256);
  cv::GaussianBlur(image, image, cv::Size(0, 0), 2.0);
  cv::normalize(image, image, 0, 255, cv::NORM_MINMAX);
  return image;
}

// The raster-sized view of `image` whose centre sits `x` and `y` raster
// pixels right and down of the image centre.
Raster view(const cv::Mat& image, double x, double y) {
  const cv::Mat shift = (cv::Mat_<double>(2, 3) << 1, 0, -(image.cols - kWidth) / 2.0 - x, 0, 1,
                         -(image.rows - kHeight) / 2.0 - y);
  cv::Mat out;
  cv::warpAffine(image, out, shift, cv::Size(kWidth, kHeight), cv::INTER_CUBIC);
  return {out.datastart, out.dataend};
}

// A moving camera shifts the picture the other way: the camera's view moves
// right, so the picture moves left.
void test_a_shift_is_measured_to_a_fraction_of_the_limit() {
  const cv::Mat image = scene();
  const camera_shake::FrameMotion motion =
      camera_shake::measure_frame_motion(view(image, 0.0, 0.0), view(image, 0.6, -0.35));
  require(motion.measured, "a shifted detailed picture is measured");
  // The limit as fractions of the picture's width and height.
  const camera_shake::PictureAngles angles =
      camera_shake::picture_angles(static_cast<double>(kWidth) / kHeight);
  const double limit_x = camera_shake::kShakeLimitArcmin / angles.width_arcmin;
  const double limit_y = camera_shake::kShakeLimitArcmin / angles.height_arcmin;
  require(std::abs(motion.shift_x + 0.6 / kWidth) < limit_x / 4,
          "the horizontal shift is measured to a quarter of the shake limit");
  require(std::abs(motion.shift_y - 0.35 / kHeight) < limit_y / 4,
          "the vertical shift is measured to a quarter of the shake limit");
  require(std::abs(motion.log_scale) < 0.001 && std::abs(motion.rotation) < 0.001,
          "a shift has no scale or rotation");
}

// A subject that moves against a still background is not the camera.
void test_a_moving_subject_is_not_camera_motion() {
  const cv::Mat image = scene();
  Raster earlier = view(image, 0.0, 0.0);
  Raster later = earlier;
  // A quarter of the picture slides 3 px to the right.
  const Raster moved = view(image, -3.0, 0.0);
  for (int row = kHeight / 4; row < kHeight * 3 / 4; ++row) {
    for (int column = kWidth / 4; column < kWidth * 3 / 4; ++column) {
      const auto at = static_cast<std::size_t>(row * kWidth + column);
      later[at] = moved[at];
    }
  }
  const camera_shake::FrameMotion motion = camera_shake::measure_frame_motion(earlier, later);
  require(motion.measured, "a picture whose background holds still is measured");
  require(std::abs(motion.shift_x) * kWidth < 0.05, "the background's motion is the camera's");
}

// When half the picture moves one way and half stays, no motion is followed
// by two thirds of the points, so the frame pair has no measured motion.
void test_an_even_split_is_not_measured() {
  const cv::Mat image = scene();
  const Raster earlier = view(image, 0.0, 0.0);
  Raster later = earlier;
  const Raster moved = view(image, 0.0, -10.0);
  for (int row = 0; row < kHeight; ++row) {
    for (int column = kWidth / 2; column < kWidth; ++column) {
      const auto at = static_cast<std::size_t>(row * kWidth + column);
      later[at] = moved[at];
    }
  }
  require(!camera_shake::measure_frame_motion(earlier, later).measured,
          "a picture split between two motions has no measured motion");
  const Raster flat(dense_scan::kMotionFrameBytes, 128);
  require(!camera_shake::measure_frame_motion(flat, flat).measured,
          "a picture with no detail has no measured motion");
}

// A subject drifting a fraction of a pixel a frame stays within the fit
// tolerance of the still background from one frame to the next; against the
// frame a background span before, it has moved out of it and is left out.
void test_a_slow_subject_is_left_out_against_the_reference() {
  const cv::Mat image = scene();
  cv::Mat other = scene();
  cv::flip(other, other, -1);
  constexpr std::size_t kSpan = 10;
  constexpr double kDriftPx = 0.15;
  const auto frame = [&](std::size_t index) {
    Raster raster = view(image, 0.0, 0.0);
    const Raster subject = view(other, -kDriftPx * static_cast<double>(index), 0.0);
    // The subject covers a third of the picture's width, top to bottom.
    for (int row = 0; row < kHeight; ++row) {
      for (int column = kWidth / 3; column < kWidth * 2 / 3; ++column) {
        const auto at = static_cast<std::size_t>(row * kWidth + column);
        raster[at] = subject[at];
      }
    }
    return raster;
  };
  const camera_shake::FrameMotion motion =
      camera_shake::measure_frame_motion(frame(kSpan), frame(kSpan + 1), frame(0));
  require(motion.measured, "a still background with a slow subject is measured");
  require(std::abs(motion.shift_x) * kWidth < kDriftPx / 10.0,
          "the slow subject does not pull the camera's motion along");
}

// Batching only spreads the work: every pair measures as it does alone,
// against the same reference frame.
void test_batches_measure_every_pair_as_alone() {
  const cv::Mat image = scene();
  std::vector<Raster> rasters;
  for (std::size_t i = 0; i < 150; ++i) {
    rasters.push_back(view(image, 2.0 * std::sin(0.7 * static_cast<double>(i)),
                           1.5 * std::cos(0.4 * static_cast<double>(i))));
  }
  constexpr std::size_t kSpan = 10;
  camera_shake::MotionBatches batches(kSpan);
  for (const Raster& raster : rasters) batches.add(raster);
  const std::vector<camera_shake::FrameMotion> motions = batches.finish();
  require(motions.size() == rasters.size(), "every frame has a motion entry");
  require(!motions[0].measured, "the first frame has no motion");
  for (std::size_t i = 1; i < rasters.size(); ++i) {
    const camera_shake::FrameMotion alone = camera_shake::measure_frame_motion(
        rasters[i - 1], rasters[i], i - 1 >= kSpan ? rasters[i - 1 - kSpan] : Raster{});
    require(motions[i].measured == alone.measured && motions[i].shift_x == alone.shift_x &&
                motions[i].shift_y == alone.shift_y,
            "frame " + std::to_string(i) + " measures the same in a batch");
  }
}

struct Clip {
  std::vector<camera_shake::FrameMotion> motions;
  std::vector<std::optional<std::int64_t>> times;
  std::int64_t frame_us = kFrameUs;
};

// Frame motions of a camera whose centre follows `x(t)` and `y(t)` (fractions
// of the width and height) and whose scale follows `log_scale(t)`, a frame
// every `frame_us`.
template <typename X, typename Y, typename S>
Clip clip(std::size_t frames, X x, Y y, S log_scale, std::int64_t frame_us = kFrameUs) {
  Clip out;
  out.frame_us = frame_us;
  const auto seconds = [frame_us](std::size_t frame) {
    return static_cast<double>(static_cast<std::int64_t>(frame) * frame_us) / 1'000'000.0;
  };
  for (std::size_t i = 0; i < frames; ++i) {
    const double t = seconds(i);
    const double before = seconds(i == 0 ? 0 : i - 1);
    out.times.emplace_back(static_cast<std::int64_t>(i) * frame_us);
    if (i == 0) {
      out.motions.push_back({});
      continue;
    }
    out.motions.push_back({.measured = true,
                           .shift_x = x(t) - x(before),
                           .shift_y = y(t) - y(before),
                           .log_scale = log_scale(t) - log_scale(before)});
  }
  return out;
}

const auto kStill = [](double) { return 0.0; };
const camera_shake::PictureAngles kAngles = camera_shake::picture_angles(16.0 / 9.0);

// Horizontal jitter whose root mean square is `arcmin` of visual angle.
auto sine_jitter(double arcmin, double hz) {
  return [=](double t) {
    return std::numbers::sqrt2 * arcmin / kAngles.width_arcmin *
           std::sin(2.0 * std::numbers::pi * hz * t);
  };
}

camera_shake::CameraPath path_of(const Clip& clip) {
  const std::optional<camera_shake::CameraPath> path = camera_shake::camera_path(
      clip.motions, clip.times, {.first_frame = 0, .last_frame = clip.motions.size() - 1},
      kAngles);
  require(path.has_value(), "a measured stretch has a path");
  return *path;
}

std::vector<camera_shake::ShakeSpan> spans_of(const Clip& clip) {
  return camera_shake::shake_spans(
      path_of(clip), picture_health::frame_intervals(clip.times, clip.frame_us), kAngles);
}

// Jitter at a known amplitude and frequency is measured as such, to the
// stretch's first and last frames, and a smooth pan under it does not add to
// it.
void test_jitter_is_measured_apart_from_a_pan() {
  const auto pan = [](double t) { return 0.03 * t; };
  const auto jitter = sine_jitter(3.0, 5.0);
  const Clip shaky = clip(300, [&](double t) { return pan(t) + jitter(t); }, kStill, kStill);
  const std::vector<camera_shake::ShakeSpan> spans = spans_of(shaky);
  require(spans.size() == 1 && spans[0].frame_count == 300, "the whole clip is one span");
  require(spans[0].exceeds_limit, "3 arc minutes of jitter exceed the limit");
  require(std::abs(spans[0].rms_arcmin - 3.0) < 0.3, "the jitter amplitude is measured");
  require(spans[0].dominant_frequency_hz && std::abs(*spans[0].dominant_frequency_hz - 5.0) < 0.3,
          "the jitter frequency is measured");

  const Clip smooth = clip(300, pan, kStill, kStill);
  for (const camera_shake::ShakeSpan& span : spans_of(smooth)) {
    require(!span.exceeds_limit && span.window_rms_arcmin_max < 0.01,
            "a steady pan has no jitter");
  }
  // At a few frames a second an end frame's window holds too few frames for
  // a quadratic; the fit that replaces it still follows the pan.
  constexpr double kSeconds = 10.0;
  for (const double rate : {2.0, 2.5, 3.0}) {
    const auto frame_us = static_cast<std::int64_t>(std::llround(1'000'000.0 / rate));
    const auto frames = static_cast<std::size_t>(kSeconds * rate);
    for (const camera_shake::ShakeSpan& span : spans_of(clip(frames, pan, kStill, kStill, frame_us))) {
      require(span.window_rms_arcmin_max < 0.01,
              "a steady pan has no jitter at " + std::to_string(rate) + " frames a second");
    }
  }

  // The same pan eased in and out over a second, as an operator starts and
  // stops a move: speeding up and slowing down is intention, not jitter.
  constexpr double kSpeed = 0.03;
  constexpr double kStart = 1.0;
  constexpr double kStop = 9.0;
  constexpr double kEase = 1.0;
  const auto eased = [&](double t) {
    // The position under a raised-cosine speed ramp at either end.
    const auto ramp = [&](double into) {
      return kSpeed * (into / 2.0 - kEase / (2.0 * std::numbers::pi) *
                                        std::sin(std::numbers::pi * into / kEase));
    };
    const double held = kStop - kStart - 2.0 * kEase;
    if (t <= kStart) return 0.0;
    if (t <= kStart + kEase) return ramp(t - kStart);
    if (t <= kStop - kEase) return ramp(kEase) + kSpeed * (t - kStart - kEase);
    if (t <= kStop) {
      return 2.0 * ramp(kEase) + kSpeed * held - ramp(kStop - t);
    }
    return 2.0 * ramp(kEase) + kSpeed * held;
  };
  for (const camera_shake::ShakeSpan& span : spans_of(clip(300, eased, kStill, kStill))) {
    require(!span.exceeds_limit, "an eased pan has no shake");
  }
}

// A shake reads the same at the ends of a stretch as in its middle, at any
// frame rate.
void test_a_shake_is_measured_to_the_ends_at_any_frame_rate() {
  constexpr double kSeconds = 4.0;
  for (const double rate : {24.0, 30.0, 60.0}) {
    const auto frame_us = static_cast<std::int64_t>(std::llround(1'000'000.0 / rate));
    const auto frames = static_cast<std::size_t>(kSeconds * rate);
    const Clip shaky = clip(frames, sine_jitter(5.0, 6.0), kStill, kStill, frame_us);
    const std::vector<camera_shake::ShakeSpan> spans = spans_of(shaky);
    require(spans.size() == 1 && spans[0].frame_count == frames && spans[0].exceeds_limit,
            "every frame of a 5 arc minute shake at " + std::to_string(rate) +
                " frames a second exceeds the limit");
    require(spans[0].window_rms_arcmin_min > 4.0,
            "the ends read near the shake's amplitude at " + std::to_string(rate) +
                " frames a second");
  }
}

// Spans cover every frame of the stretch once, in order, and change at the
// limit.
void test_spans_split_at_the_limit() {
  const auto jitter = sine_jitter(3.0, 6.0);
  const auto burst = [&](double t) { return t >= 3.0 && t < 6.0 ? jitter(t) : 0.0; };
  const Clip clip_frames = clip(270, burst, kStill, kStill);
  const std::vector<camera_shake::ShakeSpan> spans = spans_of(clip_frames);
  require(spans.size() == 3, "steady, shaky, steady");
  require(!spans[0].exceeds_limit && spans[1].exceeds_limit && !spans[2].exceeds_limit,
          "only the burst exceeds the limit");
  std::size_t frames = 0;
  for (std::size_t i = 0; i < spans.size(); ++i) {
    frames += spans[i].frame_count;
    if (i > 0) require(spans[i].start_us == spans[i - 1].end_us, "spans meet");
    const double limit = camera_shake::kShakeLimitArcmin;
    require(spans[i].exceeds_limit ? spans[i].window_rms_arcmin_min >= limit
                                   : spans[i].window_rms_arcmin_max < limit,
            "each span's windowed jitter lies on its side of the limit");
  }
  require(frames == 270, "every frame lies in one span");
  const double burst_start = static_cast<double>(spans[1].start_us) / 1'000'000.0;
  require(burst_start > 2.4 && burst_start < 3.1, "the shaky span starts with the burst");
}

// An unmeasured frame pair takes its motion from its neighbours, so a pan
// with a gap stays a pan, and the span records the share that was measured.
void test_unmeasured_pairs_follow_their_neighbours() {
  Clip pan = clip(120, [](double t) { return 0.03 * t; }, kStill, kStill);
  pan.motions[50] = {};
  pan.motions[51] = {};
  const camera_shake::CameraPath path = path_of(pan);
  require(!path.pair_measured[49] && !path.pair_measured[50], "the gap is marked");
  require(std::abs(path.x.back() - 0.03 * 119.0 / kFramesPerSecond) < 1e-9,
          "the gap moves like its neighbours");
  const std::vector<camera_shake::ShakeSpan> spans = spans_of(pan);
  require(spans.size() == 1 && std::abs(spans[0].measured_share - 117.0 / 119.0) < 1e-9,
          "the span records how much was measured");
}

void test_a_stretch_shorter_than_the_window_is_not_measured() {
  const Clip short_clip = clip(20, kStill, kStill, kStill);
  require(!camera_shake::camera_path(short_clip.motions, short_clip.times,
                                     {.first_frame = 0, .last_frame = 19}, kAngles),
          "two thirds of a second cannot tell jitter from intention");
}

// A frame whose time repeats, goes back, or jumps forward is left out, and
// only it: the frames after it are still measured, and the spans on either
// side of it never overlap. After a reset, measuring resumes past the time
// already measured.
void test_an_out_of_order_time_leaves_out_only_that_frame() {
  struct Case {
    std::string name;
    std::vector<std::int64_t> times;
    std::size_t measured = 0;
    // Where the last frame on the timeline ends.
    std::int64_t end_us = 0;
  };
  constexpr std::size_t kFrames = 120;
  constexpr std::size_t kOdd = kFrames / 2;
  std::vector<std::int64_t> steady(kFrames);
  for (std::size_t i = 0; i < kFrames; ++i) steady[i] = static_cast<std::int64_t>(i) * kFrameUs;
  const std::int64_t steady_end_us = static_cast<std::int64_t>(kFrames) * kFrameUs;
  std::vector<Case> cases{{"a repeated time", steady, kFrames - 1, steady_end_us},
                          {"an earlier time", steady, kFrames - 1, steady_end_us},
                          {"a jump forward", steady, kFrames - 1, steady_end_us}};
  cases[0].times[kOdd] = cases[0].times[kOdd - 1];
  cases[1].times[kOdd] = (cases[1].times[kOdd - 2] + cases[1].times[kOdd - 1]) / 2;
  // An hour into a clip of a few seconds.
  constexpr std::int64_t kHourUs = 3'600'000'000;
  cases[2].times[kOdd] = kHourUs;
  // A reset half way back: the frames after it that repeat measured time are
  // left out, and those past it are measured.
  constexpr std::size_t kResetFrames = 180;
  constexpr std::size_t kReset = kResetFrames / 2;
  constexpr std::size_t kBack = kReset / 2;
  Case reset{"a reset", {}, kResetFrames - kBack,
             static_cast<std::int64_t>(kResetFrames - kBack) * kFrameUs};
  for (std::size_t i = 0; i < kResetFrames; ++i) {
    const std::size_t place = i < kReset ? i : i - kBack;
    reset.times.push_back(static_cast<std::int64_t>(place) * kFrameUs);
  }
  cases.push_back(reset);

  const cv::Mat image = scene();
  const Raster still = view(image, 0.0, 0.0);
  for (const Case& test : cases) {
    const std::size_t frames = test.times.size();
    camera_shake::CameraShakeAnalyzer analyzer{svp::media::MediaIngestPlan{}};
    dense_scan::DenseScanResult scan;
    scan.frames_decoded = frames;
    scan.nominal_frame_duration_us = kFrameUs;
    for (std::size_t i = 0; i < frames; ++i) {
      analyzer.add({.index = i, .motion = still});
      scan.frame_pts_us.emplace_back(test.times[i]);
    }
    const camera_shake::CameraShakeResult result = analyzer.finish(
        scan, {{.first_frame = 0, .last_frame = frames - 1}}, {},
        std::vector<bool>(frames, false));
    require(result.frames_measured == test.measured,
            "after " + test.name + ", every frame on the timeline is measured");
    require(!result.spans.empty() && result.spans.back().end_us == test.end_us,
            "after " + test.name + ", the spans run to the last frame's end");
    for (std::size_t i = 1; i < result.spans.size(); ++i) {
      require(result.spans[i].start_us >= result.spans[i - 1].end_us,
              "spans never overlap after " + test.name);
    }
  }
}

std::optional<camera_shake::CameraMotion> motion_of(const Clip& clip) {
  const camera_shake::CameraPath path = path_of(clip);
  const camera_shake::CameraPath* paths[] = {&path};
  return camera_shake::dominant_motion(paths, kAngles);
}

// The fastest deliberate motion names the shot; jitter and drift below the
// deliberate speed leave it static.
void test_dominant_motion() {
  const double speed = camera_shake::kDeliberateMotionArcminPerSecond;
  const auto at = [](double arcmin_per_second, double scale) {
    return [=](double t) { return arcmin_per_second * t / scale; };
  };
  require(motion_of(clip(150, at(3 * speed, kAngles.width_arcmin), kStill, kStill)) ==
              camera_shake::CameraMotion::pan,
          "a horizontal move is a pan");
  require(motion_of(clip(150, kStill, at(3 * speed, kAngles.height_arcmin), kStill)) ==
              camera_shake::CameraMotion::tilt,
          "a vertical move is a tilt");
  require(motion_of(clip(150, kStill, kStill, at(3 * speed, kAngles.width_arcmin / 2))) ==
              camera_shake::CameraMotion::zoom_in,
          "a growing picture is a zoom in");
  require(motion_of(clip(150, kStill, kStill, at(-3 * speed, kAngles.width_arcmin / 2))) ==
              camera_shake::CameraMotion::zoom_out,
          "a shrinking picture is a zoom out");
  const auto drift = at(speed / 2, kAngles.width_arcmin);
  const auto shake = sine_jitter(5.0, 4.0);
  require(motion_of(clip(150, [&](double t) { return drift(t) + shake(t); }, kStill, kStill)) ==
              camera_shake::CameraMotion::static_camera,
          "a shaky handheld drift below the deliberate speed is static");

  // A move names the shot however the camera holds or comes back around it.
  const auto there_and_back = [&](double t) {
    constexpr double kTurn = 2.0;
    const double speed_x = 6 * speed / kAngles.width_arcmin;
    return t <= kTurn ? speed_x * t : speed_x * (2 * kTurn - t);
  };
  require(motion_of(clip(120, there_and_back, kStill, kStill)) ==
              camera_shake::CameraMotion::pan,
          "a pan out and back is a pan");
  const auto then_hold = [&](double t) {
    constexpr double kStop = 3.0;
    return 3 * speed * std::min(t, kStop) / kAngles.width_arcmin;
  };
  require(motion_of(clip(300, then_hold, kStill, kStill)) == camera_shake::CameraMotion::pan,
          "a pan that then holds is a pan");

  // A zoom in and back out counts all its travel, as a pan and back does,
  // and is named by the direction that went farther.
  const double move_speed = 3 * speed;
  const auto ramp = [](double t, double from, double to) {
    return std::clamp(t, from, to) - from;
  };
  const auto zoom_and_pan = [&](double in_seconds, double out_seconds) {
    const double pan_from = in_seconds + out_seconds + 0.5;
    const double pan_seconds = 2.5;
    const auto zoom = [=](double t) {
      return move_speed * (ramp(t, 0.0, in_seconds) - ramp(t, in_seconds, in_seconds + out_seconds)) /
             (kAngles.width_arcmin / 2);
    };
    const auto pan = [=](double t) {
      return move_speed * ramp(t, pan_from, pan_from + pan_seconds) / kAngles.width_arcmin;
    };
    const auto frames = static_cast<std::size_t>((pan_from + pan_seconds + 1.0) * kFramesPerSecond);
    return motion_of(clip(frames, pan, kStill, zoom));
  };
  require(zoom_and_pan(2.0, 1.5) == camera_shake::CameraMotion::zoom_in,
          "120 arc minutes in and 90 back out beat a 150 arc minute pan, as a zoom in");
  require(zoom_and_pan(1.5, 2.0) == camera_shake::CameraMotion::zoom_out,
          "90 arc minutes in and 120 back out beat a 150 arc minute pan, as a zoom out");

  // A handheld sway is named by its speed: one that stays under the
  // deliberate speed holds the framing, and one that passes it for a move's
  // length is seen as motion.
  constexpr double kSwayHz = 0.25;
  constexpr std::size_t kSwayFrames = 360;
  const auto sway = [&](double arcmin) {
    return [=](double t) {
      return arcmin * std::sin(2.0 * std::numbers::pi * kSwayHz * t) / kAngles.width_arcmin;
    };
  };
  // Peak speeds of 2 pi x 0.25 Hz x the amplitude: about 16 and 31 arc
  // minutes a second.
  require(motion_of(clip(kSwayFrames, sway(10.0), kStill, kStill)) ==
              camera_shake::CameraMotion::static_camera,
          "a sway under the deliberate speed is static");
  require(motion_of(clip(kSwayFrames, sway(20.0), kStill, kStill)) ==
              camera_shake::CameraMotion::pan,
          "a sway past the deliberate speed for a move's length is a pan");
}

}  // namespace

int main() {
  try {
    test_a_shift_is_measured_to_a_fraction_of_the_limit();
    test_a_moving_subject_is_not_camera_motion();
    test_an_even_split_is_not_measured();
    test_a_slow_subject_is_left_out_against_the_reference();
    test_batches_measure_every_pair_as_alone();
    test_jitter_is_measured_apart_from_a_pan();
    test_a_shake_is_measured_to_the_ends_at_any_frame_rate();
    test_spans_split_at_the_limit();
    test_unmeasured_pairs_follow_their_neighbours();
    test_a_stretch_shorter_than_the_window_is_not_measured();
    test_an_out_of_order_time_leaves_out_only_that_frame();
    test_dominant_motion();
  } catch (const std::exception& error) {
    std::cerr << "camera shake test failed: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
