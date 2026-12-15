#pragma once

// provenance/face_capture.json as read (RC2 §18.4): whether face capture
// ran, and what it counted.

#include "face_capture/face_check.hpp"
#include "face_capture/face_schema.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace svp::validation::face_capture {

struct RecordedSpan {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

struct CaptureCounts {
  std::string processor_id;
  std::int64_t sample_interval_us = 0;
  std::int64_t samples_planned = 0;
  std::int64_t samples_examined = 0;
  std::int64_t shots_without_sample = 0;
  std::vector<RecordedSpan> uncovered_spans;
  std::int64_t detection_count = 0;
  std::int64_t appearance_count = 0;
  std::int64_t snapshot_count = 0;
};

enum class CaptureState {
  disabled,
  completed,
  partial,
  // There is a record and it does not say. Reported when it is read.
  unreadable,
};

struct CaptureRecord {
  CaptureState state = CaptureState::unreadable;
  // The state as the record writes it.
  std::string state_name;
  // Present when face capture ran and the whole record is valid.
  std::optional<CaptureCounts> counts;
};

// Reads the package's record and reports it when it is invalid.
[[nodiscard]] CaptureRecord read_capture_record(const FaceCheck& check,
                                                const FaceSchemas& schemas);

}  // namespace svp::validation::face_capture
