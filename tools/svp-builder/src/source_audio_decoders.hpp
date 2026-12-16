#pragma once

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/media/media_probe.hpp"

namespace svp::builder {

// Settles which audio streams the build's FFmpeg has a decoder for, before
// anything is planned from the probe, and warns about each one it has none
// for. Throws when that can't be settled or no audio stream has a decoder.
void resolve_source_audio_decoders(svp::media::MediaProbe& probe,
                                   const BuildPipelineOptions& options,
                                   BuildProgressSink& sink);

}  // namespace svp::builder
