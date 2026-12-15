#pragma once

// Expected embedding sources per coverage category (RC2 §16.2.3, §23.6 rule
// 4), derived from package records and the shared deterministic policies,
// never from the embedding index or the SQLite manifest.

#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <optional>
#include <string>
#include <vector>

namespace svp::validation {

struct ExpectedEmbeddingSource {
  svp::package::EmbeddingInputKind kind;
  std::string input_ref;
};

struct ExpectedEmbeddingSources {
  // In stable source order.
  std::vector<ExpectedEmbeddingSource> sources;
  // Set when the category's sources cannot be established, for example a
  // blocked transcript or an unreadable source layer. A processing failure
  // never establishes absence (RC2 §16.2.3 rules 2 and 3), so the category is
  // then missing for this cause.
  std::optional<std::string> unestablished_cause;
};

struct EmbeddingCoverageContext {
  ValidationReport& report;
  const ValidationCodeRegistry& registry;
  EmbeddingSourceLayers& layers;
  const EmbeddingSchemas& schemas;
};

using EmbeddingCoverageEnumerator = ExpectedEmbeddingSources (*)(EmbeddingCoverageContext&);

// The category's enumerator, or nullptr for a category whose enumerator
// lands with its producer (entity_primary_crop, speaker_voice). An enumerator
// may report findings about the category's own records, such as chunk
// records that disagree with the chunk policy.
[[nodiscard]] EmbeddingCoverageEnumerator embedding_coverage_enumerator(
    svp::package::EmbeddingCoverageCategory category);

}  // namespace svp::validation
