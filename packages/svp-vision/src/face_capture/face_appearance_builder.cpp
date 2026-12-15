#include "svp/vision/face_capture/face_appearance_builder.hpp"

#include "best_snapshots.hpp"
#include "face_linking.hpp"
#include "face_sample_check.hpp"
#include "sample_coverage.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace svp::vision::face_capture {
namespace {

// An appearance that may still get more detections.
struct Growing {
  std::size_t shot = 0;
  // Of the first detection, in its sample's faces.
  std::size_t first_position = 0;
  std::vector<FaceDetectionEntry> detections;
  BestSnapshots snapshots;

  void add(std::int64_t sample_time_us, FaceObservation& face) {
    snapshots.offer(detections.size(), face);
    detections.push_back({.sample_time_us = sample_time_us,
                          .box = face.box,
                          .confidence = face.confidence});
  }
};

// The last examined sample: what the next one can link to.
struct LastSample {
  std::size_t sample = 0;
  std::size_t shot = 0;
  // Without pictures.
  std::vector<FaceObservation> faces;
  // Parallel to faces: positions in State::appearances.
  std::vector<std::size_t> appearances;
};

void require_ordered_shots(const std::vector<FaceShot>& shots) {
  for (std::size_t index = 0; index < shots.size(); ++index) {
    if (shots[index].start_us >= shots[index].end_us ||
        (index > 0 && shots[index].start_us < shots[index - 1].end_us)) {
      throw std::invalid_argument("face capture needs shots in time order without overlap");
    }
  }
}

}  // namespace

struct FaceAppearanceBuilder::State {
  State(const FaceSamplingPlan& sampling_plan, std::vector<FaceShot> shot_list,
        const FrameSize& face_frame_size, const FrameSize& raster_size)
      : plan(sampling_plan),
        shots(std::move(shot_list)),
        face_frame(face_frame_size),
        raster(raster_size),
        coverage(plan, shots) {}

  [[nodiscard]] std::size_t planned_sample(std::size_t window_index,
                                           std::int64_t timestamp_us) const;
  [[nodiscard]] std::size_t shot_at(std::int64_t timestamp_us) const;
  void add_sample(std::size_t sample, FaceSampleOutcome& outcome);
  [[nodiscard]] std::vector<std::size_t> numbering() const;
  [[nodiscard]] FaceAppearance finished(Growing& growing) const;

  const FaceSamplingPlan& plan;
  const std::vector<FaceShot> shots;
  const FrameSize face_frame;
  const FrameSize raster;
  SampleCoverage coverage;
  std::vector<Growing> appearances;
  std::optional<LastSample> last;
  std::size_t detections_over_cap = 0;
  std::size_t next_window = 0;
  bool finished_once = false;
};

std::size_t FaceAppearanceBuilder::State::planned_sample(std::size_t window_index,
                                                         std::int64_t timestamp_us) const {
  const auto sample = find_face_sample(plan, timestamp_us);
  if (!sample || plan.samples[*sample].window_index != window_index ||
      (last && *sample <= last->sample)) {
    throw FaceCaptureError("window " + std::to_string(window_index) +
                           " has an unplanned or repeated face sample at " +
                           std::to_string(timestamp_us) + " us");
  }
  return *sample;
}

std::size_t FaceAppearanceBuilder::State::shot_at(std::int64_t timestamp_us) const {
  const auto after = std::upper_bound(
      shots.begin(), shots.end(), timestamp_us,
      [](std::int64_t time, const FaceShot& shot) { return time < shot.start_us; });
  if (after == shots.begin() || timestamp_us >= std::prev(after)->end_us) {
    throw FaceCaptureError("no shot holds the face sample at " + std::to_string(timestamp_us) +
                           " us");
  }
  return static_cast<std::size_t>(std::prev(after) - shots.begin());
}

