#pragma once

#include "export_test_support.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace export_test {

// Values the synthetic SVPI holds, so tests can check the export against
// what was written rather than against itself.
struct SvpiFixtureFacts {
  std::vector<std::uint16_t> depth_block_0;
  std::vector<std::uint16_t> depth_block_1;
  // The embedding stream's vectors, in its block order.
  std::vector<float> transcript_chunk_vector;
  std::vector<float> shot_keyframe_vector;
  // The spoken interval the transcript chunk's block carries.
  std::int64_t transcript_start_us = 0;
  std::int64_t transcript_end_us = 0;
  std::uint64_t depth_block_1_offset = 0;
  std::string crop_bytes;
  std::string extension_bytes;
};

struct SvpiFixture {
  std::vector<ZipEntrySpec> entries;
  SvpiFixtureFacts facts;
};

// An SVPI that passes validate_svpi_package and holds every representation
// the export handles: JSONL layers with references to resolve, JSON
// documents, SVPB depth and embedding streams, an empty mask stream, an
// evidence crop image, the SQLite index, and an unknown extension file. Its
// completed transcript's one chunk and its one shot have the embeddings RC2
// requires, written and indexed by the shared package writers.
[[nodiscard]] SvpiFixture make_svpi_fixture();

[[nodiscard]] const std::string& entry_content(
    const std::vector<ZipEntrySpec>& entries, std::string_view name);
void set_entry(std::vector<ZipEntrySpec>& entries, std::string_view name,
               std::string content);
void add_entry(std::vector<ZipEntrySpec>& entries, std::string name,
               std::string content);

}  // namespace export_test
