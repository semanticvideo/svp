"""Qualify calibration state and attribute replay changes to reported stages."""
from collections import Counter, defaultdict
import json

from capture import events
from common import require

# Run report stages may enclose scheduler tasks, folds and decoder work.
# Preserve the captured stage time and apply the change in its task envelope.
# Choose the leaf batch where a parent wraps a separate reported stage.
STAGE_TASKS = {
    "audio_extract": ("audio.extract",),
    "asr": ("asr.chunk_batch", "audio.transcribe"),
    "color": ("color.timeline",),
    "depth": ("depth.canonical_frames",),
    "diarization": ("diarize.window",),
    "entities": ("package.entities",),
    "index": ("package.index",),
    "ocr": ("ocr.frame_batch", "ocr.observations"),
    "ocr_evidence_crops": ("ocr.crop_batch",),
    "relationships": ("package.relationships",),
    "text_embeddings": ("embed.text_batch", "embedding.text"),
    "visual_tracking": ("track.window", "tracking.visual_entities"),
}
CALIBRATION_STAGES = {"coordinator_calibration", "worker_calibration"}
# Runtime IDs and timestamps are provenance. Two versions may use their own
# valid cache entries as long as the admitted profiles and cache state agree.
PROFILE_FIELDS = ("owner", "type", "hit", "slots", "os_build", "os_version", "cpu",
                  "threads", "memory", "parameters", "models")


def stage_times(report):
    return {stage["stage"]: stage["wall_ms_sum"] for stage in report["stages"]}


def calibration(log, report):
    records = [row for kind, row in events(log) if kind == "capacity"]
    stages = stage_times(report)
    return {"records": records, "warm": bool(records) and all(row["hit"] for row in records),
            "stages_ms": {stage: stages.get(stage, 0) for stage in sorted(CALIBRATION_STAGES)}}


def compare_calibration(expected, actual):
    def profiles(state):
        return Counter(json.dumps({field: row[field] for field in PROFILE_FIELDS}, sort_keys=True)
                       for row in state["records"])

    before, after = profiles(expected), profiles(actual)
    return {"matched": expected["warm"] and actual["warm"] and before == after,
            "missing_profiles": [json.loads(row) for row in (before - after).elements()],
            "extra_profiles": [json.loads(row) for row in (after - before).elements()],
            "captured": expected, "scored": actual}


def task_envelopes(replay):
    total = Counter()
    for graph in replay["graphs"].values():
        spans = defaultdict(list)
        for kind, _, _, begin, end in graph["tasks"]:
            spans[kind].append((begin, end))
        for kind, tasks in spans.items():
            total[kind] += max(end for _, end in tasks) - min(begin for begin, _ in tasks)
    return total


def stage_forecast(report, baseline, candidate, *, distributed=False):
    before, after = task_envelopes(baseline), task_envelopes(candidate)
    stages = stage_times(report)
    if distributed:
        for stage in sorted(CALIBRATION_STAGES):
            stages.setdefault(stage, 0)
    result = {}
    for stage, elapsed in stages.items():
        kind = next((kind for kind in STAGE_TASKS.get(stage, ()) if kind in before or kind in after), None)
        if kind:
            result[stage] = {"predicted_ms": max(0, elapsed + after[kind] - before[kind]), "basis": kind}
        else:
            basis = "warm_calibration" if stage in CALIBRATION_STAGES else "captured"
            result[stage] = {"predicted_ms": elapsed, "basis": basis}
    return result


def score_stages(forecast, report):
    actual = stage_times(report)
    result = {}
    for stage in sorted(forecast.keys() | actual.keys()):
        estimate = forecast.get(stage, {"predicted_ms": 0, "basis": "absent_from_capture"})
        measured = actual.get(stage, 0)
        result[stage] = estimate | {"measured_ms": measured, "error_ms": estimate["predicted_ms"] - measured}
    return result


def require_warm_capture(state, name):
    require(state["warm"], f"distributed capture {name} needs warm calibration; "
            "warm the paired fleet with the baseline build and recapture")
