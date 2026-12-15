#include "audio_test_support.hpp"

namespace {

constexpr const char* kField = "undecodable_audio_streams";

svp::media::AudioStreamProbe audio_stream(std::int32_t ordinal, bool has_decoder) {
  svp::media::AudioStreamProbe stream;
  stream.id = "astream_000" + std::to_string(ordinal);
  stream.index = ordinal;
  stream.codec_name = has_decoder ? "aac" : "some_codec";
  stream.sample_rate = 48000;
  stream.channels = has_decoder ? 2 : 4;
  stream.timing.timebase = {1, 48000};
  stream.timing.start_pts = ordinal * 4800;
  stream.timing.duration_pts = ordinal * 96000;
  stream.has_decoder = has_decoder;
  return stream;
}

// A video's probe. No container duration, so the plan takes durations from
// the audio streams.
svp::media::MediaProbe video_probe() {
  svp::media::MediaProbe probe;
  probe.video_streams.emplace_back();
  probe.video_streams.front().timing.timebase = {1, 30000};
  return probe;
}

nlohmann::json plan_json(const svp::media::MediaProbe& probe) {
  return svp::audio::audio_stage_plan_to_json(
      svp::audio::build_audio_stage_plan("sample.mov", probe, true));
}

}  // namespace

// Wherever the undecodable stream sits, the plan is the one the source would
// have without it, plus its record.
void test_undecodable_stream_leaves_the_plan_of_the_others() {
  for (const std::int32_t undecodable : {1, 2, 3}) {
    for (const std::int32_t stream_count : {2, 3}) {
      if (undecodable > stream_count) continue;
      svp::media::MediaProbe whole = video_probe();
      svp::media::MediaProbe decodable = video_probe();
      for (std::int32_t ordinal = 1; ordinal <= stream_count; ++ordinal) {
        const bool has_decoder = ordinal != undecodable;
        whole.audio_streams.push_back(audio_stream(ordinal, has_decoder));
        if (has_decoder) decodable.audio_streams.push_back(audio_stream(ordinal, true));
      }
      nlohmann::json plan = plan_json(whole);
      const nlohmann::json expected = plan_json(decodable);
      assert(!expected["audio_extraction"].contains(kField));
      const nlohmann::json record = plan["audio_extraction"][kField];
      assert(record == nlohmann::json::array(
                           {{{"source_audio_stream_id", "astream_000" + std::to_string(undecodable)},
                             {"source_stream_index", undecodable},
                             {"codec_name", "some_codec"},
                             {"channels", 4},
                             {"sample_rate", 48000}}}));
      plan["audio_extraction"].erase(kField);
      assert(plan == expected);
      assert(plan["audio_extraction"]["microphone_analysis_streams"].size() ==
             (stream_count == 2 ? 0U : 2U));
    }
  }
}

void test_undecodable_streams_are_recorded_beside_the_extracted_ones() {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / "svp-undecodable-audio-record-test";
  std::filesystem::remove_all(root);
  svp::media::MediaProbe probe = video_probe();
  probe.audio_streams = {audio_stream(1, true), audio_stream(2, false), audio_stream(3, false)};
  probe.audio_streams[2].codec_name.clear();
  probe.audio_streams[2].channels = 0;
  probe.audio_streams[2].sample_rate = 0;
  svp::audio::AudioExtractionPlan plan =
      svp::audio::build_audio_extraction_plan("sample.mov", probe, true);
  // Commands that only create their planned output.
  plan.original_streams[0].arguments = {"/usr/bin/touch", plan.original_streams[0].output_ref};
  plan.analysis_audio.arguments = {"/usr/bin/touch", plan.analysis_audio.output_ref};
  (void)svp::audio::execute_audio_extraction_plan(plan, root);

  std::ifstream input(root / "media/audio/audio_absence.json");
  const nlohmann::json audio = nlohmann::json::parse(input);
  assert(audio["source_audio_present"] == true);
  assert(audio["source_audio_stream_count"] == 3);
  assert(audio["original_audio_stream_ids"] == nlohmann::json::array({"astream_0001"}));
  assert(audio[kField].size() == 2);
  assert(audio[kField][0]["codec_name"] == "some_codec");
  assert(audio[kField][1] == nlohmann::json({{"source_audio_stream_id", "astream_0003"},
                                             {"source_stream_index", 3}}));
  std::filesystem::remove_all(root);
}
