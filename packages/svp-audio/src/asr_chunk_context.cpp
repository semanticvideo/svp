#include "svp/audio/asr_chunk_context.hpp"

#include <algorithm>

namespace svp::audio {

AsrChunkContextPlan plan_asr_chunk_context(const AsrChunkPlan& chunk) {
  const std::int64_t context_before_us =
      std::min(chunk.overlap_before_us, chunk.source_start_us);
  return {
      chunk.source_start_us - context_before_us,
      chunk.source_end_us,
      context_before_us,
  };
}

std::size_t drop_words_collapsed_at_chunk_end(std::vector<AsrWord>& words) {
  // A word has time of its own unless its interval is empty or its successor
  // starts at the same instant. A successor that starts earlier is out of
  // order, which takes no time away.
  const auto is_timed = [&](std::size_t i) {
    return words[i].end_us > words[i].start_us &&
           (i + 1 == words.size() || words[i + 1].start_us != words[i].start_us);
  };
  std::size_t last = words.size();
  while (last > 0 && !is_timed(last - 1)) --last;
  // words[last - 1] is the last timed word; everything after it collapsed at
  // the end, and so did the words just before it that share its start.
  std::size_t first_collapsed = last;
  if (last > 0) {
    first_collapsed = last - 1;
    while (first_collapsed > 0 && !is_timed(first_collapsed - 1) &&
           words[first_collapsed - 1].start_us == words[last - 1].start_us) {
      --first_collapsed;
    }
  }
  const std::size_t decoded = words.size();
  words.erase(words.begin() + static_cast<std::ptrdiff_t>(last), words.end());
  if (last > 0) {
    words.erase(words.begin() + static_cast<std::ptrdiff_t>(first_collapsed),
                words.begin() + static_cast<std::ptrdiff_t>(last - 1));
  }
  return decoded - words.size();
}

std::vector<AsrWord> retain_nominal_chunk_words(
    const std::vector<AsrWord>& decoded_words,
    const AsrChunkContextPlan& context,
    const AsrChunkPlan& chunk,
    std::int64_t chunk_ordinal) {
  const std::int64_t nominal_duration_us =
      chunk.source_end_us - chunk.source_start_us;
  const std::int64_t nominal_end_us =
      context.nominal_start_offset_us + nominal_duration_us;

  std::vector<AsrWord> retained;
  for (const AsrWord& word : decoded_words) {
    const std::int64_t center_us =
        word.start_us + (word.end_us - word.start_us) / 2;
    if (center_us < context.nominal_start_offset_us ||
        center_us >= nominal_end_us) {
      continue;
    }

    AsrWord adjusted = word;
    adjusted.start_us = std::max<std::int64_t>(
        0, word.start_us - context.nominal_start_offset_us);
    adjusted.end_us = std::min(
        nominal_duration_us, word.end_us - context.nominal_start_offset_us);
    adjusted.chunk_ordinal = chunk_ordinal;
    if (adjusted.end_us > adjusted.start_us) {
      retained.push_back(std::move(adjusted));
    }
  }
  return retained;
}

}  // namespace svp::audio
