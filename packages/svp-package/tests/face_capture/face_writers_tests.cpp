// The files of the face appearance layer (RC2 §13.5.1, §18.4): what a capture
// result becomes in staging, and the entity and track each appearance adds to
// files that already hold the tracker's.

#include "svp/package/face_artifact_writer.hpp"
#include "svp/package/face_entity_writer.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/visual_tracking_quality.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using namespace svp::package;
using namespace svp::vision;
using namespace svp::vision::face_capture;

constexpr FrameSize kFaceFrame{1920, 1080};
constexpr FrameSize kRaster{640, 360};
constexpr std::int64_t kDurationUs = 45'000'000;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

std::string read_bytes(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  require(static_cast<bool>(input), "cannot open " + path.string());
  return {std::istreambuf_iterator<char>(input), {}};
}

std::vector<json> read_lines(const fs::path& path) {
  std::ifstream input(path);
  require(static_cast<bool>(input), "cannot open " + path.string());
  std::vector<json> records;
  for (std::string line; std::getline(input, line);) records.push_back(json::parse(line));
  return records;
}

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

// A model cache with the records of both face models and no model files: the
// writer reads only their identity.
void write_model_records(const fs::path& cache) {
  const std::string digest = "blake3:" + std::string(64, 'a');
  for (const std::string model :
       {svp::models::kYunetFaceDetectorModelId, svp::models::kSfaceFaceMatcherModelId}) {
    const json manifest = {
        {"schema_version", "svp-model-bundle-1"},
        {"model_id", model},
        {"display_name", model},
        {"source_registry", "github"},
        {"runtime", "onnxruntime"},
        {"format", "onnx"},
        {"supported_execution_providers", {"cpu"}},
        {"input_contract", json::object()},
        {"output_contract", json::object()},
        {"preprocessor_contract", json::object()},
        {"postprocessor_contract", json::object()},
        {"model_version", "test"},
        {"model_bundle_id", model + "@test+blake3_" + std::string(12, 'a')},
        {"bundle_blake3", digest},
        {"source_slug", "test/test"},
        {"source_revision", "test"},
        {"license", "MIT"},
        {"files", json::array({{{"path", "model.onnx"}, {"role", "model"}, {"blake3", digest}}})}};
    write_text(cache / model / "model.svpmodel.json", manifest.dump());
  }
}

struct Fixture {
  fs::path root = fs::temp_directory_path() / "svp-face-writers-tests";
  fs::path staging = root / "staging";
  fs::path cache = root / "models";
  FaceCaptureParameters parameters;
  FrameCatalog frames;
  FaceCaptureResult result;

  Fixture() {
    fs::remove_all(root);
    fs::create_directories(staging);
    write_model_records(cache);
    const auto sampling = visual_entity_sampling_options(
        visual_tracking_quality_policy(kDefaultVisualTrackingQuality));
    parameters = {.tracker_quality = std::string(
                      visual_tracking_quality_name(kDefaultVisualTrackingQuality)),
                  .sampling = make_face_sampling_plan(kDurationUs, sampling),
                  .source_display = kFaceFrame,
                  .face_frame = kFaceFrame};
    result.samples_planned = parameters.sampling.samples.size();
    result.samples_examined = result.samples_planned;
    result.shots_without_sample = 1;
    result.detections_over_cap = 2;
    result.appearances = {appearance(0, 3, {1, 0}), appearance(5, 1, {0})};
  }
  ~Fixture() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;

  // A face in `count` samples from sample `first`, with pictures of the
  // detections at `pictured`, best first.
  FaceAppearance appearance(std::size_t first, std::size_t count,
                            const std::vector<std::size_t>& pictured) {
    const auto& samples = parameters.sampling.samples;
    FaceAppearance face{.shot_id = "shot_000001", .detections = {}, .snapshots = {}};
    for (std::size_t index = 0; index < count; ++index) {
      const std::int64_t time = samples.at(first + index).timestamp_us;
      (void)frames.register_frame(time, kFaceCaptureFramePurpose);
      const double left = 480.0 + 3.0 * static_cast<double>(index);
      face.detections.push_back(
          {.sample_time_us = time, .box = {left, 270.0, left + 192.0, 486.0}, .confidence = 0.9});
    }
    for (const std::size_t detection : pictured) {
      const auto tag = static_cast<std::uint8_t>(first * 16 + detection);
      face.snapshots.push_back({.detection_index = detection,
                                .landmarks = {},
                                .jpeg = {0xFF, 0xD8, tag, 0xFF, 0xD9}});
    }
    face.start_us = face.detections.front().sample_time_us;
    face.end_us = face.detections.back().sample_time_us + parameters.sampling.sample_interval_us;
    return face;
  }

