#pragma once

#include "svp/audio/asr_chunk_planner.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace svp::audio {

struct AsrChunkContextPlan {
  std::int64_t slice_start_us = 0;
  std::int64_t slice_end_us = 0;
  std::int64_t nominal_start_offset_us = 0;
};

[[nodiscard]] AsrChunkContextPlan plan_asr_chunk_context(
    const AsrChunkPlan& chunk);

// Removes the decoded words that have no time of their own at the end of a
// chunk's decode, and returns how many. `words` are in decoded order with the
// decoder's own times.
//
// A chunk usually ends mid-sentence. The decoder then tends to finish the
// sentence by itself, and times everything it has no audio left for at the
// instant its last timed word starts. A word really spoken at the cut can
// collapse there too, and nothing in this decode tells the two apart, so none
// of them enters the transcript. Words that collapse anywhere else have later
// speech behind them and are kept.
[[nodiscard]] std::size_t drop_words_collapsed_at_chunk_end(
    std::vector<AsrWord>& words);

[[nodiscard]] std::vector<AsrWord> retain_nominal_chunk_words(
    const std::vector<AsrWord>& decoded_words,
    const AsrChunkContextPlan& context,
    const AsrChunkPlan& chunk,
    std::int64_t chunk_ordinal);

}  // namespace svp::audio
