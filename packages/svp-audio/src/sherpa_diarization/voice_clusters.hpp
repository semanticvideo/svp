#pragma once

// Joins voice measurements of the same person: average-linkage clustering,
// best match first, with memory linear in the number of voices.

#include <cstddef>
#include <utility>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

// When two clusters may join. A match is the mean cosine similarity between
// the members of one and the members of the other.
struct VoiceJoinRule {
  // No match below this ever joins.
  double min_match = 0.0;
  // The least share of a cluster's own match (the mean similarity between
  // its members) that the match with another must reach. The match must reach
  // it for both clusters, so the one that matches itself more decides. A
  // single voice has no own match and sets no bar.
  double min_relative_match = 0.0;
};

// The clusters `voices` (L2-normalized, all of one dimension) end up in:
// again and again the best-matching pair that may join does, until none may.
// A pair in `apart` (indices into `voices`) never shares a cluster. Members
// are ascending and clusters are in order of their first member. Equal
// matches are taken in index order, so the result is a pure function of the
// arguments.
//
// Clusters are kept as the sum of their members' vectors, which gives every
// mean similarity exactly, so nothing grows with the square of the voices.
[[nodiscard]] std::vector<std::vector<std::size_t>> join_voices(
    const std::vector<const std::vector<float>*>& voices,
    const std::vector<std::pair<std::size_t, std::size_t>>& apart, const VoiceJoinRule& rule);

}  // namespace svp::audio::sherpa_diarization_internal
