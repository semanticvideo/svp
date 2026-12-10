# Changelog

All notable changes to the SVP reference tools are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the tools follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
The SVP specification under `spec/` is versioned on its own; each release
names the specification version it implements.

Until 1.0.0, a minor version may change command-line options, the worker
protocol, or output details; a patch version only fixes defects.

## [Unreleased]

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

[Unreleased]: https://github.com/semanticvideo/svp/compare/v0.3.0...HEAD
[0.3.0]: https://github.com/semanticvideo/svp/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/semanticvideo/svp/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/semanticvideo/svp/releases/tag/v0.1.0
