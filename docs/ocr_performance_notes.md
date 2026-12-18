# OCR Performance Notes

For whole-build forecasts of OCR code changes, use the
[SVP fast performance benchmark](../tools/svp-bench/README.md). The measurements
below describe individual OCR experiments and their original command lines.

This note records OCR performance experiments for the SVP builder. The goal is to make OCR meaningfully faster without changing OCR behavior, reducing quality, running ASR, or allowing memory use to drift outside a conservative runtime envelope.

## Evidence crop extraction

When evidence crop limits allow independent work, the builder groups crops
with the same source timestamp and shares one FFmpeg seek and decode. Each
crop keeps its own filter chain and encoder. A group handles up to 16 outputs
to bound FFmpeg filter and encoder fan-out. A failed shared invocation retries
its crops individually. Batched extraction, its individual retries, and the
ROI image decode use one thread per FFmpeg codec or filter pool.

Local CPU runs can process several timestamp groups at once using the CPUs
left after accounting for the OCR session's thread pools. The additional
lanes check macOS memory pressure before each new group. The original lane
continues draining the queue. Other providers and dispatched tasks use one
group at a time per invocation. Local crops stay in private scratch outside
staging until ordered publication. Dispatched tasks pack their encoded images
into an ordered binary payload. Finite crop budgets keep ordered extraction
because an earlier image can change the quality or availability of later
crops. Progress counts crops.

## Historical recognition experiments

The following experiments describe the revisions and settings used at the
time. The timings are historical OCR observations.

### Dynamic recognition width

The best proven CPU path is bounded recognition parallelism.

Recognition input canvases now stay at the model's native 320-pixel width for
ordinary text and expand in aligned steps only when the crop requires it,
bounded by the existing 3200-pixel long-text limit. This removed unnecessary
padding, reduced the measured CPU path from 42.37 seconds and 878 MB peak RSS
to 27.32 seconds and 702 MB peak RSS, and improved obvious text reads in the
measured sample.

Both measurements used `$SVP_SAMPLE_DIR/test-30.mp4`, a
34-frame OCR sampling pass over 3840x2160 source media, on an Apple M4 Max with
48 GB unified memory. The builder used the default `background` OCR profile:
two recognition workers with the parallel threshold left at 16 boxes. The
baseline was the parent implementation, which padded every recognition crop to
48x3200; the comparison used the revised aligned dynamic-width canvases. Each
revision was measured with the same command, changing only the output and
diagnostic paths between runs:

```sh
mkdir -p build/diagnostics
SVP_BUILDER_DIAG_LOG=build/diagnostics/svp-ocr-width.jsonl \
SVP_BUILDER_MEMORY_LIMIT_MB=2048 \
/usr/bin/time -l ./build/tools/svp-builder/svp-builder build \
  "$SVP_SAMPLE_DIR/test-30.mp4" \
  --out build/diagnostics/svp-ocr-width.svp \
  --staging-dir build/diagnostics/svp-ocr-width-stage \
  --model-cache "$SVP_MODEL_CACHE" \
  --stop-after foundation-ocr \
  --progress none
```

- Workers 6 is the conservative fast candidate:
  - About 35.5% faster than the default heavy-frame control.
  - Peak RSS about 1.50 GB on the `recognition-sample.mp4` heavy-frame sweep.
  - Staged OCR outputs were byte-identical to the default control.
- Workers 8 is the fastest tested candidate:
  - About 37.9% faster than the default heavy-frame control.
  - Peak RSS about 1.90 GB, which is inside the 2 GB diagnostic limit but leaves little headroom.
- CoreML is not acceptable in the current shape:
  - It was proven buildable in a temp ONNX Runtime build.
  - It exceeded the OCR memory budget immediately, reaching about 3.40 GB RSS before completing the first OCR frame.

The open issue is CPU pressure. Workers 6 preserves the speedup and memory behavior, but it can drive high CPU on text-heavy frames because each recognition worker calls ONNX Runtime, and ONNX Runtime can also use internal CPU threading.

## Machine Context

The early recognition experiments used an Apple M4 Max with 48 GB of unified memory.

Apple publishes M4 Max MacBook Pro configurations with up to:

- 16-core CPU.
- 40-core GPU.
- 48 GB unified memory in the relevant MacBook Pro configuration.
- 546 GB/s memory bandwidth on the 16-core CPU / 40-core GPU configuration.

