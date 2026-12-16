#pragma once

#include "svp/audio/asr_execution_boundary.hpp"
#include "svp/audio/transcript_records.hpp"

namespace svp::audio::transcript_writer_internal {

// The transcript language of `boundary`, the only place it is decided. Throws
// std::logic_error for a completed transcript without words whose speech
// regions were not detected: nothing then says whether anyone spoke.
LanguageSummary transcript_language(const AsrExecutionBoundary& boundary);

// Whether the analysed audio has no linguistic content: the transcript
// completed, has no words, and no speech region was found (RC2 §11.2). Such a
// transcript has no speakers either. Throws as transcript_language does.
bool has_no_linguistic_content(const AsrExecutionBoundary& boundary);

}  // namespace svp::audio::transcript_writer_internal
