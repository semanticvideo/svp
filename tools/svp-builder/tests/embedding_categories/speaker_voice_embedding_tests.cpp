// Owned by Wave 2 area E (#223 speaker voice): the area's tests.
//
// Speaker voice embeddings (RC2 §11.4, §16.2.8): the join runs after the
// audio transcription task in every lane mode; the validator accepts the
// producer's speaker and observation records, replays the speaker selection
// and rejects contradicted evidence, missing vectors, a blocked transcript
// and output left behind by a recorded omission; the off switch records the
// omission; and voice output does not depend on how work was partitioned.

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_category_validations.hpp"
#include "embedding_model_hashes.hpp"
#include "model_cache_test_fixture.hpp"
#include "embedding_test_package.hpp"
#include "engine/build_task_graph.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_task_plan.hpp"
#include "engine/tracking_window_plan.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/models/hash.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/speaker_voice_embedding_references.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"
#include "svp/vision/tasks/track_window_task.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace selection = svp::audio::voice_selection;
using namespace svp::validation;
using namespace svp::validation::test;
using svp::package::EmbeddingInputKind;
using Category = svp::package::EmbeddingCoverageCategory;

constexpr const selection::SpeakerVoiceSelectionPolicy& kPolicy =
    selection::kBoundedFinalSpeakerPcmV1;
constexpr std::string_view kAnalysisRef = "media/audio/analysis_mono_16k.wav";
constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;
// The analysis waveform's length: long enough for one speaker to pass the
// selection minimum and another to stay below it.
constexpr std::int64_t kAnalyzedSeconds = 3;
constexpr selection::VoiceSampleTimeline kTimeline{
    .sample_rate_hz = selection::kVoiceContractSampleRateHz,
    .media_time_origin_us = 0,
    .analyzed_sample_count = kAnalyzedSeconds * selection::kVoiceContractSampleRateHz};

constexpr std::string_view kSpeakerOne = "speaker_0001";
constexpr std::string_view kSpeakerTwo = "speaker_0002";
// Speaker one talks for two seconds; speaker two then talks for half the
// span minimum, so its only fragment is dropped (RC2 §16.2.8 step 2).
constexpr std::int64_t kSpeakerOneEndUs = 2 * kMicrosecondsPerSecond;
constexpr std::int64_t kShortSpeechUs =
    kPolicy.min_span_samples / 2 * kMicrosecondsPerSecond / selection::kVoiceContractSampleRateHz;
// The embedded observation was fed ten times the minimum, from sample zero.
constexpr std::int64_t kObservationSamples = 10 * kPolicy.min_selected_speech_samples;
constexpr std::string_view kDiarizationProcessorId = "proc_sherpa_diar_0001";

const std::string kIndexPath = "/embeddings/embeddings.index.jsonl";
const std::string kSetsPath = "/embeddings/embedding_sets.json";

std::int64_t microseconds_of(std::int64_t samples) {
  return samples * kMicrosecondsPerSecond / selection::kVoiceContractSampleRateHz;
}

// --- The join follows the audio transcription task -------------------------

struct LaneMode {
  std::string name;
  bool serial = false;
  std::size_t heavy_lanes = 1;
};

std::vector<LaneMode> lane_modes() {
  return {{"serial", true, 1}, {"one heavy lane", false, 1}, {"overlapped lanes", false, 2}};
}

bool reaches(const svp::exec::TaskGraph& graph, const std::string& from, const std::string& to) {
  std::set<std::string> seen{from};
  std::deque<std::string> pending{from};
  while (!pending.empty()) {
    const auto id = pending.front();
    pending.pop_front();
    if (id == to) return true;
    const auto index = graph.find(id);
    require(index.has_value(), "graph task " + id);
    for (const auto& dependency : graph.node(*index).spec.depends_on) {
      if (seen.insert(dependency).second) pending.push_back(dependency);
    }
  }
  return false;
}

// A tracking stage split into window tasks, as a --distributed build plans
// it (tracking_window_plan.hpp). Every value but the window plan is made up.
struct SplitTracking {
  svp::builder::engine::TrackingWorkPlan work;
  svp::vision::FrameCatalog catalog;
};

