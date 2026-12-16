// Faces found, described and cut out of a drawn frame by the two real models.
// Needs SVP_MODEL_CACHE_ROOT to hold their bundles; prints "Skipping:"
// otherwise.

#include "drawn_face.hpp"
#include "face_test_support.hpp"

#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_window_capture.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using namespace svp::vision::face_capture;
using face_test::DrawnFrame;
using face_test::draw_frame;
using face_test::rejects;
using face_test::require;

constexpr FrameSize kFrame{1280, 720};

FaceModels load(const fs::path& cache, int threads) {
  FaceModelOptions options;
  options.threads = {.intra_op = threads, .inter_op = 1};
  return load_face_models(cache, options);
}

DrawnFrame two_faces() {
  return draw_frame(kFrame, {{400, 360, 160},
                             {900, 300, 100, {170, 120, 90}, {20, 20, 20}}});
}

void faces_are_found_and_described(const FaceModels& models) {
  const DrawnFrame frame = two_faces();
  const auto analysis = analyze_face_frame(models, frame.view(), kFrame);
  require(analysis.faces.size() == 2 && analysis.snapshot_rgb.size() == 2, "two faces");
  require(analysis.faces[0].confidence >= analysis.faces[1].confidence, "highest first");
  bool left = false;
  bool right = false;
  for (std::size_t index = 0; index < 2; ++index) {
    const FaceObservation& face = analysis.faces[index];
    left = left || (face.box.x0 < 400 && face.box.x1 > 400);
    right = right || (face.box.x0 < 900 && face.box.x1 > 900);
    require(face.confidence == recorded_confidence(face.confidence) &&
                face.confidence >= kMinConfidence && face.confidence <= 1.0,
            "the confidence is the recorded one");
    const auto& points = face.landmarks;
    require(points[0].x < points[2].x && points[2].x < points[1].x && points[3].x < points[4].x &&
                points[0].y < points[2].y && points[2].y < points[3].y,
            "eyes, nose and mouth in the stated order");
    double squares = 0.0;
    for (const float value : face.matcher_vector) squares += static_cast<double>(value) * value;
    require(face.matcher_vector.size() == kMatcherVectorLength &&
                std::abs(squares - 1.0) < 1e-5,
            "a vector of unit length");
    require(face.snapshot_jpeg.empty() &&
                analysis.snapshot_rgb[index].size() ==
                    static_cast<std::size_t>(kSnapshotEdgePx) * kSnapshotEdgePx * 3,
            "a picture that is not encoded yet");
  }
  require(left && right, "each at its own place");
}

void the_answer_depends_on_the_frame_alone(const FaceModels& models, const fs::path& cache) {
  const DrawnFrame frame = two_faces();
  const auto first = analyze_face_frame(models, frame.view(), kFrame);
  const auto empty = draw_frame(kFrame, {});
  require(analyze_face_frame(models, empty.view(), kFrame).faces.empty(), "no face, no find");
  for (const int threads : {1, 4}) {
    const auto again = analyze_face_frame(load(cache, threads), frame.view(), kFrame);
    require(again.faces == first.faces && again.snapshot_rgb == first.snapshot_rgb,
            "the same with any number of threads");
  }
}

void large_frames_are_found_at_the_same_place(const FaceModels& models) {
  constexpr int kScale = 3;
  const FrameSize large{kFrame.width * kScale, kFrame.height * kScale};
  const auto analysis =
      analyze_face_frame(models, draw_frame(large, {{400 * kScale, 360 * kScale, 160 * kScale}})
                                     .view(), large);
  require(analysis.faces.size() == 1, "one face");
  const FaceBox& box = analysis.faces.front().box;
  require(box.x0 < 400 * kScale && box.x1 > 400 * kScale && box.y0 < 360 * kScale &&
              box.y1 > 360 * kScale && box.height() > 160 * kScale,
          "the box is in pixels of the large frame");
}

