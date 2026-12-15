// The speaker voice producer (RC2 §11.4, §16.2.8), run for real over the
// controlled sherpa-onnx: what it feeds the extractor and records in every
// diarization mode, that the validator accepts its output, that the output
// does not depend on where the diarization windows ran, and that a missing
// extractor is a failure, never an omission.

#include "controlled_sherpa.hpp"
#include "audio_task_runtime.hpp"
#include "embedding_test_package.hpp"
#include "speaker_voice/voice_model_bundle.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace selection = svp::audio::voice_selection;
using namespace svp::builder::test;
using svp::audio::test::ControlledSherpa;
using svp::audio::test::NoSherpa;
using svp::audio::test::together;
using svp::validation::test::read_jsonl;
using svp::validation::test::require;

constexpr auto kDimension = static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension);
const std::string kUnknown(selection::kUnassignedSpeakerId);

void require_clean(const VoicePackageContents& contents, const std::string& name) {
  const auto findings = voice_findings(contents, name);
  require(findings.empty(), name + " has no findings:" + describe(findings));
}

void require_only_omission(const VoicePackageContents& contents, const std::string& name) {
  const auto findings = voice_findings(contents, name);
  require(findings.size() == 1 &&
              findings.front().code == svp::validation::kCodeEmbeddingOmittedByRequest,
          name + " is only reported as omitted:" + describe(findings));
}

// The controlled extractor's vector for audio at one level.
std::vector<float> level_vector(std::int16_t level) {
  std::vector<float> vector(svp::audio::kVoiceEmbeddingDimension, 0.0F);
  vector.at(static_cast<std::size_t>(level)) = 1.0F;
  return vector;
}

const svp::audio::SpeakerVoiceVector& vector_of(const svp::audio::SpeakerVoiceEmbeddingRun& run,
                                                std::string_view input_ref) {
  const auto found = std::find_if(run.vectors.begin(), run.vectors.end(),
                                  [&](const auto& vector) { return vector.input_ref == input_ref; });
  require(found != run.vectors.end(), "a vector for " + std::string(input_ref));
  return *found;
}

void test_diarized_speakers() {
  ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("diarized");
  stage_diarized_voice(staging);
  const auto run = staging.embed();

  require(sherpa.extractor_inputs.size() == 1 &&
              sherpa.extractor_inputs.front() == level_samples({{kLongSpeech, kLevelOne}}),
          "the extractor runs once, on speaker one's selected samples");
  require(run.vectors.size() == 2, "one speaker and one observation have vectors");
  const auto& speaker = vector_of(run, kSpeakerOne);
  require(speaker.vector == level_vector(kLevelOne) && speaker.start_us == 0 &&
              speaker.end_us == sample_time_us(kLongSpeech),
          "speaker one's vector spans its selected samples");
  require(run.vectors.back().vector == staging.observations.front().embedding,
          "the observation keeps the vector diarization computed");

  auto contents = voice_package(staging, run);
  require(speaker_record(contents, kSpeakerTwo)["voice_embedding"]["status"] ==
              "insufficient_speech",
          "the brief speaker has too little speech");
  require(contents.observations->size() == 2 &&
              !contents.observations->back().contains("start_us"),
          "an observation fed nothing has no interval");
  require((*contents.processor)["model_file_blake3"] == run.model.model_file_blake3 &&
              !run.model.model_file_blake3.empty(),
          "the processor record names the voice model file");
  require_clean(contents, "producer-diarized");
}

// Each microphone speaker is heard on its own stream, not in the mix.
void test_microphone_speakers() {
  ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("microphone");
  stage_microphone_voice(staging);
  const auto run = staging.embed();

  require(run.vectors.size() == 2 &&
              vector_of(run, kSpeakerOne).vector == level_vector(kLevelOne) &&
              vector_of(run, kSpeakerTwo).vector == level_vector(kLevelTwo),
          "each speaker is embedded from its own microphone, and speech at the same time on "
          "another microphone is no overlap");
  auto contents = voice_package(staging, run);
  for (const int microphone : {0, 1}) {
    const auto id = microphone == 0 ? kSpeakerOne : kSpeakerTwo;
    require(speaker_record(contents, id)["voice_embedding"]["source_audio_ref"] ==
                microphone_audio_ref(microphone),
            "the speaker records its stream's audio");
  }
  require(contents.observations.has_value() && contents.observations->empty() &&
              (*contents.processor)["observation_coverage"] == "not_applicable",
          "microphone mode has no observations");
  require_clean(contents, "producer-microphone");
}

