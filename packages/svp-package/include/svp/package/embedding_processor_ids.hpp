#pragma once

// The processor IDs the reference builder gives its transcript chunk and
// entity crop embedding records in provenance/processors.jsonl: the one owner
// of the IDs the builder writes and the validator looks for. The scene
// record's ID and own field are in scene_embedding_provenance.hpp.
//
// RC2 §18.1 requires the record of every processor but fixes no processor ID,
// so a package whose records carry other IDs is conforming.

#include <string_view>

namespace svp::package {

inline constexpr std::string_view kTranscriptChunkEmbeddingProcessorId =
    "proc_transcript_chunk_embedding_0001";
inline constexpr std::string_view kEntityPrimaryCropEmbeddingProcessorId =
    "proc_entity_primary_crop_embedding_0001";

}  // namespace svp::package
