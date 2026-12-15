#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include "svp/media/canonical_timing.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using svp::package::kTranscriptChunkOverlapWords;
using svp::package::kTranscriptChunkStrideWords;
using svp::package::kTranscriptChunkTargetWords;
using svp::package::TranscriptChunk;
using svp::package::TranscriptChunkPolicyError;
using svp::package::TranscriptChunkWord;

namespace {

constexpr std::string_view kCompleted = svp::package::kTranscriptCompletedAsrStatus;
// Word ordinals start past the six digits the transcript writer pads to, so
// IDs of different widths share one stream.
constexpr std::size_t kFirstOrdinal = 999990;
constexpr std::int64_t kWordDurationUs = 300000;

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

std::string word_id(std::size_t ordinal) { return "word_" + std::to_string(ordinal); }

struct Transcript {
  std::vector<TranscriptChunkWord> words;
  // Position of each unit's records in `words`.
  std::vector<std::vector<std::size_t>> units;
};

// `unit_count` lexical units. A unit whose index is a multiple of
// `trailing_every` gets an attached record after its owner (0 disables).
Transcript make_transcript(std::size_t unit_count, std::size_t trailing_every = 0) {
  Transcript transcript;
  std::size_t ordinal = kFirstOrdinal;
  for (std::size_t unit = 0; unit < unit_count; ++unit) {
    const auto start = static_cast<std::int64_t>(unit) * kWordDurationUs;
    std::vector<std::size_t> members;
    const std::string owner = word_id(ordinal);
    members.push_back(transcript.words.size());
    transcript.words.push_back(
        {word_id(ordinal++), "w" + std::to_string(unit), start, start + kWordDurationUs, {}});
    if (trailing_every != 0 && unit % trailing_every == 0) {
      members.push_back(transcript.words.size());
      transcript.words.push_back({word_id(ordinal++), ",", start + kWordDurationUs,
                                  start + kWordDurationUs, owner});
    }
    transcript.units.push_back(std::move(members));
  }
  return transcript;
}

std::size_t expected_chunk_count(std::size_t units) {
  if (units == 0) return 0;
  if (units <= kTranscriptChunkTargetWords) return 1;
  return 1 + (units - kTranscriptChunkTargetWords + kTranscriptChunkStrideWords - 1) /
                 kTranscriptChunkStrideWords;
}

// Unit index of each record.
std::vector<std::size_t> unit_of_records(const Transcript& transcript) {
  std::vector<std::size_t> unit_of(transcript.words.size());
  for (std::size_t unit = 0; unit < transcript.units.size(); ++unit) {
    for (const std::size_t record : transcript.units[unit]) unit_of[record] = unit;
  }
  return unit_of;
}

void check_windows(const Transcript& transcript, const std::vector<TranscriptChunk>& chunks) {
  const std::size_t unit_count = transcript.units.size();
  require(chunks.size() == expected_chunk_count(unit_count),
          "chunk count for " + std::to_string(unit_count) + " units");
  const std::vector<std::size_t> unit_of = unit_of_records(transcript);
  std::vector<std::size_t> coverage(unit_count, 0);
  std::set<std::string> ids;
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    const TranscriptChunk& chunk = chunks[index];
    const std::size_t first_unit = unit_of[chunk.first_record];
    const std::size_t last_unit = unit_of[chunk.last_record];
    require(first_unit == index * kTranscriptChunkStrideWords, "windows advance by the stride");
    require(chunk.first_record == transcript.units[first_unit].front() &&
                chunk.last_record == transcript.units[last_unit].back(),
            "a chunk holds whole units, attached records included");
    require(chunk.word_count == last_unit - first_unit + 1, "word_count counts lexical units");
    require(index + 1 == chunks.size() ? chunk.word_count <= kTranscriptChunkTargetWords
                                       : chunk.word_count == kTranscriptChunkTargetWords,
            "every chunk but the last is full");
    require(chunk.first_word_id == transcript.words[transcript.units[first_unit].front()].id &&
                chunk.last_word_id == transcript.words[transcript.units[last_unit].front()].id,
            "boundary word IDs are the boundary units' owners");
    const std::size_t word_prefix = svp::package::kTranscriptWordIdPrefix.size();
    require(chunk.id == std::string(svp::package::kTranscriptChunkIdPrefix) +
                            chunk.first_word_id.substr(word_prefix) + "_" +
                            chunk.last_word_id.substr(word_prefix),
            "the chunk ID follows the boundary-word grammar");
    require(ids.insert(chunk.id).second, "chunk IDs are unique");
    for (std::size_t unit = first_unit; unit <= last_unit; ++unit) ++coverage[unit];
    if (index > 0) {
      const std::size_t previous_last = unit_of[chunks[index - 1].last_record];
      require(previous_last + 1 - first_unit == kTranscriptChunkOverlapWords,
              "consecutive chunks share exactly the overlap");
      require(last_unit > previous_last, "every chunk adds coverage");
    }
  }
  require(std::all_of(coverage.begin(), coverage.end(), [](std::size_t n) { return n >= 1; }),
          "every unit is covered");
}

