// Owned by Wave 2 area E (#223 speaker voice).
#include "svp/audio/speaker_voice_embedding.hpp"

#include "sherpa_diarization/private.hpp"
#include "sherpa_diarization/window_map.hpp"

#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/verification.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <optional>
#include <set>
#include <utility>

namespace svp::audio {
namespace {

namespace selection = voice_selection;
using namespace sherpa_diarization_internal;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kSpeakerSegmentsEntry = "transcript/speaker_segments.jsonl";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";
constexpr std::string_view kAnalysisAudioRef = "media/audio/analysis_mono_16k.wav";
// The analysis WAVs are written on the package timeline: sample zero is
// media time zero (audio_extraction_plan.cpp timeline normalization).
constexpr std::int64_t kAnalysisMediaTimeOriginUs = 0;

constexpr const selection::SpeakerVoiceSelectionPolicy& kPolicy =
    selection::kBoundedFinalSpeakerPcmV1;

// The diarization pipeline embeds an observation exactly where the voice
// minimum allows one (RC2 §16.2.8 policy table), so an observation it calls
// embedded always meets the observation minimum.
static_assert(kMinSpeakerEmbeddingSamples == kPolicy.min_selected_speech_samples);
static_assert(kDiarizationSampleRate == selection::kVoiceContractSampleRateHz);

// The diarization mode a package's speakers come from (RC2 §11.2).
enum class VoiceMode { diarization, declared_single_speaker, microphone, fallback };

std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                         std::string_view entry) {
  std::vector<nlohmann::json> records;
  std::ifstream input(staging_dir / entry);
  if (!input) {
    return records;
  }
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw SpeakerVoiceEmbeddingError(std::string(entry) + " holds a line that is not a record");
    }
    records.push_back(std::move(record));
  }
  return records;
}

std::string string_field(const nlohmann::json& record, const char* key, std::string_view entry) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_string()) {
    throw SpeakerVoiceEmbeddingError(std::string(entry) + " record has no string " + key);
  }
  return found->get<std::string>();
}

std::int64_t integer_field(const nlohmann::json& record, const char* key, std::string_view entry) {
  const auto found = record.find(key);
  if (found == record.end() || !found->is_number_integer()) {
    throw SpeakerVoiceEmbeddingError(std::string(entry) + " record has no integer " + key);
  }
  return found->get<std::int64_t>();
}

std::string diarization_status(const std::filesystem::path& staging_dir) {
  std::ifstream input(staging_dir / kTranscriptEntry);
  const nlohmann::json transcript = nlohmann::json::parse(input, nullptr, false);
  if (!transcript.is_object() || !transcript.contains("diarization") ||
      !transcript["diarization"].is_object()) {
    throw SpeakerVoiceEmbeddingError(std::string(kTranscriptEntry) +
                                     " has no diarization object");
  }
  return string_field(transcript["diarization"], "status", kTranscriptEntry);
}

// The mode of a diarization status. A package without speakers (no speech, or
// a blocked transcript) is evaluated as ordinary diarization with nothing to
// select; one with speakers and any other status cannot be evaluated.
VoiceMode voice_mode(std::string_view status, bool has_speakers) {
  if (status == "ran") return VoiceMode::diarization;
  if (status == "user_declared_single_speaker") return VoiceMode::declared_single_speaker;
  if (status == "microphone_stream_assignment") return VoiceMode::microphone;
  if (status == "fallback_one_speaker") return VoiceMode::fallback;
  if (!has_speakers) return VoiceMode::diarization;
  throw SpeakerVoiceEmbeddingError("speaker voice embedding cannot evaluate diarization status '" +
                                   std::string(status) + "'");
}

std::string_view evidence_kind(VoiceMode mode) {
  switch (mode) {
    case VoiceMode::diarization: return "diarization_segments";
    case VoiceMode::declared_single_speaker: return "declared_single_speaker_words";
    case VoiceMode::microphone: return "microphone_stream_words";
    case VoiceMode::fallback: break;
  }
  throw std::logic_error("the diarization fallback has no voice evidence");
}

// One analysis WAV the voice evidence is on.
struct VoiceSource {
  PcmS16MonoWavInfo wav;
  selection::VoiceSampleTimeline timeline;
};

