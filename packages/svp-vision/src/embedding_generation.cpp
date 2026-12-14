#include "svp/vision/embedding_generation.hpp"

#include "embedding_generation/shot_keyframe_embedding.hpp"

#include "svp/vision/dispatched_work.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include "svp/core/memory_diagnostics.hpp"
#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/runtime.hpp"
#include "svp/models/verification.hpp"
#include "svp/vision/text_tokenizer.hpp"

#include <fstream>
#include <map>

namespace svp::vision {
namespace {

std::optional<std::filesystem::path> find_model_bundle_dir(
    const std::filesystem::path& cache_root,
    const std::string& model_id) {
  if (cache_root.empty() || !std::filesystem::exists(cache_root)) {
    return std::nullopt;
  }

  const std::filesystem::path model_dir = cache_root / model_id;
  if (std::filesystem::exists(model_dir / "model.svpmodel.json")) {
    return model_dir;
  }

  for (const auto& entry : std::filesystem::directory_iterator(cache_root)) {
    if (!entry.is_directory()) continue;
    const auto candidate = entry.path() / "model.svpmodel.json";
    if (std::filesystem::exists(candidate)) {
      try {
        auto manifest = svp::models::load_model_bundle_manifest(candidate);
        if (manifest.model_id == model_id) {
          return entry.path();
        }
      } catch (...) {
      }
    }
  }

  return std::nullopt;
}

nlohmann::json make_embedding_processor_provenance(
    nlohmann::json model_refs,
    const std::string& execution_provider,
    const std::string& status,
    const std::string& note) {
  return {
      {"id", "proc_embedding_0001"},
      {"name", "svp embedding generation"},
      {"version", "svp-embedding-v1"},
      {"input_refs", nlohmann::json::array()},
      {"output_refs", {
          "embeddings/embedding_sets.json",
          "embeddings/embeddings.index.jsonl",
          "embeddings/embeddings.blocks.svpez"
      }},
      {"model_refs", std::move(model_refs)},
      {"task_ids", {"task.embeddings.generation"}},
      {"cache_keys", nlohmann::json::array()},
      {"status", status},
      {"runtime", "onnxruntime"},
      {"execution_provider", execution_provider},
      {"note", note}
  };
}

// Set identities and the manifest role of the file that computes each
// embedding (the nomic bundles name it "model").
constexpr const char* kTextEmbeddingSetId = "embedset_text_nomic_v15";
constexpr const char* kVisionEmbeddingSetId = "embedset_vision_nomic_v15";
constexpr const char* kTextEmbeddingModality = "text";
constexpr const char* kVisionEmbeddingModality = "vision";
constexpr const char* kEmbeddingModelFileRole = "model";
constexpr const char* kShotKeyframeInputKind = "shot_keyframe";

std::string model_file_digest(const svp::models::ModelBundleManifest& manifest) {
  for (const auto& file : manifest.files) {
    if (file.role == kEmbeddingModelFileRole) {
      return file.blake3.hex_value();
    }
  }
  return {};
}

constexpr const char* kTextRegionsPath = "text/text_regions.jsonl";

struct RegionInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

struct TextObservationInput {
  std::string id;
  std::string text;
  std::string input_ref;
  // The interval of the observation's text region (RC2 §16.2.2); nullopt
  // when text/text_regions.jsonl has no region with that ID and integer times.
  std::optional<RegionInterval> region;
};

std::map<std::string, RegionInterval> load_text_region_intervals(
    const std::filesystem::path& staging_dir) {
  std::map<std::string, RegionInterval> intervals;
  std::ifstream input(staging_dir / kTextRegionsPath);
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    try {
      const nlohmann::json record = nlohmann::json::parse(line);
      const auto start = record.find("start_us");
      const auto end = record.find("end_us");
      if (start == record.end() || end == record.end() || !start->is_number_integer() ||
          !end->is_number_integer()) {
        continue;
      }
      intervals[record.value("text_region_id", "")] = {start->get<std::int64_t>(),
                                                       end->get<std::int64_t>()};
    } catch (...) {
    }
  }
  return intervals;
}

// The first observation whose region has no interval, and how many others
// share the problem; nullopt when every observation has one.
std::optional<MissingTextRegion> find_missing_text_region(
    const std::vector<TextObservationInput>& inputs) {
  std::optional<MissingTextRegion> missing;
  for (const TextObservationInput& input : inputs) {
    if (input.region.has_value()) continue;
    if (missing.has_value()) {
      ++missing->other_observation_count;
    } else {
      missing = MissingTextRegion{.observation_id = input.id, .region_id = input.input_ref};
    }
  }
  return missing;
}

std::string missing_text_region_message(const MissingTextRegion& missing) {
  std::string message = "text observation " + missing.observation_id + " names text region '" +
                        missing.region_id + "', which has no interval in " + kTextRegionsPath;
  if (missing.other_observation_count > 0) {
    message += " (" + std::to_string(missing.other_observation_count) +
               " more observations have the same problem)";
  }
  return message;
}

std::vector<TextObservationInput> load_text_observations_from_staging(
    const std::filesystem::path& staging_dir) {
  std::vector<TextObservationInput> inputs;
  const std::map<std::string, RegionInterval> region_intervals =
      load_text_region_intervals(staging_dir);
  const std::filesystem::path text_obs_path =
      staging_dir / "text" / "text_observations.jsonl";
  if (!std::filesystem::exists(text_obs_path)) {
    return inputs;
  }

  std::ifstream input(text_obs_path);
  if (!input) {
    return inputs;
  }

  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    try {
      nlohmann::json record = nlohmann::json::parse(line);
      TextObservationInput obs;
      obs.id = record.value("text_observation_id", "");
      obs.text = record.value("normalized_text", "");
      if (obs.text.empty()) {
        obs.text = record.value("raw_text", "");
      }
      obs.input_ref = record.value("text_region_id", "");
      if (obs.text.empty() || obs.id.empty()) {
        continue;
      }
      if (const auto region = region_intervals.find(obs.input_ref);
          region != region_intervals.end()) {
        obs.region = region->second;
      }
      inputs.push_back(std::move(obs));
    } catch (...) {
    }
  }
  return inputs;
}

}  // namespace

