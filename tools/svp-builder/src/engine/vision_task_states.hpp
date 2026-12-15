#pragma once

// State names of the vision lane tasks, shared by the vision tasks that
// produce them and the package tasks that join them (entities, and the
// package embedding join for the produced embeddings).

namespace svp::builder::engine::vision_state {

inline constexpr const char* kCanonicalFramesIndex = "canonical_frames_index";
inline constexpr const char* kCanonicalFramePixels = "canonical_frame_pixels";
inline constexpr const char* kDepth = "vision_depth";
inline constexpr const char* kOcr = "vision_ocr";
inline constexpr const char* kTextEmbeddings = "vision_text_embeddings";
// The embedding.text task's produced vectors (produced_embeddings_codec.hpp).
inline constexpr const char* kProducedEmbeddings = "vision_produced_embeddings";
inline constexpr const char* kProducedEmbeddingVectors = "vision_produced_embedding_vectors";
inline constexpr const char* kTracking = "vision_tracking";

}  // namespace svp::builder::engine::vision_state
