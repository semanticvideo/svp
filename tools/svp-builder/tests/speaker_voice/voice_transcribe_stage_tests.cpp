// The transcribe stage, run for real over the controlled sherpa-onnx with
// words supplied as if a worker had decoded them: what it stages, and what it
// says, when the voice extractor does not work.

#include "audio_stage.hpp"
#include "audio_task_runtime.hpp"
#include "controlled_sherpa.hpp"
#include "embedding_test_package.hpp"
#include "engine/audio_work_dispatch.hpp"
#include "model_cache_test_fixture.hpp"
#include "speaker_voice/voice_failures.hpp"
#include "speaker_voice/voice_model_bundle.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_coverage_category.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::builder;
using namespace svp::builder::test;
using svp::audio::test::ControlledSherpa;
using svp::validation::test::read_jsonl;
using svp::validation::test::require;
using Json = nlohmann::json;

constexpr auto kDimension = static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension);
constexpr std::int64_t kTurn = 2 * kLongSpeech;

// Bundles that let the speech boundary hand its chunks out; nothing loads
// them, because every chunk's words come from the dispatcher.
void write_speech_bundles(const fs::path& model_cache) {
  const std::string speech = svp::models::kWhisperSmallEnglishModelId;
  (void)write_valid_model_bundle(model_cache / speech, speech);
  const std::string activity = svp::audio::AsrExecutionBoundary{}.vad_model_id;
  const fs::path root = model_cache / activity;
  Json manifest = write_valid_model_bundle(root, activity);
  manifest["runtime"] = "whisper.cpp";
  manifest["format"] = "ggml";
  for (Json& file : manifest["files"]) {
    if (file["role"] != "model") continue;
    file["path"] = "ggml-activity.bin";
    file["role"] = "vad_weights";
  }
  write_text(root / "ggml-activity.bin", "synthetic model bytes\n");
  write_text(root / "model.svpmodel.json", manifest.dump(2) + "\n");
}

class EventSink : public BuildProgressSink {
 public:
  void emit(const ProgressEvent& event) override {
    events.push_back(event);
    if (on_event) on_event(event);
  }
  [[nodiscard]] bool saw(ProgressEventKind kind, ProgressStageId stage) const {
    return std::any_of(events.begin(), events.end(), [&](const ProgressEvent& event) {
      return event.kind == kind && event.stage_id == stage;
    });
  }
  std::vector<ProgressEvent> events;
  std::function<void(const ProgressEvent&)> on_event;
};

// Two people, a word each, and the stage over them.
class Stage {
 public:
  Stage() : staging_("stage") {
    staging_.write_audio(kAnalysisRef, {{kTurn, kLevelOne}, {kTurn, kLevelTwo}});
    write_speech_bundles(staging_.model_cache());
    std::ofstream(library()) << "the controlled library";
    options.model_cache_dir = staging_.model_cache();
  }

  [[nodiscard]] fs::path library() const { return staging_.scratch() / "library"; }
  [[nodiscard]] fs::path voice_model() const {
    return staging_.model_cache() / svp::models::kSherpaOnnxDiarizationModelId / kVoiceModelFile;
  }

  // `windows_as_tasks`: the diarization windows run as this Mac's tasks.
  std::optional<AudioStageExit> run(bool windows_as_tasks = false) {
    const BuildStageExecutionPlan stage_plan{.run_audio = true};
    svp::media::MediaIngestPlan plan;
    plan.probe.container_timing = svp::media::StreamTiming{
        .timebase = {1, svp::audio::voice_selection::kVoiceContractSampleRateHz},
        .duration_pts = 2 * kTurn};
    svp::models::ThreadPlan threads;
    threads.sherpa = {.segmentation = 1, .embedding = 1};
    const fs::path staging_dir = staging_.dir();
    BuildPipelineContext context{options, stage_plan, plan,   staging_dir, threads,
                                 true,    output,     {},     events};
    engine::AudioWorkDispatch dispatch;
    dispatch.asr_chunks = [this](const std::vector<svp::audio::AsrChunkWork>& works, const auto&) {
      std::vector<std::vector<std::optional<svp::audio::AsrChunkOutcome>>> outcomes;
      for (const svp::audio::AsrChunkWork& work : works) {
        outcomes.emplace_back(work.chunks.size(), svp::audio::AsrChunkOutcome{.ran = true});
        if (!words_spoken) continue;
        outcomes.back().front()->words = {word_at(kSecond, 2 * kSecond),
                                          word_at(kTurn + kSecond, kTurn + 2 * kSecond)};
      }
      return std::optional(std::move(outcomes));
    };
    svp::audio::tasks::test::TaskRuntime runtime(staging_.model_cache(), staging_.scratch(), true);
    const svp::audio::DiarizationWindowDispatch windows =
        svp::audio::tasks::test::dispatch_windows_as_tasks(runtime, tasks_run);
    if (windows_as_tasks) {
      dispatch.diarization_windows =
          [this, &windows](const std::vector<svp::audio::DiarizationWindowWork>& works,
                           const auto& on_progress) {
            std::vector<std::vector<std::optional<svp::audio::DiarizationWindowMap>>> maps;
            for (const auto& work : works) maps.push_back(*windows(work, on_progress));
            if (after_windows) after_windows();
            return std::optional(std::move(maps));
          };
    }
    return run_audio_transcribe_stage(
        context, {.audio_json = {{"blockers", Json::array()}}, .analysis_audio_written = true},
        &dispatch);
  }

