#pragma once

// The source records a coverage category requires one vector for (RC2
// §16.2.3), read from finalized staging. Each source is named by the ID its
// embedding record is built from (svp::vision::ProducedEmbedding::source_id):
//
//   visible_text   each text/text_observations.jsonl observation whose
//                  normalized_text, or raw_text when that is empty, is
//                  nonempty: its text_observation_id
//   shot_keyframe  each timeline/shots.jsonl shot: its id
//
// A missing file is an empty source set. A record that is not a JSON object
// or lacks its ID is malformed input, never a source to skip.

#include "svp/package/embedding_coverage_category.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace svp::builder {

class EmbeddingSourceRecordError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The required source IDs in source file order. Throws
// EmbeddingSourceRecordError for a malformed record and std::logic_error for a
// category this builder has no enumerator for.
[[nodiscard]] std::vector<std::string> required_embedding_sources(
    svp::package::EmbeddingCoverageCategory category, const std::filesystem::path& staging_dir);

}  // namespace svp::builder
