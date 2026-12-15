#include "face_capture/processor_check.hpp"

#include "model_hash_records.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <string>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

// The processor record's fields that name something (RC2 §18.4 rule 4).
constexpr std::array<std::string_view, 5> kNameFields{"name", "version", "runtime",
                                                      "execution_provider", "decoder"};
constexpr std::array<std::string_view, 2> kReferenceFields{"input_refs", "output_refs"};
constexpr std::array<std::string_view, 2> kEncoderNameFields{"name", "pixel_format"};

// A model the processor ran, by its key in the record's `models`.
struct CaptureModel {
  std::string_view role;
  std::string_view model_id;
};
constexpr std::array<CaptureModel, 2> kCaptureModels{{
    {"detector", svp::models::kYunetFaceDetectorModelId},
    {"matcher", svp::models::kSfaceFaceMatcherModelId},
}};

const nlohmann::json* member(const nlohmann::json& value, std::string_view key) {
  if (!value.is_object()) return nullptr;
  const auto found = value.find(std::string{key});
  return found == value.end() ? nullptr : &*found;
}

bool has_name(const nlohmann::json& value, std::string_view key) {
  return !json_string_field(value, key).value_or("").empty();
}

bool names_its_run(const nlohmann::json& processor) {
  const auto named = [&](std::string_view field) { return has_name(processor, field); };
  const auto listed = [&](std::string_view field) {
    const auto* refs = member(processor, field);
    return refs != nullptr && !json_string_set(*refs).value_or(std::set<std::string>{}).empty();
  };
  const auto* encoder = member(processor, "picture_encoder");
  if (encoder == nullptr) return false;
  const auto* quality = member(*encoder, "quality_scale");
  return std::ranges::all_of(kNameFields, named) && std::ranges::all_of(kReferenceFields, listed) &&
         std::ranges::all_of(kEncoderNameFields,
                             [&](std::string_view field) { return has_name(*encoder, field); }) &&
         quality != nullptr && quality->is_number();
}

bool lists_its_models(const nlohmann::json& processor) {
  std::set<std::string> expected;
  for (const CaptureModel& model : kCaptureModels) expected.emplace(model.model_id);
  const auto* refs = member(processor, "model_refs");
  return refs != nullptr && json_string_set(*refs) == expected;
}

// Whether the processor names the model and its bundle, and the package has
// that bundle's record.
bool has_model_record(const FaceCheck& check, const nlohmann::json& processor,
                      const CaptureModel& model) {
  const auto* models = member(processor, "models");
  const auto* run = models != nullptr ? member(*models, model.role) : nullptr;
  if (run == nullptr || json_string_field(*run, "model_id") != model.model_id) return false;
  const auto digest = json_string_field(*run, "bundle_blake3").value_or("");
  const auto* record = model_hash_layer(check.layers)
                           .find(json_string_field(*run, "model_bundle_id").value_or(""));
  return record != nullptr &&
         model_record_matches(*record, model.model_id, without_digest_prefix(digest));
}

}  // namespace

const JsonLineRecord* check_capture_processor(const FaceCheck& check, std::string_view state) {
  const std::string id{policy::kFaceCaptureProcessorId};
  const JsonLineRecord* processor = nullptr;
  for (const auto& record : check.layers.layer(svp::package::kProcessorsEntry, "id").records) {
    if (json_string_field(record.value, "id") != id) continue;
    if (processor != nullptr) {
      check.record(kCodeFaceCaptureState, svp::package::kProcessorsEntry, record.line,
                   "more than one processor record has the face capture processor's ID", id);
      continue;
    }
    processor = &record;
  }
  if (processor == nullptr) {
    check.whole_entry(kCodeFaceCaptureState, svp::package::kProcessorsEntry,
                      "face capture ran and has no processor record", id);
    return nullptr;
  }

  const auto finding = [&](std::string cause, std::string subject = {}) {
    check.record(kCodeFaceCaptureState, svp::package::kProcessorsEntry, processor->line,
                 std::move(cause), std::move(subject));
  };
  if (!state.empty() && json_string_field(processor->value, "status") != state) {
    finding("the face capture processor's status is not the state of the face capture record");
  }
  if (!names_its_run(processor->value)) {
    finding("the face capture processor record does not name its version, runtime, decoder, "
            "picture encoder, inputs and outputs");
  }
  if (!lists_its_models(processor->value)) {
    finding("the face capture processor's model_refs are not its detector and its matcher");
  }
  for (const CaptureModel& model : kCaptureModels) {
    if (!has_model_record(check, processor->value, model)) {
      finding("the face capture processor's model has no matching record in "
              "provenance/model_hashes.jsonl",
              std::string{model.role});
    }
  }
  return processor;
}

}  // namespace svp::validation::face_capture
