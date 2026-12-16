// The language, speakers and speech regions a transcript reports when it has
// no words, when it did not complete, and when it has words (RC2 §11.2). The
// cases that need the Silero VAD model read it from the model cache named by
// SVP_MODEL_CACHE_DIR or SVP_MODEL_CACHE_ROOT and are skipped without one.

#include "audio_test_support.hpp"

#include "svp/audio/transcript_language.hpp"
#include "svp/audio/wav_slice.hpp"
#include "svp/audio/whisper_cpp_model.hpp"
#include "svp/audio/whisper_pcm_reader.hpp"
#include "svp/audio/wordless_speech_detection.hpp"

#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <set>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using svp::audio::AsrExecutionBoundary;
using svp::audio::AsrStatus;

constexpr std::int64_t kSecondUs = 1'000'000;
constexpr std::size_t kSampleRate = 16'000;
constexpr int kVadThreads = 1;

class TempRoot {
 public:
  explicit TempRoot(const std::string& name)
      : path_(fs::temp_directory_path() / ("svp-wordless-transcript-tests-" + name)) {
    fs::remove_all(path_);
    fs::create_directories(path_);
  }
  ~TempRoot() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  TempRoot(const TempRoot&) = delete;
  TempRoot& operator=(const TempRoot&) = delete;
  [[nodiscard]] const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

AsrExecutionBoundary completed_boundary(std::int64_t duration_us = 30 * kSecondUs) {
  AsrExecutionBoundary boundary = svp::audio::build_asr_execution_boundary(
      svp::audio::build_asr_chunk_plan(duration_us), true, true, true, true);
  boundary.asr_status = AsrStatus::ran;
  boundary.one_speaker_mode = false;
  boundary.diarization_status = "ran";
  return boundary;
}

svp::audio::SpeechRegion region(std::int64_t start_us, std::int64_t end_us) {
  return {.id = "speech_000000",
          .timing = {start_us, end_us},
          .confidence = 0.75,
          .processor_id = std::string(svp::audio::kSpeechRegionProcessorId)};
}

void add_diarized_speaker(AsrExecutionBoundary& boundary) {
  boundary.speaker_count = 1;
  boundary.speaker_segments.push_back({.id = "speakerseg_000000",
                                       .speaker_id = "speaker_0001",
                                       .timing = {kSecondUs, 2 * kSecondUs}});
}

struct Written {
  Json transcript;
  std::map<std::string, std::vector<Json>> records;
};

Written write(const AsrExecutionBoundary& boundary) {
  const TempRoot root("written");
  (void)svp::audio::write_transcript_artifacts(boundary, root.path());
  Written written;
  std::ifstream transcript(root.path() / "transcript/transcript.json");
  written.transcript = Json::parse(transcript);
  for (const char* name : {"words", "speakers", "speaker_segments", "speech_regions"}) {
    std::ifstream input(root.path() / "transcript" / (std::string(name) + ".jsonl"));
    assert(input);
    std::vector<Json>& records = written.records[name];
    for (std::string line; std::getline(input, line);) records.push_back(Json::parse(line));
  }
  return written;
}

void require_language(const Json& transcript, const svp::audio::TranscriptLanguage& expected) {
  const Json& language = transcript.at("language");
  assert(language.at("primary") == std::string(expected.primary));
  assert(language.at("mode") == std::string(expected.mode));
  assert(language.at("detected") == Json::array());
  assert(language.at("confidence") == 0.0);
}

void test_speech_without_words_is_undetermined() {
  AsrExecutionBoundary boundary = completed_boundary();
  boundary.speech_regions = {region(kSecondUs, 3 * kSecondUs)};
  add_diarized_speaker(boundary);
  const Written written = write(boundary);
  require_language(written.transcript, svp::audio::kUndeterminedLanguage);
  assert(written.transcript.at("asr_status") == "ran");
  assert(written.transcript.at("word_count") == 0);
  assert(written.records.at("words").empty());
  // The evidence stays in the package, and so does who spoke.
  assert(written.records.at("speech_regions").size() == 1);
  assert(written.records.at("speech_regions").front().at("start_us") == kSecondUs);
  assert(written.transcript.at("speaker_count") == 1);
  assert(written.records.at("speakers").size() == 1);
}

// Whatever diarization, a fallback or a requested single speaker says.
void test_no_speech_is_no_linguistic_content_and_has_no_speakers() {
  for (const char* diarization : {"ran", "fallback_one_speaker", "user_declared_single_speaker",
                                  "microphone_stream_assignment"}) {
    for (const bool with_speaker : {false, true}) {
      AsrExecutionBoundary boundary = completed_boundary();
      boundary.speech_regions.emplace();
      boundary.diarization_status = diarization;
      boundary.one_speaker_mode = boundary.diarization_status == "fallback_one_speaker" ||
                                  boundary.diarization_status == "user_declared_single_speaker";
      if (with_speaker) add_diarized_speaker(boundary);
      const Written written = write(boundary);
      require_language(written.transcript, svp::audio::kNoLinguisticContent);
      assert(written.transcript.at("word_count") == 0);
      assert(written.transcript.at("speaker_count") == 0);
      assert(written.transcript.at("diarization").at("status") == diarization);
      for (const auto& [name, records] : written.records) assert(records.empty());
    }
  }
}

void test_blocked_transcript_is_undetermined_whatever_was_heard() {
  for (const AsrStatus status : {AsrStatus::blocked, AsrStatus::planned}) {
    AsrExecutionBoundary boundary = completed_boundary();
    boundary.asr_status = status;
    boundary.blockers = {"the speech model failed"};
    const Written written = write(boundary);
    require_language(written.transcript, svp::audio::kUndeterminedLanguage);
    assert(written.transcript.at("asr_status") != "ran");
    assert(written.transcript.at("blockers").size() == 1);
  }
}

// A reused staging directory holds what an earlier run heard.
void test_earlier_speech_regions_are_not_kept() {
  const TempRoot root("reused");
  AsrExecutionBoundary heard = completed_boundary();
  heard.speech_regions = {region(kSecondUs, 2 * kSecondUs)};
  (void)svp::audio::write_transcript_artifacts(heard, root.path());
  const fs::path regions = root.path() / "transcript/speech_regions.jsonl";
  assert(fs::file_size(regions) > 0);
  AsrExecutionBoundary blocked = completed_boundary();
  blocked.asr_status = AsrStatus::blocked;
  (void)svp::audio::write_transcript_artifacts(blocked, root.path());
  assert(fs::file_size(regions) == 0);
}

void test_transcript_with_words_reports_the_model_language() {
  AsrExecutionBoundary boundary = completed_boundary();
  boundary.reconciled_words = {{.text = "hello", .start_us = kSecondUs, .end_us = 2 * kSecondUs}};
  boundary.reconciled_word_count = 1;
  add_diarized_speaker(boundary);
  const Written written = write(boundary);
  assert(written.transcript.at("language") ==
         Json({{"primary", "en"}, {"detected", {"en"}}, {"mode", "single"}, {"confidence", 0.0}}));
  assert(written.transcript.at("word_count") == 1);
  assert(written.records.at("speakers").size() == 1);
  assert(written.records.at("speech_regions").empty());
}

// Nothing says whether anyone spoke, so no language may be written.
void test_wordless_transcript_without_detected_speech_is_refused() {
  bool refused = false;
  try {
    (void)write(completed_boundary());
  } catch (const std::logic_error&) {
    refused = true;
  }
  assert(refused);
}

void test_regions_join_overlaps_and_end_with_the_media() {
  const auto regions = svp::audio::speech_regions_from(
      {{.timing = {5 * kSecondUs, 6 * kSecondUs}, .confidence = 0.9},
       {.timing = {kSecondUs, 3 * kSecondUs}, .confidence = 0.8},
       {.timing = {2 * kSecondUs, 4 * kSecondUs}, .confidence = 0.6},
       {.timing = {9 * kSecondUs, 12 * kSecondUs}, .confidence = 0.5},
       {.timing = {11 * kSecondUs, 12 * kSecondUs}, .confidence = 0.5}},
      10 * kSecondUs);
  assert(regions.size() == 3);
  assert(regions[0].timing.start_us == kSecondUs && regions[0].timing.end_us == 4 * kSecondUs);
  assert(std::abs(regions[0].confidence - 0.7) < 1e-9);
  assert(regions[1].timing.start_us == 5 * kSecondUs);
  assert(regions[2].timing.end_us == 10 * kSecondUs);
  std::set<std::string> ids;
  for (const auto& found : regions) ids.insert(found.id);
  assert(ids.size() == regions.size());
}

void write_analysis_audio(const fs::path& root, const std::string& ref,
                          const std::vector<std::int16_t>& samples) {
  fs::create_directories((root / ref).parent_path());
  write_pcm_s16le_mono_wav(root / ref, samples);
}

std::vector<std::int16_t> silence(std::size_t seconds) {
  return std::vector<std::int16_t>(seconds * kSampleRate, 0);
}

std::vector<std::int16_t> chord(std::size_t seconds) {
  std::vector<std::int16_t> samples(seconds * kSampleRate);
  for (std::size_t index = 0; index < samples.size(); ++index) {
    const double time = static_cast<double>(index) / static_cast<double>(kSampleRate);
    double value = 0.0;
    for (const double hertz : {220.0, 277.18, 329.63}) {
      value += std::sin(2.0 * std::numbers::pi * hertz * time);
    }
    samples[index] = static_cast<std::int16_t>(value * 4000.0);
  }
  return samples;
}

// `reason`: a part of the blocker that only this failure gives.
void require_blocked(AsrExecutionBoundary failed, const fs::path& root, const fs::path& cache,
                     const std::string& reason) {
  svp::audio::detect_speech_of_wordless_transcript(failed, root, cache, kVadThreads);
  assert(failed.asr_status == AsrStatus::blocked);
  assert(!failed.speech_regions.has_value());
  assert(failed.blockers.size() == 1);
  if (failed.blockers.front().find(reason) == std::string::npos) {
    std::cerr << "expected \"" << reason << "\", got: " << failed.blockers.front() << '\n';
    assert(false);
  }
  require_language(write(failed).transcript, svp::audio::kUndeterminedLanguage);
}

void test_detection_without_a_model_blocks_the_transcript() {
  const TempRoot root("heard");
  const AsrExecutionBoundary boundary = completed_boundary(2 * kSecondUs);
  write_analysis_audio(root.path(), boundary.input_refs.front(), silence(2));
  require_blocked(boundary, root.path(), root.path() / "cache", "not in the model cache");
}

void test_failed_detection_blocks_the_transcript(const fs::path& cache) {
  const TempRoot root("heard");
  const AsrExecutionBoundary boundary = completed_boundary(2 * kSecondUs);
  const std::string ref = boundary.input_refs.front();
  write_analysis_audio(root.path(), ref, silence(2));
  // A model file that is not one.
  const fs::path broken_cache = root.path() / "cache";
  const fs::path broken = broken_cache / boundary.vad_model_id;
  const fs::path bundle = cache / boundary.vad_model_id;
  fs::create_directories(broken);
  fs::copy_file(bundle / "model.svpmodel.json", broken / "model.svpmodel.json");
  const fs::path model = *svp::audio::find_whisper_ggml_vad_model(bundle);
  const fs::path broken_model = broken / model.lexically_relative(fs::weakly_canonical(bundle));
  fs::create_directories(broken_model.parent_path());
  std::ofstream(broken_model) << "not a model";
  require_blocked(boundary, root.path(), broken_cache, "Unable to initialize");
  // No audio to listen to, and audio no chunk of the transcript covers.
  AsrExecutionBoundary without_audio = boundary;
  without_audio.input_refs.clear();
  require_blocked(without_audio, root.path(), cache, "names no analysis audio");
  AsrExecutionBoundary without_chunks = boundary;
  without_chunks.chunk_plan.chunks.clear();
  require_blocked(without_chunks, root.path(), cache, "no transcript chunk covers");
  // Audio without a single sample, which nothing can be heard in.
  write_analysis_audio(root.path(), ref, {});
  require_blocked(boundary, root.path(), cache, "no valid PCM data");
}

// The samples of a chunk are the ones recognition reads from its slice file,
// also where the chunk reaches past the audio.
void test_chunk_samples_are_the_recognized_ones() {
  const TempRoot root("slices");
  std::vector<std::int16_t> pcm = chord(3);
  pcm.front() = std::numeric_limits<std::int16_t>::min();
  pcm.back() = std::numeric_limits<std::int16_t>::max();
  write_analysis_audio(root.path(), "whole.wav", pcm);
  const fs::path whole = root.path() / "whole.wav";
  const std::vector<float> samples = svp::audio::read_whisper_pcm16_mono_wav(whole);
  const std::vector<svp::audio::TimeSpan> spans{
      {0, kSecondUs}, {kSecondUs / 3, 2 * kSecondUs}, {2 * kSecondUs, 5 * kSecondUs}};
  for (const auto& span : spans) {
    assert(svp::audio::slice_wav_samples(samples, span.start_us, span.end_us) ==
           svp::audio::read_whisper_pcm16_mono_wav(
               svp::audio::slice_wav_to_temp(whole, span.start_us, span.end_us, root.path())));
  }
  assert(svp::audio::slice_wav_samples(samples, 3 * kSecondUs, 4 * kSecondUs).empty());
}

// Detection needs neither model nor audio here, because it must not run.
void test_other_transcripts_are_left_alone() {
  AsrExecutionBoundary with_words = completed_boundary();
  with_words.reconciled_word_count = 1;
  AsrExecutionBoundary blocked = completed_boundary();
  blocked.asr_status = AsrStatus::blocked;
  for (AsrExecutionBoundary boundary : {with_words, blocked}) {
    const AsrStatus before = boundary.asr_status;
    svp::audio::detect_speech_of_wordless_transcript(boundary, {}, {}, kVadThreads);
    assert(boundary.asr_status == before);
    assert(boundary.blockers.empty());
    assert(!boundary.speech_regions.has_value());
  }
}

std::optional<fs::path> cache_with_vad_model() {
  for (const char* name : {"SVP_MODEL_CACHE_DIR", "SVP_MODEL_CACHE_ROOT"}) {
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') continue;
    const fs::path bundle = fs::path(value) / AsrExecutionBoundary{}.vad_model_id;
    if (fs::exists(bundle) && svp::audio::find_whisper_ggml_vad_model(bundle)) return value;
  }
  return std::nullopt;
}

void test_detection_tells_speech_from_silence_and_music(const fs::path& cache) {
  const TempRoot root("heard");
  const fs::path speech = fs::path(SVP_REPO_ROOT) / "fixtures/audio/sherpa-diarization";
  const auto detect = [&](AsrExecutionBoundary boundary) {
    svp::audio::detect_speech_of_wordless_transcript(boundary, root.path(), cache, kVadThreads);
    for (const std::string& blocker : boundary.blockers) std::cerr << blocker << '\n';
    assert(boundary.asr_status == AsrStatus::ran && boundary.speech_regions.has_value());
    return boundary;
  };
  AsrExecutionBoundary boundary = completed_boundary(8 * kSecondUs);
  const std::string ref = boundary.input_refs.front();
  // Canonical silence, and music.
  for (const auto& samples : {silence(8), chord(8)}) {
    write_analysis_audio(root.path(), ref, samples);
    const AsrExecutionBoundary heard = detect(boundary);
    assert(heard.speech_regions->empty());
    require_language(write(heard).transcript, svp::audio::kNoLinguisticContent);
  }
  // One microphone of several hears speech.
  const std::string second_ref = "media/audio/analysis_stream_001_mono_16k.wav";
  fs::create_directories((root.path() / second_ref).parent_path());
  fs::copy_file(speech / "one-speaker.wav", root.path() / second_ref);
  boundary.input_refs.push_back(second_ref);
  for (svp::audio::AsrChunkPlan chunk : std::vector(boundary.chunk_plan.chunks)) {
    chunk.input_ref = second_ref;
    boundary.chunk_plan.chunks.push_back(std::move(chunk));
  }
  const AsrExecutionBoundary heard = detect(boundary);
  assert(!heard.speech_regions->empty());
  for (const auto& found : *heard.speech_regions) {
    assert(found.timing.start_us >= 0 && found.timing.end_us <= 8 * kSecondUs);
    assert(found.confidence > 0.0 && found.confidence <= 1.0);
  }
  require_language(write(heard).transcript, svp::audio::kUndeterminedLanguage);
  const Json record = svp::audio::speech_region_processor_record(heard);
  assert(record.at("id") == heard.speech_regions->front().processor_id);
  assert(record.at("input_refs").size() == 2);
  assert(record.at("speech_region_count") == heard.speech_regions->size());
}

// Speech is placed on media time, not on the time of the chunk that heard it.
void test_speech_late_in_the_audio_keeps_its_time(const fs::path& cache) {
  const TempRoot root("heard");
  const fs::path speech =
      fs::path(SVP_REPO_ROOT) / "fixtures/audio/sherpa-diarization/one-speaker.wav";
  constexpr std::size_t kQuietSeconds = 40;
  std::vector<std::int16_t> samples = silence(kQuietSeconds);
  for (const float sample : svp::audio::read_whisper_pcm16_mono_wav(speech)) {
    samples.push_back(static_cast<std::int16_t>(sample * 32768.0F));
  }
  const auto duration_us =
      static_cast<std::int64_t>(samples.size()) * kSecondUs / static_cast<std::int64_t>(kSampleRate);
  AsrExecutionBoundary boundary = completed_boundary(duration_us);
  write_analysis_audio(root.path(), boundary.input_refs.front(), samples);
  svp::audio::detect_speech_of_wordless_transcript(boundary, root.path(), cache, kVadThreads);
  assert(boundary.speech_regions.has_value() && !boundary.speech_regions->empty());
  // The VAD pads speech a little.
  constexpr std::int64_t kPaddingUs = kSecondUs / 2;
  std::int64_t previous_end_us = 0;
  for (const auto& found : *boundary.speech_regions) {
    assert(found.timing.start_us >=
           static_cast<std::int64_t>(kQuietSeconds) * kSecondUs - kPaddingUs);
    assert(found.timing.end_us <= duration_us);
    assert(found.timing.start_us > previous_end_us);
    previous_end_us = found.timing.end_us;
  }
}

}  // namespace

int main() {
  test_speech_without_words_is_undetermined();
  test_no_speech_is_no_linguistic_content_and_has_no_speakers();
  test_blocked_transcript_is_undetermined_whatever_was_heard();
  test_earlier_speech_regions_are_not_kept();
  test_transcript_with_words_reports_the_model_language();
  test_wordless_transcript_without_detected_speech_is_refused();
  test_regions_join_overlaps_and_end_with_the_media();
  test_detection_without_a_model_blocks_the_transcript();
  test_chunk_samples_are_the_recognized_ones();
  test_other_transcripts_are_left_alone();
  if (const auto cache = cache_with_vad_model()) {
    test_failed_detection_blocks_the_transcript(*cache);
    test_detection_tells_speech_from_silence_and_music(*cache);
    test_speech_late_in_the_audio_keeps_its_time(*cache);
  } else {
    std::cout << "skipping speech detection: no model cache holds the VAD model\n";
  }
  std::cout << "wordless transcript tests passed\n";
  return 0;
}