class VoiceSources {
 public:
  explicit VoiceSources(std::filesystem::path staging_dir) : staging_dir_(std::move(staging_dir)) {}

  const VoiceSource& at(const std::string& ref) {
    auto found = sources_.find(ref);
    if (found != sources_.end()) return found->second;
    VoiceSource source;
    try {
      source.wav = read_pcm_s16le_mono_wav_info(staging_dir_ / ref);
    } catch (const std::exception& error) {
      throw SpeakerVoiceEmbeddingError("cannot read voice source " + ref + ": " + error.what());
    }
    source.timeline = {.sample_rate_hz = selection::kVoiceContractSampleRateHz,
                       .media_time_origin_us = kAnalysisMediaTimeOriginUs,
                       .analyzed_sample_count = static_cast<std::int64_t>(source.wav.sample_count)};
    return sources_.emplace(ref, std::move(source)).first->second;
  }

  [[nodiscard]] nlohmann::json provenance() const {
    nlohmann::json list = nlohmann::json::array();
    for (const auto& [ref, source] : sources_) {
      list.push_back({{"source_audio_ref", ref},
                      {"sample_rate_hz", source.timeline.sample_rate_hz},
                      {"media_time_origin_us", source.timeline.media_time_origin_us},
                      {"analyzed_sample_count", source.timeline.analyzed_sample_count}});
    }
    return list;
  }

 private:
  std::filesystem::path staging_dir_;
  std::map<std::string, VoiceSource> sources_;
};

// The verified voice model and, once needed, its extractor.
class VoiceExtractor {
 public:
  VoiceExtractor(const std::filesystem::path& model_cache_root,
                 const svp::models::SherpaThreadCounts& threads)
      : threads_(threads) {
    bundle_dir_ = model_cache_root / svp::models::kSherpaOnnxDiarizationModelId;
    std::optional<svp::models::ModelBundleManifest> loaded;
    try {
      loaded = svp::models::load_model_bundle_manifest(bundle_dir_ / "model.svpmodel.json");
    } catch (const std::exception& error) {
      throw SpeakerVoiceEmbeddingError(std::string("the voice model bundle is not available: ") +
                                       error.what());
    }
    const svp::models::ModelBundleManifest& manifest = *loaded;
    const svp::models::VerificationReport report =
        svp::models::verify_manifest_files(manifest, bundle_dir_);
    if (!report.ok()) {
      std::string causes;
      for (const auto& issue : report.issues) {
        if (issue.severity == svp::models::VerificationSeverity::error) {
          causes += (causes.empty() ? "" : "; ") + issue.message;
        }
      }
      throw SpeakerVoiceEmbeddingError("the voice model bundle does not verify: " + causes);
    }
    if (manifest.model_id != svp::models::kSherpaOnnxDiarizationModelId) {
      throw SpeakerVoiceEmbeddingError("the voice model bundle holds " + manifest.model_id);
    }
    for (const auto& file : manifest.files) {
      if (file.role == kVoiceEmbeddingModelFileRole) {
        embedding_file_ = (bundle_dir_ / file.path).string();
        identity_.model_file_blake3 = file.blake3.hex_value();
      }
    }
    if (embedding_file_.empty()) {
      throw SpeakerVoiceEmbeddingError("the voice model bundle names no embedding file");
    }
    identity_.model_id = manifest.model_id;
    identity_.model_bundle_id = manifest.model_bundle_id;
    identity_.model_blake3 = manifest.bundle_blake3.hex_value();
    identity_.source_slug = manifest.source_slug.value_or("");
  }

  VoiceExtractor(const VoiceExtractor&) = delete;
  VoiceExtractor& operator=(const VoiceExtractor&) = delete;

  ~VoiceExtractor() {
    if (extractor_) get_api().emb_destroy(extractor_);
  }

  [[nodiscard]] const SpeakerVoiceModelIdentity& identity() const { return identity_; }

