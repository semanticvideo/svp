// RC2 §14.3, §14.4, §17.3 and §17.6: every depth and mask index record names a
// real block and carries the locators, sizes and digests of its header, even
// when the index manifest commits to the changed records.

#include "embedding_test_package.hpp"

#include "svp/blocks/block_writer.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::validation;
using namespace svp::validation::test;
using Json = nlohmann::json;

constexpr std::uint32_t kWidth = 8;
constexpr std::uint32_t kHeight = 4;
constexpr std::int64_t kFrameUs = 40'000;

struct SpatialLayer {
  std::string index_entry;
  std::string blocks_entry;
  svp::blocks::BlockType block_type;
  svp::blocks::DType dtype;
  std::size_t payload_bytes;
  std::string id_prefix;
};

const std::array<SpatialLayer, 2>& layers() {
  static const std::array<SpatialLayer, 2> value{{
      {std::string(svp::package::kDepthIndexRecordPath), "spatial/depth.blocks.svpdz",
       svp::blocks::BlockType::depth, svp::blocks::DType::uint16,
       std::size_t{kWidth} * kHeight * sizeof(std::uint16_t), "depth_"},
      {std::string(svp::package::kMaskIndexRecordPath), "spatial/masks.blocks.svpmz",
       svp::blocks::BlockType::mask, svp::blocks::DType::bitpacked_lsb_first,
       std::size_t{kWidth} * kHeight / 8, "mask_"},
  }};
  return value;
}

std::string hex(const std::array<std::uint8_t, 32>& digest) {
  std::string text;
  for (const std::uint8_t byte : digest) {
    text += "0123456789abcdef"[byte >> 4U];
    text += "0123456789abcdef"[byte & 0x0FU];
  }
  return text;
}

// Two blocks, and three records of which the last two share the second block.
void write_layer(const fs::path& staging, const SpatialLayer& layer) {
  std::vector<std::byte> stream;
  std::vector<Json> records;
  for (std::uint64_t frame = 0; frame < 2; ++frame) {
    svp::blocks::BlockWriteSpec spec;
    spec.block_type = layer.block_type;
    spec.extent_0 = kWidth;
    spec.extent_1 = kHeight;
    spec.extent_2 = 1;
    spec.dtype = layer.dtype;
    spec.start_frame = frame;
    spec.frame_count = 1;
    spec.start_us = static_cast<std::int64_t>(frame) * kFrameUs;
    spec.end_us = spec.start_us + kFrameUs;
    const std::vector<std::byte> payload(layer.payload_bytes,
                                         std::byte{static_cast<unsigned char>(frame + 1)});
    const auto block = svp::blocks::write_block(stream, spec, payload.data(), payload.size());
    records.push_back({{"block_file", layer.blocks_entry},
                       {"block_offset", block.block_offset},
                       {"block_length", block.block_length},
                       {"payload_offset", block.payload_offset},
                       {"uncompressed_size", block.uncompressed_size},
                       {"compressed_size", block.compressed_size},
                       {"payload_blake3", hex(block.payload_blake3)},
                       {"block_blake3", hex(block.header_blake3)}});
  }
  records.push_back(records.back());
  for (std::size_t index = 0; index < records.size(); ++index) {
    records[index]["id"] = layer.id_prefix + std::to_string(index + 1);
  }
  std::ofstream(staging / layer.blocks_entry, std::ios::binary | std::ios::trunc)
      .write(reinterpret_cast<const char*>(stream.data()),
             static_cast<std::streamsize>(stream.size()));
  write_jsonl(staging / layer.index_entry, records);
}

void write_layers(const fs::path& staging) {
  for (const SpatialLayer& layer : layers()) write_layer(staging, layer);
}

// Makes the index manifest commit to the block index records as they are now,
// as a package whose builder wrote the records that way would.
void commit_to_records(const fs::path& staging) {
  std::vector<Json> records;
  for (const std::string_view entry : svp::package::kBlockIndexRecordPaths) {
    const auto layer = read_jsonl(staging / entry);
    records.insert(records.end(), layer.begin(), layer.end());
  }
  const std::string bytes = svp::package::canonical_binary_blocks_manifest(records);
  const auto path = staging / "index" / "index_manifest.json";
  std::ifstream input(path);
  Json manifest = Json::parse(input);
  input.close();
  manifest["created_from"]["binary_blocks_manifest_blake3"] =
      "blake3:" + hex(svp::blocks::compute_payload_blake3(
                      reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()));
  std::ofstream(path, std::ios::trunc) << manifest.dump(2);
}

