#include "embed_entity_crop_batch_execution.hpp"

#include "numeric_bytes.hpp"
#include "onnx_task_common.hpp"
#include "task_results.hpp"

#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/entity_crop_frame_source.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_spec.hpp"

#include <chrono>
#include <future>
#include <mutex>
#include <utility>
#include <vector>

namespace svp::vision::tasks::detail {
namespace {

// The attempt's result: one record per crop, in spec order, and the vectors
// of the crops that have one.
svp::exec::TaskResult succeeded(const svp::exec::TaskSpec& spec,
                                const DispatchedTaskEnvironment& environment,
                                const EmbedEntityCropBatchParameters& parameters,
                                const EntityCropVectors& vectors) {
  std::vector<nlohmann::json> records;
  std::vector<std::byte> data;
  std::size_t embedded = 0;
  for (std::size_t index = 0; index < parameters.crops.size(); ++index) {
    nlohmann::json record = nlohmann::json::object();
    if (vectors[index]) {
      ++embedded;
      record = append_data(data, values_to_bytes(*vectors[index]));
    }
    record["embedded"] = vectors[index].has_value();
    record["ordinal"] = parameters.crops[index].ordinal;
    records.push_back(std::move(record));
  }
  return succeeded_result(spec, environment.write_output, records, data,
                          kEmbedEntityCropRecordsRole, kEmbedEntityCropVectorsRole,
                          {{"crops", records.size()}, {"embedded", embedded}});
}

}  // namespace

svp::exec::TaskResult execute_embed_entity_crop_batch(
    const svp::exec::TaskSpec& spec, const svp::exec::ResolvedInputs& inputs,
    const svp::exec::CancellationToken& cancellation,
    const DispatchedTaskEnvironment& environment, OnnxModelPool& models) {
  svp::exec::throw_if_cancelled(cancellation, "embed.entity_crop_batch start");
  const EmbedEntityCropBatchParameters parameters =
      embed_entity_crop_batch_parameters_from_json(spec.parameters);
  if (spec.inputs.size() != 1 ||
      !spec.inputs.contains(std::string(kEmbedEntityCropBatchSourceInput))) {
    return failed_result(spec, kEmbedEntityCropBatchTaskType, "invalid_inputs",
                         "inputs must be exactly `" +
                             std::string(kEmbedEntityCropBatchSourceInput) + "`",
                         false);
  }
  const CouldNotStart could_not_start = [&](std::string code, std::string reason) {
    if (!environment.record_start_failures) {
      return failed_result(spec, kEmbedEntityCropBatchTaskType, std::move(code),
                           std::move(reason), true);
    }
    // The join embeds every crop itself (svp/vision/dispatched_work.hpp).
    return succeeded(spec, environment, parameters, EntityCropVectors(parameters.crops.size()));
  };
  if (auto ended = check_ffmpeg_build(spec, kEmbedEntityCropBatchTaskType,
                                      parameters.ffmpeg_build, environment, could_not_start)) {
    return std::move(*ended);
  }
  // The model loads while the first crops decode.
  const std::shared_future<OnnxTaskStart> starting = std::async(std::launch::async, [&] {
    return start_onnx_task(spec, kEmbedEntityCropBatchTaskType, parameters.model, false,
                           environment, models, could_not_start);
  });

  std::vector<EntityCropJob> jobs;
  jobs.reserve(parameters.crops.size());
  for (const OrderedEntityCrop& crop : parameters.crops) {
    jobs.push_back(crop.job);
  }
  std::mutex inference;
  const EntityCropVectors vectors = embed_entity_crop_batch(
      [starting]() -> const svp::models::OnnxSession* {
        const OnnxTaskStart& start = starting.get();
        return start.result ? nullptr : &start.model->model().session;
      },
      jobs,
      ffmpeg_entity_crop_frame_source(
          inputs.at(std::string(kEmbedEntityCropBatchSourceInput)).path, environment.ffmpeg_path),
      parameters.embedding_dim,
      {.decode = {.parallel_groups = kEmbedEntityCropBatchDecodeLanes,
                  .can_start_parallel_group = {},
                  .can_start_decode = {}},
       .inference = inference,
       .check_continue =
           [&cancellation] {
             svp::exec::throw_if_cancelled(cancellation, "embed.entity_crop_batch between crops");
           },
       .model_unavailable =
           [starting] {
             return starting.wait_for(std::chrono::seconds(0)) == std::future_status::ready &&
                    starting.get().result.has_value();
           }});
  if (starting.get().result) {
    return *starting.get().result;
  }
  svp::exec::throw_if_cancelled(cancellation, "embed.entity_crop_batch before output");
  return succeeded(spec, environment, parameters, vectors);
}

}  // namespace svp::vision::tasks::detail
