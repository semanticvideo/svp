// The shared embedding coverage category table (RC2 §16.2.3): categories
// partition the input kinds, keys round-trip, and switch names follow their
// options.

#include "svp/package/embedding_coverage_category.hpp"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {

using svp::package::EmbeddingCoverageCategoryInfo;
using svp::package::EmbeddingInputKind;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

void test_categories_partition_input_kinds() {
  std::set<EmbeddingInputKind> seen;
  for (const EmbeddingCoverageCategoryInfo& info : svp::package::embedding_coverage_categories()) {
    require(!info.input_kinds.empty(), std::string(info.key) + " has input kinds");
    for (const EmbeddingInputKind kind : info.input_kinds) {
      require(seen.insert(kind).second, "an input kind is in two categories");
      require(svp::package::embedding_coverage_category_of(kind) == info.category,
              "a kind maps back to its category");
    }
  }
}

void test_keys_round_trip() {
  std::set<std::string_view> keys;
  for (const EmbeddingCoverageCategoryInfo& info : svp::package::embedding_coverage_categories()) {
    require(keys.insert(info.key).second, "category keys are unique");
    require(svp::package::parse_embedding_coverage_category(info.key) == info.category,
            std::string(info.key) + " parses back");
    require(&svp::package::embedding_coverage_category_info(info.category) == &info,
            "info lookup finds the table entry");
  }
  require(!svp::package::parse_embedding_coverage_category("").has_value(),
          "an empty key is not a category");
}

// A switch's settings name is its option without the leading dashes, with
// hyphens as underscores.
void test_switch_names_follow_options() {
  for (const EmbeddingCoverageCategoryInfo& info : svp::package::embedding_coverage_categories()) {
    if (!info.omission_switch) continue;
    std::string flag(info.omission_switch->flag);
    require(flag.starts_with("--"), std::string(info.key) + ": the switch is an option");
    std::string name = flag.substr(2);
    for (char& c : name) {
      if (c == '-') c = '_';
    }
    require(name == info.omission_switch->name, std::string(info.key) + ": name follows option");
  }
}

}  // namespace

int main() {
  test_categories_partition_input_kinds();
  test_keys_round_trip();
  test_switch_names_follow_options();
  return 0;
}
