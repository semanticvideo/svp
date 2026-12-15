#include "embedding_finding_aggregator.hpp"

#include <utility>

namespace svp::validation {

void EmbeddingFindingAggregator::add(std::string_view code,
                                     std::string path,
                                     std::string cause,
                                     std::string subject) {
  auto key = std::make_pair(std::string{code}, cause);
  auto found = group_by_key_.find(key);
  if (found == group_by_key_.end()) {
    found = group_by_key_.emplace(std::move(key), groups_.size()).first;
    groups_.push_back(Group{.code = std::string{code},
                            .path = std::move(path),
                            .cause = std::move(cause)});
  }
  auto& group = groups_[found->second];
  ++group.count;
  if (group.named_subjects.size() < kAggregatedFindingNamedSubjects && !subject.empty()) {
    group.named_subjects.push_back(std::move(subject));
  }
}

void EmbeddingFindingAggregator::flush(ValidationReport& report,
                                       const ValidationCodeRegistry& registry) {
  for (auto& group : groups_) {
    std::string message = group.cause;
    if (group.count > 1 || !group.named_subjects.empty()) {
      message += " (" + std::to_string(group.count) + (group.count == 1 ? " record" : " records");
      if (!group.named_subjects.empty()) {
        message += ": ";
        for (std::size_t index = 0; index < group.named_subjects.size(); ++index) {
          message += (index == 0 ? "" : ", ") + group.named_subjects[index];
        }
        if (group.count > group.named_subjects.size()) {
          message += ", ...";
        }
      }
      message += ")";
    }
    add_finding(report, make_finding(registry, group.code, std::move(group.path),
                                     std::move(message) + "."));
  }
  groups_.clear();
  group_by_key_.clear();
}

}  // namespace svp::validation
