// Owned by Wave 2 area B (scenes and shot coverage).
#include "shot_keyframe_embedding_validation.hpp"

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kShotsEntry = "timeline/shots.jsonl";
constexpr std::string_view kFramesEntry = "timeline/frames.jsonl";

ExpectedEmbeddingSources shot_keyframe_sources(EmbeddingCoverageContext& context) {
  return every_source_record(context, kShotsEntry, EmbeddingInputKind::shot_keyframe);
}

// The shot keyframe is the shot's designated start frame, sampled at that
// frame's time (RC2 §16.2.2).
void check_row(const EmbeddingRowCheck& check) {
  const auto frame_ref = json_string_field(check.row.value, "source_frame_ref");
  const auto designated = json_string_field(check.source, "start_frame_id");
  const auto* frame =
      frame_ref.has_value() ? check.layers.layer(kFramesEntry, "id").find(*frame_ref) : nullptr;
  if (!designated.has_value() || frame_ref != designated || frame == nullptr ||
      json_integer_field(frame->value, "pts_us") != check.row.sample_time_us) {
    check.reference.unresolved("shot_keyframe row does not use its shot's designated frame and time");
  }
}

}  // namespace

EmbeddingCategoryValidation shot_keyframe_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::shot_keyframe,
          .enumerator = shot_keyframe_sources,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

}  // namespace svp::validation
