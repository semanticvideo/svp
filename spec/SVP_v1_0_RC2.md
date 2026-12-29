# Semantic Video Package (SVP) v1.0 Release Candidate 2

**A strict open standard for storing machine-readable observations of time-based media**

**Status:** Release Candidate 2, OCR and structured color observation revision  
**Date:** 2026-06-19  
**Editor:** SVP Working Draft  
**Specification license:** CC0-1.0  
**Reference implementation license:** Apache-2.0  
**Package extension:** `.svp`  
**Detached signature extension:** `.svpsig`  
**Reference model bundle extension:** `.svpmodel`  
**MIME type target:** `application/vnd.svp+zip`

## Revision history

| Draft | Date | Notes |
| --- | --- | --- |
| 0.1 | 2026-06-18 | First standards-style draft defining SVP Core, package layout, reference stack, validation rules, query model, governance, and conformance classes. |
| 0.2 | 2026-06-18 | Adds reference execution DAG, BLAKE3 content-addressable memoization, resumable recovery journal, SVP binary block headers, package compression rules, and stricter validation for binary payloads. |
| 0.3 | 2026-06-18 | Clarifies deterministic equivalence, adds optional overlapping-speech word metadata, defines valid degenerate visual-source outputs, adds reader/validator release sequencing guidance, and standardizes forward compatibility for future label schemas. |
| 0.4 | 2026-06-18 | Resolves canonical raster policy for non-16:9 media, defines logical SQLite equivalence, adds cache and journal lifecycle rules, reserves binary block type codes, replaces transcript language strings with a stable language object, and standardizes machine-readable validation reports and codes. |
| 0.5 | 2026-06-19 | Resolves the SQLite equivalence contradiction for tolerance-governed payloads and vectors, requires even canonical raster dimensions, and expands cross-platform fixture testing to verify payload and SQLite equivalence together. |
| 0.6 | 2026-06-19 | Defines exact rational timestamp rounding, adds optional detached `.svpsig` authenticity sidecars, requires a machine-readable validation-code registry, requires per-layer equivalence metrics, keeps word-level language out of v1.0 Core, and defines native SVP Model Bundles for reference model distribution without Python runtime requirements. |
| RC1 | 2026-06-19 | Resolves final release-candidate blockers: defines `index/index_manifest.json`, separates authenticity findings from Core status and exit codes, unifies canonical model IDs, expands the model-bundle manifest contract, and adds `index-manifest.schema.json`. |
| RC2 | 2026-06-19 | Adds first-class OCR/visible-text observations and structured color observations to SVP Core; defines package paths, schemas, registries, validation codes, index/query tables, provenance rules, builder roadmap changes, fixture requirements, and implementation pause guidance before Phase 03+. |
| RC2 | 2026-09-18 | Adds measured audio loudness observations to SVP Core: `media/audio/loudness.jsonl` per-window ITU-R BS.1770 records and `media/audio/loudness_summary.json` per-stream integrated loudness, loudness range, and true peak, with required schemas, validation rules, and provenance requirements. |
| RC2 | 2026-09-18 | Adds measured audio spectrum observations to SVP Core: `media/audio/spectrum.jsonl` per-window IEC 61260 octave-band energy records and `media/audio/spectrum_summary.json` per-stream band statistics, with required schemas, validation rules, and provenance requirements. |
| RC2 | 2026-10-26 | Adds optional capture metadata to provenance: `provenance/capture.json` records the camera and its serial number, lens, recording time, start timecode, and location as the source file's own metadata states them, with `capture.schema.json` and validation rules. |
| RC2 | 2026-12-14 | Settles required embedding coverage (Section 16.2): embedding record model fields, the block-local `vector_index` slot and the meaning of `block_blake3`, transcript chunk records (`transcript/chunks.jsonl`), scene and entity primary crop inputs, speaker voice embeddings and voice observation records (`transcript/speaker_voice_observations.jsonl`), the versioned text, vision and voice model contracts, the embedding coverage record (`provenance/embedding_coverage.json`), the `vec0` vector table declaration and dimension scope, sqlite-vec shadow-table handling and `rowid` in the logical row stream, input-paired equivalence for re-compressed embedding blocks, the absolute `payload_offset`, the canonical block manifest bytes, the unit-norm tolerance, blocked transcripts in coverage, and the `transcript.json` status values. Adds `transcript-chunk-record.schema.json`, `embedding-coverage.schema.json`, `embedding-set.schema.json`, `embedding-index-record.schema.json`, `speaker.schema.json`, and `speaker-voice-observation.schema.json`, with the `EMBEDDING` validation-code family. |
| RC2 | 2026-12-14 | Approved Core exceptions recorded in Section 32: removes "Every relationship text projection" from required embedding coverage, and lets a builder skip a required embedding category only by recorded request (`omitted_by_request`). |
| RC2 | 2026-12-15 | Approved optional layer recorded in Section 32: face appearances (Section 13.5). A builder may record where faces were detected, group them into anonymous appearances within one shot, and keep a few face pictures per appearance. The layer is off by default, names nobody, and stores no face fingerprint. `provenance/face_capture.json` (Section 18.4) states whether it ran. Adds `face-appearance.schema.json`, `face-detection.schema.json`, `face-snapshot.schema.json`, and `face-capture.schema.json`, with the `FACE` validation-code family. |
| RC2 | 2026-12-15 | States how a strict validator checks the transcript language of a package without words (Section 11.2), from `asr_status`, `word_count`, and `speech_regions.jsonl`, and adds `ERR_TRANSCRIPT_LANGUAGE_INVALID`. The language rules themselves are unchanged. |
| RC2 | 2026-12-15 | States which source frames stand behind a frame record (Section 12.1): `pts_us` is the requested sampling time, and the new, versioned `source_identity` lists every source frame decoded for it, with its exact `pts` and `timebase` and the stages that used it. Adds the `ERR_FRAME_SOURCE_IDENTITY` validation code. |
| RC2 | 2026-12-15 | Records audio streams a builder has no decoder for (Section 10.2): they are listed with their codec in `undecodable_audio_streams` of `audio_absence.json` instead of being extracted, and the streams that can be decoded are analysed as usual. Adds `undecodable-audio-stream.schema.json` and the Section 23.8 validation rules. A source whose audio streams can all be decoded is unchanged. |
| RC2 | 2026-12-26 | Adds measured audio signal-health observations to SVP Core (Section 10.7): `media/audio/signal_health.jsonl` per-window sample peak, clipped runs, clicks, DC offset, and inter-channel correlation, and `media/audio/signal_health_summary.json` per-stream totals and edge peaks, under a normative detector policy. Adds `signal-health-observation.schema.json` and `signal-health-summary.schema.json` with the Section 23.9 validation rules. |
| RC2 | 2026-12-26 | Adds measured picture health observations to SVP Core (Section 10.8): `media/video/picture_health.jsonl` spans of black, frozen, flashing (WCAG 2.3.1 general flash threshold), crushed, and clipped picture, measured on a dense scan of every frame of the primary video stream, and `media/video/picture_health_summary.json` with the scan coverage and the threshold policy. Adds `picture-health-span.schema.json` and `picture-health-summary.schema.json` and the Section 23.10 validation rules. |
| RC2 | 2026-12-26 | Adds measured camera shake observations to SVP Core (Section 10.9): `media/video/camera_shake.jsonl` spans of camera jitter, measured on a motion raster of the same dense scan, with their amplitude and frequency and whether they reach a one arc minute shake limit, and `media/video/camera_shake_summary.json` with the coverage and the policy. Defines the `dominant_motion` values of a shot (Section 12.2). Adds `camera-shake-span.schema.json` and `camera-shake-summary.schema.json` and the Section 23.11 validation rules. |
| RC2 | 2026-12-26 | States what the shot fields mean (Section 12.2): shot coverage, the frames a shot names, each transition type, `visual_change_score`, `black_frame_ratio`, and that `dominant_motion` is left out when camera motion is not measured. Adds `shot_boundary` to the `sampled_by` stages (Section 12.1) and says that a scan which keeps no data for any single frame needs no frame records (Sections 5.4 and 12.1). |

## Normative artifacts for v1.0

A complete SVP v1.0 release should ship these artifacts together in one public repository:

```text
/spec/svp-v1.md
/spec/validation-codes.json
/spec/equivalence-profile.json
/spec/block-types.json
/spec/color-buckets.json
/spec/color-spaces.json
/spec/ocr-observation-types.json
/spec/svp-model-bundle-v1.md
/spec/svp-signature-v1.md
/schemas/*.schema.json
/reference/
/conformance/
/fixtures/
/models/
/samples/
/docs/
```

This document is the release-candidate seed for `/spec/svp-v1.md`.

`/spec/validation-codes.json`, `/spec/equivalence-profile.json`, `/spec/block-types.json`, `/spec/color-buckets.json`, `/spec/color-spaces.json`, `/spec/ocr-observation-types.json`, `/spec/svp-model-bundle-v1.md`, and `/spec/svp-signature-v1.md` are normative machine-readable companions to this document. `index-manifest.schema.json`, `text-region.schema.json`, `text-observation.schema.json`, `numeric-value.schema.json`, `text-absence.schema.json`, `color-observation.schema.json`, `color-summary.schema.json`, `color-absence.schema.json`, `loudness-observation.schema.json`, `loudness-summary.schema.json`, `spectrum-observation.schema.json`, `spectrum-summary.schema.json`, `signal-health-observation.schema.json`, `signal-health-summary.schema.json`, `undecodable-audio-stream.schema.json`, `picture-health-span.schema.json`, `picture-health-summary.schema.json`, `camera-shake-span.schema.json`, `camera-shake-summary.schema.json`, `capture.schema.json`, `transcript-chunk-record.schema.json`, `embedding-coverage.schema.json`, `embedding-set.schema.json`, `embedding-index-record.schema.json`, `speaker.schema.json`, `speaker-voice-observation.schema.json`, `face-appearance.schema.json`, `face-detection.schema.json`, `face-snapshot.schema.json`, and `face-capture.schema.json` are required in `/schemas`. If a registry file, schema file, and the prose conflict, the release is defective and MUST be corrected before a final v1.0 tag.

## RC2 change summary

RC2 is a release-candidate revision that adds two observation layers to SVP Core: OCR/visible text and structured color observations. It does not weaken any existing required section, required field, validator behavior, conformance class, timestamp rule, binary block rule, equivalence rule, or provenance rule.

RC2 makes six focused changes:

1. It makes visible text, OCR text regions, recognized text, and safely parseable numeric values first-class observations rather than labels.
2. It makes measurable color distributions first-class observations for scenes, shots, frames, regions, entities, and text regions.
3. It defines required package paths under `/text/` and `/colors/`, plus required schemas and registries for OCR observation types, color spaces, and color buckets.
4. It expands the SQLite index and query model so readers can search visible text, normalized visible text, numeric values, color bucket coverage, text-region foreground/background colors, and color coverage over time.
5. It expands validation behavior and validation-code registries so OCR and color records are schema-valid, reference-valid, provenance-backed, indexed, and queryable.
6. It updates the builder and implementation roadmap so Phase 03+ work pauses until OCR and color are wired into the validator, fixtures, index model, builder stages, and first-video trial acceptance checks.

The core principle is unchanged:

```text
SVP Core is strict.
OCR text is observation.
Measured color distribution is observation.
Labels are interpretation.
A visible string is not a semantic label.
A color percentage is not a claim about real-world material color.
A validator must be able to implement the spec without guessing.
```

## 1. Executive summary

SVP is a media package standard that turns video into a structured, queryable, agent-readable artifact. A normal video container stores pixels and sound over time. SVP stores the original video and audio plus the required observation layers a machine needs in order to reason about the media without repeatedly decoding and reanalyzing every frame.

The core idea is intentionally blunt:

```text
MP4 = pixels and audio over time
SRT = words over time
SVP = words, speakers, shots, scenes, entities, masks,
      depth, OCR text, color observations, embeddings,
      relationships, and indexes over time
```

SVP is not an AI product. SVP is not a video editor. SVP is not a folder of helper files. SVP is a standard package format.

The reference processor can use classical signal processing, classical computer vision, and bundled local models to produce required observations. The standard itself gives no special status to any AI vendor, cloud API, model provider, or editing app.

The v1.0 principle is strict:

**If a package does not contain the required core layers, it is not an SVP package.**

SVP Core requires all of the following:

```text
Original Video
Original Audio
Transcript
Word Timestamps
Speaker Segments
Shot Boundaries
Scene Boundaries
Entity Tracks
Spatial Regions
Relationships
Search Index
Depth
Masks
Embeddings
OCR / Visible Text
Numeric Values
Structured Color Observations
Manifest
```

Only one section is outside core:

```text
Labels
```

Labels are non-core because labels are interpretation. Everything else is the observation substrate.

## 2. Normative language

The key words **MUST**, **MUST NOT**, **REQUIRED**, **SHALL**, **SHALL NOT**, **SHOULD**, **SHOULD NOT**, **RECOMMENDED**, **MAY**, and **OPTIONAL** are to be interpreted as described in RFC 2119 and RFC 8174 when written in uppercase.

Lowercase words such as "may" and "should" are ordinary English.

## 3. Design philosophy

### 3.1 The standard is not the processor

The SVP standard defines what must exist in a valid package, how it is encoded, how it maps to time, how it is indexed, and how readers validate it.

A processor is merely one implementation that produces a valid package. A package can be produced by a CLI, desktop app, render farm, camera, archive system, local model, or human-assisted tool. It is valid only if the required SVP data exists and validates.

### 3.2 Observation is separate from interpretation

SVP Core stores observations:

```text
Entity track exists.
Entity appears at these coordinates.
Entity has this mask.
Entity has this relative depth distribution.
Entity overlaps another entity.
Speaker 0001 is active during this interval.
Word 538 starts at 84.120 seconds.
Text region 92 reads "$12.99" during shot 14.
Scene 004 has orange bucket coverage of 0.70 under the registered color-bucket rules.
```

SVP Labels store interpretations:

```text
Entity 84 is an iPhone.
Speaker 0001 is Dom.
This shot is a product beauty shot.
The visible string "$12.99" means this is an advertisement.
This scene feels warm.
```

The first group is core. The second group is labels.

### 3.3 Everything attaches to time

Every meaningful record in SVP maps to the presentation timeline. Words, speaker segments, shots, scenes, entity regions, masks, depth frames, embeddings, and relationships all exist over time.

SVP does not use vague timestamps. The normative time representation is integer microseconds from the start of the primary presentation timeline.

### 3.4 Everything has provenance

Every generated layer MUST include provenance. A reader must be able to answer these questions:

```text
What generated this record?
Which version generated it?
Which model or algorithm was used?
Which input records were used?
What confidence is attached?
Can this layer be rebuilt?
```

### 3.5 No remote dependency is required for conformance

A conforming SVP builder MUST NOT require a cloud AI API to generate a conforming package. The official reference builder is local-first.

### 3.6 The package is portable

An SVP file MUST be a single file for interchange. Internally, it is a ZIP64 package with a fixed layout, mandatory UTF-8 JSON and JSONL metadata, binary spatial chunks, and a mandatory SQLite index.

### 3.7 Labels and the face appearance layer are the only optional parts

SVP v1.0 has no core extension system and no plugin mechanism. A valid file contains the required core. Unknown root-level sections cause strict validation failure, except `/labels`.

v1.0 has two optional parts:

1. `/labels`, the only non-core section. It holds interpretation.
2. The face appearance layer (Section 13.5). It holds observations in files under the existing `entities/` section and adds no root section. It MAY be absent. When present, it MUST validate strictly.

A package without either part is a complete SVP Core package.

RC2 clarifies that `/text/` and `/colors/` are not labels. A visible string in a frame and a measured color distribution over pixels are observations. The package MUST NOT require a semantic interpretation such as "advertisement", "sunset", "warning", "brand", or "danger" for Core validity.

## 4. Scope and non-goals

SVP v1.0 defines:

1. The package container.
2. Required media assets.
3. Required transcript and word timing schema.
4. Required speaker segment schema.
5. Required shot and scene schema.
6. Required entity track schema.
7. Required spatial region schema.
8. Required depth and mask encodings.
9. Required relationship graph schema.
10. Required embedding schema.
11. Required OCR and visible-text schema.
12. Required structured color-observation schema.
13. Required search index schema.
12. Required provenance and validation rules.
13. A fixed reference processing stack.
14. A read-only query interface for apps and agents.
17. Open source governance and conformance expectations.

SVP v1.0 does not define:

1. A video editor UI.
2. A cloud service.
3. A vendor marketplace.
4. A model marketplace.
5. A general plugin system.
6. A required labeling model.
7. A replacement for Premiere, Final Cut, or Resolve project files.
8. A replacement for OpenTimelineIO.

OpenTimelineIO remains the chosen export target for editorial timeline interchange. SVP stores observations. OTIO stores editorial cut information.

## 5. Chosen reference stack

This section is concrete on purpose. These are the stack choices for the official reference implementation. There are no parallel alternatives in the reference stack.

Third-party builders can use different internals, but a third-party package is conforming only if the final `.svp` file passes strict validation.

### 5.1 Implementation language

**Choice:** C++20

**Build system:** CMake 3.28+  
**Dependency manager:** vcpkg manifest mode  
**CLI parser:** CLI11  
**Test framework:** Catch2  
**Desktop app later:** Qt 6 using the same C++ core library

Reasoning:

1. FFmpeg, OpenCV, ONNX Runtime, SQLite, zstd, and archive libraries all expose stable C or C++ APIs.
2. C++ avoids a fragile FFI core for high-volume video processing.
3. The same core can ship as a CLI, library, desktop app backend, and server process.
4. CMake plus vcpkg gives cross-platform builds for Windows, macOS, and Linux.

Reference repository layout:

```text
svp/
  spec/
    svp-v1.md
    schemas/
  reference/
    src/
      svp_core/
      svp_build/
      svp_validate/
      svp_query/
      svp_export/
    cli/
      svp.cpp
    tests/
      conformance/
      golden/
  conformance/
  samples/
  docs/
```

### 5.2 Media ingest

**Choice:** FFmpeg 8.1.x libraries and ffprobe-compatible stream inventory.

SVP uses FFmpeg for demuxing, decoding, stream inventory, timecode extraction, audio extraction, frame access, pixel format normalization, and derived analysis assets.

The reference processor MUST record exact FFmpeg library versions in `provenance/build.json`.

FFmpeg is chosen because it is the common open media plumbing across platforms. ffprobe is used as the behavioral baseline for machine-readable stream inventory.

### 5.3 Classical computer vision

**Choice:** OpenCV 4.x C++ API

OpenCV is used for:

```text
Color conversion
Feature detection
Sparse optical flow
Dense optical flow
Global camera motion estimation
RANSAC homography estimation
Kalman filtering
Background subtraction
Region generation
GrabCut-style mask refinement
Contour extraction
Morphological cleanup
```

The reference visual tracker is not a labeler. It produces persistent visual entities using motion, appearance, depth, and mask coherence.

### 5.4 Shot and scene boundaries

**Choice:** Native C++ implementation of PySceneDetect-style detector families.

SVP does not embed PySceneDetect as a runtime dependency. The reference processor implements the same detector families in C++:

```text
HSV content delta for hard cuts
Adaptive rolling-delta thresholding for fast motion
RGB intensity thresholding for fades and black frames
Y-channel histogram deltas for abrupt changes
Minimum scene length enforcement
```

Shot boundaries are low-level visual edits. Scene boundaries group shots into larger units using shot adjacency, visual similarity, audio continuity, speaker continuity, and transcript embedding changes.

The reference builder runs these detectors on the same scan of every frame that measures picture health (Section 10.8) and camera shake (Section 10.9), so the source is decoded once for all of them, and both call a frame black by the same rule, the one Section 10.8 states. It then decodes the first and last frame of each shot at the canonical analysis raster for the frame records that the shot names (Section 12.2).

### 5.5 Speech detection

**Choice:** Silero VAD ONNX through ONNX Runtime.

Silero VAD finds speech regions before transcription and diarization. The reference processor uses the ONNX path, not a PyTorch runtime. Speech intervals are written to `transcript/speech_regions.jsonl`.

### 5.6 Transcription and word timestamps

**Choice:** whisper.cpp with bundled local model `ggml-large-v3-turbo-q5_0.bin`.

The reference processor uses whisper.cpp for local transcription and word-level timestamps. The package stores word timings in integer microseconds and human-readable seconds strings. Integer microseconds are normative.

### 5.7 Speaker diarization

**Choice:** sherpa-onnx speaker diarization models.

The reference processor uses sherpa-onnx for speaker segmentation and speaker embeddings. Speaker IDs in SVP Core are anonymous:

```text
speaker_0001
speaker_0002
```

Human names are labels, not core.

### 5.8 Depth

**Choice:** Depth Anything V2 Small, Apache-2.0 model only.

Depth is required in SVP Core. The reference processor stores relative inverse depth maps at the canonical SVP analysis raster.

Depth Anything V2 Base, Large, and Giant are not used in the official reference processor because their published model license is noncommercial. The Small model is selected because it is published as Apache-2.0.

Depth in SVP v1.0 is relative, not metric. A value tells the machine what is closer or farther inside the observed frame. It does not claim real-world meters unless a future major version standardizes metric camera calibration.

### 5.9 Masks

**Choice:** OpenCV classical mask pipeline.

Masks are required. The reference processor produces masks without object labels using:

```text
Shot-local keyframe selection
Sparse KLT point tracks
Dense Farneback optical flow
Global camera motion compensation
Residual motion clustering
Depth-edge assisted segmentation
Color and texture region grouping
GrabCut refinement seeded by region boxes
Mask propagation through optical flow
Kalman-smoothed box and centroid tracking
Run-length encoded mask storage
```

The mask pipeline does not need to know what an entity is. It only needs to track coherent visible regions through time.

### 5.10 Embeddings

**Choice:** Nomic Embed Text v1.5 and Nomic Embed Vision v1.5.

SVP v1.0 requires embeddings. The reference processor uses Nomic text and vision embeddings because they are open, local, Apache-2.0, 768-dimensional, and designed to share a text and vision latent space.

Embeddings are stored as normalized float32 vectors. All embedding records MUST include `model_id`, `model_bundle_id`, `model_blake3`, `dim`, `normalization`, and `input_ref`.

The reference model set MUST pin the exact model revision, exact files, BLAKE3 hashes, license text, preprocessing contract, postprocessing contract, and output dimensionality. The builder MUST NOT fetch a moving `latest` model during a build.

Embedding record model fields (Section 16.2.1) have these meanings, and the embedding set that a record references MUST carry the same values:

1. `model_id` is the canonical model ID (Section 8.1).
2. `model_bundle_id` is the exact pinned bundle ID (Section 5.11.1.2).
3. `model_blake3` is the bundle digest, equal to `bundle_blake3` of that bundle in the reference model set and in `provenance/model_hashes.jsonl`.
4. `dim` is the vector dimension. Embedding sets and index rows also carry `dimension` (Section 16). When both are present they MUST be equal.
5. `normalization` names the final vector normalization. For every v1.0 reference set it is `l2`.

A builder MUST resolve each embedding model by the registry's exact `model_bundle_id` and `bundle_blake3`, never by `model_id` alone, so a cache that holds several bundles for one model ID cannot select a different artifact.

**Model contracts.** Each reference embedding model entry in `spec/registries/reference-model-set.json` carries one or more `embedding_contracts`. A contract is identified by a versioned `preprocessing_id` that names the complete input preprocessing and output postprocessing, the model file role that runs it, and the output `dimension`, `dtype`, and `normalization`. Embedding sets record the `preprocessing_id` they were produced with (Section 16.1). A changed model artifact, a changed preprocessing step, or a changed postprocessing step MUST produce a new `preprocessing_id` and a distinct set identity. A model ID or dimension alone MUST NOT be used to select a contract.

**Text contract.** The reference text contract `nomic_text_v1_5_search_v1` applies to every stored text embedding (transcript chunks, scene transcript windows, and visible text) and to search queries:

1. Tokenization is BERT WordPiece over the pinned `tokenizer_vocab` file, with the upstream normalizer: text cleaning, lowercasing, accent stripping, and splitting of CJK characters into single-character words. A word longer than 100 Unicode characters, counted in characters and not in UTF-8 bytes, becomes the single token `[UNK]`. The name of a special token that appears literally in the text, such as `[CLS]`, is ordinary text and is tokenized as such; only item 2 adds special tokens. Token type IDs are all zero.
2. Stored text is prefixed with `search_document: `. Query text is prefixed with `search_query: `. Each prefix tokenizes to 4 tokens, and each model input adds the 2 special tokens `[CLS]` and `[SEP]`.
3. The verified usable sequence length of the pinned graph is 8,192 tokens including special tokens. The model's trained positions are 2,048. Both values are recorded with the contract and were verified against the upstream model on the reference parity fixture.
4. Postprocessing is attention-mask mean pooling of `last_hidden_state`, then layer normalization over the full 768-element dimension without learned affine parameters, then L2 normalization. The pooling mask floor, the layer normalization epsilon, and the L2 epsilon are recorded with the contract.
5. Overflow: when the prefixed input does not fit in one model input, its content tokens are partitioned into contiguous, non-overlapping segments, each filling one model input after the prefix and special tokens are reserved (8,192 − 4 − 2 = 8,186 content tokens per segment). Each content token appears in exactly one segment. Each segment is embedded and normalized as in item 4. The segment vectors are combined in token order with weights equal to their content token counts, and the sum is L2-normalized. An input that fits in one segment uses that segment's vector directly. Overflow segmentation never changes a stored word-ID boundary.
6. A nonempty required text input that cannot be embedded, or whose combined vector is not finite and nonzero, is a processing error. It MUST NOT be skipped.

**Vision contracts.** The reference vision model has two contracts, one per input transform:

1. `nomic_vision_v1_5_frame_stretch_v1` applies to shot keyframes. The canonical sRGB frame is resized to 224×224 with bilinear interpolation without preserving aspect ratio, rescaled to `[0, 1]`, normalized with the recorded per-channel mean and standard deviation in CHW layout, and embedded. The vector is the class-token row of `last_hidden_state`, L2-normalized.
2. `nomic_vision_v1_5_crop_fit_v1` applies to entity primary crops (Section 16.2.7). The crop is resized with bilinear interpolation so its longer side is 224 pixels and its aspect ratio is preserved. The shorter side is `max(1, floor((short × 224 + floor(long / 2)) / long))` in integer arithmetic. The resized crop is placed on a 224×224 canvas at the integer offset `floor((224 − width) / 2)`, `floor((224 − height) / 2)`, and the remaining area is filled with the single declared fill color recorded with the contract. Normalization and postprocessing match the keyframe contract. The fill color is the reference channel mean rounded to 8-bit sRGB, so filled pixels normalize to approximately zero.

**Voice contract.** The reference speaker voice set uses the embedding-role artifact of the pinned diarization bundle `model_sherpa_onnx_diarization`. The contract `sherpa_eres2net_pcm16k_v1` takes 16 kHz mono float PCM through the extractor's own feature front end and produces 512 float32 outputs, which are L2-normalized. The voice set MUST carry the canonical model, the exact bundle and its digest, the embedding artifact digest (`model_file_blake3`), the output dimension, the PCM preprocessing contract as its `preprocessing_id`, and L2 normalization. Voice index rows carry the Section 5.10 model fields like every other row, and identify the embedding artifact digest and the PCM contract through their `embedding_set_id`, not by repeating them. The contract records two measured facts about the pinned extractor: it reports readiness at 80 samples, and below 1,360 samples it returns one identical non-content vector for every input, which a finite and nonzero check cannot detect. A voice selection policy MUST therefore never accept fewer than 1,360 selected samples (Section 16.2.8).

Contract values that affect vectors are owned by the registry entry and its `preprocessing_id`. Changing any of them ships as a new contract version.

### 5.11 Inference runtime

**Choice:** ONNX Runtime C++ API for ONNX/ORT model artifacts, plus native reference runtimes where already chosen by the spec.

ONNX Runtime is used for local VAD, diarization, text embeddings, vision embeddings, and depth when model artifacts are distributed as ONNX or ORT in the reference build. The reference implementation MUST expose the execution provider used for each emitted artifact in provenance.

Execution provider order in the reference processor:

```text
macOS: CoreML if available, then CPU
Windows: DirectML or WinML path if available, then CPU
Linux: CUDA if explicitly installed, then CPU
All platforms: CPU fallback is mandatory
```

Conformance does not require accelerated hardware.

#### 5.11.1 Reference Model Bundles

RC1 defines the **SVP Model Bundle** as the required distribution unit for models used by the reference builder. The goal is simple: developers should not need to create local Python environments, run arbitrary model-provider code, chase transitive package versions, or manually place weights in hidden folders merely to build an SVP package.

A reference model bundle uses extension `.svpmodel` and is a ZIP64 package with this required layout:

```text
model.svpmodel.json
files/
  model.onnx
  model.ort
  tokenizer.json
  tokenizer_config.json
  preprocessor.json
  postprocessor.json
LICENSE
NOTICE
```

Only files actually required by a bundle need to exist, but
`model.svpmodel.json`, `LICENSE`, and `NOTICE` MUST exist. Exactly one
`model-lock.json` MUST exist at the model-cache root and MUST NOT be duplicated
inside a bundle.

#### 5.11.1.1 Canonical model identity

All normative SVP model references use canonical SVP-native model IDs with the `model_` prefix defined in Section 8.

Examples:

```text
model_depth_anything_v2_small
model_whisper_large_v3_turbo_q5_0
model_nomic_embed_text_v1_5
model_nomic_embed_vision_v1_5
```

The following fields MUST use canonical SVP model IDs:

```text
model.svpmodel.json.model_id
model-lock.json model references
embedding_sets.json.model_id
provenance/model_hashes.jsonl.id
provenance/processors.jsonl.model_refs[]
DAG task model_refs[]
cache-key model_id inputs
validation and equivalence model identity fields
```

Registry slugs such as `nomic-ai/nomic-embed-text-v1.5`, repository names, download URLs, and provider-specific identifiers MAY be recorded only as source metadata. They MUST NOT be used as normative model IDs, cache-key model IDs, provenance references, or embedding-set IDs.

#### 5.11.1.2 Model bundle ID

A model bundle ID identifies one exact packaged model distribution, not just a model family. It is derived from the canonical model ID, model version, and the BLAKE3 of the canonical model bundle manifest plus referenced file hashes.

The required form is:

```text
<model_id>@<model_version>+blake3_<first_12_hex_of_bundle_blake3>
```

Example:

```text
model_depth_anything_v2_small@2024-06-13+blake3_8f4c21aa93d0
```

The `bundle_blake3` field stores the full 64-character BLAKE3 digest. The shortened suffix in `model_bundle_id` is an identifier convenience and MUST NOT replace full hash verification.

#### 5.11.1.3 Required model manifest example

A model bundle manifest MUST include every field shown below unless a field is explicitly marked optional by the `model-bundle.schema.json` schema.

```json
{
  "schema_version": "svp-model-bundle-v1",
  "model_bundle_id": "model_depth_anything_v2_small@2024-06-13+blake3_8f4c21aa93d0",
  "model_id": "model_depth_anything_v2_small",
  "model_version": "2024-06-13",
  "bundle_blake3": "blake3:8f4c21aa93d0...",
  "display_name": "Depth Anything V2 Small",
  "source_registry": "github",
  "source_slug": "DepthAnything/Depth-Anything-V2",
  "source_revision": "2024-06-13-pinned",
  "runtime": "onnxruntime",
  "format": "onnx",
  "license": "Apache-2.0",
  "supported_execution_providers": [
    "cpu",
    "coreml",
    "cuda",
    "directml"
  ],
  "files": [
    {
      "path": "files/model.onnx",
      "role": "weights",
      "blake3": "blake3:..."
    },
    {
      "path": "files/preprocessor.json",
      "role": "preprocessor_contract",
      "blake3": "blake3:..."
    },
    {
      "path": "files/postprocessor.json",
      "role": "postprocessor_contract",
      "blake3": "blake3:..."
    },
    {
      "path": "LICENSE",
      "role": "license",
      "blake3": "blake3:..."
    },
    {
      "path": "NOTICE",
      "role": "notice",
      "blake3": "blake3:..."
    }
  ],
  "input_contract": {
    "canonical_raster_required": true,
    "input_space": "canonical_analysis_raster",
    "color_space": "rgb",
    "dtype": "float32",
    "layout": "NCHW"
  },
  "output_contract": {
    "type": "depth",
    "dtype": "float32",
    "shape": ["1", "1", "H", "W"],
    "canonical_output_extent": "canonical_analysis_raster"
  },
  "preprocessor_contract": {
    "resize": "already_canonical_analysis_raster",
    "color_order": "rgb",
    "layout": "NCHW",
    "normalization": {
      "mean": [0.485, 0.456, 0.406],
      "std": [0.229, 0.224, 0.225]
    }
  },
  "postprocessor_contract": {
    "output_type": "relative_depth",
    "normalization": "svp_depth_v1_per_frame_normalized",
    "dtype": "float32",
    "extent": "canonical_analysis_raster"
  }
}
```

#### 5.11.1.4 Model lock authority

`model.svpmodel.json` is authoritative for the contents, identity, contracts, license, notice, and file hashes of a single model bundle.

The single model-cache-root `model-lock.json` is authoritative for the complete
reference model set used by a builder release or build invocation. It records
which exact model bundles are selected together and repeats every required file
path, role, and BLAKE3 value from each selected manifest.

If `model-lock.json` and any referenced `model.svpmodel.json` disagree on `model_id`, `model_version`, `model_bundle_id`, `bundle_blake3`, file paths, file roles, or file BLAKE3 values, the builder MUST reject the model set before processing media.

Reference Model Bundle rules:

1. The reference builder MUST support installing, verifying, and using pinned `.svpmodel` bundles.
2. The reference builder MUST NOT require Python for normal end-user operation.
3. The reference builder MUST NOT execute remote model code during normal operation.
4. Every model file MUST be content-addressed with BLAKE3 in `model.svpmodel.json` and `model-lock.json`.
5. Every model bundle MUST include complete license and notice files.
6. Every model bundle MUST declare runtime, format, input contract, output contract, preprocessor contract, postprocessor contract, and supported execution providers.
7. The builder MUST verify bundle hashes before use.
8. The builder MUST record `model_bundle_id`, `bundle_blake3`, individual file BLAKE3 values, runtime, execution provider, and canonical `model_id` in provenance.
9. The builder MUST NOT auto-update a bundle during a build.
10. Offline installers MAY include the complete required reference model set.
11. Installation MUST assemble the complete set in a separate staging
    directory, verify the root lock against every selected bundle, and only then
    publish the staged cache transactionally.

Required model-management commands are defined in Section 21.

### 5.12 Package container and compression

**Choice:** ZIP64 package with SVP binary block streams.

SVP interchange files are ZIP64 archives with extension `.svp`. The first entry MUST be an uncompressed `mimetype` file containing exactly:

```text
application/vnd.svp+zip
```

The package container is responsible for containment. It is not responsible for compressing already-compressed SVP binary payloads.

Required package compression rules:

1. `mimetype` MUST use ZIP method `STORE`.
2. `spatial/*.svpdz`, `spatial/*.svpmz`, and `embeddings/*.svpez` MUST use ZIP method `STORE`.
3. The SVP binary block payload inside those files MUST use the compression declared in the SVP block header. RC1 defines Zstandard as compression code `0x01`.
4. JSON, JSONL, and manifest entries MAY use ordinary ZIP compression.
5. `index/index.sqlite` SHOULD use ZIP method `STORE` so readers can extract or memory-map it without redundant decompression.
6. `media/original/*` SHOULD use ZIP method `STORE`. Already-compressed media formats (MP4, MOV, FLAC, etc.) gain negligible size from Deflate, and STORED entries enable `zip_fseek` random access for streaming readers that read media directly from the ZIP without extracting to disk.
7. A file whose bytes begin with the SVP binary block magic `SVPB` MUST NOT use a `.zst` extension.

Large depth, mask, and embedding payloads are therefore not plain Zstandard files. They are SVP block streams whose payload sections are Zstandard-compressed.

### 5.13 Search index

**Choice:** SQLite with FTS5 and sqlite-vec.

SVP v1.0 requires `index/index.sqlite`. It is not a cache. It is part of the package because readers and agents need fast local query without rebuilding indexes.

The index contains:

```text
Full-text search over transcript, shots, scenes, relationships,
and provenance text
Vector search over transcript chunks, shots, scenes, visual regions,
and entity crops
Temporal lookup tables
ID lookup tables
Relationship lookup tables
Binary block lookup tables
Integrity hashes
```

SQLite FTS5 is the required text index. sqlite-vec is the required vector table mechanism in the reference implementation. sqlite-vec is vendored and pinned so upstream pre-v1 changes do not leak into SVP compatibility.

### 5.14 Timeline export

**Choice:** OpenTimelineIO for editorial timeline exports.

SVP is not an editorial timeline format. The reference tool exports OTIO when an app or agent needs to create an edit timeline.

```bash
svp export video.svp --format otio --out roughcut.otio
```

### 5.15 Hashing and content-addressed identity

**Choice:** BLAKE3, 256-bit digest, lowercase hexadecimal encoding.

All SVP-native integrity hashes, cache keys, block hashes, package hashes, artifact hashes, model-bundle hashes, detached-signature package hashes, and processor output hashes MUST use BLAKE3. The canonical field name is `blake3`. RC1 continues to avoid mixing `sha256` into core records.

External ecosystems sometimes publish SHA-256 checksums for model weights or source downloads. SVP MAY record those values under `alternate_hashes`, but they are not normative for SVP integrity.

Required hash rules:

1. BLAKE3 output is exactly 32 bytes.
2. JSON and JSONL records store BLAKE3 as 64 lowercase hexadecimal characters.
3. Binary headers store BLAKE3 as raw 32-byte values.
4. Hash inputs MUST be byte-exact and documented in provenance.
5. Builders MUST NOT reuse cached artifacts unless the cache key and artifact hash both verify.

### 5.16 Reference builder orchestration and package equivalence

**Choice:** deterministic asynchronous DAG execution with defined package equivalence.

The reference builder is a media compiler. It MUST execute the pipeline as an asynchronous directed acyclic graph so independent audio, vision, indexing, and packaging stages can run concurrently.

The standard does not mandate a specific scheduler library. The reference implementation MUST expose deterministic task boundaries, task dependencies, resumable task IDs, cache keys, and provenance for every emitted artifact.

A conforming package MUST be independent of task completion order. JSONL row order, ID assignment, index records, provenance records, and binary block references MUST be written in canonical order by section-specific sort keys, not by worker completion order.

#### 5.16.1 Equivalent package contents

RC1 defines **equivalent package contents** because bit-exact equality is not realistic for every derived observation across threads, CPUs, GPUs, accelerators, math libraries, and ONNX Execution Providers.

Two packages are eligible for equivalence comparison only when they are produced from the same canonical source media, the same SVP schema version, the same processor contracts, the same model artifacts, the same processor parameters, and the same normalized inputs. A package produced by a different processor contract, a different model artifact, a different transcript output, or different source media is not equivalent merely because it looks similar.

Equivalent package contents are evaluated in three categories:

```text
Strict byte equivalence:
  original media bytes
  lossless extracted audio bytes
  canonical JSON and JSONL structure
  IDs and references
  shot and scene frame indices
  source fingerprints
  package layout

Logical data equivalence:
  SQLite index contents after SVP canonical logical row-stream serialization

Numerical observation equivalence:
  depth arrays
  embedding vectors
  mask boundaries
  Kalman-smoothed track coordinates
  optical-flow-derived coordinates
  confidence values emitted by floating-point processors
```

For strict byte equivalence, the canonical BLAKE3 digests MUST match exactly.

For logical data equivalence, physical storage details that do not affect query results are ignored. SQLite page size, free lists, insertion history, vacuum state, journal history, rowid allocation side effects, and byte order of unrelated internal pages are not package-equivalence facts. The normative comparison input is the SVP canonical logical comparison procedure defined in Section 17.5.

RC1 adds one additional rule: the SQLite equivalence path MUST preserve the same equivalence class as the source value represented by each SQLite column. Exact-match source values remain exact-match inside SQLite. Tolerance-governed source values remain tolerance-governed inside SQLite. A validator MUST NOT accidentally convert a numerically equivalent depth, mask, embedding, or floating-point observation into `not_equivalent` merely because an index table stores a hash or vector derived from that observation.

For numerical observation equivalence, the package structure, IDs, references, time ranges, frame ranges, dimensions, dtype declarations, provenance references, and record counts MUST match exactly. The numeric payloads then MUST satisfy the Default Equivalence Profile defined below.

#### 5.16.2 Default Equivalence Profile v1

The Default Equivalence Profile v1 is used by the reference validator when comparing two SVP packages for equivalence. It is not used to validate whether a single package is complete. A single package remains valid only when every required core section exists and passes strict structural validation.

| Layer | Equivalence rule |
| --- | --- |
| Original media | Exact BLAKE3 match. |
| Lossless extracted audio | Exact BLAKE3 match. |
| Canonical JSON and JSONL | Exact canonicalized BLAKE3 match after normalizing UTF-8, object key order, and line endings according to the schema canonicalization rules. Derived digest fields are the exceptions. They are compared under the source-layer rule of the content they hash, not exactly: in `index/index_manifest.json`, `sqlite_file_blake3`, `logical_rows_blake3`, and `created_from` `manifest_blake3`, `embedding_sets_blake3`, and `binary_blocks_manifest_blake3` (Sections 17.5 and 17.6); and `payload_blake3` and `block_blake3` in `spatial/depth.index.jsonl`, `spatial/masks.index.jsonl`, and `embeddings/embeddings.index.jsonl`. Embedding index rows are also compared field by field under the Embeddings rule below, which adds their derived locators. Every other field stays exact. `spec/registries/equivalence-profile.json` lists the same fields. |
| SQLite index | Source-layer-aware logical reproducibility using the canonical logical comparison procedure defined in Section 17.5. Raw `index.sqlite` bytes are not compared for package equivalence. Exact columns remain exact. Tolerance-governed payloads and vectors use their source-layer equivalence rules. |
| IDs and references | Exact string match. |
| Shot boundaries | Exact frame-index match. Human-readable seconds strings are ignored when integer microseconds and frame indices match. |
| Scene boundaries | Exact referenced shot IDs and integer time ranges. |
| Depth maps | Same block structure, dimensions, dtype, frame range, and time range. Decoded normalized depth values MUST have mean absolute error <= `0.002`, p99 absolute error <= `0.010`, and Spearman rank correlation >= `0.995` per block. |
| Embeddings | Same embedding set, model identity, dimension, input reference, and vector count. Corresponding normalized vectors MUST have cosine similarity >= `0.999`. Embedding blocks, embedding index rows, and embedding `binary_blocks` rows pair by `(input_kind, input_ref, embedding_set_id)`, never by offset. For these tolerance-governed blocks, `block_offset`, `block_length`, `payload_offset`, and `compressed_size` are derived fields, like `payload_blake3`, `header_blake3`, and `block_blake3`. Every other field stays exact. |
| Masks | Same mask record structure, dimensions, frame range, and target references. Non-empty corresponding masks MUST have IoU >= `0.995` and p95 boundary displacement <= `1.0` canonical analysis raster pixel. Empty masks are equivalent only to empty masks. |
| Entity tracks | Same track IDs, keyframe frame indices, and region references. Corresponding bounding boxes MUST have IoU >= `0.995`; centroid displacement MUST be <= `1.0` canonical analysis raster pixel. |
| Kalman-smoothed coordinates | Same keyframe structure. Coordinate absolute error MUST be <= `1.0` canonical analysis raster pixel. |
| Confidence fields | Absolute difference MUST be <= `0.001` unless the processor record declares a tighter tolerance. |
| OCR text regions | Same IDs, timing, target references, and schema structure. Bounding boxes MUST have IoU >= `0.995`; confidence fields use the confidence tolerance. |
| Text observations | `raw_text` and `normalized_text` MUST match exactly when produced from the same reference model set and OCR normalization rules. Confidence fields use the confidence tolerance. |
| Numeric values | Decimal-string numeric values MUST match exactly. Raw source text MUST match exactly. |
| Color observations | Same target type, target ID, sampling basis, color space, and bucket registry version. Corresponding bucket coverage values MUST differ by <= `0.005`; coverage totals MUST sum within `0.001`; dominant bucket MUST match unless buckets are tied within tolerance. |
| Loudness observations | Same target ID, window timing, and record structure. Corresponding `momentary_lufs`, `shortterm_lufs`, `integrated_lufs`, `loudness_range_lu`, `lra_low_lufs`, `lra_high_lufs`, `max_momentary_lufs`, and `max_shortterm_lufs` values MUST differ by <= `0.1` LU; corresponding `true_peak_dbtp` values MUST differ by <= `0.1` dBTP. `null` matches only `null`. |
| Spectrum observations | Same target ID, window timing, and record structure. Corresponding `bands`, `mean_band_dbfs`, and `max_band_dbfs` elements MUST differ by <= `0.1` dB. `null` matches only `null`. |

The reference validator MUST report whether two packages are:

```text
byte_identical
structurally_equivalent
numerically_equivalent
not_equivalent
```

Reporting rules:

1. `byte_identical` means the package bytes match exactly, including the physical `index.sqlite` file.
2. `structurally_equivalent` means all exact-governed package structure, IDs, references, time ranges, schema fingerprints, FTS text, relationship rows, and non-tolerance-governed logical SQLite rows match, but package bytes are not identical.
3. `numerically_equivalent` means all exact-governed structure matches and one or more tolerance-governed payloads, vector values, or floating-point observations differ only within the Default Equivalence Profile thresholds.
4. `not_equivalent` means an exact-governed field differs, a referenced source layer fails its numerical equivalence rule, a required mapping is missing, or the packages were not eligible for equivalence comparison.

BLAKE3 hashes are never tolerance-compared. A hash either matches or does not. However, a mismatch in a SQLite column that stores a BLAKE3 hash of a tolerance-governed source payload MUST NOT by itself force `not_equivalent` when the referenced source payloads satisfy the applicable numerical equivalence rule.

A package can be numerically equivalent without being byte-identical. That is not a validation failure.

Embedding payloads are Zstandard-compressed one vector per block. Two vectors within the cosine tolerance but with different float bits can compress to different sizes, which shifts the offset of every later block in the stream. Block locators and digests of embedding blocks are therefore derived from the vectors and MUST NOT by themselves force `not_equivalent`. The validator pairs embedding blocks and their index and `binary_blocks` rows by `(input_kind, input_ref, embedding_set_id)`, decodes the paired vectors, and applies the cosine rule. Two embedding blocks whose decoded vectors are bit-identical but whose compressed bytes or offsets differ are `structurally_equivalent`. A pairing key present in one package and absent from the other is a missing mapping and produces `not_equivalent`.

The reference validator names these embedding comparisons in its report:

| Rule | Reported when |
| --- | --- |
| `embeddings.missing_mapping` | A pairing key is present in only one package. |
| `embedding_block_owner` | A block has no embedding record, so it cannot be paired. |
| `embedding_block_located` | A paired record's `block_offset` does not start a block. |
| `derived_locator:<field>` | A derived block locator or size differs. The pair's vectors decide the outcome. |
| `derived_digest:<field>` | A derived digest differs. The payloads it is derived from, such as the pair's vectors, decide the outcome. |

`<field>` is a JSON Pointer such as `/block_offset` in JSON and JSONL records, and `table.column`, such as `binary_blocks.block_offset`, in SQLite rows. The first three rules produce `not_equivalent`.

#### 5.16.3 Cache determinism is stricter than package equivalence

Package equivalence MUST NOT be used to justify unsafe cache reuse. Cache reuse remains exact. A cached artifact may be reused only when its cache key and artifact BLAKE3 verify exactly. Numerical equivalence is for comparing finished packages, not for accepting stale cache artifacts.

### 5.17 OCR and visible text

SVP RC2 makes OCR and visible text a required observation layer for video packages. The reference builder MUST include a text detection, text recognition, layout classification, and numeric extraction stage.

The reference stack SHOULD implement OCR through native model bundles, not ad-hoc Python runtime environments. The pipeline is divided into these processor boundaries:

```text
text_detection
text_recognition
text_layout_classification
numeric_extraction
text_region_color_sampling
text_indexing
```

A conforming package does not claim that visible text is semantically meaningful. It only records that text-like pixels were detected, recognized, normalized, timed, located, and indexed.

### 5.18 Structured color observations

SVP RC2 makes structured color observations required for video packages. Color processing is a deterministic observation layer and does not require an AI model.

The reference builder MUST compute color distributions from the canonical analysis raster and from registered sampling targets. It MUST use a registered color space and a registered color-bucket version. It MUST record the sampling basis, target record, bucket coverage ratios, dominant bucket, quality score, and provenance.

The reference stack MUST treat color as measured pixel distribution only. It MUST NOT claim real-world material color. Lighting, compression, HDR transforms, white balance, shadows, transparency, and reflections can all shift measured pixel color.

## 6. Package layout

A valid SVP v1.0 package MUST contain exactly the following core sections and files. Unknown root-level sections MUST cause strict validation failure, except `/labels`, which is the only non-core section allowed by v1.0. The face appearance files under `entities/` and `provenance/face_capture.json` are optional (Sections 3.7 and 13.5).

```text
video.svp
  mimetype
  manifest.json

  media/
    original/
      source_000.ext
    audio/
      original_stream_000.flac
      analysis_mono_16k.wav
      waveform.jsonl
      loudness.jsonl
      loudness_summary.json
      spectrum.jsonl
      spectrum_summary.json
      signal_health.jsonl
      signal_health_summary.json
      audio_absence.json
    video/
      picture_health.jsonl
      picture_health_summary.json
      camera_shake.jsonl
      camera_shake_summary.json

  transcript/
    speech_regions.jsonl
    transcript.json
    words.jsonl
    chunks.jsonl
    speakers.jsonl
    speaker_segments.jsonl
    speaker_voice_observations.jsonl

  timeline/
    frames.jsonl
    shots.jsonl
    scenes.jsonl

  entities/
    entities.jsonl
    entity_tracks.jsonl
    face_appearances.jsonl
    face_detections.jsonl
    face_snapshots.jsonl
    face_snapshots/
      facesnap_000001_1.jpg

  spatial/
    regions.jsonl
    masks.index.jsonl
    masks.blocks.svpmz
    depth.index.jsonl
    depth.blocks.svpdz

  text/
    text_regions.jsonl
    text_observations.jsonl
    numeric_values.jsonl
    text_absence.json

  colors/
    color_observations.jsonl
    color_summary.json
    color_absence.json

  relationships/
    relationships.jsonl

  embeddings/
    embedding_sets.json
    embeddings.index.jsonl
    embeddings.blocks.svpez

  index/
    index.sqlite
    index_manifest.json

  provenance/
    build.json
    capture.json
    embedding_coverage.json
    face_capture.json
    processors.jsonl
    input_hashes.jsonl
    model_hashes.jsonl
    validation.json

  labels/
    labels.jsonl
```

`labels/labels.jsonl` is the only non-core file tree. It MAY be absent. If present with a supported label schema version, it MUST validate against that label schema. If present with an unsupported future label schema version, it MUST be treated according to Section 19.1 and MUST NOT invalidate SVP Core.

`text_absence.json` and `color_absence.json` MUST exist. For normal video media, they record that OCR and color processors ran even if no text regions were found or if color observations are near-uniform. `audio_absence.json` MUST exist. For normal media it records `source_audio_present: true`, the `original_audio_refs` of extracted streams, and `original_audio_stream_ids` holding the canonical `astream_NNNN` ID of each extracted stream in the same order as `original_audio_refs`. When the builder had no decoder for an audio stream of the source, it also lists that stream in `undecodable_audio_streams` (Section 10.2). For silent source media it records `source_audio_present: false`, and `original_stream_000.flac` MUST be a canonical silent FLAC asset with provenance. This keeps the audio section required without making silent video impossible.

`media/video/picture_health.jsonl` and `media/video/picture_health_summary.json` MUST exist (Section 10.8). The span file holds zero records when no scanned frame meets a span condition. `media/video/camera_shake.jsonl` and `media/video/camera_shake_summary.json` MUST exist (Section 10.9); the span file holds zero records when no stretch of the video was measured.

`transcript/chunks.jsonl` MUST exist unless `provenance/embedding_coverage.json` records the `transcript_chunk` category as `omitted_by_request` (Section 16.2.4), in which case it MUST be absent. It contains zero records when the transcript has no word records. `transcript/speaker_voice_observations.jsonl` MUST exist when the coverage record lists the `speaker_voice` category as `enabled`, and MUST be absent when that category is `omitted_by_request` (Section 16.2.8). `provenance/embedding_coverage.json` MUST exist in every package written by a builder that implements Section 16.2.4. A package without it is a legacy package (Section 16.2.9).

`provenance/face_capture.json` records whether face capture ran (Section 18.4). The three `entities/face_*.jsonl` files MUST exist when it ran, even when they hold zero records, and MUST be absent otherwise. A package without `provenance/face_capture.json` predates the layer or comes from a builder without it, and says nothing about faces.

The recovery journal, global cache, temporary task outputs, and scheduler state are not package sections. They MUST NOT appear inside the final `.svp` archive.

## 7. Canonical time model

All core timestamps use integer microseconds from the primary presentation start.

Required timing fields for span records:

```json
{
  "start_us": 84120000,
  "end_us": 85260000,
  "start_sec": "84.120",
  "end_sec": "85.260"
}
```

Rules:

1. `start_us` is inclusive.
2. `end_us` is exclusive.
3. `end_us` MUST be greater than `start_us` for non-instant records.
4. `start_sec` and `end_sec` are decimal strings derived from microseconds.
5. The normative value is the integer microsecond value.
6. Floating-point seconds MUST NOT be used as normative timestamps.
7. Frame records MUST include `frame_index`, `pts_us`, and `source_stream_id`. Section 12.1 defines when a frame record's `pts_us` is the time a builder asked its decoder for instead of a source presentation timestamp.
8. If the source contains non-zero start time, SVP normalizes the primary presentation start to `0` and records the original offset in provenance.
9. Builders MUST derive canonical timestamps from rational source timebases using exact integer rational arithmetic.
10. Builders MUST NOT use floating-point arithmetic to compute canonical `pts_us` values.
11. The final rational-to-integer microsecond conversion MUST use deterministic round-half-to-even.

For a source presentation timestamp `pts` and a source timebase `timebase_num / timebase_den`, the conceptual calculation is:

```text
exact_value = pts * timebase_num * 1_000_000 / timebase_den
pts_us = round_half_to_even(exact_value)
```

`round_half_to_even` means:

1. If the fractional part is less than `0.5`, round down.
2. If the fractional part is greater than `0.5`, round up.
3. If the fractional part is exactly `0.5`, choose the nearest even integer.

This rounding rule MUST be implemented using integer arithmetic. Implementations MUST NOT call platform floating-point rounding functions for canonical timestamp derivation.

For negative intermediate source timestamps, the builder MUST first apply the primary-presentation-start normalization offset in exact rational arithmetic, then convert the normalized non-negative timestamp to integer microseconds. The final `pts_us` values stored in SVP Core MUST be non-negative.

The manifest `timebase` object SHOULD record the rounding contract:

```json
{
  "unit": "microseconds",
  "origin": "primary_presentation_start",
  "source_timebase_mode": "exact_rational",
  "rounding": "round_half_to_even"
}
```

## 8. ID model

Every record that can be referenced MUST have a stable ID.

ID prefixes:

```text
media_        media source
vstream_      video stream
astream_      audio stream
wave_         waveform window
word_         transcript token
chunk_        transcript chunk
speaker_      anonymous speaker
voiceobs_     speaker voice observation
speech_       speech region
speakerseg_   speaker segment
shot_         shot
scene_        scene
frame_        analysis frame
entity_       visual entity
track_        entity track
faceapp_      face appearance
facedet_      face detection
facesnap_     face snapshot
region_       spatial region
mask_         mask record
depth_        depth record
rel_          relationship
embed_        embedding record
embedset_     embedding set
label_        optional label
proc_         processor
model_        model artifact
```

IDs are lowercase ASCII strings. IDs MUST be unique within the package. IDs MUST NOT be reused for different objects across package rebuilds unless the object identity is stable and provenance records the reuse strategy.

### 8.1 Canonical model IDs

A canonical SVP model ID is an ID with the `model_` prefix. It identifies the model artifact as SVP knows it, independent of registry, hosting provider, filename, download URL, or source repository slug.

Examples:

```text
model_depth_anything_v2_small
model_whisper_large_v3_turbo_q5_0
model_nomic_embed_text_v1_5
model_nomic_embed_vision_v1_5
```

The canonical model ID MUST be used for all normative references inside an SVP package or reference-builder artifact, including:

```text
embedding_sets.json.model_id
provenance/model_hashes.jsonl.id
provenance/processors.jsonl.model_refs[]
DAG task model_refs[]
cache-key model_id inputs
model.svpmodel.json.model_id
model-lock.json references
validation and equivalence model identity fields
```

Provider-specific identifiers are source metadata only. A registry slug such as `nomic-ai/nomic-embed-text-v1.5` MAY be recorded as `source_slug`, but it MUST NOT be used as a normative `model_id`.

## 9. Manifest

`manifest.json` is the package entrypoint.

Required example:

```json
{
  "svp_version": "1.0-rc.1",
  "package_id": "svp_01jz4a6r8y8y3v2v9jhd5k3x4g",
  "created_utc": "2026-06-18T00:00:00Z",
  "primary_media_id": "media_0001",
  "timebase": {
    "unit": "microseconds",
    "origin": "primary_presentation_start",
    "source_timebase_mode": "exact_rational",
    "rounding": "round_half_to_even"
  },
  "canonical_analysis_raster": {
    "width": 640,
    "height": 360,
    "derivation": "longest_display_dimension_640_preserve_dar",
    "source_display_width": 3840,
    "source_display_height": 2160,
    "source_display_aspect_ratio": "16:9",
    "rotation_applied": true,
    "pixel_aspect_ratio_applied": true,
    "coordinate_origin": "top_left",
    "normalized_coordinates": true
  },
  "binary_block_format": {
    "magic": "SVPB",
    "version": 1,
    "header_size": 160,
    "compression": "zstd"
  },
  "hashes": {
    "algorithm": "blake3",
    "digest_bytes": 32,
    "encoding": "lowercase_hex",
    "manifest_excluded": true
  },
  "required_sections": {
    "media": true,
    "transcript": true,
    "timeline": true,
    "entities": true,
    "spatial": true,
    "relationships": true,
    "embeddings": true,
    "index": true,
    "provenance": true
  }
}
```

RC1 defines package equivalence in Section 5.16. A manifest MAY include an `equivalence_policy` advisory object for reader discoverability, but it is not a conformance knob. If present, it MUST identify `svp-default-equivalence-v1` and MUST NOT declare looser thresholds than Section 5.16. If absent, Section 5.16 still applies.

The `canonical_analysis_raster` object MUST reflect the computed display-aspect-preserving analysis raster defined in Section 12.1. All spatial block headers and index records for masks and depth MUST match these dimensions exactly unless a block type explicitly defines non-image extents, such as embeddings.

The manifest MUST NOT contain detected object names, human identities, product names, or creative descriptions unless they are part of provenance. Labels belong in `/labels`.

## 10. Media section

### 10.1 Original video

`media/original/source_000.ext` MUST contain the original input media or a bit-exact copy. The file extension SHOULD preserve the original extension.

The package MUST NOT require the original media to exist outside the SVP file.

### 10.2 Original audio

If the source contains audio, each original audio stream the builder has a decoder for MUST be extracted into `media/audio/original_stream_NNN.flac` as lossless FLAC. `NNN` counts the extracted streams in source order from `000`.

A source can also hold audio streams in a codec the builder has no decoder for. Such a stream is undecodable: it is not extracted, and the source audio has been analysed without it. The package MUST list every one, in source order, in `undecodable_audio_streams` of `audio_absence.json`:

```json
{
  "source_audio_present": true,
  "source_audio_stream_count": 2,
  "original_audio_refs": ["media/audio/original_stream_000.flac"],
  "original_audio_stream_ids": ["astream_0001"],
  "undecodable_audio_streams": [
    {
      "source_audio_stream_id": "astream_0002",
      "source_stream_index": 2,
      "codec_name": "apple_apac",
      "channels": 4,
      "sample_rate": 48000
    }
  ]
}
```

1. Each entry validates against `undecodable-audio-stream.schema.json`. `source_audio_stream_id` is the stream's canonical `astream_NNNN` ID and `source_stream_index` its index in the source container. `codec_name`, `channels`, and `sample_rate` are as the probe reports them; each is absent when the probe does not report it, and an absent `codec_name` means the probe could not identify the codec.
2. `source_audio_stream_count` counts every audio stream of the source: the extracted ones and the undecodable ones.
3. `undecodable_audio_streams` MUST be absent when the builder has a decoder for every audio stream.
4. A builder decides this from the decoders it has, for every stream, before it extracts anything, and never from a failed decode. A stream that has a decoder but fails to decode is damaged, not undecodable: it MUST NOT be listed, and the extraction it fails is an error.
5. When a builder cannot tell whether it has a decoder for a stream, or has one for none of the source's audio streams, it MUST stop with the reason. It MUST NOT publish canonical silence for a source that has audio.

If the source does not contain audio, `original_stream_000.flac` MUST contain a canonical silent FLAC asset matching the source duration. `audio_absence.json` MUST state that the source had no audio.

### 10.3 Analysis audio

`media/audio/analysis_mono_16k.wav` MUST be present. It is a derived mono 16 kHz PCM WAV used for VAD, transcription, and diarization.

Primary audio selection rule, in which only audio streams that are not undecodable (Section 10.2) count:

1. If the source has one audio stream, use that stream.
2. If the source has multiple audio streams, use the first stream with speech detected by VAD.
3. If multiple streams contain speech, mix all speech-positive streams at equal gain.
4. If the source has no audio, create canonical silence.
5. Record the decision in `provenance/build.json`.

### 10.4 Waveform

`waveform.jsonl` stores audio envelope records in 10 ms windows:

```json
{
  "id": "wave_00000001",
  "start_us": 0,
  "end_us": 10000,
  "rms_db": -32.5,
  "peak_db": -18.1
}
```

Waveform data is required so apps and agents can reason about silence, loudness, spikes, and pacing without decoding audio.

### 10.5 Loudness

`media/audio/loudness.jsonl` stores measured loudness observations per original audio stream. `media/audio/loudness_summary.json` stores the package-level loudness summary. Both files MUST exist.

Loudness is measured per ITU-R BS.1770 (K-weighted loudness with absolute and relative gating) on each extracted `media/audio/original_stream_NNN.flac` at its native sample rate and channel layout. Loudness MUST NOT be measured on the mono 16 kHz analysis WAV; the analysis downmix discards channel energy and band-limits the K-weighted signal.

`loudness.jsonl` stores one record per 400 ms measurement window per audio stream. The 400 ms window is the BS.1770 momentary block length. Windows are non-overlapping and ordered by `start_us` within each `target_id`:

```json
{
  "id": "loud_00000001",
  "start_us": 84120000,
  "end_us": 84520000,
  "start_sec": "84.120",
  "end_sec": "84.520",
  "target_type": "audio_stream",
  "target_id": "astream_0001",
  "momentary_lufs": -21.4,
  "shortterm_lufs": -20.8,
  "true_peak_dbtp": -3.2,
  "processor_id": "proc_loudness_ebur128_0001"
}
```

Rules:

1. `start_us` is inclusive, `end_us` is exclusive, and both follow the canonical time model in Section 7.
2. Window `start_us` values are the source stream's normalized presentation start offset plus an integer multiple of the record `window_us` declared in `loudness_summary.json`. A window whose computed `start_us` is negative lies before the canonical presentation origin and MUST be omitted; stored window timestamps MUST be non-negative per Section 7.
3. `target_type` is `audio_stream` and `target_id` is the canonical `astream_NNNN` audio stream ID of the measured original stream.
4. `momentary_lufs` is the BS.1770 momentary (400 ms) loudness of the window. `shortterm_lufs` is the BS.1770 short-term (3 s) loudness evaluated at the window end.
5. `true_peak_dbtp` is the maximum true peak level in the window in dBTP, measured with at least 4x oversampling per the BS.1770 true-peak method.
6. Loudness and peak fields are finite numbers or `null`. `null` means the value is unmeasurable for that window, such as digital silence with no gated energy. Implementations MUST NOT use sentinel numbers such as `-inf`, `-999`, or `0` to mean "no measurement".
7. The final window of a stream MAY be shorter than `window_us`; `end_us` then equals the stream end.
8. When the source contains no audio, `loudness.jsonl` contains zero records, matching the `speech_regions.jsonl` convention for silent media.
9. Loudness records are observational measurements of the packaged audio, not editorial gain decisions.

`media/audio/loudness_summary.json` stores the per-stream loudness summary:

```json
{
  "schema_version": "svp-loudness-summary-v1",
  "measurement_standard": "ITU-R BS.1770-4",
  "window_us": 400000,
  "streams": [
    {
      "target_id": "astream_0001",
      "integrated_lufs": -19.6,
      "loudness_range_lu": 8.4,
      "lra_low_lufs": -27.1,
      "lra_high_lufs": -18.7,
      "true_peak_dbtp": -1.8,
      "max_momentary_lufs": -12.1,
      "max_shortterm_lufs": -14.3,
      "channels": 2,
      "sample_rate": 48000
    }
  ],
  "processor_id": "proc_loudness_ebur128_0001"
}
```

Summary rules:

1. `integrated_lufs` is the BS.1770 gated integrated loudness over the full stream.
2. `loudness_range_lu`, `lra_low_lufs`, and `lra_high_lufs` follow the EBU R128 loudness-range definition over the full stream.
3. `true_peak_dbtp` is the maximum true peak over the full stream.
4. `max_momentary_lufs` and `max_shortterm_lufs` are the maximum momentary and short-term values observed over the full stream.
5. `channels` and `sample_rate` record the measured stream's channel count and sample rate for provenance.
6. A stream whose measured energy never exceeds the BS.1770 absolute gate reports `null` for `integrated_lufs`, `loudness_range_lu`, `lra_low_lufs`, and `lra_high_lufs`.
7. When the source contains no audio, `streams` is an empty array.
8. The loudness processor MUST record a processor record in `provenance/processors.jsonl` identifying input refs, output refs, the measurement standard and revision, the window length, the peak mode, the runtime, and the processor version.

Because momentary loudness is `10 * log10` of gated channel energy, consumers MAY compute an approximate gated integrated loudness over any subrange `[T1, T2)` by energy-averaging stored window records and applying the BS.1770 absolute and relative gates. Range integrations derived from stored windows MUST be described as approximations of a fresh BS.1770 measurement over the exact range.

### 10.6 Spectrum

`media/audio/spectrum.jsonl` stores measured octave-band spectral energy observations per original audio stream. `media/audio/spectrum_summary.json` stores the package-level spectrum summary. Both files MUST exist.

Spectrum is measured on each extracted `media/audio/original_stream_NNN.flac` at its native sample rate and channel layout, by Hann-windowed Fourier analysis of each measurement window. Spectrum MUST NOT be measured on the mono 16 kHz analysis WAV; the analysis downmix discards channel energy and band-limits the measured signal.

`spectrum.jsonl` stores one record per 400 ms measurement window per audio stream, on the same window grid as `loudness.jsonl`. Windows are non-overlapping and ordered by `start_us` within each `target_id`:

```json
{
  "id": "spec_00000001",
  "start_us": 84120000,
  "end_us": 84520000,
  "start_sec": "84.120",
  "end_sec": "84.520",
  "target_type": "audio_stream",
  "target_id": "astream_0001",
  "bands": [-58.1, -45.3, -32.0, -25.4, -21.9, -19.2, -24.6, -31.0, -38.5, -47.2],
  "processor_id": "proc_spectrum_octave_0001"
}
```

Rules:

1. `start_us` is inclusive, `end_us` is exclusive, and both follow the canonical time model in Section 7.
2. Window `start_us` values are the source stream's normalized presentation start offset plus an integer multiple of the record `window_us` declared in `spectrum_summary.json`. A window whose computed `start_us` is negative lies before the canonical presentation origin and MUST be omitted; stored window timestamps MUST be non-negative per Section 7.
3. `target_type` is `audio_stream` and `target_id` is the canonical `astream_NNNN` audio stream ID of the measured original stream.
4. `bands` is an array of band energy levels in dBFS, one per band, in the fixed order declared by `spectrum_summary.json`'s `band_centers_hz`. A level of `0` dBFS means the band holds energy equivalent to a full-scale sine in that band.
5. Band centers are the ten IEC 61260 octave-band frequencies 31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, and 16000 Hz; each band spans `center / sqrt(2)` through `center * sqrt(2)` Hz. Band energy is the summed Fourier bin power within the band, energy-averaged across channels.
6. Band values are finite numbers or `null`. `null` means the band is unmeasurable for that window: the band lies entirely above the stream's Nyquist frequency, or the window holds no measurable energy in the band. Implementations MUST NOT use sentinel numbers such as `-inf`, `-999`, or `0` to mean "no measurement".
7. A band whose upper edge exceeds the stream's Nyquist frequency is measured over the bins available below Nyquist; a band whose lower edge is at or above Nyquist is `null`.
8. The final window of a stream MAY be shorter than `window_us`; `end_us` then equals the stream end.
9. When the source contains no audio, `spectrum.jsonl` contains zero records, matching the `loudness.jsonl` convention for silent media.
10. Spectrum records are observational measurements of the packaged audio, not editorial equalization decisions.

`media/audio/spectrum_summary.json` stores the per-stream spectrum summary:

```json
{
  "schema_version": "svp-spectrum-summary-v1",
  "measurement_standard": "IEC 61260 octave bands",
  "window_us": 400000,
  "band_centers_hz": [31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000],
  "streams": [
    {
      "target_id": "astream_0001",
      "mean_band_dbfs": [-58.1, -45.3, -32.0, -25.4, -21.9, -19.2, -24.6, -31.0, -38.5, -47.2],
      "max_band_dbfs": [-40.2, -30.1, -20.8, -15.9, -12.4, -10.1, -14.8, -21.3, -28.9, -36.4],
      "channels": 2,
      "sample_rate": 48000
    }
  ],
  "processor_id": "proc_spectrum_octave_0001"
}
```

