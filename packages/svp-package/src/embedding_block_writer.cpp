#include "svp/package/embedding_block_writer.hpp"

#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_vector_validity.hpp"

#include "svp/blocks/block_writer.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <set>
#include <tuple>
#include <utility>

namespace svp::package {
namespace {

// Absent-time sentinel of a block header (RC2 §14.5): both fields -1.
constexpr std::int64_t kBlockHeaderNoTime = -1;
// Embedding blocks carry no frame range (svp-blocks embedding header rule).
constexpr std::uint64_t kBlockHeaderNoFrame = std::numeric_limits<std::uint64_t>::max();
// One vector per block, so a row's slot in its block is always the first.
constexpr std::uint64_t kVectorsPerBlock = 1;
constexpr std::uint64_t kVectorSlotInBlock = 0;
constexpr std::string_view kFloat32DType = "float32";
constexpr std::string_view kSpoolSuffix = ".spool";
constexpr std::string_view kTemporarySuffix = ".tmp";

// RC2 §16.2.7 evidence locators, the producer-supplied row fields.
constexpr std::array<std::string_view, 4> kLocatorFields{
    "source_evidence_kind", "source_evidence_ref", "crop_box_px", "sampling_policy_id"};
// Record ID prefix shared by every kind (RC2 §16.2.2).
constexpr std::string_view kEmbeddingRecordIdPrefix = "embed_";
constexpr std::string_view kFrameRefPrefix = "frame_";

bool is_lower_alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

// The ID grammar of embedding rows: lowercase letters, digits and '_', not
// starting with a digit or '_'.
bool is_record_token(std::string_view text) {
  if (text.empty() || !(text.front() >= 'a' && text.front() <= 'z')) return false;
  return std::all_of(text.begin(), text.end(),
                     [](char c) { return is_lower_alnum(c) || c == '_'; });
}

bool is_frame_ref(std::string_view text) {
  return text.starts_with(kFrameRefPrefix) && text.size() > kFrameRefPrefix.size() &&
         std::all_of(text.begin() + static_cast<std::ptrdiff_t>(kFrameRefPrefix.size()),
                     text.end(), is_lower_alnum);
}

std::string hex(const std::array<std::uint8_t, 32>& digest) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (const std::uint8_t byte : digest) {
    text.push_back(kDigits[byte >> 4U]);
    text.push_back(kDigits[byte & 0x0FU]);
  }
  return text;
}

std::filesystem::path with_suffix(const std::filesystem::path& path, std::string_view suffix) {
  std::filesystem::path result = path;
  result += std::string(suffix);
  return result;
}

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw EmbeddingWriteError(message);
  }
}

void validate_set(const EmbeddingSetDescriptor& set) {
  const std::string name = "embedding set '" + set.id + "'";
  require(!set.id.empty(), "embedding set has no id");
  require(!set.modality.empty(), name + " has no modality");
  require(!set.model_id.empty(), name + " has no model_id");
  require(!set.model_bundle_id.empty(), name + " has no model_bundle_id");
  require(!set.model_blake3.empty(), name + " has no model_blake3");
  require(!set.model_file_blake3.empty(), name + " has no model_file_blake3");
  require(set.dimension > 0, name + " has no dimension");
  require(set.normalization == kEmbeddingNormalizationL2,
          name + " declares normalization '" + set.normalization + "', not l2");
}

void validate_identity(const EmbeddingRow& row, const std::string& name) {
  require(row.id.starts_with(kEmbeddingRecordIdPrefix) && is_record_token(row.id),
          name + " is not an embedding record ID");
  const std::string_view ref_prefix = embedding_input_ref_prefix(row.input_kind);
  require(is_record_token(row.input_ref) && row.input_ref.starts_with(ref_prefix) &&
              row.input_ref.size() > ref_prefix.size(),
          name + " input_ref '" + row.input_ref + "' is not a " +
              std::string(ref_prefix) + " ID");
  // A text observation's ID is built from the observation, which the row
  // does not name, so only its grammar is checked.
  if (row.input_kind != EmbeddingInputKind::text_observation) {
    require(row.id == embedding_record_id(row.input_kind, row.input_ref),
            name + " does not follow the " +
                std::string(embedding_input_kind_name(row.input_kind)) + " record ID rule");
  }
}

