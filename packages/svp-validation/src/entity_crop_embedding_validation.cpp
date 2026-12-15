// Owned by Wave 2 area C (entity primary crops).
#include "entity_crop_embedding_validation.hpp"

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr std::string_view kFramesEntry = "timeline/frames.jsonl";
constexpr std::string_view kSpatialRegionsEntry = "spatial/regions.jsonl";
constexpr std::string_view kTextRegionsEntry = "text/text_regions.jsonl";

// The crop's frame and source evidence resolve to their layers. Which
// evidence wins, and its bounds, is the entity primary crop policy's check.
void check_row(const EmbeddingRowCheck& check) {
  const auto& row = check.row;
  const auto frame_ref = json_string_field(row.value, "source_frame_ref");
  if (!frame_ref.has_value() ||
      check.layers.layer(kFramesEntry, "id").find(*frame_ref) == nullptr) {
    check.reference.unresolved("entity_primary_crop source_frame_ref names no frame");
  }
  const auto evidence_kind = json_string_field(row.value, "source_evidence_kind");
  const auto evidence_ref = json_string_field(row.value, "source_evidence_ref");
  if (!evidence_ref.has_value()) {
    return;
  }
  if (evidence_kind == "spatial_region") {
    const auto* region = check.layers.layer(kSpatialRegionsEntry, "id").find(*evidence_ref);
    if (region == nullptr || json_string_field(region->value, "entity_id") != row.input_ref ||
        json_string_field(region->value, "frame_id") != frame_ref) {
      check.reference.unresolved(
          "entity_primary_crop spatial evidence names no region of the entity on its frame");
    }
  } else if (evidence_kind == "text_region") {
    if (check.layers.layer(kTextRegionsEntry, "text_region_id").find(*evidence_ref) == nullptr) {
      check.reference.unresolved("entity_primary_crop text evidence names no text region");
    }
  }
}

}  // namespace

EmbeddingCategoryValidation entity_crop_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::entity_primary_crop,
          .enumerator = nullptr,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

}  // namespace svp::validation
