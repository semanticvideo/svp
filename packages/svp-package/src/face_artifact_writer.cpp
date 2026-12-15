#include "svp/package/face_artifact_writer.hpp"

#include "svp/exec/blake3_digest.hpp"
#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/face_capture/face_snapshot_encoder.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::package {
namespace {

namespace faces = svp::vision::face_capture;

constexpr const char* kModelManifestName = "model.svpmodel.json";
// The name processor records give the decoded frames faces are found in,
// which are not a package entry.
constexpr const char* kFaceFramesRef = "source_display_frames";
constexpr const char* kShotsEntry = "timeline/shots.jsonl";

// A staging file whose failed write is an error, not a short file.
class StagedFile {
 public:
  StagedFile(const std::filesystem::path& staging_dir, std::string_view entry)
      : entry_(entry), path_(staging_dir / entry) {
    std::filesystem::create_directories(path_.parent_path());
    output_.open(path_, std::ios::binary | std::ios::trunc);
    check();
  }

  void line(const nlohmann::json& record) { output_ << record.dump() << '\n'; }

  void bytes(const std::vector<std::uint8_t>& content) {
    output_.write(reinterpret_cast<const char*>(content.data()),
                  static_cast<std::streamsize>(content.size()));
  }

  void close() {
    output_.close();
    check();
  }

 private:
  void check() const {
    if (!output_) throw faces::FaceCaptureError("cannot write " + std::string(entry_));
  }

