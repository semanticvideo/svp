// The audio voice evidence is on (RC2 §10.3, §16.2.8): which source a record
// may name, and timelines the package does not prove, in full packages and
// in sidecars.

#include "embedding_test_package.hpp"
#include "speaker_voice/voice_package_checks.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_sidecar.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/validation/code_registry.hpp"

#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace svp::builder::test;
using namespace svp::validation;
using namespace svp::validation::test;

constexpr std::int64_t kHuge = std::numeric_limits<std::int64_t>::max();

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

// --- Which source ----------------------------------------------------------------

constexpr std::string_view kMissingRef = "media/audio/not_there.wav";
constexpr std::string_view kDecoyRef = "media/audio/decoy.wav";
constexpr std::string_view kWrongSpeakerSource = "not the analysis audio the speaker's evidence";
constexpr std::string_view kWrongObservationSource = "not the canonical analysis audio";
constexpr std::string_view kWrongListedSource = "not the package's analysis audio";
constexpr std::string_view kUnconfirmed = "the packaged audio confirms";

// Every record that names the canonical analysis WAV names `ref` instead.
void rename_source(VoicePackageContents& contents, std::string_view ref) {
  for (auto& speaker : contents.speakers) {
    if (speaker["voice_embedding"].contains("source_audio_ref")) {
      speaker["voice_embedding"]["source_audio_ref"] = ref;
    }
  }
  for (auto& observation : *contents.observations) observation["source_audio_ref"] = ref;
  source_of(contents)["source_audio_ref"] = ref;
}

// Outside microphone mode only the canonical analysis WAV is evidence, even
// when the package agrees with itself about another one and the waveform
// records reach far enough.
void test_other_sources() {
  const auto waveform = [](VoicePackageContents& contents) {
    contents.waveform = {
        {{"id", "waveform_000001"}, {"start_us", 0}, {"end_us", sample_time_us(kAnalyzedSamples)}}};
  };
  const auto rejected = [&](const PackageEdit& edit, const std::string& name,
                            std::string_view speaker, std::string_view observation,
                            std::string_view processor) {
    const auto with_waveform = [&](auto& contents) {
      waveform(contents);
      edit(contents);
    };
    require_rejected(diarized_package(), with_waveform, name, kCodeSpeakerVoiceEvidenceInvalid,
                     line(kSpeakersPath, 1), speaker);
    require_rejected(diarized_package(), with_waveform, name, kCodeSpeakerVoiceEvidenceInvalid,
                     line(kObservationsPath, 1), observation);
    require_rejected(diarized_package(), with_waveform, name, kCodeSpeakerVoiceEvidenceInvalid,
                     line(kProcessorsPath, 1), processor);
  };
  rejected([](auto& contents) { rename_source(contents, kMissingRef); }, "source-not-there",
           kWrongSpeakerSource, kWrongObservationSource, kWrongListedSource);
  rejected(
      [](auto& contents) {
        rename_source(contents, kDecoyRef);
        contents.audio[std::string(kDecoyRef)] = contents.audio.at(std::string(kAnalysisRef));
      },
      "source-decoy", kWrongSpeakerSource, kWrongObservationSource, kWrongListedSource);
  // A full package without its analysis WAV is not a sidecar.
  rejected([](auto& contents) { contents.audio.clear(); }, "analysis-wav-missing", kUnconfirmed,
           kUnconfirmed, kUnconfirmed);
}

void test_repeated_sources() {
  const auto repeat = [](VoicePackageContents& contents) {
    auto& sources = (*contents.processor)["sources"];
    sources.push_back(sources[0]);
  };
  require_rejected(diarized_package(), repeat, "source-twice", kCodeSpeakerVoiceEvidenceInvalid,
                   line(kProcessorsPath, 1), "lists a source more than once");
  // A speaker with plenty of speech cannot pass as insufficient_speech by
  // leaving its source out, whatever the processor record lists.
  const auto hide_speaker = [](VoicePackageContents& contents) {
    auto& voice = speaker_record(contents, kSpeakerOne)["voice_embedding"];
    voice["status"] = "insufficient_speech";
    voice["eligible_sample_count"] = 0;
    voice["selected_sample_count"] = 0;
    voice.erase("selected_sample_ranges");
    voice.erase("source_audio_ref");
    std::erase_if(contents.voice_rows, [](const FixtureRow& fixture) {
      return fixture.row.input_ref == kSpeakerOne;
    });
    auto& counts = (*contents.processor)["speaker_counts"];
    counts["embedded"] = 0;
    counts["insufficient_speech"] = 2;
  };
  constexpr std::string_view kContradicted = "status contradicts the replayed selection";
  require_rejected(diarized_package(), hide_speaker, "hidden-speaker",
                   kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1), kContradicted);
  require_rejected(
      diarized_package(),
      [&](auto& contents) {
        hide_speaker(contents);
        repeat(contents);
      },
      "hidden-speaker-source-twice", kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1),
      kContradicted);
  require_rejected(
      diarized_package(),
      [&](auto& contents) {
        hide_speaker(contents);
        (*contents.processor)["sources"] = nlohmann::json::array();
      },
      "hidden-speaker-without-sources", kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1),
      kUnconfirmed);
}

