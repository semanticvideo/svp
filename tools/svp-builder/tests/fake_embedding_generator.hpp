#pragma once

// A deterministic stand-in for svp::vision::generate_embeddings, for builds
// over synthetic media with no model bundles (BuildPipelineOptions::
// embedding_generator). It selects its inputs from staging the way the real
// producer does, so the package embedding join still checks them against the
// required sources:
//
//   text observations with text (normalized_text, else raw_text) whose text
//   region has an interval: a text_observation row over that interval;
//   shots whose start_frame_id names a frame with analysis dimensions: a
//   shot_keyframe row sampled at that frame.
//
// Each set names the cached bundle of options.text_model_id or
// options.vision_model_id, read from its manifest as the real producer reads
// it; without that bundle the lane has no vectors and a blocker. Only
// inference is replaced: each vector is a standard basis vector chosen by the
// BLAKE3 digest of its source ID, so it is the same in every run.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>

namespace svp::builder::test {

[[nodiscard]] svp::vision::EmbeddingGenerationResult generate_fake_embeddings(
    const svp::vision::EmbeddingGenerationOptions& options,
    const std::filesystem::path& staging_dir);

}  // namespace svp::builder::test
