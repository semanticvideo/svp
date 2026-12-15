#include "equivalence/embedding_block_pairing.hpp"

#include "equivalence/canonical_json_compare.hpp"
#include "equivalence/equivalence_profile.hpp"

#include <utility>

namespace svp::validation::equivalence {
namespace {

using Profile = DefaultEquivalenceProfileV1;

constexpr std::string_view kIdField = "id";
constexpr std::string_view kBlockOffsetField = "block_offset";

std::optional<EmbeddingPairKey> pair_key_of(const nlohmann::json& record) {
  EmbeddingPairKey key;
  for (std::size_t index = 0; index < key.size(); ++index) {
    const auto field = record.find(std::string{Profile::kEmbeddingPairingKey[index]});
    if (field == record.end() || !field->is_string()) {
      return std::nullopt;
    }
    key[index] = field->get<std::string>();
  }
  return key;
}

// Reads one side; false when a record cannot be paired.
template <typename Side>
bool read_side(const std::string& index_bytes, Side& side) {
  const auto records = parse_json_records(index_bytes, JsonEntryKind::jsonl);
  if (!records.has_value()) {
    return false;
  }
  for (const auto& parsed : *records) {
    const auto& record = parsed.value;
    if (!record.is_object()) {
      return false;
    }
    const auto key = pair_key_of(record);
    const auto id = record.find(std::string{kIdField});
    const auto offset = record.find(std::string{kBlockOffsetField});
    if (!key || id == record.end() || !id->is_string() || offset == record.end() ||
        !offset->is_number_unsigned()) {
      return false;
    }
    const auto block_offset = offset->template get<std::uint64_t>();
    const auto [position, inserted] = side.by_key.emplace(
        *key, EmbeddingSideRecord{.record = record,
                                  .id = id->template get<std::string>(),
                                  .block_offset = block_offset});
    if (!inserted || !side.key_by_id.emplace(position->second.id, *key).second) {
      return false;
    }
    side.block_offsets.insert(block_offset);
  }
  return true;
}

}  // namespace

std::optional<EmbeddingPairing> EmbeddingPairing::build(const std::string& left_index,
                                                        const std::string& right_index) {
  EmbeddingPairing pairing;
  if (!read_side(left_index, pairing.left_) || !read_side(right_index, pairing.right_)) {
    return std::nullopt;
  }
  for (const auto& [key, left] : pairing.left_.by_key) {
    const auto right = pairing.right_.by_key.find(key);
    if (right == pairing.right_.by_key.end()) {
      pairing.unpaired_.push_back({.key = key, .present_in = PairSide::left});
      continue;
    }
    pairing.pairs_.push_back({.key = key, .left = left, .right = right->second});
  }
  for (const auto& [key, right] : pairing.right_.by_key) {
    if (!pairing.left_.by_key.contains(key)) {
      pairing.unpaired_.push_back({.key = key, .present_in = PairSide::right});
    }
  }
  return pairing;
}

const EmbeddingPairKey* EmbeddingPairing::key_of_record(PairSide which,
                                                        std::string_view id) const {
  const auto& ids = side(which).key_by_id;
  const auto found = ids.find(id);
  return found == ids.end() ? nullptr : &found->second;
}

bool EmbeddingPairing::owns_block(PairSide which, std::uint64_t block_offset) const {
  return side(which).block_offsets.contains(block_offset);
}

std::string render_pair_key(const EmbeddingPairKey& key) {
  std::string rendered = "(";
  for (std::size_t index = 0; index < key.size(); ++index) {
    rendered += (index == 0 ? "" : ", ") + std::string{Profile::kEmbeddingPairingKey[index]} +
                "=" + key[index];
  }
  return rendered + ")";
}

std::string pair_source_key(const EmbeddingPairKey& key) {
  return "embedding:" + render_pair_key(key);
}

EquivalenceFinding missing_mapping_finding(std::string_view entry,
                                           std::string_view layer,
                                           std::string location,
                                           PairSide present_in) {
  return EquivalenceFinding{
      .outcome = EquivalenceOutcome::not_equivalent,
      .entry = std::string{entry},
      .layer = std::string{layer},
      .rule = "embeddings.missing_mapping",
      .location = std::move(location),
      .detail = std::string{"pairing key present only in the "} +
                (present_in == PairSide::left ? "left" : "right") + " package",
  };
}

}  // namespace svp::validation::equivalence