  [[nodiscard]] bool has_transcript() const {
    return fs::exists(staging_.dir() / "transcript" / "transcript.json");
  }
  [[nodiscard]] Json transcript() const {
    std::ifstream input(staging_.dir() / "transcript" / "transcript.json");
    return Json::parse(input);
  }
  [[nodiscard]] std::vector<Json> records(const std::string& name) const {
    return read_jsonl(staging_.dir() / "transcript" / name);
  }

  BuildPipelineOptions options;
  EventSink events;
  Json output;
  std::size_t tasks_run = 0;
  // False: every chunk completes without a word.
  bool words_spoken = true;
  // Happens once the windows' tasks are done.
  std::function<void()> after_windows;

 private:
  VoiceStaging staging_;
};

bool advises_voice_embeddings_off(const AudioStageExit& exit) {
  return exit.reason.find(svp::package::kVoiceEmbeddingsSwitch.flag) != std::string::npos;
}

void test_working_extractor_names_both_speakers() {
  for (const bool windows_as_tasks : {false, true}) {
    Stage stage;
    const ControlledSherpa sherpa(kDimension, stage.library());
    const auto exit = stage.run(windows_as_tasks);
    require(!exit, "the stage completes" + (exit ? ": " + exit->reason : std::string()));
    require(stage.tasks_run == (windows_as_tasks ? 1U : 0U), "the window ran where it should");
    const Json transcript = stage.transcript();
    require(transcript["asr_status"] == "ran" && transcript["diarization"]["status"] == "ran" &&
                transcript["speaker_count"] == 2,
            "both speakers are in the transcript");
    const auto words = stage.records("words.jsonl");
    require(words.size() == 2 && words.front()["speaker_id"] == std::string(kSpeakerOne) &&
                words.back()["speaker_id"] == std::string(kSpeakerTwo),
            "each word has its own speaker");
  }
}

// The build stops, whether or not the package wants voice vectors.
void test_without_a_working_extractor_the_stage_stops() {
  for (const VoiceFailure& failure : voice_failures()) {
    for (const bool voice_embeddings : {false, true}) {
      for (const bool windows_as_tasks : {false, true}) {
        const std::string what = failure.name + (voice_embeddings ? ", voices on" : ", voices off") +
                                 (windows_as_tasks ? ", dispatched" : "");
        Stage stage;
        stage.options.capability_switches.voice_embeddings = voice_embeddings;
        ControlledSherpa sherpa(kDimension, stage.library());
        failure.apply(sherpa);
        const auto exit = stage.run(windows_as_tasks);
        require(exit && exit->exit_code == kBuildFailedExitCode && !exit->reason.empty(),
                what + ": the build fails with a reason");
        require(!advises_voice_embeddings_off(*exit),
                what + ": leaving voice vectors out is not offered as a fix");
        require(stage.events.saw(ProgressEventKind::stage_failed, ProgressStageId::diarization) &&
                    !stage.events.saw(ProgressEventKind::stage_completed,
                                      ProgressStageId::diarization),
                what + ": the diarization stage failed");
        require(!stage.has_transcript() && stage.tasks_run == 0, what + ": nothing is staged");
      }
    }
  }
}

// The chunks of a wordless transcript can come from other Macs, but whether
// anyone spoke is always detected here. This cache's activity model is not a
// real one, so detection fails, and that is a blocked transcript, never one
// without speech.
void test_failed_speech_detection_is_never_the_absence_of_speech() {
  Stage stage;
  stage.words_spoken = false;
  const ControlledSherpa sherpa(kDimension, stage.library());
  const auto exit = stage.run();
  require(!exit, "the stage completes" + (exit ? ": " + exit->reason : std::string()));
  const Json transcript = stage.transcript();
  require(transcript["asr_status"] == "blocked" && transcript["blockers"].size() == 1,
          "the transcript is blocked, and says why");
  require(transcript["language"]["primary"] == "und" &&
              transcript["language"]["mode"] == "undetermined",
          "its language is undetermined");
  require(stage.records("speech_regions.jsonl").empty() && stage.records("speakers.jsonl").empty(),
          "nothing else is claimed");
}

