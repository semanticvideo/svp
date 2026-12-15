// The validator's speaker voice checks (RC2 §11.4, §16.2.8): packages built
// from the producer's real output, each with one record changed to contradict
// the rest, and timelines the package does not prove.

#include "controlled_sherpa.hpp"
#include "embedding_test_package.hpp"
#include "speaker_voice/voice_package.hpp"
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
#include <limits>
#include <string>

namespace {

namespace selection = svp::audio::voice_selection;
using namespace svp::builder::test;
using namespace svp::validation;
using namespace svp::validation::test;
using svp::package::EmbeddingInputKind;

constexpr std::int64_t kHuge = std::numeric_limits<std::int64_t>::max();
constexpr auto kDimension = static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension);
const std::string kSetsPath = "/embeddings/embedding_sets.json";

VoicePackageContents staged_package(void (*stage)(VoiceStaging&)) {
  svp::audio::test::ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("validation");
  stage(staging);
  return voice_package(staging, staging.embed());
}

const VoicePackageContents& diarized_package() {
  static const VoicePackageContents contents = staged_package(stage_diarized_voice);
  return contents;
}

const VoicePackageContents& microphone_package() {
  static const VoicePackageContents contents = staged_package(stage_microphone_voice);
  return contents;
}

const VoicePackageContents& omitted_package() {
  static const VoicePackageContents contents = [] {
    VoiceStaging staging("validation-off");
    stage_diarized_voice(staging);
    return omitted_voice_package(staging);
  }();
  return contents;
}

std::string line(const std::string& path, int number) {
  return path + ":" + std::to_string(number);
}

// `edit` applied to `contents` is reported as `code` at `path`.
void require_rejected(VoicePackageContents contents,
                      const std::function<void(VoicePackageContents&)>& edit,
                      const std::string& name, std::string_view code, const std::string& path) {
  edit(contents);
  const auto findings = voice_findings(contents, "voice-" + name);
  require(has_finding(findings, code, path),
          name + " is " + std::string(code) + " at " + path + ":" + describe(findings));
}

void require_accepted(VoicePackageContents contents,
                      const std::function<void(VoicePackageContents&)>& edit,
                      const std::string& name) {
  edit(contents);
  const auto findings = voice_findings(contents, "voice-" + name);
  require(findings.empty(), name + " has no findings:" + describe(findings));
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
  processor([](auto& record) { record["model_blake3"] = std::string(64, 'e'); },
            "of-another-model");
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

// --- Timelines -----------------------------------------------------------------

nlohmann::json& source_of(VoicePackageContents& contents) {
  return (*contents.processor)["sources"][0];
}

// A record may claim any timeline; nothing is computed on one the packaged
// audio does not confirm.
void test_unproven_timelines() {
  const auto claim = [](const std::function<void(VoicePackageContents&)>& edit,
                        const std::string& name) {
    for (const auto& path : {line(kProcessorsPath, 1), line(kSpeakersPath, 1),
                             line(kObservationsPath, 1)}) {
      require_rejected(diarized_package(), edit, name, kCodeSpeakerVoiceEvidenceInvalid, path);
    }
  };
  claim([](auto& contents) { source_of(contents)["analyzed_sample_count"] = kAnalyzedSamples + 1; },
        "timeline-one-sample-long");
  claim([](auto& contents) { source_of(contents)["sample_rate_hz"] = 2 * kSecond; },
        "timeline-at-another-rate");
  claim(
      [](auto& contents) {
        source_of(contents)["analyzed_sample_count"] = kHuge;
        source_of(contents)["sample_rate_hz"] = kHuge;
        contents.segments.front()["end_us"] = kHuge;
      },
      "timeline-without-end");
  // A WAV header may also claim more samples than the file holds.
  claim(
      [](auto& contents) {
        std::string& wav = contents.audio.at(std::string(kAnalysisRef));
        wav.resize(wav.size() - sizeof(std::int16_t));
      },
      "timeline-of-a-truncated-wav");
}

// A sidecar package leaves the WAV out and keeps the waveform records, which
// bound the timeline instead.
void test_sidecar_timelines() {
  const auto sidecar = [](std::int64_t end_us) {
    return [end_us](auto& contents) {
      contents.audio.clear();
      contents.waveform = {{{"id", "waveform_000001"}, {"start_us", 0}, {"end_us", end_us}}};
    };
  };
  const std::int64_t end_us = sample_time_us(kAnalyzedSamples);
  require_accepted(diarized_package(), sidecar(end_us), "sidecar");
  for (const auto& path : {line(kProcessorsPath, 1), line(kSpeakersPath, 1)}) {
    require_rejected(diarized_package(), sidecar(end_us - 1), "sidecar-past-the-waveform",
                     kCodeSpeakerVoiceEvidenceInvalid, path);
    require_rejected(
        diarized_package(), [](auto& contents) { contents.audio.clear(); },
        "sidecar-without-waveform", kCodeSpeakerVoiceEvidenceInvalid, path);
  }
}

// --- Microphone sources ----------------------------------------------------------

void test_microphone_sources() {
  const auto voice = [](VoicePackageContents& contents, std::string_view id) -> nlohmann::json& {
    return speaker_record(contents, id)["voice_embedding"];
  };
  const auto no_source = [&](auto& contents) {
    voice(contents, kSpeakerThree).erase("source_audio_ref");
  };
  require_accepted(microphone_package(), no_source, "brief-microphone-speaker-without-source");
  require_accepted(
      microphone_package(),
      [&](auto& contents) {
        no_source(contents);
        contents.audio_absence.reset();
      },
      "brief-microphone-speaker-without-source-or-map");
  // The stream map still checks a row that names no source.
  require_rejected(
      microphone_package(),
      [&](auto& contents) {
        no_source(contents);
        voice(contents, kSpeakerThree)["eligible_sample_count"] = kSecond;
      },
      "brief-microphone-speaker-with-wrong-count", kCodeSpeakerVoiceEvidenceInvalid,
      line(kSpeakersPath, 3));
  for (const auto& [id, number] : {std::pair{kSpeakerOne, 1}, std::pair{kSpeakerThree, 3}}) {
    require_rejected(
        microphone_package(),
        [&, id = id](auto& contents) {
          voice(contents, id)["source_audio_ref"] = microphone_audio_ref(1);
        },
        "microphone-source-of-another-stream", kCodeSpeakerVoiceEvidenceInvalid,
        line(kSpeakersPath, number));
  }
  require_rejected(
      microphone_package(),
      [](auto& contents) {
        speaker_record(contents, kSpeakerOne)["source_audio_stream_id"] = "astream_0009";
      },
      "microphone-stream-without-audio", kCodeSpeakerVoiceEvidenceInvalid,
      line(kSpeakersPath, 1));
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
    require_accepted(microphone_package(), [](auto&) {}, "microphone");
    test_contradicted_speaker_evidence();
    test_contradicted_observations_and_provenance();
    test_missing_coverage();
    test_unassigned_speaker_has_no_voice();
    test_unproven_timelines();
    test_sidecar_timelines();
    test_microphone_sources();
    test_contradicted_omission();
    test_package_without_speakers();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