void test_declared_single_speaker() {
  ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("declared");
  constexpr std::int64_t kPause = kSecond / 2;
  stage_one_speaker_voice(
      staging, "user_declared_single_speaker",
      {word_at(0, kSecond), word_at(kSecond + kPause, 2 * kSecond + kPause)});
  const auto run = staging.embed();

  require(sherpa.extractor_inputs.size() == 1 &&
              sherpa.extractor_inputs.front().size() == static_cast<std::size_t>(2 * kSecond),
          "only the observed words are evidence, never the generated full-length segment");
  auto contents = voice_package(staging, run);
  const auto& voice = speaker_record(contents, kSpeakerOne)["voice_embedding"];
  require(voice["status"] == "embedded" &&
              voice["evidence_kind"] == "declared_single_speaker_words" &&
              voice["selected_sample_ranges"] ==
                  nlohmann::json({{0, kSecond}, {kSecond + kPause, 2 * kSecond + kPause}}),
          "the declared speaker is embedded from its word spans");
  require_clean(contents, "producer-declared");
}

// The fallback speaker is fabricated: nothing runs, so neither the library
// nor a model has to exist, as --allow-fallback-diarization promises.
void test_fallback_speaker() {
  NoSherpa none;
  VoiceStaging staging("fallback");
  stage_one_speaker_voice(staging, "fallback_one_speaker", {word_at(0, kLongSpeech)});
  fs::remove_all(staging.model_cache());
  const auto run = staging.embed();
  require(run.vectors.empty() && run.processor_record.is_null(), "nothing is embedded");
  auto contents = voice_package(staging, run);
  require(speaker_record(contents, kSpeakerOne)["voice_embedding"] ==
              nlohmann::json{{"status", "diarization_fallback"}},
          "the fallback speaker records only its status");
  require_clean(contents, "producer-fallback");
}

// A blocked transcript carries no speakers, so the observations diarization
// made name none and nothing is written for them (RC2 §16.2.3 rule 3).
void test_blocked_transcript() {
  ControlledSherpa sherpa(kDimension);
  VoiceStaging staging("blocked");
  stage_diarized_voice(staging);
  svp::audio::AsrExecutionBoundary blocked;
  blocked.asr_status = svp::audio::AsrStatus::blocked;
  blocked.diarization_status = "ran";
  blocked.speaker_segments = {segment_at(kSpeakerOne, 0, kLongSpeech)};
  staging.write_transcript(blocked);

  const auto run = staging.embed();
  require(run.vectors.empty() && run.processor_record.is_null() && sherpa.extractor_inputs.empty(),
          "a blocked transcript has no voice vectors, set or processor record");
  const auto contents = voice_package(staging, run);
  require(contents.speakers.empty() && contents.observations.has_value() &&
              contents.observations->empty(),
          "a blocked transcript has no speakers and no observation records");
  const auto findings = voice_findings(contents, "producer-blocked");
  // Neither the speakers nor the words of a blocked transcript are known.
  constexpr auto kMissing = svp::validation::kCodeEmbeddingRequiredCoverageMissing;
  require(findings.size() == 3 &&
              svp::validation::test::has_finding(findings, kMissing, kVoiceCoveragePath) &&
              svp::validation::test::has_finding(findings, kMissing, kChunkCoveragePath) &&
              svp::validation::test::has_finding(findings, kMissing, kSceneTextCoveragePath),
          "only the missing coverage is reported:" + describe(findings));
}

// The transcript writer gives a word far from every speaker segment to
// speaker_unknown, which is not one person.
void stage_unassigned_word(VoiceStaging& staging) {
  // Past the writer's tolerance from both speakers' segments.
  constexpr std::int64_t kFarStart = 6 * kSecond;
  staging.write_audio(kAnalysisRef, {{kLongSpeech, kLevelOne},
                                     {kLongSpeech, kLevelTwo},
                                     {kFarStart - 2 * kLongSpeech, 0},
                                     {kLongSpeech, kLevelThree}});
  svp::audio::AsrExecutionBoundary boundary;
  boundary.asr_status = svp::audio::AsrStatus::ran;
  boundary.diarization_status = "ran";
  boundary.one_speaker_mode = false;
  boundary.speaker_count = 2;
  boundary.speaker_segments = {segment_at(kSpeakerOne, 0, kLongSpeech),
                               segment_at(kSpeakerTwo, kLongSpeech, 2 * kLongSpeech)};
  boundary.reconciled_words = {word_at(0, kSecond), word_at(kLongSpeech, kLongSpeech + kSecond),
                               word_at(kFarStart, kFarStart + kLongSpeech)};
  boundary.reconciled_word_count = boundary.reconciled_words.size();
  staging.write_transcript(boundary);
}

