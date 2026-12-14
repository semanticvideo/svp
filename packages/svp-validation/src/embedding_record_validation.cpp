#include "embedding_record_validation.hpp"

#include "digest_hex.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_kind_rules.hpp"
#include "embedding_vector_reader.hpp"
#include "json_record_fields.hpp"
#include "svp/package/embedding_vector_validity.hpp"

#include <blake3.h>

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

namespace svp::validation {
namespace {

using svp::package::EmbeddingInputKind;

constexpr std::string_view kModelHashesEntry = "provenance/model_hashes.jsonl";
constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";
// A provenance or registry digest may carry this prefix; embedding digests
// never do, and the two compare by hexadecimal value (RC2 §16.2.1 item 4).
constexpr std::string_view kBlake3DigestPrefix = "blake3:";
constexpr std::string_view kFloat32Dtype = "float32";
// Bytes per float32 component of an embedding payload.
constexpr std::uint64_t kFloat32Bytes = 4;
// The block header's absent-time sentinel (RC2 §16.2.1 item 5).
constexpr std::int64_t kAbsentBlockTime = -1;

std::string_view without_digest_prefix(std::string_view digest) {
  return digest.starts_with(kBlake3DigestPrefix) ? digest.substr(kBlake3DigestPrefix.size())
                                                 : digest;
}

class RowChecker {
 public:
  RowChecker(EmbeddingFindingAggregator& findings, const EmbeddingRowRecord& row)
      : findings_(findings),
        row_(row),
        path_(record_report_path(kEmbeddingIndexEntry, row.line)),
        subject_(row.id.empty() ? "line " + std::to_string(row.line) : row.id) {}

  void invalid(std::string cause) const {
    findings_.add(kCodeEmbeddingRecordInvalid, path_, std::move(cause), subject_);
  }

  void unresolved(std::string cause) const {
    findings_.add(kCodeEmbeddingUnresolvedReference, path_, std::move(cause), subject_);
  }

  [[nodiscard]] std::optional<std::int64_t> integer(std::string_view key) const {
    return json_integer_field(row_.value, key);
  }

  [[nodiscard]] std::optional<std::string> text(std::string_view key) const {
    return json_string_field(row_.value, key);
  }

