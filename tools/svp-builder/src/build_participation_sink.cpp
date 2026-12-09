#include "svp/builder/build_participation_sink.hpp"

#include <utility>

namespace svp::builder {

ParticipationCarryingSink::ParticipationCarryingSink(
    std::shared_ptr<BuildProgressSink> inner, std::shared_ptr<BuildParticipation> participation)
    : inner_(std::move(inner)), participation_(std::move(participation)) {}

void ParticipationCarryingSink::emit(const ProgressEvent& event) {
  if (inner_) {
    inner_->emit(event);
  }
}

std::shared_ptr<BuildParticipation> build_participation_of(
    const std::shared_ptr<BuildProgressSink>& sink) {
  const auto* carrying = dynamic_cast<const ParticipationCarryingSink*>(sink.get());
  return carrying != nullptr ? carrying->participation() : nullptr;
}

}  // namespace svp::builder
