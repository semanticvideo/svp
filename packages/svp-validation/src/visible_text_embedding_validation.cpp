// Owned by no Wave 2 area (frozen).
#include "visible_text_embedding_validation.hpp"

#include <set>
#include <string>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kTextObservationsEntry = "text/text_observations.jsonl";

// One text embedding per visible-text observation with text: its
// normalized_text, or raw_text when normalized_text is empty, is nonempty
// (RC2 §16.2.3). Its row keeps the region reference.
ExpectedEmbeddingSources visible_text_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto* observations =
      required_source_layer(context, kTextObservationsEntry, "text_observation_id", cause);
  if (observations == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  ExpectedEmbeddingSources expected;
  std::set<std::string> regions;
  for (const auto& record : observations->records) {
    const auto normalized = json_string_field(record.value, "normalized_text").value_or("");
    const auto text =
        normalized.empty() ? json_string_field(record.value, "raw_text").value_or("") : normalized;
    const auto region = json_string_field(record.value, "text_region_id");
    if (!text.empty() && region.has_value() && regions.insert(*region).second) {
      expected.sources.push_back({EmbeddingInputKind::text_observation, *region});
    }
  }
  return expected;
}

void check_row(const EmbeddingRowCheck& check) {
  if (!same_embedding_interval(check.row, check.source)) {
    check.reference.unresolved("text_observation row interval differs from its text region");
  }
}

}  // namespace

EmbeddingCategoryValidation visible_text_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::visible_text,
          .enumerator = visible_text_sources,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

}  // namespace svp::validation
