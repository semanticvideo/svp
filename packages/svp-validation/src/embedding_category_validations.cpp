#include "embedding_category_validations.hpp"

#include "entity_crop_embedding_validation.hpp"
#include "scene_embedding_validation.hpp"
#include "shot_keyframe_embedding_validation.hpp"
#include "speaker_embedding_validation.hpp"
#include "transcript_chunk_embedding_validation.hpp"
#include "visible_text_embedding_validation.hpp"

#include <array>
#include <stdexcept>

namespace svp::validation {
namespace {

const std::array kValidations{
    transcript_chunk_embedding_validation(),
    visible_text_embedding_validation(),
    shot_keyframe_embedding_validation(),
    scene_text_embedding_validation(),
    scene_visual_embedding_validation(),
    entity_crop_embedding_validation(),
    speaker_embedding_validation(),
};

}  // namespace

std::span<const EmbeddingCategoryValidation> embedding_category_validations() {
  return kValidations;
}

const EmbeddingCategoryValidation& embedding_category_validation(
    svp::package::EmbeddingCoverageCategory category) {
  for (const auto& validation : kValidations) {
    if (validation.category == category) {
      return validation;
    }
  }
  throw std::logic_error("embedding coverage category has no validation unit");
}

}  // namespace svp::validation
