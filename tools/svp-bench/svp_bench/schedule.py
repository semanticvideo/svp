"""Order of the builds in one comparison.

Each clip first gets the requested warm-up builds for both installs, which are
not measured: they fill the model, calibration, and file caches a first build
pays for. The measured builds then run in ABBA pairs (baseline, candidate,
candidate, baseline, ...), so a slow drift of the machine during the session,
such as heat or a background task, lands on both installs equally instead of
favoring whichever ran last.
"""

from dataclasses import dataclass

BASELINE = "baseline"
CANDIDATE = "candidate"


@dataclass(frozen=True)
class PlannedRun:
    clip_index: int
    arm: str
    repeat: int
    measured: bool


def plan_runs(clip_count: int, repeats: int, warmups: int) -> list[PlannedRun]:
    if clip_count < 1:
        raise ValueError("at least one clip is required")
    if repeats < 2:
        raise ValueError("at least two measured repeats per install are required to estimate noise")
    if warmups < 0:
        raise ValueError("warm-up count cannot be negative")

    runs: list[PlannedRun] = []
    for clip in range(clip_count):
        for warmup in range(warmups):
            runs.append(PlannedRun(clip, BASELINE, warmup, False))
            runs.append(PlannedRun(clip, CANDIDATE, warmup, False))
        for repeat in range(repeats):
            order = (BASELINE, CANDIDATE) if repeat % 2 == 0 else (CANDIDATE, BASELINE)
            for arm in order:
                runs.append(PlannedRun(clip, arm, repeat, True))
    return runs