void test_window_boundaries() {
  const std::size_t target = kTranscriptChunkTargetWords;
  const std::size_t stride = kTranscriptChunkStrideWords;
  const std::size_t overlap = kTranscriptChunkOverlapWords;
  for (const std::size_t units :
       {std::size_t{0}, std::size_t{1}, overlap - 1, overlap, overlap + 1, stride - 1, stride,
        stride + 1, target - 1, target, target + 1, target + stride - 1, target + stride,
        target + stride + 1, target + 3 * stride + 7}) {
    for (const std::size_t trailing : {std::size_t{0}, std::size_t{1}, std::size_t{3}}) {
      const Transcript transcript = make_transcript(units, trailing);
      check_windows(transcript, svp::package::plan_transcript_chunks(kCompleted, transcript.words));
    }
  }
  std::cout << "window boundaries: PASS\n";
}

void test_attachments_follow_owners() {
  // Attachments change records, never windows.
  const std::size_t units = kTranscriptChunkTargetWords + kTranscriptChunkStrideWords / 2;
  const Transcript bare = make_transcript(units);
  const Transcript attached = make_transcript(units, 2);
  const auto bare_chunks = svp::package::plan_transcript_chunks(kCompleted, bare.words);
  const auto attached_chunks = svp::package::plan_transcript_chunks(kCompleted, attached.words);
  require(bare_chunks.size() == attached_chunks.size(), "attachments consume no slot");
  for (std::size_t index = 0; index < bare_chunks.size(); ++index) {
    require(bare_chunks[index].word_count == attached_chunks[index].word_count,
            "attachments are not counted");
  }

  // A unit in the overlap brings its attachments into both chunks.
  const std::vector<std::size_t> unit_of = unit_of_records(attached);
  const std::size_t shared_unit = kTranscriptChunkStrideWords;
  for (const TranscriptChunk& chunk : attached_chunks) {
    for (const std::size_t record : attached.units[shared_unit]) {
      require(record >= chunk.first_record && record <= chunk.last_record,
              "an overlap unit's attached records are in both chunks");
    }
    require(unit_of[chunk.first_record] <= shared_unit, "the shared unit starts each chunk's range");
  }

  // Rendering: units joined by one space, attached records concatenated.
  const Transcript small = make_transcript(4, 2);
  const auto small_chunks = svp::package::plan_transcript_chunks(kCompleted, small.words);
  require(small_chunks.size() == 1, "a short transcript is one chunk");
  std::string expected;
  for (std::size_t unit = 0; unit < small.units.size(); ++unit) {
    if (unit > 0) expected += ' ';
    for (const std::size_t record : small.units[unit]) expected += small.words[record].text;
  }
  require(svp::package::render_transcript_chunk_text(small.words, small_chunks.front()) == expected,
          "the renderer joins units by one space and attachments directly");
  std::cout << "attachments follow owners: PASS\n";
}

