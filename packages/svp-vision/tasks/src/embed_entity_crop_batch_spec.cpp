#include "svp/vision/tasks/embed_entity_crop_batch_spec.hpp"

#include "numeric_bytes.hpp"
#include "task_results.hpp"
#include "task_spec_assembly.hpp"

#include "svp/vision/tasks/source_decoder_memory.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace svp::vision::tasks {

svp::exec::TaskOrderKey embed_entity_crop_batch_order_key(const ItemBatch& batch) {
  return detail::item_batch_order_key(kEmbedEntityCropBatchLane, batch);
}

std::uint64_t embed_entity_crop_batch_estimated_peak_mb(int source_width, int source_height) {
  return kEmbedEntityCropBatchProcessPeakRssMb +
         kEmbedEntityCropBatchDecodeLanes *
             source_decoder_estimated_peak_mb(source_width, source_height);
}

svp::exec::TaskSpec make_embed_entity_crop_batch_task_spec(
    const EmbedEntityCropBatchTaskInputs& inputs, const std::vector<EntityCropJob>& jobs,
    const EntityCropBatchPlan& plan, const ItemBatch& batch) {
  if (batch.count == 0 || batch.first >= plan.order.size() ||
      batch.count > plan.order.size() - batch.first) {
    throw std::invalid_argument("embed.entity_crop_batch batch is outside the crops");
  }
  EmbedEntityCropBatchParameters parameters;
  parameters.model = inputs.model;
  parameters.embedding_dim = inputs.embedding_dim;
  parameters.ffmpeg_build = inputs.ffmpeg_build;
  for (std::uint64_t position = batch.first; position < batch.first + batch.count; ++position) {
    parameters.crops.push_back({.ordinal = position, .job = jobs.at(plan.order[position])});
  }
  return detail::assemble_task_spec(detail::SpecAssembly{
      .build_session_id = inputs.build_session_id,
      .depends_on = inputs.depends_on,
      .task_type = std::string(kEmbedEntityCropBatchTaskType),
      .task_type_version = kEmbedEntityCropBatchTaskTypeVersion,
      .task_id = detail::item_batch_task_id(kEmbedEntityCropBatchTaskType, batch),
      .model_refs = {inputs.model_ref},
      .source = inputs.source,
      .source_input_name = std::string(kEmbedEntityCropBatchSourceInput),
      .parameters = embed_entity_crop_batch_parameters_to_json(parameters),
      .resources = svp::exec::TaskResources{
          .est_peak_rss_mb = embed_entity_crop_batch_estimated_peak_mb(inputs.source_width,
                                                                       inputs.source_height),
          // The inference threads, and the least a decoder needs: ffmpeg sizes
          // its own threads from the Mac it runs on.
          .est_cpu_threads =
              static_cast<std::uint64_t>(std::max(1, inputs.model.threads.intra_op)) +
              kEmbedEntityCropBatchDecodeLanes,
          .est_seconds = item_batch_estimated_seconds(inputs.batch_policy, batch.count)},
  });
}

EntityCropVectors read_embed_entity_crop_batch_output(
    const svp::exec::TaskSpec& spec, const std::vector<svp::exec::ArtifactRef>& outputs,
    const std::vector<std::vector<std::byte>>& payloads) {
  const EmbedEntityCropBatchParameters parameters =
      embed_entity_crop_batch_parameters_from_json(spec.parameters);
  const detail::RecordsAndData read = detail::read_records_and_data(
      spec, outputs, payloads, kEmbedEntityCropRecordsRole, kEmbedEntityCropVectorsRole);
  if (read.records.size() != parameters.crops.size()) {
    throw std::invalid_argument(spec.task_id + ": output has " +
                                std::to_string(read.records.size()) + " records for " +
                                std::to_string(parameters.crops.size()) + " crops");
  }
  EntityCropVectors vectors;
  vectors.reserve(read.records.size());
  for (std::size_t index = 0; index < read.records.size(); ++index) {
    const nlohmann::json& record = read.records[index];
    const std::string where = spec.task_id + " record " + std::to_string(index);
    if (record.at("ordinal").get<std::uint64_t>() != parameters.crops[index].ordinal) {
      throw std::invalid_argument(where + " is not crop " +
                                  std::to_string(parameters.crops[index].ordinal));
    }
    if (!record.at("embedded").get<bool>()) {
      vectors.push_back(std::nullopt);
      continue;
    }
    vectors.push_back(detail::values_from_bytes<float>(
        detail::record_data(record, read.data, where), parameters.embedding_dim, where));
  }
  return vectors;
}

}  // namespace svp::vision::tasks
