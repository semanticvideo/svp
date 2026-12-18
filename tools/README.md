# SVP Tools

This folder contains the reference CLIs for validating, inspecting, building,
querying, and interlacing SVP-family artifacts.

Historically the tools were built in this order:

1. svp-validator
2. svp-inspector
3. svp-builder

The validator remains the spine of the project. Builder output is not complete
until it is inspectable and validator-clean for the target artifact type.

## svp-bench

The [fast performance benchmark](svp-bench/README.md) records full builds,
re-executes affected tasks against the capture, and scores sealed scheduler
predictions against real builds. It supports a single Mac and eligible paired
workers. The benchmark is a developer tool with its own Python driver.

## svp-validator

Validates package structure, schemas, binary blocks, hashes, SQLite logical row streams, validation code usage, and equivalence behavior.

### Package equivalence (RC2 Sections 5.16 and 17.5)

```
svp-validator validate --equivalent <a.svp> <b.svp> [--json] [--ignore-build-metadata]
svp-validator validate --equivalent <a.svpi> <b.svpi> [--json] [--ignore-build-metadata]
```

Reports exactly one of `byte_identical`, `structurally_equivalent`,
`numerically_equivalent`, or `not_equivalent` under the Default Equivalence
Profile v1, with per-entry findings (rule, first differing record or field,
measured value and tolerance). Exit status is 0 for the three equivalent
classes and 1 for `not_equivalent`.

Wall-clock and build-host path fields (for example `manifest.json`
`created_utc`) are compared exactly by default. `--ignore-build-metadata`
normalizes only the fields in the comparator's build-metadata registry and
lists every normalized field in the report. Embedded SVPI transport
containers are not accepted; compare their extracted `.svpi` sidecars.

## svp-inspector

Human-readable and agent-readable package inspection CLI.

`svp-inspector` is the single command for package summaries, JSON dumps, and
semantic queries. The old separate `svp-reader` executable plan was folded into
library reader APIs plus this CLI to avoid splitting package debugging across
two commands.

### Dump package metadata

```
svp-inspector dump <package.svp> --section manifest
svp-inspector dump <package.svp> --section index_manifest
```

### Export every layer

```
svp-inspector export <package> --out <dir> [--overwrite]
```

Validates an `.svp`, `.svpi`, or Embedded SVPI Transport with the validator
library, then writes `export.json` plus every package layer under `layers/`:
JSONL records as declared (with resolved references appended under
`svp_export`), JSON documents and files byte for byte, and SVPB block streams
as a block table plus decoded little-endian payloads. Output is
deterministic and written atomically; an invalid or unsupported package writes
nothing. The format, exit codes, and schemas are in
[`docs/svpi/Package_Export_v1.md`](../docs/svpi/Package_Export_v1.md).

### Query modes

```
svp-inspector query <package.svp> --mode <mode> [options]
```

| Mode | Description |
|------|-------------|
| `layers` | List all package layers with record counts |
| `transcript` | Transcript summary (language, word/speaker counts) |
| `words` | Search words by text (`--text`, `--limit`) |
| `speakers` | List speakers with word counts |
| `ocr` | List OCR text observations (`--text`, `--limit`) |
| `colors` | List color observations (`--bucket`, `--min-coverage`, `--limit`) |
| `validation` | Show validation report status |
| `relationships` | List relationships with class breakdown (`--class`, `--limit`, `--json`) |
| `traverse` | Traverse relationship graph from a starting object (`--from`, `--depth`, `--direction`, `--class`, `--type`, `--limit`, `--json`) |

### Relationship traversal

```
svp-inspector query <pkg.svp> --mode traverse --from <object_id> \
  [--depth N] [--direction outgoing|incoming|both] \
  [--class support|semantic|unknown|all] [--type <relationship_type>] \
  [--limit N] [--json]
```

Builds an in-memory graph from `relationships/relationships.jsonl` and traverses
outward from the starting object. Nodes are annotated with compact summaries
from the package's object catalog (words, OCR observations, frames, speakers,
text regions, entities, crops, color observations, masks, depth, embeddings).

Unresolved endpoint IDs (referenced by relationships but not found in any
catalog layer) are reported in `missing_object_ids`.

### Relationship listing

```
svp-inspector query <pkg.svp> --mode relationships [--class support|semantic|unknown|all] [--limit N] [--json]
```

## svp-builder

Processes source media into SVP packages and SVPI sidecars.

### Build `.svp`

```
svp-builder build <source-media> --out <package.svp> [options]
```

Common options:

