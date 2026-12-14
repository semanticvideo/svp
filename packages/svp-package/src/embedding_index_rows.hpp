#pragma once

// The searchable embedding rows of the staging index (RC2 §16.2.5 item 9,
// §17.2, §17.3), derived from what the package writers committed:
// transcript/chunks.jsonl, embeddings/embedding_sets.json,
// embeddings/embeddings.index.jsonl and the embedding block stream.
//
// - objects and temporal_spans: one row per transcript chunk (object_type
//   transcript_chunk) and one per embedding record of every category
//   (object_type embedding, keyed by the record ID).
// - binary_blocks: one row per embedding block, keyed by the owning record's
//   ID, with locators, extents, dtype and digests from the verified header.
// - vector_index: one row per record whose set has the table's declared
//   dimension, holding the decoded little-endian float32 vector. Its rowid is
//   the record's 1-based position among those records in the index file's
//   canonical order, so it never depends on worker count, completion order
//   or package offsets.
//
// Times: an interval kind uses the record's start_us and end_us; a point kind
// uses its sample_time_us for both.

#include <cstddef>
#include <filesystem>

struct sqlite3;

namespace svp::package {

struct EmbeddingIndexRowCounts {
  std::size_t chunk_rows = 0;
  std::size_t embedding_rows = 0;
  std::size_t vector_rows = 0;
  std::size_t block_rows = 0;
};

// Writes the rows into `database`, which already has the index tables and the
// registered vector module. Throws std::runtime_error when a committed record
// is malformed, references an unknown set or kind, does not match its
// verified block header, or a row cannot be written: every one of these rows
// is required, so a failure fails the index.
EmbeddingIndexRowCounts write_embedding_index_rows(sqlite3& database,
                                                   const std::filesystem::path& staging_dir);

}  // namespace svp::package
