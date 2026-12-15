#pragma once

// Schema checks of the face layer's records (RC2 §23.7 rules 1 and 2).

#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace svp::validation::face_capture {

inline constexpr std::string_view kAppearanceSchema = "face-appearance.schema.json";
inline constexpr std::string_view kDetectionSchema = "face-detection.schema.json";
inline constexpr std::string_view kSnapshotSchema = "face-snapshot.schema.json";
inline constexpr std::string_view kCaptureSchema = "face-capture.schema.json";

struct FaceSchemas {
  nlohmann::json appearance;
  nlohmann::json detection;
  nlohmann::json snapshot;
  nlohmann::json capture;
};

// Throws std::runtime_error when one cannot be read.
[[nodiscard]] FaceSchemas load_face_schemas(const std::filesystem::path& schema_root);

// Where and how `value` first violates `schema`; nullopt when it fits. One
// place is enough to find the record, and it bounds the report.
[[nodiscard]] std::optional<std::string> schema_defect(const nlohmann::json& value,
                                                       const nlohmann::json& schema);

}  // namespace svp::validation::face_capture
