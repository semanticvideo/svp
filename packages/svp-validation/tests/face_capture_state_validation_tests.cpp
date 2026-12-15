// Whether a package says that face capture ran, and how (RC2 §18.4, §23.7):
// valid packages in every state, what must be absent when it did not run,
// the processor record, the samples and the counts. Also the same layer in a
// sidecar.

#include "face_test_layer.hpp"
#include "face_test_picture.hpp"
#include "iso_bmff_test_container.hpp"
#include "svp/package/embedded_svpi.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/svpi_validator.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <zip.h>

#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace policy = svp::vision::face_capture;
using namespace svp::validation::test;
using nlohmann::json;
using svp::validation::kCodeFaceCaptureState;
using svp::validation::ValidationFinding;
using svp::validation::ValidationReport;

using ErrorPlaces = std::set<std::pair<std::string, std::string>>;

ErrorPlaces error_places(const ValidationReport& report) {
  ErrorPlaces places;
  for (const auto& finding : report.errors) places.emplace(finding.code, finding.path);
  return places;
}

// The test packages leave out sections that have nothing to do with faces or
// embeddings, so a layer is valid when it adds no error to those.
void require_valid(const FaceTestLayer& layer, const std::string& what) {
  static const ErrorPlaces kWithoutLayer =
      error_places(build_and_validate("base", {.rows = complete_rows(),
                                               .coverage = coverage_record()}));
  const auto report = validate_complete_package("valid-layer", layer);
  for (const auto& finding : report.errors) {
    require(kWithoutLayer.contains({finding.code, finding.path}),
            what + ": " + finding.code + ' ' + finding.path + ' ' + finding.message);
  }
  require(face_findings(report).empty() && embedding_findings(report).empty(), what);
}

// A layer that keeps every record valid but holds no face.
FaceTestLayer layer_without_faces() {
  FaceTestLayer layer = completed_face_layer();
  for (auto records : {&FaceTestLayer::appearances, &FaceTestLayer::detections,
                       &FaceTestLayer::snapshots, &FaceTestLayer::entities,
                       &FaceTestLayer::tracks}) {
    (layer.*records).clear();
  }
  layer.pictures.clear();
  for (const char* count : {"appearance_count", "detection_count", "snapshot_count"}) {
    layer.capture[count] = 0;
  }
  return layer;
}

void test_valid_packages() {
  require_valid(absent_face_layer(), "a package without the layer");
  require_valid(disabled_face_layer(), "a package whose face capture was disabled");
  require_valid(layer_without_faces(), "a package in which no face was found");
  require_valid(partial_face_layer(), "a package with uncovered spans");
  // Square and other pixels, every orientation, and frames beyond the
  // largest face frame.
  for (const VideoShape& shape :
       {VideoShape{}, VideoShape{.width = 1080, .height = 1920},
        VideoShape{.width = 1001, .height = 563}, VideoShape{.width = 7680, .height = 4320},
        VideoShape{.width = 1440, .height = 1080, .pixel_width = 4, .pixel_height = 3},
        VideoShape{.width = 720, .height = 576, .pixel_width = 16, .pixel_height = 15}}) {
    require_valid(completed_face_layer(shape), "a video of " + std::to_string(shape.width) + "x" +
                                                   std::to_string(shape.height));
  }
}

FaceDamage state_damage(std::string_view name, std::function<void(FaceTestLayer&)> edit,
                        std::string_view entry) {
  return {name, std::move(edit), kCodeFaceCaptureState, entry};
}

// Every part of the layer, alone in a package that says it has none.
void test_layer_must_be_absent() {
  const auto full = completed_face_layer();
  const auto with = [&](std::vector<json> FaceTestLayer::*records) {
    return [&full, records](FaceTestLayer& layer) { layer.*records = full.*records; };
  };
  std::vector<FaceDamage> damages{
      state_damage("appearances", with(&FaceTestLayer::appearances),
                   policy::kFaceAppearancesEntry),
      state_damage("detections", with(&FaceTestLayer::detections), policy::kFaceDetectionsEntry),
      state_damage("snapshot records", with(&FaceTestLayer::snapshots),
                   policy::kFaceSnapshotsEntry),
      state_damage("face entities", with(&FaceTestLayer::entities), svp::package::kEntitiesEntry),
      state_damage("face tracks", with(&FaceTestLayer::tracks), "entities/entity_tracks.jsonl"),
      state_damage("the processor", with(&FaceTestLayer::processors),
                   svp::package::kProcessorsEntry),
      state_damage("snapshot files",
                   [&](FaceTestLayer& layer) { layer.pictures = full.pictures; },
                   policy::kFaceSnapshotFolder),
      state_damage("a face track under another ID",
                   [&](FaceTestLayer& layer) {
                     layer.tracks = {full.tracks[0]};
                     layer.tracks[0]["id"] = "track_000001_a";
                   },
                   "entities/entity_tracks.jsonl"),
  };
  require_reported(absent_face_layer(), damages);
  require_reported(disabled_face_layer(), damages);
  // An empty file is a face file too.
  for (const std::string_view entry :
       {policy::kFaceAppearancesEntry, policy::kFaceDetectionsEntry,
        policy::kFaceSnapshotsEntry}) {
    const auto findings =
        face_findings_of("empty-file", absent_face_layer(),
                         [&](const fs::path& staging) { write_jsonl(staging / entry, {}); });
    require(has_finding(findings, kCodeFaceCaptureState, "/" + std::string(entry)),
            "an empty " + std::string(entry) + " is reported");
  }
}

