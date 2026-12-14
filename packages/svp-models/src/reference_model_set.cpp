#include "svp/models/reference_model_set.hpp"

#include "svp/models/error.hpp"
#include "svp/models/model_id.hpp"
#include "json_util.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <span>
#include <string_view>
#include <utility>

namespace svp::models {
namespace {

constexpr std::string_view kSchemaVersion = "svp-reference-model-set-1";

// SVP RC2 Section 5.10: every v1.0 reference embedding is float32 and
// L2-normalized, so the last postprocessing step of every contract is the L2
// normalization the output declares.
constexpr std::string_view kEmbeddingDtype = "float32";
constexpr std::string_view kEmbeddingNormalization = "l2";
constexpr std::string_view kL2NormalizeStep = "l2_normalize";

// Vision contracts that keep the crop's aspect ratio must declare where the
// resized crop sits and the one color that fills the rest of the input.
constexpr std::string_view kAspectPreservingResize = "aspect_preserving_fit";
constexpr std::size_t kRgbChannelCount = 3;
constexpr std::int64_t kMaxRgb8Value = 255;

constexpr std::array<std::string_view, 4> kTextInputBooleans = {
    "clean_text", "lowercase", "strip_accents", "split_cjk_characters"};

// SVP RC2 Section 5.10 defines each of these contract values. Each names a
// tokenizer, transform, layout, or algorithm the reference embedders carry
// out, so a contract naming any other value cannot be run and is rejected.
struct AllowedStringProperty {
  std::string_view property;
  std::span<const std::string_view> allowed;
};

constexpr std::array<std::string_view, 1> kTextTokenizers = {"bert_wordpiece"};
constexpr std::array<std::string_view, 1> kTextWordLengthUnits = {"unicode_character"};
constexpr std::array<std::string_view, 1> kTextTokenTypeIds = {"all_zero"};
constexpr std::array<std::string_view, 1> kTextOverflowRules = {
    "contiguous_segments_token_count_weighted"};
constexpr std::array<std::string_view, 1> kVisionColorSpaces = {"srgb8"};
constexpr std::array<std::string_view, 2> kVisionResizes = {"stretch",
                                                            kAspectPreservingResize};
constexpr std::array<std::string_view, 1> kVisionInterpolations = {"bilinear"};
constexpr std::array<std::string_view, 1> kVisionLayouts = {"nchw"};
constexpr std::array<std::string_view, 1> kVoiceSampleFormats = {"float32"};
constexpr std::array<std::string_view, 1> kVoiceFeatureFrontEnds = {
    "extractor_internal"};

constexpr std::array<AllowedStringProperty, 4> kTextInputAllowedStrings = {{
    {"tokenizer", kTextTokenizers},
    {"word_length_unit", kTextWordLengthUnits},
    {"token_type_ids", kTextTokenTypeIds},
    {"overflow", kTextOverflowRules},
}};
constexpr std::array<AllowedStringProperty, 4> kVisionInputAllowedStrings = {{
    {"color_space", kVisionColorSpaces},
    {"resize", kVisionResizes},
    {"interpolation", kVisionInterpolations},
    {"layout", kVisionLayouts},
}};
constexpr std::array<AllowedStringProperty, 2> kVoiceInputAllowedStrings = {{
    {"sample_format", kVoiceSampleFormats},
    {"feature_front_end", kVoiceFeatureFrontEnds},
}};

// The property lists of each embedding modality's contract. Every listed
// required property must be present, and no unlisted property is accepted.
struct EmbeddingModalityProperties {
  std::string_view modality;
  std::span<const std::string_view> input_required;
  std::span<const std::string_view> input_optional;
  std::span<const std::string_view> input_positive_integers;
  std::span<const AllowedStringProperty> input_allowed_strings;
  std::span<const std::string_view> postprocessing_required;
  std::span<const std::string_view> postprocessing_positive_numbers;
};

constexpr std::array<std::string_view, 19> kTextInputRequired = {
    "tokenizer", "vocabulary_file_role", "clean_text", "lowercase",
    "strip_accents", "split_cjk_characters", "max_input_chars_per_word",
    "word_length_unit", "continuing_subword_prefix", "unknown_token",
    "special_token_ids", "token_type_ids", "document_prefix", "query_prefix",
    "prefix_token_count", "special_token_count", "max_sequence_tokens",
    "trained_positions", "overflow"};
constexpr std::array<std::string_view, 5> kTextInputPositiveIntegers = {
    "max_input_chars_per_word", "prefix_token_count", "special_token_count",
    "max_sequence_tokens", "trained_positions"};
constexpr std::array<std::string_view, 4> kTextPostprocessingRequired = {
    "steps", "mean_pool_mask_floor", "layer_norm_eps", "l2_eps"};
constexpr std::array<std::string_view, 3> kTextPostprocessingPositiveNumbers = {
    "mean_pool_mask_floor", "layer_norm_eps", "l2_eps"};

constexpr std::array<std::string_view, 9> kVisionInputRequired = {
    "color_space", "input_width_px", "input_height_px", "resize",
    "interpolation", "rescale_divisor", "channel_mean", "channel_std", "layout"};
constexpr std::array<std::string_view, 2> kVisionInputOptional = {
    "placement", "fill_rgb"};
constexpr std::array<std::string_view, 3> kVisionInputPositiveIntegers = {
    "input_width_px", "input_height_px", "rescale_divisor"};

constexpr std::array<std::string_view, 6> kVoiceInputRequired = {
    "sample_rate_hz", "channels", "sample_format", "feature_front_end",
    "readiness_floor_samples", "minimum_content_samples"};
constexpr std::array<std::string_view, 4> kVoiceInputPositiveIntegers = {
    "sample_rate_hz", "channels", "readiness_floor_samples",
    "minimum_content_samples"};

constexpr std::array<std::string_view, 1> kStepsOnly = {"steps"};

constexpr std::array<EmbeddingModalityProperties, 3> kEmbeddingModalities = {{
    {"text", kTextInputRequired, {}, kTextInputPositiveIntegers,
     kTextInputAllowedStrings, kTextPostprocessingRequired,
     kTextPostprocessingPositiveNumbers},
    {"vision", kVisionInputRequired, kVisionInputOptional,
     kVisionInputPositiveIntegers, kVisionInputAllowedStrings, kStepsOnly, {}},
    {"voice", kVoiceInputRequired, {}, kVoiceInputPositiveIntegers,
     kVoiceInputAllowedStrings, kStepsOnly, {}},
}};

[[noreturn]] void schema_error(const std::string& message) {
  throw ModelError(ModelErrorCode::schema_error, message);
}

bool contains(std::span<const std::string_view> names, std::string_view name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

void check_property_lists(const nlohmann::json& value,
                          std::span<const std::string_view> required,
                          std::span<const std::string_view> optional,
                          const std::string& source) {
  detail::require_object(value, source);
  for (const auto& name : required) {
    if (!value.contains(name)) {
      schema_error(source + " is missing required property `" +
                   std::string(name) + "`");
    }
  }
  for (auto iterator = value.begin(); iterator != value.end(); ++iterator) {
    if (!contains(required, iterator.key()) && !contains(optional, iterator.key())) {
      schema_error(source + " has unknown property `" + iterator.key() + "`");
    }
  }
}

std::int64_t require_positive_integer(const nlohmann::json& value,
                                      std::string_view property,
                                      const std::string& source) {
  const auto& property_value = detail::require_property(value, property, source);
  if (!property_value.is_number_integer() ||
      property_value.get<std::int64_t>() <= 0) {
    schema_error(source + "." + std::string(property) +
                 " must be a positive integer");
  }
  return property_value.get<std::int64_t>();
}

// A contract ID is lowercase ASCII letters, digits and underscores ending in a
// version suffix `_v<digits>`, for example nomic_text_v1_5_search_v1.
bool is_versioned_contract_id(std::string_view id) {
  const auto version_marker = id.rfind("_v");
  if (version_marker == std::string_view::npos || version_marker == 0 ||
      version_marker + 2 == id.size()) {
    return false;
  }
  for (std::size_t index = 0; index < id.size(); ++index) {
    const char character = id[index];
    const bool allowed = (character >= 'a' && character <= 'z') ||
                         (character >= '0' && character <= '9') ||
                         character == '_';
    if (!allowed) return false;
    if (index > version_marker + 1 && (character < '0' || character > '9')) {
      return false;
    }
  }
  return true;
}

const EmbeddingModalityProperties& modality_properties(
    std::string_view modality,
    const std::string& source) {
  for (const auto& properties : kEmbeddingModalities) {
    if (properties.modality == modality) return properties;
  }
  schema_error(source + ".modality must be text, vision, or voice");
}

void require_file_role(const std::vector<ReferenceModelFile>& files,
                       const std::string& role,
                       const std::string& source) {
  const bool found = std::any_of(files.begin(), files.end(),
                                 [&role](const ReferenceModelFile& file) {
                                   return file.role == role;
                                 });
  if (!found) {
    schema_error(source + " names file role `" + role +
                 "`, which is not in required_files");
  }
}

EmbeddingOutputContract parse_embedding_output(const nlohmann::json& value,
                                               const std::string& source) {
  detail::require_object(value, source);
  detail::reject_unknown_properties(value, {"dimension", "dtype", "normalization"},
                                    source);
  const auto dimension = require_positive_integer(value, "dimension", source);
  if (dimension > std::numeric_limits<std::uint32_t>::max()) {
    schema_error(source + ".dimension is out of range");
  }
  EmbeddingOutputContract output;
  output.dimension = static_cast<std::uint32_t>(dimension);
  output.dtype = detail::require_string(value, "dtype", source);
  output.normalization = detail::require_string(value, "normalization", source);
  if (output.dtype != kEmbeddingDtype) {
    schema_error(source + ".dtype must be float32");
  }
  if (output.normalization != kEmbeddingNormalization) {
    schema_error(source + ".normalization must be l2");
  }
  return output;
}

void check_postprocessing_steps(const nlohmann::json& postprocessing,
                                const std::string& source) {
  const auto& steps = postprocessing.at("steps");
  if (!steps.is_array() || steps.empty()) {
    schema_error(source + ".steps must be a non-empty array");
  }
  for (const auto& step : steps) {
    if (!step.is_string() || step.get<std::string>().empty()) {
      schema_error(source + ".steps entries must be non-empty strings");
    }
  }
  if (steps.back().get<std::string>() != kL2NormalizeStep) {
    schema_error(source + ".steps must end with l2_normalize");
  }
}

void require_allowed_string(const nlohmann::json& value,
                            const AllowedStringProperty& rule,
                            const std::string& source) {
  if (contains(rule.allowed, detail::require_string(value, rule.property, source))) {
    return;
  }
  std::string allowed;
  for (const auto& name : rule.allowed) {
    allowed += (allowed.empty() ? "" : ", ") + std::string(name);
  }
  schema_error(source + "." + std::string(rule.property) + " must be one of: " +
               allowed);
}

void require_positive_finite_number(const nlohmann::json& value,
                                    std::string_view property,
                                    const std::string& source) {
  const auto& number = detail::require_property(value, property, source);
  if (!number.is_number() || !std::isfinite(number.get<double>()) ||
      number.get<double>() <= 0.0) {
    schema_error(source + "." + std::string(property) +
                 " must be a finite number greater than zero");
  }
}

void check_text_input(const nlohmann::json& input,
                      const std::vector<ReferenceModelFile>& files,
                      const std::string& source) {
  require_file_role(files,
                    detail::require_non_empty_string(input, "vocabulary_file_role",
                                                     source),
                    source + ".vocabulary_file_role");
  for (const auto& name : kTextInputBooleans) {
    if (!input.at(name).is_boolean()) {
      schema_error(source + "." + std::string(name) + " must be a boolean");
    }
  }
  if (detail::require_non_empty_string(input, "document_prefix", source) ==
      detail::require_non_empty_string(input, "query_prefix", source)) {
    schema_error(source + " must use different document and query prefixes");
  }
  const auto reserved = require_positive_integer(input, "prefix_token_count", source) +
                        require_positive_integer(input, "special_token_count", source);
  if (reserved >= require_positive_integer(input, "max_sequence_tokens", source)) {
    schema_error(source +
                 " reserves every max_sequence_tokens slot for the prefix and "
                 "special tokens, leaving no content tokens per segment");
  }
}

// channel_mean and channel_std hold one finite value per RGB channel. A
// standard deviation divides the channel, so it must also be positive.
void check_channel_values(const nlohmann::json& input,
                          std::string_view property,
                          bool require_positive,
                          const std::string& source) {
  const auto& values = detail::require_property(input, property, source);
  const std::string name = source + "." + std::string(property);
  if (!values.is_array() || values.size() != kRgbChannelCount) {
    schema_error(name + " must hold three channel values");
  }
  for (const auto& channel : values) {
    if (!channel.is_number() || !std::isfinite(channel.get<double>())) {
      schema_error(name + " values must be finite numbers");
    }
    if (require_positive && channel.get<double>() <= 0.0) {
      schema_error(name + " values must be greater than zero");
    }
  }
}

void check_vision_input(const nlohmann::json& input, const std::string& source) {
  check_channel_values(input, "channel_mean", false, source);
  check_channel_values(input, "channel_std", true, source);
  const bool aspect_preserving =
      detail::require_string(input, "resize", source) == kAspectPreservingResize;
  const bool has_fill = input.contains("fill_rgb");
  if (aspect_preserving != input.contains("placement") || aspect_preserving != has_fill) {
    schema_error(source +
                 " must declare placement and fill_rgb exactly when resize is "
                 "aspect_preserving_fit");
  }
  if (!has_fill) return;
  const auto& fill = input.at("fill_rgb");
  if (!fill.is_array() || fill.size() != kRgbChannelCount) {
    schema_error(source + ".fill_rgb must hold three channel values");
  }
  for (const auto& channel : fill) {
    if (!channel.is_number_integer() || channel.get<std::int64_t>() < 0 ||
        channel.get<std::int64_t>() > kMaxRgb8Value) {
      schema_error(source + ".fill_rgb values must be 8-bit integers");
    }
  }
}

// The extractor reports readiness before it produces content vectors, so the
// content minimum can never sit below the readiness floor (Section 5.10).
void check_voice_input(const nlohmann::json& input, const std::string& source) {
  if (require_positive_integer(input, "readiness_floor_samples", source) >
      require_positive_integer(input, "minimum_content_samples", source)) {
    schema_error(source +
                 ".readiness_floor_samples must not exceed minimum_content_samples");
  }
}

EmbeddingContract parse_embedding_contract(
    const nlohmann::json& value,
    const std::vector<ReferenceModelFile>& files,
    const std::string& source) {
  detail::require_object(value, source);
  detail::reject_unknown_properties(
      value, {"preprocessing_id", "modality", "model_file_role", "input",
              "postprocessing", "output", "basis"},
      source);

  EmbeddingContract contract;
  contract.preprocessing_id =
      detail::require_non_empty_string(value, "preprocessing_id", source);
  if (!is_versioned_contract_id(contract.preprocessing_id)) {
    schema_error(source +
                 ".preprocessing_id must be lowercase snake case ending in _v<N>");
  }
  contract.modality = detail::require_string(value, "modality", source);
  const auto& properties = modality_properties(contract.modality, source);
  contract.model_file_role =
      detail::require_non_empty_string(value, "model_file_role", source);
  require_file_role(files, contract.model_file_role, source + ".model_file_role");

  const std::string input_source = source + ".input";
  contract.input = detail::require_property(value, "input", source);
  check_property_lists(contract.input, properties.input_required,
                       properties.input_optional, input_source);
  for (const auto& name : properties.input_positive_integers) {
    (void)require_positive_integer(contract.input, name, input_source);
  }
  for (const auto& rule : properties.input_allowed_strings) {
    require_allowed_string(contract.input, rule, input_source);
  }
  if (contract.modality == "text") {
    check_text_input(contract.input, files, input_source);
  } else if (contract.modality == "vision") {
    check_vision_input(contract.input, input_source);
  } else {
    check_voice_input(contract.input, input_source);
  }

  const std::string postprocessing_source = source + ".postprocessing";
  contract.postprocessing = detail::require_property(value, "postprocessing", source);
  check_property_lists(contract.postprocessing, properties.postprocessing_required,
                       {}, postprocessing_source);
  check_postprocessing_steps(contract.postprocessing, postprocessing_source);
  for (const auto& name : properties.postprocessing_positive_numbers) {
    require_positive_finite_number(contract.postprocessing, name,
                                   postprocessing_source);
  }

  contract.output = parse_embedding_output(
      detail::require_property(value, "output", source), source + ".output");
  contract.basis = detail::require_non_empty_string(value, "basis", source);
  return contract;
}

std::vector<EmbeddingContract> parse_embedding_contracts(
    const nlohmann::json& value,
    const std::vector<ReferenceModelFile>& files,
    const std::string& source_name,
    std::set<std::string>& seen_preprocessing_ids) {
  if (!value.contains("embedding_contracts")) return {};
  const auto& items = value.at("embedding_contracts");
  if (!items.is_array() || items.empty()) {
    schema_error(source_name + ".embedding_contracts must be a non-empty array");
  }
  std::vector<EmbeddingContract> result;
  for (std::size_t index = 0; index < items.size(); ++index) {
    const std::string item_source =
        source_name + ".embedding_contracts[" + std::to_string(index) + "]";
    auto contract = parse_embedding_contract(items[index], files, item_source);
    if (!seen_preprocessing_ids.insert(contract.preprocessing_id).second) {
      schema_error(item_source + ".preprocessing_id `" + contract.preprocessing_id +
                   "` is declared more than once in the reference model set");
    }
    result.push_back(std::move(contract));
  }
  return result;
}

std::optional<std::string> read_optional_string(const nlohmann::json& value,
                                                std::string_view property,
                                                std::string_view source_name) {
  if (!detail::has_optional_property(value, property)) {
    return std::nullopt;
  }
  return detail::optional_string(value, property, source_name);
}

std::vector<std::string> parse_required_for(const nlohmann::json& value,
                                            std::string_view source_name) {
  const auto& required_for = detail::require_property(value, "required_for", source_name);
  if (!required_for.is_array()) {
    throw ModelError(ModelErrorCode::schema_error,
                     std::string(source_name) + ".required_for must be an array");
  }

  std::vector<std::string> result;
  for (std::size_t index = 0; index < required_for.size(); ++index) {
    if (!required_for[index].is_string()) {
      throw ModelError(ModelErrorCode::schema_error,
                       std::string(source_name) +
                           ".required_for entries must be strings");
    }
    result.push_back(required_for[index].get<std::string>());
  }
  return result;
}

std::vector<ReferenceModelFile> parse_required_files(
    const nlohmann::json& value,
    std::string_view source_name) {
  if (!value.contains("required_files")) return {};
  const auto& items = value.at("required_files");
  if (!items.is_array()) {
    throw ModelError(ModelErrorCode::schema_error,
                     std::string(source_name) +
                         ".required_files must be an array");
  }
  std::vector<ReferenceModelFile> result;
  for (std::size_t index = 0; index < items.size(); ++index) {
    const auto& item = items[index];
    const std::string item_source = std::string(source_name) +
        ".required_files[" + std::to_string(index) + "]";
    detail::require_object(item, item_source);
    detail::reject_unknown_properties(
        item, {"path", "role", "blake3"}, item_source);
    result.push_back({
        detail::require_string(item, "path", item_source),
        detail::require_string(item, "role", item_source),
        detail::require_string(item, "blake3", item_source)});
  }
  return result;
}

}  // namespace

ReferenceModelSet parse_reference_model_set(const nlohmann::json& value,
                                            std::string_view source_name) {
  detail::require_object(value, source_name);
  detail::reject_unknown_properties(
      value, {"schema_version", "svp_version", "model_id_policy", "models"},
      source_name);

  ReferenceModelSet model_set;
  model_set.schema_version = detail::require_string(value, "schema_version", source_name);
  if (model_set.schema_version != kSchemaVersion) {
    throw ModelError(ModelErrorCode::schema_error,
                     std::string(source_name) +
                         ".schema_version must be svp-reference-model-set-1");
  }

  model_set.svp_version = read_optional_string(value, "svp_version", source_name);
  model_set.model_id_policy =
      read_optional_string(value, "model_id_policy", source_name);

  const auto& models = detail::require_property(value, "models", source_name);
  if (!models.is_array() || models.empty()) {
    throw ModelError(ModelErrorCode::schema_error,
                     std::string(source_name) + ".models must be a non-empty array");
  }

  std::set<std::string> seen_preprocessing_ids;
  for (std::size_t index = 0; index < models.size(); ++index) {
    const auto& model = models[index];
    const std::string item_source =
        std::string(source_name) + ".models[" + std::to_string(index) + "]";
    detail::require_object(model, item_source);
    detail::reject_unknown_properties(
        model, {"model_id", "display_name", "source_slug", "source_revision",
                "license", "model_bundle_id", "bundle_blake3",
                "required_files", "embedding_contracts", "required_for"},
        item_source);

    ReferenceModel reference;
    reference.model_id = detail::require_string(model, "model_id", item_source);
    if (!is_canonical_model_id(reference.model_id)) {
      throw ModelError(ModelErrorCode::schema_error,
                       item_source + ".model_id must be a canonical SVP model_... "
                                     "identifier");
    }
    reference.display_name = read_optional_string(model, "display_name", item_source);
    reference.source_slug = read_optional_string(model, "source_slug", item_source);
    reference.source_revision =
        read_optional_string(model, "source_revision", item_source);
    reference.license = read_optional_string(model, "license", item_source);
    reference.model_bundle_id =
        read_optional_string(model, "model_bundle_id", item_source);
    reference.bundle_blake3 =
        read_optional_string(model, "bundle_blake3", item_source);
    reference.required_files = parse_required_files(model, item_source);
    reference.embedding_contracts = parse_embedding_contracts(
        model, reference.required_files, item_source, seen_preprocessing_ids);
    reference.required_for = parse_required_for(model, item_source);
    model_set.models.push_back(std::move(reference));
  }

  return model_set;
}

ReferenceModelSet load_reference_model_set(const std::filesystem::path& path) {
  return parse_reference_model_set(detail::load_json_file(path), path.string());
}

}  // namespace svp::models
