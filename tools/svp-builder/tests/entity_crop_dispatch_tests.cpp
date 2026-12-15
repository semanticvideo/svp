// The --distributed build's entity crop embeddings: the dispatcher returns
// every crop's own vector in the join's order, however many slots the fleet
// has and whichever worker is lost; the capacity crops take from keyframes;
// and what the join embeds itself when a dispatcher hands crops back (no
// models needed).

#include "calibration/dispatched_capacity_workloads.hpp"
#include "calibration/shared_capacity.hpp"
#include "engine/local_slot_memory.hpp"
#include "engine/stage_output_access.hpp"
#include "engine/vision_work_dispatch.hpp"

#include "svp/exec/output_digest.hpp"
#include "svp/exec/task_registry.hpp"
#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_spec.hpp"
#include "svp/vision/tasks/embed_keyframe_batch_spec.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace calibration = svp::builder::calibration;
namespace engine = svp::builder::engine;
namespace exec = svp::exec;
namespace tasks = svp::vision::tasks;
namespace vision = svp::vision;

constexpr std::uint32_t kDim = 2;
constexpr int kSourceWidth = 1920;
constexpr int kSourceHeight = 1080;
constexpr const char* kModelId = "model_nomic_embed_vision_v1_5";
const std::string kType(tasks::kEmbedEntityCropBatchTaskType);

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

// A vector only this job has: its box.
std::vector<float> vector_of(const vision::EntityCropJob& job) {
  return {static_cast<float>(job.x0), static_cast<float>(job.y0)};
}

std::vector<vision::EntityCropJob> crop_jobs() {
  constexpr std::size_t kCrops = 40;
  constexpr std::size_t kWindows = 7;
  std::vector<vision::EntityCropJob> jobs;
  for (std::size_t crop = 0; crop < kCrops; ++crop) {
    const auto window = static_cast<std::int64_t>(crop % kWindows);
    jobs.push_back({.decode = vision::EntityCropWindowReplay{crop % kWindows,
                                                             {window * 1000, window * 1000 + 500},
                                                             crop % 2},
                    .raster_width = 640, .raster_height = 360,
                    .x0 = static_cast<int>(crop), .y0 = static_cast<int>(crop * 2),
                    .x1 = 640, .y1 = 360});
  }
  return jobs;
}

// embed.entity_crop_batch with vector_of for a model; the crops whose x0 is
// in `failing` fail.
void register_fake_crops(exec::TaskTypeRegistry& registry, engine::StageOutputAccess& outputs,
                         std::set<int> failing, std::atomic<std::size_t>& runs) {
  registry.register_type(exec::TaskTypeDefinition{
      .name = kType,
      .version = tasks::kEmbedEntityCropBatchTaskTypeVersion,
      .validate_parameters = tasks::validate_embed_entity_crop_batch_parameters,
      .execute = [&outputs, &runs, failing = std::move(failing)](
                     const exec::TaskSpec& spec, const exec::ResolvedInputs&,
                     const exec::CancellationToken&) {
        ++runs;
        std::string records;
        std::vector<std::byte> data;
        for (const tasks::OrderedEntityCrop& crop :
             tasks::embed_entity_crop_batch_parameters_from_json(spec.parameters).crops) {
          nlohmann::json record{{"ordinal", crop.ordinal},
                                {"embedded", !failing.contains(crop.job.x0)}};
          if (record.at("embedded")) {
            const std::vector<float> vector = vector_of(crop.job);
            record["data_offset"] = data.size();
            record["data_bytes"] = vector.size() * sizeof(float);
            const auto* bytes = reinterpret_cast<const std::byte*>(vector.data());
            data.insert(data.end(), bytes, bytes + vector.size() * sizeof(float));
          }
          records += record.dump() + "\n";
        }
        exec::TaskResult result;
        result.task_id = spec.task_id;
        result.attempt = 1;
        result.status = exec::TaskStatus::succeeded;
        result.execution.worker_session_id = "ws_unstamped";
        result.outputs = {
            outputs.put(std::as_bytes(std::span(records)), "application/x-ndjson",
                        std::string(tasks::kEmbedEntityCropRecordsRole)),
            outputs.put(data, "application/octet-stream",
                        std::string(tasks::kEmbedEntityCropVectorsRole))};
        result.output_digest = exec::compute_output_digest(result.outputs);
        return result;
      }});
}

