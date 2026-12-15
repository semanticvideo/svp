#include "face_test_layer.hpp"

#include "blake3_digest.hpp"
#include "digest_hex.hpp"
#include "face_test_picture.hpp"
#include "svp/media/canonical_raster.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/visual_tracking_quality.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

namespace svp::validation::test {
namespace {

namespace fs = std::filesystem;
namespace policy = svp::vision::face_capture;
using nlohmann::json;
using svp::package::EmbeddingInputKind;

// Long enough for a second tracking window.
constexpr std::int64_t kDurationUs = 25'000'000;
constexpr std::int64_t kShortShotUs = 1'000;
// The samples the short shot lies between, and those the partial layer did
// not decode: a stretch in the second shot, and the end of the video.
constexpr std::size_t kSampleBeforeShortShot = 15;
constexpr std::size_t kFirstUncovered = 12;
constexpr std::size_t kAfterUncovered = 14;
constexpr std::size_t kUncoveredAtEnd = 2;

struct Span {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// A face whose box, in fractions of the frame, moves a little to the left
// with each sample.
struct Face {
  std::size_t shot = 0;
  std::size_t first_sample = 0;
  policy::FaceBox first_box;
  std::vector<double> confidences;
};
constexpr double kMovePerSample = 0.003;

std::string numbered(const char* prefix, std::size_t number) {
  const std::string digits = std::to_string(number);
  return prefix + std::string(6 - digits.size(), '0') + digits;
}

std::string lower_hex_blake3(const std::string& bytes) {
  return digest_hex(blake3_of(std::as_bytes(std::span(bytes))));
}

policy::FaceCaptureParameters parameters_of(const VideoShape& shape) {
  const auto quality = svp::vision::VisualTrackingQuality::medium;
  policy::FaceCaptureParameters parameters;
  parameters.tracker_quality = svp::vision::visual_tracking_quality_name(quality);
  parameters.sampling = policy::make_face_sampling_plan(
      kDurationUs, svp::vision::visual_entity_sampling_options(
                       svp::vision::visual_tracking_quality_policy(quality)));
  parameters.source_display = policy::source_display_size(svp::media::compute_display_geometry(
      {.stored_width = shape.width,
       .stored_height = shape.height,
       .pixel_aspect_ratio = {shape.pixel_width, shape.pixel_height}}));
  parameters.face_frame = policy::face_frame_size(parameters.source_display);
  return parameters;
}

class LayerBuilder {
 public:
  explicit LayerBuilder(const VideoShape& shape) : shape_(shape) {
    layer_.parameters = parameters_of(shape);
    const auto raster = svp::media::compute_canonical_analysis_raster(
        {.stored_width = shape.width,
         .stored_height = shape.height,
         .pixel_aspect_ratio = {shape.pixel_width, shape.pixel_height}});
    layer_.raster = {raster.width, raster.height};
    add_shots_and_frames();
    layer_.model_hashes = model_hash_records();
  }

  FaceTestLayer take() { return std::move(layer_); }

  // Runs face capture over the video, without the samples of `uncovered`.
  void capture(const std::vector<Span>& uncovered) {
    const std::size_t window_start = first_sample_of_window(1);
    const std::vector<Face> faces{
        {0, 0, {.60, .20, .70, .42}, {.95, .97, .90}},
        {0, 1, {.10, .15, .20, .40}, {.85}},
        {1, 5, {.30, .30, .42, .61}, {.9, .93, .93, .88, .99}},
        {1, 5, {.88, 0.0, 1.0, .22}, {.8, .81}},
        {3, window_start - 2, {.45, .50, .52, .70}, {.9, .91, .92, .93}},
    };
    for (const Face& face : faces) add_face(face);
    add_processor(uncovered.empty() ? policy::kFaceCaptureCompleted
                                    : policy::kFaceCapturePartial);
    add_capture_record(uncovered);
  }

