// Where parse_block_stream says the sequence of blocks stopped being certain:
// at the first block whose end neither its own digests nor the header after it
// confirm, or where the traversal stopped.

#include "svp/blocks/block_stream.hpp"
#include "svp/blocks/block_writer.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace svp::blocks;

// Byte offsets within the block header (RC2 §14.5).
constexpr std::size_t kFlagsField = 11;
constexpr std::size_t kCompressedSizeField = 20;
constexpr std::size_t kHeaderDigestField = 108;
constexpr std::size_t kDigestBytes = 32;

constexpr std::size_t kBlocks = 4;
constexpr std::uint32_t kValues = 16;

struct Stream {
  std::vector<std::byte> bytes;
  std::vector<std::uint64_t> offsets;
};

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

Stream make_stream() {
  Stream stream;
  for (std::size_t block = 0; block < kBlocks; ++block) {
    BlockWriteSpec spec;
    spec.block_type = BlockType::embedding;
    spec.extent_0 = 1;
    spec.extent_1 = kValues;
    spec.extent_2 = 1;
    spec.dtype = DType::float32;
    spec.start_frame = UINT64_MAX;
    spec.frame_count = 0;
    spec.start_us = -1;
    spec.end_us = -1;
    const std::vector<std::byte> payload(kValues * sizeof(float),
                                         std::byte{static_cast<unsigned char>(block + 1)});
    stream.offsets.push_back(
        write_block(stream.bytes, spec, payload.data(), payload.size()).block_offset);
  }
  return stream;
}

ParseResult parse(const std::vector<std::byte>& bytes) {
  std::size_t position = 0;
  return parse_block_stream(bytes.size(), {},
                            [&](std::byte* output, std::size_t count, std::string& error) {
                              if (count > bytes.size() - position) {
                                error = "read past the end";
                                return false;
                              }
                              std::memcpy(output, bytes.data() + position, count);
                              position += count;
                              return true;
                            });
}

void add_to_compressed_size(std::byte* header, std::uint64_t amount) {
  std::uint64_t size = 0;
  for (std::size_t byte = 0; byte < sizeof(size); ++byte) {
    size |= std::to_integer<std::uint64_t>(header[kCompressedSizeField + byte]) << (8 * byte);
  }
  size += amount;
  for (std::size_t byte = 0; byte < sizeof(size); ++byte) {
    header[kCompressedSizeField + byte] = static_cast<std::byte>(size >> (8 * byte));
  }
}

void redo_header_digest(std::byte* header) {
  std::memset(header + kHeaderDigestField, 0, kDigestBytes);
  const auto digest = compute_payload_blake3(header, kBlockHeaderSize);
  std::memcpy(header + kHeaderDigestField, digest.data(), digest.size());
}

// Parses the stream after `edit` and requires the sequence to be lost at
// `expected`, and an issue whenever the stream was changed.
void check(const std::string& name, const std::function<void(Stream&)>& edit,
           const std::function<std::optional<std::uint64_t>(const Stream&)>& expected) {
  Stream stream = make_stream();
  const auto untouched = stream.bytes;
  const auto lost_at = expected(stream);
  edit(stream);
  const auto result = parse(stream.bytes);
  require(result.sequence_lost_at == lost_at, name);
  require(result.issues.empty() == (stream.bytes == untouched), name + ": issues");
}

std::optional<std::uint64_t> nowhere(const Stream&) { return std::nullopt; }
std::optional<std::uint64_t> second_block(const Stream& stream) { return stream.offsets.at(1); }

void test_followed_sequences() {
  check("an intact stream", [](Stream&) {}, nowhere);
  check("a damaged payload before an intact header",
        [](Stream& stream) { stream.bytes.at(stream.offsets.at(1) + kBlockHeaderSize) ^= std::byte{1}; },
        nowhere);
  check("a damaged header before an intact header",
        [](Stream& stream) { stream.bytes.at(stream.offsets.at(1) + kFlagsField) ^= std::byte{1}; },
        nowhere);
}

void test_lost_sequences() {
  // Larger than the stream, so the traversal stops there.
  check("a size past the end",
        [](Stream& stream) {
          add_to_compressed_size(stream.bytes.data() + stream.offsets.at(1), stream.bytes.size());
        },
        second_block);
  // The traversal goes on from a place where no block starts.
  check("a size that is off by one",
        [](Stream& stream) {
          add_to_compressed_size(stream.bytes.data() + stream.offsets.at(1), 1);
        },
        second_block);
  check("a wrong size under a digest that was redone",
        [](Stream& stream) {
          auto* header = stream.bytes.data() + stream.offsets.at(1);
          add_to_compressed_size(header, 1);
          redo_header_digest(header);
        },
        second_block);
  // The block swallows every later one and ends exactly with the stream.
  check("a size that reaches the end",
        [](Stream& stream) {
          add_to_compressed_size(stream.bytes.data() + stream.offsets.at(1),
                                 stream.bytes.size() - stream.offsets.at(2));
        },
        second_block);
  check("a stream cut inside its last block",
        [](Stream& stream) { stream.bytes.pop_back(); },
        [](const Stream& stream) { return std::optional{stream.offsets.back()}; });
  check("bytes after the last block",
        [](Stream& stream) { stream.bytes.push_back(std::byte{0}); },
        [](const Stream& stream) { return std::optional<std::uint64_t>{stream.bytes.size()}; });
}

}  // namespace

int main() {
  try {
    test_followed_sequences();
    test_lost_sequences();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
