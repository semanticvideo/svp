// Owned by Wave 2 area E (#223 speaker voice): the area's place in a build.
//
// Speaker voice embeddings (RC2 §16.2.8): the join runs after the audio
// transcription task in every lane mode, voice vectors cross machines
// unchanged, the voice set's model record names the contract's file, and the
// build identity names the voice model and policies. The producer and the
// validator have their own tests in tests/speaker_voice/.

#include "controlled_sherpa.hpp"
#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_category_validations.hpp"
#include "embedding_model_hashes.hpp"
#include "embedding_test_package.hpp"
#include "engine/build_task_graph.hpp"
#include "engine/embedding_build_identity.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_task_plan.hpp"
#include "engine/tracking_window_plan.hpp"
#include "model_cache_test_fixture.hpp"
#include "speaker_voice/voice_model_bundle.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"
#include "svp/vision/tasks/track_window_task.hpp"

#include <array>
#include <deque>
#include <exception>
#include <filesystem>
#include <iostream>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::builder::test;
using svp::validation::test::require;
using Category = svp::package::EmbeddingCoverageCategory;

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;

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

// --- Crossing machines -------------------------------------------------------

// Voice vectors cross machines as task states without change.
void test_voice_vectors_cross_machines_unchanged() {
  svp::audio::test::ControlledSherpa sherpa(
      static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension));
  VoiceStaging staging("states");
  stage_diarized_voice(staging);
  const auto contents = voice_package(staging, staging.embed());
  const auto& set = contents.voice_set;
  svp::vision::EmbeddingGenerationResult produced;
  produced.sets.push_back({.id = set.id,
                           .modality = set.modality,
                           .model_id = set.model_id,
                           .model_bundle_id = set.model_bundle_id,
                           .model_blake3 = set.model_blake3,
                           .model_file_blake3 = set.model_file_blake3,
                           .preprocessing_id = set.preprocessing_id,
                           .dimension = set.dimension});
  produced.embeddings = produced_embeddings(contents.voice_rows);
  require(!produced.embeddings.empty(), "the staged speakers have vectors");
  const auto states = svp::builder::engine::encode_produced_embeddings(produced);
  const auto decoded =
      svp::builder::engine::decode_produced_embeddings(states.metadata, states.vectors);
  require(decoded.sets == produced.sets && decoded.embeddings == produced.embeddings,
          "voice vectors cross machines unchanged");
}

// --- Model provenance ----------------------------------------------------------

// The model hash record of a voice set names the file of the voice
// contract's role, and a set naming another locked file is refused.
void test_voice_model_hash_record_uses_the_contract_role() {
  const auto cache =
      fs::temp_directory_path() / ("svp-voice-model-cache-" + std::to_string(std::random_device{}()));
  const auto manifest = write_voice_bundle(cache / svp::models::kSherpaOnnxDiarizationModelId);
  write_model_lock(cache, {manifest});
  const std::string embedding_role(svp::audio::kVoiceEmbeddingModelFileRole);
  svp::vision::ProducedEmbeddingSet set{
      .id = std::string(svp::audio::kVoiceEmbeddingSetId),
      .modality = std::string(svp::audio::kVoiceEmbeddingModality),
      .model_id = svp::models::kSherpaOnnxDiarizationModelId,
      .model_bundle_id = manifest["model_bundle_id"],
      .model_blake3 = manifest["bundle_blake3"].get<std::string>().substr(kBlake3Prefix.size()),
      .model_file_blake3 = locked_digest(manifest, embedding_role),
      .preprocessing_id = std::string(svp::audio::kVoicePreprocessingId),
      .dimension = svp::audio::kVoiceEmbeddingDimension};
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

// --resume refuses a build whose voice model or voice selection policies
// changed, because both are in its identity.
void test_build_identity_names_the_voice_model_and_policies() {
  const auto root =
      fs::temp_directory_path() / ("svp-voice-identity-" + std::to_string(std::random_device{}()));
  const auto identity = [&](const std::string& cache, const std::string& voice_bytes) {
    const fs::path dir = root / cache;
    const auto manifest =
        write_voice_bundle(dir / svp::models::kSherpaOnnxDiarizationModelId, voice_bytes);
    write_model_lock(dir, {manifest});
    return svp::builder::engine::describe_embedding_build_identity(dir);
  };
  const auto first = identity("first", "voice model 1\n");
  const auto same = identity("same", "voice model 1\n");
  const auto changed = identity("changed", "voice model 2\n");
  fs::remove_all(root);
  require(first == same, "the same voice model has the same identity");
  require(first != changed, "another voice model has another identity");
  require(first["policies"]["speaker_voice_selection"] == kVoicePolicy.id &&
              first["policies"]["voice_observation_selection"] ==
                  svp::audio::voice_selection::kDiarizationObservationSamplesV1,
          "the identity names both voice selection policies");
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
    test_voice_vectors_cross_machines_unchanged();
    test_voice_model_hash_record_uses_the_contract_role();
    test_build_identity_names_the_voice_model_and_policies();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