Apple also describes the top M4 Max CPU as up to 12 performance cores plus 4 efficiency cores.

Sources:

- Apple MacBook Pro 16-inch M4 Max technical specifications: <https://support.apple.com/en-us/121554>
- Apple M4 Pro and M4 Max announcement: <https://www.apple.com/newsroom/2024/10/apple-introduces-m4-pro-and-m4-max/>

## Constraints

- Do not run ASR for OCR performance tests.
- Do not run the full build unless explicitly requested.
- Use `--stop-after foundation-ocr` for OCR-only builder tests.
- Preserve OCR quality and behavior:
  - No downscaling as a speed fix.
  - No semantic recognition changes.
  - No output-changing shortcuts. The one deliberate exception is per-box
    recognition reuse (below), measured against the downstream results before it
    was adopted. Readable-text fixes (below) change output on purpose: they
    correct decoding and grouping, not speed.
- Keep runtime memory conservative:
  - The user-approved experiment range is about 1-2 GB.
  - Around 3 GB is not acceptable.
- Keep raw run artifacts in `build/diagnostics/`, but keep human-readable notes under `docs/` so they can be committed.

## Key Implementation Knobs

The early OCR experiments used the following instrumentation and runtime controls:

- `SVP_OCR_RECOGNITION_PARALLEL_WORKERS`
- `SVP_OCR_RECOGNITION_PARALLEL_MIN_BOXES`
- `SVP_OCR_ONNX_INTRA_OP_THREADS`
- `SVP_OCR_ONNX_INTER_OP_THREADS`
- `SVP_OCR_ONNX_GRAPH_OPT_LEVEL`
- `SVP_OCR_ONNX_EXECUTION_MODE`
- `SVP_OCR_EXECUTION_PROVIDER`
- `SVP_OCR_DIAG_TIMESTAMPS_US`
- `SVP_BUILDER_MEMORY_LIMIT_MB`

The thread-count knobs (`SVP_OCR_*ONNX_INTRA_OP_THREADS`,
`SVP_OCR_*ONNX_INTER_OP_THREADS`, and `SVP_OCR_RECOGNITION_PARALLEL_WORKERS`
with memory diagnostics enabled) now override the build's thread plan (see
"Explicit Thread Plan" below) and are listed under
`builder_command.thread_plan.environment_overrides` in the builder foundation
JSON and in `--run-report`.

CPU diagnostics were added to memory diagnostics so each diagnostics event can record process CPU time:

- `user_cpu_ms`
- `system_cpu_ms`
- `total_cpu_ms`

## Heavy-Frame Control

Source:

- `$SVP_SAMPLE_DIR/recognition-sample.mp4`

Diagnostic timestamps:

- `20000000,21000000,99000000,100000000,101000000`

These timestamps target known OCR-heavy regions with many text boxes.

Default complete control:

- Run root: `build/diagnostics/recognition-2-ocr-heavy-default-complete-20260703-113320`
- Frame sum: 45,938.04 ms.
- Recognition sum: 45,127.96 ms.
- Peak RSS: 850,640,896 bytes.
- Total boxes / recognition attempts: 253 / 253.

## Recognition Worker Sweep

All rows below used OCR-only builder runs, the same five heavy timestamps, `--stop-after foundation-ocr`, no ASR, and a 2 GB memory diagnostics limit.

| Setting | Run root | Frame sum | Recognition sum | Peak RSS | Output identity |
| --- | --- | ---: | ---: | ---: | --- |
| Default | `recognition-sample-ocr-heavy-default-complete-20260703-113320` | 45,938.04 ms | 45,127.96 ms | 850,640,896 bytes | Control |
| Workers 2 | `recognition-sample-ocr-heavy-parw2-20260703-113016` | 39,057.70 ms | 38,240.21 ms | 1,004,109,824 bytes | Byte-identical |
| Workers 3 | `recognition-sample-ocr-heavy-parw3-20260703-113654` | 33,567.80 ms | 32,762.48 ms | 1,195,376,640 bytes | Byte-identical |
| Workers 4 | `recognition-sample-ocr-heavy-parw4-20260703-113946` | 30,872.63 ms | 30,030.02 ms | 1,267,957,760 bytes | Byte-identical |
| Workers 5 | `recognition-sample-ocr-heavy-parw5-20260703-114237` | 30,510.63 ms | 29,689.81 ms | 1,437,073,408 bytes | Byte-identical |
| Workers 6 | `recognition-sample-ocr-heavy-parw6-20260703-114524` | 29,609.09 ms | 28,794.03 ms | 1,494,941,696 bytes | Byte-identical |
| Workers 8 | `recognition-sample-ocr-heavy-parw8-20260703-114810` | 28,533.92 ms | 27,674.96 ms | 1,904,377,856 bytes | Byte-identical |

