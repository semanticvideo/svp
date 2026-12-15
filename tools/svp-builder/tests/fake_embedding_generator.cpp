#include "fake_embedding_generator.hpp"

#include "svp/exec/blake3_digest.hpp"
#include "svp/models/manifest.hpp"
#include "svp/vision/shot_keyframe_contract.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace svp::builder::test {
namespace {

namespace fs = std::filesystem;
using svp::vision::EmbeddingGenerationResult;
using svp::vision::ProducedEmbedding;
using svp::vision::ProducedEmbeddingSet;

// The real producer's set IDs (svp-vision embedding_generation.cpp).
constexpr const char* kTextSetId = "embedset_text_nomic_v15";
constexpr const char* kVisionSetId = "embedset_vision_nomic_v15";
constexpr const char* kBundleManifestFileName = "model.svpmodel.json";
constexpr const char* kModelFileRole = "model";

std::vector<nlohmann::json> read_jsonl(const fs::path& path) {
  std::vector<nlohmann::json> records;
  std::ifstream input(path);
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty()) records.push_back(nlohmann::json::parse(line));
  }
  return records;
}

// A standard basis vector has L2 norm exactly 1, the unit length RC2 §5.10
// requires of every stored vector, with no rounding to tolerate.
std::vector<float> basis_vector(const std::string& source_id, std::uint32_t dimension) {
  const svp::exec::Blake3Digest digest = svp::exec::blake3_digest(source_id);
  std::uint64_t selector = 0;
  std::memcpy(&selector, digest.data(), sizeof(selector));
  std::vector<float> vector(dimension, 0.0F);
  vector[selector % dimension] = 1.0F;
  return vector;
}

// The cached bundle manifest of `model_id`, found as the real producer finds
// it; nullopt when the cache has none.
std::optional<svp::models::ModelBundleManifest> cached_bundle(const fs::path& cache_root,
                                                              const std::string& model_id) {
  std::error_code error;
  for (const auto& entry : fs::directory_iterator(cache_root, error)) {
    const fs::path path = entry.path() / kBundleManifestFileName;
    if (!entry.is_directory() || !fs::is_regular_file(path)) continue;
    svp::models::ModelBundleManifest manifest = svp::models::load_model_bundle_manifest(path);
    if (manifest.model_id == model_id) return manifest;
  }
  return std::nullopt;
}

ProducedEmbeddingSet bundle_set(const char* id, const char* modality,
                                const svp::models::ModelBundleManifest& manifest,
                                std::string_view preprocessing_id, std::uint32_t dimension) {
  std::string model_file_blake3;
  for (const svp::models::ModelBundleFile& file : manifest.files) {
    if (file.role == kModelFileRole) model_file_blake3 = file.blake3.hex_value();
  }
  return {.id = id,
          .modality = modality,
          .model_id = manifest.model_id,
          .model_bundle_id = manifest.model_bundle_id,
          .model_blake3 = manifest.bundle_blake3.hex_value(),
          .model_file_blake3 = model_file_blake3,
          .preprocessing_id = std::string(preprocessing_id),
          .source_slug = manifest.source_slug.value_or(""),
          .dimension = dimension};
}

nlohmann::json fake_processor(const std::vector<ProducedEmbeddingSet>& sets) {
  nlohmann::json model_refs = nlohmann::json::array();
  for (const ProducedEmbeddingSet& set : sets) model_refs.push_back(set.model_id);
  return {{"id", "processor_embedding_test_fake_0001"},
          {"name", "svp builder test fake embedding generator"},
          {"version", "svp-builder-test-fake-embeddings-v1"},
          {"input_refs", {"text/text_observations.jsonl", "timeline/shots.jsonl"}},
          {"output_refs",
           {"embeddings/embedding_sets.json", "embeddings/embeddings.index.jsonl",
            "embeddings/embeddings.blocks.svpez"}},
          {"model_refs", model_refs},
          {"task_ids", {"task.embeddings.generation"}},
          {"cache_keys", nlohmann::json::array()},
          {"status", "completed"},
          {"note", "Deterministic basis vectors from the builder's test fake generator."}};
}

}  // namespace