SplitTracking split_tracking() {
  SplitTracking split;
  auto& work = split.work;
  work.options.quality = svp::vision::VisualTrackingQuality::low;
  work.options.detector.threads = {.intra_op = 1, .inter_op = 1};
  work.options.depth_threads = {.intra_op = 1, .inter_op = 1};
  work.options.embedding_threads = {.intra_op = 1, .inter_op = 1};
  const auto policy = svp::vision::visual_tracking_quality_policy(work.options.quality);
  work.plan.sampling = svp::vision::visual_entity_sampling_options(policy);
  work.plan.depth_schedule.periodic_interval_us = policy.depth_interval_us;
  // A minute of video: several windows.
  work.plan.duration_us = 60 * kMicrosecondsPerSecond;
  work.plan.windows =
      svp::vision::make_visual_entity_sampling_plan(work.plan.duration_us, work.plan.sampling);
  svp::exec::Blake3Digest digest{};
  for (const auto& model_id : {work.options.detector.model_id,
                               std::string(svp::vision::tasks::track_window_depth_model_id()),
                               work.options.embedding_model_id}) {
    work.model_refs.push_back({.model_id = model_id,
                               .model_bundle_id = model_id + "@test+blake3_" +
                                                  svp::exec::blake3_hex(digest).substr(0, 12),
                               .bundle_blake3 = digest});
  }
  work.ffmpeg_build = "b3:" + std::string(64, 'c');
  work.frame_width = 640;
  work.frame_height = 360;
  work.source = {.blake3 = digest,
                 .bytes = 1,
                 .media_type = "application/octet-stream",
                 .role = std::string(svp::vision::tasks::kTrackWindowSourceRole)};
  work.source_path = "/nonexistent/source.mp4";
  for (const auto& window : work.plan.windows) {
    for (const std::int64_t timestamp : window.timestamps_us) {
      (void)split.catalog.register_frame(timestamp,
                                         svp::vision::kVisualEntityTrackingFramePurpose);
    }
  }
  split.catalog.lock_to_plan();
  return split;
}

// The voice vectors reach the join as audio_transcribe task states, so the
// join must be ordered after that task in every lane mode, with and without
// microphone streams, as whole stages and with tracking split into windows.
void test_join_follows_audio_transcription_in_every_lane_mode() {
  using namespace svp::builder::engine;
  const std::string join(stage_task_id(StageTaskKind::embeddings));
  const std::string audio(stage_task_id(StageTaskKind::audio_transcribe));
  const SplitTracking tracking = split_tracking();
  for (const auto& mode : lane_modes()) {
    for (const bool microphones : {false, true}) {
      const auto tasks = plan_stage_tasks(
          {.stage_plan = svp::builder::execution_plan_for_stage(
               svp::builder::BuildStage::package_skeleton),
           .serial_pipeline = mode.serial,
           .single_video_heavy_lanes = mode.heavy_lanes,
           .microphone_stream_mode = microphones});
      const std::string label = mode.name + (microphones ? " with microphones" : "");
      const auto whole = make_stage_task_graph(tasks, "bs_test", "b3:inputs");
      require(reaches(whole, join, audio), label + ": the join follows audio transcription");

      const auto windows = make_tracking_window_plan(
          tracking.work, {}, "bs_test", tracking.catalog,
          mode.serial ? TrackingWindowSchedule::stage_ordered
                      : TrackingWindowSchedule::independent,
          tasks);
      const auto split = make_split_build_task_graph(
          tasks, "bs_test", "b3:inputs", SplitStageTasks{.tracking_windows = &windows});
      require(split.size() == whole.size() + windows.nodes.size(),
              label + ": tracking is split into windows");
      require(reaches(split, join, audio),
              label + " with split tracking: the join follows audio transcription");
    }
  }
}

// --- Voice packages ----------------------------------------------------------

const svp::package::EmbeddingSetDescriptor& voice_set() {
  static const svp::package::EmbeddingSetDescriptor set{
      .id = std::string(svp::audio::kVoiceEmbeddingSetId),
      .modality = std::string(svp::audio::kVoiceEmbeddingModality),
      .model_id = svp::models::kSherpaOnnxDiarizationModelId,
      .model_bundle_id = std::string(svp::models::kSherpaOnnxDiarizationModelId) + "@bundle",
      .model_blake3 = std::string(64, 'c'),
      .model_file_blake3 = std::string(64, 'd'),
      .preprocessing_id = std::string(svp::audio::kVoicePreprocessingId),
      .dimension = svp::audio::kVoiceEmbeddingDimension};
  return set;
}

