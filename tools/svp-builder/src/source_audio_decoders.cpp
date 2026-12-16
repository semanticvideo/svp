#include "source_audio_decoders.hpp"

#include "svp/media/audio_decoder_availability.hpp"

#include <iostream>
#include <string>

namespace svp::builder {

void resolve_source_audio_decoders(svp::media::MediaProbe& probe,
                                   const BuildPipelineOptions& options,
                                   BuildProgressSink& sink) {
  svp::media::resolve_audio_decoders(probe, options.ffmpeg_path);
  for (const svp::media::AudioStreamProbe& stream : probe.audio_streams) {
    if (stream.has_decoder) {
      continue;
    }
    const std::string warning =
        "FFmpeg has no decoder for audio stream " + svp::media::describe_audio_stream(stream) +
        ": the package records the stream but does not analyse its audio";
    sink.emit(make_warning(ProgressStageId::media_probe, warning));
    if (!options.quiet) {
      std::cerr << "svp-builder: warning: " << warning << "\n";
    }
  }
}

}  // namespace svp::builder
