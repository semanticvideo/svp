#include "embedding_categories/embedding_category_producers.hpp"

#include "embedding_categories/entity_primary_crop_embedding_producer.hpp"
#include "embedding_categories/scene_embedding_producer.hpp"
#include "embedding_categories/speaker_voice_embedding_producer.hpp"
#include "embedding_categories/transcript_chunk_embedding_producer.hpp"
#include "embedding_categories/vision_lane_embedding_producer.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>

namespace svp::builder {
namespace {

const std::array kProducers{
    transcript_chunk_embedding_producer(),
    vision_lane_embedding_producer(),
    scene_embedding_producer(),
    entity_primary_crop_embedding_producer(),
    speaker_voice_embedding_producer(),
};

}  // namespace

std::span<const EmbeddingCategoryProducer> embedding_category_producers() {
  return kProducers;
}

const EmbeddingCategoryProducer& embedding_category_producer_of(
    svp::package::EmbeddingCoverageCategory category) {
  for (const EmbeddingCategoryProducer& producer : kProducers) {
    if (std::find(producer.categories.begin(), producer.categories.end(), category) !=
        producer.categories.end()) {
      return producer;
    }
  }
  throw std::logic_error("embedding coverage category " +
                         std::string(svp::package::embedding_coverage_category_info(category).key) +
                         " has no producer");
}

}  // namespace svp::builder
