// The records of the face appearance layer (RC2 §13.5, §23 rules 21-24):
// appearances, detections, and the entities and tracks that declare them.
// Each test damages one part of a valid layer.

#include "face_test_layer.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/relationship_type_policy.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace policy = svp::vision::face_capture;
using namespace svp::validation::test;
using nlohmann::json;
using svp::validation::kCodeFaceAppearanceRecord;

constexpr std::string_view kTracksEntry = "entities/entity_tracks.jsonl";

// The position of the first detection of the appearance at `position`.
std::size_t first_detection(const FaceTestLayer& layer, std::size_t position) {
  return first_record_of(layer.detections, position + 1);
}

// Rewrites a detection's two recorded boxes from one in fractions of the
// frame, so they still agree.
void set_box(FaceTestLayer& layer, std::size_t detection, const policy::FaceBox& fractions) {
  const auto& frame = layer.parameters.face_frame;
  const policy::FaceBox box{.x0 = fractions.x0 * frame.width,
                            .y0 = fractions.y0 * frame.height,
                            .x1 = fractions.x1 * frame.width,
                            .y1 = fractions.y1 * frame.height};
  json& record = layer.detections.at(detection);
  record["box_norm"] = policy::recorded_box_norm(box, frame);
  record["box_px"] = policy::recorded_box_px(box, frame, layer.raster);
}

FaceDamage appearance_damage(std::string_view name, std::function<void(FaceTestLayer&)> edit) {
  return {name, std::move(edit), kCodeFaceAppearanceRecord, policy::kFaceAppearancesEntry};
}

FaceDamage detection_damage(std::string_view name, std::function<void(FaceTestLayer&)> edit) {
  return {name, std::move(edit), kCodeFaceAppearanceRecord, policy::kFaceDetectionsEntry};
}

// Sets one field of the long appearance.
FaceDamage appearance_field(std::string_view name, const char* field, json value) {
  return appearance_damage(name, [=](FaceTestLayer& layer) {
    layer.appearances[kLongAppearance][field] = value;
  });
}

// Sets one field of the long appearance's second detection.
FaceDamage detection_field(std::string_view name, const char* field, json value) {
  return detection_damage(name, [=](FaceTestLayer& layer) {
    layer.detections[first_detection(layer, kLongAppearance) + 1][field] = value;
  });
}

FaceDamage entity_field(std::string_view name, const char* field, json value) {
  return {name,
          [=](FaceTestLayer& layer) { layer.entities[kLongAppearance][field] = value; },
          kCodeFaceAppearanceRecord, svp::package::kEntitiesEntry};
}

FaceDamage track_field(std::string_view name, const char* field, json value) {
  return {name, [=](FaceTestLayer& layer) { layer.tracks[kLongAppearance][field] = value; },
          kCodeFaceAppearanceRecord, kTracksEntry};
}

void test_appearances() {
  const auto layer = completed_face_layer();
  const json& appearance = layer.appearances[kLongAppearance];
  const std::int64_t start_us = appearance.at("start_us");
  const std::int64_t end_us = appearance.at("end_us");
  require_reported(
      layer,
      {
          appearance_field("a number out of order", "id", policy::face_appearance_id(9)),
          appearance_field("a repeated appearance ID", "id", policy::face_appearance_id(1)),
          appearance_field("another appearance's entity", "entity_id", policy::face_entity_id(1)),
          appearance_field("another appearance's track", "track_id", policy::face_track_id(1)),
          appearance_field("an unknown shot", "shot_id", "shot_999999"),
          appearance_field("another shot", "shot_id", layer.shots[0].at("id")),
          appearance_field("a later start", "start_us", start_us + 1),
          appearance_field("an earlier end", "end_us", end_us - 1),
          appearance_field("a wrong first frame", "start_frame_id", layer.frames[0].at("id")),
          appearance_field("a wrong last frame", "end_frame_id", layer.frames[0].at("id")),
          appearance_field("a wrong detection count", "detection_count", 4),
          appearance_field("another processor", "processor_id", "proc_other_0001"),
          appearance_field("a text for a number", "start_us", "0"),
          appearance_field("a fraction for a whole number", "start_us", 1e300),
          appearance_field("an extra field", "name", "someone"),
          appearance_field("no snapshots", "snapshot_ids", json::array()),
          appearance_damage("snapshot IDs out of rank order",
                            [](FaceTestLayer& damaged) {
                              auto& ids = damaged.appearances[kLongAppearance]["snapshot_ids"];
                              std::swap(ids[0], ids[1]);
                            }),
          appearance_damage("an end after the shot's end",
                            [](FaceTestLayer& damaged) {
                              auto& record = damaged.appearances[kEndsWithShot];
                              record["end_us"] = record["end_us"].get<std::int64_t>() + 1;
                            }),
          appearance_damage("an appearance that is no object",
                            [](FaceTestLayer& damaged) {
                              damaged.appearances[kLongAppearance] = json::array({1, 2});
                            }),
          appearance_damage("an appearance twice",
                            [](FaceTestLayer& damaged) {
                              damaged.appearances.push_back(damaged.appearances.back());
                            }),
      });
}