// A worker that is lost on every attempt it takes.
class LostWorker final : public exec::Executor {
 public:
  explicit LostWorker(std::atomic<std::size_t>& taken) : taken_(taken) {}
  std::string_view id() const override { return "worker.lost"; }
  std::size_t slots() const override { return 2; }
  void start(exec::ExecutorEvents& events) override { events_ = &events; }
  void assign(const exec::TaskSpec&, const exec::Lease& lease) override {
    ++taken_;
    events_->attempt_failed(lease.lease_id, exec::AttemptFailureKind::executor_lost,
                            "worker process killed");
  }
  void cancel(std::string_view) override {}
  void lease_expired(std::string_view) override {}
  void stop() override {}

 private:
  std::atomic<std::size_t>& taken_;
  exec::ExecutorEvents* events_ = nullptr;
};

class LostWorkers final : public svp::builder::DispatchedWorkerExecutors {
 public:
  explicit LostWorkers(std::size_t measured_slots) : measured_slots_(measured_slots) {}
  std::vector<std::unique_ptr<exec::Executor>> make(std::string_view) override {
    std::vector<std::unique_ptr<exec::Executor>> executors;
    executors.push_back(std::make_unique<LostWorker>(taken));
    return executors;
  }
  std::vector<svp::builder::DispatchedWorkerCapacity> capacities(
      std::string_view) const override {
    return {{.slots = measured_slots_, .seconds_per_item = 0.1}};
  }
  std::atomic<std::size_t> taken{0};

 private:
  std::size_t measured_slots_;
};

std::shared_ptr<engine::VisionDispatchSetup> crop_setup() {
  auto setup = std::make_shared<engine::VisionDispatchSetup>();
  setup->build_session_id = "bs_test";
  setup->ffmpeg_build = "b3:" + std::string(64, 'a');
  exec::Blake3Digest digest{};
  digest.fill(0x55);
  setup->model_refs = {{.model_id = kModelId,
                        .model_bundle_id = std::string(kModelId) + "@test+blake3_" +
                                           exec::blake3_hex(digest).substr(0, 12),
                        .bundle_blake3 = digest}};
  setup->source = {.blake3 = digest, .bytes = 1, .media_type = "application/octet-stream",
                   .role = std::string(tasks::kOcrFrameBatchSourceRole)};
  setup->source_width = kSourceWidth;
  setup->source_height = kSourceHeight;
  setup->capacity[kType] = {.coordinator_slots = 2, .seconds_per_item = 0.1};
  return setup;
}

vision::DispatchedModel crop_model() {
  return {.model_id = kModelId, .execution_provider = "cpu",
          .threads = {.intra_op = 2, .inter_op = 1}};
}

void test_vectors_keep_their_crops() {
  const std::vector<vision::EntityCropJob> jobs = crop_jobs();
  vision::EntityCropVectors expected;
  for (const vision::EntityCropJob& job : jobs) expected.push_back(vector_of(job));
  const int failed_crop = 11;
  expected[failed_crop].reset();

  std::set<std::size_t> task_counts;
  for (const std::size_t worker_slots : {std::size_t{0}, std::size_t{1}, std::size_t{20}}) {
    exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs(engine::StageOutputRetention::release_after_read);
    std::atomic<std::size_t> runs{0};
    register_fake_crops(registry, outputs, {failed_crop}, runs);
    auto setup = crop_setup();
    outputs.register_input(setup->source, "/dev/null");
    auto workers = std::make_shared<LostWorkers>(worker_slots);
    if (worker_slots > 0) setup->workers = workers;
    const svp::package::VisionWorkDispatch dispatch =
        engine::make_vision_work_dispatch(setup, registry, outputs);
    const auto vectors = dispatch.entity_crop_embeddings(jobs, crop_model(), kDim);
    require(vectors == expected, "every crop gets its own vector, and a failed one none");
    require(worker_slots == 0 || workers->taken > 0, "the lost worker took a task");
    require(outputs.stored_outputs() == 0, "the outputs are released once read");
    task_counts.insert(runs);
  }
  require(task_counts.size() > 1, "a larger fleet gets more, smaller batches");
}

