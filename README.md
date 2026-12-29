# SVP: Semantic Video Package

SVP is an open standard for strict, machine-readable semantic packaging of
time-based media.

A `.svp` package is not an AI plugin format and not merely an MP4 wrapper. It
is a baked media observation package containing source media, transcript words,
speaker timing, visible text, color observations, timeline records,
relationships, depth, embeddings, index data, provenance, validation metadata,
and manifest data.

The philosophy is simple:

- SVP Core stores observations, not interpretations.
- Labels are non-core.
- AI may consume SVP, but AI does not define SVP.
- A conforming `.svp` package must be strict, complete, inspectable, and
  validator-testable.
- The reference builder is machinery. The package format is the standard.

## Current Status

SVP v1.0 RC2 is the active specification target. The reference tools are
versioned on their own, with [Semantic Versioning](https://semver.org): see
[`CHANGELOG.md`](CHANGELOG.md) and the
[releases](https://github.com/semanticvideo/svp/releases). This repository
now contains the spec, validator, package writer, query/inspection tools,
SVPI sidecar support, and a real builder path that can produce validator-clean `.svp`
packages from local sample media when the required native tools and model cache
are available.

Builds can also run across any number of Apple Silicon Macs: one Mac with no
workers, or a fleet of coordinators and workers. Work is spread by each Mac's
measured capacity, and the output does not depend on how many Macs ran it. See
[Distributed Builds Across Macs](#distributed-builds-across-macs).

The known current gap is no longer basic package validity. The active work is
completion and hardening: semantic quality, query traversal, deterministic
entity and relationship behavior, model-bundle checks, package hygiene, and
validator coverage.

## What This Repository Contains

| Path | Purpose |
| --- | --- |
| `spec/` | SVP v1.0 RC1/RC2 specs, schemas, registries, review notes, and companion specs. |
| `docs/` | Implementation plans, SVPI draft spec, roadmap notes, glossary, OCR baseline notes, and orchestration plan. |
| `packages/svp-core/` | Core shared types and helpers. |
| `packages/svp-media/` | Media probing, canonical timing, and source media planning. |
| `packages/svp-audio/` | Audio extraction, Whisper ASR, transcript writing, speaker records, and diarization. |
| `packages/svp-vision/` | OCR, color observations, evidence crops, depth, embeddings, and timeline-related vision staging. |
| `packages/svp-models/` | Model manifest verification and ONNX Runtime session handling. |
| `packages/svp-package/` | SVP/SVPI package writing, timeline artifacts, relationship/provenance writing, media binding, SVPI media policy, and validation output storage. |
| `packages/svp-query/` | Read/query helpers used by inspector tooling. |
| `packages/svp-validation/` | Validator library and validation-code handling. |
| `packages/svp-exec/` | Task engine for builds: task graph, scheduler, recovery journal, content-addressed store, remote transport, and the worker service for distributed builds. |
| `tools/svp-builder/` | Reference CLI for building SVP packages and SVPI sidecars from source media. |
| `tools/svp-validator/` | CLI for validating `.svp` packages. |
| `tools/svp-inspector/` | CLI for inspecting and querying package contents. |
| `tools/svp-models-tool/` | Model-bundle verification utility. |
| `tools/svp-bench/` | Developer benchmark that compares two installs on the same clips: stage timings, memory, CPU, and package equivalence. |
| `fixtures/` | Small package fixtures for validator and reader behavior. |
| `scripts/` | Utility scripts, spec checks, fixture generation, and reports. |

## Licensing

The reference implementation is licensed under the Apache License 2.0. The
SVP specifications, schemas, and registries under `spec/` are dedicated under
CC0 1.0 Universal. Model weights and third-party materials retain their own
licenses and notices.

See [`LICENSES.md`](LICENSES.md) for the exact path-based boundary,
[`NOTICE`](NOTICE) for project notices, and
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for binary-distribution
attribution requirements.

## SVP Package Expectations

An SVP package is ZIP-based and uses this MIME type:

```text
application/vnd.svp+zip
```

Current real builder output may include these layer families:

| Layer | Examples |
| --- | --- |
| Core package files | `mimetype`, `manifest.json` |
| Transcript | `transcript/transcript.json`, `words.jsonl`, `speakers.jsonl`, `speaker_segments.jsonl` |
| Text/OCR | `text_regions.jsonl`, `text_observations.jsonl`, `numeric_values.jsonl`, `evidence_crops.jsonl`, `text_absence.json` |
| Color | `color_observations.jsonl`, `color_summary.json`, `color_absence.json` |
| Timeline | `frames.jsonl`, `shots.jsonl` (hard cuts, fades, dissolves, and cuts through black, found on a scan of every frame, and each shot's camera motion), `scenes.jsonl` (shots grouped by color) |
| Picture health | `media/video/picture_health.jsonl` (black, frozen, flashing, crushed, and clipped spans from a scan of every frame), `picture_health_summary.json` |
| Camera shake | `media/video/camera_shake.jsonl` (spans of measured camera jitter, marked where it reaches a visibility limit), `camera_shake_summary.json` |
| Spatial/depth/embeddings | depth blocks, and embeddings of transcript chunks, visible text, shot keyframes, scenes, entity crops, and speaker voices with their index |
| Relationships | `relationships/relationships.jsonl` plus relationship processor provenance |
| Index | SQLite/index manifest outputs |
| Provenance | processor records, stored validation output, and the source's capture metadata (camera and its serial number, lens, recording time, timecode, location) when it carries any |

Current real builder output may include transcript, OCR/text, color, timeline,
entities, spatial/depth, embeddings, relationship, index, provenance, and
stored validation artifacts when the relevant local tools and model cache are
available.

## SVPI Sidecars

SVPI stands for Semantic Video Package Interlace. An `.svpi` file is a
media-bound semantic sidecar: it stores SVP-compatible observations, indexes,
provenance, validation metadata, and media identity binding without embedding
the primary source media.

```text
SVP  = packaged source media + semantic observations
SVPI = media-bound semantic observations + no packaged primary media
```

SVPI is useful when a workflow wants semantic understanding beside existing
media libraries without rewriting or copying the media file into an `.svp`
container first. A valid SVPI can be inspected and searched without the source
media present, but recombination into a full `.svp` requires a candidate source
media file that verifies against `media_binding.json`.

The important storage rule is strict:

- SVPI MUST NOT contain `media/original/`.
- SVPI MUST NOT contain replayable source-derived audio/video/muxed media,
  including extracted audio streams, proxy video, or analysis WAV/FLAC files.
- SVPI MAY contain non-replayable evidence and observations such as OCR crops,
  readable still evidence, waveform envelopes, transcript words, speaker
  segments, audio absence, stream hashes, chunk hashes, and provenance.

The SVPI draft spec lives at:

```text
docs/svpi/SVPI_v0.1_Draft_Specification.md
```

## Embedded SVPI Transport

An SVPI can also be transported inside a supported ISO Base Media File Format
container without changing its semantic meaning. The transport stores one
complete, unmodified canonical SVPI in a registered top-level `uuid` box. It
does not transcode media or split semantic sections into container-native
boxes.

```text
sidecar:      media.mov + media.svpi
single file:  media-with-semantics.mov = original container bytes + canonical SVPI
```

Version 1 structurally detects MP4, QuickTime MOV, M4V, and M4A brand families.
Its UUID is `e2b6a23c-22ca-5636-b165-991208c837f1`. The complete binary
contract, placement rules, validation codes, and preservation limits are in
[`docs/svpi/Embedded_SVPI_Transport_ISO_BMFF_v1.md`](docs/svpi/Embedded_SVPI_Transport_ISO_BMFF_v1.md).
The retained native macOS integration design is documented in
[`docs/macos/Embedded_SVPI_System_Support.md`](docs/macos/Embedded_SVPI_System_Support.md).

## Architecture

```mermaid
flowchart TD
    Source["Source media"] --> Builder["svp-builder"]
    Builder --> Media["svp-media"]
    Builder --> Audio["svp-audio"]
    Builder --> Vision["svp-vision"]
    Builder --> Package["svp-package"]
    Builder --> Exec["svp-exec"]
    Exec --> Workers["Worker Macs (optional)"]
    Audio --> Models["svp-models"]
    Vision --> Models
    Package --> SVP[".svp package"]
    Package --> SVPI[".svpi sidecar"]
    Package --> Embedded["Embedded SVPI Transport"]
    SVP --> Validator["svp-validator"]
    SVPI --> Interlace["svp-builder interlace"]
    Embedded --> Validator
    Embedded --> Inspector
    SVP --> Inspector["svp-inspector"]
    Inspector --> Query["svp-query"]
```

The validator is the spine of the project. Builder output is not considered
complete just because a ZIP file exists. A package claim is complete only when
the generated package is inspectable and the validator passes.

## Requirements

Normal builds and CLI operation expect:

- Git, CMake 3.24 or newer, and a C++20-capable compiler.
- vcpkg bootstrapped from its upstream repository.
- FFmpeg and ffprobe 6.0 or newer for media probing/extraction.
- whisper.cpp for local ASR with word-level timestamps.
- ONNX Runtime for OCR, depth, and embedding model paths: Microsoft's prebuilt
  library, which vcpkg installs through SVP's port in `cmake/vcpkg-ports`.
- A local SVP model cache for full media builds.
- Optional sherpa-onnx C API dynamic library for real diarization.

FFmpeg and ffprobe are resolved from `PATH` by default. Homebrew installations
under `/opt/homebrew/bin` are common Apple Silicon macOS examples, not required
locations. Use the CLI executable-path options when the tools are elsewhere.
An installation that includes the SVP runtime bundle uses its pinned FFmpeg,
ffprobe, and sherpa-onnx instead; see
[Install the runtime bundle](#install-the-runtime-bundle).

Repository fixtures, personal sample media, and OCR comparison tools are
development-only inputs. They are not required for normal validation,
inspection, or queries, and full builds operate on media and model-cache paths
provided by the user.

Normal `svp build` operation must not require Python. Python-installed
sherpa-onnx may provide a dynamic library, but the builder should load the C API
library directly rather than shelling out to Python.

## Platform Support

Apple Silicon macOS is the supported platform and the target of the documented
build and release-validation workflow.

Linux and other POSIX environments are best-effort and are not currently part
of release validation. Some runtime paths and tests intentionally depend on
POSIX process execution, dynamic loading, and filesystem behavior. Windows is
not currently supported.

## Build

The supported clean-clone path uses vcpkg manifest mode and the checked-in
`CMakePresets.json`. Start with Xcode Command Line Tools and CMake 3.24 or newer
installed, then clone and bootstrap vcpkg:

```bash
git clone https://github.com/microsoft/vcpkg.git "$HOME/.local/share/vcpkg"
"$HOME/.local/share/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$HOME/.local/share/vcpkg"
```

`vcpkg.json` is the dependency source of truth. Its `builtin-baseline` pins the
port versions used by manifest mode, so no dependency versions need to be
selected manually.

From a clean SVP clone, configure and build Debug:

```bash
git clone https://github.com/semanticvideo/svp.git
cd svp
cmake --preset macos-arm64-debug
cmake --build --preset macos-arm64-debug --parallel
```

The first configure installs the manifest dependencies under that preset's
build directory. It does not depend on a previously configured SVP build tree.

Run the complete test suite and required spec-file check:

```bash
ctest --preset macos-arm64-debug
scripts/verify-spec-files.sh
```

Configure and build Release independently:

```bash
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release --parallel
```

The preset names and their separate build directories can be inspected with:

```bash
cmake --list-presets
```

If `VCPKG_ROOT` is not exported or does not point to a bootstrapped vcpkg
checkout, configuration stops because the preset's toolchain file cannot be
loaded. Re-export the variable instead of substituting a machine-specific
absolute path.

## Install a release

Each release on the [releases page](https://github.com/semanticvideo/svp/releases)
has a ready-built package for macOS on Apple Silicon,
`svp-<version>-darwin-arm64.tar.gz`. It holds one folder, `svp/`, with the
CLI tools, the runtime bundle (FFmpeg, sherpa-onnx, ONNX Runtime), the
registries and schemas, and the license and third-party notice files. Check
it, unpack it, and put its `bin` folder on `PATH`:

```bash
shasum -a 256 -c SHA256SUMS --ignore-missing
gh attestation verify svp-<version>-darwin-arm64.tar.gz -R semanticvideo/svp \
  --signer-workflow semanticvideo/svp/.github/workflows/release.yml \
  --source-ref refs/tags/v<version>
mkdir -p "$HOME/.local/opt"
tar -xzf svp-<version>-darwin-arm64.tar.gz -C "$HOME/.local/opt"
export PATH="$HOME/.local/opt/svp/bin:$PATH"
svp-builder --version
```

`gh attestation verify` confirms the package was built by this repository's
release workflow for that release tag. The binaries are ad-hoc signed, not
notarized; a download from a browser may need its quarantine attribute
removed (`xattr -dr com.apple.quarantine svp`). The runtime bundle's source,
which FFmpeg's license requires, is published with each release as
`svp-<version>-third-party-source.tar.gz`. Releases are cut as described in
[`docs/releasing.md`](docs/releasing.md).

## Install the CLI tools

To build the tools from source instead, configure a Release build from the
repository root and install the four public CLI tools into the current user's
local application prefix:

```bash
cmake --preset macos-arm64-release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build --preset macos-arm64-release --parallel
cmake --install build/macos-arm64-release
```

This installs:

```text
~/.local/bin/svp-builder
~/.local/bin/svp-validator
~/.local/bin/svp-inspector
~/.local/bin/svp-models-tool
~/.local/share/svp/registries/*.json
~/.local/share/svp/schemas/*.json
~/.local/share/svp/calibration/speech-calibration.wav
~/.local/libexec/svp/runtime/lib/libonnxruntime.1.dylib
```

The tools link ONNX Runtime, Microsoft's prebuilt shared library, and find it
at `../libexec/svp/runtime/lib` relative to themselves.

Add the installed `bin` directory to `PATH` so the commands can be run from
any directory instead of through the repository's `build` folder:

```bash
export PATH="$HOME/.local/bin:$PATH"
```

To make that setting available in future zsh sessions, add the same `export`
line to `~/.zshrc`. Verify the installed commands from outside the repository:

```bash
cd /tmp
svp-builder --version
svp-validator --version
svp-inspector --version
svp-models-tool --help
```

To use a different installation prefix, override it during installation and
add that prefix's `bin` directory to `PATH`:

```bash
cmake --install build/macos-arm64-release --prefix /path/to/svp-install
export PATH="/path/to/svp-install/bin:$PATH"
```

To uninstall the CLI tools and their installed registries and schemas, return
to the repository checkout and use the same build directory that performed the
most recent installation:

```bash
cmake --build build/macos-arm64-release --target uninstall
```

The uninstall target uses that build directory's install manifest. It removes
the installed SVP tools and runtime resources but does not remove downloaded
models or other user data. This is a CMake installation path, not package-manager
integration. The preceding build section is the completed clean-clone and vcpkg
bootstrap workflow from issue #121.

### Install the runtime bundle

The runtime bundle holds pinned, relocatable builds of FFmpeg and ffprobe
(LGPL, static) and the sherpa-onnx C API library with its ONNX Runtime. It is
optional. Build it with the scripts in
[`distribution/runtime-bundle`](distribution/runtime-bundle/README.md), then
pass its output directory when configuring and install as above:

```bash
cmake --preset macos-arm64-release -DCMAKE_INSTALL_PREFIX="$HOME/.local" \
  -DSVP_RUNTIME_BUNDLE_DIR="$PWD/dist/runtime"
cmake --build --preset macos-arm64-release --parallel
cmake --install build/macos-arm64-release
```

This adds:

```text
~/.local/libexec/svp/runtime/bin/ffmpeg
~/.local/libexec/svp/runtime/bin/ffprobe
~/.local/libexec/svp/runtime/lib/libsherpa-onnx-c-api.dylib
~/.local/libexec/svp/runtime/lib/libonnxruntime.1.dylib
~/.local/libexec/svp/runtime/licenses/*
~/.local/libexec/svp/runtime/components.json
~/.local/libexec/svp/runtime/manifest.json
~/.local/libexec/svp/runtime/release.json
```

The installed `svp-builder` finds the bundle at `../libexec/svp/runtime`
relative to its real location, so a symlink to it elsewhere still works. For
each tool it uses the first of:

1. the command-line option (`--ffmpeg`, `--ffprobe`, `--sherpa-lib`);
2. an environment override (`SVP_FFMPEG`, `SVP_FFPROBE`,
   `SHERPA_ONNX_LIB_PATH`);
3. the installed runtime bundle;
4. `ffmpeg`/`ffprobe` on `PATH`, and the previous sherpa-onnx search (pip,
   virtual environments, Homebrew, and system library paths).

Without `SVP_RUNTIME_BUNDLE_DIR` only the tools' ONNX Runtime library is
installed under `libexec`, and the builder uses `ffmpeg`, `ffprobe`, and
sherpa-onnx from the locations above. With it, the bundle's ONNX Runtime is
that same library (the install fails if they differ), shared by the tools and
sherpa-onnx. The builder records which source each tool
came from, with the bundle's BLAKE3 digest for bundled tools and the
`runtime_id`, under `runtime_tools` in the builder foundation JSON
(`builder_command.runtime_tools`) and in `--run-report`. None of this is
written into packages.

`manifest.json` identifies the installed runtime: `svp-builder`, `ffmpeg`,
`ffprobe`, the sherpa-onnx library, and ONNX Runtime, each with its BLAKE3
digest and size, and a `runtime_id` that is the BLAKE3 of the manifest's
canonical JSON without that field. The install also writes
`release.json` (listed in the manifest like the other files): the UTC second
of the install, which orders runtimes so worker Macs move to newer ones by
themselves. The install writes it with
`svp-runtime-manifest` (a build-tree tool, not installed), which also checks
every bundled file against `components.json`. To check an installation later:

```bash
build/macos-arm64-release/packages/svp-exec/svp-runtime-manifest verify \
  --root "$HOME/.local" --manifest "$HOME/.local/libexec/svp/runtime/manifest.json"
```

The uninstall target removes the bundle and its empty `libexec/svp`
directories too.

## Install the reference models

After installing the CLI tools and adding their `bin` directory to `PATH`, use
the installed model command on Apple Silicon macOS to download and verify the
exact twelve-model set used by the SVP pipeline:

```bash
svp-models-tool install
```

The default model cache is:

```text
~/Library/Application Support/SVP/Models/v1
```

Print the effective path or choose a different folder explicitly:

```bash
svp-models-tool path
svp-models-tool path --cache-dir /path/to/models
svp-models-tool install --cache-dir /path/to/models
```

Downloads run one model job at a time by default. At most two may run together:

```bash
svp-models-tool install --parallel-downloads 2
```

Every source, generated file, bundle, and the complete root model set is
verified before the staged cache is published. A failed or interrupted install
does not publish a partial cache. PP-OCR, RF-DETR, and the wav2vec2 phoneme
model are recreated from their pinned upstream files with temporary hash-locked
conversion environments, which are removed after installation. SVP does not
host or substitute model weights, and `svp build` never downloads or updates
models.

## Build an SVP Package

Example using a local sample and model cache:

```bash
export SVP_VIDEO_PATH=/path/to/video.mov
export SVP_MODEL_CACHE=/path/to/models

mkdir -p build/local-intro

svp-builder build \
  "$SVP_VIDEO_PATH" \
  --out build/local-intro/intro.svp \
  --model-cache "$SVP_MODEL_CACHE"
```

Visual tracking defaults to `medium`. Use `--visual-tracking-quality` with
`build`, `interlace create`, or `interlace create-batch` to choose its coverage:

| Mode | Observations per second | Maximum gap | Behavior |
| --- | ---: | ---: | --- |
| `off` | 0 | — | Skip visual tracking |
| `low` | 2 | 500 ms | Reduce tracking work for longer media |
| `medium` | approximately 3 | 333,333 microseconds | Default balance |
| `high` | 5 | 200 ms | Maximum temporal coverage |

Tracking samples stop before the decoder's rounded end of video. See
[Visual Entity Tracking](docs/visual_entity_tracking.md) for window coverage
and how missing frames are handled.

For example, disable visual tracking while retaining the rest of the build:

```bash
svp-builder build \
  "$SVP_VIDEO_PATH" \
  --out build/local-intro/intro.svp \
  --model-cache "$SVP_MODEL_CACHE" \
  --visual-tracking-quality off
```

### Build at a lower resolution: `--max-resolution`

A package describes exactly the media it was built from. `--max-resolution <n>`
(on `build`, for every output format, and on `interlace create`) builds from
the video resized so its displayed short side is `n`, and the package describes
that resized video, never the source:

```bash
svp-builder build "$SVP_VIDEO_PATH" \
  --out build/local-intro/intro.svpi --output-format svpi \
  --model-cache "$SVP_MODEL_CACHE" \
  --max-resolution 1080
```

- `n` bounds the displayed short side (rotation applied), so landscape and
  portrait are treated alike: at `--max-resolution 1080`, 3840x2160 becomes
  1920x1080 and a 2160x3840 phone video 1080x1920. `n` must be at least 640,
  the canonical raster's longest side. A video whose short side is at most `n`
  is built as is, exactly as without the flag.
- The resized video is a new ISO base media file written beside the output and
  named after it with its short side: `intro.svpi` at 1080 gives
  `intro.1080p.mp4` (MP4 for an MP4 source, QuickTime for any other, unless
  its audio is one only MP4 takes by stream copy, such as the Opus or FLAC of
  many WebM and Matroska files; then MP4). The source is only read; it is
  never modified or removed. The build then runs on
  the resized video as if it had been given as the source: the package's media
  identity and hash, size, duration, frame timing, dimensions, and frame and
  evidence-crop coordinates are all the resized video's own.
- Where it ends up depends on the output: an SVPI sidecar describes it, so it
  stays beside the sidecar; an `.svp` package or an embedded SVPI carries it
  (the embedded SVPI's file is the resized video), so the separate file is
  removed once that output is written.
- The video is MPEG-4 Part 2 (`-q:v 2`), written in software by the same ffmpeg
  on every platform with a fixed number of encoder threads, so the same source
  gives the same bytes on any machine. Every frame keeps its source time and
  the audio streams are copied without re-encoding, so the resized video shares
  the source's timeline: a time in the package is the same moment in either
  file. A source time base finer than MPEG-4 Part 2 can store (1/90000 s, used
  by many Android phones) is written as 1/60000 s, each frame within 9
  microseconds of its source time. The resized video is checked (size,
  rotation, start time) before the build uses it; if none can be written, the
  build warns and builds from the source, and the package describes the source.
- A video that can be cut exactly is resized in pieces of about 30 seconds:
  cut without re-encoding at keyframes after which every frame decodes on its
  own (no frame shown before the keyframe is stored after it), encoded one
  piece at a time, and joined with the source's audio. With `--distributed`,
  this Mac's paired workers encode pieces too, each taking the next piece as it
  comes free. The pieces depend on the source alone, and every Mac encodes a
  piece with the same command and the same ffmpeg build (checked), so the
  resized video is the same bytes however many Macs encoded it. The cut pieces
  are checked against the source packet by packet, and the joined video frame
  by frame (one frame per source frame, at its source time, with the source's
  rotation); a video that cannot be cut so (open GOPs, packets without times,
  an edit list that hides packets, shorter than two pieces), or whose joined
  pieces fail a check, is resized in one pass instead. The pieces are cut
  beside the output, so that volume needs room for a copy of the source's
  video while the resize runs.
- A resized video already beside the output (left by an earlier build) is
  refused unless `--resume` builds from it again or `--fresh` writes it again
  (on `build`, `--overwrite` also writes it again).
- The run report shows the `resize` stage.

`build-batch` and `interlace create-batch` do not take `--max-resolution`.

With the runtime bundle installed, the builder loads its pinned sherpa-onnx
library automatically. Otherwise, if sherpa-onnx is installed in a nonstandard
location, pass the C API library explicitly:

```bash
svp-builder build \
  /path/to/video.mov \
  --out build/local-video/video.svp \
  --model-cache /path/to/models \
  --sherpa-lib /path/to/libsherpa-onnx-c-api.dylib
```

The builder can also stop at earlier foundation stages:

```text
media-ingest
audio
vision-plan
foundation-color
foundation-ocr
package
```

### Audio streams FFmpeg cannot decode

Some videos carry an audio stream in a codec FFmpeg has no decoder for, next to
one it can decode: an iPhone's spatial audio recording holds an AAC stream and
an APAC one. The build warns, lists that stream with its codec in
`media/audio/audio_absence.json` under `undecodable_audio_streams`, and
transcribes and measures the streams it can decode as usual. It stops with the
reason when FFmpeg can decode none of the source's audio streams, when
`ffmpeg -codecs` cannot answer, or when a `--probe-json` file leaves out a
stream's `codec_name`. A stream that has a decoder but is damaged
still fails the build.

### Embeddings

By default a build writes every embedding RC2 requires. Four switches leave
one out on purpose; each takes `on` (the default) or `off`:

| Embeddings | Switch |
| --- | --- |
| Transcript chunks: overlapping stretches of the transcript | `--transcript-chunk-embeddings` |
| Visible text read by OCR | none |
| Shot keyframes | none |
| Scenes: the words spoken in each scene, and the look of its shots | `--scene-embeddings` |
| Entity crops: one picture of each tracked or text-derived entity | `--entity-crop-embeddings` |
| Speaker voices | `--voice-embeddings` |

`build`, `build-batch`, `interlace create`, and `interlace create-batch` accept
the switches. A category turned off is recorded in
`provenance/embedding_coverage.json` as omitted by request, so the package
still validates. With `--transcript-chunk-embeddings=off` the package has no
`transcript/chunks.jsonl` either. Anything else that keeps a required
embedding from being written, such as a missing model, fails the build.

### Speaker voice embeddings

By default a build writes one voice embedding for each speaker who talks long
enough, and one for each person diarization hears in each few seconds of audio,
measured where nobody else talks over them. They come from the diarization
model's voice extractor, so they need sherpa-onnx and that model even with
`--force-single-speaker`, which skips only diarization. A speaker with too
little clear speech is recorded as `insufficient_speech` instead. If voice
embedding fails, the build fails.

`--voice-embeddings=off` builds without them: each speaker, and the package's
embedding coverage record, then say they were omitted by request. The
fabricated speaker of `--allow-fallback-diarization` never gets one.

### Face appearances

`--face-capture=on` adds an optional layer that says where and when a face is
seen, and keeps up to three small pictures of each one, so a search tool can
later compare faces without the source video. It is off by default, and the
same four commands accept it.

Each appearance is one face followed through one shot. The package never says
who someone is, or that two appearances are the same person, and it holds no
face fingerprints. A face smaller than 40 pixels tall, or seen for less than
about two thirds of a second, can be missed.

The pictures show people's faces. They travel with the package, with an SVPI
sidecar or embedded SVPI made from it, and with every copy and export of
those. Removing them takes a rebuild with `--face-capture=off`.

Whether it ran is recorded in `provenance/face_capture.json`. It works at
every `--visual-tracking-quality`, `off` included. If a face model is missing
or fails, the build fails.

### Interrupted builds: `--resume` and `--fresh`

Every `build` and `interlace create` keeps a recovery journal next to its
output, named after it (`intro.svp-journal/`, `intro.svpi-journal/`, or for an
embedded SVPI `intro.mov-journal/`; RC2 §20.4). While the build runs it holds
the journal's lock, `locks/build.lock`, so a second build of the same output
is refused. Each finished stage is committed to the journal. The journal is
deleted once the output is written and passes strict validation
(RC2 §20.5.1); if writing or validation fails, the builder says so, exits
non-zero, and keeps the journal.

An embedded SVPI build first builds the SVPI, then embeds it in a copy of the
source. It holds `intro.mov-journal/` and its lock from its start until the
output is written. The SVPI is built, with its own journal, in
`intro.mov-embedding/` beside the output, so an interrupted build resumes
from it: `--resume` continues the SVPI build, or, when only the embedding was
left, runs only the embedding again. An embedding-only resume rechecks the
completed SVPI's media binding against the source. The outer journal stores
no original build options, so this path skips the build-option comparison
described below. A build refuses an existing embedding work path unless a
matching journal establishes ownership. After a successful build only the
output remains beside it. `interlace create-batch` starts each embedded item
over, replacing any journal a failed run of that item kept.

A build stopped by a failing stage (for example, diarization is required but
the sherpa-onnx library is not found) writes no package or SVPI and exits
non-zero. If a build is interrupted (Ctrl-C, SIGTERM, a crash, or a power
loss), a stage fails, or its output fails to publish, the journal stays:

- `--resume` continues the build. It first verifies that the source media
  still matches and that every journaled stage output is intact, then runs only
  the stages that had not finished. A stage whose journaled output is damaged
  runs again, and so does every stage that comes after it. The package is the
  same one an uninterrupted build makes. Resume with the same options as the
  original build; a journal recorded for other inputs or options is refused.
- `--fresh` deletes the journal and starts over.
- With neither flag, the builder does not reuse or delete an existing journal.
  It stops and asks for `--resume` or `--fresh`, so an interrupted build's work
  is never discarded by accident.

For `.svp` output, the builder validates a private package draft and reuses
that archive when it adds the report. The finished archive replaces the
destination atomically and is validated again. The draft stays on the
destination filesystem and is excluded from both staging walks. If
`--resume` restores the validation step without a live draft, the builder
writes the final archive from verified staging.

Ctrl-C or SIGTERM stops the build within a few seconds and keeps the journal;
pressing Ctrl-C a second time stops it immediately, which is equally safe to
resume. Either way the build exits with 128 plus the signal number (130 for
Ctrl-C, 143 for SIGTERM), for every output format, and first removes the
temporary files and folders it made under `$TMPDIR` and the embedded SVPI
writer's hidden temporary file beside the output, also during a distributed
build's worker calibration. An embedded SVPI build interrupted before its
embedding starts stops there.

## Distributed Builds Across Macs

Every package-building command can spread its work over paired worker Macs:
`build` (SVP, SVPI, or Embedded SVPI output), `build-batch`,
`interlace create`, and `interlace create-batch`. Add `--distributed`:

```bash
svp-builder build "$SVP_VIDEO_PATH" \
  --out build/local-intro/intro.svp \
  --model-cache "$SVP_MODEL_CACHE" \
  --distributed
```

- `--require-workers <n>` waits for `n` paired workers eligible for build
  tasks before processing and checks the minimum again after source supply,
  before publishing. Without it, the coordinator starts work while workers
  prepare, and skips unreachable workers with a warning. One Mac with no
  workers is a fully supported configuration.
- With `--distributed`, `--max-workers <n>` (or `SVP_MAX_WORKERS`) uses at
  most `n` paired workers, in pairing id order, the next taking the place of
  one that is not ready; the others get no build session and no source copy.
  The workers used first pass the source along a chain, so this Mac sends it
  once however many there are; a worker that replaces one not ready, or one
  that cannot take part, is sent its own copy. The default, 0, uses every
  paired worker; without `--distributed` it changes nothing. See
  [Worker Fleet Setup](docs/macos/Worker_Fleet_Setup.md#one-link-many-workers).
- Spread work: OCR frame batches, OCR evidence crops, text, keyframe and
  entity crop embeddings, depth, visual tracking windows, ASR chunks, diarization
  windows, and the pieces of a `--max-resolution` resize. Workers receive the
  source media (for a resize, only the pieces they encode) and models they
  need and verify them by BLAKE3 before use. Workers join as their required
  inputs and calibration become available.
- Ready workers can start tracking windows while the coordinator reads text.
  The coordinator still folds the results in window order.
- Output does not depend on how many Macs ran a build or which ones. Compare
  two outputs with `svp-validator validate --equivalent <a> <b>`.
- `--run-report <path>` writes a JSON report with per-stage wall time and
  resource use, worker participation, and the files the build wrote.
  See the [run-report schema](tools/README.md#run-report---run-report).

### Capacity calibration

Each Mac's capacity for each kind of work (slots and seconds per item) is
measured once and saved. It is measured again only when something it depends
on changes: the SVP runtime, macOS version, chip, CPU count, memory, or model
bundles. The first build after installing a new SVP build therefore measures
every Mac once; later builds reuse the saved numbers.
The scheduler gives eligible idle Macs work before using another slot on a
busy Mac. Transcript scheduling also uses measured per-Mac startup, batch,
and chunk costs to split batches when the split is expected to finish sooner.
If ready worker timings are unavailable, it keeps the initial batches.

### Batches of videos

`build-batch` and `interlace create-batch` build many videos. With
`--coordinators <pairings>`, other paired Macs each build whole videos of the
batch, sharing their workers with each other; with `--distributed`, each
video's work is also spread over workers. A Mac that becomes unavailable gives
its video back to the queue for another Mac.

### One video at a time per coordinator: `build --coordinators`

Each Mac coordinates one video at a time: a build already spreads over every
Mac's measured slots, so a second video coordinated by the same Mac only
competes with the first. When videos arrive one by one rather than as a
batch (an editor submits a draft while another one builds), give each
`build` the other Macs that may coordinate it:

```bash
svp-builder build "$SVP_VIDEO_PATH" \
  --out build/intro.svpi --output-format svpi \
  --distributed --coordinators all
```

- While no other `build --coordinators` on this Mac is coordinating a video,
  this one is coordinated here, exactly as without the option.
- While one is, this video goes to the first listed Mac that takes it, as a
  batch video would: that Mac coordinates it, with `--distributed` spread over
  that Mac's own paired workers, and the output (and `--run-report`, written by
  that Mac's build) come back to `--out`. A Mac coordinating another video is
  asked again after a pause; one that cannot take whole-video jobs is not asked
  again for this video. If no Mac can take it, it waits for this Mac. A video
  never fails only because every Mac was busy.
- `all` is every Mac this Mac is paired with; pairing ids or `user@host`
  targets name particular Macs. Coordinating Macs need the fleet's other Macs
  paired too (`svp-builder workers fleet pair` on each coordinator; see
  [Worker Fleet Setup](docs/macos/Worker_Fleet_Setup.md)).
- `--max-resolution` resizes on this Mac first (with its paired workers when
  the build is `--distributed`); the resized video is what is sent, and the
  package describes it either way. The source's capture metadata is read here
  and sent with it, since the resized video may not keep every camera tag.
- The package is the same whichever Mac coordinates it.
- With `--coordinators`, an existing output is refused unless `--overwrite` is
  given, and only complete packages (`--stop-after package`) are built.

### Worker cleanup

When a distributed build or a batch job ends, each worker deletes what it
received or produced for it: the source media, the staged audio, and (for
batch jobs) the package once the batch Mac has fetched it. Models, runtimes,
and calibration clips stay. Blobs another live build still uses are kept.

### Setting up workers

Set up workers once with the fleet commands; see
[Worker Fleet Setup](docs/macos/Worker_Fleet_Setup.md). In short:

1. `svp-builder workers fleet init` on the first coordinator.
2. `svp-builder workers fleet token` prints a worker token.
3. On each new Mac: `svp-builder worker install --join -` with the token on
   stdin. This asks for that Mac's administrator password once; restart the
   Mac afterwards so it may reach the other workers
   ([Local network access](docs/macos/Worker_Fleet_Setup.md#local-network-access)).
4. Coordinators pair new workers automatically
   (`svp-builder workers fleet pair`, or the next `--distributed` build).

After that, workers update themselves: when a coordinator on a newer SVP build
talks to a worker, the worker verifies the new runtime, switches to it once no
job is running, and restarts. No password, SSH key, or script is needed for
updates. `svp-builder workers list` shows every paired worker and whether it
is reachable.

`svp-builder workers pair <user>@<host> --system-service` still pairs a worker
over SSH.

Coordinators find workers with Bonjour (mDNS, UDP 5353). Each worker listens
on TCP 7461 for builds and TCP 7462 for fleet joins, all TLS with pre-shared
keys. To open a firewall or change the ports, see
[Network and firewalls](docs/macos/Worker_Fleet_Setup.md#network-and-firewalls).
Without multicast between the Macs, a coordinator can read worker addresses from a
file instead; see
[Networks without multicast](docs/macos/Worker_Fleet_Setup.md#networks-without-multicast).

## Create and Use SVPI Sidecars

Create a semantic `.svpi` sidecar from source media:

```bash
svp-builder interlace create \
  /path/to/video.mov \
  --out /path/to/video.svpi \
  --model-cache /path/to/models \
  --sherpa-lib /path/to/libsherpa-onnx-c-api.dylib
```

Inspect and validate the sidecar:

```bash
svp-builder interlace inspect /path/to/video.svpi

svp-builder interlace validate \
  /path/to/video.svpi \
  --media /path/to/video.mov
```

Extract source media and an `.svpi` sidecar from an existing `.svp` package:

```bash
svp-builder interlace extract \
  /path/to/video.svp \
  --out-dir /path/to/extracted
```

That command writes both the embedded source media and a matching `.svpi`.
Both are written only if the `.svpi` passes strict validation; otherwise the
command lists the validation errors, exits 1, and leaves any existing media
file and `.svpi` at those paths unchanged.

Recombine source media plus SVPI into a full `.svp`:

```bash
svp-builder interlace recombine \
  /path/to/video.mov \
  /path/to/video.svpi \
  --out /path/to/recombined.svp
```

If the recombined package fails strict validation (for example, one
recombined from a core-only SVPI, which has none of the Core sections), the
command prints the findings and exits 1; the package is left in place for
inspection.

Build a complete Embedded SVPI Transport directly through the normal build
command:

```bash
svp-builder build \
  /path/to/video.mov \
  --out /path/to/video-with-semantics.mov \
  --output-format embedded-svpi \
  --model-cache /path/to/svp-model-cache \
  --sherpa-lib /path/to/libsherpa-onnx-c-api.dylib
```

The same command accepts `--output-format svp` (the default) and
`--output-format svpi`. An SVPI or embedded SVPI build exits 1 if its SVPI, or
the package its sections come from, fails strict validation. It lists the
validation errors, leaves the destination unchanged, and keeps the recovery
journal. `--quiet` applies to every output format: with
`--progress json`, standard error holds only JSON progress lines and errors
by default. Developers can opt in to [timing logs](tools/README.md#progress-output---progress)
with `SVP_MEASURE=1`.

An embedded SVPI build checks its source and output before any analysis
(after any `--max-resolution` resize, on the video it will embed into): a
source that is not an ISO BMFF container family SVPI embedding supports, or an
`--out` whose suffix does not match the source's family (`.mp4`, `.mov`,
`.m4v`, or `.m4a`), is refused with exit status 2 and a message naming the
required suffix or the reason. Build a sidecar with `--output-format svpi` for
any other container.

Embed an existing SVPI, extract it exactly, or reconstruct the clean container:

```bash
svp-builder transport embed \
  /path/to/video.mov /path/to/video.svpi \
  --out /path/to/video-with-semantics.mov

svp-builder transport extract \
  /path/to/video-with-semantics.mov \
  --out /path/to/extracted.svpi

svp-builder transport strip \
  /path/to/video-with-semantics.mov \
  --out /path/to/clean.mov
```

Existing embeddings require `--replace-existing`; existing output paths
require explicit `--overwrite`. User-facing outputs must retain the suffix for
the structurally detected family: `.mp4`, `.mov`, `.m4v`, or `.m4a`. Embedded
and stripped outputs are written to a private hidden temporary file beside
`--out` and renamed into place; they take the permissions any new file gets
under your umask, the same as `.svp` and `.svpi` outputs.

Batch workflows are also available:

```bash
svp-builder interlace create-batch \
  /path/to/media-dir \
  --output-format svpi \
  --recursive

svp-builder interlace create-batch \
  /path/to/media-dir \
  --output-format embedded-svpi \
  --out-dir /path/to/semantic-media \
  --recursive

svp-builder interlace scan /path/to/media-dir --recursive
svp-builder interlace validate-batch /path/to/media-dir --recursive
svp-builder interlace complete-identity-batch /path/to/media-dir --recursive
```

Sidecar naming modes for `create-batch` are `visible`, `hidden`, and
`managed-dir`. They apply only to `--output-format svpi`. Embedded batch
output preserves source-relative filenames and container suffixes beneath the
required separate `--out-dir`. To intentionally replace every source in place,
omit `--out-dir` and pass explicit `--overwrite`; each item is written,
verified, and atomically published through the same transport writer used by
the one-file command. `--replace-mismatched` permits rebuilding a stale or
invalid artifact in a separate output directory but does not grant permission
to overwrite source media.

## Validate and Inspect

Validate an SVP, SVPI, or Embedded SVPI Transport:

```bash
svp-validator validate build/local-intro/intro.svp
svp-validator validate /path/to/video-with-semantics.mov --json
```

Emit machine-readable validation JSON:

```bash
svp-validator validate build/local-intro/intro.svp --json
```

Print a concise package summary:

```bash
svp-inspector inspect build/local-intro/intro.svp
svp-inspector inspect /path/to/video-with-semantics.mov --json
```

`svp-inspector` can inspect and query `.svpi` packages and Embedded SVPI
Transport files through the same bounded package reader. Embedded validation
compares a present SVPI full-file BLAKE3 binding with the logical clean
container bytes.

List package layers:

```bash
svp-inspector query build/local-intro/intro.svp --mode layers
svp-inspector query /path/to/video-with-semantics.mov --mode layers
```

Query transcript words:

```bash
svp-inspector query build/local-intro/intro.svp --mode words --text "serious"
```

Query OCR:

```bash
svp-inspector query build/local-intro/intro.svp --mode ocr
```

Query speakers:

```bash
svp-inspector query build/local-intro/intro.svp --mode speakers
```

Export every layer of a validated package to a plain directory of JSON, JSONL,
decoded binary payloads, and evidence files that any tool can read (format:
[`docs/svpi/Package_Export_v1.md`](docs/svpi/Package_Export_v1.md)):

```bash
svp-inspector export build/local-intro/intro.svp --out build/local-intro/export
svp-inspector export /path/to/video-with-semantics.mov --out ./export --overwrite
```

## Model Cache Notes

Full media builds depend on model bundles in the local model cache. Current
runtime paths include:

- Whisper Small English and Silero VAD GGML weights executed by whisper.cpp for
  ASR.
- An int8 wav2vec2 phoneme model and the English MFA dictionary for word times.
- PP-OCRv6 detector/recognizer ONNX bundles for visible text.
- RF-DETR Nano FP32 ONNX weights for visual entity proposals.
- YuNet and SFace ONNX weights for the optional face appearances.
- Depth and embedding model bundles.
- sherpa-onnx diarization model files for speaker diarization and speaker voice
  embeddings.

Model identity should be proven through manifests and hashes before a model is
trusted. Missing models should produce honest absence/blocker records rather
than fake observations.

## Active Implementation Focus

Current work should remain narrow, reviewable, and validator-backed. The next
important lanes are:

1. Deterministic entity and entity-track quality.
2. Relationship traversal and graph-health hardening over package output.
3. Mask, spatial-region, and spatial-relationship foundations.
4. Scene grouping beyond shot color: audio, speaker, and transcript continuity.
5. Transcript, OCR, color, vision, and embedding quality improvements.
6. Strict validator coverage for speaker, diarization, relationship, entity,
   model-bundle, SVPI, and package-hygiene rules.

Do not replace validator-backed package work with hand-assembled output. A
builder claim is complete only when the generated package is inspectable and
the validator passes.

## Related Repositories

The companion macOS support repository is
[`semanticvideo/svp-macos`](https://github.com/semanticvideo/svp-macos).

That project registers `.svp` with macOS, provides Quick Look previews, and
exposes package media through a MediaExtension reader. This repository remains
the spec, builder, validator, package, and query implementation.