// The spatial and manifest findings of the package after `edit` changed every
// record of `layer`.
std::vector<ValidationFinding> findings_after(const std::string& name, const SpatialLayer& layer,
                                              const std::function<void(std::vector<Json>&)>& edit) {
  const auto report = build_and_validate(
      name, {.rows = complete_rows(),
             .edit_staging = write_layers,
             .edit_after_index = [&](const fs::path& staging) {
               auto records = read_jsonl(staging / layer.index_entry);
               edit(records);
               write_jsonl(staging / layer.index_entry, records);
               commit_to_records(staging);
             }});
  std::vector<ValidationFinding> findings;
  std::copy_if(report.errors.begin(), report.errors.end(), std::back_inserter(findings),
               [](const ValidationFinding& finding) {
                 return finding.path.starts_with("/spatial/") ||
                        finding.code == kCodeIndexManifestInvalid;
               });
  return findings;
}

void test_records_that_equal_their_headers_are_valid() {
  for (const SpatialLayer& layer : layers()) {
    require(findings_after("spatial-valid", layer, [](std::vector<Json>&) {}).empty(),
            layer.index_entry + " records that share and equal their blocks have no finding");
  }
}

void test_every_committed_field_is_compared() {
  struct Change {
    std::string field;
    std::function<void(Json&)> edit;
  };
  const auto add_one = [](const std::string& field) {
    return Change{field, [field](Json& record) {
                    record[field] = record.at(field).get<std::uint64_t>() + 1;
                  }};
  };
  const auto other_digest = [](const std::string& field) {
    return Change{field, [field](Json& record) { record[field] = std::string(64, '0'); }};
  };
  const std::vector<Change> changes{
      add_one("block_offset"),
      add_one("block_length"),
      add_one("payload_offset"),
      add_one("uncompressed_size"),
      add_one("compressed_size"),
      other_digest("payload_blake3"),
      other_digest("block_blake3"),
      {"block_file", [](Json& record) { record["block_file"] = "spatial/other.blocks"; }},
      // Right for the first block only (§17.3).
      {"payload_offset",
       [](Json& record) { record["payload_offset"] = svp::blocks::kBlockHeaderSize; }},
  };
  for (const SpatialLayer& layer : layers()) {
    for (const Change& change : changes) {
      const auto findings =
          findings_after("spatial-" + change.field, layer, [&](std::vector<Json>& records) {
            for (Json& record : records) change.edit(record);
          });
      require(findings.size() == 1 && findings.front().code == kCodeIndexManifestInvalid &&
                  findings.front().path.starts_with("/" + layer.index_entry + ":"),
              layer.index_entry + " with another " + change.field +
                  " than its block is one finding");
    }
  }
}

// The manifest findings at records once the block at `broken` (counted among
// the layer's blocks) ends the traversal, with the first record's offset
// moved by `first_offset_change`.
std::vector<ValidationFinding> record_findings_beside_broken_block(
    const SpatialLayer& layer, std::size_t broken, std::uint64_t first_offset_change) {
  const auto report = build_and_validate(
      "spatial-broken", {.rows = complete_rows(),
                         .edit_staging = write_layers,
                         .edit_after_index = [&](const fs::path& staging) {
                           auto records = read_jsonl(staging / layer.index_entry);
                           break_block(staging / layer.blocks_entry,
                                       records.at(broken).at("block_offset"));
                           auto& offset = records.front()["block_offset"];
                           offset = offset.get<std::uint64_t>() + first_offset_change;
                           write_jsonl(staging / layer.index_entry, records);
                           commit_to_records(staging);
                         }});
  require(std::any_of(report.errors.begin(), report.errors.end(),
                      [&](const ValidationFinding& finding) {
                        return finding.code == kCodeInvalidBlockHeader &&
                               finding.path.starts_with("/" + layer.blocks_entry + "@");
                      }),
          layer.blocks_entry + " has a finding for its broken block");
  std::vector<ValidationFinding> findings;
  std::copy_if(report.errors.begin(), report.errors.end(), std::back_inserter(findings),
               [](const ValidationFinding& finding) {
                 return finding.code == kCodeIndexManifestInvalid;
               });
  return findings;
}

// RC2 §23.6: the broken block is the defect, not the records of blocks the
// traversal could not reach because of it.
void test_records_after_a_broken_block_are_not_blamed() {
  for (const SpatialLayer& layer : layers()) {
    require(record_findings_beside_broken_block(layer, 0, 0).empty(),
            layer.index_entry + " records of blocks after a broken one have no finding");
    require(record_findings_beside_broken_block(layer, 1, 1).size() == 1,
            layer.index_entry + " record that names no block before a broken one has a finding");
  }
}

}  // namespace

int main() {
  try {
    test_records_that_equal_their_headers_are_valid();
    test_every_committed_field_is_compared();
    test_records_after_a_broken_block_are_not_blamed();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
