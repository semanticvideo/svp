# SVP Packages / Libraries

Shared implementation modules should live here.

Current modules:

## svp-core

Core data types, IDs, timestamps, hash utilities, and common enums.

## svp-media

Media probing, canonical timing, rational timebase handling, and ingest plans.

## svp-audio

Audio extraction planning/execution, waveform envelopes, VAD/ASR execution
boundaries, Whisper transcript records, speaker records, diarization
boundaries, and diarization fallback reporting.

The full `.svp` build path may stage extracted audio streams and analysis WAV
files because SVP is a self-contained package. SVPI sidecars must not package
replayable source-derived audio; that filtering happens in `svp-package`.
In `svp-audio/tasks`, ASR calibration tasks can request chunk timings with the
optional boolean `measure_chunks`. Ordinary ASR tasks keep their original
parameter shape.

## svp-vision

OCR/text observations, numeric extraction, evidence crops, color observations,
frame sampling, depth generation, embeddings, masks, and visual entity support.
`visual_entity_sampling.cpp` plans cadence-aligned windows up to the decoder's
exclusive rounded EOF. `visual_entity_window.cpp` requires a complete decode
before tracking. See [Visual Entity Tracking](../docs/visual_entity_tracking.md).
`visual_entity_grabcut.cpp` runs independent outlines from a bounded queue
and returns masks in region order. The builder's `tracking_window_plan.cpp`
creates the distributed window graph and preserves older schedules on resume.
`evidence_crop_batch.cpp` shares decoding across same-timestamp crops and
keeps results in input order. `ocr_generation/crop_hardening.cpp` selects
local parallelism or the ordered path required by a finite crop budget.

## svp-models

Model cache, manifest, hash, verification, lock-file, and ONNX Runtime session
handling.

## svp-exec

Execution contracts for distributed builds: `ArtifactRef`, `TaskSpec`, and
`TaskResult` records with their canonical JSON codecs, `parameters_blake3`,
`cache_key` (RC2 §20.3), and `output_digest` constructions, the
transport-independent frame codec, and the task type registry. It also holds
the build storage layer: the global content-addressed cache (`CasStore`, RC2
§20.3 roots, `blobs/b3/<2 hex>/<62 hex>`, verified writes, LRU eviction with
pins, RC2 §20.5.2 non-fatal errors) and the RC2 §20.4 recovery journal
(`RecoveryJournal`: `<output>-journal/` with `build.sqlite` in WAL mode,
verified artifact commits, resume, and §20.5.1 cleanup).
`scheduler_dispatch.cpp` places queued work on eligible executors, preferring
lower active lease counts and preserving executor order on ties.

On Apple platforms `svp-exec/remote` adds the TLS-PSK transport with Bonjour
discovery and the `RemoteExecutor`, and `svp-exec/worker` adds worker pairing
and the worker agent: the HELLO / runtime / blob protocol, memory admission,
the pairing store, launchd job and install-script generation, the runtime and
model-bundle stores on a worker, and the agent session that runs a verified
runtime's session process (`svp-builder workers ...`, `svp-builder worker
serve`).
`worker/src/blob_receiver.cpp` verifies and persists incoming chunks, and
`worker/src/chunk_forward.hpp` overlaps receiving and forwarding along the
relay. The builder's `worker_preparation.cpp` tracks source supply and
calibration, and `fleet_executors.cpp` exposes each worker's available slots
to the scheduler as it becomes eligible for work.

## svp-progress

Builder progress events, renderers, and original stderr access. The same
module owns the `SVP_MEASURE=1` opt-in switch and timing log format.
`measurement_file.cpp` creates and bounds private binary capture files.
`svp-exec` produces scheduler receipts and `svp-vision` records inline
tracking outcomes, using the same window codec as distributed tasks.

## svp-package

ZIP64 package reading/writing and required layout handling for both `.svp` and
`.svpi`.

Important responsibilities include:

- Full SVP package writing with embedded `media/original/`.
- SVPI package writing without `media/original/`.
- SVPI media policy for forbidden replayable derivatives.
- Media binding creation/parsing/verification.
- Timeline, entity, relationship, provenance, validation-report, and index
  foundation writers.

`package_writer.cpp` closes and publishes `.svp` archives. For the builder's
validated draft, `package_entries.cpp` keeps the unchanged ZIP prefix and
replaces the suffix at the report's sorted position. The builder owns the
draft lifetime in `tools/svp-builder/src/package_draft.cpp`.
The builder creates the draft under the recovery journal when that directory
is outside staging and on the destination filesystem. Otherwise it creates
the draft alongside the destination. Both staging walks exclude the draft
directory. Successful publication removes the private directory.
`index_writer.cpp` uses an in-memory rollback journal and avoids syncing each
row on the rebuildable staging index. It closes SQLite before hashing the
index file for the manifest.

SVPI media policy lives in:

```text
packages/svp-package/include/svp/package/svpi_media_policy.hpp
packages/svp-package/src/svpi_media_policy.cpp
```

The policy intentionally allows non-replayable observations such as
`media/audio/waveform.jsonl`, `media/audio/audio_absence.json`, transcript
records, OCR evidence crops, block streams, SQLite indexes, and JSON/JSONL
records while rejecting replayable audio/video/muxed media by path and
case-insensitive media extension.

## svp-blocks

SVPB binary block header parsing, validation, and hash verification.

## svp-query

SQLite-backed query reading, package layer listing, transcript/OCR/color query
helpers, relationship listing, graph traversal, node summaries, and graph
health diagnostics.

## svp-validation

Validation report model, validation code registry, status computation, SVP
package validation, SVPI structure validation, index checks, text/color checks,
diarization checks, block-stream checks, and equivalence reporting.

SVPI validation currently enforces:

- required `mimetype`, `manifest.json`, `media_binding.json`, provenance, and
  index spine;
- `manifest.json` with `format: "svpi"`;
- `svpi.media_identity.v0.1` binding contract;
- no `media/original/`;
- no replayable source-derived audio/video/muxed media
  derivatives;
- for a semantic sidecar, one with a file in any observation section, the
  embedding checks a full package gets: the embedding block stream, the
  records and references, the coverage RC2 requires
  (`provenance/embedding_coverage.json` records any omission), the required
  SQLite index tables, and the embedding rows of the index. The files decide,
  not the manifest's `sections`. A core-only sidecar needs no embeddings.