 private:
  const std::vector<policy::FaceSample>& samples() const {
    return layer_.parameters.sampling.samples;
  }

  std::size_t first_sample_of_window(std::size_t window) const {
    const auto found = std::ranges::find(samples(), window, &policy::FaceSample::window_index);
    require(found != samples().end(), "the video has a second window with samples");
    return static_cast<std::size_t>(found - samples().begin());
  }

  std::string frame_at(std::int64_t pts_us) {
    for (const json& frame : layer_.frames) {
      if (frame.at("pts_us") == pts_us) return frame.at("id");
    }
    // Apart from kFrameId, which the base package's keyframe names.
    return add_frame(numbered("frame_", 100 + layer_.frames.size()), pts_us);
  }

  std::string add_frame(std::string id, std::int64_t pts_us) {
    layer_.frames.push_back(
        {{"id", id},
         {"pts_us", pts_us},
         {"display_width", shape_.width},
         {"display_height", shape_.height},
         {"pixel_aspect_ratio",
          std::to_string(shape_.pixel_width) + ":" + std::to_string(shape_.pixel_height)},
         {"analysis_width", layer_.raster.width},
         {"analysis_height", layer_.raster.height}});
    return id;
  }

  void add_shot(std::string id, std::string frame_id, Span time) {
    layer_.shots.push_back({{"id", std::move(id)},
                            {"start_frame_id", std::move(frame_id)},
                            {"start_us", time.start_us},
                            {"end_us", time.end_us}});
  }

  void add_shots_and_frames() {
    const std::int64_t short_start = samples()[kSampleBeforeShortShot].timestamp_us + kShortShotUs;
    add_shot(std::string(kShotId), add_frame(std::string(kFrameId), kFramePtsUs),
             {0, kTextRegionEndUs});
    for (const Span& time : {Span{kTextRegionEndUs, short_start},
                             Span{short_start, short_start + kShortShotUs},
                             Span{short_start + kShortShotUs, kDurationUs}}) {
      add_shot(numbered("shot_", layer_.shots.size() + 1), frame_at(time.start_us), time);
    }
    for (const auto& sample : samples()) (void)frame_at(sample.timestamp_us);
    std::ranges::stable_sort(layer_.frames, {},
                             [](const json& frame) { return frame.at("pts_us").get<std::int64_t>(); });
  }