void FaceAppearanceBuilder::State::add_sample(std::size_t sample, FaceSampleOutcome& outcome) {
  require_well_formed(outcome, face_frame);
  const std::size_t shot = shot_at(outcome.timestamp_us);
  coverage.mark_examined(sample, shot);
  detections_over_cap += outcome.detections_over_cap;

  // Shots do not overlap, so two samples in one shot have no cut between
  // them. A sample that was not examined leaves no neighbor to link to.
  std::vector<std::optional<std::size_t>> links(outcome.faces.size());
  if (last && last->sample + 1 == sample && last->shot == shot) {
    links = link_faces(last->faces, outcome.faces);
  }
  LastSample current{.sample = sample, .shot = shot};
  for (std::size_t position = 0; position < outcome.faces.size(); ++position) {
    std::size_t appearance = appearances.size();
    if (links[position]) {
      appearance = last->appearances[*links[position]];
    } else {
      appearances.push_back({.shot = shot, .first_position = position});
    }
    FaceObservation& face = outcome.faces[position];
    appearances[appearance].add(outcome.timestamp_us, face);
    // Also frees a picture that was not kept.
    face.snapshot_jpeg = {};
    current.appearances.push_back(appearance);
  }
  current.faces = std::move(outcome.faces);
  last = std::move(current);
}

// The appearances in the order of RC2 §13.5.1 rule 2. Two that start in one
// sample differ at least in their position there, so the order is complete.
std::vector<std::size_t> FaceAppearanceBuilder::State::numbering() const {
  using Key = std::tuple<std::int64_t, std::int64_t, std::array<std::int64_t, 4>, std::size_t>;
  std::vector<std::pair<Key, std::size_t>> keys;
  for (std::size_t index = 0; index < appearances.size(); ++index) {
    const Growing& appearance = appearances[index];
    const FaceDetectionEntry& first = appearance.detections.front();
    keys.push_back({{shots[appearance.shot].start_us, first.sample_time_us,
                     recorded_box_px(first.box, face_frame, raster), appearance.first_position},
                    index});
  }
  std::sort(keys.begin(), keys.end());
  std::vector<std::size_t> order;
  for (const auto& [key, index] : keys) order.push_back(index);
  return order;
}

FaceAppearance FaceAppearanceBuilder::State::finished(Growing& growing) const {
  const FaceShot& shot = shots[growing.shot];
  const std::int64_t after_last =
      growing.detections.back().sample_time_us + plan.sample_interval_us;
  return {.shot_id = shot.id,
          .start_us = growing.detections.front().sample_time_us,
          .end_us = std::min(after_last, shot.end_us),
          .detections = std::move(growing.detections),
          .snapshots = growing.snapshots.take()};
}

FaceAppearanceBuilder::FaceAppearanceBuilder(const FaceSamplingPlan& plan,
                                             std::vector<FaceShot> shots, FrameSize face_frame,
                                             FrameSize raster) {
  if (face_frame.width <= 0 || face_frame.height <= 0 || raster.width <= 0 ||
      raster.height <= 0) {
    throw std::invalid_argument("face capture needs a positive frame size");
  }
  require_ordered_shots(shots);
  state_ = std::make_unique<State>(plan, std::move(shots), face_frame, raster);
}

FaceAppearanceBuilder::~FaceAppearanceBuilder() = default;

void FaceAppearanceBuilder::append(std::size_t window_index, FaceWindowOutcome outcome) {
  if (window_index != state_->next_window || window_index >= state_->plan.windows.size()) {
    throw std::logic_error("face capture windows must be appended in order");
  }
  for (FaceSampleOutcome& sample : outcome.samples) {
    state_->add_sample(state_->planned_sample(window_index, sample.timestamp_us), sample);
  }
  ++state_->next_window;
}

FaceCaptureResult FaceAppearanceBuilder::finish() {
  if (state_->next_window != state_->plan.windows.size() || state_->finished_once) {
    throw std::logic_error("face capture can finish once, after its last window");
  }
  state_->finished_once = true;
  FaceCaptureResult result;
  for (const std::size_t index : state_->numbering()) {
    result.appearances.push_back(state_->finished(state_->appearances[index]));
  }
  state_->coverage.describe(result);
  result.detections_over_cap = state_->detections_over_cap;
  return result;
}

}  // namespace svp::vision::face_capture
