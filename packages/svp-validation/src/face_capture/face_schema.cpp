#include "face_capture/face_schema.hpp"

#include "json_schema_subset.hpp"

#include <fstream>
#include <stdexcept>

namespace svp::validation::face_capture {
namespace {

nlohmann::json load_schema(const std::filesystem::path& schema_root, std::string_view name) {
  std::ifstream input(schema_root / name);
  nlohmann::json schema = nlohmann::json::parse(input, nullptr, false);
  if (!input || schema.is_discarded() || !schema.is_object()) {
    throw std::runtime_error("cannot read " + std::string{name});
  }
  return schema;
}

}  // namespace

FaceSchemas load_face_schemas(const std::filesystem::path& schema_root) {
  return {.appearance = load_schema(schema_root, kAppearanceSchema),
          .detection = load_schema(schema_root, kDetectionSchema),
          .snapshot = load_schema(schema_root, kSnapshotSchema),
          .capture = load_schema(schema_root, kCaptureSchema)};
}

std::optional<std::string> schema_defect(const nlohmann::json& value,
                                         const nlohmann::json& schema) {
  const auto issues = validate_json_schema_subset(value, schema);
  if (issues.empty()) return std::nullopt;
  return issues.front().path + ": " + issues.front().message;
}

}  // namespace svp::validation::face_capture