void test_unassigned_words() {
  ControlledSherpa sherpa(kDimension);
  {
    VoiceStaging staging("unassigned");
    stage_unassigned_word(staging);
    const auto run = staging.embed();
    require(run.vectors.size() == 2, "only the two diarized speakers have vectors");
    auto contents = voice_package(staging, run);
    const auto& voice = speaker_record(contents, kUnknown)["voice_embedding"];
    require(voice["status"] == "insufficient_speech" && voice["eligible_sample_count"] == 0 &&
                voice["selected_sample_count"] == 0 && !voice.contains("source_audio_ref"),
            "speaker_unknown has no voice evidence");
    require_clean(contents, "producer-unassigned");
  }
  VoiceStaging staging("unassigned-off");
  stage_unassigned_word(staging);
  auto contents = omitted_voice_package(staging);
  (void)speaker_record(contents, kUnknown);
  require_only_omission(contents, "producer-unassigned-off");
}

// --voice-embeddings=off writes the omission on every speaker and nothing
// else.
void test_omission() {
  VoiceStaging staging("off");
  stage_diarized_voice(staging);
  const auto contents = omitted_voice_package(staging);
  require(contents.speakers.size() == 2 && !contents.observations.has_value(),
          "every speaker is kept and no observation file is written");
  for (const auto& speaker : contents.speakers) {
    require(speaker["voice_embedding"] == nlohmann::json{{"status", "omitted_by_request"}},
            "each speaker records only the omission");
  }
  require_only_omission(contents, "producer-off");
}

void require_failure(const VoiceStaging& staging, const std::string& what) {
  try {
    (void)staging.embed();
  } catch (const svp::audio::SpeakerVoiceEmbeddingError&) {
    const auto speakers = read_jsonl(staging.dir() / svp::audio::kSpeakersEntry);
    require(std::none_of(speakers.begin(), speakers.end(),
                         [](const auto& speaker) { return speaker.contains("voice_embedding"); }),
            what + ": no speaker outcome is recorded");
    return;
  }
  require(false, what + " fails voice embedding");
}

void test_missing_extractor_is_a_failure() {
  VoiceStaging staging("missing");
  stage_diarized_voice(staging);
  {
    NoSherpa none;
    require_failure(staging, "a missing sherpa-onnx library");
  }
  ControlledSherpa sherpa(kDimension);
  sherpa.extractor_loads = false;
  require_failure(staging, "an extractor that does not load");
  sherpa.extractor_loads = true;
  sherpa.extractor_returns = false;
  require_failure(staging, "an extractor that returns no vector on sufficient input");
  sherpa.extractor_returns = true;
  staging.observations.front().status = svp::audio::DiarizationEmbeddingStatus::extractor_failed;
  require_failure(staging, "an extractor failure on an observation");
  staging.observations.front().status = svp::audio::DiarizationEmbeddingStatus::embedded;
  const fs::path bundle = staging.model_cache() / svp::models::kSherpaOnnxDiarizationModelId;
  std::ofstream(bundle / kVoiceModelFile, std::ios::app) << "changed";
  require_failure(staging, "a model file that does not match its bundle");
  fs::remove_all(bundle);
  require_failure(staging, "a missing model bundle");
}

// --- Where the windows ran ---------------------------------------------------

