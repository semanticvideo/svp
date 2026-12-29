# Visual Entity Tracking

SVP visual entity tracking uses RGB samples at 2 Hz (`low`), approximately
3 Hz (`medium`, the default), or 5 Hz (`high`). Each quality uses decode
windows of at most 20 seconds with one second of overlap for identity handoff.
Tracking combines RF-DETR Nano object proposals, motion and depth evidence,
and appearance embeddings. Detector categories support tracking internally.

The decoder rounds the end of video to the nearest sampling tick relative to
each window and excludes that tick. The planner keeps only samples with at
least half a cadence interval of video remaining, including samples in an
interior window near the source end. Sample gaps within a window are bounded
by the selected cadence. A clip shorter than half an interval has no planned
samples, and a window needs at least two decoded frames to run tracking.
A decoder error or any missed planned frame fails the window even if some
frames decoded. For a dispatched window, a worker reports a retryable failure
and the coordinator can commit the failed-window outcome. Tracking processor
provenance records the cadence, window bounds policy, and EOF rule.

Windows overlap, so the tracker also records which window produced each
region. A window contributes only the regions sampled after the end of the
last window that tracked successfully before it. The processor record's
`parameters.window_ownership` holds `duration_us`, the planned duration, and
`succeeded_window_indices`, the zero-based indices of the successful windows
in ascending order. With `parameters.visual_entity_sampling`, which holds the
sampling interval, window duration, and overlap, that rebuilds the window plan
and finds the window behind any region. Entity crop embeddings use it to
decode the same window again. When no window succeeded, the index list is empty
and there are no sampling options.

An entity continues into the next window when its boxes in the overlap match
the new window's boxes at the same moments with a mean IoU of at least 0.5.
Each window samples from its own start, and `medium`'s cadence does not divide
the window advance, so its windows sample the overlap a few microseconds
apart. Two samples less than half an interval apart count as the same moment.
`parameters.window_assembly.overlap_sample_pairing` records this rule.

In a distributed build, a ready worker can start a tracking window as soon
as it has the verified video, models, and tracking capacity. These workers
can run windows while the coordinator reads text. The coordinator keeps its
own windows within its existing vision-stage order. Serial builds and
journals with the earlier stage-ordered window graph retain that schedule.
The coordinator waits for the color stage's shot timeline and the window
results, then folds the results in window order and assigns IDs there.
The synthetic capacity workload can request an outline with the optional
`calibration_outlines` parameter.

A window also returns the source frame behind each of its frames, with the
time the source states for it. The window's sampling times stay the keys of
the frame catalog and of every record; the source frames go into the frame
record's `source_identity` (RC2 §12.1). A stage that seeks to one time, like
text reading, can get another source frame for it than a window does, and the
record then lists both.

With `--face-capture=on` the same windows also look for faces (RC2 §13.5), so
the video is not read twice. The window's one ffmpeg process gets another
output with the frames faces are looked for in, at the source's displayed
resolution, while the tracker's own frames stay byte for byte what they are
without it. A window returns its faces next to its tracker outcome, and the
fold links them in window order. With tracking off, the windows of `medium`
look for faces only.

Outline refinement within a window uses a bounded queue of independent
GrabCut jobs. It starts larger work earlier and shares the queue among lanes
within the window's embedding-thread budget. Each window rechecks its
share immediately before dispatch and reserves lanes from the process-wide
limit, bounded by the host's logical CPUs and OpenCV's thread count.
Each job uses the same seed and falls back to the outline box if GrabCut
fails. Masks return to their original region order before the fold.

Production package builds stream finalized regions and masks to staging as each
window closes. Only the next-window overlap, sixteen compact identity-evidence
regions per entity, and entity/track aggregates remain in memory. The temporary
artifact indexes are filtered at completion so short-lived proposals suppressed
by the persistence policy do not become package records.

## Detector model and license

The reference detector is the Apache-2.0 RF-DETR Nano model published by
Roboflow and exported to ONNX by the ONNX Community:

- Model ID: `model_rfdetr_nano_coco`
- Bundle ID:
  `model_rfdetr_nano_coco@eae21ce-fp32-svp-wrapper-2+blake3_9796ce749496`