  // Loads the sherpa-onnx library and extractor. Throws when either is
  // missing: voice embedding never falls back to an omission.
  void load() {
    if (extractor_) return;
    if (threads_.embedding <= 0) {
      throw SpeakerVoiceEmbeddingError("the voice extractor needs a positive thread count");
    }
    if (!is_sherpa_diarization_available()) {
      throw SpeakerVoiceEmbeddingError("the sherpa-onnx C API library is not available");
    }
    const SherpaDiarizationApi& api = get_api();
    if (!embedding_api_available(api)) {
      throw SpeakerVoiceEmbeddingError("the sherpa-onnx embedding extractor API is not available");
    }
    const DiarizationModelFiles files{.segmentation = {}, .embedding = embedding_file_};
    const SherpaOnnxSpeakerEmbeddingExtractorConfig config =
        diarization_extractor_config(files, threads_);
    extractor_ = api.emb_create(&config);
    if (!extractor_) {
      throw SpeakerVoiceEmbeddingError("sherpa-onnx could not create the voice extractor");
    }
    const int32_t dimension = api.emb_dim(extractor_);
    if (dimension != static_cast<int32_t>(kVoiceEmbeddingDimension)) {
      throw SpeakerVoiceEmbeddingError("the voice extractor returns " + std::to_string(dimension) +
                                       " values, not " + std::to_string(kVoiceEmbeddingDimension));
    }
  }

  // Runs the extractor once over `samples` and L2-normalizes in dimension
  // order. Throws when it returns no finite, nonzero vector.
  [[nodiscard]] std::vector<float> embed(const std::vector<float>& samples) {
    load();
    const SherpaDiarizationApi& api = get_api();
    const SherpaOnnxOnlineStream* stream = api.emb_create_stream(extractor_);
    if (!stream) {
      throw SpeakerVoiceEmbeddingError("sherpa-onnx could not create a voice stream");
    }
    api.stream_accept(stream, selection::kVoiceContractSampleRateHz, samples.data(),
                      static_cast<int32_t>(samples.size()));
    api.stream_input_finished(stream);
    std::vector<float> vector;
    if (api.emb_is_ready(extractor_, stream)) {
      if (const float* values = api.emb_compute(extractor_, stream)) {
        vector.assign(values, values + kVoiceEmbeddingDimension);
        api.emb_destroy_vec(values);
      }
    }
    api.stream_destroy(stream);
    return checked_unit_vector(std::move(vector));
  }

  // `vector` L2-normalized, or a throw when it is not one usable vector.
  [[nodiscard]] static std::vector<float> checked_unit_vector(std::vector<float> vector) {
    if (vector.size() != kVoiceEmbeddingDimension) {
      throw SpeakerVoiceEmbeddingError("the voice extractor returned no vector on sufficient input");
    }
    float sum = 0.0f;
    for (const float value : vector) {
      if (!std::isfinite(value)) {
        throw SpeakerVoiceEmbeddingError("the voice extractor returned a non-finite value");
      }
      sum += value * value;
    }
    const float norm = std::sqrt(sum);
    if (!std::isfinite(norm) || norm <= 0.0f) {
      throw SpeakerVoiceEmbeddingError("the voice extractor returned a zero vector");
    }
    for (float& value : vector) value /= norm;
    return vector;
  }

 private:
  svp::models::SherpaThreadCounts threads_;
  std::filesystem::path bundle_dir_;
  std::string embedding_file_;
  SpeakerVoiceModelIdentity identity_;
  const void* extractor_ = nullptr;
};

std::vector<selection::SampleRange> to_selection(const std::vector<DiarizationSampleRange>& ranges) {
  std::vector<selection::SampleRange> converted;
  converted.reserve(ranges.size());
  for (const DiarizationSampleRange& range : ranges) {
    converted.push_back({.start = range.start, .end = range.end});
  }
  return converted;
}

std::vector<DiarizationSampleRange> from_selection(const std::vector<selection::SampleRange>& ranges) {
  std::vector<DiarizationSampleRange> converted;
  converted.reserve(ranges.size());
  for (const selection::SampleRange& range : ranges) {
    converted.push_back({.start = range.start, .end = range.end});
  }
  return converted;
}

// One speaker's evidence: its intervals on one source.
struct SpeakerEvidence {
  std::string speaker_id;
  std::string source_audio_ref;
  std::vector<selection::SampleRange> ranges;
};

