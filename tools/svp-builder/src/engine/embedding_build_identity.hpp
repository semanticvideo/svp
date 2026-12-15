#pragma once

// What decides a build's embeddings beyond its options: the resolved bundle
// of each embedding model and the version of every embedding policy the
// build applies. It is part of the build inputs digest, so a journal recorded
// with another model bundle or policy is refused on --resume instead of
// mixing vectors from two embedding spaces.
//
//   {"models": [{"model_id", "model_bundle_id", "bundle_blake3"} | null ...],
//    "policies": {"coverage_record": "svp-embedding-coverage-1",
//                 "speaker_grouping":
//                     "per_piece_clean_voice_relative_match_v1",
//                 "speaker_voice_selection": "bounded_final_speaker_pcm_v1",
//                 "voice_observation_selection":
//                     "diarization_observation_samples_v1"}}
//
// A model the cache's root model lock (model-lock.json) does not name is
// null: such a build has no vectors for that model, and its coverage check
// fails it.

#include <nlohmann/json.hpp>

#include <filesystem>

namespace svp::builder::engine {

[[nodiscard]] nlohmann::json describe_embedding_build_identity(
    const std::filesystem::path& model_cache_dir);

}  // namespace svp::builder::engine