  void add_face(const Face& face) {
    const std::size_t number = layer_.appearances.size() + 1;
    const policy::FrameSize& frame = layer_.parameters.face_frame;
    const std::size_t last_sample = face.first_sample + face.confidences.size() - 1;
    const std::int64_t start_us = samples()[face.first_sample].timestamp_us;
    const std::int64_t end_us =
        std::min(samples()[last_sample].timestamp_us + layer_.parameters.sampling.sample_interval_us,
                 layer_.shots[face.shot].at("end_us").get<std::int64_t>());

    std::vector<policy::FaceBox> boxes;
    for (std::size_t index = 0; index < face.confidences.size(); ++index) {
      const double move = kMovePerSample * static_cast<double>(index);
      boxes.push_back({.x0 = (face.first_box.x0 - move) * frame.width,
                       .y0 = face.first_box.y0 * frame.height,
                       .x1 = (face.first_box.x1 - move) * frame.width,
                       .y1 = face.first_box.y1 * frame.height});
      const std::int64_t time_us = samples()[face.first_sample + index].timestamp_us;
      layer_.detections.push_back(
          {{"id", policy::face_detection_id(number, index + 1)},
           {"appearance_id", policy::face_appearance_id(number)},
           {"frame_id", frame_at(time_us)},
           {"sample_time_us", time_us},
           {"box_px", policy::recorded_box_px(boxes[index], frame, layer_.raster)},
           {"box_norm", policy::recorded_box_norm(boxes[index], frame)},
           {"confidence", policy::recorded_confidence(face.confidences[index])}});
    }

    const json snapshot_ids = add_snapshots(number, face, boxes);
    const std::string entity_id = policy::face_entity_id(number);
    const std::string track_id = policy::face_track_id(number);
    const std::string start_frame = frame_at(start_us);
    const std::string end_frame = frame_at(samples()[last_sample].timestamp_us);
    const std::string processor{policy::kFaceCaptureProcessorId};
    layer_.appearances.push_back({{"id", policy::face_appearance_id(number)},
                                  {"shot_id", layer_.shots[face.shot].at("id")},
                                  {"entity_id", entity_id},
                                  {"track_id", track_id},
                                  {"start_us", start_us},
                                  {"end_us", end_us},
                                  {"start_frame_id", start_frame},
                                  {"end_frame_id", end_frame},
                                  {"detection_count", face.confidences.size()},
                                  {"snapshot_ids", snapshot_ids},
                                  {"processor_id", processor}});
    layer_.entities.push_back({{"id", entity_id},
                               {"entity_type", std::string(policy::kFaceEntityType)},
                               {"first_seen_us", start_us},
                               {"last_seen_us", end_us},
                               {"track_ids", json::array({track_id})},
                               {"average_visibility", 1.0},
                               {"average_screen_area", 0.02},
                               {"evidence_sources", json::array({"face_detection"})},
                               {"primary_embedding_ref",
                                svp::package::embedding_record_id(
                                    EmbeddingInputKind::entity_primary_crop, entity_id)},
                               {"processor_id", processor}});
    layer_.tracks.push_back({{"id", track_id},
                             {"entity_id", entity_id},
                             {"start_us", start_us},
                             {"end_us", end_us},
                             {"start_frame_id", start_frame},
                             {"end_frame_id", end_frame},
                             {"evidence_kind", std::string(policy::kFaceTrackEvidenceKind)},
                             {"face_detection_count", face.confidences.size()},
                             {"region_count", 0},
                             {"lost_frame_count", 0},
                             {"reacquired", false},
                             {"confidence", 0.9},
                             {"tracking_method", "face_sample_linking"},
                             {"processor_id", processor}});
  }

  // Returns the appearance's snapshot IDs in rank order.
  json add_snapshots(std::size_t number, const Face& face,
                     const std::vector<policy::FaceBox>& boxes) {
    std::vector<std::size_t> ranked(boxes.size());
    for (std::size_t index = 0; index < ranked.size(); ++index) ranked[index] = index;
    std::ranges::stable_sort(ranked, std::greater{},
                             [&](std::size_t index) { return face.confidences[index]; });
    ranked.resize(std::min(ranked.size(), policy::kSnapshotsPerAppearance));

    json ids = json::array();
    for (std::size_t rank = 1; rank <= ranked.size(); ++rank) {
      const policy::FaceBox& box = boxes[ranked[rank - 1]];
      const auto square = policy::snapshot_square(box);
      json landmarks = json::array();
      for (const auto& point : policy::recorded_landmarks_px(
               {{{box.x0, box.y0}, {box.x1, box.y0}, {box.x0, box.y1}, {box.x1, box.y1}}},
               square)) {
        landmarks.push_back({point.x, point.y});
      }
      const std::string path = policy::face_snapshot_entry(number, rank);
      ids.push_back(policy::face_snapshot_id(number, rank));
      layer_.snapshots.push_back(
          {{"id", ids.back()},
           {"appearance_id", policy::face_appearance_id(number)},
           {"detection_id", policy::face_detection_id(number, ranked[rank - 1] + 1)},
           {"rank", rank},
           {"path", path},
           {"media_type", std::string(policy::kFaceSnapshotMediaType)},
           {"width", policy::kSnapshotEdgePx},
           {"height", policy::kSnapshotEdgePx},
           {"crop_box_norm",
            policy::recorded_crop_box_norm(square, layer_.parameters.face_frame)},
           {"landmarks_px", landmarks}});
      const auto picture = static_cast<std::uint32_t>(layer_.snapshots.size());
      set_picture(layer_, layer_.snapshots.size() - 1, test_picture(picture));
    }
    return ids;
  }

