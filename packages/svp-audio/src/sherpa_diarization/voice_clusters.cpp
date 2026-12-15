#include "voice_clusters.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <stdexcept>

namespace svp::audio::sherpa_diarization_internal {
namespace {

constexpr double kNoMatch = -std::numeric_limits<double>::infinity();

// Independent partial sums let the compiler use vector instructions without
// reordering floating-point additions. The count only affects speed.
constexpr std::size_t kDotLanes = 16;

double dot(const float* left, const float* right, std::size_t size) {
  std::array<float, kDotLanes> lanes{};
  std::size_t index = 0;
  for (; index + kDotLanes <= size; index += kDotLanes) {
    for (std::size_t lane = 0; lane < kDotLanes; ++lane) {
      lanes[lane] += left[index + lane] * right[index + lane];
    }
  }
  double total = 0.0;
  for (const float lane : lanes) total += lane;
  for (; index < size; ++index) total += left[index] * right[index];
  return total;
}

struct Cluster {
  std::vector<std::size_t> members;
  // Summed similarity of every pair of members.
  double pair_similarity = 0.0;
  // Live clusters it may never join.
  std::set<std::size_t> apart;
  bool live = true;

  [[nodiscard]] double size() const { return static_cast<double>(members.size()); }
  [[nodiscard]] double own_match() const {
    return pair_similarity / (size() * (size() - 1.0) / 2.0);
  }
};

// A cluster's best partner. A stale one lost its partner to a join; `match`
// then still bounds every match it has: a join's match with a third cluster
// is a weighted mean of the two it replaces.
struct Nearest {
  double match = kNoMatch;
  std::size_t cluster = 0;
  bool stale = false;
};

class Joiner {
 public:
  Joiner(const std::vector<const std::vector<float>*>& voices,
         const std::vector<std::pair<std::size_t, std::size_t>>& apart, const VoiceJoinRule& rule)
      : rule_(rule),
        dimension_(voices.empty() ? 0 : voices.front()->size()),
        sums_(voices.size() * dimension_),
        clusters_(voices.size()),
        nearest_(voices.size()) {
    for (std::size_t voice = 0; voice < voices.size(); ++voice) {
      if (voices[voice]->size() != dimension_) {
        throw std::invalid_argument("voices of different dimensions cannot be compared");
      }
      std::copy(voices[voice]->begin(), voices[voice]->end(), sum_of(voice));
      clusters_[voice].members = {voice};
    }
    for (const auto& [left, right] : apart) {
      clusters_.at(left).apart.insert(right);
      clusters_.at(right).apart.insert(left);
    }
  }

  std::vector<std::vector<std::size_t>> run() {
    for (std::size_t left = 0; left < clusters_.size(); ++left) {
      for (std::size_t right = left + 1; right < clusters_.size(); ++right) {
        const double match = allowed_match(left, right);
        offer(left, right, match);
        offer(right, left, match);
      }
    }
    for (;;) {
      const std::size_t best = best_cluster();
      if (best == clusters_.size()) break;
      if (nearest_[best].stale) {
        rescan(best);
      } else {
        join(std::min(best, nearest_[best].cluster), std::max(best, nearest_[best].cluster));
      }
    }
    std::vector<std::vector<std::size_t>> joined;
    for (Cluster& cluster : clusters_) {
      if (!cluster.live) continue;
      std::sort(cluster.members.begin(), cluster.members.end());
      joined.push_back(std::move(cluster.members));
    }
    return joined;
  }

 private:
  float* sum_of(std::size_t cluster) { return sums_.data() + cluster * dimension_; }

  // The match of two live clusters, or kNoMatch when they may not join.
  double allowed_match(std::size_t left, std::size_t right) {
    const Cluster& a = clusters_[left];
    const Cluster& b = clusters_[right];
    if (a.apart.contains(right)) return kNoMatch;
    const double match = dot(sum_of(left), sum_of(right), dimension_) / (a.size() * b.size());
    if (match < rule_.min_match) return kNoMatch;
    for (const Cluster* cluster : {&a, &b}) {
      if (cluster->members.size() > 1 &&
          match < rule_.min_relative_match * cluster->own_match()) {
        return kNoMatch;
      }
    }
    return match;
  }

  void offer(std::size_t cluster, std::size_t partner, double match) {
    if (match > nearest_[cluster].match) nearest_[cluster] = {.match = match, .cluster = partner};
  }

  // The live cluster with the best possible partner, or clusters_.size().
  std::size_t best_cluster() const {
    std::size_t best = clusters_.size();
    double match = kNoMatch;
    for (std::size_t cluster = 0; cluster < clusters_.size(); ++cluster) {
      if (clusters_[cluster].live && nearest_[cluster].match > match) {
        match = nearest_[cluster].match;
        best = cluster;
      }
    }
    return best;
  }

  void rescan(std::size_t cluster) {
    nearest_[cluster] = {};
    for (std::size_t other = 0; other < clusters_.size(); ++other) {
      if (other == cluster || !clusters_[other].live) continue;
      offer(cluster, other, allowed_match(cluster, other));
    }
  }

  // Joins `gone` into `kept`, the lower index.
  void join(std::size_t kept, std::size_t gone) {
    Cluster& into = clusters_[kept];
    Cluster& from = clusters_[gone];
    into.pair_similarity +=
        from.pair_similarity + dot(sum_of(kept), sum_of(gone), dimension_);
    for (std::size_t index = 0; index < dimension_; ++index) {
      sum_of(kept)[index] += sum_of(gone)[index];
    }
    into.members.insert(into.members.end(), from.members.begin(), from.members.end());
    for (const std::size_t other : from.apart) {
      clusters_[other].apart.erase(gone);
      clusters_[other].apart.insert(kept);
      into.apart.insert(other);
    }
    from = Cluster{.live = false};

    nearest_[kept] = {};
    for (std::size_t other = 0; other < clusters_.size(); ++other) {
      if (other == kept || !clusters_[other].live) continue;
      const double match = allowed_match(kept, other);
      offer(kept, other, match);
      Nearest& theirs = nearest_[other];
      if (theirs.cluster == kept || theirs.cluster == gone) theirs.stale = true;
      offer(other, kept, match);
    }
  }

  VoiceJoinRule rule_;
  std::size_t dimension_;
  // One summed vector per cluster, `dimension_` values each.
  std::vector<float> sums_;
  std::vector<Cluster> clusters_;
  std::vector<Nearest> nearest_;
};

}  // namespace

std::vector<std::vector<std::size_t>> join_voices(
    const std::vector<const std::vector<float>*>& voices,
    const std::vector<std::pair<std::size_t, std::size_t>>& apart, const VoiceJoinRule& rule) {
  return Joiner(voices, apart, rule).run();
}

}  // namespace svp::audio::sherpa_diarization_internal