// Each speaker's evidence intervals (RC2 §16.2.8 policy step 1), in
// speakers.jsonl order. A synthetic fallback segment supplies none.
std::vector<SpeakerEvidence> speaker_evidence(const SpeakerVoiceEmbeddingRequest& request,
                                              VoiceMode mode,
                                              const std::vector<nlohmann::json>& speakers,
                                              VoiceSources& sources) {
  std::vector<SpeakerEvidence> evidence;
  std::map<std::string, std::size_t> index_of;
  for (const nlohmann::json& speaker : speakers) {
    SpeakerEvidence entry;
    entry.speaker_id = string_field(speaker, "id", kSpeakersEntry);
    if (mode == VoiceMode::microphone) {
      const std::string stream = string_field(speaker, "source_audio_stream_id", kSpeakersEntry);
      const auto ref = request.microphone_stream_audio_refs.find(stream);
      if (ref == request.microphone_stream_audio_refs.end()) {
        throw SpeakerVoiceEmbeddingError("speaker " + entry.speaker_id +
                                         " has no staged analysis audio for " + stream);
      }
      entry.source_audio_ref = ref->second;
    } else {
      entry.source_audio_ref = std::string(kAnalysisAudioRef);
    }
    index_of[entry.speaker_id] = evidence.size();
    evidence.push_back(std::move(entry));
  }
  const std::string_view entry_name =
      mode == VoiceMode::diarization ? kSpeakerSegmentsEntry : kWordsEntry;
  for (const nlohmann::json& record : read_records(request.staging_dir, entry_name)) {
    const auto speaker = index_of.find(string_field(record, "speaker_id", entry_name));
    if (speaker == index_of.end()) continue;
    SpeakerEvidence& owner = evidence[speaker->second];
    const std::optional<selection::SampleRange> range = selection::sample_range_inside(
        integer_field(record, "start_us", entry_name), integer_field(record, "end_us", entry_name),
        sources.at(owner.source_audio_ref).timeline);
    if (range.has_value()) owner.ranges.push_back(*range);
  }
  return evidence;
}

std::vector<float> read_selected_samples(const VoiceSource& source,
                                         const std::vector<selection::SampleRange>& ranges) {
  std::vector<float> samples;
  for (const selection::SampleRange& range : ranges) {
    const std::vector<float> piece = read_pcm_s16le_mono_wav_range(
        source.wav, static_cast<std::size_t>(range.start), static_cast<std::size_t>(range.end));
    if (piece.size() != static_cast<std::size_t>(range.length())) {
      throw SpeakerVoiceEmbeddingError("the voice source ended inside a selected range");
    }
    samples.insert(samples.end(), piece.begin(), piece.end());
  }
  return samples;
}

struct VoiceCounts {
  std::size_t covered = 0;
  std::size_t embedded = 0;
  std::size_t insufficient = 0;
};

nlohmann::json selection_policy_json() {
  return {{"id", kPolicy.id},
          {"min_span_samples", kPolicy.min_span_samples},
          {"min_selected_speech_samples", kPolicy.min_selected_speech_samples},
          {"max_file_samples", kPolicy.max_file_samples},
          {"max_samples_per_window_visit", kPolicy.max_samples_per_window_visit},
          {"window_grid_samples", kPolicy.window_grid_samples},
          {"selection_order",
           "populated windows by sample start; spans by descending sample count, then "
           "ascending start and end; repeated passes taking at most "
           "max_samples_per_window_visit per window"}};
}

}  // namespace