// A record that does not fit its schema is one finding: the detections,
// snapshots, entity and track that name it are not reported for it.
void test_malformed_record_is_one_finding() {
  for (auto records : {&FaceTestLayer::appearances, &FaceTestLayer::detections,
                       &FaceTestLayer::snapshots}) {
    FaceTestLayer layer = completed_face_layer();
    (layer.*records).back()["note"] = "x";
    require(face_findings_of("malformed", layer).size() == 1,
            "a malformed record is reported alone");
  }
}

// Two appearances that start together are numbered by their first box.
void test_numbering_order() {
  require_reported(
      completed_face_layer(),
      {appearance_damage("two appearances numbered against their boxes",
                         [](FaceTestLayer& layer) {
                           const std::size_t left = first_detection(layer, kLongAppearance);
                           const std::size_t right = first_detection(layer, kAtFrameEdge);
                           for (const char* field : {"box_px", "box_norm"}) {
                             std::swap(layer.detections[left][field],
                                       layer.detections[right][field]);
                           }
                         })});
}

void test_detections() {
  const auto layer = completed_face_layer();
  const std::int64_t far_us = std::numeric_limits<std::int64_t>::max();
  require_reported(
      layer,
      {
          detection_field("a detection ID out of order", "id", policy::face_detection_id(3, 9)),
          detection_field("an unknown appearance", "appearance_id",
                          policy::face_appearance_id(99)),
          detection_field("an unknown frame", "frame_id", "frame_999999"),
          detection_field("a time that is not its frame's", "sample_time_us", 1),
          detection_field("the largest time", "sample_time_us", far_us),
          detection_field("a time beyond every type", "sample_time_us", 1e300),
          detection_field("a confidence below the policy", "confidence", 0.799999),
          detection_field("a text for a box", "box_px", "0,0,1,1"),
          detection_field("a box without a width", "box_px", {10, 10, 10, 20}),
          detection_field("a box beyond the raster", "box_px", {10, 10, 641, 20}),
          detection_field("a box beyond every raster", "box_px",
                          {0, 0, std::numeric_limits<std::uint64_t>::max(), 10}),
          detection_field("a normalized box without a height", "box_norm", {.1, .2, .3, .2}),
          detection_damage("a raster box one pixel off",
                           [](FaceTestLayer& damaged) {
                             // Not the first: its edge is a pixel's own edge,
                             // where rounding may go either way.
                             auto& box = damaged.detections[1]["box_px"];
                             box[0] = box[0].get<int>() - 1;
                           }),
          detection_damage("a detection of another appearance between two",
                           [](FaceTestLayer& damaged) {
                             std::swap(damaged.detections[first_detection(damaged, kLongAppearance)],
                                       damaged.detections[first_detection(damaged, kAtFrameEdge)]);
                           }),
          detection_damage("a frame without a raster",
                           [](FaceTestLayer& damaged) {
                             for (auto& frame : damaged.frames) frame.erase("analysis_width");
                           }),
          detection_damage("a face that jumps",
                           [](FaceTestLayer& damaged) {
                             set_box(damaged, first_detection(damaged, kLongAppearance) + 1,
                                     {.60, .30, .72, .61});
                           }),
          detection_damage("a face that doubles its height",
                           [](FaceTestLayer& damaged) {
                             set_box(damaged, first_detection(damaged, kLongAppearance) + 1,
                                     {.30, .10, .42, .72});
                           }),
          detection_damage("one face twice in a frame",
                           [](FaceTestLayer& damaged) {
                             const auto left = first_detection(damaged, kLongAppearance);
                             const auto right = first_detection(damaged, kAtFrameEdge);
                             for (const char* field : {"box_px", "box_norm"}) {
                               damaged.detections[right][field] = damaged.detections[left][field];
                             }
                           }),
      });
}

// A detection at a frame that face capture did not plan to look at, and an
// appearance that skips a planned sample.
void test_sampling() {
  require_reported(
      completed_face_layer(),
      {
          detection_damage("a detection between two samples",
                           [](FaceTestLayer& layer) {
                             json& detection = layer.detections[0];
                             detection["frame_id"] = std::string(kFrameId);
                             detection["sample_time_us"] = kFramePtsUs;
                           }),
          detection_damage("an appearance that bridges a sample",
                           [](FaceTestLayer& layer) {
                             const auto skipped = first_detection(layer, kLongAppearance) + 2;
                             layer.detections.erase(layer.detections.begin() +
                                                    static_cast<std::ptrdiff_t>(skipped));
                           }),
      });
}

