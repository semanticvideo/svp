#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// The scene transcript window of RC2 §16.2.6 item 1, shared by the builder,
// which embeds each window, and the validator, which recomputes which scenes
// require a scene_transcript_window embedding.
//
// A scene's window holds every unit (an unattached word record and the
// records attached to it, transcript_chunk_policy.hpp) whose owning word
// starts in the half-open scene interval [start_us, end_us). A word that
// straddles a boundary belongs to the scene where it starts. The window is
// rendered with the transcript chunk rendering (RC2 §16.2.5 item 6). A
// window with no record whose observed text is nonempty requires no text
// embedding.
//
// The word stream is checked with the chunk policy first, so a transcript
// that is not completed or a malformed stream is a TranscriptChunkPolicyError,
// never an empty window. Because the stream is in canonical start order and a
// unit's records are contiguous, a scene's window is one contiguous run of
// records.

#include "svp/package/transcript_chunk_policy.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

// Names the rule above that assigns words to a scene, in the scene unit's
// processor record and the build's embedding identity. A changed rule takes a
// new name.
inline constexpr std::string_view kSceneTranscriptWindowPolicyId =
    "owning_word_start_in_half_open_scene_interval";

struct SceneInterval {
  std::string id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

struct SceneTranscriptWindow {
  std::string scene_id;
  // First and last record of the window in the word stream, as the chunk
  // rendering reads them; nullopt for a window with no records.
  std::optional<TranscriptChunk> records;
  // Some record of the window has nonempty observed text: the scene requires
  // a scene_transcript_window embedding.
  bool has_text = false;
};

// One window per scene, in scene order. Throws TranscriptChunkPolicyError
// when the transcript is not completed or its word stream is malformed.
[[nodiscard]] inline std::vector<SceneTranscriptWindow> plan_scene_transcript_windows(
    std::string_view asr_status, std::span<const TranscriptChunkWord> words,
    std::span<const SceneInterval> scenes) {
  (void)plan_transcript_chunks(asr_status, words);

  // Each record's unit start: its own start for an unattached word, its
  // owner's for an attached record, which follows its owner in the stream.
  std::vector<std::int64_t> unit_start(words.size());
  for (std::size_t index = 0; index < words.size(); ++index) {
    unit_start[index] = words[index].attached_to_word_id.has_value() && index > 0
                            ? unit_start[index - 1]
                            : words[index].start_us;
  }

  std::vector<SceneTranscriptWindow> windows;
  windows.reserve(scenes.size());
  for (const SceneInterval& scene : scenes) {
    SceneTranscriptWindow window{.scene_id = scene.id};
    for (std::size_t index = 0; index < words.size(); ++index) {
      if (unit_start[index] < scene.start_us || unit_start[index] >= scene.end_us) {
        continue;
      }
      if (!window.records.has_value()) {
        window.records = TranscriptChunk{.first_record = index, .last_record = index};
      }
      window.records->last_record = index;
      window.has_text = window.has_text || !words[index].text.empty();
    }
    windows.push_back(std::move(window));
  }
  return windows;
}

// The window's embedded text, before the search_document prefix: the chunk
// rendering of its records. Empty for a window with no records.
[[nodiscard]] inline std::string render_scene_transcript_window(
    std::span<const TranscriptChunkWord> words, const SceneTranscriptWindow& window) {
  return window.records.has_value() ? render_transcript_chunk_text(words, *window.records)
                                    : std::string();
}

}  // namespace svp::package
