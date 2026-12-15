// Owned by Wave 2 area B (scenes and shot coverage).
#include "scene_embedding_validation.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kScenesEntry = "timeline/scenes.jsonl";

ExpectedEmbeddingSources scene_visual_sources(EmbeddingCoverageContext& context) {
  return every_source_record(context, kScenesEntry, EmbeddingInputKind::scene_visual);
}

// One text embedding per scene whose transcript window has words with
// observed text (RC2 §16.2.6 item 1): unattached words starting in the
// half-open scene interval, plus the records attached to them.
ExpectedEmbeddingSources scene_text_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto words = completed_transcript_words(context, cause);
  if (!words.has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  const auto* scenes = required_source_layer(context, kScenesEntry, "id", cause);
  if (scenes == nullptr) {
    return unestablished_embedding_sources(*cause);
  }

  // Each unit's start and whether any of its records has observed text.
  std::map<std::string, std::pair<std::int64_t, bool>> units;
  for (const auto& word : *words) {
    if (!word.attached_to_word_id.has_value()) {
      units[word.id] = {word.start_us, !word.text.empty()};
    }
  }
  for (const auto& word : *words) {
    if (word.attached_to_word_id.has_value() && !word.text.empty()) {
      if (const auto owner = units.find(*word.attached_to_word_id); owner != units.end()) {
        owner->second.second = true;
      }
    }
  }

  std::vector<std::int64_t> text_unit_starts;
  for (const auto& [unit, facts] : units) {
    if (facts.second) {
      text_unit_starts.push_back(facts.first);
    }
  }
  std::sort(text_unit_starts.begin(), text_unit_starts.end());

  ExpectedEmbeddingSources expected;
  for (const auto& record : scenes->records) {
    const auto id = json_string_field(record.value, "id");
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (!id.has_value() || !start.has_value() || !end.has_value()) {
      continue;
    }
    const auto first =
        std::lower_bound(text_unit_starts.begin(), text_unit_starts.end(), *start);
    if (first != text_unit_starts.end() && *first < *end) {
      expected.sources.push_back({EmbeddingInputKind::scene_transcript_window, *id});
    }
  }
  return expected;
}

void check_row(const EmbeddingRowCheck& check) {
  if (!same_embedding_interval(check.row, check.source)) {
    check.reference.unresolved("row interval differs from its source record's interval");
  }
}

}  // namespace

EmbeddingCategoryValidation scene_text_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::scene_text,
          .enumerator = scene_text_sources,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

EmbeddingCategoryValidation scene_visual_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::scene_visual,
          .enumerator = scene_visual_sources,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

}  // namespace svp::validation
