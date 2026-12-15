// Unit tests of embed.entity_crop_batch's contract (no models needed): how
// crops are cut into batches that keep a decode together, the parameter codec
// and validator, TaskSpec assembly, the output reader, and the results a
// runtime returns when it cannot start the task or the build stops it.

#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/exec_error.hpp"
#include "svp/exec/task_registry.hpp"
#include "svp/media/canonical_raster.hpp"
#include "svp/vision/entity_crop_decode_groups.hpp"
#include "svp/vision/tasks/dispatched_vision_tasks.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_spec.hpp"
#include "svp/vision/tasks/ffmpeg_build_identity.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/source_decoder_memory.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace exec = svp::exec;
namespace vision = svp::vision;
namespace tasks = svp::vision::tasks;
using Json = nlohmann::json;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

constexpr std::uint32_t kDim = 4;
constexpr int kSourceWidth = 1920;
constexpr int kSourceHeight = 1080;
constexpr const char* kModelId = "model_nomic_embed_vision_v1_5";
const std::string kTestFfmpegBuild = "b3:" + std::string(64, 'a');

vision::EntityCropJob window_job(std::size_t window, std::size_t ordinal, int x0) {
  std::vector<std::int64_t> timestamps;
  for (std::int64_t step = 0; step < 6; ++step) {
    timestamps.push_back(static_cast<std::int64_t>(window) * 10'000'000 + step * 250'000);
  }
  return {.decode = vision::EntityCropWindowReplay{window, std::move(timestamps), ordinal},
          .raster_width = 640, .raster_height = 360,
          .x0 = x0, .y0 = 0, .x1 = x0 + 10, .y1 = 20};
}

vision::EntityCropJob seek_job(std::int64_t seek_us, int x0) {
  return {.decode = vision::EntityCropSampleSeek{seek_us}, .raster_width = 640,
          .raster_height = 360, .x0 = x0, .y0 = 5, .x1 = x0 + 10, .y1 = 20};
}

// `per_window` crops in each of `windows` windows, interleaved, so the jobs
// of one decode are apart in the list.
std::vector<vision::EntityCropJob> interleaved_jobs(std::size_t windows, std::size_t per_window) {
  std::vector<vision::EntityCropJob> jobs;
  for (std::size_t crop = 0; crop < per_window; ++crop) {
    for (std::size_t window = 0; window < windows; ++window) {
      jobs.push_back(window_job(window, crop % 6, static_cast<int>(crop)));
    }
  }
  return jobs;
}

tasks::ItemBatchPolicy policy(double seconds_per_item) {
  tasks::ItemBatchPolicy measured;
  measured.estimated_seconds_per_item = seconds_per_item;
  return measured;
}

exec::ArtifactRef fake_source() {
  exec::Blake3Digest digest{};
  digest.fill(0x11);
  return {.blake3 = digest, .bytes = 4096, .media_type = "application/octet-stream",
          .role = std::string(tasks::kOcrFrameBatchSourceRole)};
}

tasks::EmbedEntityCropBatchTaskInputs task_inputs(const std::string& ffmpeg_build) {
  exec::Blake3Digest digest{};
  digest.fill(0x55);
  return {.build_session_id = "bs_test",
          .depends_on = {},
          .source = fake_source(),
          .source_width = kSourceWidth,
          .source_height = kSourceHeight,
          .model_ref = {.model_id = kModelId,
                        .model_bundle_id = std::string(kModelId) + "@test+blake3_" +
                                           exec::blake3_hex(digest).substr(0, 12),
                        .bundle_blake3 = digest},
          .model = {.model_id = kModelId, .execution_provider = "cpu",
                    .threads = {.intra_op = 2, .inter_op = 1}},
          .embedding_dim = kDim,
          .ffmpeg_build = ffmpeg_build,
          .batch_policy = policy(0.1)};
}

// Every job is in exactly one batch, and the jobs of one decode are in one
// batch, whatever the fleet's size.
void test_batches_keep_decodes_together() {
  std::vector<vision::EntityCropJob> jobs = interleaved_jobs(12, 5);
  jobs.push_back(seek_job(700'000, 1));
  jobs.push_back(seek_job(700'000, 40));
  std::size_t fewest = jobs.size();
  std::size_t most = 0;
  for (const std::size_t slots : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{7},
                                  std::size_t{1000}}) {
    const tasks::EntityCropBatchPlan plan =
        tasks::plan_entity_crop_batches(jobs, policy(0.1), slots, kDim);
    std::set<std::size_t> placed(plan.order.begin(), plan.order.end());
    require(plan.order.size() == jobs.size() && placed.size() == jobs.size() &&
                *placed.rbegin() == jobs.size() - 1,
            "the order holds every job once");
    std::uint64_t next = 0;
    std::map<std::size_t, std::size_t> batch_of;
    for (std::size_t batch = 0; batch < plan.batches.size(); ++batch) {
      require(plan.batches[batch].first == next && plan.batches[batch].count > 0,
              "batches cover the order without gaps");
      for (std::uint64_t at = 0; at < plan.batches[batch].count; ++at) {
        batch_of[plan.order[next + at]] = batch;
      }
      next += plan.batches[batch].count;
    }
    require(next == jobs.size(), "batches end with the order");
    for (const std::vector<std::size_t>& group : vision::entity_crop_decode_groups(jobs)) {
      for (const std::size_t job : group) {
        require(batch_of.at(job) == batch_of.at(group.front()), "a decode is in one batch");
      }
    }
    fewest = std::min(fewest, plan.batches.size());
    most = std::max(most, plan.batches.size());
  }
  require(fewest < most && most == vision::entity_crop_decode_groups(jobs).size(),
          "more slots give more batches, down to one decode each");
}

// The time and byte limits of every dispatched task still hold, even when
// they split a decode.
void test_batches_respect_the_task_limits() {
  const std::vector<vision::EntityCropJob> jobs = interleaved_jobs(1, 50);
  const tasks::ItemBatchPolicy by_time = policy(1.0);
  for (const tasks::ItemBatch& batch :
       tasks::plan_entity_crop_batches(jobs, by_time, 1, kDim).batches) {
    require(batch.count <= tasks::item_batch_size_by_time(by_time), "a batch fits the time target");
  }
  tasks::ItemBatchPolicy by_result = policy(0.001);
  by_result.max_result_bytes = 7 * kDim * sizeof(float);
  for (const tasks::ItemBatch& batch :
       tasks::plan_entity_crop_batches(jobs, by_result, 1, kDim).batches) {
    require(batch.count <= 7, "a batch fits the result budget");
  }
  tasks::ItemBatchPolicy by_parameters = policy(0.001);
  by_parameters.max_parameter_bytes = 600;
  const tasks::EntityCropBatchPlan plan =
      tasks::plan_entity_crop_batches(jobs, by_parameters, 1, kDim);
  require(plan.batches.size() > 1, "the parameter budget splits the decode");
  for (const tasks::ItemBatch& batch : plan.batches) {
    std::uint64_t bytes = tasks::embed_entity_crop_decode_parameter_bytes(jobs.front());
    for (std::uint64_t at = batch.first; at < batch.first + batch.count; ++at) {
      bytes += tasks::embed_entity_crop_parameter_bytes(
          {.ordinal = at, .job = jobs[plan.order[at]]});
    }
    require(batch.count == 1 || bytes <= by_parameters.max_parameter_bytes,
            "a batch fits the parameter budget");
  }
  require(tasks::plan_entity_crop_batches({}, by_time, 3, kDim).batches.empty(),
          "no crops are no batches");
}

void test_spec_carries_the_jobs() {
  std::vector<vision::EntityCropJob> jobs = interleaved_jobs(2, 3);
  jobs.push_back(seek_job(700'000, 1));
  jobs.push_back(seek_job(700'000, 40));
  const tasks::EntityCropBatchPlan plan =
      tasks::plan_entity_crop_batches(jobs, policy(0.1), 2, kDim);
  require(plan.batches.size() > 1, "the test needs several batches");
  std::set<std::string> ids;
  const tasks::EmbedEntityCropBatchTaskInputs inputs = task_inputs(kTestFfmpegBuild);
  for (const tasks::ItemBatch& batch : plan.batches) {
    const exec::TaskSpec spec =
        tasks::make_embed_entity_crop_batch_task_spec(inputs, jobs, plan, batch);
    require(ids.insert(spec.task_id).second, "every batch has its own task ID");
    require(spec.inputs.contains(std::string(tasks::kEmbedEntityCropBatchSourceInput)) &&
                spec.resources.est_peak_rss_mb ==
                    tasks::embed_entity_crop_batch_estimated_peak_mb(kSourceWidth, kSourceHeight),
            "the spec names its source and its memory");
    require(spec.resources.est_cpu_threads ==
                static_cast<std::uint64_t>(inputs.model.threads.intra_op) +
                    tasks::kEmbedEntityCropBatchDecodeLanes,
            "the spec counts the inference threads and its decoders");
    const tasks::EmbedEntityCropBatchParameters read =
        tasks::embed_entity_crop_batch_parameters_from_json(spec.parameters);
    require(read.crops.size() == batch.count, "the spec carries its crops");
    for (std::uint64_t at = 0; at < batch.count; ++at) {
      require(read.crops[at].ordinal == batch.first + at &&
                  read.crops[at].job == jobs[plan.order[batch.first + at]],
              "each crop keeps its decode, raster, box and output");
    }
    std::size_t decodes = 0;
    std::set<std::string> distinct;
    for (const Json& group : spec.parameters.at("groups")) {
      ++decodes;
      Json decode = group;
      decode.erase("crops");
      distinct.insert(decode.dump());
    }
    require(decodes == distinct.size(), "a decode is written once");
  }
  bool threw = false;
  try {
    (void)tasks::make_embed_entity_crop_batch_task_spec(
        task_inputs(kTestFfmpegBuild), jobs, plan, {.first = jobs.size(), .count = 1});
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  require(threw, "a batch outside the crops is refused");
}

// A task's memory counts every decoder it runs, and a decoder's follows the
// source's frames, not the raster the crops are cut from.
void test_memory_counts_the_decoders() {
  const auto estimate = [](int width, int height) {
    return tasks::embed_entity_crop_batch_estimated_peak_mb(width, height);
  };
  const std::uint64_t decoder = tasks::source_decoder_estimated_peak_mb(kSourceWidth, kSourceHeight);
  require(estimate(kSourceWidth, kSourceHeight) ==
              tasks::kEmbedEntityCropBatchProcessPeakRssMb +
                  tasks::kEmbedEntityCropBatchDecodeLanes * decoder,
          "a task needs its process and its decoders");
  require(estimate(2 * kSourceWidth, 2 * kSourceHeight) > estimate(kSourceWidth, kSourceHeight) &&
              estimate(kSourceHeight, kSourceWidth) == estimate(kSourceWidth, kSourceHeight),
          "a source with more pixels needs more, whichever way it is turned");
  std::size_t refused = 0;
  for (const auto& [width, height] : {std::pair{0, kSourceHeight}, std::pair{kSourceWidth, 0}}) {
    try {
      (void)estimate(width, height);
    } catch (const std::invalid_argument&) {
      ++refused;
    }
  }
  require(refused == 2, "a source without a size has no estimate");
}

void test_parameters_are_checked() {
  const std::vector<vision::EntityCropJob> jobs = {window_job(0, 1, 0), window_job(0, 2, 5),
                                                   seek_job(900'000, 3)};
  const tasks::EntityCropBatchPlan plan{.order = {0, 1, 2}, .batches = {{.first = 0, .count = 3}}};
  const Json valid = tasks::make_embed_entity_crop_batch_task_spec(
                         task_inputs(kTestFfmpegBuild), jobs, plan, plan.batches.front())
                         .parameters;
  require(!tasks::validate_embed_entity_crop_batch_parameters(valid), "built parameters are valid");
  const std::vector<std::pair<std::string, std::function<void(Json&)>>> breaks = {
      {"an unknown field", [](Json& v) { v["extra"] = 1; }},
      {"no groups", [](Json& v) { v["groups"] = Json::array(); }},
      {"a group without crops", [](Json& v) { v["groups"][0]["crops"] = Json::array(); }},
      {"a group with two decodes", [](Json& v) { v["groups"][0]["seek_us"] = 1; }},
      {"a box outside the raster", [](Json& v) { v["groups"][0]["crops"][0]["box"][2] = 641; }},
      {"a negative box", [](Json& v) { v["groups"][0]["crops"][0]["box"][0] = -1; }},
      {"an empty box", [](Json& v) { v["groups"][0]["crops"][0]["box"] = {5, 5, 5, 9}; }},
      {"a short box", [](Json& v) { v["groups"][0]["crops"][0]["box"] = {0, 0, 5}; }},
      {"an output outside its window",
       [](Json& v) { v["groups"][0]["crops"][0]["output_ordinal"] = 6; }},
      {"timestamps out of order",
       [](Json& v) { v["groups"][0]["window"]["timestamps_us"][1] = 0; }},
      {"a timestamp that is no integer",
       [](Json& v) { v["groups"][0]["window"]["timestamps_us"][1] = "x"; }},
      {"ordinals out of order", [](Json& v) { v["groups"][1]["crops"][0]["ordinal"] = 0; }},
      {"a negative seek", [](Json& v) { v["groups"][1]["seek_us"] = -1; }},
      {"a raster wider than an analysis frame",
       [](Json& v) {
         v["groups"][0]["width"] = svp::media::kCanonicalLongestDisplayDimension + 1;
       }},
      {"a raster taller than an analysis frame",
       [](Json& v) {
         v["groups"][0]["height"] = svp::media::kCanonicalLongestDisplayDimension + 1;
       }},
      {"one window with two sets of timestamps",
       [](Json& v) {
         v["groups"][1] = v["groups"][0];
         v["groups"][1]["crops"] = Json::array({v["groups"][0]["crops"][1]});
         v["groups"][0]["crops"].erase(1);
         v["groups"][1]["window"]["timestamps_us"].push_back(std::int64_t{60'000'000});
       }},
      {"threads left to the Mac", [](Json& v) { v["threads"]["intra_op"] = 0; }},
      {"an unnamed decoder", [](Json& v) { v["decode"]["ffmpeg_build"] = "n7"; }},
  };
  for (const auto& [what, change] : breaks) {
    Json broken = valid;
    change(broken);
    require(tasks::validate_embed_entity_crop_batch_parameters(broken).has_value(),
            what + " is refused");
  }

  // A window may be named again after another decode.
  const std::vector<vision::EntityCropJob> apart = {window_job(0, 1, 0), seek_job(900'000, 3),
                                                    window_job(0, 2, 5)};
  const Json again = tasks::make_embed_entity_crop_batch_task_spec(
                         task_inputs(kTestFfmpegBuild), apart, plan, plan.batches.front())
                         .parameters;
  require(again.at("groups").size() == 3 &&
              !tasks::validate_embed_entity_crop_batch_parameters(again),
          "a window named twice with the same times is valid");
}

std::vector<std::byte> bytes_of(const std::string& text) {
  std::vector<std::byte> bytes(text.size());
  std::memcpy(bytes.data(), text.data(), text.size());
  return bytes;
}

void test_output_reads_back() {
  const std::vector<vision::EntityCropJob> jobs = {window_job(0, 1, 0), window_job(0, 2, 5)};
  const tasks::EntityCropBatchPlan plan{.order = {1, 0}, .batches = {{.first = 0, .count = 2}}};
  const exec::TaskSpec spec = tasks::make_embed_entity_crop_batch_task_spec(
      task_inputs(kTestFfmpegBuild), jobs, plan, plan.batches.front());
  const std::vector<float> vector = {0.5f, -0.5f, 0.5f, -0.5f};
  std::vector<std::byte> data(vector.size() * sizeof(float));
  std::memcpy(data.data(), vector.data(), data.size());
  const auto read = [&](const std::string& records) {
    const std::vector<std::byte> record_bytes = bytes_of(records);
    return tasks::read_embed_entity_crop_batch_output(
        spec,
        {exec::make_artifact_ref(record_bytes, "application/x-ndjson",
                                 std::string(tasks::kEmbedEntityCropRecordsRole)),
         exec::make_artifact_ref(data, "application/octet-stream",
                                 std::string(tasks::kEmbedEntityCropVectorsRole))},
        {record_bytes, data});
  };
  const std::string embedded = R"({"data_bytes":16,"data_offset":0,"embedded":true,"ordinal":0})" "\n";
  const std::string failed = R"({"embedded":false,"ordinal":1})" "\n";
  const vision::EntityCropVectors vectors = read(embedded + failed);
  require(vectors.size() == 2 && vectors[0] == vector && !vectors[1],
          "output reads back vectors and crops without one");
  for (const std::string& wrong :
       {embedded, failed + embedded,
        std::string(R"({"data_bytes":12,"data_offset":0,"embedded":true,"ordinal":0})" "\n") + failed}) {
    bool threw = false;
    try {
      (void)read(wrong);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    require(threw, "records that do not match the spec are refused");
  }
}

// Without the model, a worker fails retryably and the coordinator reports
// every crop failed, so the join embeds them itself. A stopped build stops
// the task.
void test_runtime_failures() {
  const char* configured = std::getenv("SVP_FFMPEG");
  const std::filesystem::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
  const std::optional<std::string> build = tasks::cached_ffmpeg_build_identity(ffmpeg);
  const std::vector<vision::EntityCropJob> jobs = {window_job(0, 1, 0), seek_job(1, 2)};
  const tasks::EntityCropBatchPlan plan{.order = {0, 1}, .batches = {{.first = 0, .count = 2}}};
  const exec::TaskSpec spec = tasks::make_embed_entity_crop_batch_task_spec(
      task_inputs(build.value_or(kTestFfmpegBuild)), jobs, plan, plan.batches.front());
  const std::filesystem::path cache =
      std::filesystem::temp_directory_path() / "svp-entity-crop-empty-cache";
  std::filesystem::create_directories(cache);
  std::vector<std::vector<std::byte>> stored;
  const auto run = [&](bool record_start_failures, const exec::CancellationToken& token) {
    stored.clear();
    exec::TaskTypeRegistry registry;
    tasks::register_dispatched_vision_tasks(
        registry, {.model_cache_root = cache,
                   .model_cache_for = {},
                   .ffmpeg_path = ffmpeg,
                   .scratch_dir = cache,
                   .write_output =
                       [&](std::span<const std::byte> bytes, std::string media_type,
                           std::string role) {
                         stored.emplace_back(bytes.begin(), bytes.end());
                         return exec::make_artifact_ref(bytes, std::move(media_type),
                                                        std::move(role));
                       },
                   .record_start_failures = record_start_failures});
    exec::ResolvedInputs inputs;
    inputs[std::string(tasks::kEmbedEntityCropBatchSourceInput)] = {.ref = fake_source(),
                                                                    .path = cache / "none"};
    return registry.execute(spec, inputs, token);
  };
  const exec::CancellationToken running;
  const exec::TaskResult on_worker = run(false, running);
  require(on_worker.status == exec::TaskStatus::failed && on_worker.error &&
              on_worker.error->retryable,
          "a worker that cannot start the task fails retryably");
  const exec::TaskResult on_coordinator = run(true, running);
  require(on_coordinator.status == exec::TaskStatus::succeeded, "the coordinator reports crops");
  const vision::EntityCropVectors vectors =
      tasks::read_embed_entity_crop_batch_output(spec, on_coordinator.outputs, stored);
  require(vectors.size() == 2 && !vectors[0] && !vectors[1],
          "every crop is reported failed, for the join to embed itself");

  exec::CancellationToken stopped;
  stopped.request();
  bool cancelled = false;
  try {
    (void)run(true, stopped);
  } catch (const exec::ExecError& error) {
    cancelled = error.code() == exec::ExecErrorCode::cancelled;
  }
  require(cancelled && stored.empty(), "a stopped build stops the task");
  std::filesystem::remove_all(cache);
}

}  // namespace

int main() {
  test_batches_keep_decodes_together();
  test_batches_respect_the_task_limits();
  test_spec_carries_the_jobs();
  test_memory_counts_the_decoders();
  test_parameters_are_checked();
  test_output_reads_back();
  test_runtime_failures();
  std::cout << "embed.entity_crop_batch tests passed\n";
  return 0;
}
