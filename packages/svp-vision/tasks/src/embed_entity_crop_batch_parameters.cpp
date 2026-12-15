#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"

#include "onnx_model_parameters_json.hpp"
#include "parameter_fields.hpp"

#include "svp/media/canonical_raster.hpp"
#include "svp/vision/entity_crop_decode_groups.hpp"

#include <limits>
#include <set>
#include <stdexcept>
#include <variant>

namespace svp::vision::tasks {
namespace {

using detail::Json;

// x0, y0, x1, y1.
constexpr std::size_t kBoxValues = 4;

const detail::ParameterFields& fields() {
  static const detail::ParameterFields kFields(kEmbedEntityCropBatchTaskType);
  return kFields;
}

Json crop_to_json(const OrderedEntityCrop& crop) {
  const EntityCropJob& job = crop.job;
  Json value{{"box", {job.x0, job.y0, job.x1, job.y1}}, {"ordinal", crop.ordinal}};
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    value["output_ordinal"] = window->output_ordinal;
  }
  return value;
}

// The group a crop's decode opens, without its crops.
Json decode_to_json(const EntityCropJob& job) {
  Json value{{"height", job.raster_height}, {"width", job.raster_width}};
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    value["window"] = {{"index", window->window_index}, {"timestamps_us", window->timestamps_us}};
  } else {
    value["seek_us"] = std::get<EntityCropSampleSeek>(job.decode).seek_us;
  }
  return value;
}

EntityCropWindowReplay window_from_json(const Json& group, const std::string& where) {
  const Json& window = group.at("window");
  const std::string window_where = where + ".window";
  fields().require_fields(window, {"index", "timestamps_us"}, window_where);
  EntityCropWindowReplay replay;
  replay.window_index = fields().integer_at<std::size_t>(window, "index", window_where, 0);
  for (const Json& timestamp : fields().array_at(window, "timestamps_us", window_where)) {
    if (!timestamp.is_number_integer() ||
        (timestamp.is_number_unsigned() &&
         timestamp.get<std::uint64_t>() >
             static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) {
      fields().reject(window_where + ".timestamps_us must hold integers");
    }
    const auto value = timestamp.get<std::int64_t>();
    if (value < 0 || (!replay.timestamps_us.empty() && value <= replay.timestamps_us.back())) {
      fields().reject(window_where + ".timestamps_us must be non-negative and strictly ascending");
    }
    replay.timestamps_us.push_back(value);
  }
  return replay;
}

void read_box(const Json& crop, const std::string& where, EntityCropJob& job) {
  const Json& box = fields().array_at(crop, "box", where);
  if (box.size() != kBoxValues) fields().reject(where + ".box must hold x0, y0, x1, y1");
  const Json named{{"x0", box[0]}, {"y0", box[1]}, {"x1", box[2]}, {"y1", box[3]}};
  const std::string box_where = where + ".box";
  job.x0 = fields().integer_at<int>(named, "x0", box_where, 0);
  job.y0 = fields().integer_at<int>(named, "y0", box_where, 0);
  job.x1 = fields().integer_at<int>(named, "x1", box_where, 1, job.raster_width);
  job.y1 = fields().integer_at<int>(named, "y1", box_where, 1, job.raster_height);
  if (job.x0 >= job.x1 || job.y0 >= job.y1) fields().reject(box_where + " is empty");
}

void read_group(const Json& group, const std::string& where,
                std::vector<OrderedEntityCrop>& crops) {
  const bool replays_window = group.is_object() && group.contains("window");
  fields().require_fields(group, {"crops", "height", "width", replays_window ? "window" : "seek_us"},
                          where);
  EntityCropJob job;
  job.raster_width = fields().integer_at<int>(group, "width", where, 1,
                                              svp::media::kCanonicalLongestDisplayDimension);
  job.raster_height = fields().integer_at<int>(group, "height", where, 1,
                                               svp::media::kCanonicalLongestDisplayDimension);
  if (replays_window) {
    job.decode = window_from_json(group, where);
  } else {
    job.decode = EntityCropSampleSeek{fields().integer_at<std::int64_t>(group, "seek_us", where, 0)};
  }
  const Json& group_crops = fields().array_at(group, "crops", where);
  if (group_crops.empty()) fields().reject(where + ".crops must not be empty");
  for (std::size_t index = 0; index < group_crops.size(); ++index) {
    const Json& crop = group_crops[index];
    const std::string crop_where = where + ".crops[" + std::to_string(index) + "]";
    std::set<std::string> expected{"box", "ordinal"};
    if (replays_window) expected.insert("output_ordinal");
    fields().require_fields(crop, expected, crop_where);
    read_box(crop, crop_where, job);
    if (auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
      window->output_ordinal =
          fields().integer_at<std::size_t>(crop, "output_ordinal", crop_where, 0);
      if (window->output_ordinal >= window->timestamps_us.size()) {
        fields().reject(crop_where + ".output_ordinal is outside its window");
      }
    }
    OrderedEntityCrop ordered{
        .ordinal = fields().integer_at<std::uint64_t>(crop, "ordinal", crop_where, 0), .job = job};
    if (!crops.empty() && ordered.ordinal <= crops.back().ordinal) {
      fields().reject(crop_where + " is not strictly after the crop before it");
    }
    crops.push_back(std::move(ordered));
  }
}

// Crops decoded together (entity_crop_decode_groups.hpp) take their frames
// from the first one's window, so all of them must name the same timestamps.
void require_one_window_per_decode(const std::vector<OrderedEntityCrop>& crops) {
  std::vector<EntityCropJob> jobs;
  jobs.reserve(crops.size());
  for (const OrderedEntityCrop& crop : crops) jobs.push_back(crop.job);
  for (const std::vector<std::size_t>& group : entity_crop_decode_groups(jobs)) {
    const auto* first = std::get_if<EntityCropWindowReplay>(&jobs[group.front()].decode);
    if (first == nullptr) continue;
    for (const std::size_t index : group) {
      if (std::get<EntityCropWindowReplay>(jobs[index].decode).timestamps_us !=
          first->timestamps_us) {
        fields().reject("groups name window " + std::to_string(first->window_index) +
                        " with different timestamps_us");
      }
    }
  }
}

}  // namespace

