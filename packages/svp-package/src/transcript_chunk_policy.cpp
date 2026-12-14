#include "svp/package/transcript_chunk_policy.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace svp::package {
namespace {

using Kind = TranscriptChunkPolicyError::Kind;

[[noreturn]] void fail(Kind kind, const std::string& message) {
  throw TranscriptChunkPolicyError(kind, message);
}

// A lexical unit: the contiguous records [first, last] of one owner.
struct Unit {
  std::size_t first = 0;
  std::size_t last = 0;
};

const std::string& owner_of(const TranscriptChunkWord& word) {
  return word.attached_to_word_id.has_value() ? *word.attached_to_word_id : word.id;
}

void check_records(std::span<const TranscriptChunkWord> words) {
  std::map<std::string, const TranscriptChunkWord*, std::less<>> by_id;
  for (std::size_t index = 0; index < words.size(); ++index) {
    const TranscriptChunkWord& word = words[index];
    const std::string where = "word record " + std::to_string(index);
    if (word.id.empty()) fail(Kind::malformed_word, where + " has no id");
    if (word.text.empty()) fail(Kind::malformed_word, word.id + " has no text");
    if (word.start_us < 0 || word.end_us < word.start_us) {
      fail(Kind::malformed_word, word.id + " has an invalid time range");
    }
    if (word.end_us == word.start_us && !word.attached_to_word_id.has_value()) {
      fail(Kind::malformed_word, word.id + " is a zero-duration word that is not attached");
    }
    if (index > 0 && word.start_us < words[index - 1].start_us) {
      fail(Kind::malformed_word, word.id + " starts before the record preceding it");
    }
    if (!by_id.emplace(word.id, &word).second) {
      fail(Kind::malformed_word, word.id + " repeats");
    }
  }
  for (const TranscriptChunkWord& word : words) {
    if (!word.attached_to_word_id.has_value()) continue;
    const auto owner = by_id.find(*word.attached_to_word_id);
    if (owner == by_id.end()) {
      fail(Kind::dangling_attachment,
           word.id + " is attached to missing word " + *word.attached_to_word_id);
    }
    if (owner->second->attached_to_word_id.has_value()) {
      fail(Kind::malformed_word, word.id + " is attached to " + owner->second->id +
                                     ", which is itself attached");
    }
    // Both point into `words`, so their order is their stream order.
    if (owner->second > &word) {
      fail(Kind::malformed_word,
           word.id + " is attached to " + owner->second->id + ", which follows it");
    }
  }
}

// The part of a boundary word ID after kTranscriptWordIdPrefix.
std::string_view boundary_suffix(const std::string& word_id) {
  const auto is_lower_alnum = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
  };
  const std::string_view id = word_id;
  if (!id.starts_with(kTranscriptWordIdPrefix) || id.size() == kTranscriptWordIdPrefix.size() ||
      !std::all_of(id.begin() + static_cast<std::ptrdiff_t>(kTranscriptWordIdPrefix.size()),
                   id.end(), is_lower_alnum)) {
    fail(Kind::malformed_word, word_id + " cannot bound a chunk: its ID is not " +
                                   std::string(kTranscriptWordIdPrefix) +
                                   " followed by lowercase letters and digits");
  }
  return id.substr(kTranscriptWordIdPrefix.size());
}

std::vector<Unit> lexical_units(std::span<const TranscriptChunkWord> words) {
  std::vector<Unit> units;
  std::set<std::string_view> finished_owners;
  for (std::size_t index = 0; index < words.size(); ++index) {
    const std::string& owner = owner_of(words[index]);
    if (!units.empty() && owner_of(words[units.back().first]) == owner) {
      units.back().last = index;
      continue;
    }
    if (!units.empty()) {
      finished_owners.insert(owner_of(words[units.back().first]));
    }
    if (finished_owners.contains(owner)) {
      fail(Kind::split_unit, "the records of " + owner + " are not contiguous");
    }
    units.push_back({index, index});
  }
  return units;
}

}  // namespace

std::vector<TranscriptChunk> plan_transcript_chunks(std::string_view asr_status,
                                                    std::span<const TranscriptChunkWord> words) {
  if (asr_status != kTranscriptCompletedAsrStatus) {
    fail(Kind::transcript_not_completed,
         "transcript asr_status is '" + std::string(asr_status) + "', not completed");
  }
  check_records(words);
  const std::vector<Unit> units = lexical_units(words);

  std::vector<TranscriptChunk> chunks;
  for (std::size_t start = 0; start < units.size(); start += kTranscriptChunkStrideWords) {
    const std::size_t end = std::min(start + kTranscriptChunkTargetWords, units.size());
    TranscriptChunk chunk;
    chunk.first_record = units[start].first;
    chunk.last_record = units[end - 1].last;
    // A unit starts with its owner, since attachments follow their owners.
    chunk.first_word_id = words[units[start].first].id;
    chunk.last_word_id = words[units[end - 1].first].id;
    chunk.id = std::string(kTranscriptChunkIdPrefix) +
               std::string(boundary_suffix(chunk.first_word_id)) + "_" +
               std::string(boundary_suffix(chunk.last_word_id));
    chunk.word_count = end - start;
    chunk.start_us = words[chunk.first_record].start_us;
    chunk.end_us = words[chunk.first_record].end_us;
    for (std::size_t record = chunk.first_record; record <= chunk.last_record; ++record) {
      chunk.start_us = std::min(chunk.start_us, words[record].start_us);
      chunk.end_us = std::max(chunk.end_us, words[record].end_us);
    }
    chunks.push_back(std::move(chunk));
    if (end == units.size()) {
      break;  // every unit is covered
    }
  }
  return chunks;
}

std::string render_transcript_chunk_text(std::span<const TranscriptChunkWord> words,
                                         const TranscriptChunk& chunk) {
  std::string text;
  for (std::size_t record = chunk.first_record; record <= chunk.last_record; ++record) {
    const bool starts_unit = record == chunk.first_record ||
                             owner_of(words[record]) != owner_of(words[record - 1]);
    if (starts_unit && record != chunk.first_record) {
      text.push_back(' ');
    }
    text += words[record].text;
  }
  return text;
}

std::vector<TranscriptChunkWord> transcript_chunk_words_from_records(
    std::span<const nlohmann::json> records) {
  std::vector<TranscriptChunkWord> words;
  words.reserve(records.size());
  for (std::size_t index = 0; index < records.size(); ++index) {
    const nlohmann::json& record = records[index];
    const auto field = [&](const char* key) -> const nlohmann::json& {
      const auto found = record.find(key);
      if (found == record.end()) {
        fail(Kind::malformed_word,
             "word record " + std::to_string(index) + " has no " + std::string(key));
      }
      return *found;
    };
    try {
      TranscriptChunkWord word;
      word.id = field("id").get<std::string>();
      word.text = field("text").get<std::string>();
      word.start_us = field("start_us").get<std::int64_t>();
      word.end_us = field("end_us").get<std::int64_t>();
      if (const auto attached = record.find("attached_to_word_id"); attached != record.end()) {
        word.attached_to_word_id = attached->get<std::string>();
      }
      words.push_back(std::move(word));
    } catch (const nlohmann::json::exception&) {
      fail(Kind::malformed_word,
           "word record " + std::to_string(index) + " has a field of the wrong type");
    }
  }
  return words;
}

}  // namespace svp::package
