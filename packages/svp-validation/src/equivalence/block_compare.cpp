#include "equivalence/block_compare.hpp"

#include "equivalence/block_payload_rules.hpp"
#include "equivalence/equivalence_profile.hpp"

#include "svp/blocks/block_payload.hpp"

#include <cstring>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace svp::validation::equivalence {
namespace {

constexpr std::string_view kLayer = "block_stream";

svp::blocks::ParseResult parse_stream(const std::string& bytes,
                                      svp::blocks::BlockType block_type) {
  svp::blocks::ParseOptions options;
  options.required_block_type = block_type;
  options.allow_empty = true;
  std::size_t position = 0;
  return svp::blocks::parse_block_stream(
      bytes.size(), options,
      [&](std::byte* output, std::size_t byte_count, std::string& error_message) {
        if (byte_count > bytes.size() - position) {
          error_message = "block stream ended before the declared block range";
          return false;
        }
        std::memcpy(output, bytes.data() + position, byte_count);
        position += byte_count;
        return true;
      });
}

// Header fields that define block structure. Hashes are excluded: the
// payload hash is decided by the decoded payload rule, and the header hash
// covers the payload hash. With `derived_locators`, the header fields that
// are derived locators of embedding blocks (Section 17.5) are excluded too.
std::optional<std::string> first_structural_difference(const svp::blocks::BlockHeaderV1& left,
                                                       const svp::blocks::BlockHeaderV1& right,
                                                       bool derived_locators = false) {
  const std::pair<std::string_view, bool> fields[] = {
      {"block_offset", left.offset == right.offset},
      {"version", left.version == right.version},
      {"header_size", left.header_size == right.header_size},
      {"block_type", left.block_type == right.block_type},
      {"compression", left.compression == right.compression},
      {"endian", left.endian == right.endian},
      {"flags", left.flags == right.flags},
      {"uncompressed_size", left.uncompressed_size == right.uncompressed_size},
      {"compressed_size", left.compressed_size == right.compressed_size},
      {"extent_0", left.extent_0 == right.extent_0},
      {"extent_1", left.extent_1 == right.extent_1},
      {"extent_2", left.extent_2 == right.extent_2},
      {"dtype", left.dtype == right.dtype},
      {"start_frame", left.start_frame == right.start_frame},
      {"frame_count", left.frame_count == right.frame_count},
      {"start_us", left.start_us == right.start_us},
      {"end_us", left.end_us == right.end_us},
  };
  for (const auto& [name, equal] : fields) {
    if (!equal && !(derived_locators && find_embedding_derived_field(name) != nullptr)) {
      return std::string{name};
    }
  }
  return std::nullopt;
}

void add_stream_finding(std::string_view entry,
                        std::string rule,
                        std::string location,
                        std::string detail,
                        EquivalenceLedger& ledger) {
  ledger.add(EquivalenceFinding{
      .outcome = EquivalenceOutcome::not_equivalent,
      .entry = std::string{entry},
      .layer = std::string{kLayer},
      .rule = std::move(rule),
      .location = std::move(location),
      .detail = std::move(detail),
  });
}

std::span<const std::byte> payload_of(const std::string& bytes,
                                      const svp::blocks::BlockHeaderV1& header) {
  return {reinterpret_cast<const std::byte*>(bytes.data()) + header.offset +
              header.header_size,
          static_cast<std::size_t>(header.compressed_size)};
}

bool streams_readable(std::string_view entry,
                      const svp::blocks::ParseResult& left,
                      const svp::blocks::ParseResult& right,
                      EquivalenceLedger& ledger) {
  for (const auto* parsed : {&left, &right}) {
    if (!parsed->issues.empty()) {
      const auto& issue = parsed->issues.front();
      add_stream_finding(entry, "block_stream_readable",
                         "@" + std::to_string(issue.offset),
                         std::string{parsed == &left ? "left" : "right"} +
                             " block stream is not decodable: " + issue.message,
                         ledger);
      return false;
    }
  }
  return true;
}

std::map<std::uint64_t, const svp::blocks::BlockHeaderV1*> blocks_by_offset(
    const svp::blocks::ParseResult& parsed) {
  std::map<std::uint64_t, const svp::blocks::BlockHeaderV1*> blocks;
  for (const auto& header : parsed.blocks) {
    blocks.emplace(header.offset, &header);
  }
  return blocks;
}

// Two blocks whose headers matched: a non-finite embedding vector is never
// equivalent. Otherwise identical payload bytes need nothing, identical
// decoded payloads are canonicalization only, and anything else is decided
// by the block type's decoded payload rule.
void compare_block_payloads(const BlockPairContext& context,
                            const std::string& left_bytes,
                            const svp::blocks::BlockHeaderV1& left_header,
                            const std::string& right_bytes,
                            const svp::blocks::BlockHeaderV1& right_header,
                            EquivalenceLedger& ledger) {
  const bool identical_payloads = left_header.payload_blake3 == right_header.payload_blake3;
  if (identical_payloads &&
      static_cast<svp::blocks::BlockType>(left_header.block_type) !=
          svp::blocks::BlockType::embedding) {
    return;
  }
  try {
    const auto left_payload = payload_of(left_bytes, left_header);
    const auto right_payload = payload_of(right_bytes, right_header);
    const auto left_decoded = svp::blocks::decompress_block_payload(
        left_payload.data(), left_payload.size(), left_header.uncompressed_size);
    const auto right_decoded = svp::blocks::decompress_block_payload(
        right_payload.data(), right_payload.size(), right_header.uncompressed_size);
    if (add_non_finite_embedding_finding(context, left_header, left_decoded, right_decoded,
                                         ledger) ||
        identical_payloads) {
      return;
    }
    if (left_decoded == right_decoded) {
      ledger.add(EquivalenceFinding{
          .outcome = EquivalenceOutcome::canonicalization_only,
          .entry = context.entry,
          .layer = std::string{kLayer},
          .rule = "block_payload_decoded_identical",
          .location = context.location,
          .detail = "Compressed payload bytes differ; decoded payload is identical.",
      });
      return;
    }
    compare_decoded_block_payloads(context, left_header, left_decoded, right_decoded, ledger);
  } catch (const std::exception& error) {
    ledger.mark_outcome(context.source_key, EquivalenceOutcome::not_equivalent);
    add_stream_finding(context.entry, "block_payload_decodable", context.location, error.what(),
                       ledger);
  }
}

}  // namespace

