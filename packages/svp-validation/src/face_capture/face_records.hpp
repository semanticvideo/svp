#pragma once

// The records of entities/face_*.jsonl (RC2 §13.5.1) as typed values, with
// each detection and snapshot under its appearance. Only records that fit
// their schema are typed; the others are reported here and left out.

#include "face_capture/face_check.hpp"
#include "face_capture/face_schema.hpp"
#include "face_capture/recorded_box.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace svp::validation::face_capture {

struct DetectionRecord {
  std::size_t line = 0;
  std::string id;
  std::string frame_id;
  std::int64_t sample_time_us = 0;
  PixelBox box_px{};
  NormalizedBox box_norm{};
  double confidence = 0.0;
};

struct SnapshotRecord {
  std::size_t line = 0;
  std::string id;
  std::string detection_id;
  std::int64_t rank = 0;
  std::string path;
  std::int64_t width = 0;
  std::int64_t height = 0;
  std::int64_t bytes = 0;
  std::string blake3;
  NormalizedBox crop_box_norm{};
};

struct AppearanceRecord {
  std::size_t line = 0;
  // The record's place in the file, counted from 1: the number its IDs must
  // have (RC2 §13.5.1 rules 1 and 2).
  std::size_t number = 0;
  std::string id;
  std::string shot_id;
  std::string entity_id;
  std::string track_id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  std::string start_frame_id;
  std::string end_frame_id;
  std::int64_t detection_count = 0;
  std::vector<std::string> snapshot_ids;
  std::string processor_id;

  // In file order.
  std::vector<DetectionRecord> detections;
  std::vector<SnapshotRecord> snapshots;
  // Records that name this appearance and do not fit their schema. What
  // needs every detection is not checked while one is missing.
  std::size_t unreadable_detections = 0;
  std::size_t unreadable_snapshots = 0;
};

struct FaceRecords {
  // In file order.
  std::vector<AppearanceRecord> appearances;
  // Records of each file, readable or not, as the capture record counts them.
  std::size_t appearance_count = 0;
  std::size_t detection_count = 0;
  std::size_t snapshot_count = 0;
};

// Reads the three files and reports records that do not fit their schema,
// name no appearance, or are out of ID order.
[[nodiscard]] FaceRecords read_face_records(const FaceCheck& check, const FaceSchemas& schemas);

}  // namespace svp::validation::face_capture
