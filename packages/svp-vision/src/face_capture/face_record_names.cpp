#include "svp/vision/face_capture/face_record_names.hpp"

#include <iomanip>
#include <sstream>

namespace svp::vision::face_capture {
namespace {

// At least this many digits.
constexpr int kNumberDigits = 6;

std::string numbered(std::string_view prefix, std::size_t number) {
  std::ostringstream id;
  id << prefix << std::setw(kNumberDigits) << std::setfill('0') << number;
  return id.str();
}

}  // namespace

std::string face_appearance_id(std::size_t number) { return numbered("faceapp_", number); }

std::string face_entity_id(std::size_t number) { return numbered("entity_face_", number); }

std::string face_track_id(std::size_t number) { return numbered("track_face_", number); }

std::string face_detection_id(std::size_t number, std::size_t position) {
  return numbered(numbered("facedet_", number) + "_", position);
}

std::string face_snapshot_id(std::size_t number, std::size_t rank) {
  return numbered("facesnap_", number) + "_" + std::to_string(rank);
}

std::string face_snapshot_entry(std::size_t number, std::size_t rank) {
  return std::string(kFaceSnapshotFolder) + face_snapshot_id(number, rank) + ".jpg";
}

}  // namespace svp::vision::face_capture
