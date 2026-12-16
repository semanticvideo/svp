// The analysis audio of a source with one audio stream lies on the presentation
// timeline: a stream that starts after the picture begins with silence, and
// what a stream holds from before the picture is left out.

#include "audio_stage_build.hpp"
#include "real_media_fixture.hpp"

#include "svp/audio/whisper_pcm_reader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;
using svp::builder::test::build_audio;
using svp::builder::test::expect;
using svp::builder::test::RealMedia;

// The clips' one tone starts this far into their audio stream.
constexpr int kToneStartMs = 1000;
// Any start but a whole second, so it cannot be mistaken for the tone's.
constexpr int kOffsetMs = 350;
// A quarter of full scale. Resampling leaves a faint ripple before the tone.
constexpr float kToneLevel = 0.25F;
// How far the sample that first reaches the level may be from the tone's start.
constexpr int kToleranceMs = 2;

std::string seconds(int milliseconds) {
  return std::to_string(static_cast<double>(milliseconds) / 1000.0);
}

// The fixture clip's picture and one PCM stream, each starting when told.
void write_clip(const RealMedia& media, const fs::path& clip, int video_start_ms,
                int audio_start_ms) {
  const std::string command =
      "\"" + media.ffmpeg.string() + "\" -nostdin -loglevel error -y -itsoffset " +
      seconds(video_start_ms) + " -i \"" + media.clip.string() + "\" -itsoffset " +
      seconds(audio_start_ms) + " -f lavfi -i \"aevalsrc='gte(t,1)*0.8*sin(2*PI*1000*t)'" +
      ":s=48000:d=2\" -map 0:v -map 1:a -c:v copy -c:a pcm_s16le \"" + clip.string() + "\"";
  expect(std::system(command.c_str()) == 0, clip.string() + " is written");
}

int tone_start_ms(const fs::path& wav) {
  constexpr int kSamplesPerMs = 16;
  const auto samples = svp::audio::read_whisper_pcm16_mono_wav(wav);
  const auto tone = std::find_if(samples.begin(), samples.end(), [](float sample) {
    return std::abs(sample) >= kToneLevel;
  });
  expect(tone != samples.end(), wav.string() + " holds the tone");
  return static_cast<int>(tone - samples.begin()) / kSamplesPerMs;
}

void test_tone_keeps_its_presentation_time(const RealMedia& media, const fs::path& clip,
                                           int video_start_ms, int audio_start_ms) {
  write_clip(media, clip, video_start_ms, audio_start_ms);
  const auto build = build_audio(media, clip);
  expect(build.result.exit_code == 0, "the build succeeds: " + build.result.error_message);
  const int expected = kToneStartMs + audio_start_ms - video_start_ms;
  const int actual = tone_start_ms(build.staging / "media/audio/analysis_mono_16k.wav");
  expect(std::abs(actual - expected) <= kToleranceMs,
         clip.filename().string() + ": the tone starts at " + std::to_string(expected) +
             " ms, not " + std::to_string(actual));
}

}  // namespace

int main() {
  const fs::path dir = fs::temp_directory_path() / "svp-audio-start-offset-tests";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const auto media = svp::builder::test::write_real_media(dir);
  if (!media) return 0;
  try {
    test_tone_keeps_its_presentation_time(*media, dir / "together.mov", 0, 0);
    test_tone_keeps_its_presentation_time(*media, dir / "late-audio.mov", 0, kOffsetMs);
    test_tone_keeps_its_presentation_time(*media, dir / "early-audio.mov", kOffsetMs, 0);
  } catch (const std::exception& error) {
    std::cerr << "audio start offset tests failed: " << error.what() << "\n";
    return 1;
  }
  fs::remove_all(dir);
  std::cout << "audio start offset tests passed\n";
  return 0;
}