void test_crops_are_handed_back() {
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  auto without_capacity = crop_setup();
  without_capacity->capacity.clear();
  auto without_model = crop_setup();
  without_model->model_refs.clear();
  for (const auto& setup : {without_capacity, without_model}) {
    require(!engine::make_vision_work_dispatch(setup, registry, outputs)
                 .entity_crop_embeddings(crop_jobs(), crop_model(), kDim)
                 .has_value(),
            "crops this build does not dispatch are embedded by the join");
  }
  require(!engine::make_vision_work_dispatch(crop_setup(), registry, outputs)
               .entity_crop_embeddings({}, crop_model(), kDim)
               .has_value(),
          "no crops are no dispatch");
}

// A frame source that counts the decodes the join runs itself.
vision::EntityCropFrameSource counting_frames(std::atomic<std::size_t>& decodes) {
  return {.decode_window =
              [&decodes](const std::vector<std::int64_t>&, std::span<const std::size_t> ordinals,
                         int width, int height) {
                ++decodes;
                std::vector<vision::ColorRasterFrame> frames;
                for (std::size_t at = 0; at < ordinals.size(); ++at) {
                  frames.push_back({"", 0, width, height, false,
                                    std::vector<vision::Srgb8Pixel>(
                                        static_cast<std::size_t>(width) * height)});
                }
                return frames;
              },
          .decode_seek = {}};
}

// The join embeds only what a dispatcher did not deliver, and refuses an
// answer that does not fit the crops. (The session here is not loaded, so
// what the join embeds itself gets no vector.)
void test_join_embeds_what_is_missing() {
  const std::vector<vision::EntityCropJob> jobs = crop_jobs();
  const svp::models::OnnxSession unloaded;
  const vision::EntityCropSession session = [&unloaded] { return &unloaded; };
  std::mutex inference;
  std::atomic<std::size_t> decodes{0};
  vision::EntityCropEmbeddingRequest request{
      .frames = counting_frames(decodes),
      .embedding_dim = kDim,
      .execution = {.decode = {}, .inference = inference, .check_continue = {},
                    .model_unavailable = {}},
      .dispatcher = {},
      .model = crop_model()};
  const auto with = [&](std::optional<vision::EntityCropVectors> answer) {
    decodes = 0;
    request.dispatcher = [answer = std::move(answer)](const auto&, const auto&, std::uint32_t) {
      return answer;
    };
    return vision::embed_entity_crops(session, jobs, request);
  };
  vision::EntityCropVectors all;
  for (const vision::EntityCropJob& job : jobs) all.push_back(vector_of(job));
  require(with(all) == all && decodes == 0, "delivered crops are not decoded again");
  vision::EntityCropVectors one_missing = all;
  one_missing[3].reset();
  require(with(one_missing) == one_missing && decodes == 1, "only the missing crop is decoded");
  (void)with(std::nullopt);
  require(decodes == 7, "handed-back crops are decoded here, one decode a window");

  vision::EntityCropVectors short_answer(all.begin(), all.end() - 1);
  vision::EntityCropVectors wrong_size = all;
  wrong_size[0]->push_back(0.0f);
  for (const vision::EntityCropVectors& wrong : {short_answer, wrong_size}) {
    bool threw = false;
    try {
      (void)with(wrong);
    } catch (const vision::DispatchedWorkError&) {
      threw = true;
    }
    require(threw, "an answer that does not fit the crops fails the build");
  }

}