Summary rules:

1. `band_centers_hz` declares the fixed octave-band center frequencies in ascending order and MUST match the normative band table in this section.
2. `mean_band_dbfs` is the energy-mean band level over all measured windows of the stream, in the same band order. `max_band_dbfs` is the maximum observed band level per band. Entries are `null` where every window reported `null` for that band.
3. `channels` and `sample_rate` record the measured stream's channel count and sample rate for provenance.
4. When the source contains no audio, `streams` is an empty array.
5. The spectrum processor MUST record a processor record in `provenance/processors.jsonl` identifying input refs, output refs, the measurement standard, the window length, the band table, the runtime, and the processor version.

Because band energy is additive, consumers MAY compute an approximate mean band level over any subrange `[T1, T2)` by energy-averaging stored window band values. Range integrations derived from stored windows MUST be described as approximations of a fresh measurement over the exact range.

### 10.7 Signal health

`media/audio/signal_health.jsonl` stores measured signal-health observations per original audio stream: sample peak, clipped runs, clicks, DC offset, and inter-channel correlation. `media/audio/signal_health_summary.json` stores the per-stream summary. Both files MUST exist.

Signal health is measured on each extracted `media/audio/original_stream_NNN.flac` at its native sample rate and channel layout, as decoded samples scaled to `[-1, 1]` of full scale. It MUST NOT be measured on the mono 16 kHz analysis WAV; the analysis downmix hides per-channel clipping, offset, and phase and band-limits clicks.

`signal_health.jsonl` stores one record per 400 ms measurement window per audio stream, on the same window grid as `loudness.jsonl` and `spectrum.jsonl`. Windows are non-overlapping and ordered by `start_us` within each `target_id`:

```json
{
  "id": "health_00000001",
  "start_us": 84120000,
  "end_us": 84520000,
  "start_sec": "84.120",
  "end_sec": "84.520",
  "target_type": "audio_stream",
  "target_id": "astream_0001",
  "sample_peak_dbfs": -0.42,
  "clipped_sample_count": 14,
  "clip_run_count": 3,
  "click_count": 1,
  "dc_offset": [0.000412, -0.000037],
  "inter_channel_correlation": [0.918204],
  "processor_id": "proc_signal_health_0001"
}
```

Rules:

1. `start_us` is inclusive, `end_us` is exclusive, and both follow the canonical time model in Section 7.
2. Window `start_us` values are the source stream's normalized presentation start offset plus an integer multiple of the record `window_us` declared in `signal_health_summary.json`. A window whose computed `start_us` is negative lies before the canonical presentation origin and MUST be omitted; stored window timestamps MUST be non-negative per Section 7.
3. `target_type` is `audio_stream` and `target_id` is the canonical `astream_NNNN` audio stream ID of the measured original stream.
4. `sample_peak_dbfs` is `20 * log10` of the largest sample magnitude of any channel in the window, rounded to `0.01` dB. It is `null` when every sample of the window is zero.
5. A clipped run is a run of at least `clip_min_run_samples` consecutive samples of one channel whose magnitude is at or above `clip_level_dbfs`. `clip_run_count` counts the runs whose first sample lies in the window. `clipped_sample_count` counts the window's samples, summed over channels, that belong to a clipped run; a run that crosses a window boundary contributes samples to each window it covers.
6. A click is an impulsive discontinuity found on each channel's second difference `e[n] = x[n] - 2x[n-1] + x[n-2]`, defined from the stream's third sample on. Sample `n` is a click candidate when `|e[n]|` is at least `click_min_level_dbfs` and `e[n]^2` exceeds the mean of `e^2` over the background by more than `click_threshold_db`. The background is the `B` samples on each side of `n` beyond a guard of `click_guard_samples`: indices `n-G-B` through `n-G-1` and `n+G+1` through `n+G+B`, where `G` is `click_guard_samples` and `B` is `click_background_span_us` at the stream's sample rate, rounded up to whole samples. Indices outside the stream are left out of the background; a candidate with no background sample is not a click. Candidates of one channel within `G` samples of the previous candidate belong to the same click. A click whose first candidate lies from `G` samples before the first sample of a clipped run of the same channel through `G + 2` samples after its last sample is not counted: the corners of a clipped run are discontinuities that rule 5 already reports. `click_count` counts the clicks whose first candidate lies in the window.
7. `dc_offset` holds the mean sample value of each channel over the window, in channel order, as a signed fraction of full scale rounded to `0.000001`.
8. `inter_channel_correlation` holds the Pearson correlation coefficient of the window's samples for each channel pair `(i, j)` with `i < j`, in the order `(0,1)`, `(0,2)`, ..., `(0,N-1)`, `(1,2)`, ..., rounded to `0.000001`. A stream with `N` channels has `N * (N - 1) / 2` entries. An entry is `null` when either channel of the pair is constant over the window. The field is `null` for a mono stream. A coefficient of `1` means the channels move together and `-1` that one is the polarity-inverted copy of the other.
9. Level, offset, and correlation fields are finite numbers or `null` only as stated above, and counts are non-negative integers. Implementations MUST NOT use sentinel numbers such as `-inf`, `-999`, or `0` to mean "no measurement".
10. The final window of a stream MAY be shorter than `window_us`; `end_us` then equals the stream end.
11. When the source contains no audio, `signal_health.jsonl` contains zero records, matching the `loudness.jsonl` convention for silent media.
12. Signal-health records are observational measurements of the packaged audio. They MUST NOT be read as judgments of quality or as editorial decisions: clipping, clicks, offset, and correlation can be intended.

The detector policy is normative. Every package states it in `detector_policy`, and the values MUST equal this table:

| Field | Value | Reason |
| --- | --- | --- |
| `policy_version` | `svp-signal-health-policy-v1` | Names this table. |
| `clip_level_dbfs` | `-0.01` | Below the largest positive sample of every integer format (16-bit `32767/32768` is `-0.0003` dBFS), so a waveform pinned to either rail counts; above the `-0.1` dBTP and lower ceilings that limiters and delivery specifications use, so audio limited to such a ceiling does not. |
| `clip_min_run_samples` | `3` | One or two full-scale samples occur at the crest of legitimately peak-normalized audio; three in a row is the flat top that clipping leaves and the run length clip meters conventionally count. |
| `click_guard_samples` | `3` | One impulsive sample spreads over three consecutive values of `e`; the guard keeps that energy out of the candidate's own background, joins those values into one click, and keeps the corners of a clipped run from counting as clicks. |
| `click_background_span_us` | `1000` | Short enough that the background follows the program's local high-frequency activity, so a drum hit or consonant raises its own background; at least 8 samples per side at 8 kHz. |
| `click_threshold_db` | `20` | Beyond any peak that Gaussian program noise reaches by chance over an hour of 48 kHz audio (about 6 standard deviations), so only a discontinuity the surrounding signal cannot explain passes. |
| `click_min_level_dbfs` | `-60` | Keeps a step out of digital silence or dither-level noise from counting unless the step itself is large enough to hear. |
| `edge_duration_us` | `10000` | Fades shorter than about 10 ms are heard as a click, so signal inside this span means the stream starts or ends without a fade. |

`media/audio/signal_health_summary.json` stores the per-stream summary:

```json
{
  "schema_version": "svp-signal-health-summary-v1",
  "window_us": 400000,
  "detector_policy": {
    "policy_version": "svp-signal-health-policy-v1",
    "clip_level_dbfs": -0.01,
    "clip_min_run_samples": 3,
    "click_guard_samples": 3,
    "click_background_span_us": 1000,
    "click_threshold_db": 20.0,
    "click_min_level_dbfs": -60.0,
    "edge_duration_us": 10000
  },
  "streams": [
    {
      "target_id": "astream_0001",
      "sample_peak_dbfs": 0.0,
      "clipped_sample_count": 212,
      "clip_run_count": 41,
      "click_count": 2,
      "dc_offset": [0.000208, -0.000011],
      "inter_channel_correlation": [0.874511],
      "start_edge_peak_dbfs": -38.27,
      "end_edge_peak_dbfs": null,
      "channels": 2,
      "sample_rate": 48000
    }
  ],
  "processor_id": "proc_signal_health_0001"
}
```

Summary rules:

1. Stream values cover every sample of the stream, including samples before the presentation origin that have no window record. `sample_peak_dbfs`, `dc_offset`, and `inter_channel_correlation` follow the record rules over the whole stream, and the counts are stream totals. Totals can therefore exceed the sum of the stored records.
2. `start_edge_peak_dbfs` and `end_edge_peak_dbfs` are the sample peak, as in record rule 4, over the first and last `edge_duration_us` of the stream, rounded up to whole samples. A value that is not `null` means the stream starts or ends with signal rather than digital silence.
3. A `dc_offset` entry, `start_edge_peak_dbfs`, and `end_edge_peak_dbfs` are `null` for a stream with no decoded samples.
4. `channels` and `sample_rate` record the measured stream's channel count and sample rate. The `dc_offset` records and summary of the stream have `channels` entries.
5. When the source contains no audio, `streams` is an empty array.
6. The signal-health processor MUST record a processor record in `provenance/processors.jsonl` identifying input refs, output refs, the window length, the detector policy, the runtime, and the processor version.

The window records are additive: consumers MAY add the counts of stored windows over a subrange `[T1, T2)`, take the maximum of their `sample_peak_dbfs`, and average their `dc_offset` weighted by window length. Values derived this way MUST be described as approximations of a fresh measurement over the exact range, because a clipped run or click near a range edge is attributed to the window holding its first sample.

### 10.8 Picture health

`media/video/picture_health.jsonl` stores measured picture health spans of the primary video stream. `media/video/picture_health_summary.json` stores what was scanned and the policy that decided which spans were written. Both files MUST exist.

Picture health is measured on a dense scan: one decode of every frame of the primary video stream, in presentation order and at the source frame rate, with no frame dropped or repeated to reach a constant rate. Each frame is scaled with area averaging to a 64 x 36 raster of 8-bit full-range RGB (`rgb24`), converted from the source's own colour matrix and range. The raster measures whole-picture statistics; a detail smaller than one raster cell cannot be measured from it. Each scanned frame takes its time from the source's own presentation timestamp by the rules of Section 7, and lasts until the next later time a scanned frame starts, so frames that share a timestamp share an interval and no two intervals partly overlap, even when timestamps repeat or go backwards; the latest frames last the source's nominal frame duration. Spans are runs of frames in time order. A frame the decoder cannot output is not scanned, and a frame without a usable timestamp belongs to no span.

A span is a run of consecutive scanned frames that all meet one measured condition. It is an observation of the packaged picture, not a judgment of it: every span records what was measured inside it, and the summary records every threshold. Spans of one kind never overlap; spans of different kinds may, such as a black picture that is also frozen.

| Kind | Condition | Minimum duration | `measurements` |
| --- | --- | --- | --- |
| `black` | At least 98% of the raster has luma at or below code 25 (10% of full scale). | none | `black_area_min`, `luma_max` |
| `freeze` | Each frame's mean absolute RGB difference from the first frame of the held picture is at most 0.001 of full scale; a frame that differs by more holds a new picture, so a picture that changes slowly is not frozen once it has changed that much in total. The difference is measured on the scan raster, so a change within one raster cell, such as fine detail or a small moving inset, can go unmeasured. The span starts at the first frame of the held picture. A still picture measures the same as a frozen one. | 2 s | `delta_max` |
| `flash` | More than 6 luminance transitions of the same area, that is more than three flashes, within some 1 s window, under the general flash threshold of WCAG 2.3.1. | none | `transition_count`, `transitions_per_window_max`, `luminance_change_max`, `field_area_max` |
| `crushed` | The picture is not black, and every cell of at least one placement of the 10-degree visual field (21 x 12 contiguous raster cells) has luma at or below code 2. | 1 s | `crushed_area_max`, `crushed_area_mean` |
| `clipped` | Every cell of at least one placement of the 10-degree visual field (21 x 12 contiguous raster cells) has luma at or above code 253. | 1 s | `clipped_area_max`, `clipped_area_mean` |

