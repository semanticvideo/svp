# SVP fast performance benchmark

Capture a baseline once, apply a change, rerun the affected SVP tasks against
the capture and forecast whole-build wall time with the production scheduler.
The capture replaces a second execution of the old builder. A separate command
scores the sealed forecast against a real candidate build.

## Setup

Use an Apple Silicon Mac and a CMake build configured with the repository's
Unix Makefiles preset and static `svp-exec` (`BUILD_SHARED_LIBS=OFF`, the preset
default). Release builds are recommended for performance work.
Install Python 3.12 or newer for the benchmark driver. Configure your usual
SVP model cache and runtime tools so a default `svp-builder build` can finish.
The driver uses the configured build directory and compiles the builder,
validator and benchmark helpers through their CMake targets. Incremental
compilation is handled by CMake. The benchmark is a developer tool and is
independent of the installed `svp build` command.

```sh
cmake --preset macos-arm64-release
```

Create a private JSON manifest that maps case names to video file paths.
Relative paths are resolved from the manifest's directory. Keep the manifest,
videos, captures and result directories outside tracked repository paths.

```json
{
  "short": "videos/short-example.mp4",
  "long": "videos/long-example.mp4"
}
```

The examples below use the same checkout, build, scratch and manifest across
steps. Set `BENCH_DIR` to a private directory with room for captures and rerun
payloads. Set `BENCH_MANIFEST` to the manifest path.

```sh
bench() {
  output=$1
  shift
  python3 -B tools/svp-bench/svp-bench.py \
    --checkout . --build build/macos-arm64-release \
    --output "$BENCH_DIR/$output" --scratch "$BENCH_DIR/scratch" \
    --manifest "$BENCH_MANIFEST" "$@"
}
```

Use a fresh output directory for every invocation. The benchmark retains
artifacts and logs for inspection. Keep the capture and its scratch directory
at the original paths while benchmarking. Some stage products contain absolute
paths which must be reproduced for literal comparison. Run on an idle Mac.
`--jobs N` before the subcommand sets CMake's parallel compilation limit.

## Capture once

Start with the production source you want to use as the baseline, then run:

```sh
bench baseline capture
```

The driver runs a fresh, default build per video with
`SVP_MEASURE=1` and `SVP_MEASURE_DIR` set. It reconciles each scheduler start
with a sealed trace, including graphs whose trace file failed to open.
It verifies native trace framing,
sequence, terminal counts, BLAKE3 commitments and inline tracking windows.
It runs strict package validation and measures decoder behavior at EOF on the
primary video stream when the tracking cadence exercises that boundary.
It replays the recorded graphs once, then seals the production source, linked
task entries, binaries, input and evidence hashes with that replay.

Use `capture --distributed` to predict a build with the builder's usual
distributed execution enabled. Warm the fleet with a normal distributed build
before capturing. Set `WARMUP_VIDEO` to a separate input that exercises the
same capacity profiles, then run the baseline builder.

```sh
build/macos-arm64-release/tools/svp-builder/svp-builder build --fresh --distributed \
  --out "$BENCH_DIR/warmup.svp" "$WARMUP_VIDEO"
bench baseline capture --distributed
```

A cold capture records the cache misses for diagnosis.
`check` requires a warm capture and stops before sealing if any calibration
ran. After sealing a forecast for a different runtime, warm it on the separate
input before scoring. Use the same fleet, models, and settings for both builds.
`--workers` on `check` is independent of capture mode.

SVP controls the default aggregate capture size per video. If a trace is
incomplete, use `--capture-bytes BYTES` before the subcommand to set
`SVP_MEASURE_MAX_BYTES`. The capture also needs space for the packages and
retains the builder's own free-space reserve. An incomplete or unsealed stream
fails the capture. The same budget option applies to inline tracking reruns.
Captures without scheduler-start evidence need to be recorded again.

## Check a change

Apply the candidate source change to the same checkout, then run:

```sh
bench change check --baseline "$BENCH_DIR/baseline"
```

The driver relinks the changed source and compares dead-stripped reachability
probes for the registered scheduler, planners and task entry points. It
re-executes the affected handlers from their committed inputs and compares every
rerun payload byte. It replays the real scheduler with the captured graph,
executor order, readiness, observed capacity, refusal events, and verified
task results. Lease expiry and deadlines are handled by the production retry
policy. Nested scheduler changes are priced in their owning stage. The
difference between baseline and candidate replay wall time is applied to the
recorded whole-build wall time.

For reruns on other Macs, add `--workers`:

```sh
bench change-workers check --baseline "$BENCH_DIR/baseline" --workers
```

The driver asks `svp-builder workers list --json` to discover paired workers.
The builder's existing preferences, peers file and pairing routes govern
discovery. Use `--worker-builder PATH` if discovery needs your installed and
paired builder. SSH connects to the numeric address reported by discovery.
The saved SSH target supplies the login and known-hosts identity, so a stale
saved address can still identify the worker's existing SSH key. Eligible
workers need the same macOS build, batch-mode SSH with a trusted host key,
compatible decoders, and any model bundles required by the assigned task.
The driver reads available cores and memory, skips busy or unavailable Macs,
and assigns eligible leaf work by the committed resource estimate and live
capacity. Before a remote batch starts timing, it reserves the Mac with a
system-wide advisory lock. A concurrent batch fails admission. On interruption,
the worker supervisor stops and waits for the helper's process group before
releasing the reservation and removing the remote scratch directory.
Remote files are isolated in a temporary directory. Use `--remote-scratch PATH` for an existing writable
directory on all discovered Macs. The check uses existing worker assets and
does not deploy or restart worker services. Stage wrappers stay on the
coordinator because some outputs commit real paths or staging state. Remote
diarization requires a Sherpa library that matches the captured library and
the identity pinned in the task spec. Pricing a remote
holdout needs a candidate task of the same type that fits on the coordinator
for calibration.
For a captured result, the changed task runs on the Mac that recorded its
compute time. The forecast uses the resulting same-Mac delta. If that executor
is unavailable, the check reports it. A holdout instead prices work using only
the candidate measurements. One Mac can execute the entire check against a
one-Mac capture.

