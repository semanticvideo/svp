// Owned by Wave 2 area B (scenes and shot coverage).
#include "embedding_categories/scene_embedding_producer.hpp"

#include "svp/package/scene_embedding_references.hpp"

#include <array>
#include <stdexcept>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr std::array kCategories{EmbeddingCoverageCategory::scene_text,
                                 EmbeddingCoverageCategory::scene_visual};

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& /*staging_dir*/) {
  throw std::logic_error("no required-source enumerator for embedding category " +
                         std::string(svp::package::embedding_coverage_category_info(category).key));
}

svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& /*inputs*/) {
  return {};
}

}  // namespace

EmbeddingCategoryProducer scene_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_scene_embedding_references,
          .owner_entries = {}};
}

}  // namespace svp::builder
