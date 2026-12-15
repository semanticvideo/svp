#include "face_capture/face_ids.hpp"

#include "json_record_fields.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <string>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

constexpr std::string_view kDigits = "0123456789";

// What an ID of this form starts with: any of them without its number.
std::string prefix_of(std::string id) {
  id.erase(id.find_last_not_of(kDigits) + 1);
  return id;
}

bool has_form(std::string_view id, const std::string& prefix) {
  return id.size() > prefix.size() && id.starts_with(prefix) &&
         id.find_first_not_of(kDigits, prefix.size()) == std::string_view::npos;
}

}  // namespace

bool is_face_entity_id(std::string_view id) {
  static const std::string kPrefix = prefix_of(policy::face_entity_id(1));
  return has_form(id, kPrefix);
}

bool is_face_track_id(std::string_view id) {
  static const std::string kPrefix = prefix_of(policy::face_track_id(1));
  return has_form(id, kPrefix);
}

bool is_face_track(const nlohmann::json& track) {
  return is_face_track_id(json_string_field(track, "id").value_or("")) ||
         json_string_field(track, "evidence_kind") == policy::kFaceTrackEvidenceKind;
}

}  // namespace svp::validation::face_capture
