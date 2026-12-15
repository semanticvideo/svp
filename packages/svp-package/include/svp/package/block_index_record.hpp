#pragma once

// A block index record (spatial/depth.index.jsonl, spatial/masks.index.jsonl
// or embeddings/embeddings.index.jsonl) against the verified header of the
// block it references: the one comparison behind the index the builder writes
// and the records the validator accepts (RC2 §16.2.1, §17.3, §17.6 item 2).

#include "svp/blocks/block_stream.hpp"

#include <nlohmann/json.hpp>

namespace svp::package {

struct BlockRecordAgreement {
  // block_offset, block_length, payload_offset, uncompressed_size and
  // compressed_size are the block's.
  bool locators = false;
  // payload_blake3 and block_blake3 are the header's two digests, written as
  // 64 lowercase hexadecimal characters.
  bool digests = false;
};

// A field that is missing or has the wrong type does not agree. Which file
// the record must name in block_file is the caller's to check.
[[nodiscard]] BlockRecordAgreement compare_block_record(const nlohmann::json& record,
                                                        const svp::blocks::BlockHeaderV1& header);

}  // namespace svp::package