// A stopped build or a model that cannot load ends the batch at the next
// decode, even when no crop ever reaches the model.
void test_batch_ends_early() {
  const std::vector<vision::EntityCropJob> jobs = crop_jobs();
  const svp::models::OnnxSession unloaded;
  std::mutex inference;
  std::atomic<std::size_t> decodes{0};
  const vision::EntityCropFrameSource frames = counting_frames(decodes);
  vision::EntityCropFrameSource undecodable;
  undecodable.decode_window = [&decodes](const std::vector<std::int64_t>&,
                                         std::span<const std::size_t>, int, int) {
    ++decodes;
    return std::vector<vision::ColorRasterFrame>{};
  };
  const auto run = [&](const vision::EntityCropFrameSource& source,
                       std::function<void()> check_continue,
                       std::function<bool()> model_unavailable) {
    decodes = 0;
    return vision::embed_entity_crop_batch(
        [&unloaded] { return &unloaded; }, jobs, source, kDim,
        {.decode = {}, .inference = inference, .check_continue = std::move(check_continue),
         .model_unavailable = std::move(model_unavailable)});
  };
  const vision::EntityCropVectors none(jobs.size());

  // The check that comes after the first decode, and the one after its first
  // inference, each end it.
  for (const std::size_t last : {std::size_t{2}, std::size_t{3}}) {
    std::size_t checks = 0;
    bool stopped = false;
    try {
      (void)run(frames, [&] { if (++checks == last) throw std::runtime_error("stopped"); }, {});
    } catch (const std::runtime_error& error) {
      stopped = std::string(error.what()) == "stopped";
    }
    require(stopped && checks == last && decodes == 1, "a stop between crops ends the batch");
  }
  bool stopped = false;
  try {
    (void)run(undecodable, [&] { if (decodes == 1) throw std::runtime_error("stopped"); }, {});
  } catch (const std::runtime_error&) {
    stopped = true;
  }
  require(stopped && decodes == 1, "a stop ends a batch whose crops do not decode");

  require(run(frames, {}, [] { return true; }) == none && decodes == 0,
          "a model already known not to load decodes nothing");
  require(run(undecodable, {}, [&] { return decodes == 2; }) == none && decodes == 2,
          "nothing more is decoded once the model is known not to load");
  (void)run(undecodable, {}, [] { return false; });
  require(decodes > 7, "with a model every window is decoded, and its crops again alone");
}

// Crops take the keyframes' slots and rate, and count their decoders in their
// own memory.
void test_crops_share_the_keyframe_capacity() {
  std::map<std::string, svp::builder::DispatchedTypeCapacity, std::less<>> capacities;
  calibration::add_shared_capacities(capacities);
  require(capacities.empty(), "a Mac that measured no keyframes takes no crops");
  capacities[std::string(tasks::kEmbedKeyframeBatchTaskType)] = {
      .coordinator_slots = 3,
      .seconds_per_item = 0.25,
      .asr_costs = std::nullopt,
      .calibrated_peak_rss_mb = tasks::kEmbedKeyframeBatchEstimatedPeakRssMb};
  calibration::add_shared_capacities(capacities);
  require(capacities.size() == 2 && capacities.at(kType).coordinator_slots == 3 &&
              capacities.at(kType).seconds_per_item == 0.25,
          "crops take the keyframes' slots and rate");
  require(tasks::kEmbedEntityCropBatchProcessPeakRssMb <=
              *capacities.at(kType).calibrated_peak_rss_mb,
          "a crop task's process fits the memory those slots were sized for");

  // Its decoder was not sized for, so a second one starts on this Mac only
  // where the free memory covers it.
  const std::uint64_t task_mb =
      tasks::embed_entity_crop_batch_estimated_peak_mb(kSourceWidth, kSourceHeight);
  std::uint64_t free_mb = 2 * task_mb - 1;
  engine::LocalSlotMemory memory([&free_mb] { return free_mb * 1024 * 1024; });
  const auto start = [&] {
    return memory.start(task_mb, capacities.at(kType).calibrated_peak_rss_mb);
  };
  {
    const auto first = start();
    require(first.reservation.has_value() && !start().reservation.has_value(),
            "two crop tasks do not start in the memory of one");
  }
  free_mb = 2 * task_mb;
  const auto first = start();
  require(first.reservation.has_value() && start().reservation.has_value(),
          "two crop tasks start where both fit");
}

}  // namespace

int main() {
  test_vectors_keep_their_crops();
  test_crops_are_handed_back();
  test_join_embeds_what_is_missing();
  test_batch_ends_early();
  test_crops_share_the_keyframe_capacity();
  std::cout << "entity crop dispatch tests passed\n";
  return 0;
}
