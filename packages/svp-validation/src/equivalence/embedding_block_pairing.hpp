#pragma once

// Pairs the embedding records of two packages by their Section 5.16.2
// pairing key (DefaultEquivalenceProfileV1::kEmbeddingPairingKey), never by
// offset or position. The block stream, the embedding index records and the
// embedding binary_blocks rows all compare through these pairs; each pair's
// decoded vectors decide its derived locators and digests (Section 17.5).
//
// Pairing needs every record of both embedding indexes to carry a string
// pairing key, a string id and an unsigned block_offset, with no key
// repeated. Indexes that do not (unparseable, or records without the RC2
// fields) get no pairing: they keep the positional comparison, whose block
// locators are exact.

#include "equivalence/equivalence_ledger.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace svp::validation::equivalence {

// The pairing key values in DefaultEquivalenceProfileV1::kEmbeddingPairingKey
// order.
using EmbeddingPairKey = std::array<std::string, 3>;

enum class PairSide {
  left,
  right,
};

struct EmbeddingSideRecord {
  nlohmann::json record;
  std::string id;
  std::uint64_t block_offset = 0;
};

struct EmbeddingRecordPair {
  EmbeddingPairKey key;
  EmbeddingSideRecord left;
  EmbeddingSideRecord right;
};

// A pairing key present in one package only: a missing mapping.
struct UnpairedEmbedding {
  EmbeddingPairKey key;
  PairSide present_in = PairSide::left;
};

class EmbeddingPairing {
 public:
  // The pairing of two embeddings/embeddings.index.jsonl entries, or nullopt
  // when either cannot be paired (see above).
  [[nodiscard]] static std::optional<EmbeddingPairing> build(const std::string& left_index,
                                                             const std::string& right_index);

  // Keys present in both packages, in key order.
  [[nodiscard]] const std::vector<EmbeddingRecordPair>& pairs() const noexcept { return pairs_; }
  // Keys present in one package only, in key order.
  [[nodiscard]] const std::vector<UnpairedEmbedding>& unpaired() const noexcept {
    return unpaired_;
  }
  // The key of the record with this ID on one side, or nullptr.
  [[nodiscard]] const EmbeddingPairKey* key_of_record(PairSide side, std::string_view id) const;
  // Whether a record on one side references the block at this offset.
  [[nodiscard]] bool owns_block(PairSide side, std::uint64_t block_offset) const;

 private:
  struct Side {
    std::map<EmbeddingPairKey, EmbeddingSideRecord> by_key;
    std::map<std::string, EmbeddingPairKey, std::less<>> key_by_id;
    std::set<std::uint64_t> block_offsets;
  };

  [[nodiscard]] const Side& side(PairSide which) const noexcept {
    return which == PairSide::left ? left_ : right_;
  }

  Side left_;
  Side right_;
  std::vector<EmbeddingRecordPair> pairs_;
  std::vector<UnpairedEmbedding> unpaired_;
};

// "(input_kind=..., input_ref=..., embedding_set_id=...)", for locations.
[[nodiscard]] std::string render_pair_key(const EmbeddingPairKey& key);

// The ledger source key of one pair's vectors: every derived locator and
// digest of the pair is decided by it.
[[nodiscard]] std::string pair_source_key(const EmbeddingPairKey& key);

// The not_equivalent finding for a pairing key present in one package only.
[[nodiscard]] EquivalenceFinding missing_mapping_finding(std::string_view entry,
                                                         std::string_view layer,
                                                         std::string location,
                                                         PairSide present_in);

}  // namespace svp::validation::equivalence