// The policy's least face height is measured in source pixels, which the
// face frame and the raster may both differ from.
void test_minimum_height() {
  for (const VideoShape& shape : {VideoShape{}, VideoShape{.width = 7680, .height = 4320}}) {
    const auto layer = completed_face_layer(shape);
    const auto with_height = [&](double source_pixels) {
      FaceTestLayer changed = layer;
      const double height = source_pixels / layer.parameters.source_display.height;
      set_box(changed, first_detection(changed, kSingleDetection),
              {.10, .15, .10 + height, .15 + height});
      return changed;
    };
    const auto small = detection_damage("a face below the least height", [&](FaceTestLayer& damaged) {
      damaged = with_height(policy::kMinFaceHeightPx - 0.1);
    });
    require_reported(layer, {small});
    for (const auto& finding : face_findings_of("least-height", with_height(policy::kMinFaceHeightPx))) {
      require(!finding.path.starts_with("/" + std::string(policy::kFaceDetectionsEntry)),
              "a face of exactly the least height is kept: " + finding.message);
    }
  }
}

// More faces in one frame than the policy keeps. They do not overlap, so
// only the cap is broken.
void test_detection_cap() {
  require_reported(
      completed_face_layer(),
      {detection_damage("more detections in a frame than the cap", [](FaceTestLayer& layer) {
        const json appearance = layer.appearances[kSingleDetection];
        const json detection = layer.detections[first_detection(layer, kSingleDetection)];
        for (std::size_t added = 0; added < policy::kMaxDetectionsPerFrame; ++added) {
          const std::size_t number = layer.appearances.size() + 1;
          json copy = appearance;
          copy["id"] = policy::face_appearance_id(number);
          copy["entity_id"] = policy::face_entity_id(number);
          copy["track_id"] = policy::face_track_id(number);
          layer.appearances.push_back(copy);
          json face = detection;
          face["id"] = policy::face_detection_id(number, 1);
          face["appearance_id"] = copy["id"];
          layer.detections.push_back(face);
        }
      })});
}

void test_entities_and_tracks() {
  const auto layer = completed_face_layer();
  const auto erase = [](std::vector<json> FaceTestLayer::*records) {
    return [records](FaceTestLayer& damaged) {
      (damaged.*records).erase((damaged.*records).begin() + kLongAppearance);
    };
  };
  const auto orphan = [](std::vector<json> FaceTestLayer::*records, std::string id) {
    return [records, id](FaceTestLayer& damaged) {
      json record = (damaged.*records).back();
      record["id"] = id;
      (damaged.*records).push_back(record);
    };
  };
  require_reported(
      layer,
      {
          entity_field("an entity of another type", "entity_type", "person"),
          entity_field("an entity with two tracks", "track_ids",
                       {policy::face_track_id(3), policy::face_track_id(4)}),
          entity_field("an entity with another track", "track_ids", {policy::face_track_id(4)}),
          entity_field("an entity whose tracks are no list", "track_ids", 3),
          entity_field("an entity seen earlier", "first_seen_us", 0),
          entity_field("an entity seen later", "last_seen_us", "late"),
          entity_field("an entity of another processor", "processor_id", "proc_other_0001"),
          track_field("a track of another entity", "entity_id", policy::face_entity_id(1)),
          track_field("a track with other evidence", "evidence_kind", "spatial_region"),
          track_field("a track with regions", "region_count", 1),
          track_field("a track with another count", "face_detection_count", 1),
          track_field("a track that ends later", "end_us", 24'999'999),
          track_field("a track from another frame", "start_frame_id", "frame_000006"),
          track_field("a track of another processor", "processor_id", nullptr),
          {"a missing entity", erase(&FaceTestLayer::entities), kCodeFaceAppearanceRecord,
           policy::kFaceAppearancesEntry},
          {"a missing track", erase(&FaceTestLayer::tracks), kCodeFaceAppearanceRecord,
           policy::kFaceAppearancesEntry},
          {"an entity without an appearance",
           orphan(&FaceTestLayer::entities, policy::face_entity_id(99)),
           kCodeFaceAppearanceRecord, svp::package::kEntitiesEntry},
          {"a track without an appearance",
           orphan(&FaceTestLayer::tracks, policy::face_track_id(99)), kCodeFaceAppearanceRecord,
           kTracksEntry},
          {"an entity twice", orphan(&FaceTestLayer::entities, policy::face_entity_id(1)),
           kCodeFaceAppearanceRecord, svp::package::kEntitiesEntry},
          {"a track twice", orphan(&FaceTestLayer::tracks, policy::face_track_id(1)),
           kCodeFaceAppearanceRecord, kTracksEntry},
      });
}

