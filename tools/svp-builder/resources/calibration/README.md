# Speech calibration clip

`speech-calibration.wav` is the speech clip svp-builder's capacity
calibration runs on, for ASR chunk batches and diarization windows. Every
Mac measures the same bytes, so the measurements of different Macs compare
like for like.

This recording was made for SVP's capacity calibration and is included with
permission. It is licensed under the Apache License 2.0, like the rest of
SVP's implementation (`LICENSES.md`).

It is one speaker reading the passage in `kSpeechCalibrationPassage`
(`tools/svp-builder/src/calibration/speech_calibration_clip.hpp`) at an even
pace, about 30 seconds long. It was converted with FFmpeg to SVP's analysis
audio format: 16 kHz mono PCM16 (s16le) WAV, written bitexact with no
metadata.

It ships with SVP's runtime data at `share/svp/calibration/` beside the
installed tools (`cmake/SvpInstall.cmake`). A coordinator installed with a
runtime bundle (as releases are) also carries it in the runtime it sends its
workers; a runtime sent from an install without a bundle holds only the
tools. svp-builder copies it for each calibration.
When the file is missing, the audio calibration fails and names the path
it searched; no other clip stands in for it.
