// Owned by Wave 2 area E (#223 speaker voice).
#include "speaker_embedding_validation.hpp"

namespace svp::validation {
namespace {

constexpr std::string_view kVoiceObservationsEntry = "transcript/speaker_voice_observations.jsonl";

}  // namespace

EmbeddingCategoryValidation speaker_embedding_validation() {
  return {.category = svp::package::EmbeddingCoverageCategory::speaker_voice,
          .enumerator = nullptr,
          .check_row = nullptr,
          .check_category = nullptr,
          .own_records_entry = kVoiceObservationsEntry};
}

}  // namespace svp::validation