void test_tied_timestamps_and_time_range() {
  // Several records start together; source order is kept and an overlapping
  // record extends the range past the last record's end.
  std::vector<TranscriptChunkWord> words{
      {"word_b", "b", 100, 400, {}},
      {"word_a", "a", 100, 200, {}},
      {"word_c", "c", 100, 900, {}},
      {"word_d", "d", 150, 300, {}},
  };
  const auto chunks = svp::package::plan_transcript_chunks(kCompleted, words);
  require(chunks.size() == 1 && chunks.front().first_word_id == "word_b" &&
              chunks.front().last_word_id == "word_d" && chunks.front().id == "chunk_b_d",
          "tied starts keep source order");
  require(chunks.front().start_us == 100 && chunks.front().end_us == 900,
          "the range is the minimum start and maximum end of every record");
  require(svp::package::render_transcript_chunk_text(words, chunks.front()) == "b a c d",
          "tied records render in source order");

  // Overlapping speakers in one window still give a range over all records.
  const Transcript transcript = make_transcript(kTranscriptChunkTargetWords + 1);
  std::vector<TranscriptChunkWord> overlapped = transcript.words;
  overlapped[10].end_us = overlapped.back().end_us + kWordDurationUs;
  const auto overlapped_chunks = svp::package::plan_transcript_chunks(kCompleted, overlapped);
  require(overlapped_chunks.front().end_us == overlapped[10].end_us,
          "an overlapping word extends the chunk's end");
  std::cout << "tied timestamps and time range: PASS\n";
}

TranscriptChunkPolicyError::Kind rejection(std::string_view status,
                                           const std::vector<TranscriptChunkWord>& words) {
  try {
    (void)svp::package::plan_transcript_chunks(status, words);
  } catch (const TranscriptChunkPolicyError& error) {
    return error.kind();
  }
  throw std::runtime_error("the policy accepted input it must reject");
}

void test_rejections() {
  using Kind = TranscriptChunkPolicyError::Kind;
  const Transcript transcript = make_transcript(6, 2);
  const std::vector<TranscriptChunkWord>& good = transcript.words;
  require(svp::package::plan_transcript_chunks(kCompleted, {}).empty(),
          "a completed empty transcript has zero chunks");
  for (const std::string_view status : {"blocked", "planned", ""}) {
    require(rejection(status, {}) == Kind::transcript_not_completed,
            "an uncompleted transcript is a failure even when empty");
    require(rejection(status, good) == Kind::transcript_not_completed,
            "an uncompleted transcript is a failure");
  }

  auto mutated = [&](auto change) {
    std::vector<TranscriptChunkWord> words = good;
    change(words);
    return words;
  };
  require(rejection(kCompleted, mutated([](auto& w) { w[1].attached_to_word_id = "word_missing"; })) ==
              Kind::dangling_attachment,
          "a dangling attachment is rejected");
  require(rejection(kCompleted, mutated([](auto& w) {
            // The second unit's owner attaches to the first unit's attachment.
            w[3].attached_to_word_id = w[1].id;
          })) == Kind::malformed_word,
          "an attachment to an attached record is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[5].attached_to_word_id = w[0].id; })) ==
              Kind::split_unit,
          "an attachment separated from its owner is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].attached_to_word_id = w[3].id; })) ==
              Kind::malformed_word,
          "an attachment before its owner is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w.back().id = "term_999998"; })) ==
              Kind::malformed_word,
          "a boundary word ID without the word prefix is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w.back().id = "word_X8"; })) ==
              Kind::malformed_word,
          "a boundary word ID with an uppercase suffix is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w.back().id = "word_"; })) ==
              Kind::malformed_word,
          "a boundary word ID with an empty suffix is rejected");
  require(!svp::package::plan_transcript_chunks(kCompleted,
                                                mutated([](auto& w) { w[5].id = "word_X5"; }))
               .empty(),
          "a word that bounds no chunk keeps any ID");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].id = w[0].id; })) == Kind::malformed_word,
          "a repeated ID is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].id.clear(); })) == Kind::malformed_word,
          "a missing ID is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].text.clear(); })) == Kind::malformed_word,
          "a missing text is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].end_us = w[2].start_us - 1; })) ==
              Kind::malformed_word,
          "an inverted time range is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { w[2].end_us = w[2].start_us; })) ==
              Kind::malformed_word,
          "a zero-duration unattached word is rejected");
  require(rejection(kCompleted, mutated([](auto& w) { std::swap(w[0], w[2]); })) ==
              Kind::malformed_word,
          "records out of canonical start order are rejected");
  std::cout << "rejections: PASS\n";
}

