#include "svp/package/transcript_chunk_records.hpp"

#include "svp/package/embedding_record_id.hpp"

#include "svp/media/canonical_timing.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace svp::package {
namespace {

constexpr std::string_view kTemporarySuffix = ".tmp";
constexpr std::string_view kAsrStatusField = "asr_status";

std::ifstream open_staged(const std::filesystem::path& staging_dir, std::string_view entry) {
  std::ifstream in(staging_dir / entry, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot read " + std::string(entry));
  }
  return in;
}

std::string staged_asr_status(const std::filesystem::path& staging_dir) {
  std::ifstream in = open_staged(staging_dir, kTranscriptMetadataPath);
  const nlohmann::json transcript = nlohmann::json::parse(in, nullptr, false);
  if (!transcript.is_object()) {
    throw std::runtime_error(std::string(kTranscriptMetadataPath) + " is not a JSON object");
  }
  const auto status = transcript.find(kAsrStatusField);
  return status != transcript.end() && status->is_string() ? status->get<std::string>()
                                                           : std::string();
}

std::vector<nlohmann::json> staged_word_records(const std::filesystem::path& staging_dir) {
  std::ifstream in = open_staged(staging_dir, kTranscriptWordsPath);
  std::vector<nlohmann::json> records;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw TranscriptChunkPolicyError(
          TranscriptChunkPolicyError::Kind::malformed_word,
          std::string(kTranscriptWordsPath) + " line " + std::to_string(records.size() + 1) +
              " is not a record");
    }
    records.push_back(std::move(record));
  }
  if (in.bad()) {
    throw std::runtime_error("cannot read " + std::string(kTranscriptWordsPath));
  }
  return records;
}

}  // namespace

StagedTranscriptChunks plan_staged_transcript_chunks(const std::filesystem::path& staging_dir) {
  const std::string asr_status = staged_asr_status(staging_dir);
  StagedTranscriptChunks staged;
  // A blocked transcript stages zero chunks; validation reports its chunk
  // coverage as missing (RC2 §16.2.3 rule 3, §16.2.5 item 7).
  if (asr_status != kTranscriptCompletedAsrStatus) return staged;
  staged.completed = true;
  staged.words = transcript_chunk_words_from_records(staged_word_records(staging_dir));
  staged.chunks = plan_transcript_chunks(asr_status, staged.words);
  return staged;
}

std::string transcript_chunk_embedding_id(const TranscriptChunk& chunk) {
  return embedding_record_id(EmbeddingInputKind::transcript_chunk, chunk.id);
}

nlohmann::json transcript_chunk_record(const TranscriptChunk& chunk) {
  return {
      {"id", chunk.id},
      {"first_word_id", chunk.first_word_id},
      {"last_word_id", chunk.last_word_id},
      {"word_count", chunk.word_count},
      {"start_us", chunk.start_us},
      {"end_us", chunk.end_us},
      {"start_sec", svp::media::microseconds_to_seconds_string(chunk.start_us)},
      {"end_sec", svp::media::microseconds_to_seconds_string(chunk.end_us)},
      {"chunk_policy_id", kTranscriptChunkPolicyId},
      {"embedding_ref", transcript_chunk_embedding_id(chunk)},
  };
}

void write_transcript_chunk_records(const std::filesystem::path& staging_dir,
                                    std::span<const TranscriptChunk> chunks) {
  const std::filesystem::path path = staging_dir / kTranscriptChunksPath;
  std::filesystem::path temporary = path;
  temporary += std::string(kTemporarySuffix);
  std::filesystem::create_directories(path.parent_path());
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    for (const TranscriptChunk& chunk : chunks) {
      out << transcript_chunk_record(chunk).dump() << '\n';
    }
    out.close();
    if (!out) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      throw std::runtime_error("failed to write " + temporary.string());
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw std::runtime_error("failed to commit " + path.string() + ": " + error.message());
  }
}

}  // namespace svp::package
