"""Decides whether a timing difference is real or run-to-run noise.

A difference counts only when the two installs' runs do not overlap at all:
every candidate run is faster (or slower) than every baseline run. If both
installs ran the same code, all orderings of the runs would be equally
likely, so a complete split happens by chance with probability
2 / C(n + m, n). A split is reported only when that chance is below
SIGNIFICANCE; with fewer repeats a clean split is reported as too few
repeats to decide, never as a result.

Medians and the noise column (the widest spread between one install's
repeats) describe the size of a difference; they do not decide it.
"""

from dataclasses import dataclass
from math import comb
from statistics import median
from typing import Optional

# Conventional 5% significance level: the largest accepted chance that
# unchanged code is reported as faster or slower in one row.
SIGNIFICANCE = 0.05

FASTER = "faster"
SLOWER = "slower"
WITHIN_NOISE = "within noise"
TOO_FEW_REPEATS = "too few repeats to decide"
ONLY_BASELINE = "baseline only"
ONLY_CANDIDATE = "candidate only"


@dataclass(frozen=True)
class Comparison:
    baseline_median: Optional[float]
    candidate_median: Optional[float]
    delta: Optional[float]
    noise: Optional[float]
    verdict: str


def chance_of_complete_split(baseline_count: int, candidate_count: int) -> float:
    """Probability that identical code splits completely, in either direction."""
    return 2 / comb(baseline_count + candidate_count, baseline_count)


def repeats_needed() -> int:
    """Fewest repeats per install at which a complete split can be significant."""
    repeats = 1
    while chance_of_complete_split(repeats, repeats) >= SIGNIFICANCE:
        repeats += 1
    return repeats


def compare(baseline: list[float], candidate: list[float]) -> Comparison:
    if not baseline and not candidate:
        raise ValueError("nothing to compare")
    if not candidate:
        return Comparison(median(baseline), None, None, None, ONLY_BASELINE)
    if not baseline:
        return Comparison(None, median(candidate), None, None, ONLY_CANDIDATE)

    base, cand = median(baseline), median(candidate)
    noise = max(max(baseline) - min(baseline), max(candidate) - min(candidate))
    if max(candidate) < min(baseline):
        direction = FASTER
    elif min(candidate) > max(baseline):
        direction = SLOWER
    else:
        return Comparison(base, cand, cand - base, noise, WITHIN_NOISE)

    if chance_of_complete_split(len(baseline), len(candidate)) >= SIGNIFICANCE:
        return Comparison(base, cand, cand - base, noise, TOO_FEW_REPEATS)
    return Comparison(base, cand, cand - base, noise, direction)
