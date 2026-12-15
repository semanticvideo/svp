#pragma once

// The transcript chunk policy transcript_word_window_v1 (RC2 §16.2.5), shared
// by the builder, which embeds each chunk, and the validator, which recomputes
// the expected chunks from the package's words.
//
// The policy reads only the transcript's asr_status and its word stream in
// canonical order (transcript/words.jsonl). It never reads language, ASR
// execution chunks, sentence breaks, speaker turns, time gaps or worker
// partitions.
//
// Units: every word record that is not attached is one lexical unit, fillers
// and words containing punctuation included. A record attached through
// `attached_to_word_id` belongs to its owner's unit: it follows the owner in
// the stream (RC2 §11.3: attached to the previous word) and into every window,
// and consumes no slot.
//
// Windows: start at the first unit, take up to kTranscriptChunkTargetWords
// units, and advance by kTranscriptChunkStrideWords only while units remain
// uncovered, so a short final window is emitted only when it adds coverage.
// Zero units give zero chunks.

#include <cstddef>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

// Units per chunk: RC2 §16.2 rule 1 ("Chunks target 256 words").
inline constexpr std::size_t kTranscriptChunkTargetWords = 256;
// Units shared by consecutive chunks: RC2 §16.2 rule 2 ("Chunks overlap by 32
// words").
inline constexpr std::size_t kTranscriptChunkOverlapWords = 32;
// Derived, never set on its own: each window starts this many units after the
// previous one, so consecutive windows share exactly the overlap.
inline constexpr std::size_t kTranscriptChunkStrideWords =
    kTranscriptChunkTargetWords - kTranscriptChunkOverlapWords;
static_assert(kTranscriptChunkOverlapWords < kTranscriptChunkTargetWords,
              "the overlap must leave a positive stride");

// The chunk_policy_id of the window, unit and rendering rules above. The word
// stream plus this policy recover a chunk's exact text.
inline constexpr std::string_view kTranscriptChunkPolicyId = "transcript_word_window_v1";

// Chunk ID grammar: kTranscriptChunkIdPrefix + <F> + "_" + <L>, where <F> and
// <L> are first_word_id and last_word_id after kTranscriptWordIdPrefix. A
// boundary word's suffix must be lowercase ASCII letters and digits, so the
// ID is unambiguous.
inline constexpr std::string_view kTranscriptChunkIdPrefix = "chunk_";
inline constexpr std::string_view kTranscriptWordIdPrefix = "word_";

// The transcript writer's asr_status of a transcript whose ASR ran to
// completion; any other status (blocked, planned) is a processing failure and
// never evidence that the transcript is empty.
inline constexpr std::string_view kTranscriptCompletedAsrStatus = "ran";

// One record of the word stream, as the policy reads it.
struct TranscriptChunkWord {
  std::string id;
  // Observed text, rendered as is.
  std::string text;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  std::optional<std::string> attached_to_word_id;
};

struct TranscriptChunk {
  std::string id;
  // Inclusive positions of the chunk's first and last records in the word
  // stream; every record between them belongs to the chunk.
  std::size_t first_record = 0;
  std::size_t last_record = 0;
  // The IDs of the chunk's first and last units (their owning words).
  std::string first_word_id;
  std::string last_word_id;
  // Lexical units in the chunk; attached records are not counted.
  std::size_t word_count = 0;
  // Minimum start and maximum end over every record in the chunk.
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

class TranscriptChunkPolicyError : public std::runtime_error {
 public:
  enum class Kind {
    // asr_status is not kTranscriptCompletedAsrStatus.
    transcript_not_completed,
    // A record has no ID or text, repeats an ID, has an invalid or
    // out-of-order time, is attached to a record that is itself attached or
    // that does not precede it, or is a chunk boundary whose ID is not
    // kTranscriptWordIdPrefix followed by lowercase letters and digits.
    malformed_word,
    // attached_to_word_id names no record in the stream.
    dangling_attachment,
    // A unit's records are not contiguous in the word stream.
    split_unit,
  };

  TranscriptChunkPolicyError(Kind kind, const std::string& message)
      : std::runtime_error(message), kind_(kind) {}

  [[nodiscard]] Kind kind() const noexcept { return kind_; }

 private:
  Kind kind_;
};

// The chunks of a transcript. Throws TranscriptChunkPolicyError when the
// transcript is not completed or its word stream is malformed.
[[nodiscard]] std::vector<TranscriptChunk> plan_transcript_chunks(
    std::string_view asr_status, std::span<const TranscriptChunkWord> words);

// The chunk's text: units joined by one space, each unit's records
// concatenated directly in stream order (attached punctuation included), as
// UTF-8. Model-specific normalization applies after rendering.
[[nodiscard]] std::string render_transcript_chunk_text(
    std::span<const TranscriptChunkWord> words, const TranscriptChunk& chunk);

// The policy's fields of transcript/words.jsonl records, in record order.
// Throws TranscriptChunkPolicyError (malformed_word) when a field is missing
// or has the wrong type.
[[nodiscard]] std::vector<TranscriptChunkWord> transcript_chunk_words_from_records(
    std::span<const nlohmann::json> records);

}  // namespace svp::package
