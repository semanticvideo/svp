#include "svpi_fixture_builder.hpp"

#include "embedding_test_package.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/blocks/block_writer.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/index_writer.hpp"
#include "svp/package/media_binding.hpp"
#include "svp/package/scene_embedding_references.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string_view>

namespace export_test {
namespace {

static_assert(std::endian::native == std::endian::little,
              "fixture payloads are written in host order");

constexpr std::uint32_t kDepthWidth = 4;
constexpr std::uint32_t kDepthHeight = 2;

// The fixture's one shot starts on its first frame. RC2 §16.2.2 requires a
// shot_keyframe embedding sampled at that designated frame and time.
constexpr std::string_view kShotId = "shot_000001";
constexpr std::string_view kShotFrameId = "frame_000001";
constexpr std::int64_t kShotFramePtsUs = 1000;
constexpr std::int64_t kShotEndUs = 4000;
// Seeds the shared fixtures' deterministic unit vectors.
constexpr std::uint32_t kShotVectorSeed = 1;
constexpr std::uint32_t kChunkVectorSeed = 2;
constexpr auto kDiarizationStatus = svp::audio::voice_selection::kDiarizationFallbackStatus;

std::string to_string(const std::vector<std::byte>& bytes) {
  return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

template <typename Value>
std::vector<std::byte> as_bytes(const std::vector<Value>& values) {
  std::vector<std::byte> bytes(values.size() * sizeof(Value));
  std::memcpy(bytes.data(), values.data(), bytes.size());
  return bytes;
}

svp::blocks::WrittenBlockInfo append_depth_block(
    std::vector<std::byte>& stream, const std::vector<std::uint16_t>& values,
    std::uint64_t frame, std::int64_t start_us, std::int64_t end_us) {
  const auto payload = as_bytes(values);
  return svp::blocks::write_block(
      stream,
      svp::blocks::BlockWriteSpec{
          .block_type = svp::blocks::BlockType::depth,
          .extent_0 = kDepthWidth,
          .extent_1 = kDepthHeight,
          .extent_2 = 1,
          .dtype = svp::blocks::DType::uint16,
          .start_frame = frame,
          .frame_count = 1,
          .start_us = start_us,
          .end_us = end_us,
      },
      payload.data(), payload.size());
}

std::string media_binding_json() {
  return nlohmann::json{
      {"schema", "svpi.media_binding.v0.1"},
      {"primary_binding_id", "mb_primary_000001"},
      {"bindings",
       {{
           {"binding_id", "mb_primary_000001"},
           {"binding_contract", std::string{svp::package::kSvpiBindingContract}},
           {"media_role", "primary_source"},
           {"media_id", "media_src_000001"},
           {"container_format", "mov,mp4,m4a,3gp,3g2,mj2"},
           {"verification_state", "pending"},
           {"duration_us", 4000},
           {"size_bytes", 1234},
           {"streams", nlohmann::json::array()},
           {"location_hints", {{"original_filename", "fixture.mp4"}}},
           {"identity",
            {{"full_file_blake3", {{"state", "pending"}}},
             {"chunk_hashes",
              {{"algorithm", "blake3"},
               {"chunk_size_bytes", 16},
               {"chunk_count", 1}}}}},
       }}},
  }.dump();
}

std::string manifest_json() {
  return nlohmann::json{
      {"format", "svpi"},
      {"svpi_version", std::string{svp::package::kSvpiVersion}},
      {"svp_version", "1.0-rc.2"},
      {"package_id", "svpi_export_fixture"},
      {"media_binding_ref", "media_binding.json"},
      {"primary_media_binding_id", "mb_primary_000001"},
      {"sections",
       {{"text", {{"state", "generated"}}},
        {"spatial", {{"state", "generated"}}},
        {"entities", {{"state", "generated"}}},
        {"relationships", {{"state", "not_generated"}}}}},
  }.dump();
}

std::string frames_jsonl() {
  return "{\"frame_index\":0,\"id\":\"" + std::string{kShotFrameId} +
         "\",\"pts_us\":" + std::to_string(kShotFramePtsUs) +
         "}\n"
         "{\"frame_index\":1,\"id\":\"frame_000002\",\"pts_us\":2000}\n"
         "{\"frame_index\":2,\"id\":\"frame_000003\",\"pts_us\":3500}\n";
}

std::string shots_jsonl() {
  return nlohmann::json{{"id", kShotId},
                        {"start_frame_id", kShotFrameId},
                        {"start_us", 0},
                        {"end_us", kShotEndUs}}
             .dump() +
         "\n";
}

std::string transcript_json() {
  return nlohmann::json{{"language",
                         {{"primary", "en"},
                          {"detected", {"en"}},
                          {"mode", "single"},
                          {"confidence", 0.0}}},
                        {"asr_status", svp::package::kTranscriptCompletedAsrStatus},
                        {"word_count", 2},
                        {"speaker_count", 1},
                        {"diarization", {{"status", kDiarizationStatus}}}}
      .dump();
}

// The one speaker a build without diarization makes up, who therefore has no
// voice vector (RC2 §11.4 rule 5).
std::string speakers_jsonl() {
  return nlohmann::json{{"id", "speaker_0001"},
                        {"display_name", "Speaker 1"},
                        {"total_speech_us", 120000},
                        {"confidence", 0.0},
                        {"processor_id", "proc_test_0001"},
                        {"diarization_status", kDiarizationStatus},
                        {"voice_embedding", {{"status", "diarization_fallback"}}}}
             .dump() +
         "\n";
}

// Two words, the second written with an exponent and escapes the export must
// carry over unchanged.
std::string words_jsonl() {
  return "{\"confidence\":0.8782150745391846,\"end_us\":120000,"
         "\"id\":\"word_000000\",\"speaker_id\":\"speaker_0001\","
         "\"start_us\":60000,\"text\":\"How\"}\n"
         "{\"end_us\":180000,\"id\":\"word_000001\",\"start_us\":12e4,"
         "\"text\":\"caf\\u00e9 \\\"q\\\"\"}\n";
}

std::string model_hashes_jsonl() {
  std::string text;
  for (const auto& record : svp::validation::test::model_hash_records()) {
    text += record.dump() + "\n";
  }
  return text;
}

void write_staged(const std::filesystem::path& path, std::string_view bytes) {
  std::filesystem::create_directories(path.parent_path());
  write_file(path, bytes);
}

// The embedding entries and SQLite index of the SVPI, made the way a build
// makes them: the shared embedding block writer commits the transcript chunk
// and shot keyframe rows with their vectors, and the shared index writer
// indexes them. The chunk and its record come from the shared chunk policy.
struct EmbeddingEntries {
  std::string sets;
  std::string index;
  std::string blocks;
  std::string sqlite;
  std::string index_manifest;
  std::string transcript_chunks;
  svp::package::TranscriptChunk chunk;
  std::vector<float> chunk_vector;
  std::vector<float> shot_vector;
};

EmbeddingEntries write_embedding_entries(const nlohmann::json& manifest) {
  const TempDir scratch{"svpi-fixture-embeddings"};
  const auto& staging = scratch.path();
  write_staged(staging / "timeline" / "frames.jsonl", frames_jsonl());
  write_staged(staging / "timeline" / "shots.jsonl", shots_jsonl());
  write_staged(staging / "provenance" / "model_hashes.jsonl", model_hashes_jsonl());
  write_staged(staging / svp::package::kTranscriptMetadataPath, transcript_json());
  write_staged(staging / svp::package::kTranscriptWordsPath, words_jsonl());
  write_staged(staging / svp::audio::kSpeakersEntry, speakers_jsonl());
  write_staged(staging / svp::audio::kSpeakerVoiceObservationsEntry, "");
  const auto chunks = svp::package::plan_staged_transcript_chunks(staging).chunks;
  if (chunks.size() != 1) {
    throw std::runtime_error("the fixture transcript must make one chunk");
  }
  svp::package::write_transcript_chunk_records(staging, chunks);
  write_staged(staging / svp::package::kDepthIndexRecordPath, "");
  write_staged(staging / svp::package::kMaskIndexRecordPath, "");

  const auto& text_set = svp::validation::test::text_set();
  const auto& vision_set = svp::validation::test::vision_set();
  EmbeddingEntries entries;
  entries.chunk = chunks.front();
  entries.chunk_vector =
      svp::validation::test::unit_vector(text_set.dimension, kChunkVectorSeed);
  entries.shot_vector =
      svp::validation::test::unit_vector(vision_set.dimension, kShotVectorSeed);
  svp::package::EmbeddingRow chunk_row;
  chunk_row.id = svp::package::transcript_chunk_embedding_id(entries.chunk);
  chunk_row.set_id = text_set.id;
  chunk_row.input_kind = svp::package::EmbeddingInputKind::transcript_chunk;
  chunk_row.input_ref = entries.chunk.id;
  chunk_row.time = svp::package::EmbeddingInterval{.start_us = entries.chunk.start_us,
                                                   .end_us = entries.chunk.end_us};
  svp::package::EmbeddingRow shot_row;
  shot_row.id = svp::package::embedding_record_id(
      svp::package::EmbeddingInputKind::shot_keyframe, kShotId);
  shot_row.set_id = vision_set.id;
  shot_row.input_kind = svp::package::EmbeddingInputKind::shot_keyframe;
  shot_row.input_ref = std::string{kShotId};
  shot_row.time = svp::package::EmbeddingSample{.sample_time_us = kShotFramePtsUs,
                                                .source_frame_ref = std::string{kShotFrameId}};
  svp::package::EmbeddingBlockWriter writer(staging);
  writer.declare_set(text_set);
  writer.declare_set(vision_set);
  writer.add(chunk_row, entries.chunk_vector);
  writer.add(shot_row, entries.shot_vector);
  (void)writer.commit();
  if (!svp::package::write_index_foundation(staging, manifest)) {
    throw std::runtime_error("the fixture index could not be written");
  }

  entries.sets = read_file(staging / "embeddings" / "embedding_sets.json");
  entries.index = read_file(staging / svp::package::kEmbeddingIndexPath);
  entries.blocks = read_file(staging / svp::package::kEmbeddingBlocksPath);
  entries.sqlite = read_file(staging / "index" / "index.sqlite");
  entries.index_manifest = read_file(staging / "index" / "index_manifest.json");
  entries.transcript_chunks = read_file(staging / svp::package::kTranscriptChunksPath);
  return entries;
}

}  // namespace

const std::string& entry_content(const std::vector<ZipEntrySpec>& entries,
                                 std::string_view name) {
  const auto found = std::ranges::find(entries, name, &ZipEntrySpec::name);
  if (found == entries.end()) {
    throw std::runtime_error("fixture has no entry " + std::string{name});
  }
  return found->content;
}

void set_entry(std::vector<ZipEntrySpec>& entries, std::string_view name,
               std::string content) {
  const auto found = std::ranges::find(entries, name, &ZipEntrySpec::name);
  if (found == entries.end()) {
    throw std::runtime_error("fixture has no entry " + std::string{name});
  }
  found->content = std::move(content);
}

void add_entry(std::vector<ZipEntrySpec>& entries, std::string name,
               std::string content) {
  entries.push_back({std::move(name), std::move(content), false});
}

SvpiFixture make_svpi_fixture() {
  SvpiFixture fixture;
  auto& facts = fixture.facts;
  facts.depth_block_0 = {0, 1000, 2000, 3000, 4000, 5000, 6000, 65535};
  facts.depth_block_1 = {65535, 7, 6, 5, 4, 3, 2, 0};
  facts.crop_bytes = std::string{"\xFF\xD8\xFF\xE0" "fake-jpeg\x00\x01\x02", 16};
  facts.extension_bytes = std::string{"\x00\x01\x02\x03vendor", 10};

  std::vector<std::byte> depth_stream;
  const auto depth_0 =
      append_depth_block(depth_stream, facts.depth_block_0, 0, 1000, 2000);
  const auto depth_1 =
      append_depth_block(depth_stream, facts.depth_block_1, 1, 2000, 3000);
  facts.depth_block_1_offset = depth_1.block_offset;

  const auto depth_index =
      "{\"block_file\":\"spatial/depth.blocks.svpdz\",\"block_offset\":" +
      std::to_string(depth_0.block_offset) +
      ",\"frame_id\":\"frame_000001\",\"id\":\"depth_frame_000001\"}\n"
      "{\"block_file\":\"spatial/depth.blocks.svpdz\",\"block_offset\":" +
      std::to_string(depth_1.block_offset) +
      ",\"frame_id\":\"frame_000002\",\"id\":\"depth_frame_000002\"}\n"
      "{\"block_file\":\"spatial/depth.blocks.svpdz\",\"block_offset\":7,"
      "\"frame_id\":\"frame_000003\",\"id\":\"depth_frame_000003\"}\n";
  const auto embeddings = write_embedding_entries(nlohmann::json::parse(manifest_json()));
  facts.transcript_chunk_vector = embeddings.chunk_vector;
  facts.shot_keyframe_vector = embeddings.shot_vector;
  facts.transcript_start_us = embeddings.chunk.start_us;
  facts.transcript_end_us = embeddings.chunk.end_us;

  fixture.entries = {
      {"mimetype", std::string{svp::package::kSvpiMimetype}, true},
      {"manifest.json", manifest_json()},
      {"media_binding.json", media_binding_json()},
      {"timeline/frames.jsonl", frames_jsonl()},
      {"timeline/shots.jsonl", shots_jsonl()},
      // No scenes: the required layer holds zero records, so no scene text or
      // visual vector is required (RC2 §16.2.3 rule 1).
      {std::string{svp::package::kSceneRecordsEntry}, ""},
      // No retained entities: the required layer holds zero records, so no
      // entity crop vector is required (RC2 §16.2.3 rule 1).
      {"entities/entities.jsonl", ""},
      {"text/text_observations.jsonl",
       "{\"evidence_crop_refs\":[\"crop_000001\"],\"raw_text\":\"SUBTO\","
       "\"source_frame_ids\":[\"frame_000002\",\"frame_000001\","
       "\"frame_000002\"],\"text_observation_id\":\"text_obs_000001\"}\n"
       "  {\"confidence\":1.0,\"raw_text\":\"x\",\"source_frame_ids\":"
       "[\"frame_999999\"],\"text_observation_id\":\"text_obs_000002\"} \r\n"
       "\n"
       "{\"raw_text\":\"no refs\",\"text_observation_id\":\"text_obs_000003\"}\n"
       "{\"evidence_crop_refs\":[\"crop_missing\"],\"source_frame_ids\":"
       "\"frame_000001\",\"text_observation_id\":\"text_obs_000004\"}"},
      {"text/evidence_crops.jsonl",
       "{\"crop_file_path\":\"text/evidence_crops/crop_000001.jpg\","
       "\"crop_id\":\"crop_000001\",\"source_frame_id\":\"frame_000002\"}\n"
       "{\"crop_file_path\":\"text/evidence_crops/absent.jpg\","
       "\"crop_id\":\"crop_000002\",\"source_frame_id\":\"frame_000003\"}\n"},
      {"text/evidence_crops/crop_000001.jpg", facts.crop_bytes, true},
      {std::string{svp::package::kTranscriptMetadataPath}, transcript_json()},
      {std::string{svp::package::kTranscriptWordsPath}, words_jsonl()},
      {std::string{svp::package::kTranscriptChunksPath}, embeddings.transcript_chunks},
      {std::string{svp::audio::kSpeakersEntry}, speakers_jsonl()},
      {std::string{svp::audio::kSpeakerVoiceObservationsEntry}, ""},
      {"provenance/processors.jsonl",
       "{\"id\":\"proc_test_0001\",\"temporal_sampling\":"
       "{\"sampled_timestamps_us\":[1000,2000,3500]}}\n"},
      {"provenance/interlace_events.jsonl",
       "{\"event_id\":\"evt_interlace_create_000001\","
       "\"event_type\":\"svpi_created_from_media\"}\n"},
      {"provenance/model_hashes.jsonl", model_hashes_jsonl()},
      {"index/index.sqlite", embeddings.sqlite, true},
      {"index/index_manifest.json", embeddings.index_manifest},
      {"colors/color_summary.json", "{\"color_observation_count\":0}"},
      {"spatial/depth.index.jsonl", depth_index},
      {"spatial/depth.blocks.svpdz", to_string(depth_stream), true},
      {"spatial/masks.index.jsonl", ""},
      {"spatial/masks.blocks.svpmz", "", true},
      {"embeddings/embedding_sets.json", embeddings.sets},
      {"embeddings/embeddings.index.jsonl", embeddings.index},
      {"embeddings/embeddings.blocks.svpez", embeddings.blocks, true},
      {"extensions/vendor.example/blob.bin", facts.extension_bytes},
  };
  return fixture;
}

}  // namespace export_test
