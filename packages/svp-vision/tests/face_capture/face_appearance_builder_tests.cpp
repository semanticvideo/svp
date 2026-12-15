// Faces of made-up samples linked into appearances, numbered, and given
// their pictures.

#include "face_test_support.hpp"

#include "svp/vision/face_capture/face_appearance_builder.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace {

using namespace svp::vision;
using namespace svp::vision::face_capture;
using face_test::rejects;
using face_test::require;

constexpr FrameSize kFrame{1920, 1080};
constexpr FrameSize kRaster{640, 360};
constexpr double kEdge = 120.0;

using Faces = std::vector<FaceObservation>;

// Two looks are alike by the cosine of the angle between them.
std::vector<float> look(double angle) {
  std::vector<float> vector(kMatcherVectorLength);
  vector[0] = static_cast<float>(std::cos(angle));
  vector[1] = static_cast<float>(std::sin(angle));
  return vector;
}
const double kOther = std::acos(0.0);

FaceObservation face(const FaceBox& box, double look_angle = 0.0, double confidence = 0.9,
                     std::uint8_t picture = 1) {
  return {.box = box,
          .confidence = confidence,
          .landmarks = {{{box.x0, box.y0}}},
          .matcher_vector = look(look_angle),
          .snapshot_jpeg = {picture}};
}

FaceBox box_at(double x, double y = 100, double edge = kEdge) {
  return {x, y, x + edge, y + edge};
}

// How far a box of `edge` moves sideways to overlap its old place by `iou`.
double shift_for(double iou, double edge = kEdge) { return edge * (1 - iou) / (1 + iou); }

struct Video {
  FaceSamplingPlan plan;
  std::vector<FaceShot> shots;

  // Samples half a second apart in windows of four seconds.
  explicit Video(std::size_t samples, std::vector<std::size_t> cuts_before = {}) {
    constexpr std::int64_t kInterval = 500'000;
    plan = make_face_sampling_plan(static_cast<std::int64_t>(samples) * kInterval,
                                   {.sample_interval_us = kInterval,
                                    .window_duration_us = 8 * kInterval,
                                    .window_overlap_us = 2 * kInterval});
    require(plan.samples.size() == samples && plan.stride == 1, "the test's plan");
    std::int64_t start = 0;
    for (const std::size_t sample : cuts_before) {
      // A cut between two samples, not on one.
      const std::int64_t cut = plan.samples.at(sample).timestamp_us - kInterval / 5;
      add_shot(start, cut);
      start = cut;
    }
    add_shot(start, plan.duration_us);
  }

  void add_shot(std::int64_t start, std::int64_t end) {
    shots.push_back({.id = "shot_" + std::to_string(shots.size()), .start_us = start,
                     .end_us = end});
  }

  [[nodiscard]] std::int64_t time(std::size_t sample) const {
    return plan.samples.at(sample).timestamp_us;
  }

  // `faces` by sample; a sample in `missing` did not decode.
  [[nodiscard]] FaceCaptureResult build(const std::map<std::size_t, Faces>& faces,
                                        const std::set<std::size_t>& missing = {}) const {
    FaceAppearanceBuilder builder(plan, shots, kFrame, kRaster);
    for (std::size_t window = 0; window < plan.windows.size(); ++window) {
      FaceWindowOutcome outcome;
      for (std::size_t sample = 0; sample < plan.samples.size(); ++sample) {
        if (plan.samples[sample].window_index != window || missing.contains(sample)) continue;
        const auto found = faces.find(sample);
        outcome.samples.push_back({.timestamp_us = time(sample),
                                   .faces = found == faces.end() ? Faces{} : found->second});
      }
      builder.append(window, std::move(outcome));
    }
    return builder.finish();
  }

  // Whether the face of sample 0 and the face of sample 1 become one.
  [[nodiscard]] static bool links(const FaceObservation& earlier, const FaceObservation& later) {
    return Video(2).build({{0, {earlier}}, {1, {later}}}).appearances.size() == 1;
  }
};

std::vector<std::size_t> lengths(const FaceCaptureResult& result) {
  std::vector<std::size_t> all;
  for (const auto& appearance : result.appearances) all.push_back(appearance.detections.size());
  return all;
}

