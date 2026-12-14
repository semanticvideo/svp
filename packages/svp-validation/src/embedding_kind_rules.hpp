#pragma once

// What each embedding input kind must resolve to (RC2 §16.2.2): the modality
// and model contract of its set, the layer its input_ref names, and the
// owning reference field on that source record, if the kind has one. The
// kind's coverage category comes from the shared category table
// (svp/package/embedding_coverage_category.hpp).

#include "svp/package/embedding_input_kind.hpp"

#include <span>
#include <string_view>

namespace svp::validation {

struct EmbeddingKindRule {
  svp::package::EmbeddingInputKind kind;
  // The modality of the set every row of the kind uses (RC2 §16.1 rule 1).
  std::string_view modality;
  // The package entry whose records an input_ref of the kind names, and the
  // field holding their IDs. A text_observation row keeps the existing OCR
  // reference: its input_ref names the observation's text region, not the
  // observation (RC2 §16.2.2).
  std::string_view source_entry;
  std::string_view source_id_field;
  // The field on the source record that references the kind's row; empty
  // when the kind has no owning reference (text_observation, shot_keyframe).
  std::string_view owner_ref_field;
  // The preprocessing_id of the model contract the kind's set must use
  // (RC2 §16.2.2, §16.1 rules 3 and 5).
  std::string_view contract_id;
};

[[nodiscard]] std::span<const EmbeddingKindRule> embedding_kind_rules();

[[nodiscard]] const EmbeddingKindRule& embedding_kind_rule(svp::package::EmbeddingInputKind kind);

}  // namespace svp::validation
