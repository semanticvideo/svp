# Changelog

All notable changes to the SVP reference tools are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the tools follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
The SVP specification under `spec/` is versioned on its own; each release
names the specification version it implements.

Until 1.0.0, a minor version may change command-line options, the worker
protocol, or output details; a patch version only fixes defects.

## [Unreleased]

## [0.5.0] - 2026-12-29

### Added

- Every package records audio signal health for each original audio stream:
  per 400 ms window, the sample peak, clipped runs, clicks, DC offset, and how
  closely the channels match, plus the peak at the very start and end of each
  stream (`media/audio/signal_health.jsonl` and its summary).
- Every package records picture health: spans of black, frozen, flashing,
  crushed, and clipped picture, measured on a scan of every frame
  (`media/video/picture_health.jsonl` and its summary). Flashing follows the
  WCAG 2.3.1 general flash threshold.
- Every package records camera shake: spans of measured camera jitter, as a
  share of the picture and as visual angle, marked where it reaches the
  smallest movement a viewer can see (`media/video/camera_shake.jsonl` and
  its summary).
- Each shot names its main camera motion: static, pan, tilt, zoom in, zoom
  out, or roll.
- `svp-validator` checks the audio signal health, picture health, and camera
  shake records.
- `tools/svp-bench` compares the build time, memory, and output of two
  installs on the same clips, and reports a change only when it is beyond run
  to run noise.

### Changed

- Packages made by earlier releases lack the signal health, picture health,
  and camera shake files, so strict validation reports them as incomplete.
  Rebuild them from their source media.
- Shots are found on a scan of every frame: hard cuts, fades, dissolves, and
  cuts through black, each at its exact frame, instead of one shot for the
  whole video. Long black at the start or end is a shot of its own, and
  scenes group shots by color.
- The RC2 specification is published as Markdown only. The generated Word
  and PDF copies and their release zip are gone.

### Fixed

- Tracked people and objects keep the same identity across the 20-second
  tracking windows at the default quality, instead of starting over as new
  entities at each window boundary.
- Shot frames and keyframes are taken from the right time when a video's
  picture starts after the start of its file.

## [0.4.0] - 2026-12-16

### Added

- Builds embed every transcript chunk, scene, and entity primary crop, beside
  the visible text and shot keyframes, and the package index holds the
  vectors for search. `--transcript-chunk-embeddings`, `--scene-embeddings`,
  and `--entity-crop-embeddings` take `off` to leave a category out; the
  package records the omission and still validates.
- Every speaker who talks long enough gets a voice embedding, measured where
  nobody else talks over them. It is on by default and needs sherpa-onnx and
  the diarization model, also with `--force-single-speaker`.
  `--voice-embeddings=off` builds without it.
- `--face-capture=on` records where and when a face is seen and keeps up to
  three small pictures of each appearance. It is off by default. The package
  names nobody, does not say that two appearances are the same person, and
  stores no face-matching data. The pictures travel with the package and
  every sidecar, copy, and export made from it.
- Frame records list the source frames they were made from, with each
  frame's exact presentation time.
- `svp-validator` checks embeddings and their coverage, speaker voice
  evidence, face appearances, source frame times, transcript language, and
  index rows, in packages and in SVPI sidecars that carry them.
- `SVP_MEASURE=1` writes developer timing logs, and `SVP_MEASURE_DIR` adds
  private capture files.

### Changed

- Packages and SVPI sidecars made by earlier releases do not carry every
  embedding the specification now requires, so strict validation reports
  them as incomplete. Rebuild them from their source media.
- A build interrupted under an earlier release cannot be resumed. Start it
  again with `--fresh`.
- Face appearances need two more models. Run `svp-models-tool install` again
  to add them to an existing model cache.
- A build that cannot write a required embedding fails instead of leaving it
  out.
- Packages and SVPI are validated as private drafts. One that fails strict
  validation is never published, and whatever was at the destination stays
  unchanged.
- Text embeddings follow the model's search contract, so their vectors cannot
  be compared with those from earlier releases. Queries need the
  `search_query: ` prefix.
- Distributed builds start work while workers are still receiving the source,
  give ready work to idle Macs first, and share entity crop embeddings.
  `--require-workers` waits for that many eligible workers and checks again
  before publishing.
- OCR evidence crops at the same timestamp share one decode, and visual
  tracking starts as soon as its inputs are ready.
- Very long texts are embedded only when they fit in the Mac's free memory.
- FFmpeg and ffprobe 6.0 or newer are required. The release includes its own.

### Fixed

- Videos with an audio stream FFmpeg cannot decode, such as iPhone spatial
  audio recordings, build from the streams it can decode. The package lists
  the ones left out.
- Transcript times are correct when a video's only audio stream starts before
  or after its picture.
- Speakers are told apart by their own voice. When that is not possible
  because the voice model is missing or fails, the build stops, or uses the
  marked single-speaker fallback with `--allow-fallback-diarization`.
- A transcript without words is labeled as having no speech, or speech in an
  undetermined language, instead of English.