void a_face_is_followed_across_windows() {
  const Video video(20);
  require(video.plan.windows.size() > 2, "several windows");
  std::map<std::size_t, Faces> faces;
  for (std::size_t sample = 3; sample < 18; ++sample) {
    faces[sample] = {face(box_at(100 + 10.0 * static_cast<double>(sample)))};
  }
  const auto result = video.build(faces);
  require(lengths(result) == std::vector<std::size_t>{15}, "one appearance");
  const FaceAppearance& appearance = result.appearances.front();
  require(appearance.shot_id == "shot_0" && appearance.start_us == video.time(3) &&
              appearance.end_us == video.time(17) + video.plan.sample_interval_us,
          "it lasts one interval past its last sample");
  require(appearance.detections[4].sample_time_us == video.time(7) &&
              appearance.detections[4].box == faces[7][0].box,
          "every detection is kept in time order");
  require(result.samples_planned == 20 && result.samples_examined == 20 &&
              result.uncovered_spans.empty() && result.shots_without_sample == 0,
          "everything was examined");
}

void a_single_sample_is_an_appearance() {
  const Video video(6, {3});
  const auto result = video.build({{2, {face(box_at(0))}}, {5, {face(box_at(0))}}});
  require(lengths(result) == std::vector<std::size_t>{1, 1}, "two of one sample");
  require(result.appearances[0].end_us == video.shots[0].end_us,
          "the end of the shot comes before the next sample");
  require(result.appearances[1].end_us == video.plan.duration_us, "the end of the video");
}

void people_who_cross_are_split() {
  // Two people change places. Where they meet, both overlap both.
  const Video video(9);
  std::map<std::size_t, Faces> faces;
  for (std::size_t sample = 0; sample < 9; ++sample) {
    const double step = 25.0 * static_cast<double>(sample);
    faces[sample] = {face(box_at(100 + step), 0.0), face(box_at(300 - step), kOther)};
  }
  const auto result = video.build(faces);
  require(result.appearances.size() > 2, "the doubtful stretch is split");
  for (const auto& appearance : result.appearances) {
    for (std::size_t index = 1; index < appearance.detections.size(); ++index) {
      const double moved =
          appearance.detections[index].box.x0 - appearance.detections[index - 1].box.x0;
      const double before = appearance.detections[1].box.x0 - appearance.detections[0].box.x0;
      require(moved == before, "no appearance holds both people");
    }
  }
  require(lengths(result).front() > 1 && result.appearances.back().detections.size() > 1,
          "apart, each is followed");

  // They trade places between two samples: only their looks tell.
  const Video swap(2);
  const auto traded = swap.build({{0, {face(box_at(100)), face(box_at(400), kOther)}},
                                  {1, {face(box_at(100), kOther), face(box_at(400))}}});
  require(traded.appearances.size() == 4, "nobody continues as someone else");
}

void overlap_decides_and_has_limits() {
  require(Video::links(face(box_at(100)), face(box_at(100 + shift_for(kMinLinkIou + 0.01)))),
          "enough overlap");
  require(!Video::links(face(box_at(100)), face(box_at(100 + shift_for(kMinLinkIou - 0.01)))),
          "too little overlap");

  // The runner-up overlaps the old place by 0.6 less the given lead.
  const auto contest = [](double lead, double rival_look) {
    const double best = shift_for(0.6);
    const double second = shift_for(0.6 - lead);
    return Video(2)
        .build({{0, {face(box_at(500))}},
                {1, {face(box_at(500 + best)), face(box_at(500 - second), rival_look)}}})
        .appearances.size();
  };
  require(contest(kMinLinkMargin + 0.01, 0.0) == 2, "a clear lead continues");
  require(contest(kMinLinkMargin - 0.01, 0.0) == 3, "a close call ends the appearance");
  require(contest(kMinLinkMargin - 0.01, kOther) == 3,
          "a rival that looks different is a rival all the same");

  // The same from the other side: two old faces, one new.
  const auto result =
      Video(2).build({{0, {face(box_at(500 + shift_for(0.6))), face(box_at(500 - shift_for(0.5)))}},
                      {1, {face(box_at(500))}}});
  require(result.appearances.size() == 3, "two candidates for one face");
}

void the_second_best_never_takes_over() {
  // The best overlap looks different; a lesser one looks right.
  const auto result = Video(2).build(
      {{0, {face(box_at(500))}},
       {1, {face(box_at(505), kOther), face(box_at(500 - shift_for(0.4)))}}});
  require(result.appearances.size() == 3, "a doubtful case is split");
}

void size_and_look_have_limits() {
  const FaceObservation start = face({500, 300, 600, 400});
  // Same center, so the overlap is the ratio of the areas.
  const auto grown = [](double height_factor) {
    const double half = 50 * height_factor;
    return face({500, 350 - half, 600, 350 + half});
  };
  require(Video::links(start, grown(kMaxLinkScale - 0.01)), "growing within the limit");
  require(!Video::links(start, grown(kMaxLinkScale + 0.01)), "growing too fast");
  require(!Video::links(grown(kMaxLinkScale + 0.01), start), "shrinking too fast");
  require(Video::links(start, face(start.box, std::acos(kMinLinkSimilarity + 0.01))), "alike");
  require(!Video::links(start, face(start.box, std::acos(kMinLinkSimilarity - 0.01))),
          "not alike");
}

