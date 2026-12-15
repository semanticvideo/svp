#pragma once

// provenance/model_hashes.jsonl as validation reads it: one record per model
// bundle, whose canonical `id` is the model's and whose `bundle_blake3` is
// the bundle's digest (RC2 §5.10 item 3).

#include "embedding_source_layers.hpp"
#include "json_record_fields.hpp"

#include <string>
#include <string_view>

namespace svp::validation {

inline constexpr std::string_view kModelHashesEntry = "provenance/model_hashes.jsonl";
// Provenance digests may carry this prefix; embedding digests never do, and
// the two compare by hexadecimal value (RC2 §16.2.1 item 4).
inline constexpr std::string_view kBlake3DigestPrefix = "blake3:";

[[nodiscard]] inline std::string_view without_digest_prefix(std::string_view digest) {
  return digest.starts_with(kBlake3DigestPrefix) ? digest.substr(kBlake3DigestPrefix.size())
                                                 : digest;
}

[[nodiscard]] inline const SourceLayer& model_hash_layer(EmbeddingSourceLayers& layers) {
  return layers.layer(kModelHashesEntry, "model_bundle_id");
}

// Whether the bundle's record names this model and this digest, which is
// hexadecimal without a prefix.
[[nodiscard]] inline bool model_record_matches(const JsonLineRecord& record,
                                               std::string_view model_id,
                                               std::string_view bundle_blake3) {
  const auto recorded = json_string_field(record.value, "bundle_blake3");
  return json_string_field(record.value, "id") == model_id && recorded.has_value() &&
         without_digest_prefix(*recorded) == bundle_blake3;
}

}  // namespace svp::validation
