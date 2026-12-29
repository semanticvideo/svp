# SVP Packages / Libraries

Shared implementation modules should live here.

Current modules:

## svp-core

Core data types, IDs, timestamps, hash utilities, and common enums.

## svp-media

Media probing, canonical timing, rational timebase handling, and ingest plans.
`audio_decoder_availability.cpp` is the one place that decides which audio
streams can be decoded: it compares the probe with `ffmpeg -codecs` from the
FFmpeg the build uses. The builder's `source_audio_decoders.cpp` runs it
straight after the probe, so every plan, here and on paired Macs, starts from
the same answer. `command_output.cpp` runs the commands both files read.

## svp-audio

Audio extraction planning/execution, waveform envelopes, VAD/ASR execution
boundaries, Whisper transcript records, speaker records, diarization
boundaries, and diarization fallback reporting.

The full `.svp` build path may stage extracted audio streams and analysis WAV
files because SVP is a self-contained package. SVPI sidecars must not package
replayable source-derived audio; that filtering happens in `svp-package`.
`audio_extraction_plan.cpp` plans the streams that have a decoder, and
`undecodable_audio_record.cpp` writes the others into `audio_absence.json` as
`undecodable_audio_streams` (RC2 §10.2). A stream that has a decoder but fails
to decode stays a failed extraction.
Loudness, spectrum, and signal health (RC2 §10.5 to §10.7) are measured on
each extracted original stream at its native rate and channels.
`signal_health_analyzer.cpp` records sample peak, clipped runs, clicks, DC
offset, and inter-channel correlation per 400 ms window, under the detector
policy in `signal_health_policy.hpp`, which the summary and processor record
repeat.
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
`embedding_generation.cpp` embeds text and images, and the files under
`embedding_generation/` prepare each kind's input: `scene_text_input.cpp` and
`scene_visual_embedding.cpp` for scenes, `shot_keyframe_embedding.cpp` for
keyframes, and `entity_crop_*.cpp` for entity crops. There
`entity_crop_embedding_work.cpp` embeds the crops, here or through a
dispatcher, `entity_crop_batch.cpp` crops a batch with shared decodes,
`entity_crop_decode_groups.cpp` finds the crops that share one,
`entity_crop_frame_source.cpp` decodes the frames, stopping a window's replay
after the last one needed, `entity_crop_lanes.cpp`
chooses how many groups run at once where the embedding join decodes them
itself, and `entity_crop_input.cpp` builds the model input. A dispatched task
decodes one group at a time, and `tasks/src/source_decoder_memory.cpp`
estimates what its decoder adds to the task's memory.
`visual_entity_window_ownership.cpp` records and recovers which tracking
window produced a region. `parallel_group_memory.cpp` owns the memory
check that evidence crops and entity crops make before starting another
parallel group.
`face_capture/` finds faces and links them into appearances (RC2 §13.5).
`face_capture_policy.hpp` owns every value that decides which faces a package
holds, `face_sampling.cpp` picks the tracker samples to look at, and
`face_geometry.cpp` and `face_record_names.cpp` own the recorded boxes and
names; the validator uses the same files. `face_window_capture.cpp` takes the
faces of one tracking window, and `face_appearance_builder.cpp` links them in
window order. The vectors that tell two faces apart end there and never reach
the package. `multi_output_command.cpp` runs the one ffmpeg process that feeds
both the tracker and face capture, and `visual_entity_window_reduction.cpp`
folds both.
`source_frames_output.cpp` asks ffmpeg which source frame stands behind every
decoded picture, from the decoder's time and the log of every packet before
and after ffmpeg's time shifts, and `source_frame_id.cpp` gives its time in
the primary video stream. `frame_catalog.cpp` keeps those frames next to the
sampling time a record is known by, and svp-package's
`frame_source_identity.cpp` writes them (RC2 §12.1).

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
`face_artifact_writer.cpp` writes the face records, pictures, and capture
record, and `face_entity_writer.cpp` adds each face's entity and track once
the other entities are final.
The builder creates the draft under the recovery journal when that directory
is outside staging and on the destination filesystem. Otherwise it creates
the draft alongside the destination. Both staging walks exclude the draft
directory. Successful publication removes the private directory.
`index_writer.cpp` uses an in-memory rollback journal and avoids syncing each
row on the rebuildable staging index. It closes SQLite before hashing the
index file for the manifest.

The embedding rules the builder and the validator share live here, so both
derive the same sources. `embedding_coverage_category.cpp` lists the required
categories and the switch that may omit each. `transcript_chunk_policy.cpp`
and `entity_primary_crop_policy.cpp` choose the chunks and the crops, and
`transcript_chunk_records.cpp` writes the chunk records.
`embedding_processor_ids.hpp` names the chunk and crop processor records.
`vision_embedding_commit.cpp` writes the sets, index rows, and blocks, and the
`*_embedding_references.cpp` files set the references on the owning records.
In the builder, `embedding_categories/` has one producer per unit and
`package_embedding_stage.cpp` joins them.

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

SVPB binary block header parsing, validation, and hash verification, and
payload decompression: a whole payload (`block_payload.hpp`), or parts of one in
bounded memory (`block_payload_reader.hpp`).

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
  not the manifest's `sections`. A core-only sidecar needs no embeddings;
- for any sidecar, the `undecodable_audio_streams` checks of a full package
  (`undecodable_audio_validation.cpp`, RC2 §23.8).

`embedding_validation.cpp` runs the embedding checks. Each category has its own
`*_embedding_validation.cpp`, `embedding_coverage_validation.cpp` compares the
rows with the sources each package requires, and
`embedding_processor_records.cpp` checks the chunk, crop, and scene processor
records. `embedding_record_validation.cpp` decodes a row's vector only when the
row has a block slot of its own and the dimension of its set's contract, and
`embedding_vector_reader.cpp` streams those vectors one at a time, so a small
hostile block cannot make the validator hold more than its rows could need.

`block_index_record.hpp` in `svp-package` compares a block index record with the
header of its block. The index writer uses it for every layer, and here
`spatial_block_record_validation.cpp` uses it for depth and mask records and
`embedding_record_validation.cpp` for embedding rows.

`spec_assets.cpp` lists every registry and schema the validators read. A missing
one makes the report unreadable, not the package invalid, for an SVP, a
semantic SVPI, and a semantic SVPI embedded in a media file alike.