void cuts_and_missing_samples_end_appearances() {
  const FaceObservation still = face(box_at(700));
  std::map<std::size_t, Faces> faces;
  for (std::size_t sample = 0; sample < 10; ++sample) faces[sample] = {still};

  const Video cut(10, {4});
  require(lengths(cut.build(faces)) == std::vector<std::size_t>{4, 6}, "a cut splits");

  const Video video(10);
  const auto gap = video.build(faces, {4, 5, 9});
  require(lengths(gap) == std::vector<std::size_t>{4, 3}, "nothing bridges a missing sample");
  require(gap.samples_planned == 10 && gap.samples_examined == 7, "samples are counted");
  require(gap.uncovered_spans ==
              std::vector<UncoveredSpan>{{video.time(4), video.time(6)},
                                         {video.time(9), video.plan.duration_us}},
          "the holes reach to the next examined sample or the end");
  require(gap.appearances[0].end_us == video.time(3) + video.plan.sample_interval_us,
          "an appearance does not reach into a hole");

  faces.erase(6);
  require(lengths(video.build(faces)) == std::vector<std::size_t>{6, 3},
          "a sample without the face ends the appearance");

  const auto first = video.build({}, {0});
  require(first.uncovered_spans == std::vector<UncoveredSpan>{{0, video.time(1)}},
          "a hole at the start");
}

void shots_without_a_sample_are_counted() {
  Video video(6);
  video.shots.clear();
  video.add_shot(0, video.time(2) + 1);
  video.add_shot(video.time(2) + 1, video.time(3));
  video.add_shot(video.time(3), video.time(4));
  video.add_shot(video.time(4), video.plan.duration_us);
  require(video.build({}).shots_without_sample == 1, "a shot between two samples");
  require(video.build({}, {3}).shots_without_sample == 2, "a shot whose sample is missing");
}

void the_best_pictures_are_kept() {
  const Video video(7);
  const std::vector<double> confidences{0.85, 0.9, 0.95, 0.9, 0.82, 0.95, 0.9};
  std::map<std::size_t, Faces> faces;
  for (std::size_t sample = 0; sample < confidences.size(); ++sample) {
    faces[sample] = {face(box_at(100 + static_cast<double>(sample)), 0.0, confidences[sample],
                          static_cast<std::uint8_t>(10 + sample))};
  }
  const auto result = video.build(faces);
  require(lengths(result) == std::vector<std::size_t>{7}, "one appearance");
  const auto& snapshots = result.appearances.front().snapshots;
  require(snapshots.size() == kSnapshotsPerAppearance, "no more than the policy's number");
  const std::vector<std::size_t> best{2, 5, 1};
  for (std::size_t rank = 0; rank < best.size(); ++rank) {
    require(snapshots[rank].detection_index == best[rank] &&
                snapshots[rank].jpeg ==
                    std::vector<std::uint8_t>{static_cast<std::uint8_t>(10 + best[rank])} &&
                snapshots[rank].landmarks == faces[best[rank]][0].landmarks,
            "most confident first, the earlier one among equals, each with its own picture");
  }
  const auto two = video.build({{0, {faces[0]}}, {1, {faces[1]}}});
  require(two.appearances.front().snapshots.size() == 2 &&
              two.appearances.front().snapshots[0].detection_index == 1,
          "all of them when there are fewer");
}

void numbers_follow_the_stated_order() {
  const Video video(6, {3});
  // Samples 0 and 4 have faces in two shots. In one raster pixel, boxes are
  // equal and the detector's order decides.
  const FaceBox left = box_at(300.1);
  const FaceBox nearly_left = box_at(300.25);
  const FaceBox upper = box_at(300, 50);
  const FaceBox right = box_at(900);
  const auto result = video.build(
      {{0, {face(right, 0, 0.99), face(nearly_left, 0, 0.98)}},
       {1, {face(box_at(50), 0, 0.95)}},
       {4, {face(nearly_left, 0, 0.9, 1), face(left, kOther, 0.9, 2), face(upper, 0, 0.85, 3)}}});
  std::vector<FaceBox> firsts;
  for (const auto& appearance : result.appearances) {
    firsts.push_back(appearance.detections.front().box);
  }
  require(firsts == std::vector{nearly_left, right, box_at(50), upper, nearly_left, left},
          "by shot, start, recorded box, and position");
}