void a_face_at_the_edge_is_cut(const FaceModels& models) {
  const auto frame = draw_frame(kFrame, {{400, 60, 160}});
  const auto analysis = analyze_face_frame(models, frame.view(), kFrame);
  require(analysis.faces.size() == 1 && analysis.faces[0].box.y0 == 0.0, "cut to the frame");
  require(analysis.snapshot_rgb[0][0] == 0, "black above the frame");
}

void small_faces_are_dropped(const FaceModels& models) {
  const DrawnFrame frame = two_faces();
  require(analyze_face_frame(models, frame.view(), {kFrame.width / 8, kFrame.height / 8})
              .faces.empty(),
          "too small in the source");
}

void a_window_keeps_each_frames_time(const FaceModels& models) {
  const std::vector<std::int64_t> window = {0, 100'000, 200'000, 300'000};
  FaceWindowCapture capture(
      models,
      {.source_display = kFrame, .face_frame = kFrame, .stride = 2, .sample_count = 2},
      window, "ffmpeg");
  const DrawnFrame empty = draw_frame(kFrame, {});
  for (int sample = 0; sample < 2; ++sample) capture.examine(empty.rgb);
  const std::vector<std::optional<svp::vision::DecoderFrameTime>> times = {
      svp::vision::DecoderFrameTime{.pts = 4, .timebase = {1, 30}, .seek_us = 0}, std::nullopt};
  const auto outcome = capture.finish(times);
  require(outcome.samples.size() == 2 && outcome.samples[0].timestamp_us == 0 &&
              outcome.samples[1].timestamp_us == 200'000 &&
              outcome.samples[0].decoder_time == times[0] && !outcome.samples[1].decoder_time,
          "each examined frame has the time of its own source frame");
}

void wrong_input_is_refused(const FaceModels& models) {
  DrawnFrame frame = two_faces();
  frame.rgb.pop_back();
  require(rejects<std::invalid_argument>(
              [&] { (void)analyze_face_frame(models, frame.view(), kFrame); }),
          "pixels that do not fill the frame");
}

void broken_bundles_are_named(const fs::path& cache) {
  const std::string detector = svp::models::kYunetFaceDetectorModelId;
  const fs::path folder =
      fs::temp_directory_path() / ("svp-face-models-" + std::to_string(::getpid()));
  const auto named = [&] {
    try {
      (void)load(folder, 1);
    } catch (const FaceCaptureError& error) {
      return std::string(error.what()).find(detector) != std::string::npos;
    }
    return false;
  };
  fs::create_directories(folder);
  const bool missing = named();
  fs::copy(cache / detector, folder / detector, fs::copy_options::recursive);
  for (const auto& entry : fs::directory_iterator(folder / detector)) {
    if (entry.path().extension() == ".onnx") {
      std::ofstream(entry.path(), std::ios::binary | std::ios::app) << 'x';
    }
  }
  const bool damaged = named();
  fs::remove_all(folder);
  require(missing, "a missing bundle is named");
  require(damaged, "a damaged bundle is named");
}

}  // namespace

int main() {
  const char* root = std::getenv("SVP_MODEL_CACHE_ROOT");
  const fs::path cache = root != nullptr ? root : "";
  for (const char* model : {svp::models::kYunetFaceDetectorModelId,
                            svp::models::kSfaceFaceMatcherModelId}) {
    if (cache.empty() || !fs::exists(cache / model / "model.svpmodel.json")) {
      std::cout << "Skipping: SVP_MODEL_CACHE_ROOT has no " << model << " bundle\n";
      return 0;
    }
  }
  return face_test::run([&] {
    const FaceModels models = load(cache, 2);
    faces_are_found_and_described(models);
    the_answer_depends_on_the_frame_alone(models, cache);
    large_frames_are_found_at_the_same_place(models);
    a_face_at_the_edge_is_cut(models);
    small_faces_are_dropped(models);
    a_window_keeps_each_frames_time(models);
    wrong_input_is_refused(models);
    broken_bundles_are_named(cache);
  });
}