EmbeddingGenerationResult generate_fake_embeddings(
    const svp::vision::EmbeddingGenerationOptions& options, const fs::path& staging_dir) {
  EmbeddingGenerationResult result;
  const std::uint32_t dimension = options.embedding_dim;
  const std::optional<svp::models::ModelBundleManifest> text_bundle =
      cached_bundle(options.model_cache_root, options.text_model_id);
  const std::optional<svp::models::ModelBundleManifest> vision_bundle =
      cached_bundle(options.model_cache_root, options.vision_model_id);

  std::map<std::string, std::pair<std::int64_t, std::int64_t>> regions;
  for (const nlohmann::json& region : read_jsonl(staging_dir / "text" / "text_regions.jsonl")) {
    if (region.contains("start_us") && region.contains("end_us")) {
      regions[region.value("text_region_id", "")] = {region.at("start_us").get<std::int64_t>(),
                                                     region.at("end_us").get<std::int64_t>()};
    }
  }
  std::uint64_t order = 0;
  for (const nlohmann::json& observation :
       read_jsonl(staging_dir / "text" / "text_observations.jsonl")) {
    const std::uint64_t source_order = order++;
    std::string text = observation.value("normalized_text", "");
    if (text.empty()) text = observation.value("raw_text", "");
    const std::string id = observation.value("text_observation_id", "");
    const std::string region_id = observation.value("text_region_id", "");
    const auto region = regions.find(region_id);
    if (!text_bundle || text.empty() || id.empty() || region == regions.end()) continue;
    result.embeddings.push_back({.source_id = id,
                                 .set_id = kTextSetId,
                                 .input_kind = "text_observation",
                                 .input_ref = region_id,
                                 .source_order = source_order,
                                 .start_us = region->second.first,
                                 .end_us = region->second.second,
                                 .vector = basis_vector(id, dimension)});
  }
  const bool text_rows = !result.embeddings.empty();

  std::map<std::string, std::int64_t> frames;
  for (const nlohmann::json& frame : read_jsonl(staging_dir / "timeline" / "frames.jsonl")) {
    if (frame.contains("pts_us") && frame.value("analysis_width", 0) > 0 &&
        frame.value("analysis_height", 0) > 0) {
      frames[frame.value("id", "")] = frame.at("pts_us").get<std::int64_t>();
    }
  }
  order = 0;
  bool shot_rows = false;
  for (const nlohmann::json& shot : read_jsonl(staging_dir / "timeline" / "shots.jsonl")) {
    const std::uint64_t source_order = order++;
    const std::string id = shot.value("id", "");
    const std::string frame_id = shot.value("start_frame_id", "");
    const auto frame = frames.find(frame_id);
    if (!vision_bundle || id.empty() || frame == frames.end()) continue;
    result.embeddings.push_back({.source_id = id,
                                 .set_id = kVisionSetId,
                                 .input_kind = "shot_keyframe",
                                 .input_ref = id,
                                 .source_order = source_order,
                                 .sample_time_us = frame->second,
                                 .source_frame_ref = frame_id,
                                 .vector = basis_vector(id, dimension)});
    shot_rows = true;
  }

  if (text_rows) {
    // As every real text producer describes it, so the join merges them.
    const ProducedEmbeddingSet bundle = bundle_set(
        kTextSetId, "text", *text_bundle, svp::vision::kTextEmbeddingPreprocessingId, dimension);
    result.sets.push_back(svp::vision::text_embedding_set(
        {.model_id = bundle.model_id,
         .model_bundle_id = bundle.model_bundle_id,
         .model_blake3 = bundle.model_blake3,
         .model_file_blake3 = bundle.model_file_blake3},
        dimension));
  }
  if (shot_rows) {
    result.sets.push_back(bundle_set(kVisionSetId, "vision", *vision_bundle,
                                     svp::vision::kShotKeyframePreprocessingId, dimension));
  }
  if (!text_bundle || !vision_bundle) {
    result.blocker = "test fake: an embedding model bundle is not in the model cache";
  }
  result.embedding_model_available = text_bundle.has_value() && vision_bundle.has_value();
  result.embedding_generation_run = !result.embeddings.empty();
  result.processor_provenance = fake_processor(result.sets);
  return result;
}

}  // namespace svp::builder::test
