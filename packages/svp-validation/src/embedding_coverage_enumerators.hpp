#pragma once

// Expected embedding sources per coverage category (RC2 §16.2.3, §23.6 rule
// 4), derived from package records and the shared deterministic policies,
// never from the embedding index or the SQLite manifest.

#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <optional>
#include <string>
#include <string_view>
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

// The category's enumerator from its validation unit
// (embedding_category_validations.hpp), or nullptr for a category whose
// enumerator lands with its producer (entity_primary_crop, speaker_voice). An
// enumerator may report findings about the category's own records, such as
// chunk records that disagree with the chunk policy.
[[nodiscard]] EmbeddingCoverageEnumerator embedding_coverage_enumerator(
    svp::package::EmbeddingCoverageCategory category);

// Source reading the category enumerators share.

// Sources that cannot be established, for `cause`.
[[nodiscard]] ExpectedEmbeddingSources unestablished_embedding_sources(std::string cause);

// The layer's records, or nullptr with `cause` set when the layer is absent
// or unreadable.
[[nodiscard]] const SourceLayer* required_source_layer(EmbeddingCoverageContext& context,
                                                       std::string_view entry,
                                                       std::string_view id_field,
                                                       std::optional<std::string>& cause);

// One expected source of `kind` per record of `entry`, by its `id`.
[[nodiscard]] ExpectedEmbeddingSources every_source_record(EmbeddingCoverageContext& context,
                                                           std::string_view entry,
                                                           svp::package::EmbeddingInputKind kind);

// The finalized word stream of a completed transcript, or nullopt with
// `cause` set: a transcript whose asr_status is not `ran` is a processing
// failure, never an empty category (RC2 §16.2.3 rule 3).
[[nodiscard]] std::optional<std::vector<svp::package::TranscriptChunkWord>>
completed_transcript_words(EmbeddingCoverageContext& context, std::optional<std::string>& cause);

}  // namespace svp::validation
