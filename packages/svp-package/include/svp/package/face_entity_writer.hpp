#pragma once

// The entity and track of every face appearance (RC2 §13.5.1 rules 1 and 8).

#include <cstddef>
#include <filesystem>

namespace svp::package {

// Appends them to entities/entities.jsonl and entities/entity_tracks.jsonl,
// from the face records in staging, and returns how many there are. Call it
// after write_entity_artifacts (entity_writer.hpp): that decides whether the
// package has tracked entities from the files it finds, and a face entity is
// not one. Without face files it changes nothing. Throws
// svp::vision::face_capture::FaceCaptureError when a file cannot be read or
// written.
std::size_t append_face_entities(const std::filesystem::path& staging_dir);

}  // namespace svp::package