void test_records_from_json() {
  const std::vector<nlohmann::json> records{
      {{"id", "word_000001"}, {"text", "Hi"}, {"start_us", 0}, {"end_us", 100},
       {"speaker_id", "speaker_0001"}, {"language", "ignored"}},
      {{"id", "word_000002"}, {"text", "!"}, {"start_us", 100}, {"end_us", 100},
       {"attached_to_word_id", "word_000001"}},
  };
  const auto words = svp::package::transcript_chunk_words_from_records(records);
  require(words.size() == 2 && words[1].attached_to_word_id == "word_000001" &&
              words[0].text == "Hi" && words[0].end_us == 100,
          "the policy fields are read");
  const auto chunks = svp::package::plan_transcript_chunks(kCompleted, words);
  require(svp::package::render_transcript_chunk_text(words, chunks.front()) == "Hi!",
          "attached punctuation renders directly after its owner");

  for (const char* missing : {"id", "text", "start_us", "end_us"}) {
    nlohmann::json broken = records[0];
    broken.erase(missing);
    bool rejected = false;
    try {
      (void)svp::package::transcript_chunk_words_from_records(std::vector{broken});
    } catch (const TranscriptChunkPolicyError& error) {
      rejected = error.kind() == TranscriptChunkPolicyError::Kind::malformed_word;
    }
    require(rejected, std::string("a record without ") + missing + " is rejected");
  }
  nlohmann::json wrong_type = records[0];
  wrong_type["start_us"] = "0";
  bool rejected = false;
  try {
    (void)svp::package::transcript_chunk_words_from_records(std::vector{wrong_type});
  } catch (const TranscriptChunkPolicyError&) {
    rejected = true;
  }
  require(rejected, "a field of the wrong type is rejected");
  std::cout << "records from json: PASS\n";
}

void test_chunk_records() {
  const Transcript transcript = make_transcript(kTranscriptChunkTargetWords + 5, 4);
  const auto chunks = svp::package::plan_transcript_chunks(kCompleted, transcript.words);
  const fs::path staging =
      fs::temp_directory_path() / ("svp-chunk-records-" + std::to_string(std::random_device{}()));
  fs::remove_all(staging);
  svp::package::write_transcript_chunk_records(staging, chunks);
  std::ifstream in(staging / svp::package::kTranscriptChunksPath);
  std::string line;
  std::size_t index = 0;
  while (std::getline(in, line)) {
    const nlohmann::json record = nlohmann::json::parse(line);
    const TranscriptChunk& chunk = chunks.at(index++);
    require(record.at("id") == chunk.id && record.at("first_word_id") == chunk.first_word_id &&
                record.at("last_word_id") == chunk.last_word_id &&
                record.at("word_count") == chunk.word_count && record.at("start_us") == chunk.start_us &&
                record.at("end_us") == chunk.end_us,
            "the record carries the chunk");
    require(record.at("start_sec") == svp::media::microseconds_to_seconds_string(chunk.start_us) &&
                record.at("end_sec") == svp::media::microseconds_to_seconds_string(chunk.end_us),
            "the second strings derive from the microsecond values");
    require(record.at("embedding_ref") == "embed_" + chunk.id &&
                record.at("embedding_ref") == svp::package::transcript_chunk_embedding_id(chunk),
            "embedding_ref names the chunk's embedding");
    require(record.at("chunk_policy_id") == svp::package::kTranscriptChunkPolicyId,
            "the record names its chunk policy");
    require(record.size() == 10, "the record has exactly the chunk fields");
  }
  require(index == chunks.size(), "one record per chunk");

  svp::package::write_transcript_chunk_records(staging, {});
  require(fs::file_size(staging / svp::package::kTranscriptChunksPath) == 0,
          "zero chunks write an empty file");
  fs::remove_all(staging);
  std::cout << "chunk records: PASS\n";
}

}  // namespace

int main() {
  try {
    test_window_boundaries();
    test_attachments_follow_owners();
    test_tied_timestamps_and_time_range();
    test_rejections();
    test_records_from_json();
    test_chunk_records();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