struct EvidenceInterval {
  std::string speaker_id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// One package's speaker voice evidence and outputs, before it is built.
struct VoiceScenario {
  std::string diarization_status = "ran";
  std::string asr_status = "ran";
  std::vector<EvidenceInterval> segments;
  std::vector<nlohmann::json> speakers;
  // nullopt leaves the observation file out.
  std::optional<std::vector<svp::audio::SpeakerVoiceObservationRecord>> observations =
      std::vector<svp::audio::SpeakerVoiceObservationRecord>{};
  std::optional<nlohmann::json> processor;
  std::vector<FixtureRow> voice_rows;
  std::optional<nlohmann::json> coverage = coverage_record();
  // A voice set that no row uses.
  bool unused_voice_set = false;
};

nlohmann::json speaker_record(std::string_view id, std::string_view diarization_status,
                              const svp::audio::SpeakerVoiceOutcome& outcome) {
  nlohmann::json record = {{"id", id},
                           {"display_name", "Speaker"},
                           {"total_speech_us", 0},
                           {"confidence", 1.0},
                           {"processor_id", kDiarizationProcessorId},
                           {"diarization_status", diarization_status},
                           {"voice_embedding", svp::audio::speaker_voice_embedding_json(outcome)}};
  return record;
}

FixtureRow voice_row(EmbeddingInputKind kind, std::string_view input_ref, std::uint64_t order,
                     const selection::MediaEnvelope& envelope, std::uint32_t seed) {
  FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(kind, input_ref);
  fixture.row.set_id = voice_set().id;
  fixture.row.input_kind = kind;
  fixture.row.input_ref = std::string(input_ref);
  fixture.row.source_order = order;
  fixture.row.time =
      svp::package::EmbeddingInterval{.start_us = envelope.start_us, .end_us = envelope.end_us};
  fixture.vector = unit_vector(voice_set().dimension, seed);
  return fixture;
}

// Each speaker's outcome as the producer derives it: the shared selection
// over the speaker's evidence, minus every other speaker's.
std::map<std::string, svp::audio::SpeakerVoiceOutcome> selected_outcomes(
    const std::vector<EvidenceInterval>& segments, const std::vector<std::string>& speakers,
    std::string_view evidence_kind) {
  std::map<std::string, svp::audio::SpeakerVoiceOutcome> outcomes;
  for (const auto& speaker : speakers) {
    std::vector<selection::SampleRange> own;
    std::vector<selection::SampleRange> others;
    for (const auto& segment : segments) {
      const auto range = selection::sample_range_inside(segment.start_us, segment.end_us, kTimeline);
      if (!range.has_value()) continue;
      (segment.speaker_id == speaker ? own : others).push_back(*range);
    }
    const auto selected = selection::select_speaker_voice_samples(
        own, others, kTimeline.analyzed_sample_count, kPolicy);
    auto& outcome = outcomes[speaker];
    outcome.status = selected.meets_minimum
                         ? svp::audio::SpeakerVoiceOutcome::Status::embedded
                         : svp::audio::SpeakerVoiceOutcome::Status::insufficient_speech;
    outcome.evidence_kind = std::string(evidence_kind);
    outcome.source_audio_ref = std::string(kAnalysisRef);
    outcome.eligible_sample_count = selected.eligible_sample_count;
    outcome.selected_sample_count = selected.selected_sample_count;
    for (const auto& range : selected.selected_ranges) {
      outcome.selected_sample_ranges.push_back({.start = range.start, .end = range.end});
    }
  }
  return outcomes;
}

selection::MediaEnvelope envelope_of(const std::vector<svp::audio::DiarizationSampleRange>& ranges) {
  std::vector<selection::SampleRange> converted;
  for (const auto& range : ranges) converted.push_back({.start = range.start, .end = range.end});
  const auto envelope = selection::media_envelope_of(converted, kTimeline);
  require(envelope.has_value(), "selected samples have an envelope");
  return *envelope;
}

nlohmann::json voice_processor(std::string_view diarization_status) {
  const bool observations_apply = diarization_status == "ran";
  nlohmann::json record = {
      {"id", svp::audio::kVoiceEmbeddingProcessorId},
      {"selection_policy",
       {{"id", kPolicy.id},
        {"min_span_samples", kPolicy.min_span_samples},
        {"min_selected_speech_samples", kPolicy.min_selected_speech_samples},
        {"max_file_samples", kPolicy.max_file_samples},
        {"max_samples_per_window_visit", kPolicy.max_samples_per_window_visit},
        {"window_grid_samples", kPolicy.window_grid_samples},
        {"selection_order", "windows by start; spans by size"}}},
      {"sources",
       {{{"source_audio_ref", kAnalysisRef},
         {"sample_rate_hz", kTimeline.sample_rate_hz},
         {"media_time_origin_us", kTimeline.media_time_origin_us},
         {"analyzed_sample_count", kTimeline.analyzed_sample_count}}}},
      {"observation_coverage", observations_apply ? "evaluated" : "not_applicable"}};
  if (observations_apply) {
    record["observation_selection_id"] = selection::kDiarizationObservationSamplesV1;
  }
  return record;
}

// The processor's counts, from the records it describes.
void count_voice_outcomes(nlohmann::json& processor, const VoiceScenario& scenario) {
  std::map<std::string, std::int64_t> speakers{
      {"embedded", 0}, {"insufficient_speech", 0}, {"diarization_fallback", 0}};
  for (const auto& speaker : scenario.speakers) {
    ++speakers[speaker["voice_embedding"]["status"].get<std::string>()];
  }
  processor["speaker_counts"] = {
      {"covered", speakers["embedded"] + speakers["insufficient_speech"] +
                      speakers["diarization_fallback"]},
      {"embedded", speakers["embedded"]},
      {"insufficient_speech", speakers["insufficient_speech"]},
      {"diarization_fallback", speakers["diarization_fallback"]}};
  std::int64_t embedded = 0;
  std::int64_t total = 0;
  for (const auto& record : scenario.observations.value_or(
           std::vector<svp::audio::SpeakerVoiceObservationRecord>{})) {
    ++total;
    embedded += record.embedded ? 1 : 0;
  }
  processor["observation_counts"] = {
      {"covered", total}, {"embedded", embedded}, {"below_minimum", total - embedded}};
}

// Ordinary diarization: speaker one embedded, speaker two below the span
// minimum, one embedded and one below-minimum observation, with their rows.
VoiceScenario diarized_scenario() {
  VoiceScenario scenario;
  scenario.segments = {
      {std::string(kSpeakerOne), 0, kSpeakerOneEndUs},
      {std::string(kSpeakerTwo), kSpeakerOneEndUs, kSpeakerOneEndUs + kShortSpeechUs}};
  const auto outcomes = selected_outcomes(
      scenario.segments, {std::string(kSpeakerOne), std::string(kSpeakerTwo)},
      "diarization_segments");
  require(outcomes.at(std::string(kSpeakerOne)).status ==
                  svp::audio::SpeakerVoiceOutcome::Status::embedded &&
              outcomes.at(std::string(kSpeakerTwo)).status ==
                  svp::audio::SpeakerVoiceOutcome::Status::insufficient_speech,
          "the scenario has one embedded and one insufficient speaker");
  std::uint64_t order = 0;
  for (const auto& [id, outcome] : outcomes) {
    scenario.speakers.push_back(speaker_record(id, scenario.diarization_status, outcome));
    if (outcome.status == svp::audio::SpeakerVoiceOutcome::Status::embedded) {
      scenario.voice_rows.push_back(voice_row(EmbeddingInputKind::speaker_voice, id, order,
                                              envelope_of(outcome.selected_sample_ranges), 11));
    }
    ++order;
  }

  svp::audio::SpeakerVoiceObservationRecord embedded;
  embedded.observation_ordinal = 0;
  embedded.speaker_ids = {std::string(kSpeakerOne)};
  embedded.embedded = true;
  embedded.source_audio_ref = std::string(kAnalysisRef);
  embedded.sampled_ranges = {{.start = 0, .end = kObservationSamples}};
  embedded.sampled_sample_count = kObservationSamples;
  const auto envelope = envelope_of(embedded.sampled_ranges);
  embedded.has_interval = true;
  embedded.start_us = envelope.start_us;
  embedded.end_us = envelope.end_us;
  svp::audio::SpeakerVoiceObservationRecord below = embedded;
  below.observation_ordinal = 1;
  below.speaker_ids = {std::string(kSpeakerTwo)};
  below.embedded = false;
  below.sampled_ranges.clear();
  below.sampled_sample_count = 0;
  below.has_interval = false;
  scenario.observations = {below, embedded};
  scenario.voice_rows.push_back(voice_row(EmbeddingInputKind::speaker_voice_observation,
                                          svp::audio::speaker_voice_observation_id(embedded), 0,
                                          envelope, 12));
  scenario.processor = voice_processor(scenario.diarization_status);
  return scenario;
}

// diarization fell back to one fabricated speaker: no evidence, no rows.
VoiceScenario fallback_scenario() {
  VoiceScenario scenario;
  scenario.diarization_status = "fallback_one_speaker";
  svp::audio::SpeakerVoiceOutcome outcome;
  outcome.status = svp::audio::SpeakerVoiceOutcome::Status::diarization_fallback;
  scenario.speakers = {speaker_record(kSpeakerOne, scenario.diarization_status, outcome)};
  scenario.processor = voice_processor(scenario.diarization_status);
  return scenario;
}

// --voice-embeddings=off: speakers record the omission and nothing else.
VoiceScenario omitted_scenario() {
  VoiceScenario scenario = diarized_scenario();
  for (auto& speaker : scenario.speakers) {
    speaker["voice_embedding"] = {{"status", "omitted_by_request"}};
  }
  scenario.observations.reset();
  scenario.processor.reset();
  scenario.voice_rows.clear();
  scenario.coverage =
      coverage_record({{"speaker_voice", std::string(svp::package::kVoiceEmbeddingsSwitch.flag)}});
  return scenario;
}

void add_unused_voice_set(const fs::path& staging) {
  const auto path = staging / "embeddings" / "embedding_sets.json";
  std::ifstream input(path);
  auto document = nlohmann::json::parse(input);
  input.close();
  const auto& set = voice_set();
  auto record = document["sets"].front();
  record["id"] = set.id;
  record["modality"] = set.modality;
  record["model_id"] = set.model_id;
  record["model_bundle_id"] = set.model_bundle_id;
  record["model_blake3"] = set.model_blake3;
  record["model_file_blake3"] = set.model_file_blake3;
  record["preprocessing_id"] = set.preprocessing_id;
  record["dimension"] = set.dimension;
  document["sets"].push_back(record);
  std::ofstream(path, std::ios::trunc) << document.dump(2) << "\n";
}

// The voice rows as the join commits them.
std::vector<svp::vision::ProducedEmbedding> produced_embeddings(const std::vector<FixtureRow>& rows) {
  std::vector<svp::vision::ProducedEmbedding> produced;
  for (const auto& fixture : rows) {
    const auto& interval = std::get<svp::package::EmbeddingInterval>(fixture.row.time);
    produced.push_back(
        {.source_id = fixture.row.input_ref,
         .set_id = fixture.row.set_id,
         .input_kind = std::string(svp::package::embedding_input_kind_name(fixture.row.input_kind)),
         .input_ref = fixture.row.input_ref,
         .source_order = fixture.row.source_order,
         .start_us = interval.start_us,
         .end_us = interval.end_us,
         .vector = fixture.vector});
  }
  return produced;
}

PackageSpec package_spec(const VoiceScenario& scenario) {
  PackageSpec spec;
  spec.rows = complete_rows();
  spec.rows.insert(spec.rows.end(), scenario.voice_rows.begin(), scenario.voice_rows.end());
  if (!scenario.voice_rows.empty()) {
    spec.sets.push_back(voice_set());
  }
  spec.coverage = scenario.coverage;
  spec.edit_staging = [scenario](const fs::path& staging) {
    std::ofstream(staging / "transcript" / "transcript.json", std::ios::trunc)
        << nlohmann::json{{"asr_status", scenario.asr_status},
                          {"diarization", {{"status", scenario.diarization_status}}}}
               .dump();
    write_jsonl(staging / svp::audio::kSpeakersEntry, scenario.speakers);
    std::vector<nlohmann::json> segments;
    for (const auto& segment : scenario.segments) {
      segments.push_back({{"id", "speakerseg_" + std::to_string(segments.size() + 1)},
                          {"speaker_id", segment.speaker_id},
                          {"start_us", segment.start_us},
                          {"end_us", segment.end_us}});
    }
    write_jsonl(staging / "transcript" / "speaker_segments.jsonl", segments);
    if (scenario.observations.has_value()) {
      svp::audio::write_speaker_voice_observation_records(staging, *scenario.observations);
    }
    // The join's owning references for the committed voice rows.
    if (!scenario.voice_rows.empty()) {
      svp::package::apply_speaker_voice_embedding_references(
          staging, produced_embeddings(scenario.voice_rows));
    }
    std::vector<nlohmann::json> processors;
    if (scenario.processor.has_value()) {
      auto processor = *scenario.processor;
      if (!processor.contains("speaker_counts")) {
        count_voice_outcomes(processor, scenario);
      }
      processors.push_back(processor);
    }
    write_jsonl(staging / "provenance" / "processors.jsonl", processors);
    auto models = model_hash_records();
    const auto& set = voice_set();
    models.push_back({{"id", set.model_id},
                      {"model_bundle_id", set.model_bundle_id},
                      {"bundle_blake3", "blake3:" + set.model_blake3}});
    write_jsonl(staging / "provenance" / "model_hashes.jsonl", models);
    if (scenario.unused_voice_set) {
      add_unused_voice_set(staging);
    }
  };
  return spec;
}

// Embedding findings and speaker voice evidence findings.
std::vector<ValidationFinding> voice_findings(const VoiceScenario& scenario,
                                              const std::string& name) {
  const auto report = build_and_validate(name, package_spec(scenario));
  auto findings = embedding_findings(report);
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    for (const auto& finding : *bucket) {
      if (finding.code == kCodeSpeakerVoiceEvidenceInvalid) findings.push_back(finding);
    }
  }
  return findings;
}

