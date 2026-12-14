#include "embedding_vector_reader.hpp"

#include "svp/blocks/block_payload.hpp"
#include "zip_entry_reader.hpp"

#include <bit>
#include <exception>
#include <vector>

namespace svp::validation {
namespace {

constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";
// Bytes per stored float32 component (RC2 §16.2: dtype 4, float32).
constexpr std::size_t kFloat32Bytes = 4;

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

}  // namespace svp::validation