namespace {

// The text observations' vectors, or why there are none.
struct TextLaneResult {
  bool model_available = false;
  std::string model_id;
  std::string model_bundle_id;
  std::optional<ProducedEmbeddingSet> set;
  std::vector<ProducedEmbedding> embeddings;
  // The text model could not be found, verified or loaded.
  std::string blocker;
  // An observation failed inference: the whole stage fails.
  std::string error;
};

TextLaneResult embed_text_observations(const EmbeddingGenerationOptions& options,
                                       const std::filesystem::path& cache_root,
                                       const std::vector<TextObservationInput>& text_inputs,
                                       std::size_t total_inputs) {
  TextLaneResult lane;
  lane.model_id = options.text_model_id;
  auto bundle_dir = find_model_bundle_dir(cache_root, options.text_model_id);
  if (!bundle_dir.has_value()) {
    lane.blocker = "Embedding model bundle not found in cache: " + options.text_model_id;
    return lane;
  }
  lane.model_available = true;

  std::optional<svp::models::ModelBundleManifest> manifest_opt;
  try {
    manifest_opt = svp::models::load_model_bundle_manifest(
        *bundle_dir / "model.svpmodel.json");
  } catch (const std::exception& e) {
    lane.blocker = std::string("Failed to load model manifest: ") + e.what();
    return lane;
  }
  const auto& manifest = *manifest_opt;
  lane.model_id = manifest.model_id;
  lane.model_bundle_id = manifest.model_bundle_id;

  auto verify_report = svp::models::verify_manifest_files(manifest, *bundle_dir);
  if (!verify_report.ok()) {
    std::string verify_errors;
    for (const auto& issue : verify_report.issues) {
      if (issue.severity == svp::models::VerificationSeverity::error) {
        verify_errors += issue.message + "; ";
      }
    }
    lane.blocker = "Manifest file BLAKE3 hash verification failed: " + verify_errors;
    return lane;
  }
  const std::string model_file_blake3 = model_file_digest(manifest);
  if (model_file_blake3.empty()) {
    lane.blocker = "Text model bundle manifest names no file with the model role";
    return lane;
  }

  WordPieceTokenizer tokenizer;
  std::filesystem::path vocab_path;
  for (const auto& file : manifest.files) {
    if (file.role == "tokenizer_vocab") {
      vocab_path = *bundle_dir / file.path;
      break;
    }
  }
  if (vocab_path.empty()) {
    lane.blocker = "Tokenizer vocabulary file not found in model bundle manifest";
    return lane;
  }
  if (!tokenizer.load(vocab_path)) {
    lane.blocker = "Failed to load tokenizer vocabulary: " + vocab_path.string();
    return lane;
  }

  svp::models::OnnxSession session;
  try {
    svp::models::OnnxSessionOptions session_opts;
    session_opts.execution_provider = options.execution_provider;
    session_opts.threads = options.threads;
    session = svp::models::OnnxSession::load(manifest, *bundle_dir, session_opts);
  } catch (const std::exception& e) {
    lane.blocker = std::string("Failed to load ONNX session: ") + e.what();
    return lane;
  }

  if (options.on_progress) {
    options.on_progress(0, total_inputs);
  }

  // Text observations embedded elsewhere (dispatched_work.hpp), one outcome
  // per observation in file order.
  std::optional<std::vector<TextEmbeddingOutcome>> dispatched;
  if (options.text_dispatcher && !text_inputs.empty()) {
    std::vector<TextEmbeddingItem> items;
    items.reserve(text_inputs.size());
    for (const auto& text_input : text_inputs) {
      items.push_back({text_input.id, text_input.text});
    }
    dispatched = options.text_dispatcher(
        items,
        DispatchedModel{.model_id = manifest.model_id,
                        .execution_provider = options.execution_provider,
                        .threads = options.threads},
        options.embedding_dim,
        [&options, total_inputs](std::size_t done, std::size_t) {
          if (options.on_progress) {
            options.on_progress(done, total_inputs);
          }
        });
    if (dispatched && dispatched->size() != items.size()) {
      throw DispatchedWorkError("text embeddings: " + std::to_string(dispatched->size()) +
                                " outcomes for " + std::to_string(items.size()) +
                                " observations");
    }
  }

  for (std::size_t input_index = 0; input_index < text_inputs.size(); ++input_index) {
    const auto& text_input = text_inputs[input_index];
    if (input_index == 0 || ((input_index + 1) % 25) == 0 ||
        input_index + 1 == text_inputs.size()) {
      svp::core::check_memory_limit("text_embedding.item.begin", {
          {"index", std::to_string(input_index)},
          {"total", std::to_string(text_inputs.size())},
          {"text_id", text_input.id},
          {"text_size", std::to_string(text_input.text.size())}
      });
    }
    TextEmbeddingOutcome outcome;
    if (dispatched && (*dispatched)[input_index].error.empty()) {
      outcome = std::move((*dispatched)[input_index]);
      if (outcome.vector.size() != options.embedding_dim) {
        throw DispatchedWorkError("text embeddings: vector for " + text_input.id + " has " +
                                  std::to_string(outcome.vector.size()) + " values, not " +
                                  std::to_string(options.embedding_dim));
      }
    } else {
      // No dispatcher, or the dispatched item failed: embed it here, so a
      // failure is this Mac's (dispatched_work.hpp).
      outcome = embed_text_item(session, tokenizer, {text_input.id, text_input.text},
                                options.embedding_dim);
    }
    if (!outcome.error.empty()) {
      lane.error = outcome.error;
      lane.embeddings.clear();
      return lane;
    }

    lane.embeddings.push_back({.source_id = text_input.id,
                               .set_id = kTextEmbeddingSetId,
                               .input_kind = std::string(kTextObservationInputKind),
                               .input_ref = text_input.input_ref,
                               .source_order = input_index,
                               .start_us = text_input.region->start_us,
                               .end_us = text_input.region->end_us,
                               .vector = std::move(outcome.vector)});

    // Dispatched progress was reported as the outcomes arrived.
    if (options.on_progress && !dispatched) {
      options.on_progress(lane.embeddings.size(), total_inputs);
    }
    if (input_index == 0 || ((input_index + 1) % 25) == 0 ||
        input_index + 1 == text_inputs.size()) {
      svp::core::check_memory_limit("text_embedding.item.complete", {
          {"index", std::to_string(input_index)},
          {"total", std::to_string(text_inputs.size())},
          {"entries", std::to_string(lane.embeddings.size())}
      });
    }
  }

  if (!lane.embeddings.empty()) {
    lane.set = ProducedEmbeddingSet{.id = kTextEmbeddingSetId,
                                    .modality = kTextEmbeddingModality,
                                    .model_id = manifest.model_id,
                                    .model_bundle_id = manifest.model_bundle_id,
                                    .model_blake3 = manifest.bundle_blake3.hex_value(),
                                    .model_file_blake3 = model_file_blake3,
                                    .preprocessing_id = std::string(kTextEmbeddingPreprocessingId),
                                    .source_slug = "nomic-ai/nomic-embed-text-v1.5",
                                    .dimension = options.embedding_dim};
  }
  return lane;
}

nlohmann::json model_refs_of(const std::vector<ProducedEmbeddingSet>& sets,
                             const std::string& fallback_model_id) {
  nlohmann::json refs = nlohmann::json::array();
  for (const ProducedEmbeddingSet& set : sets) {
    refs.push_back(set.model_id);
  }
  if (refs.empty() && !fallback_model_id.empty()) {
    refs.push_back(fallback_model_id);
  }
  return refs;
}

}  // namespace