std::string describe(const std::vector<ValidationFinding>& findings) {
  std::string text;
  for (const auto& finding : findings) {
    text += "\n  " + finding.code + " " + finding.path + ": " + finding.message;
  }
  return text;
}

nlohmann::json& speaker_voice(VoiceScenario& scenario, std::string_view id) {
  for (auto& speaker : scenario.speakers) {
    if (speaker["id"] == id) return speaker["voice_embedding"];
  }
  throw std::runtime_error("no speaker " + std::string(id));
}

// --- Validation --------------------------------------------------------------

void test_producer_records_validate() {
  const auto diarized = voice_findings(diarized_scenario(), "voice-diarized");
  require(diarized.empty(), "a diarized voice package has no findings:" + describe(diarized));
  const auto fallback = voice_findings(fallback_scenario(), "voice-fallback");
  require(fallback.empty(),
          "the fallback speaker's diarization_fallback status adds no finding:" +
              describe(fallback));
}

// A speaker below the readiness floor is insufficient_speech; recording it as
// embedded contradicts the replayed selection.
void test_speaker_below_readiness_floor_cannot_be_embedded() {
  auto scenario = diarized_scenario();
  auto& voice = speaker_voice(scenario, kSpeakerTwo);
  require(voice["status"] == "insufficient_speech" && voice["eligible_sample_count"] == 0,
          "the short speaker has no eligible samples");
  voice["status"] = "embedded";
  scenario.voice_rows.push_back(
      voice_row(EmbeddingInputKind::speaker_voice, kSpeakerTwo, 1,
                {.start_us = kSpeakerOneEndUs, .end_us = kSpeakerOneEndUs + kShortSpeechUs}, 13));
  require(has_code(voice_findings(scenario, "voice-below-floor"), kCodeSpeakerVoiceEvidenceInvalid),
          "an embedded speaker below the readiness floor is invalid evidence");
}