Output identity means these staged OCR outputs matched the default control byte-for-byte:

- `text_observations.jsonl`
- `text_regions.jsonl`
- `numeric_values.jsonl`
- `evidence_crops.jsonl`
- `text_absence.json`
- `processors.jsonl`

`foundation-ocr.json` differed only in absolute staging paths.

## CPU Diagnostics From Long Webinar Sample

Source:

- `$SVP_SAMPLE_DIR/long-webinar.mp4`
- 1920x1080.
- 25 fps.
- Duration: 9,521.002667 seconds, about 2:38:41.
- File size: 2,689,163,952 bytes.

Partial full-video OCR run:

- Run root: `build/diagnostics/webinar-full-ocr-parw6-20260703-121549`
- `SVP_OCR_RECOGNITION_PARALLEL_WORKERS=6`
- `SVP_OCR_RECOGNITION_PARALLEL_MIN_BOXES=16`
- `SVP_BUILDER_MEMORY_LIMIT_MB=2048`
- OCR-only, no ASR, `--stop-after foundation-ocr`.
- Stopped manually after enough sample data was collected.

Observed result:

- Completed OCR frames: 156.
- Last completed frame: `frame_000161`.
- OCR elapsed time to last completed frame: 202,688 ms.
- Frame processing sum: 183,137.87 ms.
- Recognition processing sum: 158,872.24 ms.
- Total boxes recognized: 1,132.
- Max boxes in one frame: 36.
- Peak RSS: 1,412,759,552 bytes.
- Peak footprint: 1,396,541,120 bytes.
- Memory diagnostics limit exceeded: false.

CPU result:

- Total process CPU delta: 1,702,963 ms.
- Average CPU from first diagnostic event to last event: 838.25%.
- Average CPU from OCR start to last completed OCR frame: 839.58%.
- Slow text-heavy region from `frame_000157` through `frame_000161`:
  - Wall-clock delta: 15,415 ms.
  - CPU delta: 185,323 ms.
  - Average CPU over that local region: about 1,202%.

Interpretation:

- Memory stayed inside the conservative runtime envelope.
- CPU was high enough to matter for product behavior.
- On a 16-core M4 Max, 839% process CPU is about 8.4 fully busy cores on average.
- The local 1,202% region is about 12 fully busy cores, which lines up with the top M4 Max performance-core count.
- Workers 6 is a good foreground speed candidate, but it may be too aggressive as the default for future background operation.

## Targeted Webinar Window

Target:

- Source: `$SVP_SAMPLE_DIR/long-webinar.mp4`
- User timestamp: `01:54:53:20`.
- At 25 fps, frame 20 is 0.8 seconds, so the target is 6,893.8 seconds.
- Diagnostic window: 21 one-second samples from target minus 10 seconds through target plus 10 seconds.

Run:

- Run root: `build/diagnostics/webinar-ocr-window-parw6-20260703-120447`
- Workers 6.
- OCR-only, no ASR, `--stop-after foundation-ocr`.

Result:

- Completed successfully.
- OCR frame count: 21.
- Frame sum: 26,252.05 ms.
- Recognition sum: 22,842.20 ms.
- Total boxes / attempts: 171 / 171.
- Max boxes in one sampled frame: 20.
- Full-run peak RSS: 1,386,332,160 bytes.
- Full-run peak footprint: 1,374,045,864 bytes.
- Memory diagnostics limit exceeded: false.

Conclusion:

- Late-file seeking and a local text-heavy webinar window are stable with workers 6.
- This short window does not prove there is no memory buildup across a full 2.5 hour OCR run.
- The partial full-video run above gives better evidence that memory remains bounded over a longer sample.

## Rejected Paths

### Recognition Batching