void test_allowed_fallback_is_staged_as_a_fallback() {
  for (const VoiceFailure& failure : voice_failures()) {
    for (const bool voice_embeddings : {false, true}) {
      const std::string what = failure.name + (voice_embeddings ? ", voices on" : ", voices off");
      Stage stage;
      stage.options.allow_fallback_diarization = true;
      stage.options.capability_switches.voice_embeddings = voice_embeddings;
      ControlledSherpa sherpa(kDimension, stage.library());
      failure.apply(sherpa);
      const auto exit = stage.run();
      require(!exit, what + ": the stage completes" + (exit ? ": " + exit->reason : ""));
      const Json transcript = stage.transcript();
      const Json& diarization = transcript["diarization"];
      require(diarization["status"] == "fallback_one_speaker" &&
                  diarization["one_speaker_fallback"] == true && !diarization["blockers"].empty(),
              what + ": the transcript says the speaker is a fallback, and why");
      require(transcript["asr_limitations"]["speaker_mode"] == "one_speaker_fallback",
              what + ": the words are not called diarized");
      const auto speakers = stage.records("speakers.jsonl");
      require(speakers.size() == 1 && speakers.front()["voice_embedding"]["status"] ==
                                          (voice_embeddings ? "diarization_fallback"
                                                            : "omitted_by_request"),
              what + ": the fabricated speaker has no voice");
      const Json& boundary = stage.output["audio_foundation"]["diarization_execution_boundary"];
      require(boundary["diarization_status"] == "fallback_one_speaker" &&
                  stage.output["audio_foundation"]["blockers"].size() >= boundary["blockers"].size(),
              what + ": the build output says so too");
    }
  }
}

// The windows were measured on another Mac, and this one's extractor then
// returns nothing for the words.
void test_words_that_cannot_be_compared_are_never_called_compared() {
  for (const bool allow_fallback : {false, true}) {
    for (const bool voice_embeddings : {false, true}) {
      Stage stage;
      stage.options.allow_fallback_diarization = allow_fallback;
      stage.options.capability_switches.voice_embeddings = voice_embeddings;
      ControlledSherpa sherpa(kDimension, stage.library());
      stage.after_windows = [&] { sherpa.extractor_returns = false; };
      const auto exit = stage.run(true);
      require(stage.tasks_run == 1, "the window was mapped by a task");
      if (allow_fallback) {
        require(!exit, "the stage completes" + (exit ? ": " + exit->reason : std::string()));
        const Json transcript = stage.transcript();
        require(transcript["diarization"]["status"] == "fallback_one_speaker" &&
                    !transcript["diarization"]["blockers"].empty() &&
                    transcript["asr_limitations"]["speaker_mode"] == "one_speaker_fallback",
                "the speaker is a marked fallback, with the cause");
      } else {
        require(exit && exit->exit_code == kBuildFailedExitCode && !stage.has_transcript(),
                "the build stops and stages no transcript");
        require(!advises_voice_embeddings_off(*exit),
                "leaving voice vectors out is not offered as a fix");
      }
    }
  }
}

// Leaving voice vectors out only helps a build that can do without the
// extractor, or whose problem is not the extractor.
void test_voice_failures_advise_only_what_helps() {
  {
    Stage stage;
    ControlledSherpa sherpa(kDimension, stage.library());
    stage.events.on_event = [&](const ProgressEvent& event) {
      if (event.kind == ProgressEventKind::stage_completed &&
          event.stage_id == ProgressStageId::diarization) {
        sherpa.extractor_returns = false;
      }
    };
    const auto exit = stage.run();
    require(exit && !advises_voice_embeddings_off(*exit),
            "diarization needs the extractor that failed");
  }
  {
    Stage stage;
    stage.options.force_single_speaker = true;
    ControlledSherpa sherpa(kDimension, stage.library());
    sherpa.extractor_loads = false;
    const auto exit = stage.run();
    require(exit && advises_voice_embeddings_off(*exit),
            "a declared single speaker can do without the extractor");
  }
  {
    Stage stage;
    const ControlledSherpa sherpa(kDimension, stage.library());
    std::ofstream(stage.voice_model(), std::ios::app) << "changed";
    const auto exit = stage.run();
    require(exit && advises_voice_embeddings_off(*exit),
            "a model bundle that does not verify is not the extractor");
  }
}

}  // namespace

int main() {
  try {
    test_working_extractor_names_both_speakers();
    test_without_a_working_extractor_the_stage_stops();
    test_failed_speech_detection_is_never_the_absence_of_speech();
    test_allowed_fallback_is_staged_as_a_fallback();
    test_words_that_cannot_be_compared_are_never_called_compared();
    test_voice_failures_advise_only_what_helps();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