void the_stride_decides_who_is_a_neighbor() {
  const auto options =
      visual_entity_sampling_options(visual_tracking_quality_policy(VisualTrackingQuality::medium));
  Video video(1);
  video.plan = make_face_sampling_plan(30'000'000, options);
  video.shots.clear();
  video.add_shot(0, video.plan.duration_us);
  require(video.plan.stride > 1, "not every tracker sample");
  std::map<std::size_t, Faces> faces;
  for (std::size_t sample = 0; sample < video.plan.samples.size(); ++sample) {
    faces[sample] = {face(box_at(100))};
  }
  require(video.build(faces).appearances.size() == 1, "planned samples are neighbors");
}

void misuse_is_refused() {
  const Video video(20);
  const auto with = [&](std::size_t window, std::vector<FaceSampleOutcome> samples) {
    FaceAppearanceBuilder builder(video.plan, video.shots, kFrame, kRaster);
    builder.append(window, {.samples = std::move(samples)});
    (void)builder.finish();
  };
  require(rejects<std::logic_error>([&] { with(1, {}); }), "a skipped window");
  require(rejects<std::logic_error>([&] { with(0, {}); }), "finishing early");
  const auto bad_sample = [&](const FaceSampleOutcome& sample) {
    return rejects<FaceCaptureError>([&] { with(0, {sample}); });
  };
  require(bad_sample({.timestamp_us = 1}), "an unplanned sample");
  require(bad_sample({.timestamp_us = video.plan.windows[1].timestamps_us.back()}),
          "a sample of another window");
  require(rejects<FaceCaptureError>([&] { with(0, {{.timestamp_us = 0}, {.timestamp_us = 0}}); }),
          "a repeated sample");

  const auto bad_face = [&](const auto& change) {
    FaceObservation broken = face(box_at(100));
    change(broken);
    return bad_sample({.timestamp_us = 0, .faces = {broken}});
  };
  require(bad_face([](auto& f) { f.box.x1 = kFrame.width + 1; }), "a box past the frame");
  require(bad_face([](auto& f) { f.box.x1 = f.box.x0; }), "an empty box");
  require(bad_face([](auto& f) { f.confidence = 0.1; }), "a confidence below the policy's");
  require(bad_face([](auto& f) { f.confidence = 0.90000001; }), "an unrounded confidence");
  require(bad_face([](auto& f) { f.landmarks[3].y = std::nan(""); }), "a point that is none");
  require(bad_face([](auto& f) { f.matcher_vector.pop_back(); }), "a short vector");
  require(bad_face([](auto& f) { f.matcher_vector[0] = 2; }), "a vector of another scale");
  require(bad_face([](auto& f) { f.snapshot_jpeg.clear(); }), "no picture");
  require(bad_face([](auto& f) { f.snapshot_jpeg.resize(kMaxSnapshotBytes + 1); }),
          "a picture above the limit");
  require(bad_sample({.timestamp_us = 0,
                      .faces = {face(box_at(0), 0, 0.85), face(box_at(500), 0, 0.9)}}),
          "faces out of order");

  Video uncovered = video;
  uncovered.shots.front().end_us = video.time(10);
  require(rejects<FaceCaptureError>([&] { (void)uncovered.build({}); }),
          "a sample outside every shot");
  uncovered.add_shot(video.time(9), video.plan.duration_us);
  require(rejects<std::invalid_argument>([&] { (void)uncovered.build({}); }),
          "shots that overlap");
}

void an_empty_video_has_an_empty_result() {
  const FaceSamplingPlan plan = make_face_sampling_plan(
      0, visual_entity_sampling_options(
             visual_tracking_quality_policy(VisualTrackingQuality::medium)));
  FaceAppearanceBuilder builder(plan, {}, kFrame, kRaster);
  const auto result = builder.finish();
  require(result.appearances.empty() && result.samples_planned == 0, "nothing planned");
  require(rejects<std::logic_error>([&] { (void)builder.finish(); }), "a second finish");
}

}  // namespace

int main() {
  return face_test::run([] {
    a_face_is_followed_across_windows();
    a_single_sample_is_an_appearance();
    people_who_cross_are_split();
    overlap_decides_and_has_limits();
    the_second_best_never_takes_over();
    size_and_look_have_limits();
    cuts_and_missing_samples_end_appearances();
    shots_without_a_sample_are_counted();
    the_best_pictures_are_kept();
    numbers_follow_the_stated_order();
    the_stride_decides_who_is_a_neighbor();
    misuse_is_refused();
    an_empty_video_has_an_empty_result();
  });
}
