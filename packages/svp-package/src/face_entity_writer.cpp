#include "svp/package/face_entity_writer.hpp"

#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <array>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {
namespace {

namespace faces = svp::vision::face_capture;

constexpr std::string_view kEntityTracksEntry = "entities/entity_tracks.jsonl";
// How the detections of one appearance were joined (RC2 §13.5.2 Linking).
constexpr const char* kFaceTrackingMethod = "face_sample_linking";
// An appearance ends at the first sample without its face, so the face was
// detected in every sample of it.
constexpr double kFaceVisibility = 1.0;

std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                         std::string_view entry) {
  std::ifstream input(staging_dir / entry);
  if (!input) throw faces::FaceCaptureError("cannot read " + std::string(entry));
  std::vector<nlohmann::json> records;
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty()) records.push_back(nlohmann::json::parse(line));
  }
  if (input.bad()) throw faces::FaceCaptureError("cannot read " + std::string(entry));
  return records;
}

void append_records(const std::filesystem::path& staging_dir, std::string_view entry,
                    const std::vector<nlohmann::json>& records) {
  std::ofstream output(staging_dir / entry, std::ios::binary | std::ios::app);
  for (const nlohmann::json& record : records) output << record.dump() << '\n';
  output.close();
  if (!output) throw faces::FaceCaptureError("cannot write " + std::string(entry));
}

// Sums over one appearance's detections.
struct DetectionTotals {
  double screen_area = 0.0;
  double confidence = 0.0;
};

std::map<std::string, DetectionTotals> totals_by_appearance(
    const std::vector<nlohmann::json>& detections) {
  std::map<std::string, DetectionTotals> totals;
  for (const nlohmann::json& detection : detections) {
    const auto box = detection.at("box_norm").get<std::array<double, 4>>();
    DetectionTotals& total = totals[detection.at("appearance_id").get<std::string>()];
    total.screen_area += (box[2] - box[0]) * (box[3] - box[1]);
    total.confidence += detection.at("confidence").get<double>();
  }
  return totals;
}

}  // namespace

std::size_t append_face_entities(const std::filesystem::path& staging_dir) {
  if (!std::filesystem::exists(staging_dir / faces::kFaceAppearancesEntry)) return 0;
  const auto appearances = read_records(staging_dir, faces::kFaceAppearancesEntry);
  const auto totals =
      totals_by_appearance(read_records(staging_dir, faces::kFaceDetectionsEntry));
  std::vector<nlohmann::json> entities;
  std::vector<nlohmann::json> tracks;
  for (const nlohmann::json& appearance : appearances) {
    const DetectionTotals& total = totals.at(appearance.at("id").get<std::string>());
    const double count = appearance.at("detection_count").get<double>();
    entities.push_back({{"id", appearance.at("entity_id")},
                        {"entity_type", faces::kFaceEntityType},
                        {"first_seen_us", appearance.at("start_us")},
                        {"last_seen_us", appearance.at("end_us")},
                        {"track_ids", nlohmann::json::array({appearance.at("track_id")})},
                        {"average_visibility", kFaceVisibility},
                        {"average_screen_area", total.screen_area / count},
                        {"evidence_sources",
                         nlohmann::json::array({faces::kFaceTrackEvidenceKind})},
                        {"processor_id", faces::kFaceCaptureProcessorId}});
    tracks.push_back({{"id", appearance.at("track_id")},
                      {"entity_id", appearance.at("entity_id")},
                      {"start_us", appearance.at("start_us")},
                      {"end_us", appearance.at("end_us")},
                      {"start_frame_id", appearance.at("start_frame_id")},
                      {"end_frame_id", appearance.at("end_frame_id")},
                      {"evidence_kind", faces::kFaceTrackEvidenceKind},
                      {"face_detection_count", appearance.at("detection_count")},
                      {"region_count", 0},
                      {"lost_frame_count", 0},
                      {"reacquired", false},
                      {"confidence", faces::recorded_confidence(total.confidence / count)},
                      {"tracking_method", kFaceTrackingMethod},
                      {"processor_id", faces::kFaceCaptureProcessorId}});
  }
  append_records(staging_dir, kEntitiesEntry, entities);
  append_records(staging_dir, kEntityTracksEntry, tracks);
  return appearances.size();
}

}  // namespace svp::package