std::string file_bytes(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

struct VoiceOutput {
  std::string speakers;
  std::string observations;
  nlohmann::json processor;
  std::vector<svp::audio::SpeakerVoiceVector> vectors;
};

void require_same_output(const VoiceOutput& expected, const VoiceOutput& actual,
                         const std::string& what) {
  require(actual.speakers == expected.speakers, what + ": the speaker records are identical");
  require(actual.observations == expected.observations,
          what + ": the observation records are identical");
  require(actual.processor == expected.processor, what + ": the processor record is identical");
  require(actual.vectors.size() == expected.vectors.size(), what + ": the vector count is equal");
  for (std::size_t index = 0; index < expected.vectors.size(); ++index) {
    const auto& left = expected.vectors[index];
    const auto& right = actual.vectors[index];
    require(left.input_kind == right.input_kind && left.input_ref == right.input_ref &&
                left.source_order == right.source_order && left.start_us == right.start_us &&
                left.end_us == right.end_us && left.vector == right.vector,
            what + ": the vector of " + left.input_ref + " is identical");
  }
}

// Diarization over three windows gives one voice output whether every window
// is mapped here, every window comes from a task, or the two are mixed.
void test_output_does_not_depend_on_where_windows_ran() {
  constexpr std::int64_t kWindow = kVoicePolicy.window_grid_samples;
  constexpr std::int64_t kTurn = 20 * kSecond;
  constexpr std::int64_t kPause = 2 * kSecond;
  // Speaker two briefly talks under speaker one, who talks before and after
  // it for longer than a feed piece.
  constexpr std::int64_t kUnder = kSecond;
  constexpr std::int64_t kBeforeUnder = 12 * kSecond;
  std::vector<LevelRun> audio;
  for (std::int64_t length = 0; length <= 2 * kWindow + kTurn; length += 2 * (kTurn + kPause)) {
    audio.insert(audio.end(),
                 {{kBeforeUnder, kLevelOne},
                  {kUnder, together(kLevelOne, kLevelTwo)},
                  {kTurn - kBeforeUnder - kUnder, kLevelOne},
                  {kPause, 0},
                  {kTurn, kLevelTwo},
                  {kPause, 0}});
  }
  VoiceStaging staging("windows");
  staging.write_audio(kAnalysisRef, audio);
  const fs::path library = staging.scratch() / "library";
  std::ofstream(library) << "the controlled library";
  ControlledSherpa sherpa(kDimension, library);
  svp::audio::tasks::test::TaskRuntime runtime(staging.model_cache(), staging.scratch(), false);
  const std::vector<svp::audio::AsrWord> words{word_at(kSecond, 2 * kSecond),
                                               word_at(kTurn + kPause + kSecond,
                                                       kTurn + kPause + 2 * kSecond)};

  std::size_t tasks_run = 0;
  const auto output = [&](const svp::audio::DiarizationWindowDispatch& dispatch) {
    staging.diarize(words, dispatch);
    auto run = staging.embed();
    return VoiceOutput{
        .speakers = file_bytes(staging.dir() / svp::audio::kSpeakersEntry),
        .observations = file_bytes(staging.dir() / svp::audio::kSpeakerVoiceObservationsEntry),
        .processor = run.processor_record,
        .vectors = std::move(run.vectors)};
  };
  const VoiceOutput local = output({});
  const VoiceOutput dispatched =
      output(svp::audio::tasks::test::dispatch_windows_as_tasks(runtime, tasks_run));
  require(tasks_run == 3, "every window ran as a task");
  tasks_run = 0;
  const VoiceOutput mixed = output(svp::audio::tasks::test::dispatch_windows_as_tasks(
      runtime, tasks_run, [](std::size_t window) { return window == 1; }));
  require(tasks_run == 2, "one window was left to this process");
  require_same_output(local, dispatched, "all windows as tasks");
  require_same_output(local, mixed, "some windows as tasks");

  const auto contents = voice_package(staging, staging.embed());
  // Every window contributes observations that name their speaker.
  std::set<std::size_t> windows;
  std::set<std::string> statuses;
  for (const auto& record : *contents.observations) {
    require(record["speaker_ids"].size() == 1, "each observation has its speaker");
    require((record["status"] == "embedded") == !record["sampled_sample_ranges"].empty(),
            "only speech nobody else overlaps is a voice");
    statuses.insert(record["status"].get<std::string>());
    windows.insert(record["window_index"].get<std::size_t>());
  }
  require(statuses == std::set<std::string>{"embedded", "below_minimum"},
          "somebody is heard alone and somebody only under somebody else");
  require(windows == std::set<std::size_t>{0, 1, 2} && contents.speakers.size() == 2,
          "both speakers, with observations in every window");
  require_clean(contents, "producer-windows");
}

}  // namespace

int main() {
  try {
    test_diarized_speakers();
    test_microphone_speakers();
    test_declared_single_speaker();
    test_fallback_speaker();
    test_blocked_transcript();
    test_unassigned_words();
    test_omission();
    test_missing_extractor_is_a_failure();
    test_output_does_not_depend_on_where_windows_ran();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