std::uint64_t embed_entity_crop_parameter_bytes(const OrderedEntityCrop& crop) {
  return crop_to_json(crop).dump().size();
}

std::uint64_t embed_entity_crop_decode_parameter_bytes(const EntityCropJob& job) {
  return decode_to_json(job).dump().size();
}

Json embed_entity_crop_batch_parameters_to_json(const EmbedEntityCropBatchParameters& parameters) {
  Json groups = Json::array();
  Json open_decode;
  for (const OrderedEntityCrop& crop : parameters.crops) {
    Json decode = decode_to_json(crop.job);
    if (groups.empty() || decode != open_decode) {
      groups.push_back(decode);
      groups.back()["crops"] = Json::array();
      open_decode = std::move(decode);
    }
    groups.back()["crops"].push_back(crop_to_json(crop));
  }
  Json value{{"decode", {{"ffmpeg_build", parameters.ffmpeg_build}}},
             {"embedding_dim", parameters.embedding_dim},
             {"groups", std::move(groups)}};
  detail::add_onnx_model_fields(value, parameters.model);
  (void)embed_entity_crop_batch_parameters_from_json(value);
  return value;
}

EmbedEntityCropBatchParameters embed_entity_crop_batch_parameters_from_json(const Json& value) {
  fields().require_fields(value,
                          {"decode", "embedding_dim", "execution_provider", "groups", "model_id",
                           "threads"},
                          "parameters");
  EmbedEntityCropBatchParameters parameters;
  parameters.embedding_dim =
      fields().integer_at<std::uint32_t>(value, "embedding_dim", "parameters", 1);
  parameters.model = detail::onnx_model_fields_from_json(fields(), value);
  const Json& decode = value.at("decode");
  fields().require_fields(decode, {"ffmpeg_build"}, "decode");
  parameters.ffmpeg_build = fields().ffmpeg_build_at(decode, "decode");
  const Json& groups = fields().array_at(value, "groups", "parameters");
  if (groups.empty()) fields().reject("groups must not be empty");
  for (std::size_t index = 0; index < groups.size(); ++index) {
    read_group(groups[index], "groups[" + std::to_string(index) + "]", parameters.crops);
  }
  require_one_window_per_decode(parameters.crops);
  return parameters;
}

std::optional<std::string> validate_embed_entity_crop_batch_parameters(const Json& value) {
  try {
    (void)embed_entity_crop_batch_parameters_from_json(value);
    return std::nullopt;
  } catch (const std::invalid_argument& error) {
    return std::string(error.what());
  } catch (const Json::exception& error) {
    return std::string(kEmbedEntityCropBatchTaskType) + " parameters: " + error.what();
  }
}

}  // namespace svp::vision::tasks
