#pragma once

// Recognizes the records the face layer declares among the package's
// entities, tracks and processors (RC2 §13.2, §13.3, §18.4).

#include <nlohmann/json.hpp>

#include <string_view>

namespace svp::validation::face_capture {

// Whether `id` has the form of a face entity or track ID: the layer's
// prefix and a number, canonical or not.
[[nodiscard]] bool is_face_entity_id(std::string_view id);
[[nodiscard]] bool is_face_track_id(std::string_view id);

// Whether an entity_tracks.jsonl record is a declared face track: by its ID,
// or because it says face detections are its evidence.
[[nodiscard]] bool is_face_track(const nlohmann::json& track);

}  // namespace svp::validation::face_capture