void test_fallback_status_needs_the_fallback() {
  auto scenario = diarized_scenario();
  auto& voice = speaker_voice(scenario, kSpeakerTwo);
  voice = {{"status", "diarization_fallback"}};
  require(has_code(voice_findings(scenario, "voice-fallback-misused"),
                   kCodeSpeakerVoiceEvidenceInvalid),
          "diarization_fallback without the fallback is invalid evidence");
}

void test_wrong_selection_evidence_fails() {
  {
    auto scenario = diarized_scenario();
    auto& ranges = speaker_voice(scenario, kSpeakerOne)["selected_sample_ranges"];
    ranges[0][0] = ranges[0][0].get<std::int64_t>() + 1;
    require(has_code(voice_findings(scenario, "voice-wrong-ranges"),
                     kCodeSpeakerVoiceEvidenceInvalid),
            "selected ranges the replay does not produce are invalid evidence");
  }
  {
    auto scenario = diarized_scenario();
    auto& voice = speaker_voice(scenario, kSpeakerTwo);
    voice["eligible_sample_count"] = kPolicy.min_span_samples;
    require(has_code(voice_findings(scenario, "voice-wrong-count"),
                     kCodeSpeakerVoiceEvidenceInvalid),
            "an eligible count the replay does not produce is invalid evidence");
  }
  {
    auto scenario = diarized_scenario();
    for (auto& record : *scenario.observations) {
      if (record.embedded) record.sampled_sample_count += 1;
    }
    require(has_code(voice_findings(scenario, "voice-observation-count"),
                     kCodeSpeakerVoiceEvidenceInvalid),
            "an observation count that differs from its ranges is invalid evidence");
  }
  {
    auto scenario = diarized_scenario();
    (*scenario.processor)["selection_policy"]["max_file_samples"] = kPolicy.max_file_samples + 1;
    require(has_code(voice_findings(scenario, "voice-processor-bounds"),
                     kCodeSpeakerVoiceEvidenceInvalid),
            "voice provenance with other bounds is invalid evidence");
  }
  {
    auto scenario = diarized_scenario();
    count_voice_outcomes(*scenario.processor, scenario);
    (*scenario.processor)["observation_counts"]["embedded"] = 0;
    require(has_code(voice_findings(scenario, "voice-processor-counts"),
                     kCodeSpeakerVoiceEvidenceInvalid),
            "observation counts that differ from the records are invalid evidence");
  }
}

