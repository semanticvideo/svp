# Changelog

All notable changes to the SVP reference tools are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the tools follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
The SVP specification under `spec/` is versioned on its own; each release
names the specification version it implements.

Until 1.0.0, a minor version may change command-line options, the worker
protocol, or output details; a patch version only fixes defects.

## [Unreleased]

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

[Unreleased]: https://github.com/semanticvideo/svp/compare/v0.2.0...HEAD
[0.2.0]: https://github.com/semanticvideo/svp/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/semanticvideo/svp/releases/tag/v0.1.0
