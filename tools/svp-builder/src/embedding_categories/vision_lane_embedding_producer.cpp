// Owned by Wave 2 area B (scenes and shot coverage).
#include "embedding_categories/vision_lane_embedding_producer.hpp"

#include "embedding_required_sources.hpp"

#include <array>
#include <optional>
#include <stdexcept>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr const char* kTextObservationsPath = "text/text_observations.jsonl";
constexpr const char* kShotsPath = "timeline/shots.jsonl";

constexpr std::array kCategories{EmbeddingCoverageCategory::visible_text,
                                 EmbeddingCoverageCategory::shot_keyframe};

std::optional<std::string> observation_with_text(const nlohmann::json& observation) {
  std::string text = embedding_source_string_field(observation, "normalized_text");
  if (text.empty()) {
    text = embedding_source_string_field(observation, "raw_text");
  }
  if (text.empty()) {
    return std::nullopt;
  }
  return embedding_source_string_field(observation, "text_observation_id");
}

std::optional<std::string> shot(const nlohmann::json& record) {
  return embedding_source_string_field(record, "id");
}

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& staging_dir) {
  if (category == EmbeddingCoverageCategory::visible_text) {
    return collect_embedding_source_ids(staging_dir, kTextObservationsPath, observation_with_text);
  }
  if (category == EmbeddingCoverageCategory::shot_keyframe) {
    return collect_embedding_source_ids(staging_dir, kShotsPath, shot);
  }
  throw std::logic_error("the vision lane unit does not cover this embedding category");
}

svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& inputs) {
  return inputs.vision_lane;
}

void apply_references(const std::filesystem::path& /*staging_dir*/,
                      std::span<const svp::vision::ProducedEmbedding> /*committed*/) {}

}  // namespace

EmbeddingCategoryProducer vision_lane_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = apply_references,
          .owner_entries = {}};
}

}  // namespace svp::builder
