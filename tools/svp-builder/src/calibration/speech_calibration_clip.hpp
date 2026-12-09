#pragma once

// The speech clip the audio capacity calibration runs on
// (audio_capacity_workloads.hpp): a fixed recording that ships with SVP
// (tools/svp-builder/resources/calibration, installed by
// cmake/SvpInstall.cmake into <prefix>/share/svp/calibration and staged in
// the build tree by cmake/SvpRuntimeResources.cmake). It is already in the
// analysis format (16 kHz mono PCM16 WAV), so every Mac and every account
// gets the same bytes without rendering or converting anything. The
// coordinator copies it; workers receive the coordinator's clip bytes.

#include <filesystem>
#include <string_view>

namespace svp::builder::calibration {

// What the clip says: one speaker reading this passage at an even pace.
// About half a minute of plain English, so it spans several ASR chunks of
// the fixed grid and stays inside one diarization window.
inline constexpr std::string_view kSpeechCalibrationPassage =
    "This recording measures how quickly a computer can turn speech into text. "
    "It reads a short passage at an even pace, with ordinary words and a few numbers, "
    "such as twelve, forty seven, and three hundred. "
    "Each sentence is long enough to give the recognizer real work, "
    "and the pauses between them are short. "
    "The same words are read every time, so every machine hears exactly the same sound. "
    "When the passage ends, the measurement is complete, "
    "and the result decides how much work each machine is given.";

// The installed layout: svp-builder in <prefix>/bin, SVP's data in
// <prefix>/share/svp. A single-configuration build tree stages the clip at
// the same place relative to svp-builder (cmake/SvpRuntimeResources.cmake).
// A worker runtime built from an installed runtime bundle carries the clip
// at the same place (cmake/SvpInstall.cmake adds it to the runtime
// manifest); a runtime sent from a build without a bundle carries only the
// tools, so a worker running it finds no clip and its audio calibration
// fails with the path searched.
inline constexpr std::string_view kSpeechCalibrationClipFromExecutableDir =
    "../share/svp/calibration/speech-calibration.wav";

// The shipped clip next to `executable`, which must already be the real
// (symlink-resolved) executable path. Throws std::runtime_error naming the
// path searched when no clip is there.
[[nodiscard]] std::filesystem::path shipped_speech_calibration_clip(
    const std::filesystem::path& executable);

// Copies `shipped_clip` into `directory` under its own file name and returns
// the copy's path. Throws std::runtime_error when the copy fails.
[[nodiscard]] std::filesystem::path copy_speech_calibration_clip(
    const std::filesystem::path& shipped_clip, const std::filesystem::path& directory);

// The clip shipped with the running svp-builder, copied into `directory`.
// `ffmpeg` is unused: the parameters are those of every calibration clip
// writer (CalibrationClipFile::Writer in workers/ocr_calibration_runs.hpp),
// and this clip needs no conversion. Throws std::runtime_error when the
// running executable or its clip cannot be found, or the copy fails.
[[nodiscard]] std::filesystem::path write_speech_calibration_clip(
    const std::filesystem::path& ffmpeg, const std::filesystem::path& directory);

}  // namespace svp::builder::calibration
