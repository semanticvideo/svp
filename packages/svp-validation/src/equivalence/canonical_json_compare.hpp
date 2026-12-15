#pragma once

#include "equivalence/embedding_block_pairing.hpp"
#include "equivalence/equivalence_ledger.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::validation::equivalence {

enum class JsonEntryKind {
  json,
  jsonl,
};

// Canonical analysis raster of the left package, used to express normalized
// coordinates in pixels for pixel-denominated tolerances.
struct RasterSize {
  double width = 0.0;
  double height = 0.0;
};

struct JsonCompareSettings {
  bool normalize_build_metadata = false;
  std::optional<RasterSize> raster;
};

// One parsed record of a JSON entry (line 0) or JSONL entry (1-based line).
struct JsonRecord {
  nlohmann::json value;
  std::size_t line = 0;
};

// JSON: one record. JSONL: one record per non-blank line; a trailing "\r"
// is dropped so CRLF and LF line endings compare equal. Nullopt when the
// bytes are not parseable JSON.
[[nodiscard]] std::optional<std::vector<JsonRecord>> parse_json_records(const std::string& bytes,
                                                                        JsonEntryKind kind);

// Compares one JSON or JSONL entry whose bytes differ. Values are compared
// after canonicalization (UTF-8 parse, object key order, JSONL line endings
// and blank lines), exact except for Default Equivalence Profile v1 field
// rules, registered derived digests, and (when enabled) registered build
// metadata. Returns false when either side is not parseable JSON; the caller
// then compares bytes exactly.
[[nodiscard]] bool compare_json_entry(std::string_view entry,
                                      JsonEntryKind kind,
                                      const std::string& left_bytes,
                                      const std::string& right_bytes,
                                      const JsonCompareSettings& settings,
                                      EquivalenceLedger& ledger);

// Compares the embedding index entry through the pairing of its records
// (Section 5.16.2 "Embeddings"): records pair by their pairing key, never by
// line; each pair's derived locators and digests are decided by the pair's
// vectors and every other field uses the canonical JSON rules. A key in one
// package only is a missing mapping.
void compare_paired_embedding_index_entry(std::string_view entry,
                                          const std::string& left_bytes,
                                          const std::string& right_bytes,
                                          const JsonCompareSettings& settings,
                                          const EmbeddingPairing& pairing,
                                          EquivalenceLedger& ledger);

}  // namespace svp::validation::equivalence