SpeakerVoiceEmbeddingRun run_speaker_voice_embedding(const SpeakerVoiceEmbeddingRequest& request) {
  SpeakerVoiceEmbeddingRun run;
  const std::vector<nlohmann::json> speakers = read_records(request.staging_dir, kSpeakersEntry);
  const VoiceMode mode = voice_mode(diarization_status(request.staging_dir), !speakers.empty());
  VoiceSources sources(request.staging_dir);
  std::optional<VoiceExtractor> extractor;
  const bool has_observations = request.observations != nullptr && !request.observations->empty();
  if (mode != VoiceMode::fallback && (!speakers.empty() || has_observations)) {
    extractor.emplace(request.model_cache_root, request.threads);
  }

  std::map<std::string, SpeakerVoiceOutcome> outcomes;
  VoiceCounts speaker_counts;
  if (mode == VoiceMode::fallback) {
    for (const nlohmann::json& speaker : speakers) {
      outcomes[string_field(speaker, "id", kSpeakersEntry)].status =
          SpeakerVoiceOutcome::Status::diarization_fallback;
      ++speaker_counts.covered;
    }
  } else {
    const std::vector<SpeakerEvidence> evidence =
        speaker_evidence(request, mode, speakers, sources);
    for (std::size_t index = 0; index < evidence.size(); ++index) {
      const SpeakerEvidence& speaker = evidence[index];
      std::vector<selection::SampleRange> others;
      for (const SpeakerEvidence& other : evidence) {
        if (other.speaker_id != speaker.speaker_id &&
            other.source_audio_ref == speaker.source_audio_ref) {
          others.insert(others.end(), other.ranges.begin(), other.ranges.end());
        }
      }
      const VoiceSource& source = sources.at(speaker.source_audio_ref);
      const selection::SpeakerVoiceSelection selected = selection::select_speaker_voice_samples(
          speaker.ranges, others, source.timeline.analyzed_sample_count, kPolicy);
      SpeakerVoiceOutcome& outcome = outcomes[speaker.speaker_id];
      outcome.evidence_kind = std::string(evidence_kind(mode));
      outcome.source_audio_ref = speaker.source_audio_ref;
      outcome.eligible_sample_count = selected.eligible_sample_count;
      outcome.selected_sample_count = selected.selected_sample_count;
      outcome.selected_sample_ranges = from_selection(selected.selected_ranges);
      ++speaker_counts.covered;
      if (!selected.meets_minimum) {
        outcome.status = SpeakerVoiceOutcome::Status::insufficient_speech;
        ++speaker_counts.insufficient;
        continue;
      }
      outcome.status = SpeakerVoiceOutcome::Status::embedded;
      ++speaker_counts.embedded;
      const std::optional<selection::MediaEnvelope> envelope =
          selection::media_envelope_of(selected.selected_ranges, source.timeline);
      run.vectors.push_back({.input_kind = std::string(kSpeakerVoiceInputKind),
                             .input_ref = speaker.speaker_id,
                             .source_order = index,
                             .start_us = envelope->start_us,
                             .end_us = envelope->end_us,
                             .vector = extractor->embed(
                                 read_selected_samples(source, selected.selected_ranges))});
    }
  }

  std::vector<SpeakerVoiceObservationRecord> records;
  std::vector<std::vector<float>> record_vectors;
  VoiceCounts observation_counts;
  if (mode == VoiceMode::diarization && request.observations != nullptr) {
    const VoiceSource& analysis = sources.at(std::string(kAnalysisAudioRef));
    for (const DiarizationVoiceObservation& observation : *request.observations) {
      SpeakerVoiceObservationRecord record;
      record.source_unit = observation.source_unit;
      record.window_index = observation.window_index;
      record.observation_ordinal = observation.observation_ordinal;
      record.chunk_ordinal = observation.chunk_ordinal;
      const std::string id = speaker_voice_observation_id(record);
      std::set<std::string> speaker_ids;
      for (const int32_t track : observation.final_tracks) {
        const auto found = request.track_speaker_ids.find(track);
        if (found == request.track_speaker_ids.end()) {
          throw SpeakerVoiceEmbeddingError("voice observation " + id +
                                           " resolves to a track with no speaker");
        }
        speaker_ids.insert(found->second);
      }
      if (speaker_ids.empty()) {
        throw SpeakerVoiceEmbeddingError("voice observation " + id + " resolves to no speaker");
      }
      record.speaker_ids.assign(speaker_ids.begin(), speaker_ids.end());
      record.source_audio_ref = std::string(kAnalysisAudioRef);
      record.sampled_ranges = observation.sampled_ranges;
      for (const DiarizationSampleRange& range : record.sampled_ranges) {
        record.sampled_sample_count += range.end - range.start;
      }
      if (!record.sampled_ranges.empty()) {
        const std::optional<selection::MediaEnvelope> envelope =
            selection::media_envelope_of(to_selection(record.sampled_ranges), analysis.timeline);
        if (!envelope.has_value()) {
          throw SpeakerVoiceEmbeddingError("voice observation " + id + " has no media envelope");
        }
        record.has_interval = true;
        record.start_us = envelope->start_us;
        record.end_us = envelope->end_us;
      }
      std::vector<float> vector;
      switch (observation.status) {
        case DiarizationEmbeddingStatus::embedded:
          record.embedded = true;
          vector = VoiceExtractor::checked_unit_vector(observation.embedding);
          break;
        case DiarizationEmbeddingStatus::below_minimum:
          break;
        case DiarizationEmbeddingStatus::extractor_failed:
          throw SpeakerVoiceEmbeddingError("the voice extractor failed on observation " + id);
        case DiarizationEmbeddingStatus::not_computed:
          throw SpeakerVoiceEmbeddingError("diarization computed no embedding for observation " +
                                           id);
      }
      records.push_back(std::move(record));
      record_vectors.push_back(std::move(vector));
    }
  }
  // Records are written in ID order; their vectors follow that order.
  std::vector<std::size_t> order(records.size());
  for (std::size_t index = 0; index < order.size(); ++index) order[index] = index;
  std::stable_sort(order.begin(), order.end(), [&records](std::size_t left, std::size_t right) {
    return speaker_voice_observation_id(records[left]) < speaker_voice_observation_id(records[right]);
  });
  for (std::size_t position = 0; position < order.size(); ++position) {
    const SpeakerVoiceObservationRecord& record = records[order[position]];
    ++observation_counts.covered;
    if (!record.embedded) {
      ++observation_counts.insufficient;
      continue;
    }
    ++observation_counts.embedded;
    run.vectors.push_back({.input_kind = std::string(kSpeakerVoiceObservationInputKind),
                           .input_ref = speaker_voice_observation_id(record),
                           .source_order = position,
                           .start_us = record.start_us,
                           .end_us = record.end_us,
                           .vector = std::move(record_vectors[order[position]])});
  }

  write_speaker_voice_outcomes(request.staging_dir, outcomes);
  write_speaker_voice_observation_records(request.staging_dir, records);

  const bool observations_apply = mode == VoiceMode::diarization;
  nlohmann::json record = {
      {"id", kVoiceEmbeddingProcessorId},
      {"name", "SVP speaker voice embedding"},
      {"version", "1"},
      {"runtime", "sherpa-onnx"},
      {"execution_provider", "cpu"},
      {"preprocessing_id", kVoicePreprocessingId},
      {"dimension", kVoiceEmbeddingDimension},
      {"selection_policy", selection_policy_json()},
      {"sources", sources.provenance()},
      {"input_refs", nlohmann::json::array({kSpeakersEntry, mode == VoiceMode::diarization
                                                                ? kSpeakerSegmentsEntry
                                                                : kWordsEntry})},
      {"output_refs", nlohmann::json::array({kSpeakersEntry, kSpeakerVoiceObservationsEntry})},
      {"speaker_counts",
       {{"covered", speaker_counts.covered},
        {"embedded", speaker_counts.embedded},
        {"insufficient_speech", speaker_counts.insufficient},
        {"diarization_fallback", mode == VoiceMode::fallback ? speaker_counts.covered : 0}}},
      {"observation_coverage", observations_apply ? "evaluated" : "not_applicable"},
      {"observation_counts",
       {{"covered", observation_counts.covered},
        {"embedded", observation_counts.embedded},
        {"below_minimum", observation_counts.insufficient}}},
      {"completed", true},
  };
  if (observations_apply) {
    record["observation_selection_id"] = selection::kDiarizationObservationSamplesV1;
  }
  if (extractor.has_value()) {
    run.model = extractor->identity();
    record["model_id"] = run.model.model_id;
    record["model_bundle_id"] = run.model.model_bundle_id;
    record["model_blake3"] = run.model.model_blake3;
    record["model_file_blake3"] = run.model.model_file_blake3;
  }
  run.processor_record = std::move(record);
  return run;
}

void write_speaker_voice_omission(const std::filesystem::path& staging_dir) {
  std::map<std::string, SpeakerVoiceOutcome> outcomes;
  for (const nlohmann::json& speaker : read_records(staging_dir, kSpeakersEntry)) {
    outcomes[string_field(speaker, "id", kSpeakersEntry)].status =
        SpeakerVoiceOutcome::Status::omitted_by_request;
  }
  if (!outcomes.empty()) {
    write_speaker_voice_outcomes(staging_dir, outcomes);
  }
}

}  // namespace svp::audio