void validate_time(const EmbeddingRow& row, const std::string& name) {
  if (embedding_input_kind_is_point(row.input_kind)) {
    const auto* sample = std::get_if<EmbeddingSample>(&row.time);
    require(sample != nullptr, name + " is a point kind without a sample time");
    require(sample->sample_time_us >= 0, name + " has a negative sample time");
    require(is_frame_ref(sample->source_frame_ref),
            name + " source_frame_ref '" + sample->source_frame_ref + "' is not a frame ID");
    return;
  }
  const auto* interval = std::get_if<EmbeddingInterval>(&row.time);
  require(interval != nullptr, name + " is an interval kind without an interval");
  require(interval->start_us >= 0 && interval->end_us >= interval->start_us,
          name + " has an invalid interval");
}

void validate_row(const EmbeddingRow& row) {
  const std::string name = "embedding '" + row.id + "'";
  validate_identity(row, name);
  validate_time(row, name);
  for (const auto& [key, value] : row.locators) {
    require(is_embedding_locator_field(key),
            name + " sets '" + key + "', which is not an evidence locator");
  }
}

svp::blocks::BlockWriteSpec block_spec(const EmbeddingRow& row, std::uint32_t dimension) {
  svp::blocks::BlockWriteSpec spec;
  spec.block_type = svp::blocks::BlockType::embedding;
  spec.extent_0 = static_cast<std::uint32_t>(kVectorsPerBlock);
  spec.extent_1 = dimension;
  spec.extent_2 = 1;
  spec.dtype = svp::blocks::DType::float32;
  spec.start_frame = kBlockHeaderNoFrame;
  spec.frame_count = 0;
  spec.start_us = kBlockHeaderNoTime;
  spec.end_us = kBlockHeaderNoTime;
  const auto* interval = std::get_if<EmbeddingInterval>(&row.time);
  if (interval != nullptr && interval->end_us > interval->start_us) {
    spec.start_us = interval->start_us;
    spec.end_us = interval->end_us;
  }
  return spec;
}

nlohmann::json set_record(const EmbeddingSetDescriptor& set) {
  nlohmann::json record = {
      {"id", set.id},
      {"modality", set.modality},
      {"model_id", set.model_id},
      {"model_bundle_id", set.model_bundle_id},
      {"model_blake3", set.model_blake3},
      {"model_file_blake3", set.model_file_blake3},
      {"dimension", set.dimension},
      {"dtype", kFloat32DType},
      {"normalized", true},
      {"normalization", set.normalization},
  };
  if (!set.preprocessing_id.empty()) {
    record["preprocessing_id"] = set.preprocessing_id;
  }
  if (!set.source_slug.empty()) {
    record["source_slug"] = set.source_slug;
  }
  return record;
}

void write_file(const std::filesystem::path& path, const std::string& content) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  out.close();
  require(static_cast<bool>(out), "failed to write " + path.string());
}

// Removes the commit's temporary files however the commit ends. Those renamed
// into place are gone already.
class TemporaryFiles {
 public:
  explicit TemporaryFiles(std::vector<std::filesystem::path> paths) : paths_(std::move(paths)) {}
  ~TemporaryFiles() {
    std::error_code ignored;
    for (const std::filesystem::path& path : paths_) {
      std::filesystem::remove(path, ignored);
    }
  }
  TemporaryFiles(const TemporaryFiles&) = delete;
  TemporaryFiles& operator=(const TemporaryFiles&) = delete;

 private:
  std::vector<std::filesystem::path> paths_;
};

}  // namespace

