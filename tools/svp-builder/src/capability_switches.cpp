#include "svp/builder/capability_switches.hpp"

#include "svp/package/embedding_coverage_category.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>

namespace svp::builder {
namespace {

// An embedding switch's option and settings name are the shared coverage
// table's (svp/package/embedding_coverage_category.hpp), which the coverage
// record and its validator name.
constexpr std::array kFields{
    CapabilitySwitchField{
        .flag = svp::package::kEntityCropEmbeddingsSwitch.flag,
        .name = svp::package::kEntityCropEmbeddingsSwitch.name,
        .help = "Entity primary crop embeddings: on or off (default on)",
        .member = &CapabilitySwitches::entity_crop_embeddings},
    CapabilitySwitchField{
        .flag = "--face-capture",
        .name = "face_capture",
        .help = "Face appearances with pictures of each face: on or off (default off)",
        .member = &CapabilitySwitches::face_capture},
    CapabilitySwitchField{
        .flag = svp::package::kSceneEmbeddingsSwitch.flag,
        .name = svp::package::kSceneEmbeddingsSwitch.name,
        .help = "Scene transcript and scene visual embeddings: on or off (default on)",
        .member = &CapabilitySwitches::scene_embeddings},
    CapabilitySwitchField{
        .flag = svp::package::kTranscriptChunkEmbeddingsSwitch.flag,
        .name = svp::package::kTranscriptChunkEmbeddingsSwitch.name,
        .help = "Transcript chunk records and embeddings: on or off (default on)",
        .member = &CapabilitySwitches::transcript_chunk_embeddings},
    CapabilitySwitchField{
        .flag = svp::package::kVoiceEmbeddingsSwitch.flag,
        .name = svp::package::kVoiceEmbeddingsSwitch.name,
        .help = "Speaker voice embeddings: on or off (default on)",
        .member = &CapabilitySwitches::voice_embeddings},
};

[[noreturn]] void invalid(std::string_view name, const std::string& why) {
  throw std::invalid_argument("capability switch " + std::string(name) + " " + why);
}

}  // namespace

std::span<const CapabilitySwitchField> capability_switch_fields() { return kFields; }

nlohmann::json capability_switches_to_json(const CapabilitySwitches& switches) {
  nlohmann::json value = nlohmann::json::object();
  for (const CapabilitySwitchField& field : kFields) {
    value[std::string(field.name)] =
        std::string(switches.*field.member ? kCapabilitySwitchOn : kCapabilitySwitchOff);
  }
  return value;
}

CapabilitySwitches capability_switches_from_json(const nlohmann::json& value) {
  if (!value.is_object()) {
    invalid("", "set must be an object");
  }
  for (const auto& [name, member] : value.items()) {
    if (std::none_of(kFields.begin(), kFields.end(),
                     [&](const CapabilitySwitchField& field) { return field.name == name; })) {
      invalid(name, "is not a capability switch");
    }
  }
  CapabilitySwitches switches;
  for (const CapabilitySwitchField& field : kFields) {
    const auto found = value.find(std::string(field.name));
    if (found == value.end()) {
      invalid(field.name, "is missing");
    }
    const std::string setting = found->is_string() ? found->get<std::string>() : std::string();
    if (setting != kCapabilitySwitchOn && setting != kCapabilitySwitchOff) {
      invalid(field.name, "must be on or off");
    }
    switches.*field.member = setting == kCapabilitySwitchOn;
  }
  return switches;
}

}  // namespace svp::builder
