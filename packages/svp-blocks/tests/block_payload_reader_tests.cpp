// BlockPayloadReader gives the bytes decompress_block_payload gives, in any
// split, and reads no more of the block than it has to.

#include "svp/blocks/block_payload.hpp"
#include "svp/blocks/block_payload_reader.hpp"
#include "svp/blocks/block_writer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace svp::blocks;

void require(bool condition, const std::string& what) {
  if (!condition) {
    throw std::runtime_error("requirement failed: " + what);
  }
}

// Reads from `bytes` and counts what it gave.
struct Source {
  std::vector<std::byte> bytes;
  std::size_t position = 0;

  ReadExact reader() {
    return [this](std::byte* output, std::size_t count, std::string& error) {
      if (count > bytes.size() - position) {
        error = "read past the end";
        return false;
      }
      std::memcpy(output, bytes.data() + position, count);
      position += count;
      return true;
    };
  }
};

// Bytes that do not compress, so the compressed payload spans many reads.
std::vector<std::byte> noise(std::size_t size) {
  std::mt19937 generator(11);
  std::vector<std::byte> bytes(size);
  std::generate(bytes.begin(), bytes.end(),
                [&] { return static_cast<std::byte>(generator() & 0xFFU); });
  return bytes;
}

bool throws(const auto& action) {
  try {
    action();
  } catch (const std::runtime_error&) {
    return true;
  }
  return false;
}

void test_reads_and_skips_give_the_payload() {
  const auto payload = noise(1'000'003);
  Source source{zstd_compress(payload.data(), payload.size())};
  require(decompress_block_payload(source.bytes.data(), source.bytes.size(), payload.size()) ==
              payload,
          "the payload decompresses whole");
  BlockPayloadReader reader(source.bytes.size(), source.reader());
  std::uint64_t position = 0;
  for (const std::size_t size : {1, 4'096, 70'000, 300'000}) {
    std::vector<std::byte> part(size);
    reader.read(part);
    require(std::equal(part.begin(), part.end(), payload.begin() + static_cast<std::ptrdiff_t>(position)),
            "a part read is the same part of the payload");
    reader.skip(size + 1);
    position += 2 * size + 1;
  }
  std::vector<std::byte> rest(payload.size() - position);
  reader.read(rest);
  require(std::equal(rest.begin(), rest.end(), payload.end() - static_cast<std::ptrdiff_t>(rest.size())),
          "the rest of the payload follows");
  std::byte past{};
  require(throws([&] { reader.read({&past, 1}); }), "nothing follows the payload's last byte");
}

void test_an_early_part_leaves_the_rest_unread() {
  const auto payload = noise(4'000'000);
  Source source{zstd_compress(payload.data(), payload.size())};
  BlockPayloadReader reader(source.bytes.size(), source.reader());
  std::vector<std::byte> first(16);
  reader.read(first);
  require(source.position < source.bytes.size() &&
              reader.unread_compressed_bytes() == source.bytes.size() - source.position,
          "only the compressed bytes that hold the part are read");
}

void test_bad_payloads_throw() {
  std::vector<std::byte> output(1'000);
  Source garbage{noise(1'000)};
  BlockPayloadReader invalid(garbage.bytes.size(), garbage.reader());
  require(throws([&] { invalid.read(output); }), "bytes that are not Zstandard throw");

  const auto payload = noise(1'000'000);
  Source cut{zstd_compress(payload.data(), payload.size())};
  cut.bytes.resize(cut.bytes.size() / 2);
  BlockPayloadReader truncated(cut.bytes.size(), cut.reader());
  require(throws([&] { truncated.skip(payload.size()); }), "a truncated payload throws");
}

}  // namespace

int main() {
  try {
    test_reads_and_skips_give_the_payload();
    test_an_early_part_leaves_the_rest_unread();
    test_bad_payloads_throw();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