void compare_block_stream_entry(std::string_view entry,
                                svp::blocks::BlockType block_type,
                                const std::string& left_bytes,
                                const std::string& right_bytes,
                                EquivalenceLedger& ledger) {
  const auto left = parse_stream(left_bytes, block_type);
  const auto right = parse_stream(right_bytes, block_type);
  if (!streams_readable(entry, left, right, ledger)) {
    return;
  }
  if (left.blocks.size() != right.blocks.size()) {
    add_stream_finding(entry, "block_count", "",
                       "left has " + std::to_string(left.blocks.size()) +
                           " blocks, right has " + std::to_string(right.blocks.size()),
                       ledger);
    return;
  }

  for (std::size_t index = 0; index < left.blocks.size(); ++index) {
    const auto& left_header = left.blocks[index];
    const auto& right_header = right.blocks[index];
    const BlockPairContext context{
        .entry = std::string{entry},
        .location = "block " + std::to_string(index) + " @" +
                    std::to_string(left_header.offset),
        .source_key = block_source_key(std::string{entry}, left_header.offset),
    };
    ledger.mark_compared(context.source_key);

    if (const auto field = first_structural_difference(left_header, right_header)) {
      ledger.mark_outcome(context.source_key, EquivalenceOutcome::not_equivalent);
      add_stream_finding(entry, "block_structure." + *field, context.location,
                         "block header field differs; block structure is exact-governed",
                         ledger);
      continue;
    }
    compare_block_payloads(context, left_bytes, left_header, right_bytes, right_header,
                           ledger);
  }
}

void compare_paired_embedding_block_streams(std::string_view entry,
                                            const std::string& left_bytes,
                                            const std::string& right_bytes,
                                            const EmbeddingPairing& pairing,
                                            EquivalenceLedger& ledger) {
  const auto left = parse_stream(left_bytes, svp::blocks::BlockType::embedding);
  const auto right = parse_stream(right_bytes, svp::blocks::BlockType::embedding);
  if (!streams_readable(entry, left, right, ledger)) {
    return;
  }
  const auto left_blocks = blocks_by_offset(left);
  const auto right_blocks = blocks_by_offset(right);

  for (const auto& pair : pairing.pairs()) {
    const BlockPairContext context{
        .entry = std::string{entry},
        .location = "embedding " + render_pair_key(pair.key),
        .source_key = pair_source_key(pair.key),
    };
    ledger.mark_compared(context.source_key);
    const auto left_block = left_blocks.find(pair.left.block_offset);
    const auto right_block = right_blocks.find(pair.right.block_offset);
    if (left_block == left_blocks.end() || right_block == right_blocks.end()) {
      ledger.mark_outcome(context.source_key, EquivalenceOutcome::not_equivalent);
      add_stream_finding(entry, "embedding_block_located", context.location,
                         std::string{left_block == left_blocks.end() ? "left" : "right"} +
                             " record's block_offset does not start a block",
                         ledger);
      continue;
    }
    const auto& left_header = *left_block->second;
    const auto& right_header = *right_block->second;
    if (const auto field =
            first_structural_difference(left_header, right_header, /*derived_locators=*/true)) {
      ledger.mark_outcome(context.source_key, EquivalenceOutcome::not_equivalent);
      add_stream_finding(entry, "block_structure." + *field, context.location,
                         "block header field differs; block structure is exact-governed",
                         ledger);
      continue;
    }
    compare_block_payloads(context, left_bytes, left_header, right_bytes, right_header,
                           ledger);
  }

  for (const auto& unpaired : pairing.unpaired()) {
    ledger.add(missing_mapping_finding(entry, kLayer, "embedding " + render_pair_key(unpaired.key),
                                       unpaired.present_in));
  }
  for (const auto& [blocks, side, name] :
       {std::tuple{&left_blocks, PairSide::left, "left"},
        std::tuple{&right_blocks, PairSide::right, "right"}}) {
    for (const auto& [offset, header] : *blocks) {
      if (!pairing.owns_block(side, offset)) {
        add_stream_finding(entry, "embedding_block_owner", "@" + std::to_string(offset),
                           std::string{name} +
                               " block has no embedding record, so it cannot be paired",
                           ledger);
      }
    }
  }
}

}  // namespace svp::validation::equivalence
