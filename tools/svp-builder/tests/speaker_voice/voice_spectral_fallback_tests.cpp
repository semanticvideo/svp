// Voice observations of the spectral fallback (RC2 §16.2.8 observation rule
// 1): when diarization falls back from window observations to 5-second
// chunks, every chunk observation is embedded again from its own samples,
// recorded as voiceobs_c..., and accepted by the validator.

#include "controlled_sherpa.hpp"
#include "embedding_test_package.hpp"
#include "sherpa_diarization/private.hpp"
#include "speaker_voice/voice_package_checks.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/voice_selection/voice_observation_id.hpp"
#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace {

namespace selection = svp::audio::voice_selection;
using namespace svp::builder::test;
using svp::validation::kCodeSpeakerVoiceEvidenceInvalid;
using svp::validation::test::require;

constexpr std::int64_t kChunk = svp::audio::sherpa_diarization_internal::kMaxDiarizationChunkSamples;
constexpr std::int64_t kBriefSpeakers =
    svp::audio::sherpa_diarization_internal::kFragmentedSecondaryMinFinalSpeakers;
constexpr std::int64_t kBriefTurn = kChunk / kBriefSpeakers;
constexpr int kLongTurns = 3;
constexpr std::int64_t kChunksPerTurn = 2;

// One chunk of speech and the level of who speaks.
struct SpokenChunk {
  selection::SampleRange range;
  std::int16_t level = 0;
};

struct FragmentedAudio {
  std::vector<LevelRun> runs;
  std::vector<SpokenChunk> chunks;
};

// The shape the fallback exists for. Several brief voices share the first
// chunk, then one voice holds most of the speech in turns whose pauses cut it
// into a new window observation each time. Window observations therefore see
// one speaker per brief voice and few observations each, while chunk by chunk
// the long voice is one group and the brief voices another.
FragmentedAudio fragmented_audio() {
  FragmentedAudio audio;
  std::int64_t position = 0;
  const auto add = [&](std::int64_t samples, std::int16_t level) {
    audio.runs.push_back({.samples = samples, .level = level});
    position += samples;
  };
  for (int brief = 0; brief < kBriefSpeakers; ++brief) {
    const auto level = static_cast<std::int16_t>(kLevelTwo + brief);
    audio.chunks.push_back({{position, position + kBriefTurn}, level});
    add(kBriefTurn, level);
  }
  for (int turn = 0; turn < kLongTurns; ++turn) {
    // Two silent chunks: longer than the gap that ends a window observation.
    add(2 * kChunk, 0);
    for (int chunk = 0; chunk < kChunksPerTurn; ++chunk) {
      audio.chunks.push_back({{position, position + kChunk}, kLevelOne});
      add(kChunk, kLevelOne);
    }
  }
  return audio;
}

std::vector<float> level_vector(std::int16_t level) {
  std::vector<float> vector(svp::audio::kVoiceEmbeddingDimension, 0.0F);
  vector.at(static_cast<std::size_t>(level)) = 1.0F;
  return vector;
}

void test_spectral_fallback_observations() {
  svp::audio::test::ControlledSherpa sherpa(
      static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension));
  const FragmentedAudio audio = fragmented_audio();
  VoiceStaging staging("spectral-fallback");
  staging.write_audio(kAnalysisRef, audio.runs);
  staging.diarize({});

  using SourceUnit = svp::audio::DiarizationVoiceObservation::SourceUnit;
  require(staging.observations.size() == audio.chunks.size() &&
              std::all_of(staging.observations.begin(), staging.observations.end(),
                          [](const auto& observation) {
                            return observation.source_unit == SourceUnit::fallback_chunk;
                          }),
          "diarization fell back to one observation per speaker of a chunk");

  const auto run = staging.embed();
  auto contents = voice_package(staging, run);
  require(contents.observations->size() == audio.chunks.size(), "one record per chunk observation");
  for (std::size_t ordinal = 0; ordinal < audio.chunks.size(); ++ordinal) {
    const auto& chunk = audio.chunks[ordinal];
    const auto& record = (*contents.observations)[ordinal];
    const auto id = selection::chunk_voice_observation_id(static_cast<std::int64_t>(ordinal));
    require(record["id"] == id && id.starts_with("voiceobs_c") &&
                record["source_unit"] == selection::kFallbackChunkUnit &&
                record["chunk_ordinal"] == ordinal && !record.contains("window_index") &&
                !record.contains("observation_ordinal"),
            id + " is a chunk observation record");
    require(record["status"] == "embedded" && !record["speaker_ids"].empty() &&
                record["sampled_sample_ranges"] ==
                    nlohmann::json({{chunk.range.start, chunk.range.end}}),
            id + " was fed its own chunk: " + record.dump());
    const auto vector = std::find_if(run.vectors.begin(), run.vectors.end(),
                                     [&](const auto& found) { return found.input_ref == id; });
    require(vector != run.vectors.end() && vector->vector == level_vector(chunk.level),
            id + " has the vector of who speaks in it");
  }

  require_accepted(contents, [](auto&) {}, "spectral-fallback");
  require_rejected(
      contents, [](auto& edited) { edited.observations->back()["chunk_ordinal"] = 0; },
      "chunk-ordinal-of-another-record", kCodeSpeakerVoiceEvidenceInvalid,
      line(kObservationsPath, static_cast<int>(audio.chunks.size())),
      "disagree with its source unit");
  require_rejected(
      contents,
      [](auto& edited) {
        auto& record = edited.observations->back();
        record["source_unit"] = selection::kWindowObservationUnit;
      },
      "chunk-record-as-a-window-observation", kCodeSpeakerVoiceEvidenceInvalid,
      line(kObservationsPath, static_cast<int>(audio.chunks.size())),
      "disagree with its source unit");
}

}  // namespace

int main() {
  try {
    test_spectral_fallback_observations();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
