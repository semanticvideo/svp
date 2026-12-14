#include "svp/package/transcript_chunk_records.hpp"

#include "svp/package/embedding_record_id.hpp"

#include "svp/media/canonical_timing.hpp"

#include <fstream>
#include <stdexcept>
#include <system_error>

namespace svp::package {
namespace {

constexpr std::string_view kTemporarySuffix = ".tmp";

}  // namespace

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
      throw std::runtime_error("failed to write " + temporary.string());
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    throw std::runtime_error("failed to commit " + path.string() + ": " + error.message());
  }
}

}  // namespace svp::package