Recognition batching was tested before the parallel-worker path.

| Setting | Result |
| --- | --- |
| Batch size 2 | Stayed below 2 GB but was much slower than default. |
| Batch size 4 | Stayed below 2 GB but remained slower than default. |
| Batch size 6 | Near 2 GB and still slower than default. |

Batching was rejected because it did not improve speed and increased memory.

### CoreML

CoreML was tested through a temp ONNX Runtime build under:

- `build/diagnostics/coreml-temp`

The temp build proved:

- `SVP_COREML_AVAILABLE=1`
- CoreML provider libraries linked.
- CoreML framework linked.

OCR test:

- Run root: `build/diagnostics/recognition-2-ocr-heavy-coreml-20260703-112910`
- `SVP_OCR_EXECUTION_PROVIDER=coreml`
- Same five heavy OCR timestamps.
- 2 GB memory limit.

Result:

- Failed during first detector inference before completing frame 1.
- Exit status: 86 from memory diagnostics.
- Peak RSS at failure: 3,398,172,672 bytes.
- Peak footprint at failure: 3,312,143,744 bytes.

Conclusion:

- CoreML is buildable, but this path is rejected for now because it violates the memory budget immediately.

### ONNX Runtime CPU Knobs

These options did not produce a meaningful speedup in the tested shape:

| Setting | Result |
| --- | --- |
| `SVP_OCR_ONNX_INTRA_OP_THREADS=8` | Essentially tied with default. |
| `SVP_OCR_ONNX_GRAPH_OPT_LEVEL=all` | Tied with default; ONNX Runtime already defaults graph optimization to all. |
| `SVP_OCR_ONNX_EXECUTION_MODE=parallel`, `SVP_OCR_ONNX_INTER_OP_THREADS=2` | About 1% faster, not meaningful. |
| Workers 4 plus `SVP_OCR_ONNX_INTRA_OP_THREADS=1` | Slower because the cap also slowed detector inference. |

## Planned Tests Before Targeted Sweep

The next tests should preserve OCR output identity while reducing CPU pressure.

Recommended order:

1. Compare workers 4 and workers 6 on the same webinar partial/full diagnostic shape with CPU diagnostics enabled.
2. Split detector and recognizer ONNX thread settings so a recognizer-only thread cap can be tested without slowing detector inference.
3. Test workers 6 with a recognizer-only thread cap.
4. Decide whether the product should expose separate foreground and background profiles:
   - Foreground fast: workers 6, if CPU pressure is acceptable.
   - Background balanced: lower worker count or recognizer-thread-limited workers, depending on the next test result.

## Targeted CPU Spike Sweep

Purpose:

- Re-test only the webinar region that showed the highest CPU pressure in the partial full-video run.
- Avoid waiting for broad OCR sampling to drift into the heavy region.
- Preserve quality and behavior.
- Keep the test bounded.

Source:

- `$SVP_SAMPLE_DIR/long-webinar.mp4`

Derivation:

- The previous partial full-video run showed the worst local CPU pressure around `frame_000157` through `frame_000161`.
- That local region averaged about 1,202% process CPU.
- The webinar file duration is 9,521,002,667 us.
- The OCR sampler safe end is 9,520,902,667 us.
- With `target_max_samples=600`, the effective gap is 15,868,171 us.
- The targeted diagnostic window used sample indices 146 through 161:
  - `2316752966,2332621137,2348489308,2364357479,2380225650,2396093821,2411961992,2427830163,2443698334,2459566505,2475434676,2491302847,2507171018,2523039189,2538907360,2554775531`

Shared command shape:

- OCR-only.
- `--stop-after foundation-ocr`.
- `SVP_OCR_DIAG_TIMESTAMPS_US` set to the 16 timestamps above.
- `SVP_OCR_RECOGNITION_PARALLEL_MIN_BOXES=16`.
- `SVP_BUILDER_MEMORY_LIMIT_MB=2048`.
- No ASR and no full build.

Results:

| Setting | Run root | Wall to last OCR frame | Avg CPU | Peak RSS | Frame sum | Recognition sum | Output identity |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- |
| Workers 6 | `webinar-heavycpu-parw6-default-20260703-124855` | 35,096 ms | 1,082.91% | 1,364,525,056 bytes | 33,086.10 ms | 30,477.71 ms | Control |
| Workers 6, recognizer intra-op 1 | `webinar-heavycpu-parw6-recintra1-20260703-125008` | 78,710 ms | 389.81% | 1,534,214,144 bytes | 76,708.87 ms | 74,129.90 ms | Incomplete output run; rejected on speed |
| Workers 6, recognizer intra-op 2 | `webinar-heavycpu-parw6-recintra2-20260703-125304` | 63,754 ms | 543.00% | 1,393,131,520 bytes | 61,739.25 ms | 59,160.38 ms | Differs |
| Workers 4 | `webinar-heavycpu-parw4-default-20260703-125522` | 38,128 ms | 963.17% | 1,178,845,184 bytes | 36,102.22 ms | 33,510.38 ms | Byte-identical |
| Workers 3 | `webinar-heavycpu-parw3-default-20260703-125729` | 39,278 ms | 895.11% | 1,151,025,152 bytes | 37,290.19 ms | 34,713.16 ms | Byte-identical |

Output identity comparison:

- Workers 4 and workers 3 matched the workers-6 control byte-for-byte for:
  - `text_observations.jsonl`
  - `text_regions.jsonl`
  - `numeric_values.jsonl`
  - `evidence_crops.jsonl`
  - `text_absence.json`
  - `processors.jsonl`
- Workers 6 with recognizer intra-op 2 changed serialized confidence values in OCR outputs. Even when text looked the same, this is still an output change, so this path is not acceptable as a quality-preserving optimization.
- Workers 6 with recognizer intra-op 1 was more than 2x slower than the uncapped workers-6 control and was rejected on speed before treating it as a candidate path.

Interpretation:

- Recognizer-only ONNX thread caps reduce CPU, but the current tested caps are not good product candidates:
  - Intra-op 1 cuts CPU hardest but gives back too much speed.
  - Intra-op 2 still gives back too much speed and changes serialized OCR outputs.
- Reducing worker count is safer than capping recognizer ONNX threads in this build:
  - Workers 4 keeps output identity, reduces peak RSS by about 185 MB versus workers 6, and cuts average CPU by about 120 percentage points on the spike window.
  - Workers 3 keeps output identity, reduces peak RSS by about 214 MB versus workers 6, and cuts average CPU by about 188 percentage points on the spike window.
  - Workers 3 is only about 3.0% slower than workers 4 on this window while using less CPU and memory.

Recommendation from the targeted sweep:

- Keep workers 6 as the foreground fast candidate.
- Treat workers 2 as the default background-safe candidate.
- Treat workers 3 as a faster conservative one-off candidate.
- Treat workers 4 as a possible future balanced candidate if workers 3 proves too slow on broader samples.
- Do not use recognizer ONNX thread caps for production profiles unless later tests prove an output-identical configuration.
- Add `timestamp_us` to OCR frame diagnostics so future heavy-window tests can be derived directly from diagnostics instead of reconstructing sample timestamps from the sampling contract.

## CLI Profile Validation

Change:

- Added `svp-builder build --ocr-performance serial|background|conservative|fast`.
- `serial` maps to 1 OCR recognition worker.
- `background` maps to 2 OCR recognition workers.
- `conservative` maps to 3 OCR recognition workers.
- `fast` maps to 6 OCR recognition workers.
- The selected profile is recorded in builder output and OCR diagnostics.
- Environment overrides remain available for diagnostics.

Validation shape:

- OCR-only.
- `--stop-after foundation-ocr`.
- No ASR and no full build.
- Same heavy timestamp windows used in the previous tests.
- `SVP_BUILDER_MEMORY_LIMIT_MB=2048`.

Results:

| File | Profile | Workers | Wall to last OCR frame | Avg CPU | Peak RSS | Output identity |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| `recognition-sample.mp4` | conservative | 3 | 37,374 ms | 930.06% | 1,195,687,936 bytes | Control |
| `recognition-sample.mp4` | fast | 6 | 33,022 ms | 1,174.23% | 1,464,188,928 bytes | Byte-identical |
| `long-webinar.mp4` | conservative | 3 | 39,325 ms | 895.68% | 1,152,909,312 bytes | Control |
| `long-webinar.mp4` | fast | 6 | 35,574 ms | 1,087.11% | 1,362,001,920 bytes | Byte-identical |

Run roots:

- `build/diagnostics/profile-recognition-conservative-20260703-130654`
- `build/diagnostics/profile-recognition-fast-20260703-130929`
- `build/diagnostics/profile-webinar-conservative-20260703-131157`
- `build/diagnostics/profile-webinar-fast-20260703-131313`

Initial conclusion:

- The profile approach is good.
- Conservative keeps the footprint lower and remains much faster than the original single-worker baseline.
- Fast is meaningfully quicker when the user wants foreground speed.
- Both profiles preserved OCR output identity on the validation windows.
- Both profiles stayed below the 2 GB memory limit.

## Four-Profile Model

Profiles:

| Profile | Recognition workers | Intended use |
| --- | ---: | --- |
| `serial` | 1 | Lowest concurrency and closest behavior to the original single-worker path. |
| `background` | 2 | Default lower-footprint mode where OCR may share the machine with other pipeline stages. |
| `conservative` | 3 | Faster bounded one-off profile: meaningful speedup while keeping memory and CPU reasonable. |
| `fast` | 6 | Foreground speed profile for users who want the faster OCR pass and can spend more CPU. |

Validation plan:

- Validate `serial` and `background` on the known heavy windows for:
  - `$SVP_SAMPLE_DIR/recognition-sample.mp4`
  - `$SVP_SAMPLE_DIR/long-webinar.mp4`
- OCR-only.
- `--stop-after foundation-ocr`.
- No ASR and no full build.
- `SVP_BUILDER_MEMORY_LIMIT_MB=2048`.
- Compare staged OCR outputs against the matching `conservative` control for the same video/window.

Validation results:

| File | Profile | Workers | OCR stage wall | Frame sum | Recognition sum | Avg OCR CPU | Peak RSS | Peak footprint | Output identity |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `recognition-sample.mp4` | serial | 1 | 161,936 ms | 46,712.11 ms | 45,894.82 ms | 352.85% | 815.83 MB | 799.95 MB | Byte-identical |
| `recognition-sample.mp4` | background | 2 | 153,410 ms | 38,348.24 ms | 37,538.48 ms | 367.06% | 949.80 MB | 934.02 MB | Byte-identical |
| `long-webinar.mp4` | serial | 1 | 83,824 ms | 46,404.40 ms | 43,853.72 ms | 555.92% | 810.78 MB | 794.92 MB | Byte-identical |
| `long-webinar.mp4` | background | 2 | 77,289 ms | 39,877.84 ms | 37,297.11 ms | 601.58% | 931.03 MB | 915.27 MB | Byte-identical |

Run roots:

- `build/diagnostics/profile-recognition-serial-20260703-145351`
- `build/diagnostics/profile-recognition-background-20260703-145634`
- `build/diagnostics/profile-webinar-serial-20260703-145908`
- `build/diagnostics/profile-webinar-background-20260703-150032`

Validation comparison:

- Compared each new run against the matching `conservative` control for:
  - `text_observations.jsonl`
  - `text_regions.jsonl`
  - `numeric_values.jsonl`
  - `evidence_crops.jsonl`
  - `text_absence.json`
  - `processors.jsonl`
- All compared files were byte-identical.
- All four runs stayed below the 2 GB memory diagnostics limit.

Four-profile conclusion:

- `serial` is the lowest-footprint option and remains available for maximal background friendliness.
- `background` is the default low-impact practical option: it preserved behavior, stayed below 1 GB peak on both heavy windows, and improved speed versus `serial`.
- `conservative` remains the faster bounded one-off profile.
- `fast` remains the foreground speed profile.

## Explicit Thread Plan

Every runtime thread count a build uses is now resolved once at build start
into a `ThreadPlan` (`packages/svp-models/include/svp/models/thread_plan.hpp`)
and passed to each consumer: ONNX Runtime intra/inter-op per model role, PP-OCR
recognition workers, whisper.cpp decode and VAD threads, and sherpa-onnx
threads. OpenCV is recorded as `auto` because SVP never calls
`cv::setNumThreads`. A local build resolves the plan from the host so its values
equal what each runtime chose before. Distributed workers use the
coordinator's plan, so output does not depend on a worker's cores.

ONNX Runtime default thread count, measured on an Apple M4 (10 logical CPUs,
4 performance + 6 efficiency cores), ONNX Runtime 1.23.2 from vcpkg:

- Source: with intra-op 0, ONNX Runtime sizes the pool from
  `PosixEnv::GetNumPhysicalCpuCores()`. Its cpuinfo path is compiled out on
  `__APPLE__` (`onnxruntime/core/platform/posix/env.cc`), so the value is
  `max(1, hardware_concurrency() / 2)`: 5 here. It is not the physical,
  performance, or total core count.
- Evidence: OCR-only builds on the 8 heaviest webinar frames (timestamps
  235, 255, 265, 355, 515, 525, 565, 575 s; 494 observations):

| `SVP_OCR_ONNX_INTRA_OP_THREADS` | Peak process threads | User CPU | OCR outputs vs unset |
| --- | ---: | ---: | --- |
| unset (0) | 12 | 697 s | Control (a second run was byte-identical) |
| 5 | 12 | 697 s | Byte-identical |
| 4 | 10 | 562 s | Confidence values differ |
| 6 | 14 | 745 s | Confidence values differ |
| 10 | 22 | 1,077 s | Confidence values differ |

Each intra-op step adds one pool thread to each of the two OCR sessions, so
the thread counts place the default at 5. The local plan therefore pins
ONNX Runtime at `max(1, logical_cpus / 2)` on macOS. On other platforms ONNX
Runtime uses cpuinfo, which SVP does not reproduce, so the plan keeps `auto`
there and reports `host_independent: false`; a distributed coordinator must
send concrete values.

## Per-Box Recognition Reuse

Detection still runs on every OCR sample. A detected box that matches a box
of the previous sample (IoU above 0.5) and whose pixels barely changed since
it was last recognized (at most 0.5% of the box's pixels differ by more than
20 on 0-255 luma, compared on a 640-pixel-wide grayscale analysis frame)
takes that recognition's text and score instead of being recognized again.
A box is recognized again after at most 2 reuses in a row. The rule, its
constants, and the measurement behind them live in
`packages/svp-vision/include/svp/vision/ocr_recognition_reuse.hpp`.

The re-read cap is enforced by fixed reuse groups of 3 consecutive sample
ordinals: the first sample of a group recognizes every box, and a sample only
reuses readings of earlier samples of its own group. OCR batches are cut on
group boundaries (`partition_ocr_samples`; `ocr.frame_batch`
rejects other batches), so a sample's records do not depend on where the plan
was cut or which Mac ran it. The real-model loopback test compares the batched
payload with the whole plan run as one batch.

Reused readings are marked in the frame-batch payload (`"reused":true`).
Reconciliation counts them as sightings (`detection_count`, source frames,
time span, box): the box was detected on that frame. Confidence, the
single-sighting filter, and the +0.1 repeated-reading bonus count only
recognized readings, so a copied reading never corroborates itself.

On-screen text quoted from here to the end of this document is stand-in text
with the same shape as the real readings (the same misread characters and
number formats); the counts and timings are as measured.

Validation builds (local, non-distributed, fixed downstream settings, Apple M4 with
16 GB, run one at a time; the baseline is the parent commit):

| Video | OCR stage (s) | Whole build (s) | Boxes reused | Text observations |
| --- | ---: | ---: | ---: | ---: |
| Long webinar A (1080p, 620 s) | 2075 → 1136 (-45%) | 2597 → 1636 (-37%) | 57% of 28,899 | 1,912 → 1,852 |
| Long webinar B (1080p, 778 s) | 1291 → 860 (-33%) | 1825 → 1369 (-25%) | 50% of 15,478 | 2,108 → 1,997 |
| Whiteboard presentation (4K whiteboard, 1031 s) | 1349 → 1119 (-17%) | 2534 → 2220 (-12%) | 36% of 8,685 | 1,413 → 1,317 |
| Long webinar C (1080p, 1180 s) | 557 → 495 (-11%) | 725 → 653 (-10%) | 37% of 2,367 | 435 → 396 |
| Short webinar excerpt (1080p, 53 s) | 43 → 43 | 64 → 64 | 3% of 105 | 52 → 52 |
| All five | 5315 → 3653 (-31%) | 7745 → 5942 (-23%) | 51% | |