  void add_processor(std::string_view status) {
    json models = json::object();
    json model_refs = json::array();
    for (const auto& [role, model] : {std::pair<const char*, std::string_view>{
                                          "detector", svp::models::kYunetFaceDetectorModelId},
                                      {"matcher", svp::models::kSfaceFaceMatcherModelId}}) {
      const std::string model_id{model};
      const std::string bundle_id = model_id + "@bundle";
      const std::string hex = lower_hex_blake3(model_id);
      models[role] = {
          {"model_id", model_id}, {"model_bundle_id", bundle_id}, {"bundle_blake3", hex}};
      model_refs.push_back(model_id);
      layer_.model_hashes.push_back({{"id", model_id},
                                     {"model_bundle_id", bundle_id},
                                     {"bundle_blake3", "blake3:" + hex}});
    }
    layer_.processors.push_back(
        {{"id", std::string(policy::kFaceCaptureProcessorId)},
         {"name", "face capture"},
         {"version", "1"},
         {"input_refs", json::array({"media_000001"})},
         {"output_refs", json::array({std::string(policy::kFaceAppearancesEntry),
                                      std::string(policy::kFaceDetectionsEntry),
                                      std::string(policy::kFaceSnapshotsEntry)})},
         {"model_refs", model_refs},
         {"models", models},
         {"runtime", "onnxruntime"},
         {"execution_provider", "cpu"},
         {"status", std::string(status)},
         {"decoder", "ffmpeg"},
         {"picture_encoder",
          {{"name", "ffmpeg mjpeg"}, {"quality_scale", 2}, {"pixel_format", "yuvj420p"}}},
         {"parameters", policy::face_capture_parameters_to_json(layer_.parameters)}});
  }

  void add_capture_record(const std::vector<Span>& uncovered) {
    const auto covered = [&](std::int64_t time_us) {
      return std::ranges::none_of(uncovered, [&](const Span& span) {
        return time_us >= span.start_us && time_us < span.end_us;
      });
    };
    std::size_t examined = 0;
    for (const auto& sample : samples()) examined += covered(sample.timestamp_us) ? 1 : 0;
    const auto without_sample = std::ranges::count_if(layer_.shots, [&](const json& shot) {
      return std::ranges::none_of(samples(), [&](const policy::FaceSample& sample) {
        return covered(sample.timestamp_us) && shot.at("start_us") <= sample.timestamp_us &&
               shot.at("end_us") > sample.timestamp_us;
      });
    });
    json spans = json::array();
    for (const Span& span : uncovered) {
      spans.push_back({{"start_us", span.start_us},
                       {"end_us", span.end_us},
                       {"reason", std::string(policy::kFaceUncoveredFrameDecode)}});
    }
    layer_.capture = {
        {"schema_version", std::string(policy::kFaceCaptureSchemaVersion)},
        {"state", std::string(uncovered.empty() ? policy::kFaceCaptureCompleted
                                                : policy::kFaceCapturePartial)},
        {"policy_id", std::string(policy::kFaceCapturePolicyId)},
        {"processor_id", std::string(policy::kFaceCaptureProcessorId)},
        {"sample_interval_us", layer_.parameters.sampling.sample_interval_us},
        {"samples_planned", samples().size()},
        {"samples_examined", examined},
        {"shots_without_sample", without_sample},
        {"uncovered_spans", spans},
        {"detections_over_cap", 0},
        {"detection_count", layer_.detections.size()},
        {"appearance_count", layer_.appearances.size()},
        {"snapshot_count", layer_.snapshots.size()}};
  }