// --- Sidecars --------------------------------------------------------------------

// A sidecar leaves every WAV out. Waveform records bound the timelines
// instead when it carries them, as it may.
void test_sidecar_timelines() {
  const auto waveform_to = [](std::int64_t end_us) {
    return [end_us](VoicePackageContents& contents) {
      contents.waveform = {{{"id", "waveform_000001"}, {"start_us", 0}, {"end_us", end_us}}};
    };
  };
  const std::int64_t end_us = sample_time_us(kAnalyzedSamples);
  const auto findings = [](VoicePackageContents contents, const PackageEdit& edit,
                           const std::string& name) {
    edit(contents);
    return sidecar_voice_findings(contents, "sidecar-" + name);
  };
  for (const auto& [name, contents] : {std::pair{"diarized", &diarized_package()},
                                       std::pair{"microphone", &microphone_package()}}) {
    const auto accepted = findings(*contents, waveform_to(end_us), name);
    require(accepted.empty(), std::string(name) + " sidecar has no findings:" + describe(accepted));
    for (const auto& path : {line(kProcessorsPath, 1), line(kSpeakersPath, 1)}) {
      require_finding(findings(*contents, waveform_to(end_us - 1), name),
                      std::string(name) + " sidecar past the waveform",
                      kCodeSpeakerVoiceEvidenceInvalid, path, kUnconfirmed);
    }
    // `interlace extract` leaves the audio records out as well.
    const PackageEdit without_audio_records = [](auto& edited) { edited.audio_absence.reset(); };
    const auto extracted = findings(*contents, without_audio_records, name);
    require(extracted.empty(),
            std::string(name) + " extracted sidecar has no findings:" + describe(extracted));
    require_finding(findings(*contents,
                             [&](auto& edited) {
                               without_audio_records(edited);
                               source_of(edited)["sample_rate_hz"] = 2 * kSecond;
                             },
                             name),
                    std::string(name) + " extracted sidecar at another rate",
                    kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1), kUnconfirmed);
  }
  // Speaker three then has to name its microphone's audio itself.
  require_finding(findings(microphone_package(),
                           [](auto& edited) {
                             edited.audio_absence.reset();
                             speaker_record(edited, kSpeakerThree)["voice_embedding"].erase(
                                 "source_audio_ref");
                           },
                           "unnamed"),
                  "an extracted sidecar's unnamed microphone source",
                  kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 3),
                  "microphone stream has no analysis audio");
  require_finding(findings(diarized_package(),
                           [&](auto& contents) {
                             waveform_to(end_us)(contents);
                             rename_source(contents, kMissingRef);
                           },
                           "other-source"),
                  "a sidecar's other source", kCodeSpeakerVoiceEvidenceInvalid,
                  line(kSpeakersPath, 1), kWrongSpeakerSource);
}

// A .svp that calls itself a sidecar is still a full package.
void test_full_package_posing_as_a_sidecar() {
  auto contents = diarized_package();
  contents.audio.clear();
  contents.waveform = {
      {{"id", "waveform_000001"}, {"start_us", 0}, {"end_us", sample_time_us(kAnalyzedSamples)}}};
  require_finding(posing_sidecar_voice_findings(contents, "posing"), "a .svp posing as a sidecar",
                  kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1), kUnconfirmed);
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
  // Without the stream map nothing says which audio a speaker is on.
  require_rejected(
      microphone_package(),
      [&](auto& contents) {
        no_source(contents);
        contents.audio_absence.reset();
      },
      "microphones-without-a-map", kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 1),
      "microphone stream has no analysis audio (3 records");
  // The mix of every microphone is nobody's stream.
  require_rejected(
      microphone_package(),
      [&](auto& contents) {
        voice(contents, kSpeakerOne)["source_audio_ref"] = kAnalysisRef;
        source_of(contents)["source_audio_ref"] = kAnalysisRef;
      },
      "microphone-source-is-the-mix", kCodeSpeakerVoiceEvidenceInvalid, line(kProcessorsPath, 1),
      kWrongListedSource);
  require_rejected(
      microphone_package(),
      [](auto& contents) { contents.audio.erase(microphone_audio_ref(1)); },
      "microphone-wav-missing", kCodeSpeakerVoiceEvidenceInvalid, line(kSpeakersPath, 2),
      kUnconfirmed);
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

}  // namespace

int main() {
  try {
    require_accepted(microphone_package(), [](auto&) {}, "microphone");
    test_unproven_timelines();
    test_other_sources();
    test_repeated_sources();
    test_sidecar_timelines();
    test_full_package_posing_as_a_sidecar();
    test_microphone_sources();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
