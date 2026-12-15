#pragma once

// Groups homogeneous embedding findings so a dense package yields a bounded
// report (RC2 §23.6: large homogeneous groups are reported with counts).
// Findings with the same code and cause become one finding at the path of
// the first record in the group, naming the count and the first few subjects.
// A cause therefore carries no record-specific detail; the subject does.

#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::validation {

// How many subjects one aggregated finding names before it only counts.
// Chosen for readability of the report; it never changes which findings
// exist or the report status.
inline constexpr std::size_t kAggregatedFindingNamedSubjects = 5;

class EmbeddingFindingAggregator {
 public:
  void add(std::string_view code, std::string path, std::string cause, std::string subject);

  // Adds one finding per group, in first-seen order.
  void flush(ValidationReport& report, const ValidationCodeRegistry& registry);

 private:
  struct Group {
    std::string code;
    std::string path;
    std::string cause;
    std::size_t count = 0;
    std::vector<std::string> named_subjects;
  };

  std::map<std::pair<std::string, std::string>, std::size_t> group_by_key_;
  std::vector<Group> groups_;
};

}  // namespace svp::validation