- Upstream model: `onnx-community/rfdetr_nano-ONNX`
- Pinned revision: `eae21cee0687a91bcf9fa071605c48d7705d2d91`
- Upstream FP32 ONNX SHA-256:
  `9cbac6b11ce34a03034e4d5a24cfac5f18632fd6761d1311dd640232088d7fee`
- SVP wrapped ONNX BLAKE3:
  `03d607ab0038a57a48c7c39d3ef9f3bea49da9a5dc82549be7f116c6ee884ed1`
- License: Apache-2.0

`spec/registries/reference-model-set.json` pins the bundle identity plus the
path, role, and BLAKE3 of the model, license, documentation, and notice files.
Normal reference model-set verification therefore fails if the detector is
absent, substituted, or missing its exact distribution materials.

The SVP bundle does not alter learned weights. Its ONNX wrapper only flattens
and concatenates the original `pred_boxes` and `logits` outputs into one tensor
for the existing cross-platform ONNX Runtime boundary. The bundle must retain
the upstream Apache-2.0 license, model card, and an SVP notice recording both
the pinned source revision and original artifact hash.

Official sources:

- [RF-DETR repository and model license table](https://github.com/roboflow/rf-detr)
- [Pinned ONNX model repository](https://huggingface.co/onnx-community/rfdetr_nano-ONNX/tree/eae21cee0687a91bcf9fa071605c48d7705d2d91)

## Runtime policy

RF-DETR runs through ONNX Runtime using portable FP32 operators. CPU remains
the cross-platform baseline. The model manifest may advertise additional
execution providers, but unsupported providers must fall back through the
existing runtime boundary rather than changing entity semantics.

Detector inference accepts candidates at 0.05 confidence so an established
track can survive difficult backgrounds. Detector-only candidates require
0.15 confidence to discover a new entity. Weaker candidates must have at least
0.50 predicted-box IoU with an existing track; their category estimate is not
used as identity evidence. This separates continuation from discovery and
prevents weak detections from creating junk entities or stealing established
tracks.

Candidates smaller than 0.5% of the canonical raster are treated as unstable
raster noise; candidates larger than 90% are treated as scene-level evidence.
After deterministic duplicate suppression, at most 32 proposals per frame enter
association so crowded frames cannot create unbounded pairwise work. Processor
provenance records all thresholds plus counts removed by confidence, area,
duplicate, and cap filters so any coverage loss remains measurable.

## Diagnostic baselines

The human-authored fixture is
`packages/svp-vision/tests/fixtures/visual_entity_north_star.json`. Diagnostics
use temporal intervals and sparse spatial checkpoints; labels in the source
notes are descriptive only and are not required pipeline output.

On an Apple M4 Mac mini (10 cores, 16 GB) at the default `medium` quality
with the FP32 detector:

| Input | Entity-only runtime | Peak RSS | Mean interval coverage | Mean checkpoint IoU | Repeated identity consistency | Entities |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `intro.mp4` | 22.7 s | 1.72 GiB | 59.67% | 0.378 | 0% | 13 |
| `test-30.mp4` | 44.1 s | 1.71 GiB | 55.37% | 0.480 | 67% | 32 |

These measurements use `svp-visual-entity-diagnostic`, not the full builder,
so ASR and OCR do not affect the result, and are scored with
`svp-visual-entity-fixture-score`. Dynamic motion groups allow one missed
5 Hz proposal when scoring a checkpoint, while still requiring nearby spatial
evidence from the same entity.

The scorer matches a tracked checkpoint only to regions within 100 ms of it,
a bound sized for 5 Hz sampling. At `medium`'s cadence a checkpoint between
two samples can be up to 167 ms from the nearest one; it then scores zero IoU
and no entity, an interval anchored only on such checkpoints scores zero
coverage, and a reference with several checkpoints fails identity consistency
when any of them is unmatched. Scores taken at different qualities are
therefore not comparable. Figures published here before were measured at the
earlier 5 Hz default, with a scorer that credited each entity's whole
first-to-last span as coverage.
