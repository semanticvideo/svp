#include "embedding_vector_reader.hpp"

#include "svp/blocks/block_payload.hpp"
#include "zip_entry_reader.hpp"

#include <bit>
#include <exception>
#include <vector>

namespace svp::validation {
namespace {

constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";

}  // namespace

void read_embedding_block_payloads(const std::filesystem::path& package_path,
                                   const EmbeddingBlockEvidence& evidence,
                                   const std::set<std::uint64_t>& block_offsets,
                                   const EmbeddingPayloadVisitor& visit,
                                   const EmbeddingPayloadFailure& on_failure) {
  std::vector<const EmbeddingBlockLocation*> wanted;
  for (const auto offset : block_offsets) {
    const auto found = evidence.blocks.find(offset);
    if (found != evidence.blocks.end() && found->second.valid) {
      wanted.push_back(&found->second);
    }
  }
  if (wanted.empty()) {
    return;
  }

  std::size_t next = 0;
  try {
    ZipEntryReader reader{package_path, kEmbeddingBlocksEntry};
    std::uint64_t position = 0;
    std::vector<std::byte> compressed;
    for (; next < wanted.size(); ++next) {
      const auto& header = wanted[next]->header;
      const std::uint64_t payload_offset = header.offset + svp::blocks::kBlockHeaderSize;
      std::string error;
      if (!reader.skip(payload_offset - position, error)) {
        throw std::runtime_error(error);
      }
      // The traversal already bounded compressed_size by kMaxBlockPayloadBytes
      // for a valid block, so this allocation is bounded the same way.
      compressed.resize(static_cast<std::size_t>(header.compressed_size));
      if (!reader.read_exact(compressed.data(), compressed.size(), error)) {
        throw std::runtime_error(error);
      }
      position = payload_offset + header.compressed_size;
      try {
        const auto payload = svp::blocks::decompress_block_payload(
            compressed.data(), header.compressed_size, header.uncompressed_size);
        visit(header.offset, payload);
      } catch (const std::exception& error) {
        on_failure(header.offset, error.what());
      }
    }
  } catch (const std::exception& error) {
    for (; next < wanted.size(); ++next) {
      on_failure(wanted[next]->header.offset, error.what());
    }
  }
}

std::vector<float> decode_little_endian_float32(std::span<const std::byte> payload) {
  std::vector<float> values(payload.size() / kFloat32Bytes);
  for (std::size_t index = 0; index < values.size(); ++index) {
    std::uint32_t bits = 0;
    for (std::size_t byte = 0; byte < kFloat32Bytes; ++byte) {
      bits |= static_cast<std::uint32_t>(payload[index * kFloat32Bytes + byte]) << (8 * byte);
    }
    values[index] = std::bit_cast<float>(bits);
  }
  return values;
}

std::span<const std::byte> embedding_slot_bytes(std::span<const std::byte> payload,
                                                const svp::blocks::BlockHeaderV1& header,
                                                std::uint32_t slot) {
  const std::size_t width = std::size_t{header.extent_1} * kFloat32Bytes;
  return payload.subspan(slot * width, width);
}

std::map<const EmbeddingRowRecord*, std::vector<float>> read_embedding_row_vectors(
    const std::filesystem::path& package_path, const std::set<const EmbeddingRowRecord*>& rows) {
  EmbeddingBlockEvidence evidence{.traversed = true};
  std::map<std::uint64_t, std::vector<const EmbeddingRowRecord*>> rows_by_offset;
  std::set<std::uint64_t> offsets;
  for (const auto* row : rows) {
    if (!row->block.has_value() || !row->slot.has_value() || !row->vector_digest.has_value()) {
      continue;
    }
    evidence.blocks[row->block->offset] = {.header = *row->block, .valid = true};
    rows_by_offset[row->block->offset].push_back(row);
    offsets.insert(row->block->offset);
  }
  std::map<const EmbeddingRowRecord*, std::vector<float>> vectors;
  read_embedding_block_payloads(
      package_path, evidence, offsets,
      [&](std::uint64_t offset, std::span<const std::byte> payload) {
        for (const auto* row : rows_by_offset[offset]) {
          vectors[row] =
              decode_little_endian_float32(embedding_slot_bytes(payload, *row->block, *row->slot));
        }
      },
      [](std::uint64_t, const std::string&) {});
  return vectors;
}

}  // namespace svp::validation
