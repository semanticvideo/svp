#pragma once

// Staging of transcript/chunks.jsonl: one record per chunk of the transcript
// chunk policy (transcript_chunk_policy.hpp), in chunk order.

#include "svp/package/transcript_chunk_policy.hpp"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <span>
#include <string>
#include <string_view>

namespace svp::package {

inline constexpr std::string_view kTranscriptChunksPath = "transcript/chunks.jsonl";

// The record ID of the transcript_chunk embedding that represents a chunk
// (embedding_record_id.hpp).
[[nodiscard]] std::string transcript_chunk_embedding_id(const TranscriptChunk& chunk);

// id, first_word_id, last_word_id, word_count, start_us, end_us, the derived
// start_sec and end_sec strings span records require, chunk_policy_id and
// embedding_ref (transcript-chunk-record.schema.json).
[[nodiscard]] nlohmann::json transcript_chunk_record(const TranscriptChunk& chunk);

// Writes every chunk's record to staging_dir/transcript/chunks.jsonl through a
// temporary file renamed into place; zero chunks write an empty file. Throws
// std::runtime_error when the file cannot be written.
void write_transcript_chunk_records(const std::filesystem::path& staging_dir,
                                    std::span<const TranscriptChunk> chunks);

}  // namespace svp::package
