"""Reads the timings a builder run report records.

A stage can run more than once in a build; its time is the sum of its spans,
matching the builder's own `wall_ms_sum`.
"""

import json
from dataclasses import dataclass
from pathlib import Path

TOTAL = "total"


@dataclass(frozen=True)
class RunTimings:
    stage_ms: dict[str, int]
    total_ms: int
    # This Mac's process and its child processes; worker Macs are not included.
    peak_rss_bytes: int
    cpu_ms: int
    # Time worker Macs spent on this build's tasks; zero for a local build.
    worker_busy_ms: int


def read_timings(report_path: Path) -> RunTimings:
    report = json.loads(report_path.read_text())
    stage_ms: dict[str, int] = {}
    for entry in report["stages"]:
        stage_ms[entry["stage"]] = stage_ms.get(entry["stage"], 0) + sum(
            span["wall_ms"] for span in entry["spans"])
    process = report["process"]
    cpu_ms = sum(process.get(key, 0) for key in (
        "user_cpu_ms", "system_cpu_ms", "children_user_cpu_ms", "children_system_cpu_ms"))
    worker_busy_ms = sum(worker.get("busy_ms", 0) for worker in report.get("workers", [])
                         if not worker.get("this_mac"))
    return RunTimings(stage_ms, report["total_wall_ms"], process["peak_rss_bytes"], cpu_ms, worker_busy_ms)


def stage_order(timings: list[RunTimings]) -> list[str]:
    """Stages in the order builds ran them, then any a later build added."""
    order: dict[str, None] = {}
    for run in timings:
        for stage in run.stage_ms:
            order.setdefault(stage, None)
    return list(order)