Time saved follows recognition's share of OCR time, which is high only on
text-heavy video: where there is little text, per-sample decoding and
detection dominate and reuse saves little. The readings only the baseline had
were OCR variants of text the branch still read (for example `5tore` for
`store`, `elips:512` for `clips:512`) or junk. The downstream comparison with fixed settings kept every on-screen comment it made on the baseline packages
(17 over the five videos) and every flagged on-screen line was still in the
branch packages; it also made a few comments on the branch packages that it
did not make on the baseline.

## Readable Text

Three fixes so a reading holds what the screen says, once:

- **Spaces.** PP-OCR recognizers trained with `use_space_char` output the
  space as one class past the character list (blank, the 18,708 characters of
  `inference.yml`, then the space: 18,710 classes). The CTC decoder only knew
  the list, so every space was dropped ("Step2Member:SplitBetweenAccounts").
  It now decodes that class as a space and trims spaces at either end.
- **Apostrophes.** The list writes an apostrophe inside single quotes as two
  (`''''`), and the loader kept both, so every apostrophe came out doubled
  ("you''re").
- **One observation per line.** Readings were grouped by exact text, so each
  clipped or misread reading of the same line ("ember can do on the site",
  "ouy this one today") became its own observation with its own evidence
  crop. Readings in the same place (box IoU > 0.3) within 5 s whose text is
  near-identical now join one observation: one is a piece of the other
  (ignoring up to 2 garbled characters at each end of the piece) or they are
  at least 80% alike by edit distance. Readings with different digits never
  join, so a changed number stays its own observation (letters that look
  like digits are read as digits inside a number first; see Digit
  Look-Alikes). The most-read text (then the longest) names the observation,
  and its span, frames and box cover every reading.

None of them adds work. Measured on short slices (local builds, one at a time;
before is the prior revision with reuse only, except the comments-screenshot slice,
whose before already decoded spaces, which changes neither time nor counts):

| Slice | Whole build (s) | OCR (s) | Evidence crops (s) | Text observations |
| --- | ---: | ---: | ---: | ---: |
| Whiteboard presentation 5:25-6:25 (whiteboard) | 322 → 244 | 143 → 138 | 142 → 74 | 239 → 130 |
| Whiteboard presentation 0:00-0:40 (comments screenshot) | 138 → 115 | 54 → 52 | 55 → 35 | 95 → 64 |
| Long webinar A 9:00-10:00 (app screens) | 387 → 365 | 227 → 218 | 131 → 119 | 565 → 530 |

On the app-screen slice, 172 of 173 distinct numbers read before are still
read (the one gone is a map-pin label string).

## Digit Look-Alikes

On app screens the recognizer reads some digits as letters that look like
them (`$3.O27.418` for `$3,027,418`, `Items: 1O52`), and such a reading never
joined the line's other readings because their digits differed. Before
readings are compared, letters that look like digits (O and o as 0, I and l as
1, S as 5, B as 8) are now read as those digits, but only inside a number: a
run of digits, number marks (`$ , .`) and those letters that has at least one
digit. A run with any other letter is a word and keeps its letters (`SOLD`,
`4.Station`), and so does a run without a digit (`BOOST.`). An S that starts a
number stays an S, because it is as often a misread `$` (`S391` for `$391`) as
a 5. Everything else is unchanged: a merge still needs the same place, 5 s and
near-identical text, the digits must still match, and the most-read text names
the line (`read_digit_lookalikes` in `ocr_generation/reconciliation.cpp`).

Measured once each on the Long webinar A 9:00-10:00 app-screen slice (re-encoded,
59.9 s; local builds, one at a time, `--visual-tracking-quality off`; before is
main):

| Slice | Text observations | Named with a look-alike in a number | Numbers lost |
| --- | ---: | ---: | ---: |
| Long webinar A 9:00-10:00 (app screens) | 503 → 498 | 20 → 15 | 0 |

Every other observation is identical (text and frames). Five lines joined
(for example `Avg. Total: $36.O27` with `$36.027`), and every number
read before is still read; `$2O 318.506`, whose misread space split the
number, joined `$20.318.506`. One joined line is still named by a look-alike
reading, because that line was never read correctly in that place
(`Net Total:-$4.3O7.215.902` in 8 frames, `-$43O7 2I5 902` in 4). The other
look-alike readings on the slice have no other reading in the same place
within 5 s: the leaderboard scrolls, so each reading of a line is in a
different place, and the same-place rule keeps them apart.