bool is_embedding_locator_field(std::string_view key) {
  return std::find(kLocatorFields.begin(), kLocatorFields.end(), key) != kLocatorFields.end();
}

EmbeddingBlockWriter::EmbeddingBlockWriter(std::filesystem::path staging_dir)
    : embeddings_dir_(staging_dir / "embeddings"),
      spool_path_(with_suffix(staging_dir / kEmbeddingBlocksPath, kSpoolSuffix)) {
  std::error_code error;
  std::filesystem::create_directories(embeddings_dir_, error);
  spool_.open(spool_path_, std::ios::binary | std::ios::trunc);
  require(static_cast<bool>(spool_), "failed to open embedding scratch file " +
                                         spool_path_.string());
}

EmbeddingBlockWriter::~EmbeddingBlockWriter() {
  spool_.close();
  std::error_code error;
  std::filesystem::remove(spool_path_, error);
}

void EmbeddingBlockWriter::declare_set(const EmbeddingSetDescriptor& set) {
  require(!committed_, "embedding writer already committed");
  validate_set(set);
  const auto existing = sets_.find(set.id);
  if (existing != sets_.end()) {
    require(existing->second == set,
            "embedding set '" + set.id + "' declared twice with different descriptors");
    return;
  }
  sets_.emplace(set.id, set);
}

void EmbeddingBlockWriter::add(const EmbeddingRow& row, std::span<const float> vector) {
  require(!committed_, "embedding writer already committed");
  validate_row(row);
  const auto set = sets_.find(row.set_id);
  require(set != sets_.end(),
          "embedding '" + row.id + "' uses undeclared set '" + row.set_id + "'");
  require(!row_ids_.contains(row.id), "embedding id '" + row.id + "' repeats");
  const EmbeddingVectorCheck check = check_embedding_vector(vector, set->second.dimension);
  require(check.defect == EmbeddingVectorDefect::none,
          "embedding '" + row.id + "' has an invalid vector (" +
              std::string(embedding_vector_defect_name(check.defect)) + ")");

  svp::blocks::WrittenBlockInfo block;
  try {
    block = svp::blocks::write_block_to_stream(
        spool_, block_spec(row, set->second.dimension),
        reinterpret_cast<const std::byte*>(vector.data()), vector.size_bytes());
  } catch (const std::exception& e) {
    throw EmbeddingWriteError("failed to write embedding block for '" + row.id +
                              "': " + e.what());
  }
  row_ids_.insert(row.id);
  rows_.push_back({.row = row,
                   .spool_offset = block.block_offset,
                   .block_length = block.block_length,
                   .uncompressed_size = block.uncompressed_size,
                   .compressed_size = block.compressed_size,
                   .payload_blake3 = hex(block.payload_blake3),
                   .block_blake3 = hex(block.header_blake3)});
}

