#include "svp/vision/face_capture/face_window_capture.hpp"

#include "svp/vision/face_capture/face_frame_analysis.hpp"
#include "svp/vision/face_capture/face_snapshot_encoder.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace svp::vision::face_capture {

FaceWindowCapture::FaceWindowCapture(const FaceModels& models, const FaceWindowRequest& request,
                                     std::span<const std::int64_t> window_timestamps_us,
                                     std::filesystem::path ffmpeg_path)
    : models_(models), request_(request), ffmpeg_path_(std::move(ffmpeg_path)) {
  if (request.stride == 0 || request.sample_count == 0 ||
      (request.sample_count - 1) * request.stride >= window_timestamps_us.size()) {
    throw std::invalid_argument("face samples do not fit in the tracking window");
  }
  for (std::size_t index = 0; index < request.sample_count; ++index) {
    sample_times_us_.push_back(window_timestamps_us[index * request.stride]);
  }
}

void FaceWindowCapture::examine(std::span<const std::uint8_t> rgb) {
  const std::size_t index = outcome_.samples.size();
  if (index >= sample_times_us_.size()) {
    throw std::logic_error("a tracking window decoded more face frames than it planned");
  }
  FaceFrameAnalysis analysis = analyze_face_frame(
      models_, {.size = request_.face_frame, .rgb = rgb}, request_.source_display);
  for (std::size_t face = 0; face < analysis.faces.size(); ++face) {
    waiting_rgb_.push_back(std::move(analysis.snapshot_rgb.at(face)));
    waiting_for_.push_back({.sample = index, .face = face});
  }
  outcome_.samples.push_back({.timestamp_us = sample_times_us_[index],
                              .source_frame = std::nullopt,
                              .detections_over_cap = analysis.detections_over_cap,
                              .faces = std::move(analysis.faces)});
  if (waiting_rgb_.size() >= kPicturesPerBatch) encode_waiting_pictures();
}

void FaceWindowCapture::encode_waiting_pictures() {
  std::vector<std::vector<std::uint8_t>> pictures =
      encode_face_snapshots(ffmpeg_path_, waiting_rgb_);
  for (std::size_t index = 0; index < waiting_for_.size(); ++index) {
    const FacePosition& position = waiting_for_[index];
    outcome_.samples[position.sample].faces[position.face].snapshot_jpeg =
        std::move(pictures.at(index));
  }
  waiting_rgb_.clear();
  waiting_for_.clear();
}

FaceWindowOutcome FaceWindowCapture::finish(
    std::span<const std::optional<SourceFrameId>> source_frames) {
  encode_waiting_pictures();
  for (std::size_t index = 0; index < std::min(source_frames.size(), outcome_.samples.size()); ++index) {
    outcome_.samples[index].source_frame = source_frames[index];
  }
  return std::move(outcome_);
}

}  // namespace svp::vision::face_capture
