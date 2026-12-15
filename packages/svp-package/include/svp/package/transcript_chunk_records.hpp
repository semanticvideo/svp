#pragma once

// Staging of transcript/chunks.jsonl: one record per chunk of the transcript
// chunk policy (transcript_chunk_policy.hpp), in chunk order, planned from
// the staged transcript.

#include "svp/package/transcript_chunk_policy.hpp"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

inline constexpr std::string_view kTranscriptChunksPath = "transcript/chunks.jsonl";
// The staged transcript the policy reads: asr_status and the word stream.
inline constexpr std::string_view kTranscriptMetadataPath = "transcript/transcript.json";
inline constexpr std::string_view kTranscriptWordsPath = "transcript/words.jsonl";

// The staged word stream and the policy's chunks of it.
struct StagedTranscriptChunks {
  // The transcript is completed, so its words were read.
  bool completed = false;
  std::vector<TranscriptChunkWord> words;
  std::vector<TranscriptChunk> chunks;
};

// Plans the chunks of staging_dir's finalized transcript. A blocked
// transcript (asr_status not `ran`) plans zero chunks and reads no words: the
// package carries an empty transcript/chunks.jsonl and validation reports its
// chunk coverage as missing, never as absence (RC2 §16.2.3 rule 3). Throws
// TranscriptChunkPolicyError when the word stream is malformed, and
// std::runtime_error when either file cannot be read.
[[nodiscard]] StagedTranscriptChunks plan_staged_transcript_chunks(
    const std::filesystem::path& staging_dir);

// The record ID of the transcript_chunk embedding that represents a chunk
// (embedding_record_id.hpp).
[[nodiscard]] std::string transcript_chunk_embedding_id(const TranscriptChunk& chunk);

// id, first_word_id, last_word_id, word_count, start_us, end_us, the derived
// start_sec and end_sec strings span records require, chunk_policy_id and
// embedding_ref (transcript-chunk-record.schema.json).
[[nodiscard]] nlohmann::json transcript_chunk_record(const TranscriptChunk& chunk);

// Writes every chunk's record to staging_dir/transcript/chunks.jsonl through a
// temporary file renamed into place; zero chunks write an empty file. Throws
// std::runtime_error, leaving no temporary file and any earlier file
// unchanged, when the file cannot be written.
void write_transcript_chunk_records(const std::filesystem::path& staging_dir,
                                    std::span<const TranscriptChunk> chunks);

}  // namespace svp::package