// No other layer may describe a face entity or its track, except the link from
// the entity's own primary crop embedding (RC2 §13.5.1 rule 9).
void test_other_layers() {
  const auto layer = completed_face_layer();
  const json region{{"id", "region_000001"}, {"entity_id", policy::face_entity_id(1)}};
  const json mask{{"id", "mask_000001"}, {"track_id", policy::face_track_id(1)}};
  const json relationship{{"id", "rel_000001"},
                          {"source_id", "entity_000001"},
                          {"target_id", policy::face_entity_id(1)}};
  for (const auto& [entry, record] :
       {std::pair<std::string_view, json>{svp::package::kSpatialRegionsEntry, region},
        {svp::package::kMaskIndexRecordPath, mask},
        {"relationships/relationships.jsonl", relationship}}) {
    const auto findings = face_findings_of(
        "other-layer", layer,
        [&](const fs::path& staging) { write_jsonl(staging / entry, {record}); });
    require(has_finding(findings, kCodeFaceAppearanceRecord, "/" + std::string(entry) + ":1"),
            "a record of " + std::string(entry) + " that names a face is reported");
  }

  const auto link_is_reported = [&](const std::string& type, const std::string& source) {
    const json link{{"id", "rel_000001"},
                    {"type", type},
                    {"source_id", source},
                    {"target_id", policy::face_entity_id(1)}};
    return has_finding(face_findings_of("embedding-link", layer,
                                        [&](const fs::path& staging) {
                                          write_jsonl(staging / "relationships/relationships.jsonl",
                                                      {link});
                                        }),
                       kCodeFaceAppearanceRecord, "/relationships/relationships.jsonl:1");
  };
  const auto crop_embedding = [](std::size_t number) {
    return svp::package::embedding_record_id(svp::package::EmbeddingInputKind::entity_primary_crop,
                                             policy::face_entity_id(number));
  };
  const std::string source_type{svp::package::kEmbeddingSourceRelationshipType};
  require(!link_is_reported(source_type, crop_embedding(1)),
          "the link from the entity's crop embedding is allowed");
  require(link_is_reported(source_type, crop_embedding(2)),
          "a link from another entity's embedding is reported");
  require(link_is_reported("appears_in_shot", crop_embedding(1)),
          "a link of another type is reported");
}

// Lines that are no JSON, and every field of every record as every wrong
// type: findings, and never a failure to finish.
void test_hostile_records() {
  const auto layer = completed_face_layer();
  for (const std::string_view entry :
       {policy::kFaceAppearancesEntry, policy::kFaceDetectionsEntry, policy::kFaceSnapshotsEntry,
        policy::kFaceCaptureRecordEntry}) {
    const auto findings = face_findings_of("not-json", layer, [&](const fs::path& staging) {
      std::ofstream(staging / entry, std::ios::trunc) << "{\n";
    });
    require(!findings.empty(), std::string(entry) + " without records is reported");
  }

  const std::vector<json> values{nullptr,
                                 "",
                                 "x",
                                 -1,
                                 std::numeric_limits<std::uint64_t>::max(),
                                 std::numeric_limits<std::int64_t>::min(),
                                 1e308,
                                 json::array(),
                                 json::array({nullptr, nullptr, nullptr, nullptr}),
                                 json::object(),
                                 true};
  for (auto records : {&FaceTestLayer::appearances, &FaceTestLayer::detections,
                       &FaceTestLayer::snapshots, &FaceTestLayer::entities,
                       &FaceTestLayer::tracks, &FaceTestLayer::shots, &FaceTestLayer::frames,
                       &FaceTestLayer::processors, &FaceTestLayer::model_hashes}) {
    // One package for each value, with every field of every record set to it.
    for (const json& value : values) {
      FaceTestLayer damaged = layer;
      const json fields = (layer.*records).front();
      for (const auto& [field, unused] : fields.items()) {
        if (field == "id") continue;
        for (json& record : damaged.*records) record[field] = value;
      }
      require(!face_findings_of("hostile", damaged).empty(), "hostile values are reported");
    }
  }
}

}  // namespace

int main() {
  try {
    test_appearances();
    test_malformed_record_is_one_finding();
    test_numbering_order();
    test_detections();
    test_sampling();
    test_minimum_height();
    test_detection_cap();
    test_entities_and_tracks();
    test_other_layers();
    test_hostile_records();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
  std::cout << "face record validation tests passed\n";
  return 0;
}