FaceDamage capture_field(std::string_view name, const char* field, json value) {
  return state_damage(name, [=](FaceTestLayer& layer) { layer.capture[field] = value; },
                      policy::kFaceCaptureRecordEntry);
}

void test_capture_record() {
  const auto layer = completed_face_layer();
  const std::uint64_t huge = std::numeric_limits<std::uint64_t>::max();
  std::vector<FaceDamage> damages{
      capture_field("an unknown state", "state", "running"),
      capture_field("a state of another type", "state", 1),
      capture_field("another schema version", "schema_version", "svp-face-capture-2"),
      capture_field("another policy", "policy_id", "face_capture_v2"),
      capture_field("another processor", "processor_id", "proc_other_0001"),
      capture_field("another sample interval", "sample_interval_us", 500'000),
      capture_field("one sample more than planned", "samples_planned",
                    layer.parameters.sampling.samples.size() + 1),
      capture_field("one sample less examined", "samples_examined",
                    layer.parameters.sampling.samples.size() - 1),
      capture_field("no shot without a sample", "shots_without_sample", 0),
      capture_field("another detection count", "detection_count", 1),
      capture_field("another appearance count", "appearance_count", huge),
      capture_field("another snapshot count", "snapshot_count", 0),
      capture_field("a negative count", "detections_over_cap", -1),
      capture_field("partial without a reason", "state", std::string(policy::kFaceCapturePartial)),
      capture_field("an extra field", "note", "x"),
      state_damage("a record that is no object",
                   [](FaceTestLayer& damaged) { damaged.capture = json::array({1}); },
                   policy::kFaceCaptureRecordEntry),
  };
  // A capture that ran states everything.
  for (const auto& [field, unused] : layer.capture.items()) {
    damages.push_back(state_damage("a missing field",
                                   [field](FaceTestLayer& damaged) { damaged.capture.erase(field); },
                                   policy::kFaceCaptureRecordEntry));
  }
  require_reported(layer, damages);
  require_reported(disabled_face_layer(),
                   {capture_field("a disabled capture with a count", "detection_count", 0)});

  // The three files exist even when no face was found.
  const auto empty = layer_without_faces();
  for (const std::string_view entry :
       {policy::kFaceAppearancesEntry, policy::kFaceDetectionsEntry,
        policy::kFaceSnapshotsEntry}) {
    const auto findings = face_findings_of("missing-file", empty, [&](const fs::path& staging) {
      fs::remove(staging / entry);
    });
    require(has_finding(findings, kCodeFaceCaptureState, "/" + std::string(entry)),
            "a missing " + std::string(entry) + " is reported");
  }
}

void test_uncovered_spans() {
  const auto layer = partial_face_layer();
  const auto spans = [](std::string_view name, std::function<void(json&)> edit) {
    return state_damage(name,
                        [edit = std::move(edit)](FaceTestLayer& damaged) {
                          edit(damaged.capture["uncovered_spans"]);
                        },
                        policy::kFaceCaptureRecordEntry);
  };
  const auto moved = [](const char* edge, std::int64_t by) {
    return [=](json& recorded) {
      recorded[0][edge] = recorded[0][edge].get<std::int64_t>() + by;
    };
  };
  const std::int64_t interval_us = layer.parameters.sampling.sample_interval_us;
  require_reported(
      layer,
      {
          spans("a span that starts between samples", moved("start_us", 1)),
          spans("a span that ends between samples", moved("end_us", 1)),
          spans("a span of one sample more", moved("end_us", interval_us)),
          spans("a span that ends before it starts", moved("end_us", -2 * interval_us)),
          spans("a span beyond the video",
                moved("end_us", std::numeric_limits<std::int32_t>::max())),
          spans("spans out of order",
                [](json& recorded) { std::swap(recorded[0], recorded[1]); }),
          spans("one span twice", [](json& recorded) { recorded.push_back(recorded[1]); }),
          spans("another reason", [](json& recorded) { recorded[0]["reason"] = "skipped"; }),
          spans("no spans", [](json& recorded) { recorded.clear(); }),
          capture_field("completed with spans", "state",
                        std::string(policy::kFaceCaptureCompleted)),
      });

  // A face cannot have been found where nothing was examined.
  FaceDamage inside{"a detection in an uncovered span",
                    [](FaceTestLayer& damaged) {
                      const json& face = damaged.detections.front();
                      json& span = damaged.capture["uncovered_spans"][0];
                      span["start_us"] = face.at("sample_time_us");
                    },
                    svp::validation::kCodeFaceAppearanceRecord, policy::kFaceDetectionsEntry};
  require_reported(layer, {inside});
}

void test_processor() {
  const auto layer = completed_face_layer();
  const auto processor = [](std::string_view name, std::function<void(json&)> edit) {
    return state_damage(name,
                        [edit = std::move(edit)](FaceTestLayer& damaged) {
                          edit(damaged.processors[0]);
                        },
                        svp::package::kProcessorsEntry);
  };
  std::vector<FaceDamage> damages{
      state_damage("no processor", [](FaceTestLayer& damaged) { damaged.processors.clear(); },
                   svp::package::kProcessorsEntry),
      state_damage("two processors",
                   [](FaceTestLayer& damaged) {
                     damaged.processors.push_back(damaged.processors[0]);
                   },
                   svp::package::kProcessorsEntry),
      state_damage("models without records",
                   [](FaceTestLayer& damaged) { damaged.model_hashes = model_hash_records(); },
                   svp::package::kProcessorsEntry),
      processor("another status", [](json& record) { record["status"] = "partial"; }),
      processor("another model bundle",
                [](json& record) {
                  record["models"]["matcher"]["bundle_blake3"] = std::string(64, '0');
                }),
      processor("exchanged models",
                [](json& record) {
                  std::swap(record["models"]["matcher"], record["models"]["detector"]);
                }),
      processor("one model", [](json& record) { record["model_refs"].erase(1); }),
      processor("an unnamed encoder",
                [](json& record) { record["picture_encoder"].erase("pixel_format"); }),
      processor("no outputs", [](json& record) { record["output_refs"] = json::array(); }),
      processor("another limit",
                [](json& record) { record["parameters"]["policy"]["min_confidence"] = 0.5; }),
      processor("another stride", [](json& record) { record["parameters"]["sample_stride"] = 1; }),
      processor("another video duration",
                [](json& record) {
                  auto& duration = record["parameters"]["tracker_sampling"]["duration_us"];
                  duration = duration.get<std::int64_t>() + 1;
                }),
      processor("a duration beyond every video",
                [](json& record) {
                  record["parameters"]["tracker_sampling"]["duration_us"] =
                      std::numeric_limits<std::int64_t>::max();
                }),
      processor("another display size",
                [](json& record) {
                  record["parameters"]["source_display"] = {{"width", 1280}, {"height", 720}};
                  record["parameters"]["face_frame"] = {{"width", 1280}, {"height", 720}};
                }),
  };
  for (const char* field : {"name", "version", "runtime", "execution_provider", "decoder",
                            "models", "model_refs", "input_refs", "parameters"}) {
    damages.push_back(
        processor("a missing field", [field](json& record) { record.erase(field); }));
  }
  require_reported(layer, damages);
}

// The crop embedding of a face entity names the detection it was cut from.
void test_crop_evidence() {
  const auto layer = completed_face_layer();
  const auto findings_with = [&](const std::function<void(FixtureRow&)>& edit) {
    auto rows = face_layer_rows(layer);
    edit(rows.back());
    return embedding_findings(build_and_validate(
        "face-crop", {.rows = rows,
                      .coverage = coverage_record(),
                      .edit_staging = [&](const fs::path& staging) {
                        write_face_layer(staging, layer);
                      },
                      .sets = {text_set(), vision_set(), crop_set()}}));
  };
  require(findings_with([](FixtureRow&) {}).empty(), "a crop of the winning detection");
  for (const std::string& evidence :
       {policy::face_detection_id(1, 1), policy::face_detection_id(99, 1)}) {
    require(has_code(findings_with([&](FixtureRow& row) {
                       row.row.locators["source_evidence_ref"] = evidence;
                     }),
                     svp::validation::kCodeEmbeddingUnresolvedReference),
            "a crop of " + evidence + " is reported");
  }
}

// --- Sidecars ---------------------------------------------------------------

class SidecarDirectory {
 public:
  SidecarDirectory()
      : path_(fs::temp_directory_path() /
              ("svp-face-sidecar-" + std::to_string(std::random_device{}()))) {
    fs::create_directories(path_);
  }
  ~SidecarDirectory() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  SidecarDirectory(const SidecarDirectory&) = delete;
  SidecarDirectory& operator=(const SidecarDirectory&) = delete;
  [[nodiscard]] const fs::path& path() const noexcept { return path_; }

 private:
  fs::path path_;
};

// A sidecar of the layer's files. What else a sidecar needs is left out: only
// its face findings are read.
fs::path write_sidecar(const fs::path& directory, const FaceTestLayer& layer) {
  const fs::path staging = directory / "staging";
  fs::remove_all(staging);
  write_face_layer(staging, layer);
  const fs::path sidecar = directory / "face.svpi";
  int error = 0;
  zip_t* archive = zip_open(sidecar.string().c_str(), ZIP_CREATE | ZIP_TRUNCATE, &error);
  require(archive != nullptr, "open the sidecar");
  for (const auto& file : fs::recursive_directory_iterator(staging)) {
    if (!file.is_regular_file()) continue;
    zip_source_t* source = zip_source_file(archive, file.path().string().c_str(), 0, -1);
    const std::string entry = fs::relative(file.path(), staging).generic_string();
    require(zip_file_add(archive, entry.c_str(), source, ZIP_FL_ENC_UTF_8) >= 0, "add " + entry);
  }
  require(zip_close(archive) == 0, "close the sidecar");
  return sidecar;
}

std::vector<ValidationFinding> sidecar_findings(const fs::path& path) {
  const fs::path spec = fs::path{SVP_SOURCE_DIR} / "spec";
  svp::validation::SvpiValidatorOptions options;
  options.validation_codes_path = spec / "registries" / "validation-codes.json";
  options.registry_root_path = spec / "registries";
  options.schema_root_path = spec / "schemas";
  options.allow_embedded_transport = true;
  return face_findings(svp::validation::validate_svpi_package(path, options));
}

void test_sidecars() {
  const SidecarDirectory directory;
  const auto container = directory.path() / "clean.mp4";
  const auto embedded = directory.path() / "embedded.mp4";
  write_test_container(container);

  // The findings of a sidecar, which are the same inside a video.
  const auto findings_of = [&](const FaceTestLayer& layer) {
    const auto sidecar = write_sidecar(directory.path(), layer);
    const auto findings = sidecar_findings(sidecar);
    fs::remove(embedded);
    require(svp::package::embed_svpi_in_iso_bmff(container, sidecar, embedded).success,
            "embed the sidecar");
    const auto inside = sidecar_findings(embedded);
    require(inside.size() == findings.size(), "an embedded sidecar has the same findings");
    for (const auto& finding : findings) {
      require(has_finding(inside, finding.code, finding.path),
              "an embedded sidecar has the finding " + finding.message);
    }
    return findings;
  };

  for (const auto& layer : {completed_face_layer(), partial_face_layer(), disabled_face_layer(),
                            absent_face_layer()}) {
    require(findings_of(layer).empty(), "a valid layer in a sidecar");
  }

  FaceTestLayer undeclared = completed_face_layer();
  undeclared.capture = nullptr;
  require(has_code(findings_of(undeclared), kCodeFaceCaptureState),
          "a sidecar with faces and no capture record");
  FaceTestLayer damaged = completed_face_layer();
  damaged.detections[0]["confidence"] = 0.1;
  require(has_code(findings_of(damaged), svp::validation::kCodeFaceAppearanceRecord),
          "a sidecar with a doubtful face");
  damaged = completed_face_layer();
  set_picture(damaged, 0, test_picture(1) + "x");
  require(has_code(findings_of(damaged), svp::validation::kCodeFaceSnapshotPayload),
          "a sidecar with a damaged picture");
}

}  // namespace

int main() {
  try {
    test_valid_packages();
    test_layer_must_be_absent();
    test_capture_record();
    test_uncovered_spans();
    test_processor();
    test_crop_evidence();
    test_sidecars();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
  std::cout << "face capture state validation tests passed\n";
  return 0;
}
