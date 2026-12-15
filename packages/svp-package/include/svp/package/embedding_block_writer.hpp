#pragma once

// The one writer of a package's embeddings/ directory (RC2 §16.1-§16.2.2,
// §14.5): embedding_sets.json, embeddings.index.jsonl and
// embeddings.blocks.svpez. Producers (text, vision, voice, ...) own their
// inputs and model execution; they hand this writer typed set descriptors and
// one vector at a time, and the writer owns block framing, offsets, hashes,
// JSONL rows, the sets file and committing those three staged files.
//
// Contract of the written output:
// - One vector per block. `vector_index` is the zero-based slot of the vector
//   inside the block its row references, so it is 0 on every row.
// - `block_blake3` is the block's header digest (RC2 §14.5 header hash);
//   `payload_blake3` is the digest of the compressed payload.
// - Every digest is written as 64 lowercase hexadecimal characters.
// - Each row carries its set's model identity (`model_id`,
//   `model_bundle_id`, `model_blake3`), `dim` (equal to `dimension`),
//   `normalization`, `input_kind` and `input_ref`.
// - Row IDs and input refs follow the per-kind rules of
//   embedding_record_id.hpp.
// - Rows are appended in canonical order: input kind (embedding_input_kind.hpp
//   order), then the producer's stable source order, then embedding ID in
//   byte order. The order rows are added in, and so worker completion order
//   and worker count, never changes the output.
// - A set is written only when at least one row uses it, in the canonical
//   order of its first row.
// - Time: an interval kind's row carries start_us and end_us, a point kind's
//   row carries sample_time_us and source_frame_ref. The block header carries
//   the row's interval when end_us > start_us; otherwise (a point kind, or an
//   interval whose evidence sits on one instant) it carries the absent-time
//   sentinel (-1, -1), because a block header can hold neither a point nor
//   an empty interval. The row keeps its time either way.
//
// Nothing under embeddings/ changes until commit(); a writer destroyed
// without commit() leaves the staged files as they were and removes its
// scratch file.

#include "svp/package/embedding_input_kind.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace svp::package {

inline constexpr std::string_view kEmbeddingSetsPath = "embeddings/embedding_sets.json";
inline constexpr std::string_view kEmbeddingIndexPath = "embeddings/embeddings.index.jsonl";
inline constexpr std::string_view kEmbeddingBlocksPath = "embeddings/embeddings.blocks.svpez";

// The only normalization a stored vector may declare: the writer and the
// validator accept unit-length vectors (embedding_vector_validity.hpp).
inline constexpr std::string_view kEmbeddingNormalizationL2 = "l2";

// One embedding space (RC2 §16.1). Two vectors are comparable only when they
// come from the same model artifact and preprocessing contract.
struct EmbeddingSetDescriptor {
  std::string id;
  std::string modality;
  std::string model_id;
  std::string model_bundle_id;
  // The bundle digest (the existing `model_blake3` meaning).
  std::string model_blake3;
  // The digest of the bundle file that computes the embedding.
  std::string model_file_blake3;
  // The versioned input transform of the model's embedding contract; written
  // only when the producer applies one.
  std::string preprocessing_id;
  // Written only when present.
  std::string source_slug;
  std::uint32_t dimension = 0;
  std::string normalization = std::string(kEmbeddingNormalizationL2);

  bool operator==(const EmbeddingSetDescriptor&) const = default;
};

// The half-open media interval of an interval kind's evidence
// (start_us <= end_us).
struct EmbeddingInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;

  bool operator==(const EmbeddingInterval&) const = default;
};

// The sampled frame of a point kind's evidence.
struct EmbeddingSample {
  std::int64_t sample_time_us = 0;
  // A `frame_` ID.
  std::string source_frame_ref;

  bool operator==(const EmbeddingSample&) const = default;
};

// An interval for interval kinds, a sample for point kinds
// (embedding_input_kind_is_point).
using EmbeddingTime = std::variant<EmbeddingInterval, EmbeddingSample>;

// The only row fields a producer may add besides the writer's own: the
// evidence locators of RC2 §16.2.7 (source_evidence_kind,
// source_evidence_ref, crop_box_px, sampling_policy_id).
[[nodiscard]] bool is_embedding_locator_field(std::string_view key);

struct EmbeddingRow {
  // The embedding record ID (embedding_record_id.hpp), unique in the package.
  std::string id;
  // A set declared with declare_set().
  std::string set_id;
  EmbeddingInputKind input_kind = EmbeddingInputKind::text_observation;
  // The ID of the record the vector represents.
  std::string input_ref;
  // Position of the source record in its producer's canonical source order.
  std::uint64_t source_order = 0;
  EmbeddingTime time;
  // Evidence locators written into the row as given; only keys accepted by
  // is_embedding_locator_field.
  nlohmann::json::object_t locators;
};

struct EmbeddingCommitSummary {
  std::size_t embedding_count = 0;
  std::size_t set_count = 0;
};

// A rejected set, row or vector, or a staged file that could not be written.
class EmbeddingWriteError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class EmbeddingBlockWriter {
 public:
  // Writes into staging_dir/embeddings/ on commit().
  explicit EmbeddingBlockWriter(std::filesystem::path staging_dir);
  ~EmbeddingBlockWriter();

  EmbeddingBlockWriter(const EmbeddingBlockWriter&) = delete;
  EmbeddingBlockWriter& operator=(const EmbeddingBlockWriter&) = delete;

  // Declares a set. Declaring the same descriptor again is a no-op; a
  // different descriptor under a declared ID, or a descriptor missing its
  // identity, dimension or l2 normalization, throws EmbeddingWriteError.
  void declare_set(const EmbeddingSetDescriptor& set);

  // Accepts one row and its vector. Throws EmbeddingWriteError when the set
  // is undeclared, the ID repeats or breaks its kind's rule, the input ref
  // lacks its kind's prefix, the time has the wrong shape for the kind or is
  // invalid, a locator key is not a locator field, or the vector fails
  // check_embedding_vector against the set's dimension.
  void add(const EmbeddingRow& row, std::span<const float> vector);

  [[nodiscard]] std::size_t size() const noexcept { return rows_.size(); }

  // Writes the three staged files in canonical order (an empty sets list, an
  // empty index and a zero-length block stream when no row was added), each
  // through a temporary file renamed into place. Throws EmbeddingWriteError
  // on failure, which leaves no temporary file. The writer accepts nothing after commit().
  EmbeddingCommitSummary commit();

 private:
  struct SpooledRow {
    EmbeddingRow row;
    std::uint64_t spool_offset = 0;
    std::uint64_t block_length = 0;
    std::uint64_t uncompressed_size = 0;
    std::uint64_t compressed_size = 0;
    std::string payload_blake3;
    std::string block_blake3;
  };

  std::filesystem::path embeddings_dir_;
  std::filesystem::path spool_path_;
  std::ofstream spool_;
  std::map<std::string, EmbeddingSetDescriptor, std::less<>> sets_;
  std::set<std::string, std::less<>> row_ids_;
  std::vector<SpooledRow> rows_;
  bool committed_ = false;
};

}  // namespace svp::package
