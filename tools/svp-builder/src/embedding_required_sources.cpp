#include "embedding_required_sources.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <functional>
#include <optional>

namespace svp::builder {

using svp::package::EmbeddingCoverageCategory;
namespace {

constexpr const char* kTextObservationsPath = "text/text_observations.jsonl";
constexpr const char* kShotsPath = "timeline/shots.jsonl";

std::string string_field(const nlohmann::json& record, const char* key) {
  const auto found = record.find(key);
  return found != record.end() && found->is_string() ? found->get<std::string>()
                                                     : std::string();
}

// The ID of each record `select` keeps, in file order. `select` returns
// nullopt for a record that needs no vector.
std::vector<std::string> collect(
    const std::filesystem::path& staging_dir, const char* relative_path,
    const std::function<std::optional<std::string>(const nlohmann::json&)>& select) {
  std::vector<std::string> ids;
  std::ifstream input(staging_dir / relative_path);
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    if (line.empty()) {
      continue;
    }
    const nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    const std::optional<std::string> id =
        record.is_object() ? select(record) : std::optional<std::string>(std::string());
    if (id.has_value() && id->empty()) {
      throw EmbeddingSourceRecordError(std::string(relative_path) + " line " +
                                       std::to_string(line_number) +
                                       " is not a record with an ID");
    }
    if (id.has_value()) {
      ids.push_back(*id);
    }
  }
  return ids;
}

std::optional<std::string> observation_with_text(const nlohmann::json& observation) {
  std::string text = string_field(observation, "normalized_text");
  if (text.empty()) {
    text = string_field(observation, "raw_text");
  }
  if (text.empty()) {
    return std::nullopt;
  }
  return string_field(observation, "text_observation_id");
}

std::optional<std::string> shot(const nlohmann::json& record) {
  return string_field(record, "id");
}

}  // namespace

std::vector<std::string> required_embedding_sources(EmbeddingCoverageCategory category,
                                                    const std::filesystem::path& staging_dir) {
  switch (category) {
    case EmbeddingCoverageCategory::visible_text:
      return collect(staging_dir, kTextObservationsPath, observation_with_text);
    case EmbeddingCoverageCategory::shot_keyframe:
      return collect(staging_dir, kShotsPath, shot);
    case EmbeddingCoverageCategory::transcript_chunk:
    case EmbeddingCoverageCategory::scene_text:
    case EmbeddingCoverageCategory::scene_visual:
    case EmbeddingCoverageCategory::entity_primary_crop:
    case EmbeddingCoverageCategory::speaker_voice:
      break;
  }
  throw std::logic_error("no required-source enumerator for embedding category " +
                         std::string(svp::package::embedding_coverage_category_info(category).key));
}

}  // namespace svp::builder