 private:
  EmbeddingFindingAggregator& findings_;
  const EmbeddingRowRecord& row_;
  std::string path_;
  std::string subject_;
};

void check_identity(const EmbeddingRecordSet& records, EmbeddingFindingAggregator& findings) {
  std::set<std::string> ids;
  std::set<std::tuple<std::string, std::string, std::string>> triples;
  std::set<std::pair<std::string, std::string>> sources;
  std::set<std::string> used_sets;
  for (const auto& row : records.rows) {
    const RowChecker check{findings, row};
    used_sets.insert(row.set_id);
    if (!row.id.empty() && !ids.insert(row.id).second) {
      check.invalid("embedding record ID is used by more than one row");
    }
    if (!triples.emplace(row.input_kind_name, row.input_ref, row.set_id).second) {
      check.invalid("(input_kind, input_ref, embedding_set_id) identifies more than one row");
    } else if (!sources.emplace(row.input_kind_name, row.input_ref).second) {
      check.unresolved("source is claimed by more than one row of its input kind");
    }
  }
  if (!records.rows_readable) {
    return;
  }
  for (const auto& [id, set] : records.sets) {
    if (!used_sets.contains(id)) {
      findings.add(kCodeEmbeddingRecordInvalid, entry_report_path(kEmbeddingSetsEntry) + "#" + id,
                   "embedding set is published without a row that uses it", id);
    }
  }
}

void check_set_agreement(const EmbeddingRecordSet& records,
                         const EmbeddingRowRecord& row,
                         const RowChecker& check) {
  const auto* set = records.find_set(row.set_id);
  if (set == nullptr) {
    if (records.sets_readable) {
      check.invalid("embedding_set_id names no declared embedding set");
    }
    return;
  }
  if (check.text("model_id") != set->model_id ||
      check.text("model_bundle_id") != set->model_bundle_id ||
      check.text("model_blake3") != set->model_blake3 ||
      check.text("normalization") != set->normalization) {
    check.invalid("row model fields differ from its embedding set");
  }
  const auto dim = check.integer("dim");
  const auto dimension = check.integer("dimension");
  if (dim != dimension || dimension != set->dimension) {
    check.invalid("row dim and dimension differ from each other or from its set's dimension");
  }
  if (check.text("dtype") != kFloat32Dtype) {
    check.invalid("row dtype is not float32");
  }
  if (row.kind.has_value() && set->modality != embedding_kind_rule(*row.kind).modality) {
    check.invalid("row's set modality does not match its input kind");
  }
}

void check_model_provenance(const EmbeddingRowRecord& row,
                            EmbeddingSourceLayers& layers,
                            const RowChecker& check) {
  const auto bundle = check.text("model_bundle_id");
  if (!bundle.has_value()) {
    return;
  }
  const auto& model_hashes = layers.layer(kModelHashesEntry, "model_bundle_id");
  const auto* record = model_hashes.find(*bundle);
  if (record == nullptr) {
    return;
  }
  const auto model_id = json_string_field(record->value, "model_id");
  const auto bundle_blake3 = json_string_field(record->value, "bundle_blake3");
  const auto row_blake3 = check.text("model_blake3");
  if (model_id != check.text("model_id") || !bundle_blake3.has_value() ||
      !row_blake3.has_value() || without_digest_prefix(*bundle_blake3) != *row_blake3) {
    check.invalid("row model fields differ from its model record in provenance/model_hashes.jsonl");
  }
}

void check_time_shape(const EmbeddingRowRecord& row, const RowChecker& check) {
  if (!row.kind.has_value()) {
    return;
  }
  const bool has_frame = json_has_field(row.value, "source_frame_ref");
  if (svp::package::embedding_input_kind_is_point(*row.kind)) {
    if (!row.sample_time_us.has_value() || !has_frame || json_has_field(row.value, "start_us") ||
        json_has_field(row.value, "end_us")) {
      check.invalid("point-kind row must carry sample_time_us and source_frame_ref and no interval");
    }
    return;
  }
  if (!row.start_us.has_value() || !row.end_us.has_value() || *row.end_us < *row.start_us ||
      json_has_field(row.value, "sample_time_us") || has_frame) {
    check.invalid("interval-kind row must carry start_us <= end_us and no sample time");
  }
}

// The header times the block of this row must carry (RC2 §16.2.1 item 5).
std::pair<std::int64_t, std::int64_t> expected_header_time(const EmbeddingRowRecord& row) {
  if (row.kind.has_value() && !svp::package::embedding_input_kind_is_point(*row.kind) &&
      row.start_us.has_value() && row.end_us.has_value() && *row.end_us > *row.start_us) {
    return {*row.start_us, *row.end_us};
  }
  return {kAbsentBlockTime, kAbsentBlockTime};
}

// Resolves the row's block and checks every locator, size, extent, slot and
// digest field against the verified header. Returns the slot to decode.
std::optional<std::uint32_t> check_block(EmbeddingRowRecord& row,
                                         const EmbeddingRecordSet& records,
                                         const EmbeddingBlockEvidence& blocks,
                                         std::set<std::pair<std::uint64_t, std::uint32_t>>& slots,
                                         const RowChecker& check) {
  const auto offset = check.integer("block_offset");
  if (!offset.has_value() || *offset < 0) {
    return std::nullopt;
  }
  if (!blocks.traversed) {
    return std::nullopt;
  }
  const auto found = blocks.blocks.find(static_cast<std::uint64_t>(*offset));
  if (found == blocks.blocks.end()) {
    check.invalid("block_offset names no block of the embedding block stream");
    return std::nullopt;
  }
  if (!found->second.valid) {
    return std::nullopt;
  }
  const auto& header = found->second.header;
  row.block = header;

  const auto header_size = static_cast<std::int64_t>(svp::blocks::kBlockHeaderSize);
  if (check.text("block_file") != kEmbeddingBlocksEntry ||
      check.integer("block_length") !=
          header_size + static_cast<std::int64_t>(header.compressed_size) ||
      check.integer("payload_offset") != *offset + header_size ||
      check.integer("uncompressed_size") != static_cast<std::int64_t>(header.uncompressed_size) ||
      check.integer("compressed_size") != static_cast<std::int64_t>(header.compressed_size)) {
    check.invalid("row block locator or sizes differ from the referenced block header");
  }
  if (check.integer("dimension") != static_cast<std::int64_t>(header.extent_1)) {
    check.invalid("row dimension differs from the referenced block's vector dimension");
  }
  if (check.text("payload_blake3") != digest_hex(header.payload_blake3) ||
      check.text("block_blake3") != digest_hex(header.header_blake3)) {
    check.invalid("row payload_blake3 or block_blake3 differs from the referenced block header");
  }
  const auto [start, end] = expected_header_time(row);
  if (header.start_us != start || header.end_us != end) {
    check.invalid("referenced block header time differs from the row's time");
  }
  if (const auto* set = records.find_set(row.set_id);
      set != nullptr && set->dimension != static_cast<std::int64_t>(header.extent_1)) {
    check.invalid("referenced block's vector dimension differs from the row's set dimension");
  }

  std::uint32_t slot = 0;
  const auto vector_index = check.integer("vector_index");
  if (vector_index.has_value() && *vector_index >= 0 &&
      *vector_index < static_cast<std::int64_t>(header.extent_0)) {
    slot = static_cast<std::uint32_t>(*vector_index);
  } else if (vector_index.has_value() && *vector_index >= 0) {
    // RC2 §16.2.1: diagnosed, and resolved by block_offset alone only so the
    // remaining checks still run.
    check.invalid("vector_index is a historical global ordinal, not a slot of its block");
  } else {
    return std::nullopt;
  }
  if (!slots.emplace(header.offset, slot).second) {
    check.invalid("block slot is referenced by more than one row");
  }
  return slot;
}

void check_vectors(ValidationReport& report,
                   const std::filesystem::path& package_path,
                   const EmbeddingBlockEvidence& blocks,
                   EmbeddingRecordSet& records,
                   const std::map<std::size_t, std::uint32_t>& slot_by_row,
                   EmbeddingFindingAggregator& findings) {
  (void)report;
  std::map<std::uint64_t, std::vector<std::size_t>> rows_by_offset;
  std::set<std::uint64_t> offsets;
  for (const auto& [position, slot] : slot_by_row) {
    const auto& row = records.rows[position];
    rows_by_offset[row.block->offset].push_back(position);
    offsets.insert(row.block->offset);
  }

  read_embedding_block_payloads(
      package_path, blocks, offsets,
      [&](std::uint64_t offset, std::span<const std::byte> payload) {
        for (const auto position : rows_by_offset[offset]) {
          auto& row = records.rows[position];
          const RowChecker check{findings, row};
          const auto& header = *row.block;
          const auto slot = slot_by_row.at(position);
          const std::uint64_t width = header.extent_1 * kFloat32Bytes;
          const auto bytes = payload.subspan(slot * width, width);
          const auto values = decode_little_endian_float32(bytes);
          const auto* set = records.find_set(row.set_id);
          const auto dimension = set != nullptr && set->dimension.has_value() && *set->dimension > 0
                                     ? static_cast<std::uint32_t>(*set->dimension)
                                     : header.extent_1;
          const auto vector = svp::package::check_embedding_vector(values, dimension);
          if (vector.defect != svp::package::EmbeddingVectorDefect::none) {
            check.invalid("decoded vector is not finite unit-norm float32 of the set dimension: " +
                          std::string{svp::package::embedding_vector_defect_name(vector.defect)});
            continue;
          }
          std::array<std::uint8_t, 32> digest{};
          blake3_hasher hasher;
          blake3_hasher_init(&hasher);
          blake3_hasher_update(&hasher, bytes.data(), bytes.size());
          blake3_hasher_finalize(&hasher, digest.data(), digest.size());
          row.vector_digest = digest;
        }
      },
      [&](std::uint64_t offset, const std::string& message) {
        for (const auto position : rows_by_offset[offset]) {
          const RowChecker check{findings, records.rows[position]};
          check.invalid("referenced block payload cannot be decoded: " + message);
        }
      });
}

}  // namespace

void add_embedding_record_findings(ValidationReport& report,
                                   const ValidationCodeRegistry& registry,
                                   const std::filesystem::path& package_path,
                                   const EmbeddingBlockEvidence& blocks,
                                   EmbeddingSourceLayers& layers,
                                   EmbeddingRecordSet& records) {
  EmbeddingFindingAggregator findings;
  check_identity(records, findings);

  std::set<std::pair<std::uint64_t, std::uint32_t>> slots;
  std::map<std::size_t, std::uint32_t> slot_by_row;
  for (std::size_t position = 0; position < records.rows.size(); ++position) {
    auto& row = records.rows[position];
    const RowChecker check{findings, row};
    if (!row.kind.has_value()) {
      continue;
    }
    check_set_agreement(records, row, check);
    check_model_provenance(row, layers, check);
    check_time_shape(row, check);
    if (const auto slot = check_block(row, records, blocks, slots, check)) {
      slot_by_row.emplace(position, *slot);
    }
  }
  check_vectors(report, package_path, blocks, records, slot_by_row, findings);
  findings.flush(report, registry);
}

}  // namespace svp::validation
