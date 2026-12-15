#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// Applies the owning references of committed scene_transcript_window and
// scene_visual vectors to their scenes (RC2 §16.2.3 rule 6, §16.2.6): a
// scene's text_embedding_ref names its scene_transcript_window row and its
// visual_embedding_ref its scene_visual row. A scene whose window has no
// observed text has no text row and gets no text_embedding_ref. The package
// embedding join calls it once every vector is committed.
//
// Both references of every scene are set in one rewrite of
// timeline/scenes.jsonl through the shared embedding_reference_writer.hpp,
// which replaces the file through a renamed temporary: a failure leaves the
// file exactly as it was, so no scene is left with a partial set of
// references. Record IDs are deterministic, so applying the same committed
// rows again (a retried join) writes the same references.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>
#include <string_view>

namespace svp::package {

// The owner records the scene references are written to.
inline constexpr std::string_view kSceneRecordsEntry = "timeline/scenes.jsonl";

// `committed` holds every vector the join committed, of every category; rows
// of other kinds are ignored. Throws EmbeddingReferenceError
// (embedding_reference_writer.hpp), leaving the scenes unchanged, when a
// scene row names no scene or the file cannot be rewritten.
void apply_scene_embedding_references(const std::filesystem::path& staging_dir,
                                      std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
