#include "spatial_block_rows.hpp"

#include "binary_block_rows.hpp"
#include "index_record_fields.hpp"
#include "staged_jsonl_reader.hpp"
#include "verified_block_stream.hpp"
#include "svp/package/binary_blocks_manifest.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace svp::package {
namespace {

struct SpatialBlockLayer {
  std::string_view index_path;
  std::string_view block_file;
  svp::blocks::BlockType block_type;
  // RC2 §17.3 binary_blocks.block_type.
  std::string_view block_type_name;
};

constexpr std::array<SpatialBlockLayer, 2> kSpatialBlockLayers{{
    {kDepthIndexRecordPath, "spatial/depth.blocks.svpdz", svp::blocks::BlockType::depth, "depth"},
    {kMaskIndexRecordPath, "spatial/masks.blocks.svpmz", svp::blocks::BlockType::mask, "mask"},
}};

// RC2 §14.5: the header time of a block that is not time-bound.
constexpr std::int64_t kNotTimeBound = -1;

std::optional<std::int64_t> header_time(std::int64_t value) {
  return value == kNotTimeBound ? std::nullopt : std::optional(value);
}

}  // namespace

std::size_t write_spatial_block_rows(sqlite3& database, const std::filesystem::path& staging_dir) {
  BinaryBlockRows rows(database);
  std::size_t written = 0;
  for (const SpatialBlockLayer& layer : kSpatialBlockLayers) {
    const auto records = read_staged_jsonl(staging_dir / layer.index_path);
    if (records.empty()) {
      continue;
    }
    VerifiedBlockStream stream(staging_dir / layer.block_file, layer.block_type);
    // block_offset -> (smallest referencing record ID, verified header).
    std::map<std::uint64_t, std::pair<std::string, const svp::blocks::BlockHeaderV1*>> blocks;
    for (const nlohmann::json& record : records) {
      const std::string& id =
          require_record_string(record, "id", std::string(layer.index_path) + " record");
      const std::string name = std::string(layer.index_path) + " record '" + id + "'";
      if (require_record_string(record, "block_file", name) != layer.block_file) {
        fail_index_record(name, "references a block file other than " + std::string(layer.block_file));
      }
      const svp::blocks::BlockHeaderV1& header = stream.header_for(record, name);
      const auto [entry, inserted] = blocks.try_emplace(header.offset, id, &header);
      if (!inserted && id < entry->second.first) {
        entry->second.first = id;
      }
    }
    for (const auto& [offset, block] : blocks) {
      const svp::blocks::BlockHeaderV1& header = *block.second;
      rows.add(block.first, layer.block_type_name, layer.block_file, header,
               {.start_us = header_time(header.start_us), .end_us = header_time(header.end_us)});
      ++written;
    }
  }
  return written;
}

}  // namespace svp::package
