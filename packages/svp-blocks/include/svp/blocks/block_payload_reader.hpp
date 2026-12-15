#pragma once

// Decompresses one SVPB block payload (Zstandard, RC2 Section 14.5) front to
// back without ever holding it: its memory is two fixed buffers and the
// Zstandard window, however large the payload is. Use it when a caller needs
// parts of a payload; decompress_block_payload returns a whole one.

#include "svp/blocks/block_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace svp::blocks {

class BlockPayloadReader {
 public:
  // `read_compressed` continues at the payload's first compressed byte and is
  // never asked for more than `compressed_size` bytes in total. Throws
  // std::runtime_error when the decoder cannot be created.
  BlockPayloadReader(std::uint64_t compressed_size, ReadExact read_compressed);
  ~BlockPayloadReader();

  BlockPayloadReader(const BlockPayloadReader&) = delete;
  BlockPayloadReader& operator=(const BlockPayloadReader&) = delete;

  // Fills `output` with the next decompressed bytes, or discards the next
  // `byte_count`. Both throw std::runtime_error when the compressed bytes
  // cannot be read, are not valid Zstandard, or end first.
  void read(std::span<std::byte> output);
  void skip(std::uint64_t byte_count);

  // Compressed bytes of the payload not read yet.
  [[nodiscard]] std::uint64_t unread_compressed_bytes() const noexcept;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace svp::blocks
