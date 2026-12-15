// The validator's speaker voice checks (RC2 §11.4, §16.2.8): packages built
// from the producer's real output, each with one record changed to contradict
// the rest. voice_source_tests.cpp covers the audio the evidence is on.

#include "embedding_test_package.hpp"
#include "speaker_voice/voice_package_checks.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/validation/code_registry.hpp"

#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <string>
#include <utility>

namespace {

namespace selection = svp::audio::voice_selection;
using namespace svp::builder::test;
using namespace svp::validation;
using namespace svp::validation::test;
using svp::package::EmbeddingInputKind;

const std::string kSetsPath = "/embeddings/embedding_sets.json";

const VoicePackageContents& omitted_package() {
  static const VoicePackageContents contents = [] {
    VoiceStaging staging("validation-off");
    stage_diarized_voice(staging);
    return omitted_voice_package(staging);
  }();
  return contents;
}

// --- Speaker, observation and processor records --------------------------------

void test_contradicted_speaker_evidence() {
  const auto evidence = [](const auto& edit, const std::string& name, int speaker) {
    require_rejected(diarized_package(), edit, name, kCodeSpeakerVoiceEvidenceInvalid,
                     line(kSpeakersPath, speaker));
  };
  evidence(
      [](auto& contents) {
        auto& voice = speaker_record(contents, kSpeakerTwo)["voice_embedding"];
        voice["status"] = "embedded";
        auto row = contents.voice_rows.front();
        row.row.id = svp::package::embedding_record_id(EmbeddingInputKind::speaker_voice,
                                                       kSpeakerTwo);
        row.row.input_ref = std::string(kSpeakerTwo);
        row.row.source_order = 1;
        contents.voice_rows.push_back(row);
      },
      "embedded-below-the-minimum", 2);
  evidence(
      [](auto& contents) {
        speaker_record(contents, kSpeakerTwo)["voice_embedding"] = {
            {"status", "diarization_fallback"}};
      },
      "fallback-status-without-the-fallback", 2);
  evidence(
      [](auto& contents) {
        auto& ranges =
            speaker_record(contents, kSpeakerOne)["voice_embedding"]["selected_sample_ranges"];
        ranges[0][0] = ranges[0][0].template get<std::int64_t>() + 1;
      },
      "ranges-the-replay-does-not-produce", 1);
  evidence(
      [](auto& contents) {
        speaker_record(contents, kSpeakerTwo)["voice_embedding"]["eligible_sample_count"] =
            kVoicePolicy.min_span_samples;
      },
      "count-the-replay-does-not-produce", 2);
}

// Every row's diarization_status is the transcript's, whatever its voice
// status: another one would pass a real speaker off as a made-up one.
void test_diarization_status_is_the_transcripts() {
  const std::pair<const VoicePackageContents*, std::string> packages[] = {
      {&diarized_package(), "diarized"},
      {&microphone_package(), "microphone"},
      {&omitted_package(), "omitted"}};
  for (const auto& [contents, name] : packages) {
    require_rejected(
        *contents,
        [](auto& edited) {
          edited.speakers.front()["diarization_status"] = selection::kDiarizationFallbackStatus;
        },
        name + "-with-another-diarization-status", kCodeSpeakerVoiceEvidenceInvalid,
        line(kSpeakersPath, 1));
    require_rejected(
        *contents, [](auto& edited) { edited.speakers.front().erase("diarization_status"); },
        name + "-without-a-diarization-status", kCodeSpeakerVoiceEvidenceInvalid,
        line(kSpeakersPath, 1));
  }
}

void test_contradicted_observations_and_provenance() {
  require_rejected(
      diarized_package(),
      [](auto& contents) {
        contents.observations->front()["sampled_sample_count"] = kObservationSamples + 1;
      },
      "observation-count", kCodeSpeakerVoiceEvidenceInvalid, line(kObservationsPath, 1));
  const auto processor = [](const std::function<void(nlohmann::json&)>& edit,
                            const std::string& name) {
    require_rejected(
        diarized_package(), [&](auto& contents) { edit(*contents.processor); },
        "processor-" + name, kCodeSpeakerVoiceEvidenceInvalid, line(kProcessorsPath, 1));
  };
  processor(
      [](auto& record) {
        record["selection_policy"]["max_file_samples"] = kVoicePolicy.max_file_samples + 1;
      },
      "bounds");
  processor([](auto& record) { record["observation_counts"]["embedded"] = 0; }, "counts");
  for (const std::string field :
       {"model_id", "model_bundle_id", "model_blake3", "model_file_blake3", "runtime",
        "execution_provider", "preprocessing_id", "dimension", "input_refs", "output_refs"}) {
    processor([&](auto& record) { record.erase(field); }, "without-" + field);
  }
  // Valid digests, of another bundle and of another file in this bundle.
  for (const std::string field : {"model_blake3", "model_file_blake3"}) {
    processor([&](auto& record) { record[field] = std::string(64, 'e'); }, "of-another-" + field);
  }
  require_rejected(
      diarized_package(), [](auto& contents) { contents.processor.reset(); }, "no-processor",
      kCodeSpeakerVoiceEvidenceInvalid, kProcessorsPath);
}

void test_missing_coverage() {
  require_rejected(
      diarized_package(),
      [](auto& contents) {
        std::erase_if(contents.voice_rows, [](const FixtureRow& fixture) {
          return fixture.row.input_kind == EmbeddingInputKind::speaker_voice;
        });
      },
      "no-speaker-vector", kCodeEmbeddingRequiredCoverageMissing, kVoiceCoveragePath);
  const auto blocked = [](auto& contents) { contents.transcript["asr_status"] = "blocked"; };
  require_rejected(diarized_package(), blocked, "blocked-transcript",
                   kCodeEmbeddingRequiredCoverageMissing, kVoiceCoveragePath);
  require_rejected(diarized_package(), blocked, "blocked-transcript-with-observations",
                   kCodeSpeakerVoiceEvidenceInvalid, kObservationsPath);
}

// speaker_unknown is a legal speaker ID, but never a voice.
void test_unassigned_speaker_has_no_voice() {
  const auto with_unknown = [](auto& contents) {
    auto speaker = speaker_record(contents, kSpeakerTwo);
    speaker["id"] = selection::kUnassignedSpeakerId;
    speaker["voice_embedding"].erase("source_audio_ref");
    contents.speakers.push_back(speaker);
    auto& counts = (*contents.processor)["speaker_counts"];
    for (const char* key : {"covered", "insufficient_speech"}) {
      counts[key] = counts[key].template get<std::int64_t>() + 1;
    }
  };
  require_accepted(diarized_package(), with_unknown, "unassigned-speaker");
  require_rejected(
      diarized_package(),
      [&](auto& contents) {
        with_unknown(contents);
        contents.speakers.back()["voice_embedding"]["eligible_sample_count"] = kSecond;
      },
      "unassigned-speaker-with-evidence", kCodeSpeakerVoiceEvidenceInvalid,
      line(kSpeakersPath, 3));
  require_rejected(
      diarized_package(),
      [&](auto& contents) {
        with_unknown(contents);
        contents.speakers.back()["id"] = "speaker_nobody";
      },
      "unassigned-speaker-by-another-name", kCodeEmbeddingRecordInvalid, line(kSpeakersPath, 3));
}

// --- Omission --------------------------------------------------------------------

void test_contradicted_omission() {
  require_rejected(
      omitted_package(),
      [](auto& contents) {
        contents.voice_set = diarized_package().voice_set;
        contents.unused_voice_set = true;
      },
      "omitted-with-a-set", kCodeEmbeddingRecordInvalid, kSetsPath);
  require_rejected(
      omitted_package(),
      [](auto& contents) { contents.processor = diarized_package().processor; },
      "omitted-with-a-processor", kCodeEmbeddingRecordInvalid, line(kProcessorsPath, 1));
  require_rejected(
      omitted_package(), [](auto& contents) { contents.speakers = diarized_package().speakers; },
      "omitted-with-evaluated-speakers", kCodeSpeakerVoiceEvidenceInvalid,
      line(kSpeakersPath, 1));
}

void test_package_without_speakers() {
  require_accepted(
      diarized_package(),
      [](auto& contents) {
        contents.speakers.clear();
        contents.segments.clear();
        contents.observations->clear();
        contents.processor.reset();
        contents.voice_rows.clear();
      },
      "no-speakers");
}

}  // namespace

int main() {
  try {
    require_accepted(diarized_package(), [](auto&) {}, "diarized");
    test_contradicted_speaker_evidence();
    test_diarization_status_is_the_transcripts();
    test_contradicted_observations_and_provenance();
    test_missing_coverage();
    test_unassigned_speaker_has_no_voice();
    test_contradicted_omission();
    test_package_without_speakers();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
