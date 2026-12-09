// The speech clip the audio capacity calibration runs on
// (calibration/speech_calibration_clip.hpp): svp-builder finds the clip that
// ships beside it, the clip is speech-format audio, both audio calibration
// workloads build from a copy of it, and a missing clip fails naming the
// path searched.

#include "calibration/audio_capacity_workloads.hpp"
#include "calibration/speech_calibration_clip.hpp"

#include "svp/audio/diarization_window_map.hpp"
#include "svp/audio/tasks/asr_chunk_batch.hpp"
#include "svp/audio/tasks/audio_task_environment.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/core/executable_path.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

namespace calibration = svp::builder::calibration;
namespace audio_tasks = svp::audio::tasks;

// The sample rate of the analysis format, which
// svp::audio::diarization_wav_sample_count requires of the file it reads.
constexpr std::size_t kAnalysisSampleRate = 16000;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

std::string file_bytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  require(static_cast<bool>(file), "readable: " + path.string());
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

class ScratchDirectory {
 public:
  ScratchDirectory() {
    std::string pattern =
        (std::filesystem::temp_directory_path() / "svp-speech-clip-test-XXXXXX").string();
    require(::mkdtemp(pattern.data()) != nullptr, "a scratch directory");
    path_ = pattern;
  }
  ~ScratchDirectory() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }
  ScratchDirectory(const ScratchDirectory&) = delete;
  ScratchDirectory& operator=(const ScratchDirectory&) = delete;

  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

svp::exec::TaskModelRef test_model_ref(const std::string& id) {
  svp::exec::Blake3Digest digest{};
  digest.fill(0x2a);
  return {.model_id = id,
          .model_bundle_id = id + "@test+blake3_" + svp::exec::blake3_hex(digest).substr(0, 12),
          .bundle_blake3 = digest};
}

calibration::AudioCalibrationSetup audio_setup() {
  calibration::AudioCalibrationSetup setup;
  setup.audio.asr_model_refs = {test_model_ref(svp::models::kWhisperSmallEnglishModelId),
                                test_model_ref(svp::models::kWhisperCppSileroVadModelId)};
  setup.audio.diarization_model_ref = test_model_ref(svp::models::kSherpaOnnxDiarizationModelId);
  setup.thread_plan.whisper = {.decode = 1, .vad = 1};
  setup.thread_plan.forced_alignment = {.intra_op = 1, .inter_op = 1};
  setup.thread_plan.sherpa = {.segmentation = 1, .embedding = 1};
  setup.sherpa_library =
      svp::exec::blake3_prefixed(svp::exec::blake3_digest(std::string("sherpa library bytes")));
  return setup;
}

// The build tree stages the clip beside its tools as an install does, so
// the clip is found from this test's own executable.
void test_shipped_clip_is_speech_audio() {
  const std::filesystem::path clip =
      calibration::shipped_speech_calibration_clip(svp::core::resolve_current_executable());
  const std::size_t samples = svp::audio::diarization_wav_sample_count(clip);
  require(samples > 0, "the shipped clip holds speech-format samples");
}

// The copy is the shipped clip's bytes, so a stored measurement keys on the
// clip that shipped; each audio calibration workload builds from it.
void test_workloads_build_from_the_copied_clip() {
  const ScratchDirectory scratch;
  const std::filesystem::path shipped =
      calibration::shipped_speech_calibration_clip(svp::core::resolve_current_executable());
  const std::filesystem::path copy =
      calibration::copy_speech_calibration_clip(shipped, scratch.path() / "clip");
  const std::string bytes = file_bytes(copy);
  require(copy.parent_path() == scratch.path() / "clip" && bytes == file_bytes(shipped),
          "the copy holds the shipped clip's bytes");

  const svp::exec::ArtifactRef clip{
      .blake3 = svp::exec::blake3_digest(bytes),
      .bytes = bytes.size(),
      .media_type = std::string(audio_tasks::kAudioTaskInputMediaType),
      .role = std::string(audio_tasks::kAudioTaskInputRole)};
  const calibration::AudioCalibrationSetup setup = audio_setup();
  const std::size_t samples = svp::audio::diarization_wav_sample_count(copy);

  for (const std::string& type : calibration::audio_task_types(setup.audio)) {
    const calibration::CapacityWorkload workload =
        calibration::audio_capacity_workload(type, setup, clip, copy);
    require(workload.name == type && workload.batch.task_type == type &&
                workload.warm_up.task_type == type && workload.items_per_batch > 0,
            "a workload of " + type);
    require(calibration::audio_capacity_settings(type, setup, clip).at("clip") ==
                svp::exec::blake3_hex(clip.blake3),
            "the measurement of " + type + " keys on the clip's bytes");
  }
  const calibration::CapacityWorkload asr =
      calibration::audio_capacity_workload(audio_tasks::kAsrChunkBatchTaskType, setup, clip, copy);
  require(asr.items_per_batch > 1, "the clip spans several ASR chunks");
  const calibration::CapacityWorkload diarize =
      calibration::audio_capacity_workload(audio_tasks::kDiarizeWindowTaskType, setup, clip, copy);
  require(svp::audio::diarization_window_count(samples) == 1,
          "the clip stays inside one diarization window");
  require(diarize.items_per_batch ==
              svp::audio::diarization_window_samples(samples, 0) / kAnalysisSampleRate,
          "one diarize.window item per whole second of the window");
}

// No clip beside the executable: the lookup fails and names where it
// looked, and nothing else stands in for it.
void test_missing_clip_names_the_path_searched() {
  const ScratchDirectory scratch;
  const std::filesystem::path executable = scratch.path() / "bin" / "svp-builder";
  const std::filesystem::path searched =
      (executable.parent_path() /
       std::string(calibration::kSpeechCalibrationClipFromExecutableDir))
          .lexically_normal();
  bool threw = false;
  try {
    (void)calibration::shipped_speech_calibration_clip(executable);
  } catch (const std::runtime_error& error) {
    threw = std::string(error.what()).find(searched.string()) != std::string::npos;
  }
  require(threw, "a missing clip fails naming " + searched.string());
}

}  // namespace

int main() {
  test_shipped_clip_is_speech_audio();
  test_workloads_build_from_the_copied_clip();
  test_missing_clip_names_the_path_searched();
  std::cout << "speech calibration clip tests passed\n";
  return 0;
}
