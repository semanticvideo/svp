#include "svp/blocks/block_payload_reader.hpp"

#include <zstd.h>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace svp::blocks {
namespace {

// How much is read, and how much discarded, at a time. It bounds the buffers
// only; the bytes a caller gets do not depend on it.
constexpr std::size_t kChunkBytes = 64 * 1024;

struct ZstdStreamDeleter {
  void operator()(ZSTD_DStream* stream) const noexcept { ZSTD_freeDStream(stream); }
};

}  // namespace

struct BlockPayloadReader::State {
  ReadExact read_compressed;
  std::uint64_t unread = 0;
  std::unique_ptr<ZSTD_DStream, ZstdStreamDeleter> stream;
  std::array<std::byte, kChunkBytes> compressed;
  std::array<std::byte, kChunkBytes> discarded;
  ZSTD_inBuffer input{};
};

BlockPayloadReader::BlockPayloadReader(std::uint64_t compressed_size, ReadExact read_compressed)
    : state_(std::make_unique<State>()) {
  state_->read_compressed = std::move(read_compressed);
  state_->unread = compressed_size;
  state_->stream.reset(ZSTD_createDStream());
  if (!state_->stream || ZSTD_isError(ZSTD_initDStream(state_->stream.get())) != 0U) {
    throw std::runtime_error("Could not initialize Zstandard decompression.");
  }
  state_->input.src = state_->compressed.data();
}

BlockPayloadReader::~BlockPayloadReader() = default;

void BlockPayloadReader::read(std::span<std::byte> output) {
  ZSTD_outBuffer target{.dst = output.data(), .size = output.size(), .pos = 0};
  while (target.pos < target.size) {
    auto& input = state_->input;
    if (input.pos == input.size && state_->unread > 0) {
      const auto chunk =
          static_cast<std::size_t>(std::min<std::uint64_t>(state_->unread, kChunkBytes));
      std::string error;
      if (!state_->read_compressed(state_->compressed.data(), chunk, error)) {
        throw std::runtime_error(error);
      }
      state_->unread -= chunk;
      input.size = chunk;
      input.pos = 0;
    }
    const auto input_before = input.pos;
    const auto output_before = target.pos;
    const auto result = ZSTD_decompressStream(state_->stream.get(), &target, &input);
    if (ZSTD_isError(result) != 0U) {
      throw std::runtime_error(std::string{"Block payload is not valid Zstandard: "} +
                               ZSTD_getErrorName(result));
    }
    if (input.pos == input_before && target.pos == output_before && state_->unread == 0) {
      throw std::runtime_error("Block payload ended before the requested bytes.");
    }
  }
}

void BlockPayloadReader::skip(std::uint64_t byte_count) {
  while (byte_count > 0) {
    const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(byte_count, kChunkBytes));
    read(std::span{state_->discarded}.first(chunk));
    byte_count -= chunk;
  }
}

std::uint64_t BlockPayloadReader::unread_compressed_bytes() const noexcept {
  return state_->unread;
}

}  // namespace svp::blocks
