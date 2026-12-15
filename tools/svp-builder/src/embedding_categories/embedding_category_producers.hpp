#pragma once

// The fixed list of the package embedding join's producer units, one per
// coverage category or group of categories, in coverage category order. It
// already names every category, so a category's work changes only its own
// unit file.

#include "embedding_categories/embedding_category_producer.hpp"

#include <span>

namespace svp::builder {

[[nodiscard]] std::span<const EmbeddingCategoryProducer> embedding_category_producers();

// The unit whose categories include `category`.
[[nodiscard]] const EmbeddingCategoryProducer& embedding_category_producer_of(
    svp::package::EmbeddingCoverageCategory category);

}  // namespace svp::builder
