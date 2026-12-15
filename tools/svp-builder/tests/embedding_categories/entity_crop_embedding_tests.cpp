// Owned by Wave 2 area C (entity primary crops): the area's tests. Add them here.

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_category_validations.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

using Category = svp::package::EmbeddingCoverageCategory;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

// The area's categories have a producer unit in the embedding join and a
// validation unit in the validator.
void test_categories_are_registered() {
  for (const Category category : std::array{Category::entity_primary_crop}) {
    const std::string key(svp::package::embedding_coverage_category_info(category).key);
    (void)svp::builder::embedding_category_producer_of(category);
    require(svp::validation::embedding_category_validation(category).category == category,
            key + " has its validation unit");
  }
}

}  // namespace

int main() {
  test_categories_are_registered();
  return 0;
}