  json write() {
    return write_face_artifacts(staging, {.faces = result,
                                          .parameters = parameters,
                                          .raster = kRaster,
                                          .frames = frames,
                                          .model_cache_root = cache,
                                          .execution_provider = "cpu"});
  }
  json capture_record() const { return json::parse(read_bytes(staging / kFaceCaptureRecordEntry)); }
};

void the_records_point_at_each_other() {
  Fixture fixture;
  (void)fixture.write();
  const auto appearances = read_lines(fixture.staging / kFaceAppearancesEntry);
  const auto detections = read_lines(fixture.staging / kFaceDetectionsEntry);
  const auto snapshots = read_lines(fixture.staging / kFaceSnapshotsEntry);
  require(appearances.size() == 2 && detections.size() == 4 && snapshots.size() == 3,
          "one record for each appearance, detection and picture");

  std::set<std::string> detection_ids;
  std::set<std::string> snapshot_ids;
  for (const json& detection : detections) {
    detection_ids.insert(detection.at("id").get<std::string>());
    require(fixture.frames.planned_entries()
                    .at(*fixture.frames.get_frame_index(
                        detection.at("sample_time_us").get<std::int64_t>()))
                    .frame_id == detection.at("frame_id").get<std::string>(),
            "a detection names the frame of its sample");
  }
  for (const json& snapshot : snapshots) {
    snapshot_ids.insert(snapshot.at("id").get<std::string>());
    require(detection_ids.contains(snapshot.at("detection_id").get<std::string>()),
            "a picture names a detection");
    require(fs::file_size(fixture.staging / snapshot.at("path").get<std::string>()) ==
                snapshot.at("bytes").get<std::uintmax_t>(),
            "a picture's file has the recorded size");
  }
  require(detection_ids.size() == 4 && snapshot_ids.size() == 3, "IDs are unique");
  for (const json& appearance : appearances) {
    for (const json& id : appearance.at("snapshot_ids")) {
      require(snapshot_ids.contains(id.get<std::string>()), "an appearance names its pictures");
    }
  }
  // The best picture of the first face is of its second detection.
  require(snapshots.front().at("rank") == 1 &&
              snapshots.front().at("detection_id") == face_detection_id(1, 2),
          "pictures are ranked as the result ranks them");
  const std::string picture = read_bytes(fixture.staging / face_snapshot_entry(1, 1));
  const auto& jpeg = fixture.result.appearances.front().snapshots.front().jpeg;
  require(picture == std::string(jpeg.begin(), jpeg.end()), "a picture keeps its bytes");
  require(detections.front().at("box_px") == json({160, 90, 224, 162}),
          "box_px is on the analysis raster");
}

void the_capture_record_counts_what_was_written() {
  Fixture fixture;
  const json processor = fixture.write();
  const json record = fixture.capture_record();
  require(record.at("state") == kFaceCaptureCompleted && processor.at("status") == record["state"],
          "a run that examined every sample is completed");
  require(record.at("appearance_count") == 2 && record.at("detection_count") == 4 &&
              record.at("snapshot_count") == 3 && record.at("detections_over_cap") == 2 &&
              record.at("shots_without_sample") == 1,
          "the counts are those of the files");
  require(record.at("uncovered_spans") == json::array(), "nothing is uncovered");
  for (const json& output : processor.at("output_refs")) {
    require(fs::exists(fixture.staging / output.get<std::string>()),
            "the processor's outputs exist");
  }
  const FaceCaptureParameters recorded =
      face_capture_parameters_from_json(processor.at("parameters"));
  require(recorded.sampling.samples == fixture.parameters.sampling.samples,
          "the sampling plan can be read back");
  require(processor.dump().find("vector") == std::string::npos,
          "the record holds no matcher vector");
}