Luma is the BT.709 weighting (0.2126, 0.7152, 0.0722) of the gamma-encoded raster, as an 8-bit code. Flash transitions use WCAG relative luminance, the same weighting of linearised sRGB. A raster cell makes a transition once its relative luminance has moved at least 0.10 from its extreme since its last transition in the other direction, with the darker state below 0.80. Every placement of the 10-degree visual field (WCAG's 341 x 256 field of a 1024 x 768 screen, 21 x 12 contiguous raster cells) follows its own area: it makes a transition when more than 25% of its cells have changed in the same direction, opposite to its own last transition, since that transition, each within the last `scan.flash_coincidence_frames` frames, and the mean relative luminance of all its cells has moved that way by at least `field_mean_change` (the smallest counted flash: `field_cells_counted` cells changing by `luminance_change`, the rest unchanged) from its extreme since the placement's last transition in the other direction, the cells' own rule applied to the field, so the result does not depend on how many frames a change is spread over. Its transitions alternate direction. A flash span covers the windows in which one placement makes more than 6 transitions; spans of different placements that share a frame are one span. Following each area on its own, and asking the area as a whole to change, keeps motion from counting as flashing: a moving object darkens and brightens different areas in turn, and a pan over a detailed picture darkens some cells of an area while it brightens others, while a flash darkens and brightens the same area. `flash_coincidence_frames` is `coincidence_us` (the 1 s window divided by 6: a window holds the transitions that start less than 1 s after its first, so 7 transitions fit in one only if the 6 gaps between them average less than that) in whole nominal frame durations of the stream, or 0, so that only changes in the same frame count, when the nominal frame duration is unknown or longer than `coincidence_us`; at a variable frame rate the age of a change follows the nominal rate. Red flashes, flashes covering no more than a quarter of a visual field, light or dark states shorter than one decoded frame, and changes that take longer than the coincidence frames to cover a field are not measured. Crushed and clipped areas also count only within one contiguous field placement, so the bars of letterboxed or pillarboxed video, narrower than a field, make no crushed span.

`picture_health.jsonl` stores one record per span, ordered by `start_us`, then by kind in the order of the table, then by `end_us`:

```json
{
  "id": "pich_00000001",
  "start_us": 0,
  "end_us": 1001000,
  "start_sec": "0.000",
  "end_sec": "1.001",
  "target_type": "video_stream",
  "target_id": "vstream_0001",
  "kind": "black",
  "frame_count": 30,
  "starts_at_head": true,
  "ends_at_tail": false,
  "luma_mean": 0.0,
  "measurements": {"black_area_min": 1.0, "luma_max": 0.0},
  "processor_id": "proc_picture_health_0001"
}
```

Rules:

1. `start_us` is inclusive, `end_us` is exclusive, and both follow Section 7. `start_us` is the start of the span's first frame and `end_us` the end of its last.
2. `target_type` is `video_stream` and `target_id` is the canonical ID of the primary video stream, the same as the summary's.
3. `starts_at_head` is true exactly when the span's `start_us` is the summary's `scan.start_us`, and `ends_at_tail` exactly when its `end_us` is `scan.end_us`; black at the head or tail of the video is a `black` span with the flag set.
4. `frame_count` counts the scanned frames in the span.
5. `luma_mean` is the mean luma of the span's frames as a fraction of full scale.
6. `measurements` holds exactly the values its kind names in the table. Areas are fractions of the raster (`field_area_max` of one visual field), luma and luminance are fractions of full scale, `delta_max` is the largest difference from the held picture inside the span, `luminance_change_max` and `field_area_max` the largest mean change and counted share of a field among the transitions of the placements that flash in the span, `transition_count` the most transitions one field placement makes in one run of its flashing windows, `transitions_per_window_max` the most it makes in one window, and the transition counts are integers. Measured values are rounded to six decimal places.
7. Records are observations of the packaged picture, not editorial or compliance decisions.

`media/video/picture_health_summary.json`:

```json
{
  "schema_version": "svp-picture-health-summary-v1",
  "target_type": "video_stream",
  "target_id": "vstream_0001",
  "scan": {
    "policy_version": "svp-dense-scan-v1",
    "raster_width": 64,
    "raster_height": 36,
    "pixel_format": "rgb24",
    "scale_algorithm": "area",
    "status": "complete",
    "frames_decoded": 210,
    "frames_timed": 210,
    "frames_stated": 210,
    "start_us": 0,
    "end_us": 7007000,
    "flash_coincidence_frames": 4
  },
  "policy": {
    "version": "svp-picture-health-v1",
    "luma": "bt709_luma_8bit_full_range",
    "black": {"luma_ceiling_code": 25, "area_percent": 98, "minimum_duration_us": 0},
    "freeze": {"delta_ceiling": 0.001, "minimum_duration_us": 2000000},
    "flash": {
      "standard": "WCAG 2.3.1 general flash threshold",
      "luminance": "wcag_relative_luminance",
      "luminance_change": 0.1,
      "darker_luminance_ceiling": 0.8,
      "window_us": 1000000,
      "transitions_allowed": 6,
      "coincidence_us": 166666,
      "field_cells_wide": 21,
      "field_cells_high": 12,
      "field_area_percent": 25,
      "field_cells_counted": 64,
      "field_mean_change": 0.025396825396825397
    },
    "exposure": {
      "crushed_luma_ceiling_code": 2,
      "clipped_luma_floor_code": 253,
      "field_cells": 252,
      "minimum_duration_us": 1000000
    }
  },
  "luma_mean": 0.412873,
  "luma_min": 0.0,
  "luma_max": 1.0,
  "flash_transition_count": 0,
  "span_counts": {"black": 1, "freeze": 0, "flash": 0, "crushed": 0, "clipped": 0},
  "processor_id": "proc_picture_health_0001"
}
```

Summary rules:

1. `scan.status` is `complete` when the decoder read the stream to its end and `partial` when it stopped with an error after at least one frame; the spans then cover the frames before the error.
2. `frames_decoded` counts the scanned frames, `frames_timed` those with a usable timestamp, and `frames_stated` is the frame count the source states, or `null`. `start_us` is the earliest start and `end_us` the latest end of a timed frame, and both are `null` when no frame is timed. `flash_coincidence_frames` is the coincidence limit applied to this stream's flash transitions.
3. `policy` records every threshold that decided which spans were written. A builder that writes other values MUST record them here and in its processor record.
4. `luma_mean`, `luma_min`, and `luma_max` are the mean of the frames' mean luma, the darkest raster cell, and the brightest, over the whole scan. `flash_transition_count` counts every frame at which some field placement made a transition, inside a flash span or not.
5. `span_counts` holds the number of span records of each kind.
6. The picture health processor MUST record a processor record in `provenance/processors.jsonl` identifying the scanned media, the output refs, the scan raster, pixel format, and scale algorithm, the policy, the runtime, and the processor version.

### 10.9 Camera shake

`media/video/camera_shake.jsonl` stores camera shake spans of the primary video stream. `media/video/camera_shake_summary.json` stores what was measured and the policy that measured it. Both files MUST exist.

Camera motion is measured on the dense scan of Section 10.8: the same decode also scales every frame, with area averaging, to a 320 x 180 raster of 8-bit luma (`gray`). Between every two consecutive scanned frames, up to 3 points per cell of a 16 x 9 grid over the raster are tracked with pyramidal Lucas-Kanade and tracked back again, and a point that does not return to within 0.5 raster pixels is dropped. The same points are also tracked back to the frame one third of a second before (at the stream's stated frame rate, at least one frame), and the background is the points that follow one similarity motion, a shift, scale, and rotation of the whole picture, to that frame within 0.25 raster pixels (RANSAC). Over a third of a second a subject that moves even a quarter pixel a frame leaves that motion, so it cannot pull the camera's motion along. The camera's motion between the two frames is the similarity motion the background follows within 0.25 raster pixels. When the earlier frame is not available, shows another picture, or fewer than 16 points follow one motion to it, every tracked point is used instead. The motion is measured when at least 16 points were tracked and at least two thirds of all tracked points follow it to within one raster pixel. Otherwise, such as when an on-screen panel slides over half of a screen recording, the frame pair takes its motion from the nearest measured frame pairs on either side, along a straight line between them.

The camera path is followed through stretches. A stretch is a run of consecutive scanned frames of one shot (Section 12.2) that are timed, on the forward timeline, and neither black (Section 10.8) nor inside a transition, so that it shows one continuous view. The forward timeline is the largest set of timed frames whose times rise in decode order, and among sets as large, the one that keeps the earliest decoded frames. A frame whose time repeats, goes back, or jumps ahead of the frames after it is so left out, and only it: the frames after it are still measured, and after a timestamp reset measuring resumes past the time already measured. A frame on the timeline lasts until the next frame on it starts, by the rule of Section 10.8 applied to those frames alone, so no two measured frames share time and a frame before a jump does not reach to it. A stretch shorter than one second, or with no measured frame pair, is not measured. In each stretch:

1. The camera path is the running sum of the frame motions: the shift of the picture's centre as fractions of the picture's width and height, the log of its scale, and its rotation.
2. The intentional path is a local regression of the camera path: at each frame, a quadratic in time fitted over a 1.5 second window centred on the frame, or shifted to lie inside the stretch near either end of it; the window is the whole stretch when the stretch is shorter. The tricube weights fall to 0 at 0.75 seconds from the frame, half the window, or at the window's farthest frame when that is farther. A frame near an end is so fitted to as much of the path as a frame in the middle, and a shake reads the same there. A window with no more than 3 frames of weight above 0, as near an end of a stretch below about 3 frames a second, is fitted with a straight line instead, and a lone frame with its own value: a line follows a steady move as the quadratic does, so it never reads as jitter. A quadratic follows a camera that holds still, moves steadily, or eases into and out of a move, so those are intention. Jitter is the camera path's distance from the intentional path: a sway slower than about 1 Hz stays mostly in the intentional path, and from 1.5 Hz up nearly all of it is jitter.
3. Distances become visual angle under the viewing geometry of WCAG's 10-degree visual field (Section 10.8): the picture's width subtends 10 x 1024 / 341 degrees, about 30, and its height that angle divided by the display aspect ratio of the stream.
4. A frame's windowed jitter is the root mean square of the jitter of the picture's centre over one second centred on the frame, or shifted the same way to lie inside the stretch.

The shake limit is a windowed jitter of 1 arc minute, the smallest displacement a viewer at rest sees, which video stability assessment uses as the threshold of visible jitter. Spans cut each measured stretch into runs of frames whose windowed jitter is all at or above the limit or all below it, so every measured frame lies in exactly one span. A span is an observation of the packaged picture, not a judgment of it: it records the jitter measured inside it whether or not it reaches the limit, and the summary records the policy. Frames outside every measured stretch lie in no span.

`camera_shake.jsonl` stores one record per span, ordered by `start_us`:

```json
{
  "id": "cshk_00000001",
  "start_us": 0,
  "end_us": 3003000,
  "start_sec": "0.000",
  "end_sec": "3.003",
  "target_type": "video_stream",
  "target_id": "vstream_0001",
  "frame_count": 90,
  "exceeds_limit": true,
  "measured_share": 0.988764,
  "jitter": {
    "rms_x": 0.002134,
    "rms_y": 0.001208,
    "peak_x": 0.005871,
    "peak_y": 0.003322,
    "rms_arcmin": 4.385201,
    "peak_arcmin": 11.92033,
    "window_rms_arcmin_min": 1.004112,
    "window_rms_arcmin_max": 7.301845,
    "dominant_frequency_hz": 4.995,
    "mean_frequency_hz": 5.612307
  },
  "processor_id": "proc_camera_shake_0001"
}
```

Rules:

1. `start_us` is inclusive, `end_us` is exclusive, and both follow Section 7. A frame lasts as Section 10.8 states, `start_us` is the start of the span's first frame and `end_us` the end of its last. Spans never overlap.
2. `target_type` is `video_stream` and `target_id` is the canonical ID of the primary video stream, the same as the summary's.
3. `frame_count` counts the scanned frames in the span.
4. `exceeds_limit` is true when every frame of the span has a windowed jitter at or above `policy.shake_limit_arcmin`, and false when every frame's is below it.
5. `measured_share` is the share of the frame pairs ending in the span whose motion was measured rather than taken from the frame pairs on either side.
6. In `jitter`, `rms_x` and `rms_y` are the root mean square jitter of the picture's centre over the span's frames, as fractions of the picture's width and height, and `peak_x` and `peak_y` the largest. `rms_arcmin` and `peak_arcmin` are the same for the centre's whole displacement as visual angle. `window_rms_arcmin_min` and `window_rms_arcmin_max` are the smallest and largest windowed jitter of the span's frames. `dominant_frequency_hz` is the frequency of the strongest component of the span's jitter, both axes' power added, after the span's mean is taken out, with the frames taken as evenly spaced at their mean interval and padded with zeros to a fast transform length; `mean_frequency_hz` is its power-weighted mean frequency. Both are `null` when the span has fewer than 4 frames or no jitter, and otherwise both are numbers above 0.
7. Measured values are rounded to six decimal places.
8. Records are observations of the packaged picture, not editorial or quality decisions.

`media/video/camera_shake_summary.json`:

```json
{
  "schema_version": "svp-camera-shake-summary-v1",
  "target_type": "video_stream",
  "target_id": "vstream_0001",
  "scan": {
    "policy_version": "svp-dense-scan-v1",
    "raster_width": 320,
    "raster_height": 180,
    "pixel_format": "gray",
    "scale_algorithm": "area",
    "status": "complete",
    "frames_decoded": 210,
    "frames_timed": 210,
    "start_us": 0,
    "end_us": 7007000
  },
  "policy": {
    "version": "svp-camera-shake-v1",
    "points": {"grid_cells_wide": 16, "grid_cells_high": 9, "points_per_cell": 3, "corner_method": "shi_tomasi", "corner_block_px": 3, "corner_quality": 0.002, "point_spacing_px": 5.0},
    "tracking": {"method": "pyramidal_lucas_kanade", "window_px": 15, "pyramid_levels": 3, "iterations": 30, "precision_px": 0.01, "min_eigenvalue": 0.0001, "round_trip_limit_px": 0.5},
    "frame_motion": {"model": "similarity", "fit": "ransac", "fit_tolerance_px": 0.25, "fit_iterations": 2000, "fit_confidence": 0.999, "fit_refine_iterations": 10, "background_span_us": 333333, "agreement_tolerance_px": 1.0, "agreement_share": 0.6666666666666666, "minimum_tracked_points": 16},
    "viewing": {"geometry": "WCAG 2.3.1 visual field", "picture_width_degrees": 30.03},
    "path": {"smoothing": "tricube_local_regression", "smoothing_degree": 2, "smoothing_window_us": 1500000, "rms_window_us": 1000000, "minimum_stretch_us": 1000000},
    "shake_limit_arcmin": 1.0,
    "deliberate_motion_arcmin_per_second": 20.0,
    "minimum_move_us": 1000000
  },
  "display_aspect_ratio": 1.777778,
  "background_span_frames": 9,
  "frames_measured": 210,
  "frame_pairs_measured": 207,
  "frame_pairs_filled": 2,
  "span_counts": {"within_limit": 1, "exceeds_limit": 1},
  "exceeds_limit_us": 3003000,
  "window_rms_arcmin_max": 7.301845,
  "processor_id": "proc_camera_shake_0001"
}
```

Summary rules:

1. `scan` describes the motion raster and the scan as Section 10.8 states for its summary: `scan.status`, `frames_decoded`, `frames_timed`, `start_us`, and `end_us` have the same meaning.
2. `policy` records every value that measured the camera's motion and marked the spans. `picture_width_degrees` is the viewing geometry's picture width. `deliberate_motion_arcmin_per_second` and `minimum_move_us` decide a shot's `dominant_motion` (Section 12.2). A builder that uses other values MUST record them here and in its processor record.
3. `display_aspect_ratio` is the stream's display width over its height, or the raster's when the stream states none. `background_span_frames` is how many frames back the background was chosen against, or `0` when the stream states no frame rate and every tracked point is used.
4. `frames_measured` counts the frames of measured stretches. `frame_pairs_measured` and `frame_pairs_filled` count their frame pairs whose motion was measured, and taken from the frame pairs on either side.
5. `span_counts` holds the number of spans below the limit and at or above it, `exceeds_limit_us` the total duration of the spans at or above it, and `window_rms_arcmin_max` the largest windowed jitter of any span, or `0` when there is none.
6. The camera shake processor MUST record a processor record in `provenance/processors.jsonl` identifying the scanned media, the output refs, the motion raster, the policy, the runtime, and the processor version.

## 11. Transcript section

### 11.1 Speech regions

`speech_regions.jsonl` contains VAD-positive speech intervals:

```json
{
  "id": "speech_000042",
  "start_us": 84120000,
  "end_us": 91200000,
  "start_sec": "84.120",
  "end_sec": "91.200",
  "confidence": 0.94,
  "processor_id": "proc_silero_vad_0001"
}
```

Silent media still contains the file. It may contain zero records.

### 11.2 Transcript summary

`transcript.json` contains document-level transcript metadata. The `language` field is a stable object, not a scalar string. Readers MUST NOT need to branch on array-or-string polymorphism.

```json
{
  "language": {
    "primary": "en",
    "detected": ["en"],
    "mode": "single",
    "confidence": 0.94
  },
  "duration_us": 3625100000,
  "word_count": 8421,
  "speaker_count": 2,
  "source_audio_id": "astream_analysis_0001",
  "processor_id": "proc_whispercpp_0001"
}
```

Language object rules:

1. `language.primary` MUST be an ISO 639 language code when a primary language is known.
2. `language.detected` MUST be an array of zero or more detected language codes ordered by confidence descending.
3. `language.mode` MUST be one of `single`, `mixed`, `undetermined`, or `none`.
4. `language.confidence` MUST be a number from `0.0` to `1.0`.
5. ISO 639-1 alpha-2 codes SHOULD be used when available.
6. ISO 639-2 or ISO 639-3 alpha-3 codes MAY be used when no alpha-2 code exists.
7. `und` MUST be used for undetermined linguistic content.
8. `zxx` MUST be used for no linguistic content.
9. Word-level language detection is not part of SVP v1.0 Core. `words.jsonl` MUST NOT include a core language field. Word-level language annotations MAY appear only as non-core labels or in a future major version.

Processing status fields. `transcript.json` also records how the transcript and its speaker assignment were produced. Each field uses a controlled value:

1. `asr_status` is `ran`, `blocked`, or `planned`. `ran` means ASR completed and `words.jsonl` is its output. `blocked` and `planned` both mean ASR did not complete. A transcript whose `asr_status` is not `ran` is a blocked transcript: it carries a `blockers` array of strings, `word_count: 0`, and `speaker_count: 0`, and its word, speaker, and speaker segment files are empty (Section 16.2.3 rule 3).
2. `diarization` is an object whose `status` is one of:
   - `ran`: the diarization model ran.
   - `unavailable`: diarization did not run.
   - `planned`: diarization was planned and did not run.
   - `fallback_one_speaker`: one speaker was assigned without diarization. This is not speaker recognition.
   - `user_declared_single_speaker`: single-speaker mode was requested and diarization was skipped.
   - `microphone_stream_assignment`: each speaker is locked to a camera microphone input and diarization did not reassign ownership.

   The object also carries `processor_id`, a `note` string, the boolean `one_speaker_fallback`, true exactly when `status` is `fallback_one_speaker`, the boolean `user_declared_single_speaker`, true exactly when `status` is `user_declared_single_speaker`, and, when present, a `blockers` array of strings.
3. When `asr_status` is `ran`, `asr_limitations.speaker_mode` records the speaker diarization mode and is derived from `diarization.status`: `one_speaker_fallback` for `fallback_one_speaker`, `user_declared_single_speaker` for `user_declared_single_speaker`, `camera_microphone_stream_locked` for `microphone_stream_assignment`, and `diarization_assigned` for every other status.

Mixed-language example:

```json
{
  "language": {
    "primary": "en",
    "detected": ["en", "es"],
    "mode": "mixed",
    "confidence": 0.82
  },
  "duration_us": 3625100000,
  "word_count": 8421,
  "speaker_count": 2,
  "source_audio_id": "astream_analysis_0001",
  "processor_id": "proc_whispercpp_0001"
}
```

If VAD detects speech-like regions but transcription yields no coherent conforming words, the core package remains valid with `word_count: 0`, an empty `words.jsonl`, retained `speech_regions.jsonl`, and `language.primary: "und"` with `language.mode: "undetermined"`.

```json
{
  "language": {
    "primary": "und",
    "detected": [],
    "mode": "undetermined",
    "confidence": 0.0
  },
  "duration_us": 180000000,
  "word_count": 0,
  "speaker_count": 0,
  "source_audio_id": "astream_analysis_0001",
  "processor_id": "proc_whispercpp_0001"
}
```

If the source contains no linguistic content, such as music-only media or canonical silence, `language.primary` MUST be `zxx`, `language.mode` MUST be `none`, `word_count` MUST be `0`, and `speaker_count` MUST be `0`.

A strict validator checks these rules (Section 23 rules 15 to 17) from the package's own records and reports a violation as `ERR_TRANSCRIPT_LANGUAGE_INVALID`:

1. Rules 16 and 17 apply to a transcript whose `asr_status` is `ran` and whose `word_count` is `0`, or which states no `word_count` and has no record in `words.jsonl`. When `speech_regions.jsonl` has a record, its language is `und` with mode `undetermined`. When the file has none, its language is `zxx` with mode `none`.
2. A transcript whose `asr_status` is `blocked` or `planned` is a processing failure. It says nothing about whether anyone spoke, so its language is never `zxx` or mode `none`.
3. A transcript that does not state `asr_status` is not judged by rules 16 and 17.
4. Whether or not the transcript completed, `zxx` and mode `none` appear only together, with `word_count` and `speaker_count` `0` and no record in `words.jsonl` and `speakers.jsonl`.
5. An empty `speech_regions.jsonl` in a package with words is not a violation.
6. A file these checks need that cannot be read is a violation, and so is a missing `speech_regions.jsonl` when rules 16 and 17 apply: nothing then supports the stated language.
7. Language codes are checked for their form, two or three lowercase letters, not for being assigned. The assigned codes change over time, and a package does not become invalid with them.

### 11.3 Word timestamps

`words.jsonl` is required and stores one word or punctuation token per line.

```json
{
  "id": "word_000538",
  "text": "camera",
  "normalized_text": "camera",
  "start_us": 84120000,
  "end_us": 84490000,
  "start_sec": "84.120",
  "end_sec": "84.490",
  "speaker_id": "speaker_0001",
  "speech_region_id": "speech_000042",
  "confidence": 0.87,
  "speech_overlap": true,
  "speaker_candidates": [
    {
      "speaker_id": "speaker_0001",
      "confidence": 0.72
    },
    {
      "speaker_id": "speaker_0002",
      "confidence": 0.41
    }
  ]
}
```

Rules:

1. Words MUST be ordered by `start_us`.
2. Every word MUST have one primary `speaker_id` after diarization assignment.
3. `speaker_id` is singular for core compliance. Simple readers MUST be able to treat each word as having one primary speaker.
4. `speaker_candidates` is optional. When present, it MUST be an array of candidate speakers ordered by descending confidence. Each entry MUST contain `speaker_id` and `confidence`.
5. `speaker_candidates` MAY include the primary `speaker_id` and MAY include additional speakers detected during overlapping speech.
6. `speech_overlap` is optional. When present and true, it means the word occurs during a region where the diarization processor detected simultaneous speech or meaningful speaker collision.
7. Uncertainty and overlap are not the same. Low confidence without `speech_overlap: true` means uncertain attribution. `speech_overlap: true` means more than one speaker may be active during the word interval.
8. Punctuation tokens MAY have zero duration only if attached to the previous word through `attached_to_word_id`.
9. Filler words are stored as words. They MUST NOT be silently deleted.
10. The transcript is observational, not editorial.
11. Transcript correction is a label or revision layer in a future major version. It MUST NOT overwrite observed output in v1.0.

Overlapping speech does not weaken the core rule. Every word still has exactly one primary `speaker_id`. The optional candidate list preserves evidence that would otherwise be collapsed into one guess.


Word-level language spans are intentionally outside SVP v1.0 Core. The document-level `language` object in `transcript.json` is the v1.0 mechanism for single-language, mixed-language, undetermined, and no-linguistic-content cases. A word record that contains an unrecognized `language`, `language_code`, or `language_confidence` field is not valid against the v1.0 Core word schema unless that field is carried through a future schema revision or non-core label mechanism.

### 11.4 Speakers

`speakers.jsonl` contains anonymous speaker records:

```json
{
  "id": "speaker_0001",
  "display_name": "Speaker 1",
  "embedding_ref": "embed_voice_speaker_0001",
  "total_speech_us": 2814400000,
  "confidence": 0.91,
  "processor_id": "proc_sherpa_diar_0001",
  "diarization_status": "ran",
  "voice_embedding": {
    "status": "embedded",
    "selection_policy_id": "bounded_final_speaker_pcm_v1",
    "evidence_kind": "diarization_segments",
    "source_audio_ref": "media/audio/analysis_mono_16k.wav",
    "eligible_sample_count": 2140800,
    "selected_sample_count": 160000,
    "selected_sample_ranges": [[1345920, 1425920], [6912000, 6992000]],
    "processor_id": "proc_voice_embedding_0001"
  }
}
```

`display_name` MUST be generic unless the labels section maps the speaker to a real identity.

The speaker ID `speaker_unknown` holds the words that no diarized speaker could be assigned to; it is not one person, so it never has a voice vector, and where voice is evaluated it reports `insufficient_speech` with `eligible_sample_count: 0`.

`speaker.schema.json` defines the record. Voice embedding rules:

1. Each anonymous speaker row in a package whose embedding coverage record lists the `speaker_voice` category MUST carry a `voice_embedding` object with a `status`.
2. `status: embedded` means one voice vector exists for the speaker. The row MUST carry exactly one `embedding_ref`, which resolves to the `speaker_voice` index row whose `input_ref` is this speaker ID (Section 16.2.8). The object MUST carry `selection_policy_id`, `evidence_kind`, `source_audio_ref`, `eligible_sample_count`, `selected_sample_count`, `selected_sample_ranges`, and `processor_id`.
3. `status: insufficient_speech` means the declared selection policy selected fewer samples than its minimum. The row MUST omit `embedding_ref` and MUST report `selection_policy_id`, `evidence_kind`, `eligible_sample_count`, `selected_sample_count`, and `processor_id`, so a reader can check the result. A speaker whose supported evidence yields no samples, such as a speaker with words but no diarized speech, reports this status with `eligible_sample_count: 0`.
4. `status: omitted_by_request` is permitted only when the coverage record lists `speaker_voice` as `omitted_by_request`. The row MUST omit `embedding_ref` and every other `voice_embedding` field.
5. `status: diarization_fallback` is permitted only when `transcript.json` `diarization.status` is `fallback_one_speaker`. The fallback speaker is fabricated, so no honest voice vector exists for it. The row MUST omit `embedding_ref` and every other `voice_embedding` field. The existing `WARN_DIARIZATION_FALLBACK` finding remains the governing finding for such a package.
6. A builder MUST evaluate the supported evidence for every emitted speaker, including speakers with very short tracks. Evidence from a synthetic fallback or generated full-duration segment MUST NOT count as observed speech. An extraction failure on sufficient input is a build failure and MUST NOT be reported as `insufficient_speech`.
7. A voice vector MUST NOT supply a name, an identity label, or a cross-package identity. Speaker IDs are local to a package.

Each speaker row's `diarization_status` equals `transcript.json` `diarization.status` (Section 11.2) and uses the same values. In microphone mode a row carries `source_audio_stream_id`, the canonical `astream_NNNN` ID of the speaker's primary microphone stream.

`selected_sample_ranges` are integer half-open `[start, end)` sample ranges at the contract sample rate on `source_audio_ref`, in source order. `source_audio_ref` is the audio the speaker's evidence is on: in microphone mode the analysis audio of the speaker's primary microphone stream, which `media/audio/audio_absence.json` maps by listing `original_audio_stream_ids` and `microphone_analysis_refs` in the same order, and otherwise `media/audio/analysis_mono_16k.wav` (Section 10.3). `evidence_kind` is one of `diarization_segments`, `microphone_stream_words`, or `declared_single_speaker_words` (Section 16.2.8).

### 11.5 Speaker segments

`speaker_segments.jsonl` stores diarization segments:

```json
{
  "id": "speakerseg_000122",
  "speaker_id": "speaker_0001",
  "start_us": 84120000,
  "end_us": 91200000,
  "start_sec": "84.120",
  "end_sec": "91.200",
  "confidence": 0.89,
  "overlap": false
}
```

## 12. Timeline section

### 12.1 Frames and canonical analysis raster

`timeline/frames.jsonl` maps decoded video frames to source presentation timestamps. A builder that samples the video asks its decoder for a time and receives a source frame near it. Its frame records keep both: `pts_us` is the sampling time, which every other layer refers to, and `source_identity` names the source frames that were decoded for it.

SVP v1.0 uses an aspect-preserving canonical analysis raster. The reference builder MUST compute it from displayed geometry, not raw stored pixel dimensions alone.

Canonical raster rule:

1. Apply source rotation metadata so the analysis raster matches intended display orientation.
2. Apply pixel aspect ratio to compute display aspect ratio.
3. Map the longest displayed dimension to `640` pixels.
4. Compute the shorter dimension from the display aspect ratio.
5. Round the shorter dimension to the nearest even integer. If two even integers are equally near, choose the larger even integer. Odd canonical analysis dimensions are forbidden.
6. Record the computed width and height in `manifest.json` under `canonical_analysis_raster`.
7. Both canonical analysis raster dimensions MUST be positive even integers. Every mask and depth image extent MUST match this computed canonical analysis raster exactly.

Examples:

| Displayed source | Display aspect ratio | Canonical analysis raster |
| --- | --- | --- |
| 1920x1080 landscape | 16:9 | 640x360 |
| 1080x1920 vertical | 9:16 | 360x640 |
| 1080x1080 square | 1:1 | 640x640 |
| 3840x2160 landscape | 16:9 | 640x360 |
| 2048x858 scope | about 2.39:1 | 640x268 |

The spec intentionally forbids odd canonical analysis dimensions. This keeps tensor extents, mask packing, SIMD alignment, and fixture outputs deterministic across platforms. Implementations MUST NOT keep an odd shorter dimension merely because the unrounded display-ratio calculation produced an exact odd integer.

Every decoded source frame MUST have a frame record. Spatial outputs may be stored at the canonical raster, but every record must map back to source dimensions and displayed dimensions.

A scan that reads frames only to measure the stream as a whole, such as the picture health and shot boundary scan (Sections 5.4 and 10.8), and keeps no data for any single frame does not decode source frames for this rule. Its frames need no frame record. A frame that a record names, such as the first and last frame of a shot, has one.

```json
{
  "id": "frame_00010234",
  "frame_index": 10234,
  "source_stream_id": "vstream_0001",
  "pts_us": 341133333,
  "pts_sec": "341.133333",
  "source_width": 3840,
  "source_height": 2160,
  "display_width": 3840,
  "display_height": 2160,
  "pixel_aspect_ratio": "1:1",
  "rotation_degrees_applied": 0,
  "analysis_width": 640,
  "analysis_height": 360,
  "shot_id": "shot_000301",
  "scene_id": "scene_000044",
  "source_identity": {
    "version": "frame_source_identity_v1",
    "pts_us_basis": "requested_sample_time",
    "source_frames": [
      {
        "pts": 10234000,
        "timebase": "1/30000",
        "pts_us": 341133333,
        "sampled_by": ["visual_entity_tracking"]
      },
      {
        "pts": 10235000,
        "timebase": "1/30000",
        "pts_us": 341166667,
        "sampled_by": ["ocr"]
      }
    ]
  }
}
```

`source_identity` rules, for version `frame_source_identity_v1`:

1. `pts_us_basis` is `requested_sample_time`: the record's own `pts_us` and `pts_sec` are the sampling time, not a source presentation timestamp.
2. `source_frames` lists every source frame whose pixels a stage used for this record, once each, in ascending `pts`. Stages select a frame in their own ways, so one sampling time can have more than one source frame, and one source frame can appear in more than one record.
3. `pts` is the source frame's presentation timestamp as the source states it, in units of `timebase`, the video stream's timebase written as a reduced fraction. A source whose clock jumps back can give two frames the same `pts`.
4. A source frame's `pts_us` is its time from the primary presentation start, derived from `pts` and `timebase` by Section 7 rules 8 to 11.
5. `sampled_by` names the stages that used the frame, in ascending order without repeats: `canonical`, `color`, `face_capture`, `ocr`, `shot_boundary`, or `visual_entity_tracking`.
6. A builder leaves out a source frame whose time it does not know, because the source or the decoder does not state one. It also leaves out a frame of another stream than `source_stream_id`, and a frame the source times before the primary presentation start. It MUST NOT put the sampling time or an estimate in its place. `source_frames` is empty when none is left.
7. The reference builder MUST write `source_identity` in every frame record. When any frame record of a package has it, every one MUST. A package without it makes no statement about its source frames, and a reader MUST NOT take its `pts_us` as an exact source presentation timestamp.

A violation is `ERR_FRAME_SOURCE_IDENTITY`.

### 12.2 Shots

A shot is a continuous interval of video between visual cuts, fades, or transitions.

`timeline/shots.jsonl`:

```json
{
  "id": "shot_000301",
  "start_us": 340900000,
  "end_us": 352240000,
  "start_frame_id": "frame_00010227",
  "end_frame_id": "frame_00010567",
  "cut_type_in": "hard_cut",
  "cut_type_out": "hard_cut",
  "visual_change_score": 42.8,
  "dominant_motion": "static",
  "black_frame_ratio": 0.0,
  "processor_id": "proc_shotdet_0001"
}
```

Controlled `cut_type_in` and `cut_type_out` values:

```text
hard_cut
fade
cross_dissolve
black
unknown_transition
source_start
source_end
```

Shot fields:

1. Shots cover the source in order, without gaps or overlaps. The first starts at `0`. Each later shot starts at the presentation time of its first frame, and each shot ends where the next one starts. The last ends at the video duration.
2. `start_frame_id` and `end_frame_id` name the frame records of the shot's first and last frames.
3. `cut_type_in` and `cut_type_out` name the transition at each end of the shot, and both shots of a boundary name the same transition from their own side. `hard_cut` changes the picture from one frame to the next. `fade` ramps the picture to or from black. `black` cuts to or from black frames without a ramp. `cross_dissolve` blends one picture into the next. `unknown_transition` is a gradual change that is none of these. `source_start` and `source_end` mark the start of the first shot and the end of the last. A transition through black places the boundary in the middle of the black frames. Black held longer than a transition, such as a black slate, is a shot of its own, from its first black frame to its last, at the start or end of the source too, so the first and last pictures are shots of their own. A cut or a blend between two dark pictures, such as two titles on black or two night scenes, is a boundary like any other. Dark frames that hold such a cut or blend, however briefly, are pictures rather than a transition: the change from the picture before them into them and from them into the picture after are boundaries too. Black shorter than a transition at the start or end of the source stays with the shot beside it, even when that shot is a title on black.
4. `visual_change_score` measures how much the picture changes across the shot's incoming transition, and is `0` for the first shot. Its scale belongs to the processor, which records it.
5. `black_frame_ratio` is the share of the shot's frames that are black, from `0` to `1`. A frame is black when its picture is, as Section 10.8 defines a `black` span.
6. `dominant_motion` is the camera's dominant motion over the shot: `static`, `pan`, `tilt`, `zoom_in`, `zoom_out`, or `roll`. It comes from the moves of the intentional camera path of the shot's measured stretches (Section 10.9). Each motion is followed as a distance: horizontally for `pan`, vertically for `tilt`, and for zoom and roll by how far they move the middle of the picture's side edges. A move is a run of frames over which the path's speed along one motion, from the frames on either side, stays at or above `deliberate_motion_arcmin_per_second` of the camera shake policy, 20 arc minutes a second, the speed at which motion is seen without a still reference, in one direction, for at least `minimum_move_us`, one second. The shot is named by the motion whose moves, added over its stretches, carry the picture farthest, however long the camera holds still around them or whether it comes back; a shot with no move is `static`. Zoom in and zoom out are one motion, as a pan's two directions are, so a zoom in and back out counts all its travel; a zoom move is in when the picture grows, and a shot named by zoom is `zoom_in` when its moves in carry the picture at least as far as its moves out, and `zoom_out` otherwise. Jitter does not count, and drift counts by its speed alone: a handheld shot whose drift or sway stays under the deliberate speed, or passes it for less than a move, holds its framing and is `static`, with its shake in the camera shake spans, while a sway that passes it for a move's length is seen as motion and names the shot. A shot with no measured stretch, and a builder that does not measure camera motion, leaves the field out rather than estimating it.

### 12.3 Scenes

A scene is a higher-level grouping of shots. It is still an observation layer, not a creative chapter label.

`timeline/scenes.jsonl`:

```json
{
  "id": "scene_000044",
  "start_us": 322100000,
  "end_us": 381500000,
  "shot_ids": ["shot_000287", "shot_000288", "shot_000301"],
  "visual_embedding_ref": "embed_scene_vis_000044",
  "text_embedding_ref": "embed_scene_text_000044",
  "audio_continuity_score": 0.86,
  "visual_continuity_score": 0.78,
  "transcript_topic_shift_score": 0.22,
  "processor_id": "proc_scenegrp_0001"
}
```

`visual_embedding_ref` and `text_embedding_ref` resolve to the `scene_visual` and `scene_transcript_window` index rows for this scene. Section 16.2.6 defines when each is required. Both are absent when the coverage record lists the `scene_text` and `scene_visual` categories as `omitted_by_request`.

## 13. Entity section

### 13.1 Entity definition

An SVP entity is a persistent visual thing or coherent visual region over time. Entity does not mean labeled object.

Examples:

```text
A talking head
A phone-shaped region
A hand region
A screen region
A static background panel
A moving car-shaped region
```

A conforming SVP package does not need to know what any entity is called.

### 13.2 Entities

`entities/entities.jsonl`:

```json
{
  "id": "entity_000084",
  "entity_type": "visual_entity",
  "first_seen_us": 84120000,
  "last_seen_us": 129020000,
  "track_ids": ["track_000084_a"],
  "primary_embedding_ref": "embed_entity_000084",
  "average_visibility": 0.74,
  "average_screen_area": 0.183,
  "processor_id": "proc_entitytrack_0001"
}
```

`entity_type` values in v1.0:

```text
visual_entity
background_region
screen_region
face_region
unknown_region
```

These are structural types, not labels. `face_region` means face-shaped detector output, not identity. A face entity declared by a face appearance (Section 13.5) is a `face_region` whose ID has the form `entity_face_NNNNNN`.

Every retained entity with eligible spatial evidence has one primary crop embedding, referenced by `primary_embedding_ref`. Section 16.2.7 defines the candidate evidence, the selection order, and the crop. `primary_embedding_ref` is absent when the coverage record lists the `entity_primary_crop` category as `omitted_by_request`.

A video with no persistent visual entity may have zero entity records. Builders MUST NOT synthesize a fake background entity solely to satisfy non-empty output expectations. Empty visual entity output is valid when it is the honest observation result, and Section 13.4 defines the exact constraints.

### 13.3 Entity tracks

`entities/entity_tracks.jsonl`:

```json
{
  "id": "track_000084_a",
  "entity_id": "entity_000084",
  "start_us": 84120000,
  "end_us": 129020000,
  "start_frame_id": "frame_00002523",
  "end_frame_id": "frame_00003870",
  "region_count": 1348,
  "lost_frame_count": 22,
  "reacquired": true,
  "confidence": 0.82,
  "processor_id": "proc_entitytrack_0001"
}
```

A face track (Section 13.5) is evidenced by face detection rows instead of spatial regions. It declares that with `evidence_kind: face_detection`, counts its rows in `face_detection_count`, and has a `region_count` of `0`. A track without `evidence_kind` is evidenced by regions.

### 13.4 Degenerate visual sources

Some valid videos contain no persistent moving visual entity that the core tracker can honestly represent. Examples include:

```text
static title card
slate
single still image encoded as video
near-zero-motion talking-head frame with no separable tracked region
static screen recording
black video
white video
solid-color placeholder
```

A conformant SVP package MUST still contain the required `entities/`, `spatial/`, `depth`, `masks`, `relationships/`, `embeddings/`, and `index/` files for these sources. Strict mode MUST NOT require the builder to invent entity tracks when no persistent visual entity is observed.

For degenerate visual sources:

1. `entities/entities.jsonl` MAY contain zero records.
2. `entities/entity_tracks.jsonl` MAY contain zero records.
3. `spatial/regions.jsonl` MAY contain zero records.
4. `spatial/masks.index.jsonl` MAY contain zero records.
5. `spatial/masks.blocks.svpmz` MAY be a zero-length block stream only when `masks.index.jsonl` contains zero records and no region references a mask.
6. `relationships/relationships.jsonl` MAY contain no visual relationships.
7. `spatial/depth.index.jsonl` and `spatial/depth.blocks.svpdz` MUST still represent the analyzed video frame ranges. Near-uniform depth output is valid when the source is visually uniform or depth cannot vary meaningfully.
8. The SQLite index MUST still contain the required tables. Tables representing entities, regions, masks, and visual relationships MAY contain zero rows.

Empty tracks are valid only when they are the honest observation result. They are not a loophole for skipping visual processing.

### 13.5 Face appearances

Face appearances are an optional observation layer (Section 3.7). An appearance is one face-shaped thing seen without interruption within one shot. It says where a face was detected and when, and keeps a few pictures of it, so that a search tool can later compare faces without the source video.

An appearance is not a person. The layer MUST NOT contain a name, a label, an age, gender, or emotion estimate, a face fingerprint, or any claim that two appearances are the same person. The same person in two shots is two appearances. A face on a screen, in a photo, or in a mirror is valid face-shaped evidence.

A builder MUST NOT capture faces unless it was asked to. The reference builder's switch is `--face-capture=on|off`, off by default.

#### 13.5.1 Files

`entities/face_appearances.jsonl`, one record per appearance, defined by `face-appearance.schema.json`:

```json
{
  "id": "faceapp_000007",
  "shot_id": "shot_000301",
  "entity_id": "entity_face_000007",
  "track_id": "track_face_000007",
  "start_us": 341133333,
  "end_us": 345133329,
  "start_frame_id": "frame_010234",
  "end_frame_id": "frame_010244",
  "detection_count": 6,
  "snapshot_ids": ["facesnap_000007_1", "facesnap_000007_2", "facesnap_000007_3"],
  "processor_id": "proc_face_capture_0001"
}
```

`entities/face_detections.jsonl`, one record per detected face that belongs to an appearance, defined by `face-detection.schema.json`:

```json
{
  "id": "facedet_000007_000001",
  "appearance_id": "faceapp_000007",
  "frame_id": "frame_010234",
  "sample_time_us": 341133333,
  "box_px": [302, 81, 358, 154],
  "box_norm": [0.471917, 0.225102, 0.559102, 0.427544],
  "confidence": 0.934102
}
```

`entities/face_snapshots.jsonl`, one record per stored picture, defined by `face-snapshot.schema.json`:

```json
{
  "id": "facesnap_000007_1",
  "appearance_id": "faceapp_000007",
  "detection_id": "facedet_000007_000003",
  "rank": 1,
  "path": "entities/face_snapshots/facesnap_000007_1.jpg",
  "media_type": "image/jpeg",
  "width": 256,
  "height": 256,
  "bytes": 10412,
  "blake3": "6f0c1d0f2b1f3a4f6f0c1d0f2b1f3a4f6f0c1d0f2b1f3a4f6f0c1d0f2b1f3a4f",
  "crop_box_norm": [0.447013, 0.173921, 0.584006, 0.478725],
  "landmarks_px": [[92.41, 108.77], [161.08, 107.92], [127.36, 148.55], [99.83, 184.02], [156.27, 183.4]]
}
```

Rules:

1. Every appearance has exactly one `face_region` entity and one track, used by no other appearance, and the entity lists only that track. Appearance, entity, and track share one number: `faceapp_N`, `entity_face_N`, `track_face_N`. Numbers start at 1, have at least six digits, and have no gaps.
2. Appearances are numbered in order of shot start, then `start_us`, then the first detection's `box_px` in element order, then the first detection's position in the detector's output. All three files are written in ID order.
3. A detection ID is `facedet_N_M`, where `M` counts the appearance's detections in time order from 1 with at least six digits. An appearance has at most one detection per frame, and every detection belongs to exactly one appearance.
4. A detected box is first cut to the frame, and every rule below uses the cut box. `box_norm` is that box in normalized display coordinates, rounded to six decimals. `box_px` is integer and half-open, `[x0, y0, x1, y1]` on the canonical analysis raster: the same box with its left and top edges rounded down and its right and bottom edges rounded up, within the raster. It MUST have a positive width and height.
5. `sample_time_us` equals the frame record's `pts_us`. It is the sampling time requested under the recorded sampling policy. It is not presented as a source presentation timestamp.
6. `start_us` is the first detection's `sample_time_us`. `end_us` is the last detection's `sample_time_us` plus one sample interval, or the shot's end when that is earlier. The interval bounds sampled evidence. It is not proof that the face was visible between samples.
7. Every detection's `sample_time_us` lies in the appearance's shot interval.
8. The entity's `first_seen_us` and `last_seen_us` and the track's `start_us` and `end_us` equal the appearance's `start_us` and `end_us`. The track's frame IDs equal the appearance's, and its `face_detection_count` equals `detection_count`.
9. Face entities get no spatial region, mask, or depth record, and no relationship record except the `embedding_source_is` link from their primary crop embedding (Section 16.2.7). A builder MUST NOT synthesize one. Their shot is named by the appearance record.

#### 13.5.2 Capture policy `face_capture_v1`

| Parameter | Value | Reason |
| --- | --- | --- |
| `max_sample_interval_us` | 666,666 | Faces are looked for in frames the visual tracker already samples, so the video is not read twice. The stride is the largest whole number of tracker samples that fits in this interval: every sample at low tracking quality, every second at medium, and every third at high. |
| `detection_long_edge_px` | 1,280 | The frame is shrunk to this long edge to find faces, and never enlarged. At 640, faces 24 to 40 pixels tall are found about half as often. |
| `min_confidence` | 0.8 | Below this, detections are mostly hands, objects, and faces too blurred to compare. |
| `min_face_height_px` | 40 | In source display pixels, counting only the part inside the frame. Smaller faces rarely hold enough detail to compare. |
| `max_detections_per_frame` | 64 | Bounds the work and output of one crowded frame. The highest-confidence detections are kept, and the number dropped is recorded. |
| `duplicate_iou` | 0.3 | Two detections that overlap more than this are one face. The more confident one is kept. |
| `min_link_iou` | 0.3 | A face must overlap its own last position to continue. |
| `max_link_scale` | 1.6 | A face may not change height by more than this factor between samples. |
| `min_link_margin` | 0.15 | When two candidates overlap almost equally, neither continues. |
| `min_link_similarity` | 0.4 | The two faces must also look alike, by cosine similarity of the matcher's vectors. This separates people who trade places, and cuts the shot detector missed. |
| `snapshots_per_appearance` | 3 | One picture loses matches that three find. More than three adds little. |
| `snapshot_edge_px` | 256 | Enough for the matcher, at about 10 KB a picture. |
| `snapshot_margin` | 0.25 | Extra context on each side, as a fraction of the longer side of the box, so alignment does not run off the picture. |
| `max_snapshot_bytes` | 65,536 | Bounds what a reader must load for one picture. |

Retuned values ship as a new policy version.

**Sampling.** Each tracker window contributes the first frame of the window and every stride-th frame after it, up to but not including the start of the next window. When visual tracking is off, the windows and samples of medium tracking quality are used. Windows therefore never sample the same moment twice, and two neighboring samples are never further apart than `max_sample_interval_us`. After the last sample of the video, at most one sample interval and half a tracker interval remain unsampled. A face seen only between two samples, or in a shot too short to contain one, can be missed.

**Linking.** Only neighboring planned samples are compared, so nothing links across an uncovered span. Two detections may link when no shot starts after the earlier sample and at or before the later one, their boxes overlap by at least `min_link_iou`, their heights differ by at most `max_link_scale`, and their similarity is at least `min_link_similarity`. A link is made only when each detection is the other's best overlap and beats the runner-up on both sides by `min_link_margin`. A sample without the face ends the appearance. Nothing is bridged, so a doubtful case becomes two appearances, never one appearance with two people in it.

**Matcher vectors.** The vectors used for linking exist only while the package is being built. They MUST NOT be written to the package, its provenance, or any file that outlives the build. A recovery journal (Section 20.4) may hold them while its build can still be resumed; the journal is deleted when the build succeeds.

**Snapshots.** An appearance keeps its `snapshots_per_appearance` most confident detections, or all of them when it has fewer. Equal confidence is settled by the earlier sample. `rank` counts from 1 in that order, and a snapshot's ID is `facesnap_N_<rank>`. Every appearance has at least one snapshot.

A snapshot is cut from the very frame the face was detected in, the face frame. The face frame has the resolution of the source's displayed frame, except that a frame whose long edge exceeds 3,840 pixels is first reduced to that size. The snapshot is a square of whole face-frame pixels: its side is the longer side of the box times `1 + 2 × snapshot_margin`, rounded up, and its left and top edges place it centered on the box, rounded down. It is resampled to `snapshot_edge_px` in both directions. Parts of the square outside the frame are black. `crop_box_norm` is the square in normalized display coordinates, rounded to six decimals, and MAY extend outside `[0, 1]`. `landmarks_px` holds the detector's five points in snapshot pixels, rounded to two decimals, in this order: the eye on the left side of the picture, the eye on the right side, the nose tip, the mouth corner on the left side, and the mouth corner on the right side. A matcher needs them to align the face.

A snapshot is a baseline JPEG of one image, 8-bit 4:2:0, with no metadata segments: no EXIF, XMP, ICC profile, comment, or thumbnail. Its bytes depend only on its own frame, box, and this policy.

## 14. Spatial section

### 14.1 Coordinate system

SVP uses two coordinate systems:

1. Normalized coordinates in `[0.0, 1.0]` relative to the visible displayed frame.
2. Analysis raster pixel coordinates relative to the computed canonical analysis raster defined in Section 12.1.

Origin is top-left. `x` increases right. `y` increases down.

The canonical analysis raster is package-specific. A 16:9 landscape package usually uses `640x360`, a vertical package usually uses `360x640`, and a square package uses `640x640`. Spatial readers MUST read `manifest.json` and MUST NOT assume fixed `640x360` dimensions.

For image block types, `SVPBlockHeaderV1.extent_0` is width and `extent_1` is height. For depth and mask blocks, those extents MUST match `manifest.canonical_analysis_raster.width` and `manifest.canonical_analysis_raster.height` exactly.

### 14.2 Regions

A region is an entity's spatial observation at a specific frame.

`spatial/regions.jsonl`:

```json
{
  "id": "region_000084_00010234",
  "entity_id": "entity_000084",
  "track_id": "track_000084_a",
  "frame_id": "frame_00010234",
  "pts_us": 341133333,
  "box_norm": [0.4125, 0.1833, 0.7468, 0.9222],
  "box_px": [264, 66, 478, 332],
  "centroid_norm": [0.5796, 0.5527],
  "screen_area_ratio": 0.247,
  "mask_ref": "mask_000084_00010234",
  "depth_ref": "depth_00010234",
  "depth_summary": {
    "median_inverse_depth": 0.712,
    "near_percentile_10": 0.812,
    "far_percentile_90": 0.424
  },
  "visibility": 0.91,
  "occlusion_ratio": 0.04,
  "confidence": 0.86
}
```

`box_norm` and `box_px` are both required.

### 14.3 Masks

Masks are stored as compressed binary foreground observations at the computed canonical analysis raster. RC1 stores masks in an SVP mask block stream, not in a raw `.zst` file. If no regions exist, the mask index may be empty and the mask block stream may be zero bytes, as constrained by Section 13.4 and the validation rules.

`spatial/masks.index.jsonl`:

```json
{
  "id": "mask_000084_00010234",
  "region_id": "region_000084_00010234",
  "frame_id": "frame_00010234",
  "width": 640,
  "height": 360,
  "encoding": "svp-rle-v1",
  "block_file": "spatial/masks.blocks.svpmz",
  "block_offset": 8821044,
  "block_length": 556,
  "payload_offset": 8821204,
  "uncompressed_size": 416,
  "compressed_size": 396,
  "payload_blake3": "3cf2...",
  "block_blake3": "51db..."
}
```

RLE rules:

1. Masks are binary foreground masks.
2. RLE starts with background run length.
3. Runs are unsigned LEB128 integers.
4. Scan order is row-major from top-left to bottom-right.
5. The decoded run total MUST equal `width * height`. The `width` and `height` values MUST match the package canonical analysis raster.

### 14.4 Depth

Depth is stored per frame at the computed canonical analysis raster as normalized relative inverse depth. RC1 stores depth in an SVP depth block stream, not in a raw `.zst` file. Near-uniform depth is valid for static, flat, blank, or otherwise degenerate visual sources when provenance records successful depth processing.

`spatial/depth.index.jsonl`:

```json
{
  "id": "depth_00010234",
  "frame_id": "frame_00010234",
  "width": 640,
  "height": 360,
  "value_type": "uint16_relative_inverse_depth",
  "normalization": "near_is_larger",
  "block_file": "spatial/depth.blocks.svpdz",
  "block_offset": 18821440,
  "block_length": 195832,
  "payload_offset": 18821600,
  "uncompressed_size": 460800,
  "compressed_size": 195672,
  "processor_id": "proc_depth_0001",
  "payload_blake3": "91af...",
  "block_blake3": "04d9..."
}
```

Depth values:

```text
0      = farthest valid relative depth in the frame
65535  = nearest valid relative depth in the frame
```

Depth block `width` and `height` values MUST match the package canonical analysis raster. Depth is relative inside the observed frame or shot context. Cross-shot absolute comparison MUST NOT be assumed in v1.0.

### 14.5 SVP binary block header

Depth, mask, and embedding payload files are SVP block streams. A block stream is a concatenation of one or more blocks:

```text
[SVPBlockHeaderV1][compressed payload][SVPBlockHeaderV1][compressed payload]...
```

Every block header is exactly 160 bytes in RC1. All integer fields are little-endian. Readers MUST reject blocks with unknown `version`, unsupported `compression`, invalid `header_size`, mismatched hashes, invalid block type for strict v1.0, or payload ranges outside the declared file length.

Header layout:

| Offset | Size | Field | Type | Required value or meaning |
| ---: | ---: | --- | --- | --- |
| 0 | 4 | magic | bytes | `SVPB` |
| 4 | 2 | version | uint16 | `1` |
| 6 | 2 | header_size | uint16 | `160` |
| 8 | 1 | block_type | uint8 | `0x01` depth, `0x02` mask, `0x03` embedding. `0x04` is reserved for future audio feature tensors and MUST NOT appear in strict v1.0 packages. |
| 9 | 1 | compression | uint8 | `0x01` Zstandard |
| 10 | 1 | endian | uint8 | `0x01` little-endian |
| 11 | 1 | flags | uint8 | `0` in RC1 |
| 12 | 8 | uncompressed_size | uint64 | Decompressed payload byte count |
| 20 | 8 | compressed_size | uint64 | Compressed payload byte count |
| 28 | 4 | extent_0 | uint32 | Width for image blocks, vector count for embedding blocks |
| 32 | 4 | extent_1 | uint32 | Height for image blocks, vector dimension for embedding blocks |
| 36 | 4 | extent_2 | uint32 | Channel or plane count |
| 40 | 4 | dtype | uint32 | Payload dtype enum |
| 44 | 8 | start_frame | uint64 | First frame index, or `UINT64_MAX` for non-frame blocks |
| 52 | 8 | frame_count | uint64 | Number of frames represented, or `0` for non-frame blocks |
| 60 | 8 | start_us | int64 | Inclusive start time, or `-1` when not time-bound |
| 68 | 8 | end_us | int64 | Exclusive end time, or `-1` when not time-bound |
| 76 | 32 | payload_blake3 | bytes | BLAKE3 of compressed payload bytes |
| 108 | 32 | header_blake3 | bytes | BLAKE3 of header bytes with this field zeroed |
| 140 | 20 | reserved | bytes | All zero |

`header_blake3` is computed over the 160-byte header after replacing bytes `108..139` with zero bytes. `payload_blake3` is computed over the compressed payload exactly as stored after the header.

Dtype enum:

| Value | Meaning |
| ---: | --- |
| 1 | `uint8` |
| 2 | `uint16` |
| 3 | `float16` |
| 4 | `float32` |
| 5 | `bitpacked_lsb_first` |
| 6 | `svp-rle-v1` |

Block type registry:

| Value | Name | Strict v1.0 package behavior |
| ---: | --- | --- |
| `0x00` | Invalid | Forbidden. Readers MUST reject. |
| `0x01` | Depth tensor | Required for depth blocks. |
| `0x02` | Mask tensor | Required for mask blocks. |
| `0x03` | Embedding tensor | Required for embedding blocks. |
| `0x04` | Audio feature tensor | Reserved for a future SVP version. MUST NOT appear in strict v1.0 packages. |
| `0x05`-`0x7F` | Future SVP core block types | Reserved. MUST NOT appear in strict v1.0 packages. |
| `0x80`-`0xFE` | Implementation-private experimental | Forbidden in strict v1.0 packages. Experimental streams MUST NOT be placed inside `.svp` Core. |
| `0xFF` | Sentinel | Forbidden as a persisted block type. |

Block type conventions:

```text
Depth block:
  block_type = 0x01
  extent_0 = width
  extent_1 = height
  extent_2 = 1
  dtype = 2 for uint16 relative inverse depth

Mask block:
  block_type = 0x02
  extent_0 = width
  extent_1 = height
  extent_2 = mask planes in the block
  dtype = 5 for bitpacked masks or 6 for svp-rle-v1

Embedding block:
  block_type = 0x03
  extent_0 = vector count
  extent_1 = vector dimension
  extent_2 = 1
  dtype = 4 for float32
```

Compressed blocks are not zero-copy to decoded arrays. The correct performance guarantee is memory-mappable block discovery with bounded decompression.

## 15. Relationship graph

Relationships are required. They turn disconnected observations into queryable structure.

`relationships/relationships.jsonl`:

```json
{
  "id": "rel_00044210",
  "type": "overlaps",
  "source_id": "entity_000084",
  "target_id": "entity_000012",
  "start_us": 341133333,
  "end_us": 343100000,
  "evidence": {
    "region_ids": ["region_000084_00010234", "region_000012_00010234"],
    "iou": 0.17,
    "depth_order": "source_in_front"
  },
  "confidence": 0.79,
  "processor_id": "proc_relationships_0001"
}
```

Controlled relationship types in v1.0:

```text
appears_in_shot
appears_in_scene
visible_during_speech
visible_during_word_range
overlaps
near
contains
contained_by
enters_frame
exits_frame
occludes
occluded_by
moves_with
stationary_relative_to_camera
foreground_relative_to
background_relative_to
speaker_active_during_entity_visible
```

Relationships are observations computed from time, masks, depth, transcript, speaker segments, and motion. They are not creative descriptions.

Face entities (Section 13.5) take part in no relationship. The appearance record names their shot.

## 16. Embeddings

### 16.1 Embedding sets

`embeddings/embedding_sets.json` describes all embedding spaces. `embedding-set.schema.json` defines each set.

```json
{
  "sets": [
    {
      "id": "embedset_text_nomic_v15",
      "modality": "text",
      "model_id": "model_nomic_embed_text_v1_5",
      "model_bundle_id": "model_nomic_embed_text_v1_5@ac6fcd7-fp32+blake3_52382b910102",
      "model_blake3": "52382b91...",
      "model_file_blake3": "34f5f98a...",
      "preprocessing_id": "nomic_text_v1_5_search_v1",
      "dimension": 768,
      "dtype": "float32",
      "normalized": true,
      "normalization": "l2",
      "source_slug": "nomic-ai/nomic-embed-text-v1.5"
    },
    {
      "id": "embedset_vision_nomic_v15",
      "modality": "vision",
      "model_id": "model_nomic_embed_vision_v1_5",
      "model_bundle_id": "model_nomic_embed_vision_v1_5@e3a725b-fp32+blake3_64e002913ea3",
      "model_blake3": "64e00291...",
      "model_file_blake3": "25225ec8...",
      "preprocessing_id": "nomic_vision_v1_5_frame_stretch_v1",
      "dimension": 768,
      "dtype": "float32",
      "normalized": true,
      "normalization": "l2",
      "source_slug": "nomic-ai/nomic-embed-vision-v1.5"
    },
    {
      "id": "embedset_voice_eres2net_base_v1",
      "modality": "voice",
      "model_id": "model_sherpa_onnx_diarization",
      "model_bundle_id": "model_sherpa_onnx_diarization@9403a69-asset-198893098+blake3_6f318eafdbe9",
      "model_blake3": "6f318eaf...",
      "model_file_blake3": "ca14b5dc...",
      "preprocessing_id": "sherpa_eres2net_pcm16k_v1",
      "dimension": 512,
      "dtype": "float32",
      "normalized": true,
      "normalization": "l2"
    }
  ]
}
```

Set rules:

1. `modality` is `text`, `vision`, or `voice`.
2. `model_blake3` is the bundle digest. `model_file_blake3` is the digest of the bundle file that the contract runs: the `model` role for the text and vision models and the `embedding` role for the diarization bundle.
3. `preprocessing_id` names the model contract the vectors were produced with (Section 5.10). It MUST name a contract of the referenced model in the reference model set used for the build, and `dimension`, `dtype`, and `normalization` MUST equal that contract's output.
4. A set's identity is its model artifact and its `preprocessing_id`. Two sets with different model artifacts or different `preprocessing_id` values MUST have different `id` values. Vectors from different set identities MUST NOT be compared as one space. The set `id` is a package-local name; compatibility across packages comes from the recorded model and contract fields, not from the name.
5. Entity primary crops use a different vision contract from shot keyframes, so they use their own set, for example `embedset_vision_crop_nomic_v15` with `preprocessing_id: nomic_vision_v1_5_crop_fit_v1`.
6. A set is published only when at least one vector uses it.
7. A set without `preprocessing_id` is a legacy unversioned set. Readers MUST NOT compare it with a versioned set.

### 16.2 Embedding index

`embeddings/embeddings.index.jsonl`:

```json
{
  "id": "embed_scene_text_000044",
  "embedding_set_id": "embedset_text_nomic_v15",
  "input_ref": "scene_000044",
  "input_kind": "scene_transcript_window",
  "model_id": "model_nomic_embed_text_v1_5",
  "model_bundle_id": "model_nomic_embed_text_v1_5@ac6fcd7-fp32+blake3_52382b910102",
  "model_blake3": "52382b91...",
  "dim": 768,
  "normalization": "l2",
  "start_us": 322100000,
  "end_us": 381500000,
  "block_file": "embeddings/embeddings.blocks.svpez",
  "block_offset": 1048576,
  "block_length": 3218,
  "payload_offset": 1048736,
  "uncompressed_size": 3072,
  "compressed_size": 3058,
  "vector_index": 0,
  "dimension": 768,
  "dtype": "float32",
  "payload_blake3": "b8a1...",
  "block_blake3": "74bc..."
}
```

Embedding blocks use the SVP binary block header with `block_type = 0x03`, `extent_0 = vector count`, `extent_1 = vector dimension`, `extent_2 = 1`, and `dtype = 4`.

#### 16.2.1 Index row fields

`embedding-index-record.schema.json` defines each row. Rules:

1. Every row MUST carry the Section 5.10 model fields `model_id`, `model_bundle_id`, `model_blake3`, `dim`, and `normalization`, plus `input_ref`. They MUST equal the referenced set's `model_id`, `model_bundle_id`, `model_blake3`, `dimension`, and `normalization`, and the matching model record in `provenance/model_hashes.jsonl`. `dim` and `dimension` MUST be equal.
2. `vector_index` is the zero-based slot of the row's vector within the block at `block_offset`. It MUST be less than that block's `extent_0`. A reference builder writes one vector per embedding block, so every row it writes carries `vector_index: 0`.
3. `block_offset` is the offset of the block header, `block_length` includes the header and compressed payload, and `payload_offset`, `uncompressed_size`, and `compressed_size` locate and size the payload, as in Section 17.3.
4. `payload_blake3` is the BLAKE3 of the compressed payload bytes and equals the header field `payload_blake3`. `block_blake3` is the BLAKE3 of the referenced block header computed as `header_blake3` (Section 14.5) and equals that header field. The two digests are distinct and MUST NOT be substituted for each other. Every embedding digest field (`model_blake3`, `model_file_blake3`, `payload_blake3`, and `block_blake3`) in sets, rows, and `binary_blocks` is written as 64 lowercase hexadecimal characters without a prefix, and is compared with a prefixed registry or provenance digest by its hexadecimal value.
5. Interval input kinds carry the half-open `start_us` and `end_us` defined for their kind in Section 16.2.2. Point input kinds carry `sample_time_us` and `source_frame_ref` instead. An embedding block header carries only a nonempty interval, so its `start_us` and `end_us` equal the row's interval when the row's `end_us` is greater than its `start_us`, and are both `-1` otherwise. The header is therefore `-1`, `-1` for point kinds and for an interval row of zero length. A `text_observation` row for a text region seen on a single sample has `start_us` equal to `end_us`: the row keeps those times, and its block header carries `-1`, `-1`, like a point kind.
6. Rows are written in canonical order: by category in the order of Section 16.2.3, then by the stable source order or ID defined for the category. Record IDs, slots, and ordering MUST NOT depend on worker count, task completion order, or package offsets.
7. **Unit-norm tolerance.** A stored vector is normalized when `|‖v‖₂ − 1| ≤ d × 2⁻²⁴`, where `‖v‖₂` is computed in double precision from the decoded float32 values and `d` is the set's declared dimension. 2⁻²⁴ is the float32 unit roundoff. A producer that L2-normalizes in float32 with ordinary summation stays within about `(d / 2 + 2) × 2⁻²⁴` of unit length: the sum of squares carries at most about `d` roundings, the square root halves that relative error, and each divided component adds one rounding. `d × 2⁻²⁴` therefore covers every conforming float32 producer and still rejects a vector that was never normalized. For the reference dimensions the tolerance is 4.57763671875 × 10⁻⁵ at 768 and 3.0517578125 × 10⁻⁵ at 512. The 85 reference text parity vectors (`packages/svp-vision/tests/fixtures/text_embedding_parity/vectors.f32`, 768 dimensions) deviate from unit length by at most 6.7 × 10⁻⁸. This rule owns the tolerance. Builders and validators derive it from `d` and MUST NOT substitute another fixed value.

**Historical global ordinals.** Packages written before this rule may carry a stream-global ordinal in `vector_index`. A row whose `vector_index` is not less than the referenced block's `extent_0` is such a historical ordinal. A validator reports it with `ERR_EMBEDDING_RECORD_INVALID`, names the condition as a historical global ordinal in the finding, and may resolve the vector by `block_offset` alone only to continue diagnosis, so the metadata difference does not hide other findings such as missing coverage.

#### 16.2.2 Input kinds

| `input_kind` | `input_ref` | Set modality and contract | Coverage category | Owning reference | Time fields |
| --- | --- | --- | --- | --- | --- |
| `transcript_chunk` | `chunk_` record ID | text, `nomic_text_v1_5_search_v1` | `transcript_chunk` | chunk `embedding_ref` | chunk `start_us`, `end_us` |
| `text_observation` | `text_region_` ID of the observation | text, `nomic_text_v1_5_search_v1` | `visible_text` | none | region `start_us`, `end_us` |
| `shot_keyframe` | `shot_` ID | vision, `nomic_vision_v1_5_frame_stretch_v1` | `shot_keyframe` | none | `sample_time_us` and `source_frame_ref` of the shot's `start_frame_id` |
| `scene_transcript_window` | `scene_` ID | text, `nomic_text_v1_5_search_v1` | `scene_text` | scene `text_embedding_ref` | scene `start_us`, `end_us` |
| `scene_visual` | `scene_` ID | vision, `nomic_vision_v1_5_frame_stretch_v1` | `scene_visual` | scene `visual_embedding_ref` | scene `start_us`, `end_us` |
| `entity_primary_crop` | `entity_` ID | vision, `nomic_vision_v1_5_crop_fit_v1` | `entity_primary_crop` | entity `primary_embedding_ref` | `sample_time_us` and `source_frame_ref` of the selected crop |
| `speaker_voice` | `speaker_` ID | voice, `sherpa_eres2net_pcm16k_v1` | `speaker_voice` | speaker `embedding_ref` | envelope of the selected sample ranges |
| `speaker_voice_observation` | `voiceobs_` record ID | voice, `sherpa_eres2net_pcm16k_v1` | `speaker_voice` | observation `embedding_ref` | envelope of the sampled ranges |

`transcript_chunk`, `text_observation`, `scene_transcript_window`, `scene_visual`, `speaker_voice`, and `speaker_voice_observation` are interval kinds. `shot_keyframe` and `entity_primary_crop` are point kinds.

`(input_kind, input_ref, embedding_set_id)` identifies exactly one row. It is the key that maps a search row to its embedding record and the equivalence pairing key (Section 5.16.2). A visible-text row keeps the existing reference: its `input_ref` is the observation's `text_region_id`, and its record ID is `embed_` followed by the observation's `text_observation_id`.

Embedding record IDs are deterministic. For a source ID with prefix `p_` and suffix `s`, the reference record IDs are:

```text
transcript_chunk           embed_<chunk ID>            embed_chunk_000001_000256
text_observation           embed_<text observation ID>
shot_keyframe              embed_keyframe_<shot ID>    embed_keyframe_shot_000301
scene_transcript_window    embed_scene_text_<s>        embed_scene_text_000044
scene_visual               embed_scene_vis_<s>         embed_scene_vis_000044
entity_primary_crop        embed_entity_<s>            embed_entity_000084
speaker_voice              embed_voice_<speaker ID>    embed_voice_speaker_0001
speaker_voice_observation  embed_voice_<obs ID>        embed_voice_voiceobs_w000003_0002
```

#### 16.2.3 Required embedding coverage

Required embedding coverage:

```text
One text embedding per transcript chunk                          transcript_chunk
One text embedding per visible-text observation with text        visible_text
One vision embedding per shot keyframe                           shot_keyframe
One text embedding per scene whose transcript window has words   scene_text
One vision embedding per scene                                   scene_visual
One vision embedding per entity primary crop                     entity_primary_crop
One file-level voice embedding per anonymous speaker that meets
  the voice selection policy's minimum selected speech
  requirement, and one voice embedding per diarization voice
  observation that meets the same minimum                        speaker_voice
```

A visible-text observation has text when its `normalized_text`, or its `raw_text` when `normalized_text` is empty, is nonempty. Relationships are not an embedding category. They stay searchable as structured records through the relationship table and the graph, and they have no input kind, no vectors, no switch, and no coverage entry.

Coverage rules:

1. An empty source set requires zero vectors of its kind. A completed transcript with no words, a package with no retained entities, or a package with no speakers is covered with zero rows.
2. A processing failure never establishes absence. A missing model or runtime, a failed decode, or a failed inference on a required input is a build failure, not an empty category.
3. A blocked transcript, one whose `transcript.json` `asr_status` is not `ran`, is not an empty category. It is a processing failure, reported by transcript validation and provenance (Section 16.2.5 item 7) and by coverage, never treated as absence. A conforming builder's draft validation of such a package therefore fails, and the package is not published. A validator reports such a package the same way wherever it is found, including a package written by another builder. A blocked package carries an empty `transcript/words.jsonl`, an empty `transcript/speakers.jsonl`, and an empty `transcript/speaker_segments.jsonl`. When `transcript_chunk` is `enabled`, `transcript/chunks.jsonl` exists with zero records, and when `speaker_voice` is `enabled`, `transcript/speaker_voice_observations.jsonl` exists with zero records and no voice set or voice rows exist. No speaker row exists, so no `voice_embedding.status` is written. The coverage record lists those categories as `enabled`, because the build requested them. A validator reports `ERR_EMBEDDING_REQUIRED_COVERAGE_MISSING` for each enabled category whose inputs come from the transcript (`transcript_chunk`, `scene_text`, and `speaker_voice`) and names the blocked transcript as the cause. Zero chunks, zero scene text windows, or zero speakers in a blocked package never satisfy coverage.
4. Empty embedding files are permitted only when the index is empty and every applicable coverage requirement permits zero vectors.
5. Each required vector MUST be finite, normalized float32 (Section 16.2.1 item 7), resolve to a valid embedding block, and have exactly one row for its `(input_kind, input_ref, embedding_set_id)`.
6. Every owning reference that is present MUST resolve to the row of the expected kind, owner, modality, and interval, and every row MUST resolve its `input_ref` to an existing record of the layer its kind names.

#### 16.2.4 Recorded omission and the coverage record

A builder MAY skip a required embedding category only at explicit request, and only when the package records that the category was skipped by request. The record is `provenance/embedding_coverage.json`, defined by `embedding-coverage.schema.json`:

```json
{
  "schema_version": "svp-embedding-coverage-1",
  "categories": {
    "transcript_chunk": {"state": "enabled"},
    "visible_text": {"state": "enabled"},
    "shot_keyframe": {"state": "enabled"},
    "scene_text": {"state": "omitted_by_request", "switch": "--scene-embeddings"},
    "scene_visual": {"state": "omitted_by_request", "switch": "--scene-embeddings"},
    "entity_primary_crop": {"state": "enabled"},
    "speaker_voice": {"state": "enabled"}
  }
}
```

Each category entry is `{"state": "enabled"}` or `{"state": "omitted_by_request", "switch": "<switch>"}`. The switch names the build request that selected the omission:

| Switch | Categories |
| --- | --- |
| `--transcript-chunk-embeddings` | `transcript_chunk` |
| `--scene-embeddings` | `scene_text` and `scene_visual`, which always share one state |
| `--entity-crop-embeddings` | `entity_primary_crop` |
| `--voice-embeddings` | `speaker_voice`, including voice observation rows |

`visible_text` and `shot_keyframe` have no switch and are always `enabled`.

Rules:

1. The record states the request. It never states a failure. A category that fails is a build failure and produces no published package. This includes the categories of a blocked transcript (Section 16.2.3 rule 3).
2. Model, runtime, audio, decode, and execution failures MUST NOT select `omitted_by_request` implicitly.
3. An `omitted_by_request` category has no expected vectors and no owning references. Its sets, rows, owning references, and category-specific records MUST be absent: no `transcript/chunks.jsonl` for `transcript_chunk`, no scene embedding references for the scene categories, no `primary_embedding_ref` for `entity_primary_crop`, and no voice set, voice rows, or `transcript/speaker_voice_observations.jsonl` for `speaker_voice`. Vectors or references present for a category recorded as omitted are a contradiction reported as `ERR_EMBEDDING_RECORD_INVALID`.
4. A validator reports one `INFO_EMBEDDING_OMITTED_BY_REQUEST` finding per omitted category. A recorded, requested omission is not a conformance failure.
5. A category that is missing without a record remains `ERR_EMBEDDING_REQUIRED_COVERAGE_MISSING`, whatever the cause.
6. A category absent from the record is never an omission by request. A conforming package records every category. During staged delivery of the reference builder, a release that has not yet implemented a category's producer leaves that category out of the record, and the matching reference validator release does not enforce it. Once every category's producer is present, a category absent from the record is missing coverage.

#### 16.2.5 Transcript chunks

`transcript/chunks.jsonl` records the semantic transcript windows that are embedded and searched. `transcript-chunk-record.schema.json` defines each record:

```json
{
  "id": "chunk_000001_000256",
  "first_word_id": "word_000001",
  "last_word_id": "word_000256",
  "word_count": 256,
  "start_us": 84120000,
  "end_us": 171940000,
  "start_sec": "84.120",
  "end_sec": "171.940",
  "chunk_policy_id": "transcript_word_window_v1",
  "embedding_ref": "embed_chunk_000001_000256"
}
```

The chunk policy `transcript_word_window_v1` is:

1. **Input.** The finalized `transcript/words.jsonl` in its canonical order, including source record order for tied starts. Word IDs MUST be unique and timestamps valid. The policy reads only `transcript.json` `asr_status` and the word stream. It never reads `language`, ASR execution chunks, sentence breaks, speaker turns, time gaps, or worker partitions.
2. **Units.** Each word record without `attached_to_word_id` is one lexical unit, including fillers and words that contain punctuation. A record with `attached_to_word_id` belongs to its owning unit, follows it into every window that contains the owner, and consumes no slot. The owner MUST be an existing record without `attached_to_word_id`. A dangling attachment, an attachment to an attached record, or otherwise malformed input is a processing error.
3. **Windows.** The target is 256 units and the overlap is 32 units, so the stride is 224 units. The target and overlap are the RC2 chunking values, and whole word units keep chunk boundaries on word IDs. For `N` units, the first window starts at unit 0. A window starting at unit `s` holds units `s` through `min(s + 256, N) − 1`. If `s + 256 < N`, the next window starts at `s + 224`. Otherwise no further window is emitted. A short final window is therefore emitted only when it adds coverage, and every unit is covered.
4. **Bounds and time.** `first_word_id` and `last_word_id` are the window's first and last units, inclusive. `word_count` is the window's unit count. `start_us` is the minimum `start_us` and `end_us` is the maximum `end_us` over every record in the window, attached records included, so an overlapping word can extend the range. `start_sec` and `end_sec` are derived from them as Section 7 requires.
5. **ID.** The chunk ID is `chunk_<F>_<L>`, where `<F>` and `<L>` are the parts of `first_word_id` and `last_word_id` after the `word_` prefix. A word ID used as a chunk boundary MUST have a suffix of lowercase ASCII letters and digits only, so the ID is unambiguous. A validator recomputes the ID from the boundary fields.
6. **Rendering.** The embedded text is built from observed `text` values. Units are joined in window order with one U+0020 space. Each attached record's `text` is appended directly after its owner's text, in canonical stream order, with no separator. The rendered UTF-8 string then receives the `search_document: ` prefix and the model normalization of the text contract (Section 5.10). The word stream and this rendering recover the exact embedded text and its word-level evidence.
7. **Empty and blocked transcripts.** A completed transcript (`asr_status: ran`) with zero word records produces zero chunks and an empty `transcript/chunks.jsonl`. This includes a completed transcript with speech evidence but zero recognized words. A transcript whose `asr_status` is not `ran` is a processing failure governed by transcript validation and provenance, even when its word stream is empty, and never establishes the absence of chunks. Such a package carries an empty `transcript/chunks.jsonl` and chunk coverage is reported as missing, so its draft validation fails and a conforming builder does not publish it (Section 16.2.3 rule 3).
8. **Records.** Chunks are written in window order. Each chunk record carries `embedding_ref` to its `transcript_chunk` row. Chunk records exist only to be embedded: when `transcript_chunk` is `omitted_by_request`, no chunk records or chunk index rows are written.
9. **Index.** Each chunk gets an `objects` row and a `temporal_spans` row keyed by chunk ID, and its vector gets a `vector_index` row (Section 17.2). Exact phrase search stays anchored to word records.

#### 16.2.6 Scene inputs

Scene embeddings are computed after timeline grouping, transcript completion, and shot keyframe inference. Scene embeddings never feed back into the definition of their source scene.

1. **`scene_transcript_window`.** The window holds each unattached word record whose `start_us` lies in the half-open scene interval, plus the records attached to those words. A word that straddles a boundary belongs to the scene where it starts. The window is rendered with the transcript chunk rendering (Section 16.2.5 item 6) in canonical word order and embedded with the text contract, including its overflow rule. The row's interval is the whole scene interval, and the scene's `text_embedding_ref` points to it. A scene whose window contains word records with observed text MUST have a scene text embedding. A completed transcript window with no words carries no `text_embedding_ref`, and provenance records that the window was empty. A transcript whose `asr_status` is not `ran` cannot establish that absence. Inference failure on a nonempty window is a coverage failure.
2. **`scene_visual`.** The vector combines the `shot_keyframe` vector of every member shot in `shot_ids`, ordered by keyframe time with the shot ID as tie-breaker. The combination is an equal-weight sum of the unit vectors accumulated in double precision in that order, then L2-normalized. A one-shot scene uses its shot vector directly. The row's interval is the scene interval, and the scene's `visual_embedding_ref` points to it. Missing shot membership, a missing member keyframe vector, and a non-finite or zero aggregate are coverage failures. Coverage is over shots, one designated frame each, so it has no fixed temporal gap guarantee: a long shot may contain visual events outside its keyframe.

#### 16.2.7 Entity primary crops

Every retained entity with eligible spatial evidence has one primary crop embedding:

1. **Candidates.** A candidate comes from one of three evidence sources, all read after tracker retention, the OCR-derived entity fallback, and any face entity merge:
   - a tracked entity's finalized regions on its tracks (`source_evidence_kind: spatial_region`), using the region's `frame_id` and `box_px`;
   - a text-derived entity's explicitly referenced text regions (`source_evidence_kind: text_region`), each on the frame with the earliest canonical PTS among its observation's `source_frame_ids`, using the region's `bbox_px`;
   - a declared face entity's face detection rows (`source_evidence_kind: face_detection`), each with integer half-open bounds in the canonical analysis raster.
2. **Pixel bounds.** Every candidate box becomes integer half-open bounds `[x0, x1) × [y0, y1)` on the canonical analysis raster of width `W` and height `H`, with no rounding added by this policy:
   - A spatial region's `box_px` is `[x0, y0, x1, y1]`. The builder writes it from an integer pixel rectangle as `[x, y, x + width, y + height]`, so it is used as written.
   - A text region's `bbox_px` is `[left, top, right, bottom]`. The builder writes each coordinate as the detector's integer source-frame bound scaled to the canonical raster and rounded half away from zero, so it is already integer and is read as `x0 = left`, `y0 = top`, `x1 = right`, `y1 = bottom`.
   - A face detection row's bounds are used as written.

   The bounds are then clamped to the raster: `x0 = max(x0, 0)`, `y0 = max(y0, 0)`, `x1 = min(x1, W)`, `y1 = min(y1, H)`. The candidate's area is `(x1 − x0) × (y1 − y0)` after clamping. A box with a non-integer coordinate is malformed evidence, not a candidate.
3. **Eligibility.** A candidate MUST resolve to an actual canonical analysis frame, and its clamped bounds MUST satisfy `x1 > x0` and `y1 > y0`.
4. **Selection.** The winner is the candidate with the largest clamped integer pixel area, then the earliest frame presentation time, then the smallest evidence ID in byte order. The same rule applies to every source. No detector threshold or quality score takes part.
5. **Crop.** The crop is the canonical sRGB pixels in columns `x0` through `x1 − 1` and rows `y0` through `y1 − 1` of the selected frame, the clamped half-open bounds, with no added context pixels. The pixels MUST come from the same decode transform that produced the evidence. The crop is embedded with `nomic_vision_v1_5_crop_fit_v1`, whose aspect-preserving resize and single declared fill color are recorded with the set.
6. **Row.** The entity's `primary_embedding_ref` points to an `entity_primary_crop` row keyed to the entity ID. The row carries `source_evidence_kind`, `source_evidence_ref`, `source_frame_ref`, `crop_box_px` as the clamped `[x0, y0, x1, y1]`, `sample_time_us`, and `sampling_policy_id`. `sample_time_us` is the frame's requested sampling time under the recorded sampling policy version. It is not presented as a source presentation timestamp. The reference builder records these policies:
   - `visual_entity_window_sampling_v1` for a `spatial_region`: the time is the requested tick of the tracking window's uniform cadence. The tracker's processor record holds what recovers that window (Section 20.6).
   - `ocr_frame_sampling_v1` for a `text_region`: the time is the sample time OCR planned and requested.
   - `face_capture_v1` for a `face_detection`: the time is the detection row's `sample_time_us`, a tick of the tracking window's cadence (Section 13.5.2). The face capture processor record holds what recovers that window.
7. **Coverage.** A retained entity whose evidence cannot yield a crop fails coverage. A package with no retained entity records requires zero entity embeddings.

The area rule favors usable pixel detail and can favor a large occluded box. A different quality policy requires a new policy version with its own evidence contract.

#### 16.2.8 Speaker voice embeddings

Voice sets use modality `voice` and the voice contract (Section 5.10). Voice vectors use the existing embedding block type, one vector per block, and are finite, normalized float32.

**Speaker rows.** Each `speaker_voice` row references the speaker ID as `input_ref`, and the speaker's `embedding_ref` references that same row (Section 11.4). The row interval is the enclosing half-open media-time envelope of the selected samples. Gaps inside the envelope are allowed.

**Selection policy `bounded_final_speaker_pcm_v1`.** The policy selects samples from final package speaker evidence. It is model-independent, so a validator can replay it from packaged records without audio:

1. Evidence is the speaker's final segments after all reconciliation (`evidence_kind: diarization_segments`), the speaker's retained word intervals on its primary analysis stream in microphone mode (`microphone_stream_words`), or observed word spans for a user-declared single speaker (`declared_single_speaker_words`). A synthetic fallback or generated full-duration segment supplies no evidence. Overlap with another speaker on the selected waveform is derived from the interval topology and subtracted.
2. Microsecond bounds become integer half-open sample ranges after the source's media-time origin is applied, with starts rounded up and ends rounded down. Ranges are clamped to the analyzed sample extent, and empty ranges are discarded. Overlapping and adjacent same-speaker ranges are unioned before overlaps are subtracted. Ranges are partitioned on the diarization accepted-window grid of `window_grid_samples` anchored at analysis sample zero, and fragments shorter than `min_span_samples` are dropped. The remaining unique samples are `eligible_sample_count`.
3. Populated windows are ordered by sample start. Within a window, spans are ordered by descending sample count, then ascending start and end. Selection makes repeated passes over the ordered windows. In each pass it takes at most `max_samples_per_window_visit` from the start of that window's highest-ranked remaining span, consuming each sample at most once and keeping any remaining suffix in canonical span order for a later pass. A take shorter than `min_span_samples` is skipped. Selection stops when `max_file_samples` is reached or a pass takes no samples. Selected ranges are sorted in source order before concatenation, and the actual ranges and their total are recorded.
4. If the selected total reaches `min_selected_speech_samples`, the extractor runs once over the concatenated samples, the output is checked for dimension and finiteness, L2-normalized in fixed dimension order, and written through the common embedding writer. Otherwise the speaker is `insufficient_speech`.

Policy version 1 values, in samples at 16 kHz:

| Parameter | Value | Reason |
| --- | --- | --- |
| `min_span_samples` | 1,600 (100 ms) | Keeps the extractor's existing fragment floor. |
| `min_selected_speech_samples` | 1,600 (100 ms) | Matches where the diarization pipeline already computes a voice vector. The pinned extractor returns one identical non-content vector for any input below 1,360 samples (Section 5.10), so this minimum MUST never drop below 1,360. |
| `max_file_samples` | 160,000 (10 s) | The existing inference budget per speaker. |
| `max_samples_per_window_visit` | 80,000 (5 s) | Half the file budget, so a speaker present in two or more accepted windows is never represented by one window alone. This is a structural choice, not a measured one. |
| `window_grid_samples` | 4,800,000 (300 s) | The accepted-window length of the reference diarization pipeline, so the selection windows are the windows diarization accepted. |

The bounds MUST satisfy `min_span_samples ≤ max_samples_per_window_visit ≤ max_file_samples`, `max_samples_per_window_visit ≤ window_grid_samples`, and `min_selected_speech_samples ≤ max_file_samples`. Retuned values, including a changed diarization window length, ship as a new policy version.

**Voice observation records.** `transcript/speaker_voice_observations.jsonl`, defined by `speaker-voice-observation.schema.json`, holds one record per diarization voice observation. Diarization reads the audio in short consecutive pieces, and an observation is one speaker of one piece, whom diarization later joins by voice with the same person's other observations. Its voice is measured only on speech that nobody else in the piece overlaps, so a vector never knowingly mixes two people. The records keep the voices of observations that diarization placed with another speaker.

```json
{
  "id": "voiceobs_w000003_0002",
  "source_unit": "diarization_window_observation",
  "window_index": 3,
  "observation_ordinal": 2,
  "speaker_ids": ["speaker_0001"],
  "status": "embedded",
  "source_audio_ref": "media/audio/analysis_mono_16k.wav",
  "sampled_sample_ranges": [[14423040, 14503040]],
  "sampled_sample_count": 80000,
  "start_us": 901440000,
  "end_us": 906440000,
  "selection_policy_id": "diarization_observation_samples_v1",
  "embedding_ref": "embed_voice_voiceobs_w000003_0002",
  "processor_id": "proc_voice_embedding_0001"
}
```

Rules:

1. The ID is `voiceobs_w<window index>_<observation ordinal>`. The window index is zero-padded to at least six digits, and the observation ordinal to at least four. The ordinal counts the window's observations in source order: by piece, then by when each speaker of the piece talks.
2. `speaker_ids` lists the final speakers the observation resolves to, in ID order. Each MUST exist in `transcript/speakers.jsonl`.
3. `sampled_sample_ranges` are the exact integer half-open sample ranges the extractor was fed, in source order, and only those. `start_us` and `end_us` are their enclosing envelope. A `below_minimum` observation that the extractor was fed no samples for, such as a speaker whom somebody always talks over, has empty `sampled_sample_ranges`, a `sampled_sample_count` of 0, and no `start_us` or `end_us`.
4. `status` is `embedded` or `below_minimum`. An `embedded` record carries `embedding_ref` to a `speaker_voice_observation` row whose `input_ref` is the record ID. A `below_minimum` record carries no `embedding_ref`. Observation vectors use the same set, validity checks, and `min_selected_speech_samples` as speaker rows. An extractor failure on sufficient input is a build failure and never appears as a record status.
5. Records are written in ID order. Observation records exist only for ordinary diarization. In microphone and user-declared single-speaker modes, observation coverage is `not_applicable`, recorded in voice provenance, and the file has zero records.
6. `selection_policy_id` is `diarization_observation_samples_v1`, never `bounded_final_speaker_pcm_v1`. The sampled ranges are the samples the diarization pipeline chose for the observation, not the output of the speaker selection policy. The identifier applies the speaker policy's `min_selected_speech_samples` as its minimum and adds no other bounds.
7. Diarization's choice of samples cannot be replayed without the audio. A validator checks observation records without replay:
   - `sampled_sample_ranges` is canonical: each range has `start < end`, ranges are in ascending start order, and no two ranges overlap or touch.
   - Every range lies inside the analyzed sample extent recorded in voice provenance.
   - `sampled_sample_count` equals the summed range lengths. An `embedded` record has a count of at least `min_selected_speech_samples`, and a `below_minimum` record has a smaller count.
   - `start_us` and `end_us` are the envelope of the ranges converted with the recorded sample rate and media-time origin, or are absent when there are no ranges.
   - The observation counts in voice provenance equal the counts of records by status.

   A failed check is reported as `ERR_SPEAKER_VOICE_EVIDENCE_INVALID`.

**Provenance.** A dedicated voice processor record in `provenance/processors.jsonl` is written whenever voice embedding runs. Voice embedding does not run when it has nothing to run on: a blocked transcript, a package without speakers, or only the fabricated speaker of the diarization fallback. No voice processor record is written then. The record MUST identify the selection policy ID and its effective bounds, including `window_grid_samples`, and selection order, the observation selection identifier when observation records exist, the PCM and timeline mapping (sample rate, analyzed sample extent, and media-time origin per source), the model, bundle, and embedding artifact with both digests, the runtime and execution provider, input and output references, and covered, embedded, insufficient, and below-minimum counts for speaker and observation rows, with observation coverage `not_applicable` where it applies. Each source is listed once and is audio that voice evidence is on (Section 11.4); observation records are always on `media/audio/analysis_mono_16k.wav`. The sample rate and analyzed sample extent of a source equal those of its packaged WAV. The model, bundle, and both digests equal those of the voice embedding set. A validator checks the selection against packaged evidence without running the model, and checks it for every evaluated speaker except `speaker_unknown`, including an `insufficient_speech` row that does not name its source. Independent verification of the waveform or of speaker attribution requires the audio.

**Recorded omission.** When `speaker_voice` is `omitted_by_request`, every speaker carries `voice_embedding.status: omitted_by_request` without a reference, and the package contains no voice set, voice vectors, voice processor record, or voice observation records.

**Diarization fallback.** When `transcript.json` `diarization.status` is `fallback_one_speaker`, the fallback speaker carries `voice_embedding.status: diarization_fallback` without a reference. That status adds no Core-failing finding. `WARN_DIARIZATION_FALLBACK` remains the governing finding.

#### 16.2.9 Legacy packages

Existing RC2 packages are validated as found. A package without `provenance/embedding_coverage.json` has no recorded omission, so every category is expected and each gap fails strict Core validation with `ERR_EMBEDDING_REQUIRED_COVERAGE_MISSING`. A speaker row without `voice_embedding` in such a package is missing voice coverage. A validator recognizes legacy row layouts, such as rows without the Section 5.10 model fields or with historical global ordinals, so metadata differences do not hide missing categories. Validators never write back or synthesize vectors. Obtaining strict coverage requires a rebuild from the source evidence.

## 16A. OCR and visible-text observations

SVP RC2 makes visible text and numbers first-class observations. The package MUST contain `/text/` for any SVP package with video media.

Observed visible text is not a label. The string `SALE $9.99` visible in a frame is an observation. Interpreting the frame as an advertisement is a label or higher-level interpretation.

### 16A.1 Required text files

```text
text/
  text_regions.jsonl
  text_observations.jsonl
  numeric_values.jsonl
  text_absence.json
```

Rules:

1. `/text/text_regions.jsonl` MUST exist. It MAY be empty only when the OCR processor completed and found no text regions.
2. `/text/text_observations.jsonl` MUST exist. It MAY be empty only when there are no recognized text observations.
3. `/text/numeric_values.jsonl` MUST exist. It MAY be empty when no safely parseable numeric values are observed.
4. `/text/text_absence.json` MUST exist and MUST state whether no text was detected, OCR was skipped due to unsupported media, or OCR completed with zero results. For normal video, OCR MUST NOT be skipped by a conforming builder.
5. Every text record MUST map to time and SHOULD reference the most specific applicable target: frame, shot, scene, region, entity, or text region.

### 16A.2 Text region record

A text region is a detected region of the canonical analysis raster that likely contains visible text.

```json
{
  "text_region_id": "text_region_000001",
  "observation_type": "text_detection",
  "start_us": 1200000,
  "end_us": 2400000,
  "frame_start": 36,
  "frame_end": 72,
  "shot_id": "shot_000003",
  "scene_id": "scene_000001",
  "region_id": "region_000912",
  "entity_id": "entity_000044",
  "bbox_norm": [0.4125, 0.2014, 0.6812, 0.2528],
  "bbox_px": [264, 73, 436, 91],
  "orientation_deg": 0.0,
  "text_direction": "ltr",
  "script": "Latn",
  "confidence": 0.944,
  "foreground_color_observation_id": "color_obs_000331",
  "background_color_observation_id": "color_obs_000332",
  "contrast_ratio": 7.4,
  "legibility_score": 0.88,
  "provenance_id": "processor_ocr_detector_0001"
}
```

`bbox_norm` is `[x_min, y_min, x_max, y_max]` in normalized coordinates over the canonical analysis raster. `bbox_px` is the same box in canonical analysis raster pixels.

### 16A.3 Text observation record

A text observation is the recognition result attached to a text region.

```json
{
  "text_observation_id": "text_obs_000001",
  "text_region_id": "text_region_000001",
  "observation_type": "text_recognition",
  "raw_text": "SALE $9.99",
  "normalized_text": "sale 9.99",
  "language": {
    "primary": "en",
    "script": "Latn",
    "mode": "single",
    "confidence": 0.81
  },
  "confidence": 0.902,
  "layout_class": "ui_text",
  "source_frame_ids": ["frame_000036", "frame_000048", "frame_000060"],
  "provenance_id": "processor_ocr_recognizer_0001"
}
```

`raw_text` stores what the recognizer returned. `normalized_text` stores the canonical query string after Unicode normalization, case folding where applicable, whitespace normalization, and removal of purely decorative control characters. Normalization MUST NOT erase the raw observed string.

### 16A.4 Numeric value record

A numeric value record exists only when the builder can safely parse a number from a text observation without inventing semantics.

```json
{
  "numeric_value_id": "numeric_value_000001",
  "text_observation_id": "text_obs_000001",
  "text_region_id": "text_region_000001",
  "raw_text": "$9.99",
  "normalized_text": "9.99",
  "number_kind": "decimal",
  "numeric_value": "9.99",
  "unit": "currency_unknown",
  "confidence": 0.89,
  "parse_rule": "svp-number-parser-v1",
  "provenance_id": "processor_numeric_parser_0001"
}
```

Numeric values are stored as decimal strings, not binary floating-point values. Currency symbols, counters, timestamps, chart labels, and UI values MUST preserve the raw text and MUST NOT be interpreted beyond safe parsing.

### 16A.5 OCR observation type registry

The following observation types are registered in `/spec/ocr-observation-types.json`:

```text
text_detection
text_recognition
number_extraction
layout_analysis
subtitle_caption
ui_text
scene_text_signage
chart_graph_number
timestamp_counter
```

A strict v1.0 package MUST NOT use unregistered OCR observation types in Core records.

### 16A.6 OCR absence

`text_absence.json` records completed OCR state:

```json
{
  "schema_version": "svp-text-absence-v1",
  "ocr_required": true,
  "ocr_completed": true,
  "text_region_count": 0,
  "text_observation_count": 0,
  "numeric_value_count": 0,
  "reason": "no_text_detected",
  "provenance_id": "processor_ocr_detector_0001"
}
```

A package with no visible text is still Core-valid if the required text files exist, the absence record shows successful completion, and the index agrees with the text records.

## 16B. Structured color observations

SVP RC2 makes measurable color distribution a first-class observation layer. Color observations are required for video packages and MUST be stored in `/colors/`.

Color records describe sampled pixel distributions under a registered color space and registered bucket rules. They do not claim real-world material color. They are measurements of encoded pixels after the builder's defined color normalization pipeline.

### 16B.1 Required color files

```text
colors/
  color_observations.jsonl
  color_summary.json
  color_absence.json
```

Rules:

1. `/colors/color_observations.jsonl` MUST exist.
2. `/colors/color_summary.json` MUST exist and MUST summarize counts, bucket registry version, color space, and sampling policies used.
3. `/colors/color_absence.json` MUST exist and MUST state whether color observation processing completed.
4. Color observations MUST be emitted for every scene and every shot.
5. Color observations SHOULD be emitted for frames/keyframes, regions, entities, and text regions when those targets exist.
6. Text-region foreground and background color observations SHOULD be emitted when OCR text regions exist and quality is sufficient.

### 16B.2 Color observation record

```json
{
  "color_observation_id": "color_obs_000001",
  "target_type": "shot",
  "target_id": "shot_000003",
  "start_us": 1200000,
  "end_us": 2400000,
  "frame_ids": ["frame_000036", "frame_000048", "frame_000060"],
  "sampling_basis": "keyframe_full_frame",
  "color_space": "svp_oklch_v1",
  "color_bucket_registry_version": "svp-color-buckets-v1",
  "bucket_coverage": {
    "orange": 0.7000,
    "yellow": 0.0300,
    "black": 0.1200,
    "white": 0.0800,
    "other": 0.0700
  },
  "dominant_bucket": "orange",
  "palette": [
    {"space": "srgb", "hex": "#f47a21", "coverage": 0.41},
    {"space": "srgb", "hex": "#121212", "coverage": 0.10}
  ],
  "coverage_total": 1.0000,
  "quality_score": 0.96,
  "provenance_id": "processor_color_quantizer_0001"
}
```

### 16B.3 Target types

`target_type` MUST be one of:

```text
scene
shot
frame
region
entity
text_region
```

The `target_id` MUST reference a valid record of the declared target type.

### 16B.4 Sampling basis

`sampling_basis` MUST be one of:

```text
full_frame
keyframe_full_frame
mask
region_crop
entity_mask
text_box
text_foreground
text_background
```

The sampling basis determines which pixels contribute to the bucket distribution.

### 16B.5 Color bucket registry

The authoritative color bucket definitions live in `/spec/color-buckets.json`. The package records the registry version used by each observation. A strict v1.0 package MUST NOT use unregistered bucket IDs in Core color observations.

RC2 uses numeric bucket coverage ratios. A query such as `orange > 0.5` means that more than half of sampled pixels fell into the registered orange bucket under the registered color-space and quantization rule.

### 16B.6 Color summary and absence

`color_summary.json` records package-level color processing state:

```json
{
  "schema_version": "svp-color-summary-v1",
  "color_observation_count": 842,
  "color_space": "svp_oklch_v1",
  "color_bucket_registry_version": "svp-color-buckets-v1",
  "percentage_sum_tolerance": 0.001,
  "provenance_id": "processor_color_quantizer_0001"
}
```

`color_absence.json` records whether processing completed. Unlike `text_absence.json`, color observations should normally not be absent for video. If the source video has only black frames, white frames, or uniform cards, color observations are still valid and should report the measured distribution.

## 17. Search index

`index/index.sqlite` is mandatory. It is not a cache.

### 17.1 Required SQLite tables

The reference schema begins:

```sql
PRAGMA user_version = 100;

CREATE TABLE svp_meta (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

CREATE TABLE objects (
  object_id TEXT PRIMARY KEY,
  object_type TEXT NOT NULL,
  start_us INTEGER,
  end_us INTEGER,
  json_path TEXT NOT NULL
);

CREATE TABLE temporal_spans (
  object_id TEXT NOT NULL,
  object_type TEXT NOT NULL,
  start_us INTEGER NOT NULL,
  end_us INTEGER NOT NULL,
  FOREIGN KEY(object_id) REFERENCES objects(object_id)
);

CREATE TABLE relationships (
  relationship_id TEXT PRIMARY KEY,
  relationship_type TEXT NOT NULL,
  source_id TEXT NOT NULL,
  target_id TEXT NOT NULL,
  start_us INTEGER NOT NULL,
  end_us INTEGER NOT NULL,
  confidence REAL NOT NULL
);

CREATE VIRTUAL TABLE text_fts USING fts5(
  object_id UNINDEXED,
  object_type UNINDEXED,
  start_us UNINDEXED,
  end_us UNINDEXED,
  text,
  tokenize = 'unicode61'
);
```

Face entities and tracks (Section 13.5) are ordinary rows of the entity tables. Face appearances, detections, and snapshots get no tables of their own. Readers use the JSONL files.

### 17.2 Required vector table

The reference processor uses sqlite-vec:

```sql
CREATE VIRTUAL TABLE vector_index USING vec0(
  embedding float[768],
  +object_id TEXT,
  +object_type TEXT,
  +embedding_set_id TEXT,
  +start_us INTEGER,
  +end_us INTEGER
);
```

The reference implementation statically links sqlite-vec v0.1.9, pinned through the `cmake/vcpkg-ports/sqlite-vec/` overlay port, and registers the module in code on every connection that creates or reads the index. Loadable extensions stay disabled. A leading `+` declares an auxiliary column. sqlite-vec treats a column declared without it as a filterable metadata column instead, so earlier drafts that wrote `object_id TEXT auxiliary` described a different table.

The `vec0` module stores vectors in internal tables that are excluded from the canonical logical row stream (Section 17.5). The `vector_index` virtual table's own rows, including its `rowid` column, are included. A builder inserts one row per `embeddings/embeddings.index.jsonl` record whose set has the table's declared dimension and assigns each `rowid` explicitly, as Section 17.5 defines.

The declaration sets no `chunk_size`, so the module's default of 1,024 vectors per chunk applies. The module allocates vector storage by whole chunks, so the first vector reserves about 3 MiB (1,024 × 768 × 4 bytes), and a small index file can be much larger than its vectors.

Rows:

1. `object_id` is the row's `input_ref`, `object_type` its `input_kind`, and `embedding_set_id` its set. That triple identifies exactly one embedding record (Section 16.2.2). `start_us` and `end_us` are the record's interval, or its `sample_time_us` for both columns for point kinds.
2. `embedding` holds the record's normalized float32 vector as decoded from its verified block, as a little-endian float32 BLOB.
3. The table holds only vectors of its declared dimension. Embedding sets of another dimension, such as the 512-dimension voice set, MUST NOT be padded or truncated into it, and no second vector table is added. Their records keep their `objects`, `temporal_spans`, and `binary_blocks` rows, and readers resolve their vectors from the block stream through `binary_blocks`.
4. `objects` and `temporal_spans` hold one row per transcript chunk, keyed by chunk ID with `object_type` `transcript_chunk` and `json_path` `transcript/chunks.jsonl`, and one row per embedding record of every category, keyed by embedding record ID with `object_type` `embedding` and `json_path` `embeddings/embeddings.index.jsonl`, so vectors of any dimension can be located. Times follow item 1. Rows for other layers are outside this rule.
5. A failed write of a required vector row is a build failure.

### 17.3 Required binary block lookup table

The SQLite index MUST include a block lookup table so readers can resolve binary payloads without scanning block streams.

```sql
CREATE TABLE binary_blocks (
  block_id TEXT PRIMARY KEY,
  block_type TEXT NOT NULL,
  block_file TEXT NOT NULL,
  block_offset INTEGER NOT NULL,
  block_length INTEGER NOT NULL,
  payload_offset INTEGER NOT NULL,
  uncompressed_size INTEGER NOT NULL,
  compressed_size INTEGER NOT NULL,
  extent_0 INTEGER NOT NULL,
  extent_1 INTEGER NOT NULL,
  extent_2 INTEGER NOT NULL,
  dtype INTEGER NOT NULL,
  start_frame INTEGER,
  frame_count INTEGER,
  start_us INTEGER,
  end_us INTEGER,
  payload_blake3 TEXT NOT NULL,
  header_blake3 TEXT NOT NULL,
  block_blake3 TEXT NOT NULL
);

CREATE INDEX binary_blocks_file_offset
ON binary_blocks(block_file, block_offset);
```

`binary_blocks.block_offset` points to the first byte of an `SVPBlockHeaderV1` header. `binary_blocks.block_length` includes the header and compressed payload.

`payload_offset` is an absolute byte offset in `block_file`, the offset of the first compressed payload byte. For every SVP v1.0 block it equals `block_offset + header_size`, which is `block_offset + 160`. The same definition applies to `payload_offset` in the depth, mask, and embedding index records (Sections 14.3, 14.4, and 16.2.1). A block-relative value such as `160` for a block that does not start at offset 0 is invalid.

`binary_blocks.block_blake3` is the header digest: it equals `header_blake3` of the referenced block, as `block_blake3` does in embedding index rows (Section 16.2.1). `payload_blake3` is the compressed payload digest. The index holds one `binary_blocks` row per embedding block, with `block_type` `embedding`, `block_id` equal to the owning embedding record's ID (each embedding block holds one vector), and locator, extent, dtype, and digest values read from the same verified header and index row. Its `start_us` and `end_us` are the owning record's index times, as in `temporal_spans` and `vector_index` (Section 17.2): the row interval for interval kinds, and `sample_time_us` in both columns for point kinds. They are not copied from the header, which carries `-1` for point kinds and zero-length intervals (Section 16.2.1).

The reference builder also writes one row, with `block_type` `depth` or `mask`, for each distinct block that `spatial/depth.index.jsonl` or `spatial/masks.index.jsonl` references. Several records can share a block, so `block_id` is the smallest referencing record ID in byte order. The locator, extent, dtype, frame range, time, and digest values come from the block's verified header. `start_us` or `end_us` is NULL when the header carries `-1` for it (Section 14.5).

For every block type, `start_frame` and `frame_count` are NULL when the header names no start frame, as embedding blocks do not.

### 17.4 Hybrid query expectation

Readers SHOULD support hybrid retrieval:

```text
FTS5 keyword match
sqlite-vec vector similarity
temporal filters
relationship filters
```

The reference query API exposes this as one operation:

```bash
svp query video.svp \
  "foreground entity visible while Speaker 1 says camera"
```

The query command returns object IDs and time spans, not an edit decision.

### 17.5 SQLite logical reproducibility and source-layer-aware equivalence

`index/index.sqlite` is evaluated for logical reproducibility, not byte-for-byte file reproducibility, during package equivalence comparison.

SQLite database files can differ physically across otherwise equivalent builds because of page allocation, row insertion history, free lists, vacuum state, journal history, and internal storage layout. These details are not SVP package-equivalence facts.

There are two related but distinct checks:

1. **Single-package logical integrity.** A validator checks one package against its own `index/index_manifest.json`. The validator produces the canonical logical row stream from the package's actual `index/index.sqlite` contents and verifies `index_manifest.logical_rows_blake3`.
2. **Cross-package equivalence.** A validator compares two valid packages using source-layer-aware SQLite equivalence. It MUST NOT require exact logical-row hash equality for columns whose source values are governed by the Default Equivalence Profile.

The validator MUST generate the canonical logical row stream for single-package integrity as follows:

1. Open the database in read-only mode with extension loading disabled. A validator that reads a package with a `vec0` table registers the sqlite-vec module statically on that connection before enumeration.
2. Enumerate all user-defined tables and virtual tables in schema-name order.
3. Exclude SQLite internal tables whose names begin with `sqlite_`, except where the SVP schema explicitly requires their logical contents.
4. Exclude virtual-table shadow tables. A shadow table is a table that SQLite reports with type `shadow` in `PRAGMA table_list` while its module is registered. For each `vec0` virtual table `V` with `n` vector columns in its declaration, also exclude exactly the tables named `V_vector_chunks00` through `V_vector_chunksNN`, where `NN` is `n − 1` written as two decimal digits. SQLite cannot report those as shadow tables because their suffix contains an underscore. Every other table is enumerated, including any other table whose name begins with `V_`.
5. Emit each table name.
6. Emit the normalized schema fingerprint for each table.
7. Emit column names in ordinal schema order.
8. Emit rows ordered by declared primary key.
9. If a table has no declared primary key, emit rows ordered by all columns in ordinal schema order using canonical scalar ordering.
10. Serialize values using SVP canonical JSON scalar rules.
11. Hash the resulting UTF-8 logical row stream with BLAKE3.

**`vec0` rows.** A `vec0` virtual table declares no primary key. Its key is `rowid`, and steps 7 through 10 treat `rowid` as the table's first column: it is emitted as the first column name and as the first value of every row, followed by the declared columns in declaration order, and rows are ordered by ascending `rowid`. The `rowid` of a `vector_index` row is the 1-based position of its embedding record among the records of `embeddings/embeddings.index.jsonl` whose set has the table's declared dimension, in that file's canonical record order (Section 16.2.1 item 6). The first such record has `rowid` 1. `rowid` is an exact column.

The raw bytes of `index/index.sqlite` MAY differ across equivalent builds. For single-package integrity, the canonical logical row-stream BLAKE3 MUST match the package's own `index/index_manifest.json` field `logical_rows_blake3`.

For cross-package equivalence, SQLite columns are assigned to one of four equivalence classes: exact values, numerical values, hash columns for tolerance-governed payloads, and derived locators of tolerance-governed embedding blocks.

**Exact SQLite values** MUST match exactly:

```text
table names
schema fingerprints
column names
object IDs
section names
schema versions
processor IDs
model IDs
embedding_set_id values
object_type values
source refs
JSON paths
time ranges
frame ranges
block_file
block_offset, block_length, payload_offset, compressed_size
  (except the derived locators of embedding blocks, below)
uncompressed_size
extent_0, extent_1, extent_2
dtype
relationship rows
FTS text
FTS object mappings
all non-derived integer and string metadata
```

**Numerical SQLite values** MUST use the relevant Default Equivalence Profile rule:

```text
vector_index.embedding
REAL confidence columns generated by floating-point processors
any future core numeric column explicitly declared tolerance-governed by its source layer
```

`vector_index.embedding` values MUST be compared with the same cosine similarity threshold used for embedding payloads in Section 5.16.2. Vector metadata such as `object_id`, `object_type`, `embedding_set_id`, `start_us`, and `end_us` remains exact-match.

**Hash columns for tolerance-governed payloads** are handled by source-layer equivalence, not by hash tolerance:

```text
binary_blocks.payload_blake3
binary_blocks.header_blake3
binary_blocks.block_blake3
```

BLAKE3 hashes themselves are never tolerance-compared. When these columns reference depth, mask, embedding, vector, or other tolerance-governed derived payloads, an exact hash mismatch MUST NOT by itself cause `not_equivalent` if the referenced decoded payloads satisfy the applicable numerical equivalence rule in Section 5.16.2. The validator MUST report this condition as `hash_mismatch_allowed_by_source_layer_equivalence` or an equivalent machine-readable detail.

When these hash columns reference exact-governed bytes, such as original media, lossless audio, canonical JSON, canonical JSONL, schema fingerprints, or non-derived package artifacts, exact hash match remains required.

**Derived locators of tolerance-governed embedding blocks.** For `binary_blocks` rows of embedding blocks, `block_offset`, `block_length`, `payload_offset`, and `compressed_size` are derived from the compressed vectors, like the hash columns above, and are excluded from exact comparison. Those rows pair across packages by the `(input_kind, input_ref, embedding_set_id)` of their owning embedding record, not by `block_id` position or offset, and `vector_index` rows pair by `(object_type, object_id, embedding_set_id)`. The paired decoded vectors then use the Section 5.16.2 cosine rule. Every other column of those rows stays exact, and the locator columns of depth and mask blocks stay exact.

All columns not explicitly assigned to numerical, source-payload-hash, or derived-locator handling are exact-match columns.

### 17.6 Index manifest

`index/index_manifest.json` is a required Core file. It records the logical integrity of `index/index.sqlite` and gives validators enough information to verify the SQLite index without comparing raw SQLite database bytes.

Required example:

```json
{
  "schema_version": "svp-index-manifest-v1",
  "index_schema_version": "svp-index-v1",
  "sqlite_file": "index/index.sqlite",
  "sqlite_file_blake3": "blake3:...",
  "logical_row_stream_version": "svp-logical-row-stream-v1",
  "logical_rows_blake3": "blake3:...",
  "table_count": 12,
  "row_count": 184233,
  "created_from": {
    "manifest_blake3": "blake3:...",
    "binary_blocks_manifest_blake3": "blake3:...",
    "embedding_sets_blake3": "blake3:..."
  }
}
```

Required fields:

```text
schema_version
index_schema_version
sqlite_file
sqlite_file_blake3
logical_row_stream_version
logical_rows_blake3
table_count
row_count
created_from
```

`schema_version` MUST be `svp-index-manifest-v1` for SVP v1.0.

`sqlite_file` MUST be `index/index.sqlite`.

`sqlite_file_blake3` is the exact BLAKE3 of the physical SQLite database file. It is an integrity fact for the package as built. It is not used for cross-package equivalence because physical SQLite bytes are not required to be reproducible.

`logical_row_stream_version` MUST identify the canonical logical row-stream procedure. For SVP v1.0 it MUST be `svp-logical-row-stream-v1`.

`logical_rows_blake3` MUST be the BLAKE3 of the canonical logical row stream generated by Section 17.5 steps 1 through 11 from the package's actual `index/index.sqlite` contents. This value is used for single-package logical integrity.

`table_count` and `row_count` record the number of user-defined logical tables and rows included in the canonical logical row stream. They are validator sanity checks and MUST match the stream used to compute `logical_rows_blake3`.

`created_from` MUST include BLAKE3 references to the package records that materially define the index. At minimum it MUST include `manifest_blake3`, `binary_blocks_manifest_blake3`, and `embedding_sets_blake3`. Builders MAY include additional exact BLAKE3 references when the schema defines them.

**Block manifest commitment.** `binary_blocks_manifest_blake3` is the BLAKE3 of the canonical block manifest bytes, recorded in the same `blake3:` form as the other `created_from` references. A builder computes those bytes in memory from the committed block records once every block stream is final. No `binary_blocks_manifest.json` file is written, either in the package or in the staging root. The canonical block manifest is defined as follows:

1. It has one entry per distinct block referenced by the committed block index records in `spatial/depth.index.jsonl`, `spatial/masks.index.jsonl`, and `embeddings/embeddings.index.jsonl`. This is the same block set as the `binary_blocks` table (Section 17.3). Records that reference the same `(block_file, block_offset)` contribute one entry.
2. Each entry is one JSON object with exactly the keys `block_file`, `block_offset`, `block_length`, `payload_offset`, `uncompressed_size`, `compressed_size`, `payload_blake3`, and `block_blake3`, taken from the record and equal to the verified block header. Digests are written as 64 lowercase hexadecimal characters without a prefix.
3. Each object is serialized as canonical JSON: keys in ascending byte order, integers in decimal without leading zeros, strings as UTF-8, and no insignificant whitespace. Each object is followed by one U+000A line feed.
4. Entries are ordered by `block_file` in ascending byte order, then by ascending `block_offset`.
5. A package with no blocks has empty manifest bytes, and the digest is the BLAKE3 of zero bytes.

A validator recomputes the digest from the package's block index records and the block headers, independently of `index/index.sqlite`, and reports a mismatch as `ERR_CORE_INDEX_MANIFEST_INVALID`. It reports a depth or mask index record that differs from the verified header of the block it references the same way, at the record, because the manifest takes its entries from the records. Across packages, the digest covers the derived locators and digests of embedding blocks, so it is compared under the Section 17.5 rule for hash columns of tolerance-governed payloads, not exactly.

The required schema file is:

```text
/schemas/index-manifest.schema.json
```

A strict validator MUST fail the package if `index/index_manifest.json` is absent, malformed, missing a required field, or if the generated Section 17.5 logical row stream does not match `logical_rows_blake3`.

### 17.7 Required OCR and visible-text index tables

The SQLite index MUST include tables that support visible text, normalized visible text, numeric values, and time/shot/scene lookups.

Required logical tables:

```text
text_regions
text_observations
numeric_values
text_fts
```

Minimum query support:

```text
visible text by raw_text
visible text by normalized_text
numeric values by exact decimal string
text by time range
text by scene_id
text by shot_id
text by region_id
text by entity_id
text by layout_class
```

Example query targets:

```text
all scenes containing visible text "SALE"
all shots with numeric value "99"
all UI text regions containing green foreground text
all chart/graph numbers during a selected scene
```

### 17.8 Required color index tables

The SQLite index MUST include tables that support color bucket coverage queries by scene, shot, frame, region, entity, and text region.

Required logical tables:

```text
color_observations
color_bucket_coverage
color_targets
```

Minimum query support:

```text
color bucket percentage by scene
color bucket percentage by shot
color bucket percentage by frame or keyframe
color bucket percentage by region
color bucket percentage by entity
color bucket percentage by text_region
foreground/background color lookup for text regions
```

Example query targets:

```text
all scenes where orange coverage > 0.5
all shots where yellow coverage >= 0.03
all frames with red warning text
all text regions with red foreground and high contrast
all UI regions with green numbers
```

### 17.9 OCR/color index consistency

Records in `/text/` and `/colors/` MUST be reflected in `index/index.sqlite`. A validator MUST compare package records against the corresponding SQLite logical rows. A mismatch is a Core validation failure.

## 18. Provenance

### 18.0 OCR and color provenance requirements

OCR provenance MUST record processor ID, processor version, model ID when model-backed, model bundle ID, bundle BLAKE3, runtime, execution provider, detection thresholds, recognition thresholds, language/script assumptions, source frame references, and text postprocessing rules.

Color provenance MUST record processor ID, processor version, color space, color bucket registry version, quantization method, sampling basis, canonical raster basis, rounding and precision rules, target type, and quality metrics. Color processing may be deterministic classical processing and need not reference a model ID.

### 18.1 Processor and model provenance

Every processor writes a record to `provenance/processors.jsonl`.

```json
{
  "id": "proc_whispercpp_0001",
  "name": "whisper.cpp",
  "version": "1.8.6",
  "command": "whisper-cli -m model.bin -f analysis.wav -ml 1",
  "input_refs": ["media/audio/analysis_mono_16k.wav"],
  "output_refs": ["transcript/words.jsonl"],
  "model_refs": ["model_whisper_large_v3_turbo_q5_0"],
  "task_ids": ["task.transcript.audio_chunk_000014"],
  "cache_keys": ["b3:..."],
  "started_utc": "2026-06-18T00:00:00Z",
  "completed_utc": "2026-06-18T00:00:00Z"
}
```

Model hash records:

```json
{
  "id": "model_depth_anything_v2_small",
  "model_bundle_id": "model_depth_anything_v2_small@2024-06-13+blake3_8f4c21aa93d0",
  "name": "Depth Anything V2 Small",
  "source_registry": "github",
  "source_slug": "DepthAnything/Depth-Anything-V2",
  "source_revision": "2024-06-13-pinned",
  "license": "Apache-2.0",
  "blake3": "...",
  "bundle_blake3": "...",
  "alternate_hashes": {
    "sha256": "..."
  }
}
```

Processor records MUST identify the exact input references, output references, processor version, canonical model references, model bundle IDs, parameter set, runtime, execution provider, and task IDs used to generate each artifact.

### 18.2 Validation report

`provenance/validation.json` is the machine-readable validation report emitted by the reference builder after final package validation. It is also the required report schema for `svp validate --strict --report` and `svp validate --equivalent --report`.

A completed reference-builder package MUST include `provenance/validation.json`. The validation report is provenance about conformance; it is not an observation layer and it MUST NOT be used to override core records.

RC1 requires `/spec/validation-codes.json` as a normative machine-readable registry published alongside the JSON schemas. Validators MUST use registered standard codes for standard conditions. Implementation-specific codes MAY exist only under an implementation namespace beginning with `X_`, and MUST NOT redefine the meaning of standard `ERR_`, `WARN_`, or `INFO_` codes.

#### 18.2.1 Core status and authenticity status

Validation reports have separate Core and authenticity result channels.

`status` and validator default exit code are computed only from Core validation findings. A Core-valid package remains Core-valid even when a provided detached signature is missing, unreadable, untrusted, or mismatched.

`authenticity_status` is computed only from detached-signature verification when authenticity verification is requested. Authenticity findings MUST be placed in the `authenticity` array. They MAY have severity `error`, but they are excluded from Core `status` computation and the default validator exit code.

A validator MAY provide an explicit signature-enforcement mode, such as `svp validate --require-valid-signature`. In that mode, signature mismatch MAY produce a non-zero process exit for the command. This is an invocation policy and MUST NOT redefine SVP Core validity.

Example strict-validation report with separate authenticity findings:

```json
{
  "schema_version": "1.0-rc.1",
  "validator": {
    "name": "svp-validator",
    "version": "1.0.0-rc.1"
  },
  "status": "valid_with_warnings",
  "core_status": "valid_with_warnings",
  "authenticity_status": "signature_mismatch",
  "checked_utc": "2026-06-19T00:00:00Z",
  "package_hash": "blake3:...",
  "errors": [],
  "warnings": [
    {
      "code": "WARN_UNSUPPORTED_LABEL_SCHEMA",
      "severity": "warning",
      "path": "/labels/labels.jsonl",
      "message": "Labels schema version is newer than this validator supports. Core validation is unaffected."
    }
  ],
  "infos": [
    {
      "code": "INFO_DEGENERATE_VISUAL_SOURCE",
      "severity": "info",
      "path": "/entities/entity_tracks.jsonl",
      "message": "No persistent visual entity tracks were observed. Required visual sections are present and valid."
    }
  ],
  "authenticity": [
    {
      "code": "ERR_SIGNATURE_MISMATCH",
      "severity": "error",
      "path": "video.svpsig",
      "message": "Detached signature did not verify against the exact finalized .svp package bytes. Core validation is unaffected."
    }
  ]
}
```

Example equivalence-validation metrics block:

```json
{
  "schema_version": "1.0-rc.1",
  "validator": {
    "name": "svp-validator",
    "version": "1.0.0-rc.1"
  },
  "status": "numerically_equivalent",
  "checked_utc": "2026-06-19T00:00:00Z",
  "packages": [
    {
      "path": "cpu-build.svp",
      "package_hash": "blake3:..."
    },
    {
      "path": "coreml-build.svp",
      "package_hash": "blake3:..."
    }
  ],
  "metrics": {
    "depth": {
      "status": "passed_within_tolerance",
      "rmse": 0.0021,
      "threshold_rmse": 0.005,
      "max_absolute_error": 0.0094
    },
    "embeddings": {
      "status": "passed_within_tolerance",
      "minimum_cosine_similarity": 0.99921,
      "threshold": 0.999
    },
    "masks": {
      "status": "byte_identical"
    },
    "index_sqlite": {
      "status": "numerically_equivalent",
      "hash_columns_deferred_to_payload_equivalence": 142,
      "vector_rows_compared": 3184
    }
  },
  "errors": [],
  "warnings": [],
  "infos": [
    {
      "code": "INFO_SQLITE_HASH_MISMATCH_ALLOWED_BY_SOURCE_LAYER_EQUIVALENCE",
      "severity": "info",
      "path": "/index/index.sqlite",
      "message": "SQLite hash columns differed exactly, but referenced payloads passed source-layer numerical equivalence."
    }
  ],
  "authenticity": []
}
```

Allowed strict-validation `status` values:

```text
valid
valid_with_warnings
invalid
unreadable
```

Allowed equivalence-validation `status` values:

```text
byte_identical
structurally_equivalent
numerically_equivalent
not_equivalent
unreadable
```

Allowed `authenticity_status` values:

```text
not_checked
signature_missing
signature_verified
signature_mismatch
signature_untrusted
signature_unreadable
```

Allowed `severity` values:

```text
info
warning
error
fatal
```

Allowed report buckets:

```text
errors        Core validation failures and fatal Core unreadability findings
warnings      Core warnings that do not invalidate the package
infos         Informational Core or equivalence findings
authenticity  Detached-signature findings excluded from Core status computation
```

When `svp validate --equivalent` is run, the report MUST include a `metrics` object. If the result is `numerically_equivalent`, the metrics object MUST identify every tolerance-governed layer that differed, the metric used, the measured value, the threshold, and whether the layer passed or failed. A top-level `numerically_equivalent` result without per-layer metrics is not a conforming RC1 equivalence report.

RC1 defines this initial validation code registry. The authoritative machine-readable version MUST be published at `/spec/validation-codes.json`:

- `ERR_CORE_MISSING_MANIFEST` (`fatal`): `manifest.json` is absent or unreadable.
- `ERR_CORE_MISSING_SECTION` (`fatal`): a required core section is absent.
- `ERR_CORE_UNKNOWN_ROOT_SECTION` (`error`): a root-level section other than the allowed core sections or `/labels` exists.
- `ERR_CORE_MISSING_TRANSCRIPT` (`error`): transcript files are missing or invalid.
- `ERR_CORE_WORD_MISSING_SPEAKER` (`error`): a word record lacks exactly one primary `speaker_id` when `word_count` is nonzero.
- `ERR_CORE_TIMESTAMP_NONCANONICAL` (`error`): a stored timestamp does not match exact-rational round-half-to-even derivation.
- `ERR_CORE_RASTER_EXTENT_MISMATCH` (`error`): mask or depth extents do not match the package canonical analysis raster.
- `ERR_CORE_MISSING_DEPTH` (`error`): required depth index or block stream is missing.
- `ERR_CORE_MISSING_MASKS` (`error`): required mask index or block stream is missing.
- `ERR_CORE_INVALID_BLOCK_HEADER` (`error`): an SVP binary block header is malformed or unsupported.
- `ERR_CORE_INVALID_BLOCK_HASH` (`error`): a block payload, header, or block hash does not verify.
- `ERR_CORE_FORBIDDEN_BLOCK_TYPE` (`error`): a reserved, experimental, sentinel, or unknown block type appears in a strict v1.0 package.
- `ERR_CORE_INDEX_SCHEMA_INVALID` (`error`): `index/index.sqlite` does not contain the required schema.
- `ERR_CORE_INDEX_MANIFEST_INVALID` (`error`): `index/index_manifest.json` is missing, malformed, or fails schema validation, its block manifest digest does not match, or a depth or mask index record differs from the header of the block it references (Section 17.6).
- `ERR_CORE_INDEX_LOGICAL_MISMATCH` (`error`): SQLite single-package logical integrity failed, or exact-governed SQLite values failed during equivalence validation.
- `ERR_CORE_HASH_MISMATCH` (`error`): a required BLAKE3 digest does not match.
- `ERR_CORE_PATH_TRAVERSAL` (`fatal`): a ZIP entry path escapes the package root or is not normalized.
- `ERR_SIGNATURE_MISMATCH` (`error`, authenticity bucket): a provided `.svpsig` sidecar does not verify against the finalized `.svp` bytes.
- `ERR_SIGNATURE_UNREADABLE` (`error`, authenticity bucket): a provided `.svpsig` sidecar cannot be parsed or uses an unsupported required field.
- `WARN_UNSUPPORTED_LABEL_SCHEMA` (`warning`): `/labels` contains a future schema version the reader or validator does not support.
- `WARN_CACHE_DISABLED` (`warning`): the builder could not use the global cache and fell back to direct compute.
- `WARN_JOURNAL_RETAINED_DIAGNOSTIC` (`warning`): the journal was retained because the user explicitly requested diagnostic retention.
- `WARN_SIGNATURE_UNTRUSTED` (`warning`, authenticity bucket): a signature cryptographically verifies but the validator cannot establish trust in the provided key chain.
- `WARN_SIGNATURE_NOT_PROVIDED` (`warning`, authenticity bucket): no `.svpsig` was provided when authenticity verification was requested.
- `INFO_DEGENERATE_VISUAL_SOURCE` (`info`): empty entity tracks or near-uniform depth are valid for a documented degenerate visual source.
- `INFO_SQLITE_HASH_MISMATCH_ALLOWED_BY_SOURCE_LAYER_EQUIVALENCE` (`info`): a SQLite BLAKE3 hash column differed during equivalence comparison, but the referenced tolerance-governed payload passed its source-layer numerical equivalence rule.
- `INFO_SIGNATURE_VERIFIED` (`info`, authenticity bucket): a provided `.svpsig` verified against the exact finalized `.svp` byte stream.

Signature-related findings affect `authenticity_status`. They MUST NOT by themselves change a structurally valid SVP Core package from `valid` to `invalid`. A signed invalid package remains invalid, and an unsigned valid package remains valid.

### 18.3 Capture metadata

`provenance/capture.json` records what the camera recorded about the shot in the source file's own metadata: the camera and its serial number, the lens, when recording started, the start timecode, and where the camera was. It is optional. A builder writes it when the source carries any of these, and omits it when the source carries none.

Every value is copied from the source's metadata as written, never inferred or estimated. Values are normalized only in form:

- `recorded` is ISO 8601 with the camera's UTC offset when the source states one, otherwise UTC (`Z`). A timestamp without an offset is not recorded, since its zone would be a guess.
- `location` is in WGS-84 decimal degrees, north and east positive. A location the source states in another datum, or with a void GPS fix, is not recorded.
- `start_timecode` is the timecode of the first frame as the source states it.
- When more than one of the source's metadata states a value, the camera's own record of the shot (Sony NonRealTimeMeta or QuickTime metadata keys) is used; the others only fill what it doesn't state.
- `sources` names, in order of first use, which metadata the kept values came from: `quicktime_metadata` (QuickTime metadata keys), `sony_nonrealtime_meta` (Sony NonRealTimeMeta XML in an ISO BMFF `meta` box), `mxf_identification` (MXF identification set), and `container_tags` (container creation time, timecode, and MP4 location).

```json
{
  "schema_version": "svp-capture-v1",
  "camera": {"make": "Sony", "model": "ILME-FX3", "serial_number": "1234567"},
  "lens": {"model": "FE 24mm F1.4 GM"},
  "recorded": "2026-01-02T09:30:00-08:00",
  "start_timecode": "01:00:00:00",
  "location": {"latitude": 48.8584, "longitude": 2.2945, "fix": "3d",
               "fixed_utc": "2026-01-02T17:29:58Z"},
  "sources": ["sony_nonrealtime_meta", "container_tags"]
}
```

Capture metadata is provenance about the source, not an observation layer: it MUST NOT be used to override Core records. When a build reads a resized or transcoded copy of the source, capture metadata is read from the source as given, because a re-encoded container may not keep every camera tag. Per-frame camera metadata tracks (lens, exposure, and orientation over time) are not part of `capture.json` in RC2.

`location` identifies where the camera was and is personal data when it locates a person, and `camera.serial_number` identifies the camera body. Both are recorded as the source states them; publishing a package publishes them.

### 18.4 Face capture record

`provenance/face_capture.json` states whether face capture ran. It is defined by `face-capture.schema.json`. A builder that implements Section 13.5 writes it in every package.

```json
{
  "schema_version": "svp-face-capture-1",
  "state": "completed",
  "policy_id": "face_capture_v1",
  "processor_id": "proc_face_capture_0001",
  "sample_interval_us": 666666,
  "samples_planned": 1530,
  "samples_examined": 1530,
  "shots_without_sample": 2,
  "uncovered_spans": [],
  "detections_over_cap": 0,
  "detection_count": 2911,
  "appearance_count": 214,
  "snapshot_count": 561
}
```

| State | Meaning |
| --- | --- |
| `disabled` | Face capture was off. The record holds only `schema_version` and `state`, and the package has no face files, face entities, or face capture processor record. |
| `completed` | Every planned sample was examined. Zero faces is a valid result. |
| `partial` | Some planned samples could not be decoded. `uncovered_spans` lists each stretch of video without them as `start_us`, `end_us`, and `reason: frame_decode`, in time order without overlap. |

Rules:

1. `samples_examined` is smaller than `samples_planned`, and `uncovered_spans` is not empty, exactly when the state is `partial`.
2. The counts equal the records in the package. `shots_without_sample` counts the shots whose interval contains no examined sample.
3. A missing model, a failed inference, or a failed write fails the build. It is never recorded as `disabled` or `partial`.
4. The `proc_face_capture_0001` processor record MUST identify the policy and its effective values, the tracker sampling the stride was taken from, the face frame and source display sizes, the detector and matcher models with their bundles and digests, the runtime and execution provider, the decoder and picture encoder, and the input and output references.

## 19. Labels

Labels are the only non-core SVP v1.0 section. The other optional part of v1.0, the face appearance layer (Section 13.5), holds observations, not labels.

`labels/labels.jsonl` MAY exist. If it exists, it maps IDs to interpretations.

```json
{
  "id": "label_000001",
  "schema_version": "1.0-rc.1",
  "target_id": "entity_000084",
  "label_type": "object_name",
  "value": "iPhone",
  "confidence": 0.91,
  "source": {
    "kind": "local_classifier",
    "processor_id": "proc_labeler_0001"
  }
}
```

Rules:

1. Labels MUST NOT be required for package validity.
2. Labels MUST NOT overwrite core entity records.
3. Labels MUST include provenance.
4. Human identity labels MUST NOT be written without explicit user action or an import source that records provenance.
5. `schema_version` is optional in RC1 label records. If absent, a reader MUST treat the label record as using the package `svp_version` label schema. If present and newer than the reader supports, Section 19.1 applies.

### 19.1 Forward compatibility for future label schemas

Because labels are non-core, unsupported future label schemas MUST NOT invalidate otherwise conforming SVP Core packages.

A reader that encounters `/labels` records with a `schema_version` newer than it supports MUST follow these rules:

1. It MUST NOT reject the package solely because `/labels` uses a newer schema version.
2. It MUST ignore unsupported label records or expose them as opaque non-core metadata.
3. It MUST NOT reinterpret unsupported label fields as core observations.
4. It MUST NOT allow unsupported labels to affect core package validation.
5. It SHOULD emit `WARN_UNSUPPORTED_LABEL_SCHEMA` indicating that labels were present but not fully interpreted.

A strict validator MUST report unsupported future labels as `WARN_UNSUPPORTED_LABEL_SCHEMA`. It MUST NOT report the package as core-invalid for that reason.

## 20. Reference processing pipeline

The reference CLI command is:

```bash
svp build input.mov --out input.svp
```

No network access is required. The reference builder MUST fail if it cannot produce every required core section.

### 20.1 Execution model

The reference builder is a deterministic asynchronous DAG compiler. It MUST NOT be implemented as one mandatory linear script.

The required build graph has these top-level lanes:

```text
Input media fingerprint
  -> media inventory and package source preservation

Audio lane, CPU:
  -> extract original audio streams
  -> create analysis_mono_16k.wav
  -> generate waveform envelope
  -> run VAD
  -> run transcription with word timestamps
  -> run speaker diarization
  -> assign speaker IDs to words

Vision lane, decoder plus CPU plus accelerator:
  -> decode frame inventory with PTS
  -> detect shots
  -> estimate camera motion
  -> compute optical flow
  -> compute depth maps
  -> generate visual entity tracks
  -> generate masks
  -> generate spatial regions

Embedding lane:
  -> compute text embeddings after transcript chunks exist
  -> compute visual embeddings after shot keyframes and region crops exist
  -> compute speaker embeddings after diarization exists

Synchronization point:
  -> compute relationships after transcript timings, speaker segments,
     frames, shots, scenes, regions, masks, and depth exist

Package lane:
  -> build SQLite FTS and vector index
  -> write provenance
  -> validate package
  -> atomically write final .svp
```

The relationship graph is the main synchronization point. It requires both language timing and spatial observation data. Everything before that point SHOULD run concurrently when dependencies allow.

### 20.2 Deterministic task model

Each DAG node is a task. Each task MUST have a stable deterministic ID.

Examples:

```text
task.inventory.source_000
task.audio.extract.astream_000
task.vad.audio_chunk_000014
task.transcript.audio_chunk_000014
task.diarization.audio_chunk_000014
task.frames.vstream_000.range_00120480_00121920
task.shots.vstream_000.pass_0001
task.depth.shot_000421.frames_00120480_00121920
task.mask.shot_000421.track_candidate_000092
task.embedding.scene_text_000044
task.relationships.scene_000044
```

A task record contains:

```json
{
  "task_id": "task.depth.shot_000421.frames_00120480_00121920",
  "task_type": "depth",
  "depends_on": ["task.frames.vstream_000.range_00120480_00121920"],
  "processor_id": "proc_depth_0001",
  "model_refs": ["model_depth_anything_v2_small"],
  "input_refs": ["frame_00120480", "frame_00121920"],
  "output_refs": ["depth_00120480", "depth_00121920"],
  "cache_key": "b3:...",
  "parameters_blake3": "..."
}
```

Schedulers MAY choose any concurrency strategy, but output order is normative. JSONL records MUST be emitted in canonical order by section-specific sort keys, not by task completion order. Numeric floating-point outputs are compared under the Default Equivalence Profile defined in Section 5.16; cache reuse still requires exact BLAKE3 matches.

### 20.3 Content-addressable memoization

The reference builder MUST support a global content-addressable cache. Cache artifacts are not part of SVP conformance. They are an implementation requirement for the official reference builder.

Default cache roots:

```text
Windows: %LOCALAPPDATA%\SVP\Cache\v1
macOS:   ~/Library/Caches/org.svp/cache/v1
Linux:   ${XDG_CACHE_HOME}/svp/v1, or ~/.cache/svp/v1 when XDG_CACHE_HOME is unset
```

`SVP_CACHE_DIR` MAY override the root for development, CI, and render-farm operation.

A visual cache key MUST include at least the canonical SVP `model_id`, `model_bundle_id`, and `bundle_blake3`, not a registry slug or provider-specific name:

```text
BLAKE3(
  "svp-cache-key-v1",
  svp_core_schema_version,
  processor_id,
  processor_version,
  model_id,
  model_bundle_id,
  bundle_blake3,
  model_blake3,
  model_runtime,
  execution_provider,
  normalized_input_format,
  time_range,
  frame_indices,
  decoded_pixel_blake3,
  processor_parameters_blake3
)
```

An audio cache key MUST include at least the canonical SVP `model_id`, `model_bundle_id`, and `bundle_blake3`, not a registry slug or provider-specific name:

```text
BLAKE3(
  "svp-cache-key-v1",
  svp_core_schema_version,
  processor_id,
  processor_version,
  model_id,
  model_bundle_id,
  bundle_blake3,
  model_blake3,
  model_runtime,
  execution_provider,
  sample_rate,
  channel_layout,
  sample_format,
  audio_chunk_blake3,
  processor_parameters_blake3
)
```

A cache hit is valid only when:

1. The cache key matches.
2. The cached artifact BLAKE3 matches the artifact manifest.
3. The processor provenance matches the active processor contract.
4. The cached artifact validates against the active schema.

Cache hits MUST be recorded in the recovery journal and final provenance.

### 20.4 Recovery journal

A build that demands exhaustive analysis must survive interruption. The reference builder MUST create a recovery journal next to the requested output path.

For an output path `video.svp`, the journal path is:

```text
video.svp-journal/
  build.sqlite
  journal_manifest.json
  blobs/
    pending/
    completed/
  locks/
    build.lock
```

The journal MUST be transactional. The reference implementation uses SQLite WAL mode for `build.sqlite` while the build is active.

Minimum required journal tables:

```sql
CREATE TABLE build_session (
  id TEXT PRIMARY KEY,
  started_utc TEXT NOT NULL,
  svp_version TEXT NOT NULL,
  builder_version TEXT NOT NULL,
  status TEXT NOT NULL
);

CREATE TABLE source_fingerprint (
  source_id TEXT PRIMARY KEY,
  path TEXT NOT NULL,
  size_bytes INTEGER NOT NULL,
  mtime_ns INTEGER,
  blake3 TEXT NOT NULL
);

CREATE TABLE task (
  task_id TEXT PRIMARY KEY,
  task_type TEXT NOT NULL,
  status TEXT NOT NULL,
  cache_key TEXT,
  started_utc TEXT,
  completed_utc TEXT,
  output_blake3 TEXT
);

CREATE TABLE task_dependency (
  task_id TEXT NOT NULL,
  depends_on_task_id TEXT NOT NULL,
  PRIMARY KEY (task_id, depends_on_task_id)
);

CREATE TABLE artifact (
  artifact_id TEXT PRIMARY KEY,
  task_id TEXT NOT NULL,
  relative_path TEXT NOT NULL,
  blake3 TEXT NOT NULL,
  byte_length INTEGER NOT NULL
);

CREATE TABLE artifact_provenance (
  artifact_id TEXT PRIMARY KEY,
  processor_id TEXT NOT NULL,
  parameters_blake3 TEXT NOT NULL,
  model_refs_json TEXT NOT NULL
);

CREATE TABLE cache_hit (
  task_id TEXT PRIMARY KEY,
  cache_key TEXT NOT NULL,
  artifact_id TEXT NOT NULL,
  verified INTEGER NOT NULL
);

CREATE TABLE failure (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  task_id TEXT,
  occurred_utc TEXT NOT NULL,
  reason TEXT NOT NULL
);
```

`svp build --resume` MUST read the journal, verify the source fingerprint, verify completed artifact hashes, reconstruct the DAG state, and continue from the last valid incomplete task. It MUST NOT blindly skip frames.

Completed task outputs MUST be written to a pending path, fsynced where supported, verified by BLAKE3, and then atomically moved into `blobs/completed/`.

### 20.5 Storage lifecycle

The reference builder MUST manage temporary and reusable storage so strict processing does not silently consume unbounded disk space.

#### 20.5.1 Journal cleanup

After successful atomic package finalization and successful strict validation, the reference builder MUST delete the corresponding `.svp-journal` directory by default.

For an output path `video.svp`, `video.svp-journal/` MUST NOT remain after a successful default build. Retaining the journal after success without an explicit diagnostic request is a reference-builder conformance failure.

A user or CI system MAY request diagnostic journal retention. When diagnostic retention is requested:

1. The builder MAY keep the journal after success.
2. The validation report MUST include `WARN_JOURNAL_RETAINED_DIAGNOSTIC`.
3. The final `.svp` package MUST NOT contain the journal directory or any journal state.

#### 20.5.2 Cache eviction

The reference builder MUST provide a global content-addressable cache with Least Recently Used eviction enabled by default.

Default cache policy:

```text
maximum_size: 50 GiB
eviction: LRU
cache_key_hash: BLAKE3
artifact_hash: BLAKE3
```

If the cache exceeds the configured limit, the builder MUST automatically prune least-recently-used artifacts until the cache is under the limit. Eviction MUST respect active build locks and MUST NOT remove artifacts referenced by a live `.svp-journal`.

Cache read, write, permission, quota, corruption, or eviction failures MUST NOT fail the build. The builder MUST fall back to direct compute, continue package generation, and emit `WARN_CACHE_DISABLED` or a more specific non-fatal warning in the validation report and build logs.

Cache artifacts are not SVP package contents. A valid `.svp` MUST NOT depend on the continued existence of the global cache.

### 20.6 Visual entity tracker details

The v1 tracker is deterministic and label-free.

Steps:

1. Decode frames in presentation order.
2. For each shot, select a first keyframe and every Nth frame based on motion change.
3. Detect Shi-Tomasi corners and additional edge points.
4. Track points using pyramidal Lucas-Kanade optical flow.
5. Compute dense Farneback optical flow between adjacent frames.
6. Estimate global camera motion with RANSAC homography from stable background features.
7. Subtract global motion to get residual motion.
8. Cluster residual motion vectors into candidate moving regions.
9. Split or merge candidates using color histograms, depth discontinuities, and texture similarity.
10. Create candidate boxes and masks.
11. Propagate masks through frames using optical flow.
12. Smooth tracks using Kalman filtering.
13. Reacquire lost tracks using appearance histograms and predicted motion.
14. Write entity, track, region, mask, and relationship records.

The output is a visual observation graph, not a set of named objects.

**Window ownership.** The reference builder tracks in overlapping sampling windows and assembles the windows that tracked successfully, in window order. A window emits only the regions sampled after the end of the previously assembled window, and the first assembled window emits all of its regions, so each sampled time belongs to at most one window. The tracker's processor record holds what identifies that window:

- `parameters.visual_entity_sampling` records the sampling options, including `sample_interval_us`, `window_duration_us`, and `window_overlap_us`.
- `parameters.window_ownership` records `duration_us`, the media duration the windows were planned over, and `succeeded_window_indices`, the zero-based indices of the assembled windows in ascending order.

Together they rebuild the window plan and recover the window, and the position within it, that emitted any region. The entity primary crop of a `spatial_region` (Section 16.2.7) decodes that window again to obtain its pixels. When no window was assembled, `succeeded_window_indices` is empty and no sampling options are recorded.

### 20.7 Scene grouping

Scenes are grouped from shots using:

```text
Temporal adjacency
Visual embedding similarity
Transcript embedding similarity
Audio continuity
Shot boundary strength
Speaker continuity
```

No LLM summarization is required.

### 20.8 Relationship computation

Relationships are produced by deterministic rules:

```text
appears_in_shot: entity region overlaps shot interval
appears_in_scene: entity region overlaps scene interval
overlaps: mask IoU exceeds threshold
near: centroid distance below threshold
contains: one mask mostly contains another
occludes: masks overlap and source median inverse depth is greater
enters_frame: first visible region appears after absence
exits_frame: last visible region disappears before shot end
visible_during_speech: entity visible during speaker segment
moves_with: entities have correlated motion vectors
```

All thresholds are written to provenance.

### 20.9 OCR and visible-text processing

The reference builder MUST implement OCR as a distinct pipeline branch and MUST NOT hide OCR inside unrelated embedding, tracking, or label stages.

Required processor boundaries:

```text
ocr_text_detection
ocr_text_recognition
ocr_layout_classification
ocr_numeric_extraction
ocr_text_region_color_sampling
ocr_index_integration
```

The OCR branch consumes frames, shots, scenes, regions, and entities as available. It emits text regions, text observations, numeric values, foreground/background color references when available, provenance, and index rows.

The builder MUST distinguish text detection, text recognition, number extraction, layout analysis, subtitles/captions, UI text, scene text/signage, chart/graph numbers, and timestamps/counters.

### 20.10 Structured color processing

The reference builder MUST implement color observations as a deterministic branch.

Required processor boundaries:

```text
color_space_normalization
color_bucket_quantization
shot_color_summary
scene_color_summary
frame_color_summary
region_color_summary
entity_color_summary
text_region_foreground_background_color
color_index_integration
```

Color processing SHOULD run as soon as canonical raster frames, shot boundaries, scene boundaries, regions, entities, and text regions become available. Full-frame shot and scene summaries can run before OCR. Text-region foreground/background color extraction runs after OCR text regions exist.

## 21. Command-line surface

The first public artifact is a CLI. The CLI is the reference compiler, validator, inspector, query tool, and exporter.

Required commands:

```bash
svp build <input-media> --out <output.svp>
svp build <input-media> --out <output.svp> --resume
svp build <input-media> --out <output.svp> --fresh
svp validate <file.svp> --strict
svp validate <file.svp> --strict --report <report.json>
svp validate --equivalent <a.svp> <b.svp>
svp inspect <file.svp>
svp query <file.svp> <query-text>
svp export <file.svp> --format otio --out <timeline.otio>
svp dump <file.svp> --section <section-name>
svp serve <file.svp> --read-only --port 7867
svp models list
svp models install required-v1
svp models verify
svp models path
svp sign <file.svp> --out <file.svpsig>
svp verify-signature <file.svp> --signature <file.svpsig>
svp cache inspect
svp cache verify
svp cache prune
svp journal inspect <output.svp-journal>
```

`--resume` resumes from the recovery journal after verifying source fingerprints and completed artifact hashes.

`--fresh` ignores any existing recovery journal for the output path, but it MAY still use the global content-addressed cache if cache hits verify.

`svp validate --strict --report` MUST emit the RC1 validation report schema defined in Section 18.2.

`svp serve` exposes a local JSON-RPC API for apps and agents. It MUST default to `localhost` only.

`svp models install required-v1` installs the pinned Reference Model Set as `.svpmodel` bundles. `svp models verify` verifies bundle manifests, licenses, notices, and BLAKE3 hashes without running a build.

`svp sign` creates an optional detached `.svpsig` sidecar. `svp verify-signature` verifies an `.svpsig` against the exact finalized `.svp` byte stream and reports authenticity status without changing SVP Core validity.

Required JSON-RPC methods:

```text
svp.search
svp.get_object
svp.get_time_range
svp.get_transcript_window
svp.get_regions
svp.get_masks
svp.get_depth_summary
svp.get_relationships
svp.export_otio
```

## 22. Agent usage model

An AI agent should not receive an entire video. It should query SVP.

Example flow:

```text
Agent asks for moments where Speaker 1 says "camera"
and a foreground entity occupies more than 20 percent of frame.

SVP query engine returns time ranges, word IDs, entity IDs,
region IDs, confidence, and thumbnails if requested.

Agent proposes edit decisions using time ranges.

SVP export converts selected ranges to OTIO.

NLE opens OTIO or receives XML generated from OTIO.
```

The agent never needs to scrub the whole video frame by frame unless it asks for a targeted visual slice.

## 23. Validation rules

`svp validate --strict` MUST check:

1. The package is ZIP64 and contains an uncompressed `mimetype` first entry.
2. `manifest.json` exists and validates.
3. Every required section exists.
4. No unknown root-level section exists except `/labels`.
5. All JSON and JSONL files are UTF-8 and valid.
6. All IDs are unique.
7. All references resolve.
8. All time ranges are valid.
9. All core timestamps derived from source timebases match the exact rational round-half-to-even conversion defined in Section 7.
10. The canonical analysis raster is computed according to Section 12.1 and recorded in `manifest.json`.
11. Every frame record contains source dimensions, displayed dimensions, and analysis dimensions, and its `source_identity`, when present, satisfies Section 12.1.
12. Every word has exactly one primary `speaker_id` unless `word_count` is zero.
13. Optional `speaker_candidates` entries, when present, resolve to valid speaker IDs and are ordered by descending confidence.
14. `speech_overlap`, when present and true, is consistent with VAD and diarization provenance.
15. `transcript.json.language` is an object with a valid `primary`, `detected`, `mode`, and `confidence` field set.
16. If VAD detects speech-like regions but `word_count` is zero, `language.primary` MUST be `und` and `language.mode` MUST be `undetermined`.
17. If media contains no linguistic content, `language.primary` MUST be `zxx` and `language.mode` MUST be `none`.
18. Word-level language metadata MUST NOT be required for SVP Core and MUST NOT be validated as a core field in v1.0.
19. Shot intervals cover the primary video stream without invalid overlap.
20. Scene intervals cover one or more shots.
21. Every entity has at least one track unless the package is a documented degenerate visual source.
22. Every non-empty track has regions, except a track that declares `evidence_kind: face_detection`, which has face detection rows instead (Section 13.5).
23. Empty `entities`, `entity_tracks`, `regions`, `masks.index`, and visual relationship rows are valid only for degenerate visual sources as defined in Section 13.4. Face entities and tracks do not count as tracker output here: a package may have face entities and empty regions and masks.
24. Every region has a mask ref and depth ref. Face detection rows are not regions and have neither.
25. Every mask block has a valid `SVPB` header, valid BLAKE3 hashes, valid dimensions, and decodes to the declared dimensions.
26. Mask block extents MUST match `manifest.canonical_analysis_raster` exactly.
27. A zero-length `spatial/masks.blocks.svpmz` stream is valid only when `spatial/masks.index.jsonl` contains zero records and no region references a mask.
28. Every depth block has a valid `SVPB` header, valid BLAKE3 hashes, valid dimensions, and decodes to the declared dimensions.
29. Depth block extents MUST match `manifest.canonical_analysis_raster` exactly.
30. Near-uniform depth is not a validation failure when the depth processor completed and provenance records support the output.
31. Every embedding record points into `embeddings/embeddings.blocks.svpez`, has the declared dimension, and resolves to a valid embedding block.
32. Binary block types MUST be valid strict v1.0 block types. Reserved, implementation-private, sentinel, and unknown block types MUST fail strict validation.
33. All `.svpdz`, `.svpmz`, and `.svpez` package entries use ZIP method `STORE`.
34. The SQLite index exists and contains required tables for words, shots, scenes, entities, regions, relationships, embeddings, and binary blocks. Degenerate visual packages MAY have zero rows in visual entity tables.
35. SQLite extension loading is disabled at read time.
36. `index/index_manifest.json` exists, validates against `index-manifest.schema.json`, and its `logical_rows_blake3` matches the canonical logical row stream produced from `index/index.sqlite` by the Section 17.5 procedure. The SQLite index must also participate in the source-layer-aware comparison procedure defined in Section 17.5.
37. Provenance exists for every generated section.
38. `provenance/validation.json` exists in packages produced by the reference builder and follows Section 18.2.
39. BLAKE3 hashes match.
40. ZIP paths are normalized and cannot escape the package root.
41. The package contains no recovery journal, cache directory, temporary task outputs, scheduler state, or `.svpsig` sidecar inside the archive.
42. `/labels`, when present, is validated only if the label schema version is supported. Unsupported future label schemas produce `WARN_UNSUPPORTED_LABEL_SCHEMA`, not a core validation failure.
43. A detached `.svpsig` sidecar, when provided to the validator for authenticity verification, MUST verify against the exact finalized `.svp` package bytes or produce the appropriate authenticity validation code in the `authenticity` report bucket. Missing, unreadable, untrusted, or mismatched `.svpsig` files MUST NOT fail SVP Core validation.

`svp validate --equivalent package_a.svp package_b.svp` MUST use Section 5.16. It MUST report one of `byte_identical`, `structurally_equivalent`, `numerically_equivalent`, or `not_equivalent`.

When equivalence validation compares `index/index.sqlite`, it MUST use the source-layer-aware logical comparison procedure defined in Section 17.5. It MUST NOT compare raw SQLite file bytes for package equivalence.

When `svp validate --equivalent` is run, the validator MUST emit a `metrics` object in the validation report. If the result is `numerically_equivalent`, the metrics object MUST identify the layers that diverged and the measured deltas that passed within tolerance. A validator MUST NOT return `numerically_equivalent` without explaining which tolerance-governed layer triggered that status.

Equivalence validation MUST apply the same reporting rules everywhere in the package:

1. Exact-governed columns and payloads that differ produce `not_equivalent`.
2. Tolerance-governed payloads, vectors, and floating-point SQLite values that differ only within Section 5.16.2 thresholds produce `numerically_equivalent`, not `not_equivalent`.
3. SQLite hash columns that reference tolerance-governed payloads may mismatch only when the referenced payloads pass the source-layer equivalence rule.
4. SQLite hash columns that reference exact-governed bytes must match exactly.
5. A validator MUST include machine-readable details for any SQLite hash mismatch allowed by source-layer equivalence.

Validation output MUST follow the report schema and code registry defined in Section 18.2. Core `status` and default validator exit code MUST be computed only from Core findings, not from `authenticity` findings. Validation output is written to `provenance/validation.json` for reference-builder package builds and to stdout or a caller-selected report path for external validation commands.

### 23.1 OCR validation rules

A strict validator MUST validate OCR and visible-text records with these checks:

1. `/text/` exists for video packages.
2. `text_regions.jsonl`, `text_observations.jsonl`, `numeric_values.jsonl`, and `text_absence.json` exist.
3. Every text region validates against `text-region.schema.json`.
4. Every text observation validates against `text-observation.schema.json`.
5. Every numeric value validates against `numeric-value.schema.json`.
6. Every OCR `observation_type` exists in `/spec/ocr-observation-types.json`.
7. Every bounding box is numeric, normalized bounds are within `[0, 1]`, pixel bounds are within the canonical analysis raster, and `x_min < x_max`, `y_min < y_max`.
8. Every text time range is valid and references existing frames, shots, scenes, regions, entities, or text regions when those references are present.
9. Confidence values are finite numbers in `[0, 1]`.
10. `normalized_text` MUST NOT be absent when `raw_text` is non-empty.
11. Numeric extraction MUST preserve the source text and MUST store numeric values as decimal strings.
12. OCR provenance IDs MUST reference valid processor provenance records.
13. The SQLite index MUST contain rows corresponding to text regions, text observations, and numeric values.

### 23.2 Color validation rules

A strict validator MUST validate color observations with these checks:

1. `/colors/` exists for video packages.
2. `color_observations.jsonl`, `color_summary.json`, and `color_absence.json` exist.
3. Every color observation validates against `color-observation.schema.json`.
4. `target_type` is registered and `target_id` references an existing scene, shot, frame, region, entity, or text region as declared.
5. `sampling_basis` is registered.
6. `color_space` exists in `/spec/color-spaces.json`.
7. `color_bucket_registry_version` exists in `/spec/color-buckets.json`.
8. Every bucket ID in `bucket_coverage` exists in the active color bucket registry.
9. Every bucket percentage is finite and within `[0, 1]`.
10. Bucket percentages MUST sum to `1.0` within the registry-defined tolerance.
11. `dominant_bucket` MUST be present in `bucket_coverage` and MUST be one of the maximum-coverage buckets after tolerance handling.
12. Color provenance IDs MUST reference valid processor provenance records.
13. The SQLite index MUST contain rows corresponding to color observations and bucket coverage values.

### 23.3 Audio loudness validation rules

A strict validator MUST validate loudness records with these checks:

1. `media/audio/loudness.jsonl` and `media/audio/loudness_summary.json` exist.
2. Every loudness record validates against `loudness-observation.schema.json`.
3. `loudness_summary.json` validates against `loudness-summary.schema.json`.
4. Every loudness record has `end_us` greater than `start_us`, and records for the same `target_id` are ordered by `start_us` without overlap.
5. `momentary_lufs`, `shortterm_lufs`, and `true_peak_dbtp` are finite numbers or `null`. No other value shape is valid.
6. `target_id` is the canonical `astream_NNNN` ID of the measured original stream and MUST appear in the `original_audio_stream_ids` recorded by `audio_absence.json`. A `target_id` that does not resolve to a recorded original stream is invalid.
7. Loudness provenance IDs MUST reference valid processor provenance records.

### 23.4 Audio spectrum validation rules

A strict validator MUST validate spectrum records with these checks:

1. `media/audio/spectrum.jsonl` and `media/audio/spectrum_summary.json` exist.
2. Every spectrum record validates against `spectrum-observation.schema.json`.
3. `spectrum_summary.json` validates against `spectrum-summary.schema.json`.
4. Every spectrum record has `end_us` greater than `start_us`, and records for the same `target_id` are ordered by `start_us` without overlap.
5. Every `bands` entry has the declared band count and each element is a finite number or `null`. No other value shape is valid.
6. `target_id` is the canonical `astream_NNNN` ID of the measured original stream and MUST appear in the `original_audio_stream_ids` recorded by `audio_absence.json`. A `target_id` that does not resolve to a recorded original stream is invalid.
7. Spectrum provenance IDs MUST reference valid processor provenance records.

### 23.5 Capture metadata validation rules

`provenance/capture.json` is optional. When it is present, a strict validator MUST check that:

1. It is readable JSON and validates against `capture.schema.json`.
2. `location.latitude` is within -90 to 90 and `location.longitude` within -180 to 180, in WGS-84 decimal degrees.
3. `recorded` carries a UTC offset (`Z` or `±HH:MM`), and `location.fixed_utc` is UTC.

A package without `provenance/capture.json` is valid; its absence means the source carried no capture metadata the builder reads.

### 23.6 Embedding validation rules

A strict validator MUST check embedding records and coverage under Section 16:

1. `embeddings/embedding_sets.json` validates against `embedding-set.schema.json`, each index row against `embedding-index-record.schema.json`, `transcript/chunks.jsonl` records against `transcript-chunk-record.schema.json`, speaker rows against `speaker.schema.json`, voice observation records against `speaker-voice-observation.schema.json`, and `provenance/embedding_coverage.json` against `embedding-coverage.schema.json`.
2. IDs are unique, each `(input_kind, input_ref, embedding_set_id)` has exactly one row, and set, row, and model provenance fields agree (Section 16.2.1).
3. Every row resolves to an embedding block of the declared length, extent, dtype, digests, and slot, and its decoded vector is finite float32 of unit length within the unit-norm tolerance of Section 16.2.1 item 7.
4. Expected sources are derived from package records and the shared deterministic policies of Sections 16.2.5 through 16.2.8, independently of the embedding index and of the SQLite manifest. Each expected source has its row and vector, and no row exists without its source.
5. Owning references and `input_ref` values resolve in both directions to the expected owner, kind, modality, and interval. Crop winners and bounds are reproducible from stored evidence, shot keyframes use the designated frame, scene rows match their shot membership or transcript window, speaker voice selections replay from packaged evidence, and voice observation records pass the Section 16.2.8 checks that need no replay.
6. SQLite `objects`, `temporal_spans`, `vector_index`, and `binary_blocks` rows match the authoritative decoded records, even when the SQLite manifest was regenerated.
7. The coverage record is honored as Section 16.2.4 defines, and legacy packages are diagnosed as Section 16.2.9 defines.

Findings:

| Code | Condition |
| --- | --- |
| `ERR_EMBEDDING_REQUIRED_COVERAGE_MISSING` | An expected source has no row or vector, or a required category is missing without a recorded omission. Large homogeneous groups are reported per category with expected and missing counts. |
| `ERR_EMBEDDING_UNRESOLVED_REFERENCE` | An owning reference or `input_ref` is broken, of the wrong kind, duplicated, orphaned, or claimed more than once. |
| `ERR_EMBEDDING_RECORD_INVALID` | A set, row, or model field is inconsistent, a block mapping or vector is invalid, `vector_index` is a historical global ordinal, a chunk record, coverage record, or embedding processor record is invalid, or output is present for a category recorded as omitted. |
| `ERR_EMBEDDING_INDEX_MISMATCH` | A SQLite object, span, vector, or block lookup row disagrees with the authoritative records, or a required row is missing. |
| `INFO_EMBEDDING_OMITTED_BY_REQUEST` | A category is recorded as `omitted_by_request` and the package carries no output for it. Not a conformance failure. |
| `ERR_SPEAKER_VOICE_EVIDENCE_INVALID` | A speaker's voice status, counts, or selected ranges contradict the declared policy or the replayed selection, a status is not supported for the speaker's diarization mode, a speaker's `diarization_status` is not the transcript's, or a speaker status of `omitted_by_request` disagrees with the coverage record. A speaker, observation, or voice processor record names audio that its evidence is not on, or a timeline the packaged audio does not confirm. The voice processor record lists a source twice, or disagrees with the voice embedding set or the voice records. Also a voice observation record whose sampled ranges are not canonical, fall outside the analyzed sample extent, or disagree with its count, envelope, status, minimum, or the provenance counts. |

Existing binary block, header, and hash findings keep their own codes. When a missing file or corrupt block makes downstream embedding checks impossible, the validator reports that primary defect and continues with the independent categories it can still inspect.

### 23.7 Face appearance validation rules

The face layer is optional. A strict validator MUST check:

1. `provenance/face_capture.json`, when present, validates against `face-capture.schema.json` and satisfies Section 18.4.
2. When the state is `completed` or `partial`, the three `entities/face_*.jsonl` files exist and their records validate against their schemas. When the state is `disabled` or the record is absent, no face file, snapshot, declared face entity or track, or face capture processor record exists.
3. Appearances, entities, tracks, detections, and snapshots refer to each other, to their shot, and to their frames as Section 13.5.1 requires, in both directions, with canonical IDs and order.
4. Boxes, times, and counts satisfy Section 13.5.1, and every value is inside the limits of the recorded policy. The snapshots of an appearance are its most confident detections, as Section 13.5.2 selects them.
5. Every file in `entities/face_snapshots/` belongs to exactly one snapshot record, at the path its ID gives. Its length and digest match, and it is a JPEG of the policy's form and size without metadata segments. A validator checks the recorded length against `max_snapshot_bytes` before it reads the file.

Findings:

| Code | Condition |
| --- | --- |
| `ERR_FACE_CAPTURE_STATE` | The face capture record is invalid, disagrees with the files or counts in the package, or has no matching processor or model record. |
| `ERR_FACE_APPEARANCE_RECORD` | An appearance, detection, or declared face entity or track is invalid, out of order, unresolved, outside its shot, or used twice. |
| `ERR_FACE_SNAPSHOT_PAYLOAD` | A snapshot record is invalid, is not one of the pictures the policy selects, or its file is missing, orphaned, too large, altered, or not a plain JPEG of the policy's form. |

The primary crop embedding of a face entity is checked under Section 23.6. Whether a face was missed, or two people were joined, cannot be checked from the package.

### 23.8 Undecodable audio stream validation rules

`undecodable_audio_streams` in `audio_absence.json` is present only when the builder had no decoder for an audio stream of the source. When it is present, a strict validator MUST check that:

1. It is a non-empty array, and every entry validates against `undecodable-audio-stream.schema.json`.
2. No `source_audio_stream_id` and no `source_stream_index` appears twice.
3. `source_audio_present` is `true`, and `original_audio_stream_ids` names at least one extracted stream.
4. No listed stream is in `original_audio_stream_ids`.
5. `source_audio_stream_count` is the number of extracted streams plus the number of undecodable ones.

A finding is `ERR_MEDIA_INVALID_UNDECODABLE_AUDIO`. Sections 23.3, 23.4, and 23.9 already reject a loudness, spectrum, or signal-health record for such a stream, because its ID is not in `original_audio_stream_ids`.

### 23.9 Audio signal health validation rules

A strict validator MUST validate signal-health records with these checks:

1. `media/audio/signal_health.jsonl` and `media/audio/signal_health_summary.json` exist.
2. Every signal-health record validates against `signal-health-observation.schema.json`.
3. `signal_health_summary.json` validates against `signal-health-summary.schema.json`, whose `detector_policy` values are the normative table of Section 10.7.
4. Every signal-health record has `end_us` greater than `start_us`, and records for the same `target_id` are ordered by `start_us` without overlap.
5. `sample_peak_dbfs`, `start_edge_peak_dbfs`, and `end_edge_peak_dbfs` are finite numbers at or below `0`, or `null`. Every `dc_offset` has one entry per channel of the stream's summary, each a finite number in `[-1, 1]`; only a summary stream with no decoded samples has `null` entries. `inter_channel_correlation` is `null` for a mono stream and otherwise has one entry per channel pair, each a finite number in `[-1, 1]` or `null`. No other value shape is valid.
6. `target_id` is the canonical `astream_NNNN` ID of the measured original stream and MUST appear in the `original_audio_stream_ids` recorded by `audio_absence.json` and among the summary's `streams`. The summary has exactly one stream for each recorded original stream.
7. The summary of a stream covers its records: its `sample_peak_dbfs` is at least the largest record peak and is not `null` when a record peak is not, its counts are at least the sums of the record counts, and its `clipped_sample_count` is at least `clip_run_count` times `clip_min_run_samples`.
8. Record and summary `processor_id` values MUST reference valid processor provenance records.

Findings:

| Code | Condition |
| --- | --- |
| `ERR_MEDIA_INVALID_SIGNAL_HEALTH_RECORD` | A record does not validate against its schema, or its `processor_id` names no processor record. |
| `ERR_MEDIA_INVALID_SIGNAL_HEALTH_TIMING` | A record has invalid window timing, ordering, or overlap. |
| `ERR_MEDIA_INVALID_SIGNAL_HEALTH_VALUE` | A level, offset, or correlation has a shape rule 5 does not allow. |
| `ERR_MEDIA_INVALID_SIGNAL_HEALTH_TARGET` | A `target_id` resolves to no recorded audio stream or to no summary stream. |
| `ERR_MEDIA_INVALID_SIGNAL_HEALTH_SUMMARY` | The summary does not validate against its schema, names no processor record, repeats or misses a stream, or contradicts its records under rule 7. |

### 23.10 Picture health validation rules

A strict validator MUST validate picture health records (Section 10.8) with these checks:

1. `media/video/picture_health.jsonl` and `media/video/picture_health_summary.json` exist.
2. Every span record validates against `picture-health-span.schema.json`, and `picture_health_summary.json` validates against `picture-health-summary.schema.json`.
3. Span IDs are unique. Every span's `measurements` holds exactly the values its kind names, and `transitions_per_window_max` is not larger than `transition_count`.
4. Every span has `end_us` greater than `start_us` and `start_sec` and `end_sec` that state them (Section 7). Spans are ordered by `start_us`, kind, and `end_us`, and no span overlaps an earlier span of its kind.
5. Every span lies within the summary's `scan.start_us` and `scan.end_us` (so no span exists when they are `null`), and `starts_at_head` and `ends_at_tail` are true exactly when the span starts at `scan.start_us` or ends at `scan.end_us`.
6. Every span's `target_id` is the summary's `target_id`.
7. `scan.frames_timed` is not larger than `scan.frames_decoded`; `scan.start_us` and `scan.end_us` are integers, with `end_us` after a non-negative `start_us`, exactly when `frames_timed` is not zero, and `null` otherwise; `scan.frames_stated` is an integer or `null`.
8. `span_counts` agrees with the number of span records of each kind.
9. The `processor_id` of every span and of the summary references a record in `provenance/processors.jsonl`.

Findings:

| Code | Condition |
| --- | --- |
| `ERR_MEDIA_INVALID_PICTURE_HEALTH_RECORD` | A span fails its schema, its measurements do not match its kind, its ID repeats, or its `target_id` or `processor_id` does not resolve (checks 2, 3, 6, 9). |
| `ERR_MEDIA_INVALID_PICTURE_HEALTH_TIMING` | A span's timing, order, overlap, range, or head and tail flags are invalid (checks 4 and 5). |
| `ERR_MEDIA_INVALID_PICTURE_HEALTH_SUMMARY` | The summary fails its schema, its scan counts or range are inconsistent, its span counts disagree with the records, or its `processor_id` does not resolve (checks 2, 7, 8, 9). |

A missing file is reported as a missing required package entry. Whether a frame was decoded wrongly, or a span missed, cannot be checked from the package.

### 23.11 Camera shake validation rules

A strict validator MUST validate camera shake records (Section 10.9) with these checks:

1. `media/video/camera_shake.jsonl` and `media/video/camera_shake_summary.json` exist.
2. Every span record validates against `camera-shake-span.schema.json`, and `camera_shake_summary.json` validates against `camera-shake-summary.schema.json`.
3. Span IDs are unique. In every span, `jitter.rms_arcmin` is not larger than `jitter.peak_arcmin` and `window_rms_arcmin_min` not larger than `window_rms_arcmin_max`; `jitter.dominant_frequency_hz` and `jitter.mean_frequency_hz` are both `null` or both numbers above 0, and `null` when `frame_count` is below 4; and `exceeds_limit` is true only when `window_rms_arcmin_min` is at or above the summary's `policy.shake_limit_arcmin`, and false only when `window_rms_arcmin_max` is below it, both within one rounding step.
4. Every span has `end_us` greater than `start_us` and `start_sec` and `end_sec` that state them (Section 7), and starts no earlier than the end of the span before it.
5. Every span lies within the summary's `scan.start_us` and `scan.end_us`, so no span exists when they are `null`.
6. Every span's `target_id` is the summary's `target_id`.
7. `scan.frames_timed` is not larger than `scan.frames_decoded`, and `frames_measured` not larger than `scan.frames_timed`; `scan.start_us` and `scan.end_us` are integers, with `end_us` after a non-negative `start_us`, exactly when `frames_timed` is not zero, and `null` otherwise.
8. `span_counts` agrees with the number of spans that do and do not exceed the limit, `exceeds_limit_us` with their total duration, and `window_rms_arcmin_max` with the largest of the spans', within one rounding step.
9. The `processor_id` of every span and of the summary references a record in `provenance/processors.jsonl`.

Findings:

| Code | Condition |
| --- | --- |
| `ERR_MEDIA_INVALID_CAMERA_SHAKE_RECORD` | A span fails its schema, its jitter values contradict each other or its `exceeds_limit` mark, its ID repeats, or its `target_id` or `processor_id` does not resolve (checks 2, 3, 6, 9). |
| `ERR_MEDIA_INVALID_CAMERA_SHAKE_TIMING` | A span's timing, order, overlap, or range is invalid (checks 4 and 5). |
| `ERR_MEDIA_INVALID_CAMERA_SHAKE_SUMMARY` | The summary fails its schema, its scan counts or range are inconsistent, its span counts, `exceeds_limit_us`, or `window_rms_arcmin_max` disagree with the records, or its `processor_id` does not resolve (checks 2, 7, 8, 9). |

A missing file is reported as a missing required package entry. Whether the camera's motion was measured rightly cannot be checked from the package.

## 24. Security and privacy requirements

SVP packages are untrusted input.

Security requirements:

1. Readers MUST NOT execute package contents.
2. Readers MUST NOT follow external paths from inside the package without explicit user permission.
3. The builder MUST NOT auto-update models during a build.
4. The builder MUST NOT include telemetry in the reference implementation.
5. `svp serve` MUST bind to localhost by default.
6. The package MUST include hashes so tampering can be detected.
7. The validator MUST warn if labels contain human names, identity fields, or unsupported future label schemas.
8. Readers MUST defend against path traversal, oversized allocations, malformed SQLite files, and zip bombs.
9. Readers MUST treat packages as untrusted input.

Face pictures identify people even without a name. For a package with the face appearance layer (Section 13.5):

1. A builder MUST NOT enable face capture by default, and MUST record in the package whether it ran.
2. A tool that copies, exports, or embeds the package or its sidecar carries the pictures with it. Documentation for such a tool MUST say so.
3. Turning face capture off affects later builds only. Removing pictures from an existing package takes a rebuild, and copies and anything derived from them have to be removed separately.
4. A search tool that computes face fingerprints MUST keep them outside the package.

### 24.1 Detached signature sidecars

RC1 defines `.svpsig` as an optional detached authenticity sidecar. A `.svpsig` file signs or otherwise authenticates the exact finalized bytes of a `.svp` package without modifying the ZIP archive.

The sidecar is intentionally outside SVP Core:

```text
video.svp
video.svpsig
```

Rules:

1. A reader MUST be able to process a valid `.svp` package when no `.svpsig` exists.
2. A `.svpsig` MUST NOT appear inside the `.svp` ZIP archive.
3. A `.svpsig` MUST bind to the exact finalized `.svp` byte stream using `package_blake3`.
4. A `.svpsig` MUST NOT affect SVP Core structural validity.
5. If an `.svpsig` is present and authenticity verification is requested, a strict validator MAY verify it against a provided trust store or public key chain.
6. Signature verification MUST emit machine-readable authenticity validation codes defined in Section 18.2.
7. Signature findings MUST be reported in the `authenticity` report bucket and MUST NOT change Core `status` or the default validator exit code.
8. A valid signature over an invalid SVP package proves only that the invalid bytes were signed. It does not make the package conformant.
9. An invalid or untrusted signature over a valid SVP package affects authenticity reporting, not Core validity.

Minimum `.svpsig` JSON envelope:

```json
{
  "schema_version": "svp-signature-1",
  "type": "raw-detached-signature",
  "package_filename": "video.svp",
  "package_blake3": "...",
  "signature_algorithm": "ed25519",
  "signature_value": "base64:...",
  "signed_utc": "2026-06-19T00:00:00Z",
  "key_id": "...",
  "certificate_chain": []
}
```

Allowed `type` values in RC1:

```text
raw-detached-signature
c2pa-manifest-sidecar
```

`raw-detached-signature` is the simple SVP-native mode. It signs the exact `.svp` bytes or a canonical signature payload containing `package_blake3` and package metadata.

`c2pa-manifest-sidecar` is reserved for C2PA-compatible manifest sidecar workflows. SVP does not redefine C2PA. It only defines how a reader or validator relates a sidecar to the exact `.svp` package bytes.

A strict validator SHOULD report the following authenticity codes as applicable:

```text
INFO_SIGNATURE_VERIFIED
ERR_SIGNATURE_MISMATCH
ERR_SIGNATURE_UNREADABLE
WARN_SIGNATURE_UNTRUSTED
WARN_SIGNATURE_NOT_PROVIDED
```

## 25. Licensing decisions

Specification and schemas:

```text
CC0-1.0
```

Reference implementation:

```text
Apache-2.0
```

Reference model bundle policy:

```text
Only models with permissive commercial-use-compatible licenses are allowed
in the official reference distribution.
Reference model bundles MUST include license files, notice files,
pinned revision identifiers, and BLAKE3 hashes for every model artifact.
```

Reference model choices:

```text
Silero VAD: MIT
Depth Anything V2 Small: Apache-2.0
Nomic Embed Text v1.5: Apache-2.0
Nomic Embed Vision v1.5: Apache-2.0
YuNet face detector (2026 May): MIT AND BSD-3-Clause
SFace face matcher (2021 December): Apache-2.0
SAM 2 is not required by the v1 reference processor
```

The reference distribution MUST pin exact model revisions. It MUST NOT rely on model-card license assumptions without packaging the exact license and notice files used for that release. The reference builder MUST NOT require Python to run the reference model set.

FFmpeg licensing must be handled carefully. The reference project should dynamically link to LGPL-compatible FFmpeg builds by default and document when GPL components are enabled.

## 26. Conformance classes

### 26.1 SVP Package

An SVP package conforms if it contains every required section, follows the exact package layout, passes JSON Schema validation, passes binary block validation, passes BLAKE3 integrity checks, and contains no forbidden root-level sections.

Unsupported future `/labels` records MUST NOT make an otherwise conforming SVP Core package invalid.

### 26.2 SVP Reader

An SVP reader conforms if it can:

1. Open valid packages.
2. Reject invalid packages.
3. Read `manifest.json`.
4. Resolve IDs.
5. Query transcript, time ranges, shots, scenes, entities, regions, depth summaries, masks, relationships, embeddings, and supported labels if present.
6. Ignore or expose unsupported future labels as opaque non-core metadata.
7. Parse SVP binary block headers.
8. Verify BLAKE3 payload and block integrity.
9. Disable SQLite extension loading.

### 26.3 SVP Builder

An SVP builder conforms if it creates packages that pass strict validation. The official reference builder additionally MUST implement deterministic DAG execution, global content-addressable memoization, and recovery journals.

### 26.4 SVP Validator

An SVP validator conforms if it implements all strict validation rules and exits non-zero for invalid packages. Default invalid-package exit behavior is based on SVP Core validity only. Authenticity findings from detached `.svpsig` sidecars MUST NOT cause a non-zero default exit when SVP Core is valid.

A validator MAY expose an explicit signature-enforcement mode that exits non-zero for signature mismatch, unreadable signature, or untrusted signature. Such a mode is not Core validation and MUST be documented as authenticity enforcement.

A validator that implements package equivalence comparison MUST use Section 5.16 and report `byte_identical`, `structurally_equivalent`, `numerically_equivalent`, or `not_equivalent`.

### 26.5 Release sequencing note

This note is non-normative.

SVP Reader, SVP Validator, SVP Inspector, and golden fixture packages may stabilize before the full deterministic-DAG SVP Builder is production-ready. This does not weaken SVP. It allows the standard to become testable before the heaviest reference compiler component ships.

Recommended release order:

```text
1. svp-spec
2. svp-schemas
3. svp-fixtures
4. svp-validator
5. svp-reader
6. svp-inspector
7. svp-builder
```

The validator and fixture corpus are the early anchor. Without them, the standard is prose. With them, the standard becomes executable.

## 27. JSON Schema and registry policy

SVP v1.0 schemas MUST use JSON Schema 2020-12.

RC1 also requires normative machine-readable registry files under `/spec`:

```text
/spec/validation-codes.json
/spec/equivalence-profile.json
/spec/block-types.json
/spec/color-buckets.json
/spec/color-spaces.json
/spec/ocr-observation-types.json
/spec/svp-model-bundle-v1.md
/spec/svp-signature-v1.md
```

Registry files MUST be versioned, reviewed, and tested with the same release process as JSON Schemas.

Every JSON and JSONL record type gets a schema file:

```text
manifest.schema.json
waveform-record.schema.json
speech-region.schema.json
transcript.schema.json
word.schema.json
word-speaker-candidate.schema.json
transcript-chunk-record.schema.json
speaker.schema.json
speaker-segment.schema.json
speaker-voice-observation.schema.json
frame.schema.json
shot.schema.json
scene.schema.json
entity.schema.json
entity-track.schema.json
face-appearance.schema.json
face-detection.schema.json
face-snapshot.schema.json
face-capture.schema.json
region.schema.json
mask-index-record.schema.json
depth-index-record.schema.json
relationship.schema.json
embedding-set.schema.json
embedding-index-record.schema.json
embedding-coverage.schema.json
processor-record.schema.json
validation-report.schema.json
index-manifest.schema.json
model-bundle.schema.json
model-lock.schema.json
signature-sidecar.schema.json
undecodable-audio-stream.schema.json
picture-health-span.schema.json
picture-health-summary.schema.json
camera-shake-span.schema.json
camera-shake-summary.schema.json
capture.schema.json
label.schema.json
```

Schema rules:

1. `additionalProperties` MUST default to `false` for v1.0 core schemas.
2. Time fields MUST use integer microseconds.
3. ID fields MUST validate against prefix-specific regexes.
4. Controlled vocabularies MUST live in schema enums.
5. Schemas MUST include examples.
6. Conformance tests MUST include positive and negative examples for every schema.

## 28. Governance model

SVP should start as an open source standard repo:

```text
github.com/svp-standard/svp
```

Repository structure:

```text
/spec
  svp-v1.md
  validation-codes.json
  equivalence-profile.json
  block-types.json
/schemas
/reference
/conformance
/fixtures
/models
/samples
/docs
```

Governance rules:

1. The spec is versioned independently from the reference implementation.
2. No vendor gets special control over core sections.
3. Core required fields can only change in a major version.
4. Labels remain non-core unless a future major version proves a label type is observational rather than interpretive.
5. All spec changes require conformance test updates.
6. All generated records must keep provenance.
7. All sample packages must include license-clean media.
8. A steering group can merge spec changes only through public issues and pull requests.
9. Security reports use a private disclosure channel, then public advisories after fixes.

## 29. Risk register

### 29.1 File size

SVP files are larger than normal video files. This is expected. SVP trades storage for machine readability, searchability, and reuse. SVP mitigates size and rebuild pain with SVP binary block compression, ZIP `STORE` rules for precompressed payloads, content-addressable caching, and resumable journals.

### 29.2 Entity tracks are not semantic object labels

The reference tracker can produce `entity_000084` without knowing whether it is a phone, laptop, person, dog, or coffee mug. This is intentional.

### 29.3 Monocular depth is relative

Depth in v1.0 is relative inverse depth. It is not metric distance.

### 29.4 Speaker diarization can be wrong

Speaker segments are required but anonymous. Human names are labels.

### 29.5 Embedding models can age

Embedding model identity and hashes are required. Future major versions can update the reference embedding models.

### 29.6 Classical masks are imperfect

Masks are required observations, not magic truth. Confidence fields and provenance exist so readers can reason about quality.

### 29.7 Query results are evidence, not truth

SVP gives agents evidence. It does not make creative decisions by itself.

### 29.8 Cache poisoning and stale artifacts

Content-addressable memoization creates a new security and correctness surface. RC1 requires cache keys to include processor version, model identity, model hash, runtime, execution provider, normalized input format, time range, source chunk hash, and parameters. Cache hits MUST verify artifact hashes before reuse.

### 29.9 DAG nondeterminism and floating-point variance

Parallel execution can produce nondeterministic completion order, and accelerator-backed floating-point processors can produce numerically tiny but byte-visible differences. RC1 requires canonical output ordering, deterministic task IDs, exact BLAKE3 reuse for cached artifacts, and a Default Equivalence Profile for comparing completed packages without pretending all derived arrays will be bit-identical.

### 29.10 Interrupted builds

Long builds can be interrupted. RC1 requires recovery journals so a failed build can resume from verified completed tasks rather than restarting the whole processing run.

### 29.11 Degenerate visual sources

Static cards, slates, and near-zero-motion footage can honestly produce no entity tracks. RC1 requires validators to distinguish between omitted processing and valid empty observations. Empty visual entity outputs are acceptable only when required files, depth outputs, provenance, and indexes still exist and validate.

### 29.12 Cache and journal disk growth

Strict processing can create large temporary and reusable artifacts. RC1 requires default journal cleanup after successful builds, a 50 GiB default LRU cache limit, active-build cache locks, and graceful fallback to direct compute when cache storage fails.


### 29.13 Detached signatures do not imply correctness

A valid signature proves that a signer signed the package bytes. It does not prove that the package is semantically correct, safe, complete, or Core-conformant. Validators MUST report Core validity and authenticity separately.

### 29.14 Model bundle supply chain

Reference Model Bundles reduce Python and dependency friction, but they create a supply-chain surface. RC1 requires signed, pinned, BLAKE3-verified bundles with included licenses and notices. Builders MUST NOT auto-update bundles during a build.

### 29.15 Timestamp drift

Long media files and fractional frame rates can expose timestamp drift if builders use floating-point math. RC1 forbids floating-point timestamp derivation and requires exact rational arithmetic with round-half-to-even conversion.

## 30. Why this direction works

SVP turns video into a queryable substrate. It does not ask an AI agent to watch a 40 GB file like a tiny intern trapped in a timeline goblin cave. It gives the agent a structured map:

```text
What was said?
Who said it?
When was it said?
What shots exist?
What scenes exist?
What visual entities persist over time?
Where are they?
What masks define them?
What is closer or farther?
What relationships exist?
How can this be searched instantly?
```

That is the actual bottleneck in agentic video editing. The problem is not only editing. The problem is repeatedly rediscovering the same facts about the footage. SVP makes those facts portable.

## 31. Reference release target

The first reference release should be a CLI, not a GUI.

Required commands:

```bash
svp build input.mov --out input.svp
svp build input.mov --out input.svp --resume
svp validate input.svp --strict
svp validate input.svp --strict --report validation.json
svp validate --equivalent a.svp b.svp
svp inspect input.svp
svp query input.svp "speaker_0001 visible while speech is active"
svp export input.svp --format otio --out roughcut.otio
svp models list
svp models install required-v1
svp models verify
svp models path
svp sign input.svp --out input.svpsig
svp verify-signature input.svp --signature input.svpsig
svp cache verify
svp cache prune
svp journal inspect input.svp-journal
```

Minimum output:

```text
Valid .svp package
All required core sections
Required transcript with word timestamps
Required speaker segments
Required shot and scene boundaries
Required entity track section, with zero records only for degenerate visual sources
Required mask section, with a zero-length mask stream only for degenerate visual sources
Required depth
Required embeddings
Required SQLite index
Required provenance
Required validation report
Required SVP binary block headers
```

Build requirements:

```text
Deterministic asynchronous DAG execution
BLAKE3 content-addressable cache
Transactional recovery journal
Atomic final package write
Strict validation before success exit
Default Equivalence Profile support for package comparison
Canonical SQLite logical row-stream equivalence
Default journal cleanup after successful builds
LRU cache eviction with 50 GiB default limit
Machine-readable validation report and code registry
Per-layer equivalence metrics for --equivalent
Exact rational timestamp derivation
Optional detached .svpsig verification
Pinned SVP Model Bundle installation and verification
No Python runtime requirement for normal reference-builder operation
```

Desktop applications come later. The CLI is the standard's hammer, anvil, and tuning fork.

The Reader, Validator, Inspector, and fixture corpus SHOULD ship before or alongside the first full Builder preview so implementers can test packages even while the heaviest processing stack matures.

## 32. Release-candidate open issues

RC2 pauses Phase 03+ implementation until OCR and structured color observations are represented in schemas, registries, validation, index tables, fixtures, builder roadmap, and first-video-trial acceptance criteria. Remaining RC2 open issues should be treated as validator-blocking only if they prevent implementation of those artifacts.

RC1 resolved the final known validator-blocking ambiguities from Draft 0.6. RC2 adds OCR and structured color observations as Core layers and pauses downstream implementation until those layers are represented in validator, fixtures, index, builder roadmap, and first-video acceptance checks.

At RC2, further changes should be restricted to:

```text
contradiction fixes
validator-blocking ambiguity fixes
schema defects
fixture-driven conformance corrections
security footgun fixes
implementation impossibility fixes
editorial clarity and typo fixes
```

Remaining work before final v1.0:

1. Complete JSON Schema files for all record types and registry artifacts, including `index-manifest.schema.json`.
2. Build the golden fixture package corpus: static-card, silent-video, overlapping-speech, screen-recording, moving-object, empty-visual-tracks, mixed-language, undetermined-speech, no-linguistic-content, uniform-depth, vertical-video, square-video, ultrawide-video, non-square-pixel, fractional-timebase, signed-sidecar, signature-mismatch, model-bundle, and index-manifest fixtures.
3. Implement `svp validate --strict` against the fixture corpus.
4. Implement `svp validate --equivalent` against CPU, CoreML, DirectML, CUDA, and CPU-fallback fixture pairs where available.
5. Verify that direct payload equivalence and SQLite logical equivalence agree for `binary_blocks` hash columns and `vector_index` embedding values. The 2026-12-14 input-paired comparison of embedding blocks (Sections 5.16.2 and 17.5) makes this check passable for re-compressed vectors.
6. Finalize semantic versioning policy for index schema changes.
7. Finalize signature algorithms and trust-store requirements beyond the RC1 minimum sidecar envelope.
8. Decide whether the reference model registry uses static release assets, OCI artifacts, or both for `.svpmodel` distribution.

No remaining open issue is allowed to weaken SVP Core for v1.0. If an issue requires weakening a required core section or field, it is deferred to a future major version. Two approved exceptions are recorded here:

1. **Recorded omission of a required embedding category.** A builder MAY skip a required Section 16.2.3 category only at explicit request, and only when `provenance/embedding_coverage.json` records it as `omitted_by_request` (Section 16.2.4). Such an omission is reported as `INFO_EMBEDDING_OMITTED_BY_REQUEST` and is not a conformance failure. A category missing without that record remains a failure whatever the cause. Model, runtime, decode, and execution failures never select an omission implicitly, and legacy packages carry no record, so their gaps stay failures.
2. **Relationship text projections removed from required coverage.** "Every relationship text projection" is removed from Section 16.2's required embedding coverage. A projection would restate an observed relationship as generated text and add no observation. Relationships stay searchable as structured records through the relationship table and the graph, and get no embeddings, no input kind, no switch, and no coverage entry.

One approved optional layer is recorded here. It is an addition, not one of the fix classes above:

- **Face appearances.** Sections 3.7, 13.5, 18.4, and 23.7 add an optional observation layer. It weakens no required Core section, field, or validator rule. The exception in Section 23 rules 22 to 24 covers only tracks that declare `evidence_kind: face_detection`, because masks and depth for them would be data that nobody observed. A package without the layer validates exactly as before.

The 2026-12-14 embedding coverage amendments are filed under these classes:

| Amendment | Class |
| --- | --- |
| Section 5.10 record model fields aligned with the Section 16.2 row example, `dim` equal to `dimension` | contradiction fix |
| `vector_index` as the block-local slot, `block_blake3` as the header digest, historical global ordinals | validator-blocking ambiguity fix |
| Input-paired equivalence and derived locators for embedding blocks (Sections 5.16.2 and 17.5) | contradiction fix |
| Transcript chunk records, scene inputs, entity primary crop rule, input kinds | implementation impossibility fix |
| Speaker voice model, status, observation records, and provenance (Sections 5.10, 11.4, 16.2.8) | implementation impossibility fix |
| Text, vision, and voice model contracts and `preprocessing_id` | implementation impossibility fix |
| `visible_text` named as a coverage category for the existing `text_observation` vectors | validator-blocking ambiguity fix |
| Section 17.2 auxiliary column syntax, sqlite-vec shadow-table exclusion, deterministic `rowid` order | implementation impossibility fix |
| `vec0` `rowid` in the logical row stream (Section 17.5) | validator-blocking ambiguity fix |
| Absolute `payload_offset` (Section 17.3) and the Section 14.3 and 14.4 example offsets | editorial fix |
| Canonical block manifest bytes behind `binary_blocks_manifest_blake3` (Section 17.6) | implementation impossibility fix |
| `binary_blocks` times for point kinds and block header times for zero-length intervals | validator-blocking ambiguity fix |
| Blocked transcripts in embedding coverage (Section 16.2.3) | contradiction fix |
| `transcript.json` `asr_status`, `diarization.status`, and speaker mode values (Section 11.2) | validator-blocking ambiguity fix |
| Unit-norm tolerance (Section 16.2.1) and entity crop bound conversion (Section 16.2.7) | validator-blocking ambiguity fix |
| Section 17.2 vector table dimension scope | validator-blocking ambiguity fix |
| Recorded omission and relationship text projection removal | approved exceptions above |

## 33. References

[FFMPEG-DOCS] FFmpeg Documentation.  
https://www.ffmpeg.org/documentation.html

[FFMPEG-FFPROBE] ffprobe Documentation.  
https://ffmpeg.org/ffprobe.html

[FFMPEG-DOWNLOAD] FFmpeg Download Page, release notes snapshot accessed 2026-06-18.  
https://www.ffmpeg.org/download.html

[OPENCV-OPTICAL-FLOW] OpenCV Optical Flow Tutorial.  
https://docs.opencv.org/4.x/d4/dee/tutorial_optical_flow.html

[PYSCENEDETECT-DETECTORS] PySceneDetect Detectors API Documentation.  
https://www.scenedetect.com/docs/latest/api/detectors.html

[WHISPERCPP] whisper.cpp GitHub Repository.  
https://github.com/ggml-org/whisper.cpp

[SILERO-VAD] Silero VAD GitHub Repository.  
https://github.com/snakers4/silero-vad

[SHERPA-ONNX-DIARIZATION] sherpa-onnx Speaker Diarization Documentation.  
https://k2-fsa.github.io/sherpa/onnx/speaker-diarization/index.html

[DEPTH-ANYTHING-V2-SMALL] Depth Anything V2 Small Model Card.  
https://huggingface.co/depth-anything/Depth-Anything-V2-Small

[NOMIC-TEXT] nomic-embed-text-v1.5 Model Card.  
https://huggingface.co/nomic-ai/nomic-embed-text-v1.5

[NOMIC-VISION] nomic-embed-vision-v1.5 Model Card.  
https://huggingface.co/nomic-ai/nomic-embed-vision-v1.5

[ONNX-RUNTIME-EP] ONNX Runtime Execution Providers.  
https://onnxruntime.ai/docs/execution-providers/

[SQLITE-WAL] SQLite Write-Ahead Logging.  
https://www.sqlite.org/wal.html

[SQLITE-FTS5] SQLite FTS5 Extension Documentation.  
https://www.sqlite.org/fts5.html

[SQLITE-VEC] sqlite-vec GitHub Repository.  
https://github.com/asg017/sqlite-vec

[BLAKE3] BLAKE3 Official Repository and Specification Pointers.  
https://github.com/BLAKE3-team/BLAKE3

[PKWARE-APPNOTE] PKWARE ZIP Application Note.  
https://support.pkware.com/pkzip/appnote

[OPENTIMELINEIO] OpenTimelineIO Documentation.  
https://opentimelineio.readthedocs.io/en/latest/

[JSON-SCHEMA] JSON Schema Specification.  
https://json-schema.org/specification

[ZSTD-RFC8878] RFC 8878: Zstandard Compression and the application/zstd Media Type.  
https://datatracker.ietf.org/doc/html/rfc8878

[ISO639-2-LOC] Library of Congress ISO 639-2 Code List.  
https://www.loc.gov/standards/iso639-2/php/code_list.php

[C2PA-SPEC] C2PA Technical Specification.  
https://spec.c2pa.org/specifications/specifications/2.2/specs/C2PA_Specification.html

[ONNX-RUNTIME-INSTALL] ONNX Runtime Install Documentation.  
https://onnxruntime.ai/docs/install/

[RFC2119] RFC 2119: Key words for use in RFCs to Indicate Requirement Levels.  
https://datatracker.ietf.org/doc/html/rfc2119

[RFC8174] RFC 8174: Ambiguity of Uppercase vs Lowercase in RFC 2119 Key Words.  
https://datatracker.ietf.org/doc/html/rfc8174
