# Speech calibration clip

`speech-calibration.wav` is the speech clip svp-builder's capacity
calibration runs on, for ASR chunk batches and diarization windows. Every
Mac measures the same bytes, so the measurements of different Macs compare
like for like.

ASR calibration records the cost outside chunk processing on the first and
repeat batches, and records the calibration WAV size. Calibration jobs ask
for the chunk timing through the optional boolean `measure_chunks`. Normal
build tasks omit it. The planner uses the timings, available slots, throughput,
and input bytes to estimate whether splitting reduces the total time. Older
timing records can still be read, but a record without the WAV size cannot
price a split. The calibration settings key selects fresh ASR measurements
when an older policy was used.

This recording was made for SVP's capacity calibration and is included with
permission. It is licensed under the Apache License 2.0, like the rest of
SVP's implementation (`LICENSES.md`).

One speaker reads the transcript below at an even pace, about 30 seconds long.
It was converted with FFmpeg to SVP's analysis
audio format: 16 kHz mono PCM16 (s16le) WAV, written bitexact with no
metadata.

It ships with SVP's runtime data at `share/svp/calibration/` beside the
installed tools (`cmake/SvpInstall.cmake`). A coordinator installed with a
runtime bundle (as releases are) also carries it in the runtime it sends its
workers; a runtime sent from an install without a bundle holds only the
tools. svp-builder copies it for each calibration.
When the file is missing, the audio calibration fails and names the path
it searched; no other clip stands in for it.

## Transcript

This recording measures how quickly a computer can turn speech into text.
It reads a short passage at an even pace, with ordinary words and a few numbers, such as twelve, forty seven, and three hundred.
Each sentence is long enough to give the recognizer real work, and the pauses between them are short.
The same words are read every time, so every machine hears exactly the same sound.
When the passage ends, the measurement is complete, and the result decides how much work each machine is given.
