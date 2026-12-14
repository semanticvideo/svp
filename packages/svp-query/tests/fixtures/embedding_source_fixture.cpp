#include "embedding_source_fixture.hpp"
#include "../query_test_io.hpp"

#include "svp/package/package_writer.hpp"

#include <filesystem>
#include <stdexcept>
#include <vector>

#include <nlohmann/json.hpp>

std::filesystem::path create_embedding_source_test_package() {
  const auto root = std::filesystem::temp_directory_path() / "svp-query-embedding-source-tests";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  const auto staging = root / "staging";
  const auto package_path = root / "test_embedding_source.svp";
  const auto source_path = root / "source.mp4";

  write_file(source_path, "mock media\n");

  nlohmann::json manifest = {
      {"svp_version", "1.0-rc.2"},
      {"package_id", "svp_query_embedding_source_test_pkg"},
      {"created_utc", "2026-06-20T00:00:00Z"},
      {"primary_media_id", "media_000001"},
      {"timebase", {{"unit", "microseconds"}, {"origin", "primary_presentation_start"}}},
      {"canonical_analysis_raster", {{"width", 640}, {"height", 360}}}
  };

  write_jsonl(staging / "transcript" / "words.jsonl", {
      {{"id", "word_000001"}, {"text", "hello"}, {"start_us", 0}, {"end_us", 500000},
       {"speaker_id", "speaker_0001"}},
      {{"id", "word_000002"}, {"text", "world"}, {"start_us", 500000}, {"end_us", 1000000},
       {"speaker_id", "speaker_0001"}},
  });
  write_jsonl(staging / "transcript" / "chunks.jsonl", {
      {{"id", "chunk_000001_000002"}, {"first_word_id", "word_000001"},
       {"last_word_id", "word_000002"}, {"word_count", 2},
       {"start_us", 0}, {"end_us", 1000000}, {"start_sec", "0.000"}, {"end_sec", "1.000"},
       {"chunk_policy_id", "transcript_word_window_v1"},
       {"embedding_ref", "embed_chunk_000001_000002"}},
  });
  write_jsonl(staging / "transcript" / "speakers.jsonl", {
      {{"id", "speaker_0001"}, {"display_name", "Speaker 1"}},
  });
  write_jsonl(staging / "transcript" / "speaker_voice_observations.jsonl", {
      {{"id", "voiceobs_w000000_0001"}, {"source_unit", "diarization_window_observation"},
       {"window_index", 0}, {"observation_ordinal", 1}, {"speaker_ids", {"speaker_0001"}},
       {"status", "embedded"}, {"sampled_sample_ranges", {{0, 16000}}},
       {"sampled_sample_count", 16000}, {"start_us", 0}, {"end_us", 1000000},
       {"selection_policy_id", "diarization_observation_samples_v1"},
       {"embedding_ref", "embed_voice_voiceobs_w000000_0001"}},
  });
  write_json(staging / "embeddings" / "embedding_sets.json", {{"sets", nlohmann::json::array()}});
  write_jsonl(staging / "embeddings" / "embeddings.index.jsonl", {
      {{"id", "embed_chunk_000001_000002"}, {"embedding_set_id", "embedset_text"},
       {"input_kind", "transcript_chunk"}, {"input_ref", "chunk_000001_000002"},
       {"start_us", 0}, {"end_us", 1000000}},
      {{"id", "embed_voice_voiceobs_w000000_0001"}, {"embedding_set_id", "embedset_voice"},
       {"input_kind", "speaker_voice_observation"}, {"input_ref", "voiceobs_w000000_0001"},
       {"start_us", 0}, {"end_us", 1000000}},
  });
  write_json(staging / "provenance" / "validation.json", {
      {"status", "valid"}, {"core_status", "valid"}, {"authenticity_status", "valid"}
  });
  std::filesystem::create_directories(staging / "media" / "original");

  write_jsonl(staging / "relationships" / "relationships.jsonl", {
      {{"id", "rel_000001"}, {"type", "embedding_source_is"},
       {"source_id", "embed_chunk_000001_000002"}, {"target_id", "chunk_000001_000002"},
       {"start_us", 0}, {"end_us", 1000000}, {"confidence", 1.0}, {"processor_id", "proc_test"}},
      {{"id", "rel_000002"}, {"type", "embedding_source_is"},
       {"source_id", "embed_voice_voiceobs_w000000_0001"}, {"target_id", "voiceobs_w000000_0001"},
       {"start_us", 0}, {"end_us", 1000000}, {"confidence", 1.0}, {"processor_id", "proc_test"}},
  });

  if (!svp::package::write_package_skeleton(package_path, staging, source_path, manifest)) {
    throw std::runtime_error("failed to write the embedding source test package");
  }
  return package_path;
}