- A build whose video frames cannot be read stops with the reason instead of
  writing placeholder frames, shots, and colors.
- Visual tracking no longer asks for frames past the end of a video, and a
  tracking window with a missing frame fails instead of passing as complete.
- `--resume` reruns everything that depends on a damaged result, not only the
  damaged part.
- `svp-validator` reports index rows and block records that disagree with the
  package, and a small block that claims millions of values no longer makes it
  use gigabytes of memory.

## [0.3.0] - 2026-12-09

### Added

- The JSON run report (`--run-report`) lists the coordinator and each worker
  the build considered, including its outcome, address when reached, task
  counts, failed attempts, declined work, busy time, and data and bundles
  transferred. For `build`, the report also lists the output files left on
  disk with their paths, sizes, and roles, including under `--quiet`.
- JSON progress emits `artifact_written` for the `.svp` package and any
  resized media the build keeps beside its output.

### Changed

- Builds that schedule model-backed work report `model_cache_preflight`
  while verifying the model cache before `media_probe`. The
  `source_fingerprint` stage reports bytes hashed. Distributed builds open
  `worker_preparation` immediately after fingerprinting to cover planning
  and preparation before `worker_supply`. The `coordinator_calibration`
  stage names each task type as the coordinator measures it.
- The `transport_embed` progress stage starts before the builder rechecks
  the SVPI and its media binding, so it covers those checks as well as
  embedding. If those checks fail, progress closes the stage with
  `stage_failed`.

### Fixed

- Distributed speech recognition and speaker diarization calibrate on a
  bundled speech recording, so calibration works without a logged-in desktop
  session. If the recording is missing, calibration reports the path it
  checked.
- `build` and `interlace create` exit 1 when the SVPI they write fails strict
  validation. `interlace recombine` also exits 1 if its package fails strict
  validation and leaves the package available for inspection.
- Embedded SVPI builds lock the output's recovery journal for the entire
  build. After an interruption, `--resume` continues building the sidecar
  or retries just the embedding if the sidecar is complete. The builder
  refuses an existing embedding work directory unless its recovery journal
  establishes ownership. Embedded `interlace create-batch` items start
  fresh on each run.
- Embedded SVPI builds reject unsupported containers and mismatched output
  suffixes before analysis with exit status 2.
- SVPI sidecar and embedded builds honor `--quiet`, including in
  `build-batch`. An interrupted embedded build returns the signal-based exit
  status, and `build-batch` reports interrupted embedded items as cancelled.
- Forced cancellation removes temporary build files, including calibration
  scratch files and the temporary file used to write embedded output.
  Embedded and stripped media outputs use the permissions set by the umask.
- Media-binding verification uses the same ffprobe as the rest of the
  command, including the one bundled with a release, so its duration and
  container checks also run when ffprobe is not on `PATH`.

## [0.2.0] - 2026-12-08

### Changed

- Worker protocol 1.4: a worker reports that it is still working while it
  verifies, stores, or installs what the coordinator sent. Each side uses
  the reports only when the other speaks 1.4.

### Fixed

- A worker that freezes while it verifies, stores, or installs what the
  coordinator sent is cut off at the supply stall limit, as at every other
  wait. Before, the coordinator waited for that work with no limit.
- A distributed build reports a `worker_calibration` progress stage while
  its supplied workers restart on a new runtime and are calibrated. Before,
  progress went silent for minutes after `worker_supply` on the first build
  after a runtime update, or with a new worker.

## [0.1.0] - 2026-12-07

The first versioned release of the SVP reference tools. It implements the
SVP v1.0 RC2 specification.

### Added

- `svp-builder` builds validator-clean `.svp` packages, SVPI sidecars, and
  embedded SVPI from local media: media probe, audio (speech-to-text and
  speakers), OCR and visible text, color, visual entities and tracking,
  text embeddings, and the index.
- Distributed builds across any number of Apple Silicon Macs, sized by each
  Mac's measured capacity, with the same output however many Macs ran.
  Workers are found over Bonjour or from a peers file (`--peers-file`,
  `SVP_PEERS_FILE`), and `--max-workers` caps how many a build uses.
- Workers relay a build's source from one to the next, so the coordinator
  sends it once instead of once per worker.
- Interrupted builds resume from their recovery journal (`--resume`).
- `svp-validator` and `svp-inspector` validate, inspect, and export
  packages and SVPI sidecars.
- `svp-models-tool` installs and checks the reference model bundles.
- Release packages for macOS on Apple Silicon: the tools with a runtime
  bundle of FFmpeg, sherpa-onnx, and ONNX Runtime, their third-party notices
  and source, checksums, and a signed build provenance attestation.

[Unreleased]: https://github.com/semanticvideo/svp/compare/v0.5.0...HEAD
[0.5.0]: https://github.com/semanticvideo/svp/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/semanticvideo/svp/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/semanticvideo/svp/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/semanticvideo/svp/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/semanticvideo/svp/releases/tag/v0.1.0
