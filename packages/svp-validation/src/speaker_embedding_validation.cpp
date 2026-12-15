// Owned by Wave 2 area E (#223 speaker voice): the speaker_voice category's
// validation unit. Its checks live in speaker_voice/.
#include "speaker_embedding_validation.hpp"

#include "embedding_coverage_activation.hpp"
#include "speaker_voice/observation_check.hpp"
#include "speaker_voice/omission_check.hpp"
#include "speaker_voice/processor_check.hpp"
#include "speaker_voice/speaker_check.hpp"
#include "speaker_voice/voice_package.hpp"

#include <optional>
#include <string>

namespace svp::validation {
namespace {

namespace selection = svp::audio::voice_selection;
using namespace speaker_voice;
using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kSpeakerSchemaFile = "speaker.schema.json";

void check_category(const EmbeddingCategoryCheck& category) {
  const bool omitted = category.state == EmbeddingCategoryState::omitted_by_request;
  const bool required =
      category.state == EmbeddingCategoryState::enabled ||
      (category.state == EmbeddingCategoryState::absent &&
       built_embedding_coverage_activation().active(EmbeddingCoverageCategory::speaker_voice));
  if (!omitted && !required) {
    return;
  }
  VoicePackage package(category.layers);
  EmbeddingFindingAggregator findings;
  const VoiceCheck check{.category = category, .package = package, .findings = findings};
  if (package.speakers().readable()) {
    check_schema(check, package.speakers(), kSpeakersEntry, kSpeakerSchemaFile);
  }
  if (omitted) {
    check_omission(check);
  } else {
    check_speakers(check);
    check_observations(check);
    check_voice_processor(check);
  }
  findings.flush(category.report, category.registry);
}

ExpectedEmbeddingSources speaker_voice_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  if (!completed_transcript_words(context, cause).has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  const auto* speakers = required_source_layer(context, kSpeakersEntry, "id", cause);
  if (speakers == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  ExpectedEmbeddingSources expected;
  for (const auto& speaker : speakers->records) {
    const auto id = json_string_field(speaker.value, "id");
    const auto* voice = object_field(speaker.value, "voice_embedding");
    // speaker_unknown is not one person and never gets a vector (RC2 §11.4).
    if (id.has_value() && *id != selection::kUnassignedSpeakerId &&
        (voice == nullptr || json_string_field(*voice, "status") == kStatusEmbedded)) {
      expected.sources.push_back({EmbeddingInputKind::speaker_voice, *id});
    }
  }
  const auto& observations = context.layers.layer(kVoiceObservationsEntry, "id");
  for (const auto& record : observations.records) {
    const auto id = json_string_field(record.value, "id");
    if (id.has_value() && json_string_field(record.value, "status") == kObservationEmbedded) {
      expected.sources.push_back({EmbeddingInputKind::speaker_voice_observation, *id});
    }
  }
  return expected;
}

// A speaker row's interval is the envelope of the selected samples; an
// observation row's is its record's (RC2 §16.2.2, §16.2.8).
void check_row(const EmbeddingRowCheck& check) {
  if (check.row.kind == EmbeddingInputKind::speaker_voice_observation) {
    if (!same_embedding_interval(check.row, check.source)) {
      check.reference.unresolved("row interval differs from its source record's interval");
    }
    return;
  }
  const auto* voice = object_field(check.source, "voice_embedding");
  if (voice == nullptr || json_string_field(*voice, "status") != kStatusEmbedded) {
    return;  // Coverage validation reports a row without an embedded speaker.
  }
  const auto& processors = check.layers.layer(kProcessorsEntry, "id");
  const auto processor_id = json_string_field(*voice, "processor_id");
  const auto* processor = processor_id.has_value() ? processors.find(*processor_id) : nullptr;
  const auto source = json_string_field(*voice, "source_audio_ref");
  const auto ranges_value = voice->find("selected_sample_ranges");
  if (processor == nullptr || !source.has_value() || ranges_value == voice->end()) {
    return;  // The category check reports incomplete voice evidence.
  }
  const auto timeline = VoicePackage::timeline(processor->value, *source);
  const auto ranges = sample_ranges(*ranges_value);
  if (!timeline.has_value() || !ranges.has_value()) {
    return;
  }
  const auto envelope = selection::media_envelope_of(*ranges, *timeline);
  if (!envelope.has_value() || check.row.start_us != envelope->start_us ||
      check.row.end_us != envelope->end_us) {
    check.reference.unresolved("row interval is not the envelope of the speaker's selected samples");
  }
}

}  // namespace

EmbeddingCategoryValidation speaker_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::speaker_voice,
          .enumerator = speaker_voice_sources,
          .check_row = check_row,
          .check_category = check_category,
          .own_records_entry = kVoiceObservationsEntry};
}

}  // namespace svp::validation