EmbeddingGenerationResult generate_embeddings(
    const EmbeddingGenerationOptions& options,
    const std::filesystem::path& staging_dir) {
  EmbeddingGenerationResult result;
  result.onnx_runtime_available = svp::models::OnnxSession::is_available();
  result.model_id = options.text_model_id;
  result.execution_provider = options.execution_provider;

  if (!result.onnx_runtime_available) {
    result.blocker = "ONNX Runtime is not available in this build";
    result.processor_provenance = make_embedding_processor_provenance(
        nlohmann::json::array(), options.execution_provider, "not_run", result.blocker);
    return result;
  }

  const auto cache_root = options.model_cache_root.empty()
      ? svp::models::model_cache_root()
      : options.model_cache_root;

  auto text_inputs = load_text_observations_from_staging(staging_dir);
  svp::core::check_memory_limit("text_embedding.inputs_loaded", {
      {"text_input_count", std::to_string(text_inputs.size())}
  });
  // A row's interval is its region's (RC2 §16.2.2): an observation without
  // one is an error of the text records, never a time to invent.
  result.missing_text_region = find_missing_text_region(text_inputs);
  if (result.missing_text_region.has_value()) {
    result.blocker = missing_text_region_message(*result.missing_text_region);
    result.processor_provenance = make_embedding_processor_provenance(
        model_refs_of({}, options.text_model_id), options.execution_provider, "error",
        result.blocker);
    return result;
  }
  // Shot keyframes are embedded after the text observations (RC2 §16.2).
  const std::vector<detail::ShotKeyframe> shot_keyframes =
      detail::load_shot_keyframes(staging_dir);
  const std::size_t total_inputs = text_inputs.size() + shot_keyframes.size();

  TextLaneResult text = embed_text_observations(options, cache_root, text_inputs, total_inputs);
  result.embedding_model_available = text.model_available;
  result.model_id = text.model_id;
  result.model_bundle_id = text.model_bundle_id;
  if (!text.error.empty()) {
    result.blocker = text.error;
    result.processor_provenance = make_embedding_processor_provenance(
        model_refs_of({}, text.model_id), options.execution_provider, "error", result.blocker);
    return result;
  }
  const std::size_t text_entry_count = text.embeddings.size();
  if (text.set.has_value()) {
    result.sets.push_back(*text.set);
  }
  result.embeddings = std::move(text.embeddings);

  detail::ShotKeyframeEmbeddings shot_embeddings;
  shot_embeddings.keyframes_requested = shot_keyframes.size();
  if (const auto vision_bundle_dir =
          find_model_bundle_dir(cache_root, options.vision_model_id)) {
    detail::ShotKeyframeEmbeddingRequest request;
    request.media_plan = options.media_plan;
    request.ffmpeg_path = options.ffmpeg_path;
    request.model_bundle_dir = *vision_bundle_dir;
    request.execution_provider = options.execution_provider;
    request.threads = options.vision_threads;
    request.embedding_dim = options.embedding_dim;
    request.dispatcher = options.keyframe_dispatcher;
    request.on_keyframe = [&](std::size_t done, std::size_t) {
      if (options.on_progress) {
        options.on_progress(text_entry_count + done, total_inputs);
      }
    };
    shot_embeddings = detail::embed_shot_keyframes(shot_keyframes, request);
  } else {
    shot_embeddings.blocker =
        "vision model bundle not found in cache: " + options.vision_model_id;
  }

  std::map<std::string, std::size_t> shot_order;
  for (std::size_t index = 0; index < shot_keyframes.size(); ++index) {
    shot_order.emplace(shot_keyframes[index].shot_id, index);
  }
  for (auto& shot_vector : shot_embeddings.vectors) {
    const std::size_t order = shot_order.at(shot_vector.shot_id);
    const detail::ShotKeyframe& keyframe = shot_keyframes[order];
    result.embeddings.push_back({.source_id = shot_vector.shot_id,
                                 .set_id = kVisionEmbeddingSetId,
                                 .input_kind = kShotKeyframeInputKind,
                                 .input_ref = shot_vector.shot_id,
                                 .source_order = order,
                                 .sample_time_us = keyframe.pts_us,
                                 .source_frame_ref = keyframe.frame_id,
                                 .vector = std::move(shot_vector.vector)});
  }
  const std::size_t keyframe_entry_count = shot_embeddings.vectors.size();
  if (keyframe_entry_count > 0) {
    result.sets.push_back({.id = kVisionEmbeddingSetId,
                           .modality = kVisionEmbeddingModality,
                           .model_id = shot_embeddings.model_id,
                           .model_bundle_id = shot_embeddings.model_bundle_id,
                           .model_blake3 = shot_embeddings.model_blake3,
                           .model_file_blake3 = shot_embeddings.model_file_blake3,
                           .preprocessing_id = std::string(detail::kShotKeyframePreprocessingId),
                           .source_slug = "nomic-ai/nomic-embed-vision-v1.5",
                           .dimension = options.embedding_dim});
  }

  if (result.embeddings.empty()) {
    result.blocker = "No valid embeddings were generated from text observations "
        "or shot keyframes (";
    if (!text.blocker.empty()) {
      result.blocker += text.blocker + "; ";
    }
    result.blocker += shot_embeddings.blocker + ")";
    result.processor_provenance = make_embedding_processor_provenance(
        model_refs_of({}, text.model_id), options.execution_provider, "not_run",
        result.blocker);
    return result;
  }
  result.embedding_generation_run = true;

  std::string note =
      "Text embeddings generated from " + std::to_string(text_entry_count) +
      " source-derived text observations using ONNX Runtime; "
      "mean pooling with attention mask and L2 normalization applied. "
      "Shot keyframe image embeddings: " + std::to_string(keyframe_entry_count) +
      " of " + std::to_string(shot_embeddings.keyframes_requested) +
      " shots (first frame of each shot, CLIP-normalized 224x224 input, "
      "L2-normalized)";
  if (!text.blocker.empty()) {
    note += "; text observations not embedded: " + text.blocker;
  }
  if (!shot_embeddings.blocker.empty()) {
    note += "; not embedded: " + shot_embeddings.blocker;
  }
  result.processor_provenance = make_embedding_processor_provenance(
      model_refs_of(result.sets, {}), options.execution_provider, "completed", note);
  return result;
}

nlohmann::json embedding_generation_result_to_json(
    const EmbeddingGenerationResult& result) {
  nlohmann::json sets = nlohmann::json::array();
  for (const ProducedEmbeddingSet& set : result.sets) {
    sets.push_back({{"id", set.id}, {"model_id", set.model_id}, {"dimension", set.dimension}});
  }
  return {
      {"onnx_runtime_available", result.onnx_runtime_available},
      {"embedding_model_available", result.embedding_model_available},
      {"embedding_generation_run", result.embedding_generation_run},
      {"model_id", result.model_id},
      {"model_bundle_id", result.model_bundle_id},
      {"execution_provider", result.execution_provider},
      {"blocker", result.blocker},
      {"sets", sets},
      {"embedding_count", result.embeddings.size()},
      {"processor_provenance", result.processor_provenance}
  };
}

}  // namespace svp::vision