void test_missing_voice_vector_fails() {
  auto scenario = diarized_scenario();
  std::erase_if(scenario.voice_rows, [](const FixtureRow& fixture) {
    return fixture.row.input_kind == EmbeddingInputKind::speaker_voice;
  });
  require(has_finding(voice_findings(scenario, "voice-missing-vector"),
                      kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#speaker_voice"),
          "an embedded speaker without its vector is missing coverage");
}

void test_blocked_transcript_is_a_processing_failure() {
  auto scenario = diarized_scenario();
  scenario.asr_status = "blocked";
  require(has_finding(voice_findings(scenario, "voice-blocked"),
                      kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#speaker_voice"),
          "a blocked transcript never establishes absent voice coverage");
}

void test_recorded_omission() {
  const auto omitted = voice_findings(omitted_scenario(), "voice-omitted");
  require(omitted.size() == 1 && omitted.front().code == kCodeEmbeddingOmittedByRequest,
          "a clean omission is only reported as omitted:" + describe(omitted));

  auto leftover_set = omitted_scenario();
  leftover_set.unused_voice_set = true;
  require(has_finding(voice_findings(leftover_set, "voice-omitted-set"),
                      kCodeEmbeddingRecordInvalid, kSetsPath),
          "a voice set without rows contradicts the omission");

  auto leftover_processor = omitted_scenario();
  leftover_processor.processor = voice_processor(leftover_processor.diarization_status);
  require(has_code(voice_findings(leftover_processor, "voice-omitted-processor"),
                   kCodeEmbeddingRecordInvalid),
          "a voice processor record contradicts the omission");

  auto evaluated = omitted_scenario();
  evaluated.speakers = diarized_scenario().speakers;
  require(has_code(voice_findings(evaluated, "voice-omitted-statuses"),
                   kCodeSpeakerVoiceEvidenceInvalid),
          "speakers must record the omission");

  // Without speakers there is no voice evidence and no processor to record.
  const auto no_speakers = voice_findings(VoiceScenario{}, "voice-no-speakers");
  require(no_speakers.empty(), "a package without speakers has no voice findings:" +
                                   describe(no_speakers));
}

// --voice-embeddings=off writes only the omission status on every speaker.
void test_switch_off_records_omission() {
  const auto staging = fs::temp_directory_path() /
                       ("svp-voice-switch-off-" + std::to_string(std::random_device{}()));
  fs::create_directories(staging / "transcript");
  const auto diarized = diarized_scenario();
  write_jsonl(staging / svp::audio::kSpeakersEntry, diarized.speakers);
  svp::audio::write_speaker_voice_omission(staging);
  const auto speakers = read_jsonl(staging / svp::audio::kSpeakersEntry);
  const bool observation_file = fs::exists(staging / svp::audio::kSpeakerVoiceObservationsEntry);
  fs::remove_all(staging);

  require(speakers.size() == diarized.speakers.size(), "every speaker is kept");
  VoiceScenario scenario = omitted_scenario();
  for (const auto& speaker : speakers) {
    require(speaker["voice_embedding"] == nlohmann::json{{"status", "omitted_by_request"}},
            "each speaker records only the omission");
  }
  require(!observation_file, "no observation file is written");
  scenario.speakers = speakers;
  const auto findings = voice_findings(scenario, "voice-switch-off");
  require(findings.size() == 1 && findings.front().code == kCodeEmbeddingOmittedByRequest,
          "the switched-off package records the omission:" + describe(findings));
}

// --- Partitioning ------------------------------------------------------------

// Observation records are written in ID order whatever order the windows
// finished in, and voice vectors cross machines as task states without
// change, so one Mac and many produce the same voice output.
void test_output_is_identical_across_partitioning() {
  const auto scenario = diarized_scenario();
  const auto root =
      fs::temp_directory_path() / ("svp-voice-partition-" + std::to_string(std::random_device{}()));
  std::vector<std::string> files;
  auto records = *scenario.observations;
  for (int pass = 0; pass < 2; ++pass) {
    const auto staging = root / std::to_string(pass);
    fs::create_directories(staging / "transcript");
    svp::audio::write_speaker_voice_observation_records(staging, records);
    std::ifstream input(staging / svp::audio::kSpeakerVoiceObservationsEntry, std::ios::binary);
    files.push_back({std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()});
    std::reverse(records.begin(), records.end());
  }
  fs::remove_all(root);
  require(!files.front().empty() && files.front() == files.back(),
          "observation records do not depend on window completion order");

  svp::vision::EmbeddingGenerationResult produced;
  const auto& set = voice_set();
  produced.sets.push_back({.id = set.id,
                           .modality = set.modality,
                           .model_id = set.model_id,
                           .model_bundle_id = set.model_bundle_id,
                           .model_blake3 = set.model_blake3,
                           .model_file_blake3 = set.model_file_blake3,
                           .preprocessing_id = set.preprocessing_id,
                           .dimension = set.dimension});
  produced.embeddings = produced_embeddings(scenario.voice_rows);
  const auto states = svp::builder::engine::encode_produced_embeddings(produced);
  const auto decoded =
      svp::builder::engine::decode_produced_embeddings(states.metadata, states.vectors);
  require(decoded.sets == produced.sets && decoded.embeddings == produced.embeddings,
          "voice vectors cross machines unchanged");
}

// --- Model provenance ----------------------------------------------------------

// A diarization bundle whose voice file has the embedding role, as the voice
// contract of the reference model set names it. Its files are not models.
nlohmann::json write_voice_bundle(const fs::path& root) {
  fs::create_directories(root);
  nlohmann::json files = nlohmann::json::array();
  for (const auto& [path, role] : std::array<std::pair<std::string, std::string>, 4>{
           {{"segmentation.onnx", "segmentation"},
            {"voice.onnx", std::string(svp::audio::kVoiceEmbeddingModelFileRole)},
            {"LICENSE", "license"},
            {"NOTICE", "notice"}}}) {
    svp::builder::test::write_text(root / path, "synthetic " + role + "\n");
    files.push_back({{"path", path},
                     {"role", role},
                     {"blake3", svp::builder::test::file_digest(root / path)}});
  }
  const std::string model_id = svp::models::kSherpaOnnxDiarizationModelId;
  nlohmann::json manifest = {{"schema_version", "svp-model-bundle-1"},
                             {"model_bundle_id", model_id + "@1.0+blake3_000000000000"},
                             {"model_id", model_id},
                             {"model_version", "1.0"},
                             {"bundle_blake3", "blake3:" + std::string(64, '0')},
                             {"runtime", "onnxruntime"},
                             {"format", "onnx"},
                             {"license", "Apache-2.0"},
                             {"supported_execution_providers", {"cpu"}},
                             {"files", files},
                             {"input_contract", nlohmann::json::object()},
                             {"output_contract", nlohmann::json::object()},
                             {"preprocessor_contract", nlohmann::json::object()},
                             {"postprocessor_contract", nlohmann::json::object()}};
  svp::builder::test::write_text(root / "model.svpmodel.json", manifest.dump(2) + "\n");
  const std::string digest = svp::models::blake3_hex_for_model_bundle(root);
  manifest["bundle_blake3"] = "blake3:" + digest;
  manifest["model_bundle_id"] = model_id + "@1.0+blake3_" + digest.substr(0, 12);
  svp::builder::test::write_text(root / "model.svpmodel.json", manifest.dump(2) + "\n");
  return manifest;
}

std::string locked_digest(const nlohmann::json& manifest, std::string_view role) {
  for (const auto& file : manifest["files"]) {
    if (file["role"] == role) return file["blake3"].get<std::string>().substr(std::string("blake3:").size());
  }
  throw std::runtime_error("no file with role " + std::string(role));
}

// The model hash record of a voice set names the file of the voice
// contract's role, and a set naming another locked file is refused.
void test_voice_model_hash_record_uses_the_contract_role() {
  const auto cache =
      fs::temp_directory_path() / ("svp-voice-model-cache-" + std::to_string(std::random_device{}()));
  const auto manifest = write_voice_bundle(cache / svp::models::kSherpaOnnxDiarizationModelId);
  svp::builder::test::write_model_lock(cache, {manifest});
  const std::string embedding_role(svp::audio::kVoiceEmbeddingModelFileRole);
  svp::vision::ProducedEmbeddingSet set{
      .id = voice_set().id,
      .modality = voice_set().modality,
      .model_id = voice_set().model_id,
      .model_bundle_id = manifest["model_bundle_id"],
      .model_blake3 = manifest["bundle_blake3"].get<std::string>().substr(std::string("blake3:").size()),
      .model_file_blake3 = locked_digest(manifest, embedding_role),
      .preprocessing_id = voice_set().preprocessing_id,
      .dimension = voice_set().dimension};
  const std::array sets{set};
  const auto records = svp::builder::embedding_model_hash_records(sets, cache);
  const bool recorded = records.size() == 1 &&
                        records.front()["blake3"] == locked_digest(manifest, embedding_role);

  set.model_file_blake3 = locked_digest(manifest, "segmentation");
  const std::array wrong{set};
  bool refused = false;
  try {
    (void)svp::builder::embedding_model_hash_records(wrong, cache);
  } catch (const svp::builder::EmbeddingModelHashError&) {
    refused = true;
  }
  fs::remove_all(cache);
  require(recorded, "the voice set's model record names its embedding-role file");
  require(refused, "a voice set naming another locked file is refused");
}

// The area's categories have a producer unit in the embedding join and a
// validation unit in the validator.
void test_categories_are_registered() {
  for (const Category category : std::array{Category::speaker_voice}) {
    const std::string key(svp::package::embedding_coverage_category_info(category).key);
    (void)svp::builder::embedding_category_producer_of(category);
    require(svp::validation::embedding_category_validation(category).category == category,
            key + " has its validation unit");
  }
}

}  // namespace

int main() {
  try {
    test_categories_are_registered();
    test_join_follows_audio_transcription_in_every_lane_mode();
    test_producer_records_validate();
    test_speaker_below_readiness_floor_cannot_be_embedded();
    test_fallback_status_needs_the_fallback();
    test_wrong_selection_evidence_fails();
    test_missing_voice_vector_fails();
    test_blocked_transcript_is_a_processing_failure();
    test_recorded_omission();
    test_switch_off_records_omission();
    test_output_is_identical_across_partitioning();
    test_voice_model_hash_record_uses_the_contract_role();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