  std::string_view entry_;
  std::filesystem::path path_;
  std::ofstream output_;
};

std::string frame_id(const svp::vision::FrameCatalog& frames, std::int64_t sample_time_us) {
  const std::optional<std::size_t> index = frames.get_frame_index(sample_time_us);
  if (!index) {
    throw faces::FaceCaptureError("face sample at " + std::to_string(sample_time_us) +
                                  "us has no frame record");
  }
  return frames.planned_entries()[*index].frame_id;
}

nlohmann::json landmarks_json(const faces::FaceLandmarks& landmarks) {
  nlohmann::json value = nlohmann::json::array();
  for (const faces::FacePoint& point : landmarks) value.push_back({point.x, point.y});
  return value;
}

nlohmann::json appearance_record(std::size_t number, const faces::FaceAppearance& appearance,
                                 const svp::vision::FrameCatalog& frames) {
  nlohmann::json snapshot_ids = nlohmann::json::array();
  for (std::size_t rank = 1; rank <= appearance.snapshots.size(); ++rank) {
    snapshot_ids.push_back(faces::face_snapshot_id(number, rank));
  }
  return {{"id", faces::face_appearance_id(number)},
          {"shot_id", appearance.shot_id},
          {"entity_id", faces::face_entity_id(number)},
          {"track_id", faces::face_track_id(number)},
          {"start_us", appearance.start_us},
          {"end_us", appearance.end_us},
          {"start_frame_id", frame_id(frames, appearance.detections.front().sample_time_us)},
          {"end_frame_id", frame_id(frames, appearance.detections.back().sample_time_us)},
          {"detection_count", appearance.detections.size()},
          {"snapshot_ids", std::move(snapshot_ids)},
          {"processor_id", faces::kFaceCaptureProcessorId}};
}

nlohmann::json detection_record(std::size_t number, std::size_t position,
                                const faces::FaceDetectionEntry& detection,
                                const FaceArtifactInputs& inputs) {
  const faces::FrameSize& face_frame = inputs.parameters.face_frame;
  return {{"id", faces::face_detection_id(number, position)},
          {"appearance_id", faces::face_appearance_id(number)},
          {"frame_id", frame_id(inputs.frames, detection.sample_time_us)},
          {"sample_time_us", detection.sample_time_us},
          {"box_px", faces::recorded_box_px(detection.box, face_frame, inputs.raster)},
          {"box_norm", faces::recorded_box_norm(detection.box, face_frame)},
          {"confidence", detection.confidence}};
}

nlohmann::json snapshot_record(std::size_t number, std::size_t rank,
                               const faces::FaceSnapshotEntry& snapshot,
                               const faces::FaceBox& box, const faces::FrameSize& face_frame) {
  const faces::SnapshotSquare square = faces::snapshot_square(box);
  return {{"id", faces::face_snapshot_id(number, rank)},
          {"appearance_id", faces::face_appearance_id(number)},
          {"detection_id", faces::face_detection_id(number, snapshot.detection_index + 1)},
          {"rank", rank},
          {"path", faces::face_snapshot_entry(number, rank)},
          {"media_type", faces::kFaceSnapshotMediaType},
          {"width", faces::kSnapshotEdgePx},
          {"height", faces::kSnapshotEdgePx},
          {"bytes", snapshot.jpeg.size()},
          {"blake3", svp::exec::blake3_hex(svp::exec::blake3_digest(std::string_view(
                         reinterpret_cast<const char*>(snapshot.jpeg.data()),
                         snapshot.jpeg.size())))},
          {"crop_box_norm", faces::recorded_crop_box_norm(square, face_frame)},
          {"landmarks_px",
           landmarks_json(faces::recorded_landmarks_px(snapshot.landmarks, square))}};
}

struct FaceRecordCounts {
  std::size_t detections = 0;
  std::size_t snapshots = 0;
};

FaceRecordCounts write_records(const std::filesystem::path& staging_dir,
                               const FaceArtifactInputs& inputs) {
  StagedFile appearances(staging_dir, faces::kFaceAppearancesEntry);
  StagedFile detections(staging_dir, faces::kFaceDetectionsEntry);
  StagedFile snapshots(staging_dir, faces::kFaceSnapshotsEntry);
  FaceRecordCounts counts;
  for (std::size_t index = 0; index < inputs.faces.appearances.size(); ++index) {
    const faces::FaceAppearance& appearance = inputs.faces.appearances[index];
    const std::size_t number = index + 1;
    appearances.line(appearance_record(number, appearance, inputs.frames));
    for (std::size_t position = 0; position < appearance.detections.size(); ++position) {
      detections.line(
          detection_record(number, position + 1, appearance.detections[position], inputs));
    }
    for (std::size_t position = 0; position < appearance.snapshots.size(); ++position) {
      const faces::FaceSnapshotEntry& snapshot = appearance.snapshots[position];
      const std::size_t rank = position + 1;
      snapshots.line(snapshot_record(number, rank, snapshot,
                                     appearance.detections.at(snapshot.detection_index).box,
                                     inputs.parameters.face_frame));
      const std::string entry = faces::face_snapshot_entry(number, rank);
      StagedFile picture(staging_dir, entry);
      picture.bytes(snapshot.jpeg);
      picture.close();
    }
    counts.detections += appearance.detections.size();
    counts.snapshots += appearance.snapshots.size();
  }
  appearances.close();
  detections.close();
  snapshots.close();
  return counts;
}

void write_capture_record(const std::filesystem::path& staging_dir, const nlohmann::json& record) {
  StagedFile output(staging_dir, faces::kFaceCaptureRecordEntry);
  output.line(record);
  output.close();
}

std::string_view capture_state(const faces::FaceCaptureResult& result) {
  return result.uncovered_spans.empty() ? faces::kFaceCaptureCompleted
                                        : faces::kFaceCapturePartial;
}

nlohmann::json capture_record(const FaceArtifactInputs& inputs, const FaceRecordCounts& counts) {
  nlohmann::json uncovered = nlohmann::json::array();
  for (const faces::UncoveredSpan& span : inputs.faces.uncovered_spans) {
    uncovered.push_back({{"start_us", span.start_us},
                         {"end_us", span.end_us},
                         {"reason", faces::kFaceUncoveredFrameDecode}});
  }
  return {{"schema_version", faces::kFaceCaptureSchemaVersion},
          {"state", capture_state(inputs.faces)},
          {"policy_id", faces::kFaceCapturePolicyId},
          {"processor_id", faces::kFaceCaptureProcessorId},
          {"sample_interval_us", inputs.parameters.sampling.sample_interval_us},
          {"samples_planned", inputs.faces.samples_planned},
          {"samples_examined", inputs.faces.samples_examined},
          {"shots_without_sample", inputs.faces.shots_without_sample},
          {"uncovered_spans", std::move(uncovered)},
          {"detections_over_cap", inputs.faces.detections_over_cap},
          {"detection_count", counts.detections},
          {"appearance_count", inputs.faces.appearances.size()},
          {"snapshot_count", counts.snapshots}};
}

nlohmann::json model_identity(const std::filesystem::path& model_cache_root,
                              const std::string& model_id) {
  try {
    const auto bundle = svp::models::find_model_bundle_dir(model_cache_root, model_id);
    if (!bundle) throw std::runtime_error("its bundle is not in the model cache");
    const svp::models::ModelBundleManifest manifest =
        svp::models::load_model_bundle_manifest(*bundle / kModelManifestName);
    return {{"model_id", manifest.model_id},
            {"model_bundle_id", manifest.model_bundle_id},
            {"bundle_blake3", manifest.bundle_blake3.hex_value()}};
  } catch (const std::exception& error) {
    throw faces::FaceCaptureError("cannot identify " + model_id + ": " + error.what());
  }
}

nlohmann::json processor_record(const FaceArtifactInputs& inputs) {
  nlohmann::json outputs = {faces::kFaceAppearancesEntry, faces::kFaceDetectionsEntry,
                            faces::kFaceSnapshotsEntry};
  if (!inputs.faces.appearances.empty()) outputs.push_back(faces::kFaceSnapshotFolder);
  outputs.push_back(faces::kFaceCaptureRecordEntry);
  return {
      {"id", faces::kFaceCaptureProcessorId},
      {"name", "svp face capture"},
      {"version", "svp-face-capture-v1"},
      {"input_refs", {kFaceFramesRef, kShotsEntry}},
      {"output_refs", std::move(outputs)},
      {"model_refs",
       {svp::models::kYunetFaceDetectorModelId, svp::models::kSfaceFaceMatcherModelId}},
      {"models",
       {{"detector",
         model_identity(inputs.model_cache_root, svp::models::kYunetFaceDetectorModelId)},
        {"matcher",
         model_identity(inputs.model_cache_root, svp::models::kSfaceFaceMatcherModelId)}}},
      {"task_ids", nlohmann::json::array({"task.vision.face_capture"})},
      {"cache_keys", nlohmann::json::array()},
      {"status", capture_state(inputs.faces)},
      {"runtime", "onnxruntime"},
      {"execution_provider", inputs.execution_provider},
      {"decoder", "ffmpeg"},
      {"picture_encoder",
       {{"name", faces::kSnapshotEncoder},
        {"quality_scale", faces::kSnapshotQualityScale},
        {"pixel_format", faces::kSnapshotPixelFormat}}},
      {"parameters", faces::face_capture_parameters_to_json(inputs.parameters)}};
}

}  // namespace

nlohmann::json write_face_artifacts(const std::filesystem::path& staging_dir,
                                    const FaceArtifactInputs& inputs) {
  const FaceRecordCounts counts = write_records(staging_dir, inputs);
  write_capture_record(staging_dir, capture_record(inputs, counts));
  return processor_record(inputs);
}

void write_face_capture_disabled(const std::filesystem::path& staging_dir) {
  write_capture_record(staging_dir, {{"schema_version", faces::kFaceCaptureSchemaVersion},
                                     {"state", faces::kFaceCaptureDisabled}});
}

}  // namespace svp::package
