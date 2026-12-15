#include "face_capture/capture_record.hpp"

#include "record_file_reader.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <algorithm>
#include <array>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

// All a disabled record holds (RC2 §18.4).
constexpr std::array<std::string_view, 2> kDisabledFields{"schema_version", "state"};

CaptureState state_of(const std::string& name) {
  if (name == policy::kFaceCaptureDisabled) return CaptureState::disabled;
  if (name == policy::kFaceCaptureCompleted) return CaptureState::completed;
  if (name == policy::kFaceCapturePartial) return CaptureState::partial;
  return CaptureState::unreadable;
}

// The first field of the schema the record does not have. JSON Schema cannot
// tie them to the state, so a record of a capture that ran is checked here.
std::optional<std::string> missing_field(const nlohmann::json& record,
                                         const nlohmann::json& schema) {
  for (const auto& [field, unused] : schema.at("properties").items()) {
    if (!record.contains(field)) return field;
  }
  return std::nullopt;
}

CaptureCounts counts_of(const nlohmann::json& record) {
  const auto integer = [&](const char* field) { return record.at(field).get<std::int64_t>(); };
  CaptureCounts counts{.processor_id = record.at("processor_id").get<std::string>(),
                       .sample_interval_us = integer("sample_interval_us"),
                       .samples_planned = integer("samples_planned"),
                       .samples_examined = integer("samples_examined"),
                       .shots_without_sample = integer("shots_without_sample"),
                       .detection_count = integer("detection_count"),
                       .appearance_count = integer("appearance_count"),
                       .snapshot_count = integer("snapshot_count")};
  for (const auto& span : record.at("uncovered_spans")) {
    counts.uncovered_spans.push_back({.start_us = span.at("start_us").get<std::int64_t>(),
                                      .end_us = span.at("end_us").get<std::int64_t>()});
  }
  return counts;
}

}  // namespace

CaptureRecord read_capture_record(const FaceCheck& check, const FaceSchemas& schemas) {
  CaptureRecord capture;
  const auto invalid = [&](std::string cause, std::string subject = {}) {
    check.whole_entry(kCodeFaceCaptureState, policy::kFaceCaptureRecordEntry, std::move(cause),
                      std::move(subject));
  };

  const auto read = read_json_from_package(check.layers.package_path(),
                                           std::string{policy::kFaceCaptureRecordEntry});
  if (!read.has_value()) {
    invalid("the face capture record is not readable JSON", read.error_message);
    return capture;
  }
  const auto defect = schema_defect(read.value, schemas.capture);
  if (defect.has_value()) {
    invalid("the face capture record violates " + std::string{kCaptureSchema}, *defect);
  }
  // A defect elsewhere in the record does not hide a state that reads: the
  // rest of the layer is still checked against it.
  capture.state_name = json_string_field(read.value, "state").value_or("");
  capture.state = state_of(capture.state_name);
  if (defect.has_value() || capture.state == CaptureState::unreadable) return capture;

  if (capture.state == CaptureState::disabled) {
    if (read.value.size() != kDisabledFields.size()) {
      invalid("the record of a disabled face capture holds more than its state");
    }
    return capture;
  }
  if (const auto field = missing_field(read.value, schemas.capture)) {
    invalid("the record of a face capture that ran is missing a field", *field);
    return capture;
  }
  capture.counts = counts_of(read.value);
  return capture;
}

}  // namespace svp::validation::face_capture
