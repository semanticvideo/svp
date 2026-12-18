"""Build cases and verify the coordinator's sealed measurement streams."""
from collections import Counter
import json
import os
from pathlib import Path
import re
import shutil

from common import command, digest, native, read, require

# Coordinator scheduler and inline tracker both use MeasurementFile names.
CAPTURE_NAME = re.compile(r"capture-[A-Za-z0-9-]+")
MEASURE_PREFIX = "SVP_MEASURE "
JSON_EVENTS = {"graph_started", "graph_closed", "inline_window", "track_detail", "attempt", "task_work", "capacity"}


def events(log):
    with log.open() as stream:
        for line in stream:
            if MEASURE_PREFIX in line:
                kind, _, value = line.split(MEASURE_PREFIX, 1)[1].strip().partition(" ")
                if kind == "graph_open":
                    yield kind, value
                elif kind in JSON_EVENTS:
                    yield kind, json.loads(value)


def measurement_environment(trace, budget):
    environment = os.environ.copy()
    for variable in ("SVP_MEASURE", "SVP_MEASURE_DIR", "SVP_MEASURE_MAX_BYTES", "SVP_MEASURE_CAPACITY"):
        environment.pop(variable, None)
    if trace is not None:
        environment.update(SVP_MEASURE="1", SVP_MEASURE_DIR=str(trace))
        if budget is not None:
            environment["SVP_MEASURE_MAX_BYTES"] = str(budget)
    return environment


def run_build(config, case, video, executions, *, distributed=False, measure=True):
    case.mkdir(mode=0o700)
    temp = executions / case.name
    temp.mkdir(mode=0o700)
    trace = case / "trace" if measure else None
    if trace is not None:
        trace.mkdir(mode=0o700)
    environment = measurement_environment(trace, config.capture_bytes)
    environment["TMPDIR"] = str(temp)
    args = [config.binary("svp-builder"), "build", "--fresh", "--progress", "plain",
            "--run-report", case / "report.json", "--out", case / "package.svp"]
    if distributed:
        args.append("--distributed")
        environment["SVP_MEASURE_CAPACITY"] = "1"
    with (case / "builder.log").open("xb") as log:
        command([*args, video], env=environment, stdout=log, stderr=log)
    report = read(case / "report.json")
    require(report["status"] == "succeeded" and report["exit_code"] == 0, f"failed build: {case}")
    require(not any(worker["failed_attempts"] for worker in report["workers"]),
            f"failed worker attempts: {case}")
    return report


def verify_streams(binary, case):
    graphs, windows, opened, started = [], [], [], []
    for kind, value in events(case / "builder.log"):
        if kind == "graph_started":
            started.append(value["graph_id"])
        elif kind == "graph_open":
            opened.append(value)
        elif kind == "graph_closed":
            graphs.append(value)
        elif kind == "inline_window":
            windows.append(value)
    require(graphs and Counter(opened) == Counter(row["file"] for row in graphs),
            f"unclosed or missing graph in {case}")
    receipts = graphs + windows
    names = [row["file"] for row in receipts]
    require(len(set(names)) == len(names) and all(CAPTURE_NAME.fullmatch(name) for name in names),
            f"invalid stream names in {case}")
    require(set(names) == {path.name for path in (case / "trace").iterdir()},
            f"unsealed stream in {case}")
    windows.sort(key=lambda row: row["ordinal"])
    require(all(i == row["ordinal"] and row["count"] == len(windows) for i, row in enumerate(windows)),
            f"incomplete inline windows in {case}")
    verified = [native(binary, row, case / "trace" / row["file"]) | {"receipt": row}
                for row in graphs]
    require(len(set(started)) == len(started) and
            Counter(started) == Counter(row["header"]["graph_id"] for row in verified),
            f"missing scheduler capture stream in {case}")
    for row in windows:
        native(binary, row, case / "trace" / row["file"])
    production = [row for row in verified if not row["calibration"]]
    counts = Counter(node["spec"]["task_type"] for row in production for node in row["plan"])
    require(counts["inventory.media_ingest"] == 1, f"missing or ambiguous main graph: {case}")
    tracking_details = sum(kind == "track_detail" for kind, _ in events(case / "builder.log"))
    if not counts["track.window"]:
        require(len(windows) == tracking_details, f"incomplete inline tracking capture: {case}")
    validate_work(case, production)
    return {"graphs": production, "windows": windows, "types": dict(counts)}


def validate_work(case, graphs):
    work = {}
    for kind, row in events(case / "builder.log"):
        if kind == "task_work":
            key = (row["session"], row["task"], row["attempt"], row["worker_session"])
            require(key not in work, f"duplicate task work record: {key}")
            work[key] = row
    for graph in graphs:
        specs = {node["spec"]["task_id"]: node["spec"] for node in graph["plan"]}
        for row in graph["units"]:
            result = row["result"]
            spec = specs[result["task_id"]]
            key = (spec["build_session_id"], spec["task_id"], result["attempt"],
                   result["execution"]["worker_session_id"])
            # The coordinator trace contains the actual remote TaskResult and
            # lease. The remote worker's own task_work log stays on that Mac.
            if row["executor"].startswith("worker.") and key not in work:
                continue
            require(key in work, f"missing local task work record: {key}")
            measured = work[key]
            require(measured["status"] == "succeeded" and measured["type"] == spec["task_type"] and
                    measured["cache_key"] == spec["cache_key"] and
                    measured["output_bytes"] == sum(ref["bytes"] for ref in result["outputs"]) and
                    measured["compute_ms"] == result["execution"]["timing_ms"]["compute"],
                    f"task work differs from the committed result: {key}")


def evidence(case):
    return {str(path.relative_to(case)): digest(path) for path in sorted(case.rglob("*"))
            if path.is_file() and not path.name.endswith(".log")} | {
                "builder.log": digest(case / "builder.log")}


def recorded_tools(report):
    tools = report["runtime_tools"]
    selected = {}
    for key in ("ffmpeg", "ffprobe"):
        path = shutil.which(tools[key]["path"])
        require(path, f"cannot locate the builder's {key}: {tools[key]['path']}")
        selected[key] = Path(path).resolve(strict=True)
    sherpa = tools.get("sherpa_onnx", {})
    if sherpa.get("loaded"):
        selected["sherpa"] = Path(sherpa["path"]).resolve(strict=True)
    return {key: {"path": str(path), "sha256": digest(path)} for key, path in selected.items()}
