#pragma once

// The build's capability switches, each on or off. One per optional embedding
// category, on by default so a default build is fully conforming: off skips
// that category's work, and the package records the request. And one for the
// face appearance layer, off by default because face pictures identify people
// (RC2 §24); the package records whether it ran.
//
// This holder is the one owner of every switch: its table drives the CLI
// options (`--<flag>=on|off` on build, build-batch, interlace create and
// interlace create-batch), the distributed whole-video parameters and the
// build inputs digest, so each switch has one wire name everywhere.

#include <nlohmann/json.hpp>

#include <span>
#include <string_view>

namespace svp::builder {

struct CapabilitySwitches {
  bool transcript_chunk_embeddings = true;
  bool scene_embeddings = true;
  bool entity_crop_embeddings = true;
  bool face_capture = false;
  bool voice_embeddings = true;

  bool operator==(const CapabilitySwitches&) const = default;
};

inline constexpr std::string_view kCapabilitySwitchOn = "on";
inline constexpr std::string_view kCapabilitySwitchOff = "off";

struct CapabilitySwitchField {
  // The CLI option, for example "--scene-embeddings".
  std::string_view flag;
  // The wire and digest name, for example "scene_embeddings".
  std::string_view name;
  std::string_view help;
  bool CapabilitySwitches::*member;
};

// Every switch, in wire-name order.
[[nodiscard]] std::span<const CapabilitySwitchField> capability_switch_fields();

// {"<name>":"on"|"off", ...} with every switch.
[[nodiscard]] nlohmann::json capability_switches_to_json(const CapabilitySwitches& switches);

// Throws std::invalid_argument naming the member when a switch is missing,
// unknown, or not "on" or "off".
[[nodiscard]] CapabilitySwitches capability_switches_from_json(const nlohmann::json& value);

}  // namespace svp::builder
