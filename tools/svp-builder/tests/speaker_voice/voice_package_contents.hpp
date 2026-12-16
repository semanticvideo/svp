#pragma once

// A package around the voice producer's own output, for the validator. A
// test edits the records in between to contradict them.

#include "embedding_test_package.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/validation/report.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder::test {

inline const std::string kSpeakersPath = "/transcript/speakers.jsonl";
inline const std::string kObservationsPath = "/transcript/speaker_voice_observations.jsonl";
inline const std::string kProcessorsPath = "/provenance/processors.jsonl";
inline const std::string kVoiceCoveragePath = "/embeddings/embeddings.index.jsonl#speaker_voice";
inline const std::string kChunkCoveragePath = "/embeddings/embeddings.index.jsonl#transcript_chunk";
inline const std::string kSceneTextCoveragePath = "/embeddings/embeddings.index.jsonl#scene_text";

struct VoicePackageContents {
  nlohmann::json transcript;
  std::vector<nlohmann::json> words;
  std::vector<nlohmann::json> speakers;
  std::vector<nlohmann::json> segments;
  std::vector<nlohmann::json> speech_regions;
  // nullopt leaves the observation file out.
  std::optional<std::vector<nlohmann::json>> observations;
  std::optional<nlohmann::json> processor;
  // Packaged WAVs by reference, and the records that stay when a sidecar
  // leaves the WAVs out.
  std::map<std::string, std::string> audio;
  std::optional<nlohmann::json> audio_absence;
  std::vector<nlohmann::json> waveform;

  // The transcript's chunks, each of which gets its record and vector.
  std::vector<svp::package::TranscriptChunk> chunks;

  svp::package::EmbeddingSetDescriptor voice_set;
  std::vector<svp::validation::test::FixtureRow> voice_rows;
  // Declares the voice set although no row uses it.
  bool unused_voice_set = false;
  std::optional<nlohmann::json> coverage;
};

// The staged files and, with voice embedding on, the producer's run.
[[nodiscard]] VoicePackageContents voice_package(const VoiceStaging& staging,
                                                 const svp::audio::SpeakerVoiceEmbeddingRun& run);
// The same with --voice-embeddings=off: the producer's recorded omission.
[[nodiscard]] VoicePackageContents omitted_voice_package(const VoiceStaging& staging);

[[nodiscard]] nlohmann::json& speaker_record(VoicePackageContents& contents, std::string_view id);

// The voice rows as the embedding join carries them.
[[nodiscard]] std::vector<svp::vision::ProducedEmbedding> produced_embeddings(
    const std::vector<svp::validation::test::FixtureRow>& rows);

// What builds the package around `contents`, which must outlive it.
[[nodiscard]] svp::validation::test::PackageSpec voice_package_spec(
    const VoicePackageContents& contents);

// The embedding and speaker voice findings of a report.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> voice_findings_of(
    const svp::validation::ValidationReport& report);
// The built package's findings about speaker voice.
[[nodiscard]] std::vector<svp::validation::ValidationFinding> voice_findings(
    const VoicePackageContents& contents, const std::string& name);

[[nodiscard]] std::string describe(
    const std::vector<svp::validation::ValidationFinding>& findings);

}  // namespace svp::builder::test