  VideoShape shape_;
  FaceTestLayer layer_;
};

void write_file(const fs::path& path, const std::string& bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << bytes;
  require(static_cast<bool>(output), "write " + path.string());
}

FixtureRow shot_row(const json& shot, const std::vector<json>& frames, std::uint32_t seed) {
  FixtureRow fixture = shot_keyframe_row();
  const std::string id = shot.at("id");
  const auto frame = std::ranges::find(frames, shot.at("start_frame_id"),
                                       [](const json& record) { return record.at("id"); });
  require(frame != frames.end(), "the shot's frame");
  fixture.row.id = svp::package::embedding_record_id(EmbeddingInputKind::shot_keyframe, id);
  fixture.row.input_ref = id;
  fixture.row.time = svp::package::EmbeddingSample{.sample_time_us = frame->at("pts_us"),
                                                   .source_frame_ref = frame->at("id")};
  fixture.vector = unit_vector(vision_set().dimension, seed);
  return fixture;
}

FixtureRow crop_row(const svp::package::EntityPrimaryCrop& crop, std::uint32_t seed) {
  require(crop.winner.has_value(), "a face entity has an eligible crop");
  FixtureRow fixture;
  fixture.row.id =
      svp::package::embedding_record_id(EmbeddingInputKind::entity_primary_crop, crop.entity_id);
  fixture.row.set_id = crop_set().id;
  fixture.row.input_kind = EmbeddingInputKind::entity_primary_crop;
  fixture.row.input_ref = crop.entity_id;
  fixture.row.time = svp::package::EmbeddingSample{.sample_time_us = crop.winner->frame_pts_us,
                                                   .source_frame_ref = crop.winner->frame_ref};
  fixture.row.locators = svp::package::entity_primary_crop_locators(*crop.winner);
  fixture.vector = unit_vector(crop_set().dimension, seed);
  return fixture;
}

void print(const std::vector<ValidationFinding>& findings) {
  for (const auto& finding : findings) {
    std::cerr << "  " << finding.code << ' ' << finding.path << ": " << finding.message << '\n';
  }
}

}  // namespace

FaceTestLayer completed_face_layer(const VideoShape& shape) {
  LayerBuilder builder(shape);
  builder.capture({});
  return builder.take();
}

FaceTestLayer partial_face_layer() {
  const auto samples = parameters_of({}).sampling.samples;
  LayerBuilder builder(VideoShape{});
  builder.capture(
      {{samples[kFirstUncovered].timestamp_us, samples[kAfterUncovered].timestamp_us},
       {samples[samples.size() - kUncoveredAtEnd].timestamp_us, kDurationUs}});
  return builder.take();
}

FaceTestLayer disabled_face_layer() {
  FaceTestLayer layer = absent_face_layer();
  layer.capture = {{"schema_version", std::string(policy::kFaceCaptureSchemaVersion)},
                   {"state", std::string(policy::kFaceCaptureDisabled)}};
  return layer;
}

FaceTestLayer absent_face_layer() { return LayerBuilder(VideoShape{}).take(); }

std::size_t first_record_of(const std::vector<json>& records, std::size_t number) {
  const std::string id = policy::face_appearance_id(number);
  const auto found = std::ranges::find_if(
      records, [&](const json& record) { return record.at("appearance_id") == id; });
  require(found != records.end(), "a record of " + id);
  return static_cast<std::size_t>(found - records.begin());
}

void set_picture(FaceTestLayer& layer, std::size_t snapshot, const std::string& bytes) {
  json& record = layer.snapshots.at(snapshot);
  record["bytes"] = bytes.size();
  record["blake3"] = lower_hex_blake3(bytes);
  layer.pictures[record.at("path").get<std::string>()] = bytes;
}

void write_face_layer(const fs::path& staging, const FaceTestLayer& layer) {
  write_jsonl(staging / svp::package::kFramesEntry, layer.frames);
  write_jsonl(staging / "timeline" / "shots.jsonl", layer.shots);
  write_jsonl(staging / "provenance" / "model_hashes.jsonl", layer.model_hashes);
  write_jsonl(staging / svp::package::kEntitiesEntry, layer.entities);
  if (!layer.tracks.empty()) {
    write_jsonl(staging / "entities" / "entity_tracks.jsonl", layer.tracks);
  }
  if (!layer.processors.empty()) {
    write_jsonl(staging / svp::package::kProcessorsEntry, layer.processors);
  }
  if (!layer.capture.is_null()) {
    write_file(staging / policy::kFaceCaptureRecordEntry, layer.capture.dump(2));
  }
  // A capture that ran writes its files even without a face.
  const bool ran = layer.capture.is_object() && layer.capture.contains("appearance_count");
  for (const auto& [entry, records] :
       {std::pair{policy::kFaceAppearancesEntry, &layer.appearances},
        {policy::kFaceDetectionsEntry, &layer.detections},
        {policy::kFaceSnapshotsEntry, &layer.snapshots}}) {
    if (ran || !records->empty()) write_jsonl(staging / entry, *records);
  }
  for (const auto& [entry, bytes] : layer.pictures) write_file(staging / entry, bytes);
}

std::vector<FixtureRow> face_layer_rows(const FaceTestLayer& layer) {
  std::vector<FixtureRow> rows = complete_rows();
  std::uint32_t seed = 100;
  for (const json& shot : layer.shots) {
    if (shot.at("id") != kShotId) rows.push_back(shot_row(shot, layer.frames, ++seed));
  }
  const svp::package::EntityPrimaryCropEvidence evidence{
      .entities = layer.entities,
      .spatial_regions = {},
      .text_regions = {},
      .text_observations = {},
      .frames = layer.frames,
      .face_appearances = layer.appearances,
      .face_detections = layer.detections};
  for (const auto& crop : svp::package::select_entity_primary_crops(evidence)) {
    rows.push_back(crop_row(crop, ++seed));
  }
  return rows;
}

ValidationReport validate_complete_package(const std::string& name, const FaceTestLayer& layer) {
  PackageSpec spec{.rows = face_layer_rows(layer),
                   .coverage = coverage_record(),
                   .edit_staging = [&](const fs::path& staging) {
                     write_face_layer(staging, layer);
                   }};
  if (!layer.entities.empty()) spec.sets.push_back(crop_set());
  return build_and_validate(name, spec);
}

std::vector<ValidationFinding> face_findings(const ValidationReport& report) {
  constexpr std::array kFaceCodes{kCodeFaceCaptureState, kCodeFaceAppearanceRecord,
                                  kCodeFaceSnapshotPayload};
  std::vector<ValidationFinding> findings;
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    std::ranges::copy_if(*bucket, std::back_inserter(findings), [&](const auto& finding) {
      return std::ranges::find(kFaceCodes, finding.code) != kFaceCodes.end();
    });
  }
  return findings;
}

std::vector<ValidationFinding> face_findings_of(
    const std::string& name, const FaceTestLayer& layer,
    const std::function<void(const fs::path& staging)>& edit) {
  return face_findings(build_and_validate(
      name, {.rows = complete_rows(), .edit_after_index = [&](const fs::path& staging) {
               write_face_layer(staging, layer);
               if (edit) edit(staging);
             }}));
}

void require_reported(const FaceTestLayer& layer, const std::vector<FaceDamage>& damages) {
  for (const FaceDamage& damage : damages) {
    FaceTestLayer damaged = layer;
    damage.edit(damaged);
    const auto findings = face_findings_of("face-damage", damaged);
    const std::string path = "/" + std::string(damage.entry);
    const bool reported = std::ranges::any_of(findings, [&](const ValidationFinding& finding) {
      return finding.code == damage.code && finding.path.starts_with(path);
    });
    if (!reported) print(findings);
    require(reported, std::string(damage.name) + " is reported as " + std::string(damage.code));
  }
}

}  // namespace svp::validation::test