EmbeddingCommitSummary EmbeddingBlockWriter::commit() {
  require(!committed_, "embedding writer already committed");
  committed_ = true;
  spool_.close();
  require(static_cast<bool>(spool_), "failed to finish embedding scratch file " +
                                         spool_path_.string());

  std::vector<const SpooledRow*> order;
  order.reserve(rows_.size());
  for (const SpooledRow& spooled : rows_) {
    order.push_back(&spooled);
  }
  std::sort(order.begin(), order.end(), [](const SpooledRow* lhs, const SpooledRow* rhs) {
    return std::tie(lhs->row.input_kind, lhs->row.source_order, lhs->row.id) <
           std::tie(rhs->row.input_kind, rhs->row.source_order, rhs->row.id);
  });

  const std::filesystem::path blocks_path = embeddings_dir_.parent_path() / kEmbeddingBlocksPath;
  const std::filesystem::path index_path = embeddings_dir_.parent_path() / kEmbeddingIndexPath;
  const std::filesystem::path sets_path = embeddings_dir_.parent_path() / kEmbeddingSetsPath;
  const std::filesystem::path blocks_tmp = with_suffix(blocks_path, kTemporarySuffix);
  const std::filesystem::path index_tmp = with_suffix(index_path, kTemporarySuffix);
  const std::filesystem::path sets_tmp = with_suffix(sets_path, kTemporarySuffix);
  // Before the streams below, so they are closed when it removes the files.
  const TemporaryFiles temporary_files({blocks_tmp, index_tmp, sets_tmp});

  std::ifstream spool_in(spool_path_, std::ios::binary);
  require(static_cast<bool>(spool_in), "failed to reopen embedding scratch file");
  std::ofstream blocks_out(blocks_tmp, std::ios::binary | std::ios::trunc);
  require(static_cast<bool>(blocks_out), "failed to open " + blocks_tmp.string());

  std::string index_text;
  nlohmann::json sets = nlohmann::json::array();
  std::set<std::string, std::less<>> written_sets;
  std::vector<char> block_bytes;
  std::uint64_t block_offset = 0;
  for (const SpooledRow* spooled : order) {
    const EmbeddingRow& row = spooled->row;
    const EmbeddingSetDescriptor& set = sets_.at(row.set_id);

    block_bytes.resize(spooled->block_length);
    spool_in.seekg(static_cast<std::streamoff>(spooled->spool_offset));
    spool_in.read(block_bytes.data(), static_cast<std::streamsize>(block_bytes.size()));
    require(static_cast<bool>(spool_in), "failed to read embedding block for '" + row.id + "'");
    blocks_out.write(block_bytes.data(), static_cast<std::streamsize>(block_bytes.size()));

    nlohmann::json record(row.locators);
    record["id"] = row.id;
    record["embedding_set_id"] = row.set_id;
    record["input_kind"] = embedding_input_kind_name(row.input_kind);
    record["input_ref"] = row.input_ref;
    if (const auto* interval = std::get_if<EmbeddingInterval>(&row.time)) {
      record["start_us"] = interval->start_us;
      record["end_us"] = interval->end_us;
    } else {
      const auto& sample = std::get<EmbeddingSample>(row.time);
      record["sample_time_us"] = sample.sample_time_us;
      record["source_frame_ref"] = sample.source_frame_ref;
    }
    record["block_file"] = kEmbeddingBlocksPath;
    record["block_offset"] = block_offset;
    record["block_length"] = spooled->block_length;
    record["payload_offset"] = block_offset + svp::blocks::kBlockHeaderSize;
    record["uncompressed_size"] = spooled->uncompressed_size;
    record["compressed_size"] = spooled->compressed_size;
    record["vector_index"] = kVectorSlotInBlock;
    record["dimension"] = set.dimension;
    record["dim"] = set.dimension;
    record["dtype"] = kFloat32DType;
    record["normalization"] = set.normalization;
    record["model_id"] = set.model_id;
    record["model_bundle_id"] = set.model_bundle_id;
    record["model_blake3"] = set.model_blake3;
    record["payload_blake3"] = spooled->payload_blake3;
    record["block_blake3"] = spooled->block_blake3;
    index_text += record.dump();
    index_text += '\n';
    block_offset += spooled->block_length;

    if (written_sets.insert(row.set_id).second) {
      sets.push_back(set_record(set));
    }
  }
  blocks_out.close();
  require(static_cast<bool>(blocks_out), "failed to write " + blocks_tmp.string());

  write_file(index_tmp, index_text);
  write_file(sets_tmp, nlohmann::json{{"sets", sets}}.dump(2) + "\n");

  std::error_code error;
  for (const auto& [from, to] : {std::pair{blocks_tmp, blocks_path},
                                 std::pair{index_tmp, index_path},
                                 std::pair{sets_tmp, sets_path}}) {
    std::filesystem::rename(from, to, error);
    require(!error, "failed to commit " + to.string() + ": " + error.message());
  }
  return {.embedding_count = order.size(), .set_count = written_sets.size()};
}

}  // namespace svp::package
