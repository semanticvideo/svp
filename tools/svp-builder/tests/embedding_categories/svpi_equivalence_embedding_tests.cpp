// Owned by Wave 2 area D (SVPI embedding checks and equivalence pairing):
// the area's tests. Add them here.

#include "svp/validation/code_registry.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

// The shared embedding code the area reports is in the embedding family.
void test_embedding_codes_are_named() {
  require(svp::validation::kCodeEmbeddingRecordInvalid.starts_with("ERR_EMBEDDING_"),
          "the embedding record code is in the embedding family");
}

}  // namespace

int main() {
  test_embedding_codes_are_named();
  return 0;
}