## New task types

To test a task as if a result had never been recorded, omit it from candidate
execution inputs with `--withhold TASK_TYPE`. The candidate runs it from
verified prerequisites and provides its own bytes and service time to replay.
The reference result is compared after the forecast is sealed. For example:

```sh
bench withheld check --baseline "$BENCH_DIR/baseline" --withhold frames.canonical
```

The production stage planner can introduce a newly registered whole-stage
handler while checking a change. The handler needs the usual stage scope and
results contract, and its dependencies must be available from the capture or
candidate. A withheld producer runs before a leaf that needs its bytes. The
leaf uses the candidate asset when it matches the captured input reference.
A new digest requires a matching candidate leaf plan. A genuinely new task has no individual reference bytes. Reused
results must keep their committed identity, and the scored package is compared
with the baseline. A new leaf execution protocol, a changed leaf partition
without a matching captured input, or removal of captured tasks requires an
adapter or a fresh capture. The check fails when it cannot reconstruct the
candidate inputs. Held-out tasks use candidate service prices for each
priced executor. Recorded worker lanes without candidate prices are listed
and excluded from that task.

## Score and read results

```sh
bench real score --check "$BENCH_DIR/change"
```

Use `--case NAME` to score a subset. The score command verifies the prediction,
baseline, candidate binaries, sources and evidence before it starts any real
build. It times the candidate without scheduler or payload tracing, repeats
strict validation and decoder EOF checks, and compares the package against
the capture. Distributed scoring logs calibration cache decisions and
requires warm hits for the same task, worker, hardware, workload, model, and
slot profiles. Each runtime must have its own valid cache entries. A mismatch
still produces the raw wall-time error and per-stage durations, and exits
unsuccessfully.

- `capture.json` binds the saved baseline and input videos. Each case contains
  its builder log, run report, trace, replay and EOF evidence.
- `impact.json`, `machines.json` and each case's `measurements.json` list reachable
  handlers, available machines and actual reruns. The replay file shows
  placements, unpriced executors and committed task counts.
- `prediction.json` and `prediction.sha256` seal predicted wall times in
  milliseconds before any real build. `comparison.json` records the withheld
  byte checks against that seal.
- `score.json` gives signed error as predicted minus measured wall time. It
  records literal archive hashes, allowed-metadata identity, and EOF status
  (`equal`, `different`, or `untested` when neither run exercised EOF). It also
  pairs predicted and actual stage durations. Stages with replay coverage use
  the change in their scheduled task envelope. Other stages carry forward
  their captured duration, including warm calibration. Stages can overlap
  and can occur repeatedly, so their summed durations are diagnostic and the
  whole-build score uses wall time.

Package identity permits only the creation date, three dependent index hashes
and their ZIP derivatives. Archive order, non-metadata members, compression
streams, and local and central header fields are checked, including ZIP64
size and offset records. A ZIP local-header
extraction version difference, including one that depends on filesystem clone
support and ZIP64 offsets, remains an identity failure. Evidence records the
differing field and the command exits unsuccessfully.


## Verified runs

The six-Mac control held out 17 OCR tasks and reran 15 of them across all five
paired workers over the routes resolved by the builder. The capture and three
independent builds scored against the same seal hit the same 48 warm
calibration profiles. All scores passed strict validation, package identity,
and decoder EOF checks.

| Run | Forecast (s) | Real build (s) | Forecast minus real (s) |
| --- | ---: | ---: | ---: |
| Six Macs, trial 1 | 61.371 | 62.008 | −0.637 |
| Six Macs, trial 2 | 61.371 | 59.190 | +2.181 |
| Six Macs, trial 3 | 61.371 | 57.546 | +3.825 |

Coordinator calibration took 0.000 s throughout. Worker calibration totaled
0.644 s in the capture and 0.363–0.378 s in the scores. These stage spans can
overlap other work.

A separate OCR and tracking source change produced a 52.630 s forecast.
Its two real builds took 71.609 s and 77.699 s. The candidate runtime hit
warm entries for all 48 profiles, but 11 profiles had different slot
counts. Both scores retained the raw errors and failed calibration
qualification.

The one-Mac dispatch check also passed payload and EOF comparisons. It
forecast 85.995 s against a 53.664 s build. Package write took 21.274 s in
that capture and 1.375 s in the score, illustrating how time outside the
replayed work can affect the wall forecast.

## Limits

A prediction covers the captured videos, runtime tools, production defaults
and observed executor configuration. Replay carries forward prices for
unchanged work and timing outside the graph. The forecast uses the instrumented
capture's wall time as its intercept, so capture and hashing overhead can
raise the estimate relative to the real score. It cannot infer capacity or task
service for executors unused in the capture. Candidate practice runs may warm
model or filesystem caches differently from a subsequent real build. Changes
to runtime dependencies, checkout-wide build options, unsupported planners,
or package semantics may need a fresh baseline or a new adapter. Use the score
to measure the actual error on the cases that matter.
