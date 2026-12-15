#pragma once

#include "svp/models/reference_processor_model_ids.hpp"

#include "svp/models/runtime.hpp"
#include "svp/vision/keyframe_embedding_work.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

namespace svp::media { struct MediaIngestPlan; }

namespace svp::vision {

struct EmbeddingGenerationOptions {
  std::filesystem::path model_cache_root;
  std::string text_model_id = svp::models::kNomicEmbedTextV15ModelId;
  std::string vision_model_id = svp::models::kNomicEmbedVisionV15ModelId;
  std::string execution_provider = "cpu";
  // ThreadPlan text_embedding role.
  svp::models::OrtThreadCounts threads;
  // Shot keyframe image embeddings (RC2 §16.2 "Every shot keyframe") decode
  // each shot's first frame from the source; without a media plan or ffmpeg
  // they are skipped and the reason is recorded in provenance.
  const svp::media::MediaIngestPlan* media_plan = nullptr;
  std::filesystem::path ffmpeg_path;
  // ThreadPlan visual_entity_embedding role (same vision model).
  svp::models::OrtThreadCounts vision_threads;
  std::uint32_t embedding_dim = 768;
  std::function<void(std::size_t current, std::size_t total)> on_progress;
  // Optional: embed text observations and shot keyframes elsewhere
  // (dispatched_work.hpp). Empty in every build that is not --distributed.
  TextEmbeddingDispatcher text_dispatcher;
  KeyframeEmbeddingDispatcher keyframe_dispatcher;
};

// One embedding space a producer filled (RC2 §16.1); the package's embedding
// block writer turns it into an embedding_sets.json record.
struct ProducedEmbeddingSet {
  std::string id;
  std::string modality;
  std::string model_id;
  std::string model_bundle_id;
  // The bundle digest.
  std::string model_blake3;
  // The digest of the bundle file with the embedding model role.
  std::string model_file_blake3;
  // The embedding contract's input transform the producer applied; empty
  // when the producer applies none of the model's recorded contracts.
  std::string preprocessing_id;
  std::string source_slug;
  std::uint32_t dimension = 0;

  bool operator==(const ProducedEmbeddingSet&) const = default;
};

// One vector and the record it represents; the package writer validates it.
struct ProducedEmbedding {
  // The record the embedding record ID is built from (RC2 §16.2.2): the text
  // observation ID for text_observation, the input_ref for every other kind.
  std::string source_id;
  std::string set_id;
  // RC2 §16.2.2 input kind, for example "text_observation".
  std::string input_kind;
  std::string input_ref;
  // Position of the source record in its source file.
  std::uint64_t source_order = 0;
  // Interval kinds: the evidence interval; -1 for point kinds.
  std::int64_t start_us = -1;
  std::int64_t end_us = -1;
  // Point kinds: the sampled frame's time and frame ID; -1 and empty for
  // interval kinds.
  std::int64_t sample_time_us = -1;
  std::string source_frame_ref;
  // The RC2 §16.2.7 evidence locators of an entity_primary_crop row
  // (source_evidence_kind, source_evidence_ref, crop_box_px,
  // sampling_policy_id); empty for every other kind.
  nlohmann::json::object_t locators;
  std::vector<float> vector;

  bool operator==(const ProducedEmbedding&) const = default;
};

// Text observations whose text region has no interval in
// text/text_regions.jsonl (RC2 §16.2.2: a text_observation row's interval is
// its region's).
struct MissingTextRegion {
  // The first such observation, in file order, and the region it names.
  std::string observation_id;
  std::string region_id;
  // How many further observations have the same problem.
  std::size_t other_observation_count = 0;

  bool operator==(const MissingTextRegion&) const = default;
};

// Model execution only: nothing is written to staging. A text model that
// cannot be loaded leaves the shot keyframe vectors intact, and the reverse.
struct EmbeddingGenerationResult {
  bool onnx_runtime_available = false;
  // The text model bundle was found in the cache.
  bool embedding_model_available = false;
  // At least one vector was produced and no inference failed.
  bool embedding_generation_run = false;
  std::string model_id;
  std::string model_bundle_id;
  std::string execution_provider;
  std::string blocker;
  // Set when observations lack a region interval; blocker describes it.
  std::optional<MissingTextRegion> missing_text_region;
  // Sets in production order, each used by at least one embedding.
  std::vector<ProducedEmbeddingSet> sets;
  std::vector<ProducedEmbedding> embeddings;
  nlohmann::json processor_provenance;
};

// Embeds the staged text observations (text/text_observations.jsonl) and shot
// keyframes (timeline/shots.jsonl) and returns the sets and vectors for the
// embedding block writer. A text observation whose text region has no
// interval in text/text_regions.jsonl (missing_text_region), or a text
// inference failure, is an error (blocker, processor status "error") that
// returns no vectors.
[[nodiscard]] EmbeddingGenerationResult generate_embeddings(
    const EmbeddingGenerationOptions& options,
    const std::filesystem::path& staging_dir);

[[nodiscard]] nlohmann::json embedding_generation_result_to_json(
    const EmbeddingGenerationResult& result);

}  // namespace svp::vision