| Option | Description |
|--------|-------------|
| `--staging-dir <dir>` | Use a specific staging directory (preserved after build; default staging is removed on success) |
| `--model-cache <dir>` | Use local SVP model cache |
| `--ffmpeg <path>` | FFmpeg executable |
| `--ffprobe <path>` | ffprobe executable |
| `--sherpa-lib <path>` | sherpa-onnx C API library for diarization |
| `--stop-after <stage>` | Diagnostic partial-stage stop after `media-ingest`, `audio`, `vision-plan`, `foundation-color`, `foundation-ocr`, or `package` |
| `--ocr-performance <profile>` | OCR profile: `serial`, `background`, `conservative`, or `fast` (default: `background`) |
| `--allow-fallback-diarization` | When diarization cannot run, because sherpa-onnx, its model, or the model's voice extractor is missing or fails, build anyway with one fabricated speaker that the package marks as a fallback. Without it the build fails |
| `--force-single-speaker` | Intentionally skip diarization and declare one speaker. The speaker's voice embedding still needs sherpa-onnx and the diarization model; add `--voice-embeddings=off` to build without them |
| `--transcript-chunk-embeddings=<on\|off>` | Transcript chunk records and their embeddings (default `on`). `off` builds without them and records in the package that they were omitted by request. On the same commands as `--voice-embeddings`. See [Embeddings](../README.md#embeddings) |
| `--scene-embeddings=<on\|off>` | Scene transcript and scene visual embeddings (default `on`); otherwise as `--transcript-chunk-embeddings` |
| `--entity-crop-embeddings=<on\|off>` | Entity primary crop embeddings (default `on`); otherwise as `--transcript-chunk-embeddings` |
| `--voice-embeddings=<on\|off>` | Speaker voice embeddings (default `on`). `off` builds without them and records in the package that they were omitted by request. Also on `build-batch`, `interlace create`, and `interlace create-batch`. See [Speaker voice embeddings](../README.md#speaker-voice-embeddings) |
| `--face-capture=<on\|off>` | Face appearances with pictures of each face (default `off`). Also on `build-batch`, `interlace create`, and `interlace create-batch`. See [Face appearances](../README.md#face-appearances) |
| `--max-resolution <n>` | Build from the video resized so its displayed short side is `n` (at least 640) when it is longer; the resized video is written beside the output and the package describes it, never the source. Also on `interlace create`. See [Build at a lower resolution](../README.md#build-at-a-lower-resolution---max-resolution) |
| `--coordinators <macs\|all>` | While another `build --coordinators` on this Mac coordinates a video, hand this one to the first free listed Mac (or any paired Mac with `all`); it stays distributed over that Mac's workers and the output comes back to `--out`. See [One video at a time per coordinator](../README.md#one-video-at-a-time-per-coordinator-build---coordinators) |

### Progress output (`--progress`)

`build`, `build-batch`, and `interlace create`, `validate`, `extract`,
`recombine`, `create-batch`, `validate-batch`, `complete-identity`, and
`complete-identity-batch` report progress on stderr. `--progress auto` (the
default) draws a live display on a terminal and writes plain lines otherwise;
`plain` always writes lines; `json` writes one JSON object per line (JSONL);
`none` writes nothing. `--quiet` turns progress off unless `--progress json` is also given
explicitly, so `--progress json --quiet` leaves stderr to JSON progress and
errors.

Developer timing logs are off by default. To measure a build, start the
coordinator with `SVP_MEASURE=1 svp-builder build …`. For worker timings, set
`SVP_MEASURE=1` in each worker agent's environment before starting it. For a
launchd-managed agent, set it in the job's `EnvironmentVariables` and reload the
job. Job runtimes inherit the agent's environment. Timing lines start with
`SVP_MEASURE ` and go to stderr, including in quiet or JSON progress mode. On
launchd-managed workers they appear in the agent log.

`SVP_MEASURE_CAPACITY=1` logs calibration cache decisions on the coordinator
without enabling scheduler or payload measurements. The benchmark uses this
option to verify matching warm calibration during distributed scoring.

For a private diagnostic capture, also set `SVP_MEASURE_DIR` on the coordinator
to an existing absolute directory owned by the effective user. Use mode
0700. The writer rejects group or other permissions, extended ACLs, and a
symlink at the destination. This requires `SVP_MEASURE=1`. Captures
include source-derived material. Use a private volume outside staging and
the package for runs where capture disk use must be isolated from the build.
`SVP_MEASURE_MAX_BYTES` sets the aggregate capture budget per process in bytes
(256 MiB by default). A zero or invalid budget disables file capture.
Before each write the writer reserves that much free space beyond the
pending data. File capture stops when the disk budget, free space, or
process-wide 64 MiB diagnostic queue is exhausted. The queue also bounds
stderr timing writes. Each writer allows up to two seconds to drain at
completion. A closed diagnostic pipe or a capture error drops diagnostics
and allows the build to continue.
Each scheduler emits a `graph_open` identifier and a `graph_closed` receipt
with a BLAKE3 digest and record count. The file contains JSON lines for the
plan, attempts and verified results. Each result line is followed immediately
by its raw output payloads in the listed order and lengths. The terminal
record includes commit counts. Inline windows use the distributed window
codec and emit an `inline_window` receipt with the requested and decoded
timestamps. The `embeddings` stage emits `embedding_join` lines with the
seconds each phase took: `unit` per group of categories embedded together
(with its first `category`, its vector count in `rows`, and the seconds its
own work took, which can overlap another unit's), `producer` per category
checked (with `category` and its vector count in `rows`; the seconds the join
waited for and checked it), `writer` for committing every vector,
`model_hashes` for the model hash records, and `coverage_record` for the
coverage record. Discard a capture if any receipt, ordinal, byte or digest is
missing. A `capture-*` file becomes visible only once its data is complete.

Each JSON line is one event:

| Field | Present | Meaning |
|-------|---------|---------|
| `kind` | always | `stage_started`, `stage_progress`, `stage_completed`, `stage_failed`, `warning`, or `artifact_written` |
| `stage` | always | The stage id (below) |
| `stage_label` | always | The stage's display name; for people, not for matching |
| `message` | when not empty | Detail, such as a failure's reason or a count of workers |
| `current`, `total` | `stage_progress` | How far the stage has come, in `unit`; `total` can grow during a stage, so the fraction done can drop |
| `fraction` | `stage_progress` with `total` above 0 | `current / total` |
| `unit` | `stage_progress` | What `current` and `total` count: `bytes`, `frames`, `chunks`, `steps`, `items`, `windows`, or `workers` |
| `scope_id`, `scope_label` | events of one item of a batch | Which item (`build-batch`, `interlace create-batch`) the event belongs to |
| `t_ms` | always | Milliseconds since the command set up its progress output, on a steady clock |
| `seq` | always | 1, 2, 3, ... in the order events were written |
| `artifact_path` | `artifact_written` | The file just written |

`build` writes an `artifact_written` event for every file it leaves: the
`.svp` package (stage `package_write`), the SVPI sidecar (`svpi_write`), the
media with its SVPI embedded (`transport_embed`), and the resized video a
`--max-resolution` build leaves beside its output (`resize`, written once the
build has ended). Some files written along the way, such as the SVPI an
embedded build embeds, also get one; the run report's `outputs` (below) lists
only the files the build left.

Events are written in `seq` order with `t_ms` never decreasing, even when
stages run at the same time, so several stages can be open at once. A
`stage_completed` or `stage_failed` closes the `stage_started` of the same
stage (and `scope_id`). A stage can run more than once in a build
(`validate` runs twice in a `.svp` build, and `coordinator_calibration` once
per task type measured), and not every build emits every stage.

| Stage id | What it covers |
|----------|----------------|
| `model_cache_preflight` | Verifying the authoritative model cache before builds that schedule model-backed work, including resumed builds |
| `media_probe` | Reading the source's container and streams. Emits a `warning` for each audio stream FFmpeg has no decoder for; the stage does not complete when it has none for any of them, or when that cannot be determined |
| `source_fingerprint` | Hashing the whole source for the recovery journal; `stage_progress` counts `bytes` (`current` hashed of `total`): one at the start, then at most one per half second while hashing, and a last one at the end |
| `resize` | `--max-resolution`: writing the resized video the build describes |
| `worker_preparation` | `--distributed`: planning distributed work after `source_fingerprint` and preparing workers before `worker_supply`, including this Mac's runtime, the fleet's joinable pairings, and the model bundles. Completes with the number of workers to supply when fleet preparation runs. If workers cannot be prepared, the stage fails and the build runs on this Mac alone unless `--require-workers` fails it |
| `worker_supply` | `--distributed`: sending paired workers the source (see [Worker Macs](#worker-macs-macos)) |
| `worker_calibration` | `--distributed`: workers being measured once their runtime and models are available. It can overlap source supply and build work (see [Worker Macs](#worker-macs-macos)) |
| `coordinator_calibration` | `--distributed`: this Mac measuring its own capacity for one task type, named in `message`. Opened only while a measurement runs: when this Mac has a current measurement it is not emitted. It can overlap `worker_supply` and `worker_calibration`. `diarize.window` is the exception: it is measured during the build's diarization work, not in this stage |
| `audio_extract` | Extracting the analysis audio |
| `asr` | Speech recognition |
| `diarization` | Speaker diarization |
| `vision_plan` | Planning the vision stages' work |
| `color` | Decoding the sampled frames and writing the frames, shots, scenes and color observations they show. When sampling reads no frame (ffmpeg missing, duration unknown, a video that does not decode, or one with no frame at or after any sampled time) the stage fails, with the cause, and so does the build: none of these is ever invented |
| `ocr` | Text recognition on frames |
| `ocr_evidence_crops` | Writing the image crops OCR evidence points to. Independent crops at the same timestamp share a decode, and progress counts crops |
| `depth` | Depth observations |
| `text_embeddings` | Preparing the embedding models and embedding recognized text and shot keyframes. Writes nothing into the package; the vectors go to `embeddings` |
| `visual_tracking` | Tracking objects across frames, and finding faces with `--face-capture=on` |
| `entities` | Building entities |
| `embeddings` | Embedding the transcript's chunks, the scenes, and each entity's primary crop once both lanes have finished, then committing them with the visible text, shot keyframe, and speaker voice vectors the lanes prepared: every required source must have its vector, or the build fails (a missing model runtime, a failed decode and a missing vector all count; a category with no sources does not). Writes the embedding files, `provenance/model_hashes.jsonl` (one record per committed model bundle, taken from the cached bundle and the model lock) and `provenance/embedding_coverage.json`, sets the embedding references on their owning records, writes `transcript/chunks.jsonl` (one record per transcript chunk with the reference to its embedding; empty when the transcript has no words or is blocked, and not written when transcript chunk embeddings are off), and adds one processor record to `provenance/processors.jsonl` for each of the three kinds it embeds itself, unless that kind is off: `proc_transcript_chunk_embedding_0001`, `proc_scene_embedding_0001`, and `proc_entity_primary_crop_embedding_0001`. RC2 fixes no IDs for them, so the validator checks these records only when they are present. The scene record's `empty_transcript_window_scene_ids` lists the scenes in which a completed transcript has no words; it is left out when the transcript is blocked. RC2 requires provenance to record empty windows but does not fix how, so this ID and field are this builder's own: the validator compares the list with the transcript only when they are present. When the stage fails, it leaves none of its own files behind and puts the records it shares with earlier stages back as they were |
| `relationships` | Building relationships. Links from each embedding to its source are numbered after every other relationship |
| `index` | Writing the package index. A failed index fails the build |
| `package_write` | Writing the private `.svp` draft before validation |
| `validate` | Validating the package or SVPI written. A draft that fails validation is never published: an existing package or SVPI at the destination is left unchanged, and the build ends with the validator's exit code |
| `validation_report` | Storing the validation report for the final package |
| `repackage` | Adding the report and atomically publishing the `.svp`. A resume that already completed validation writes from verified staging |
| `media_binding` | SVPI: binding the sidecar to its media, or checking that binding |
| `svpi_write` | SVPI: writing the sidecar |
| `transport_embed` | Embedded SVPI: checking the SVPI and its binding to the container again, then embedding it |
| `embedded_validate` | Embedded SVPI: validating the media with the embedded SVPI |
| `extract` | `interlace extract`: taking the media and SVPI out of a package |
| `recombine` | `interlace recombine`: making a package from media and its SVPI |
| `batch_scan` | `interlace` batch commands: finding the files to process |
| `batch_item` | `interlace` batch commands: one file |
| `identity` | `interlace complete-identity`: completing an SVPI's pending full-file BLAKE3 identity |
| `timeline`, `visual_embeddings` | In the catalog, not emitted by this version |

### Run report (`--run-report`)

`build --run-report <path>`, `interlace create --run-report <path>`, and
`build-batch --run-report` (one `<output>.run-report.json` per video) write
one JSON object when the command ends, also when it fails (and when it
unwinds on an error, with `exit_code` null). It does not depend on
`--quiet` or `--progress`. When `--coordinators` hands a build to another
Mac that builds it, the report is the one that Mac wrote, about itself and
its workers.

`schema` is `svp.builder.run_report` and `schema_version` is 1. Fields are
only ever added within a version; one that changes meaning or is removed
bumps the version.

| Field | Meaning |
|-------|---------|
| `command` | `build` or `interlace create` |
| `status`, `exit_code` | `succeeded` when the exit code is 0, else `failed` |
| `clock`, `cpu_scope` | What the times and CPU figures below are measured on |
| `total_wall_ms`, `event_count` | The command's wall time and how many progress events it wrote |
| `unmatched_terminal_events` | Stage ends that had no open start (0 in a healthy run) |
| `stages[]` | One entry per stage id, in order of first start: `stage`, `stage_label`, `occurrence_count`, `wall_ms_sum`, and `spans[]` (`start_t_ms`, `end_t_ms`, `wall_ms`, `end`: `completed`, `failed`, or `unfinished`, `scope_id` for a batch item, and `cpu` with `peak_rss_bytes_at_end`). A span still open when the command ended ends at `total_wall_ms` |
| `process` | This process's CPU time (its own and its finished children's, such as ffmpeg) and peak memory |
| `thread_plan`, `runtime_tools` | The thread counts the build ran with and where ffmpeg, ffprobe, and sherpa-onnx came from, when the build got that far |
| `workers[]` | The Macs the build considered (below) |
| `outputs[]` | `build` only: the files it left (below) |

`workers[]` has one entry for this Mac, first, and one for each paired worker
a `--distributed` build considered, in pairing id order. A build that is not
distributed, or has no paired worker, lists this Mac alone.

| Field | Meaning |
|-------|---------|
| `this_mac` | `true` for the Mac that ran the command |
| `pairing_id` | The worker's pairing id; null for this Mac |
| `address` | Where this Mac reached the worker (`host:port`); null for this Mac and for a worker it never reached |
| `outcome` | `used`: ready for the build's tasks (this Mac always is). `not_ready`: it could not be reached, refused the session, was not calibrated, or the build was cancelled or failed before it was ready. `cut_off`: supply stalled (see the stall limits above), or all its assigned executors were quarantined. `over_cap`: never prepared because ready workers filled `--max-workers` |
| `outcome_detail` | For people, not for matching: what the build reported about it (a `used` worker's route, transfer, and calibration; why it was not ready or cut off); null when there is nothing |
| `tasks_committed`, `tasks_by_type` | Tasks whose result the build kept from this Mac, in total and by task type (for example `ocr.frame_batch` or `asr.chunk_batch`; on this Mac also each whole stage's task). Tasks a `--resume` restored from the journal are not counted |
| `failed_attempts` | Attempts that failed, expired, or ran past their deadline, including permanent failures that end the build |
| `declined_leases` | Leases its admission turned away (for example, for memory or shared slots); on this Mac, tasks its slots put off for memory. A subsequent attempt can use the same Mac after backoff |
| `busy_ms` | Time from lease to end, summed across attempts. An outstanding lease counts through the report snapshot |
| `bytes_received` | Bytes this Mac sent the worker directly for the build: the runtime, model bundles, the source, and files the build's tasks read (capacity measurements are not counted) |
| `bytes_relayed` | Source bytes the worker received from another worker through the source relay |
| `runtime_pushed` | Whether this Mac sent it its runtime |
| `model_bundles_pushed[]` | The model bundles this Mac sent it |

`outputs[]` lists each file the build wrote that is there when it ends, each
with an `artifact_written` event: `path` (resolved absolute path), `bytes`, and `role`:
`package` (the `.svp`), `svpi` (the sidecar), `embedded` (the media with its
SVPI embedded), or `resized_media` (the `--max-resolution` video left beside
the output: beside an SVPI after success, and after a failed build for
`--resume`). A file that was already there and that this build did not
write is not listed, nor are the recovery journal and the run report
itself. The builder foundation JSON of `--verbose` or of `--stop-after`
before `package` is not listed.

### SVPI interlace commands

SVPI is the sidecar/interlace format for semantic observations bound to source
media. It keeps the original media outside the sidecar while preserving
semantic records, indexes, provenance, and media identity binding.

```
svp-builder interlace create <source-media> --out <sidecar.svpi> [options]
```

Creates a semantic `.svpi` sidecar. By default this runs the semantic build
pipeline and writes the generated observations into the sidecar. Use
`--core-only-diagnostic` only when intentionally creating a diagnostic
core-only sidecar.

```
svp-builder interlace inspect <sidecar.svpi> [--json]
```

Shows SVPI manifest, binding, identity, index/provenance presence, section
states, and recombination readiness.

```
svp-builder interlace validate <sidecar.svpi> [--media <source-media>] [--json]
```

Validates SVPI structure. When `--media` is supplied, also verifies that the
candidate media satisfies the sidecar's media binding.
The media metadata checks use `--ffprobe <path>` when supplied, then
`SVP_FFPROBE`, the installed runtime bundle, or `ffprobe` on `PATH`.

```
svp-builder interlace extract <package.svp> --out-dir <dir>
```

Extracts both the embedded source media and a matching `.svpi` sidecar from a
full `.svp` package. When the sidecar fails strict validation, neither file is
written: the command lists the validation errors and leaves an existing media
file and `.svpi` unchanged.

```
svp-builder interlace recombine <source-media> <sidecar.svpi> --out <package.svp>
```

Verifies binding and recombines source media plus SVPI observations into a full
`.svp` package.

```
svp-builder interlace create-batch <media-dir> [--recursive] [--sidecar-visibility visible|hidden|managed-dir]
svp-builder interlace scan <media-dir> [--recursive] [--json]
svp-builder interlace validate-batch <media-dir> [--recursive] [--json]
svp-builder interlace complete-identity <sidecar.svpi> --media <source-media>
svp-builder interlace complete-identity-batch <media-dir> [--recursive] [--json]
```

`complete-identity` replaces the sidecar only with a rewrite that passes strict
validation; otherwise it lists the validation errors and leaves the sidecar
unchanged.

Batch create skips already-valid bound sidecars by default. Use
`--replace-mismatched` only when intentionally replacing sidecars that fail
binding verification.

### SVPI media hygiene

SVPI sidecars must not contain primary media or replayable source-derived media.
The writer filters forbidden entries and the validator rejects bad sidecars.

Forbidden examples:

```
media/original/
media/audio/original_stream_000.flac
media/audio/analysis_mono_16k.wav
evidence/audio_clip.wav
media/derived/proxy_video.mp4
```

Allowed examples:

```
media/audio/waveform.jsonl
media/audio/audio_absence.json
transcript/words.jsonl
transcript/speaker_segments.jsonl
text/evidence_crops/*.jpg
media_binding.json
```

### Worker Macs (macOS)

Pair another Apple Silicon Mac running the same macOS version as a worker for
distributed builds. Pairing uses the system `ssh` once (keys or a password
typed into ssh itself; SVP never handles passwords):

```
svp-builder workers pair <user>@<host> [--system-service] [--models all|none|<ids>] [--dry-run]
svp-builder workers list [--json]
svp-builder workers status [<pairing-id>|<user>@<host>] [--json]
svp-builder workers sync <pairing-id>|<user>@<host> [--models all|none|<ids>]
svp-builder workers unpair <pairing-id>|<user>@<host> [--forget]
```

`pair` checks arm64, the macOS product version, and free disk; copies this
Mac's runtime (svp-builder plus its runtime bundle when one is installed,
otherwise svp-builder and the ONNX Runtime library it links) and has the
worker verify every file's BLAKE3;
writes a 256-bit pairing secret on both Macs (0600); and installs a launchd
job that only accepts connections. The default is a LaunchAgent for the
worker's user (`~/Library/Application Support/SVP/Worker`); with
`--system-service` it is a LaunchDaemon that runs as that user without anyone
logged in (`/Library/Application Support/SVP/Worker`, installed with `sudo`).
A worker serves all of its pairings on one TLS listener with one Bonjour
instance of its own (named after the Mac, advertising its worker id), however
many coordinators it is paired with; each session proves its pairing in HELLO,
bound to its TLS connection, and a HELLO that proves none is refused, so a
coordinator older than that proof is updated before it uses the worker.
Coordinators find a worker by that worker id (learned from the worker's first
answer and kept with the pairing), never by address; for coordinators that predate worker ids the worker also advertises
one small instance per pairing, named after the pairing id, on the same port.
A pairing added or removed while the worker runs (fleet join, `pair`,
`unpair`) is served at once, without a restart, and a Bonjour registration
that is slow or fails is retried in the background (1 s, doubling up to once
a minute) while the worker keeps serving. `unpair`
removes the job, runtimes, models, cache, and the secret on both Macs.
`--dry-run` writes the plist and scripts locally, lints them, and changes
nothing on the worker.

The job always runs `<root>/current/bin/svp-builder worker serve --root
<root>`, where `<root>/current` is a symlink owned by the worker's user with
the relative target `runtimes/<runtime-id-hex>`. Workers update themselves:
when a coordinator pushes a runtime that is newer than the one the service
runs (by its release stamp, the UTC second `cmake --install` wrote into the
runtime's `libexec/svp/runtime/release.json`; ties go to the larger runtime
id), the service waits until no
session is live, verifies it, test-starts it (`worker verify-runtime`),
swaps `current`, and exits with status 75 (`EX_TEMPFAIL`) so launchd starts it
again on the new runtime. A runtime that fails its test-start is not adopted
and the reason is logged in `<root>/logs/agent.log`; the service never moves
to an older or unstamped runtime, and old runtimes are not deleted.
Coordinators on older runtimes keep working with an updated worker while
their protocol major version matches. A worker's HELLO_ACK reports the runtime its service has
committed to switch to, whoever installed it, so every coordinator (`workers
sync`, `workers fleet pair`, calibration, `build --distributed` preparation
and task sessions, and the whole-video jobs of `build-batch` and `interlace
create-batch` with `--coordinators`) waits for that worker to answer on the
new runtime before its next session (bounded by the time the switch can take
for that runtime's size), instead of dropping a worker that is restarting.

Without multicast, `svp-builder --peers-file <path>` finds workers in a file
instead of with Bonjour; see
[Networks without multicast](../docs/macos/Worker_Fleet_Setup.md#networks-without-multicast).

Fleets pair new Macs without SSH and without a coordinator key on them:

```
svp-builder workers fleet init                    # first coordinator: create the fleet secret
svp-builder workers fleet token                   # a worker token (valid 7 days; --valid-days <n>, at most 90)
svp-builder workers fleet token --coordinator     # the fleet secret, for another coordinator
svp-builder workers fleet join -                  # on another coordinator: paste that token
svp-builder workers fleet pair [--models ...]     # pair, supply, and calibrate every joinable worker
svp-builder worker install --join -               # on a new worker Mac: paste a worker token
svp-builder worker records --root <root> --address <ip>  # on a worker: the lines for a peers file
```

`worker records` prints, as the worker's user, what the service at `--root` advertises on Bonjour, one
[peers-file](../docs/macos/Worker_Fleet_Setup.md#networks-without-multicast) line per record, led by
`--address`. It writes nothing and prints no key. Pass the `--port` and `--join-port` the service runs with.

`worker install --join` runs on the new Mac itself; its administrator
password is asked once, by `sudo`, to install the LaunchDaemon with the
runtime that svp-builder belongs to (`/Library/Application Support/SVP/Worker`,
owned by that user). The Mac then advertises itself to its fleet over
Bonjour. Every coordinator holding the fleet secret pairs it on
`workers fleet pair` or before its next `build --distributed`. The pairing
runs over the SVP transport: P-256 ECDH and a transcript signed with the
fleet's key, so only a coordinator that holds the fleet secret can pair a
worker, and nobody who watches the network learns the resulting key. A
worker token cannot pair Macs or pose as a coordinator. Each worker also
holds its own key, created once at install, and its join id is derived from
it, so no other Mac can answer for that worker or obtain its fleet
membership. A worker that holds no member key while it is already paired
(for example one installed before worker keys existed, which moves to a
key-bound join id and drops the old id's key) is issued its member key by
any coordinator of the fleet over the pairing it already has, on `workers
fleet pair` or before a `build --distributed`, even after its token expired. After a worker's
first pairing it stays pairable by every coordinator of the fleet, even
once its token has expired. Fleet secrets live in
`~/Library/Application Support/SVP/Fleet/fleet.json` (0600). Tokens read
from stdin with `-` stay out of shell history. `workers unpair` cannot reach
a worker paired through its fleet; `--forget` removes this Mac's record.

`pair`, `sync`, and `fleet pair` also measure capacity on this Mac and on the
worker, for every kind of work a default distributed build sends: OCR, each
kind of vision work (evidence crops, text and keyframe embeddings, depth;
entity crop embeddings run the keyframes' model the same way and use their
measurement), tracking windows at the default tracking quality, and ASR
chunks and diarization windows (on a half-minute speech recording that ships
with SVP in `share/svp/calibration`): a short synthetic slice runs at
1, 2, ... concurrent tasks until another slot adds less than 10% throughput
(or memory and CPUs admit no more). The results are kept beside the pairings
(`.../SVP/Calibration/`) and measured again whenever the runtime, macOS,
hardware, thread counts, decoder build, or model bundles change; a
distributed build on the same runtime and conditions finds every record
current and measures nothing (one at another tracking quality measures that
quality once). A stage's summary on stderr names each worker that declined
leases (for memory, memory pressure, or shared slots), how many, and the last
reason, so work that stayed on this Mac is never unexplained. It names this
Mac's own slots too when they put tasks off for memory (below).

Distributed builds:

```
svp-builder build <source> --out <out.svp> --distributed [--require-workers <n>] [--max-workers <n>]
```

`--distributed` runs the OCR stage's frame batches and the visual tracking
stage's windows (one task per tracking window) on this Mac and on every
ready paired worker. It also spreads evidence crops, text embeddings,
shot-keyframe embeddings, entity crop embeddings, depth, ASR chunks, and
diarization windows within their respective stages. This Mac folds tracking
windows in order and writes the cross-window identities, IDs, masks, and entity files. Ready workers
can start tracking windows while the coordinator reads text. Local tracking
windows follow the coordinator's vision-stage order, and serial builds or
resumes with stage-ordered journals retain their earlier dependency order.
The coordinator reaches paired
workers while the build runs, checks macOS and the thread plan, and supplies
the runtime, model bundles, and source media they lack. In an uncapped fleet,
a calibrated worker can take ASR, diarization, and text-embedding tasks with
their own inputs while its video copy is in flight. Text-embedding tasks name
the text embedding contract (`nomic_text_v1_5_search_v1`) and the producer of
their texts, so a worker embeds under the same contract as this Mac and each
producer's tasks keep their own IDs. Video tasks and all
worker tasks under `--max-workers` wait for the worker's verified copy.
Each Mac runs as many
tasks of each kind at once as its calibration found worthwhile (tracking is
measured on a short synthetic window with the build's tracking options, once
per tracking quality). A text-embedding task can need more memory than
calibration allowed for, when one of its texts is far longer than an ordinary
transcript chunk. An entity crop task always does: besides the model the
calibration ran, it decodes the source's frames, one window at a time, and its
estimate grows with the frame size. This Mac starts such a task only when it
fits beside the tasks its slots are running, and while one runs, starts other
tasks only when they fit beside it, so ordinary tasks can wait in those cases. With nothing
running on its slots this Mac starts any task, whatever it needs, so none
waits forever. A task this Mac puts off can run on a worker instead; otherwise it
is offered here again as tasks end, and may run after its stage's other tasks,
whose slots on this Mac are about one fewer while it waits. When at least as
many such tasks wait at the front of a stage's queue as it has free slots
here, the stage's ordinary tasks wait too, until another stage's task ends; a
stage with one slot then does nothing on this Mac in the meantime. Putting a
task off uses none of its retries and changes no output. Builds without such a task are
not affected. The scheduler prefers eligible idle Macs when
assigning tasks, with the existing executor order resolving ties. The initial
transcript batches follow this Mac's measured seconds per chunk and the
existing byte limits. The planner compares smaller batches using each ready
Mac's measured slots, startup cost, repeat batch overhead, and per-chunk cost.
It increases the remote startup estimate when the build supplies more audio
bytes than the calibration did. If the provider lacks usable worker timings
or no split improves the estimate, the planner keeps the initial batches.
The estimate works with the ready fleet at planning time. It uses the total
size of the distinct WAV inputs that a remote ASR session would receive.
Workers only compute: IDs, files, and blocks are written on this
Mac in the local build's order, and any item or tracking window a worker
could not compute cleanly is computed again on this Mac, so a package
records only failures a local build would. A build without `--distributed`
runs tracking as one stage, exactly as before. Workers decode with the
coordinator's ffmpeg build only (a different `ffmpeg -version` is refused).
A worker that cannot be reached is reported and skipped. `--require-workers`
checks for the requested number eligible for tasks before starting the graph.
The package and SVPI write stages wait for worker preparation to finish and
check that minimum again before writing. Candidate workers can be included
in dispatch while preparation is ongoing. Their executors grant leases only
for task types the worker is ready to run. Batches from a
worker lost mid-build can run elsewhere. `--resume --distributed` continues
from the journal. Output does not depend on which or how many Macs ran a build.
Without `--distributed` nothing above is loaded and no socket is opened.
Run the coordinator from Terminal or an SSH session in the foreground: a
process detached from them is subject to Local Network privacy and cannot
reach workers.

While the workers are supplied, the build reports a `worker_supply` stage
("Worker Supply") through `--progress`, like any other stage. Its
`stage_progress` lines count `"bytes"`: `current` is the source bytes each
worker has received so far, from this Mac or by relay from another worker,
across the workers (a worker that already holds the source, or whose
supply fails, counts in full once its supply ends), and `total` is the source
size times the number of workers. The stage completes once every worker's
supply has ended, and fails when none was supplied or the build was
cancelled or failed. With `--max-workers` (below), the total counts the workers
started: a worker that replaces one not ready adds its share when it starts
(the total grows, so the percentage done can drop), and pairings never
started are not counted. Until `n` workers have been supplied, the stage
stays open while a replacement may still start; once `n` have been, it
closes when the last supply ends, as without a cap. A replacement that
starts after the stage has closed (one taking the place of a supplied
worker that later turned out not to be ready) is not reported. The stage
appears only in a distributed build with paired workers to supply, and
carries counts only, never a worker's name or address.

The build reports worker calibration in `worker_calibration` ("Worker
Calibration"). A worker on the current runtime can start calibration as
soon as its models are available. A worker that needs a runtime update
restarts after supply before calibration. A worker with a current saved
measurement passes through at once. The stage starts at the first worker's
calibration and can overlap `worker_supply` and build tasks. Its `stage_progress` lines
count `"workers"`: `current` is the workers whose preparation has ended and
`total` the workers that have reached this stage so far (the total grows as
more workers are supplied, so the percentage done can drop). It completes once no worker
will start any more and every worker counted has ended, saying how many are
ready, and fails when none is or the build was cancelled or failed. Like
`worker_supply`, it carries counts only.

Before `worker_supply`, a distributed build reports a `worker_preparation`
stage while it plans distributed work and prepares workers (this Mac's
runtime, the fleet's joinable pairings, and the model bundles), including
builds with no workers to supply. This Mac measures its own capacity
alongside the workers' preparation; each task type it measures there is a
`coordinator_calibration` stage naming the type, and a type with a current
measurement reports nothing. See [Progress output](#progress-output---progress).

`--max-workers <n>` (or `SVP_MAX_WORKERS`) caps how many paired workers the
build supplies and uses. Workers are prepared in pairing id order, at most
`n` at a time; one that turns out not to be ready (it cannot be reached, or
refuses the session) is replaced by the next pairing, until `n` are ready or
none is left. A pairing never started gets no build session and no source
copy; one that fails part way through its copy has cost that partial copy.
Offline Macs are tried one after another within a slot, so several early in
pairing order can each delay the next candidate's preparation. Without a cap
the coordinator tries them all at once.
The workers used first share one copy of the source: a source relay passes it
from worker to worker (see below), so this Mac's link carries it once. A
worker that replaces one not ready is sent its own copy. The default, 0, uses
every paired worker. It only caps a build that
`--distributed` or `--require-workers` makes distributed; on its own it
changes nothing, and `SVP_MAX_WORKERS` is read only by a distributed build (a
value that is not a whole number is a usage error there). A
`--require-workers` above it is refused. A `--max-resolution` resize encodes
its pieces on at most `n` Macs at a time the same way. It applies to this
Mac's builds: a video another Mac coordinates (`--coordinators`) uses all of
that Mac's workers, since the cap is not sent with the video.

The source relay: once the workers started first have their runtime and
models, those that lack the source and speak worker protocol 1.3 or later
form a chain in pairing id order. This Mac sends the source to the first;
workers can forward one verified chunk while receiving the next. Every
worker verifies each chunk and the whole source before using it. Each hop uses a one-time key this build makes and sends only over
its own sessions to the two workers of that hop; the connection it opens can
only pass that source, never start a session or run a task. Whatever the relay does not deliver (a worker that
cannot reach the next, a link that breaks part way, an older worker) is
sent by this Mac directly, as without a relay, so the output never depends
on it. The build log names the chain once, and each worker's line says what
it received by relay or why it was sent directly.

A worker that stops moving while its connection stays open (a hung process,
which the Mac still answers for) holds nothing up for good. A relay hop
where no chunk arrives, or the next worker takes none or does not confirm
the source, for a minute ends, and the workers after it are sent their
copies directly; when it is the next worker that stopped, the hops before it
may end the same way. A worker that takes nothing from this Mac and sends no
answer for two minutes is cut off and left out of the build, like one that
cannot be reached. A worker's own work, such as verifying and storing a
finished source or installing a runtime or model, grows with the data, so
the worker reports twice a second that it is still at it, and is cut off
only when those reports stop for two minutes. Workers from before these
reports are not timed at that work.