void a_gap_makes_the_capture_partial() {
  Fixture fixture;
  fixture.result.samples_examined -= 1;
  fixture.result.uncovered_spans = {{.start_us = 10, .end_us = 20}};
  const json processor = fixture.write();
  const json record = fixture.capture_record();
  require(record.at("state") == kFaceCapturePartial && processor.at("status") == record["state"],
          "a gap makes the state partial");
  require(record.at("uncovered_spans") ==
              json::array({{{"start_us", 10}, {"end_us", 20}, {"reason", kFaceUncoveredFrameDecode}}}),
          "the gap is recorded with its reason");
}

void no_faces_is_a_complete_answer() {
  Fixture fixture;
  fixture.result.appearances.clear();
  const json processor = fixture.write();
  for (const auto entry : {kFaceAppearancesEntry, kFaceDetectionsEntry, kFaceSnapshotsEntry}) {
    require(fs::is_empty(fixture.staging / entry), "the record files exist and are empty");
  }
  require(fixture.capture_record().at("state") == kFaceCaptureCompleted, "the state is completed");
  require(!fs::exists(fixture.staging / kFaceSnapshotFolder), "there is no picture folder");
  for (const json& output : processor.at("output_refs")) {
    require(output != kFaceSnapshotFolder, "the processor does not claim a picture folder");
  }
}

void a_build_without_faces_says_so() {
  Fixture fixture;
  write_face_capture_disabled(fixture.staging);
  require(fixture.capture_record() == json({{"schema_version", kFaceCaptureSchemaVersion},
                                            {"state", kFaceCaptureDisabled}}),
          "the record says disabled and nothing else");
  require(append_face_entities(fixture.staging) == 0 &&
              !fs::exists(fixture.staging / "entities" / "entities.jsonl"),
          "no face entity is added");
}

void missing_inputs_fail_the_build() {
  const auto refused = [](Fixture& fixture) {
    try {
      (void)fixture.write();
    } catch (const FaceCaptureError&) {
      return true;
    }
    return false;
  };
  Fixture no_model;
  fs::remove_all(no_model.cache / svp::models::kSfaceFaceMatcherModelId);
  require(refused(no_model), "a model without a record is refused");
  Fixture no_frame;
  no_frame.frames = FrameCatalog{};
  require(refused(no_frame), "a face in an unregistered frame is refused");
}

void each_appearance_adds_one_entity_and_track() {
  Fixture fixture;
  (void)fixture.write();
  const fs::path entities_path = fixture.staging / "entities" / "entities.jsonl";
  const fs::path tracks_path = fixture.staging / "entities" / "entity_tracks.jsonl";
  write_text(entities_path, "{\"id\":\"entity_000001\"}\n");
  write_text(tracks_path, "{\"id\":\"track_000001\"}\n");
  require(append_face_entities(fixture.staging) == 2, "both appearances are added");

  const auto entities = read_lines(entities_path);
  const auto tracks = read_lines(tracks_path);
  require(entities.size() == 3 && tracks.size() == 3 &&
              entities.front() == json({{"id", "entity_000001"}}),
          "the tracker's records stay first and unchanged");
  const auto appearances = read_lines(fixture.staging / kFaceAppearancesEntry);
  for (std::size_t index = 0; index < appearances.size(); ++index) {
    const json& entity = entities[index + 1];
    const json& track = tracks[index + 1];
    require(entity.at("id") == appearances[index].at("entity_id") &&
                track.at("id") == appearances[index].at("track_id") &&
                track.at("entity_id") == entity.at("id") &&
                entity.at("track_ids") == json::array({track.at("id")}),
            "entity, track and appearance name each other");
    require(entity.at("entity_type") == kFaceEntityType &&
                track.at("evidence_kind") == kFaceTrackEvidenceKind &&
                track.at("face_detection_count") == appearances[index].at("detection_count"),
            "a track declares the face detections it rests on");
  }
  require(std::abs(entities[1].at("average_screen_area").get<double>() - 0.1 * 0.2) < 1e-5,
          "the screen area is the mean of the boxes");
}

}  // namespace

int main() {
  try {
    the_records_point_at_each_other();
    the_capture_record_counts_what_was_written();
    a_gap_makes_the_capture_partial();
    no_faces_is_a_complete_answer();
    a_build_without_faces_says_so();
    missing_inputs_fail_the_build();
    each_appearance_adds_one_entity_and_track();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All face writer tests passed.\n";
  return 0;
}
