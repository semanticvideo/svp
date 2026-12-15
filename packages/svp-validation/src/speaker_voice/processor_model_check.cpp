#include "speaker_voice/processor_model_check.hpp"

#include "embedding_kind_rules.hpp"

#include <algorithm>
#include <cstddef>

namespace svp::validation::speaker_voice {
namespace {

// A BLAKE3 digest is 32 bytes, written as lowercase hexadecimal in embedding
// records (RC2 §16.2.1 item 4).
constexpr std::size_t kBlake3HexLength = 64;

constexpr std::string_view kNameFields[] = {"model_id", "model_bundle_id", "runtime",
                                            "execution_provider"};
// The bundle and the embedding artifact inside it.
constexpr std::string_view kDigestFields[] = {"model_blake3", "model_file_blake3"};
constexpr std::string_view kReferenceFields[] = {"input_refs", "output_refs"};

const EmbeddingKindRule& voice_rule() {
  return embedding_kind_rule(svp::package::EmbeddingInputKind::speaker_voice);
}

bool is_digest(const std::optional<std::string>& value) {
  return value.has_value() && value->size() == kBlake3HexLength &&
         std::all_of(value->begin(), value->end(), [](char digit) {
           return (digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f');
         });
}

bool names_model_run(const nlohmann::json& processor) {
  const bool named = std::all_of(
      std::begin(kNameFields), std::end(kNameFields), [&](std::string_view field) {
        return !json_string_field(processor, field).value_or("").empty();
      });
  const bool digested = std::all_of(
      std::begin(kDigestFields), std::end(kDigestFields),
      [&](std::string_view field) { return is_digest(json_string_field(processor, field)); });
  const bool referenced = std::all_of(
      std::begin(kReferenceFields), std::end(kReferenceFields), [&](std::string_view field) {
        const auto found = processor.find(std::string{field});
        return found != processor.end() && found->is_array() && !found->empty();
      });
  return named && digested && referenced &&
         json_string_field(processor, "preprocessing_id") == voice_rule().contract_id &&
         json_integer_field(processor, "dimension").has_value();
}

bool same_model(const nlohmann::json& processor, const EmbeddingSetRecord& set) {
  return json_string_field(processor, "model_id") == set.model_id &&
         json_string_field(processor, "model_bundle_id") == set.model_bundle_id &&
         json_string_field(processor, "model_blake3") == set.model_blake3 &&
         json_string_field(processor, "model_file_blake3") == set.model_file_blake3 &&
         json_string_field(processor, "preprocessing_id") == set.preprocessing_id &&
         json_integer_field(processor, "dimension") == set.dimension;
}

}  // namespace

void check_processor_model(const VoiceCheck& check, const JsonLineRecord& processor) {
  const auto path = record_report_path(kProcessorsEntry, processor.line);
  const auto subject = json_string_field(processor.value, "id").value_or("");
  if (!names_model_run(processor.value)) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                       "voice processor record does not name its model, runtime, inputs and "
                       "outputs",
                       subject);
    return;
  }
  for (const auto& [id, set] : check.category.records.sets) {
    if (set.modality == voice_rule().modality && !same_model(processor.value, set)) {
      check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                         "voice processor record's model differs from the voice embedding set's",
                         id);
    }
  }
}

}  // namespace svp::validation::speaker_voice
