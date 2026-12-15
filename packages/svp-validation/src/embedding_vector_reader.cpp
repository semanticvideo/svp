#include "embedding_vector_reader.hpp"

#include "svp/blocks/block_payload_reader.hpp"
#include "zip_entry_reader.hpp"

#include <bit>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <vector>

namespace svp::validation {
namespace {

constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";

}  // namespace

void read_embedding_slots(const std::filesystem::path& package_path,
                          const BlockStreamEvidence& evidence,
                          const std::set<EmbeddingSlot>& slots,
                          const EmbeddingSlotVisitor& visit,
                          const EmbeddingSlotFailure& on_failure) {
  std::vector<EmbeddingSlot> wanted;
  for (const auto& slot : slots) {
    const auto found = evidence.blocks.find(slot.block_offset);
    if (found != evidence.blocks.end() && found->second.valid) {
      wanted.push_back(slot);
    }
  }
  if (wanted.empty()) {
    return;
  }

  std::size_t next = 0;
  try {
    ZipEntryReader entry{package_path, kEmbeddingBlocksEntry};
    std::uint64_t position = 0;
    const auto skip_to = [&](std::uint64_t offset) {
      std::string error;
      if (!entry.skip(offset - position, error)) {
        throw std::runtime_error(error);
      }
      position = offset;
    };
    while (next < wanted.size()) {
      const auto& header = evidence.blocks.at(wanted[next].block_offset).header;
      skip_to(header.offset + svp::blocks::kBlockHeaderSize);
      std::string entry_error;
      const auto read_compressed = [&](std::byte* output, std::size_t count, std::string& error) {
        if (!entry.read_exact(output, count, error)) {
          entry_error = error;
          return false;
        }
        position += count;
        return true;
      };
      const auto in_block = [&] {
        return next < wanted.size() && wanted[next].block_offset == header.offset;
      };
      try {
        svp::blocks::BlockPayloadReader payload{header.compressed_size, read_compressed};
        std::vector<std::byte> vector(std::size_t{header.extent_1} * kFloat32Bytes);
        std::uint64_t slots_read = 0;
        for (; in_block(); ++next) {
          payload.skip((wanted[next].slot - slots_read) * vector.size());
          payload.read(vector);
          slots_read = std::uint64_t{wanted[next].slot} + 1;
          visit(wanted[next], vector);
        }
      } catch (const std::exception& error) {
        for (; in_block(); ++next) {
          on_failure(wanted[next], error.what());
        }
      }
      if (!entry_error.empty()) {
        throw std::runtime_error(entry_error);  // Later blocks cannot be reached.
      }
    }
  } catch (const std::exception& error) {
    for (; next < wanted.size(); ++next) {
      on_failure(wanted[next], error.what());
    }
  }
}

std::vector<float> decode_little_endian_float32(std::span<const std::byte> bytes) {
  std::vector<float> values(bytes.size() / kFloat32Bytes);
  for (std::size_t index = 0; index < values.size(); ++index) {
    std::uint32_t bits = 0;
    for (std::size_t byte = 0; byte < kFloat32Bytes; ++byte) {
      bits |= static_cast<std::uint32_t>(bytes[index * kFloat32Bytes + byte]) << (8 * byte);
    }
    values[index] = std::bit_cast<float>(bits);
  }
  return values;
}

std::map<const EmbeddingRowRecord*, std::vector<float>> read_embedding_row_vectors(
    const std::filesystem::path& package_path, const std::set<const EmbeddingRowRecord*>& rows) {
  BlockStreamEvidence evidence{.traversed = true};
  std::map<EmbeddingSlot, const EmbeddingRowRecord*> row_of_slot;
  std::set<EmbeddingSlot> slots;
  for (const auto* row : rows) {
    if (!row->block.has_value() || !row->slot.has_value() || !row->vector_digest.has_value()) {
      continue;
    }
    // Record validation gives each slot to one row.
    const EmbeddingSlot slot{.block_offset = row->block->offset, .slot = *row->slot};
    evidence.blocks[row->block->offset] = {.header = *row->block, .valid = true};
    row_of_slot.emplace(slot, row);
    slots.insert(slot);
  }
  std::map<const EmbeddingRowRecord*, std::vector<float>> vectors;
  read_embedding_slots(
      package_path, evidence, slots,
      [&](const EmbeddingSlot& slot, std::span<const std::byte> vector) {
        vectors[row_of_slot.at(slot)] = decode_little_endian_float32(vector);
      },
      [](const EmbeddingSlot&, const std::string&) {});
  return vectors;
}

}  // namespace svp::validation
