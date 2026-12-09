#pragma once

// How a build finds the participation record (build_participation.hpp) its
// caller keeps for the run report: the caller's progress sink carries it.
// The progress sink is what every build path (svp, SVPI, embedded SVPI, a
// batch item, another Mac's video) already passes unchanged from the
// command to BuildPipeline, so the record reaches the pipeline and the
// worker fleet the same way on each of them.

#include "svp/builder/build_participation.hpp"
#include "svp/builder/build_progress.hpp"

#include <memory>

namespace svp::builder {

// Forwards every event to `inner` unchanged; only carries `participation`.
class ParticipationCarryingSink final : public BuildProgressSink {
 public:
  ParticipationCarryingSink(std::shared_ptr<BuildProgressSink> inner,
                            std::shared_ptr<BuildParticipation> participation);

  void emit(const ProgressEvent& event) override;

  [[nodiscard]] const std::shared_ptr<BuildParticipation>& participation() const noexcept {
    return participation_;
  }

 private:
  std::shared_ptr<BuildProgressSink> inner_;
  std::shared_ptr<BuildParticipation> participation_;
};

// The record `sink` carries; null when it carries none (no run report was
// asked for), so the build records nothing.
[[nodiscard]] std::shared_ptr<BuildParticipation> build_participation_of(
    const std::shared_ptr<BuildProgressSink>& sink);

}  // namespace svp::builder
