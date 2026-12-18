"""Materialize committed inputs, execute real handlers, and compare exact bytes."""
from dataclasses import dataclass
from datetime import datetime
import json
from pathlib import Path
import shutil
from zipfile import ZipFile

from build import LEAF_ROOTS
from capture import CAPTURE_NAME, events, measurement_environment
from common import command, native, read, require, write
from identity import chunk_equal, compare, strict, STREAM_BLOCK_BYTES

# Nested graphs block these production stage handlers. Their results must be
# checked by the wrapper's own dispatch adapter when re-executing that wrapper.
NESTED = {
    "depth.canonical_frames": {"depth.frame_batch"},
    "embedding.text": {"embed.text_batch", "embed.keyframe_batch"},
    "ocr.observations": {"ocr.crop_batch"},
    "audio.transcribe": {"asr.chunk_batch", "diarize.window"},
}
# These handlers serialize absolute staging paths into the committed state.
FIXED_STAGING = {"color.timeline", "audio.extract", "audio.transcribe"}


@dataclass(frozen=True)
class Unit:
    spec: dict
    result: dict
    path: Path
    offset: int
    executor: str

    @property
    def task(self):
        return self.spec["task_id"]

    @property
    def kind(self):
        return self.spec["task_type"]

    def row(self):
        return {"result": self.result, "payload": str(self.path), "offset": self.offset}

    def stage_row(self):
        row = {"result": self.result, "trace": str(self.path), "offset": self.offset}
        scope = self.spec["parameters"].get("staging_scope")
        if scope is not None:
            row["scope"] = scope
        return row

    def outputs(self):
        position = self.offset
        for ref in self.result["outputs"]:
            yield ref, position
            position += ref["bytes"]


def graph_units(case, graph):
    trace = case / "trace" / graph["receipt"]["file"]
    specs = {node["spec"]["task_id"]: node["spec"] for node in graph["plan"]}
    return {row["result"]["task_id"]: Unit(specs[row["result"]["task_id"]], row["result"],
                                         trace, row["offset"], row["executor"])
            for row in graph["units"]}


def stage_state(unit, name):
    with unit.path.open("rb") as stream:
        outputs = list(unit.outputs())
        ref, offset = outputs[0]
        require(ref["role"] == "stage_manifest", f"not a stage manifest: {unit.task}")
        stream.seek(offset)
        manifest = json.loads(stream.read(ref["bytes"]))
        field, = [row for row in manifest["states"] if row["name"] == name]
        ref, offset = outputs[field["output"]]
        stream.seek(offset)
        return json.loads(stream.read(ref["bytes"]))


def copy_payload(source, offset, size, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    with source.open("rb") as first, path.open("xb") as second:
        first.seek(offset)
        remaining = size
        while remaining:
            block = first.read(min(remaining, STREAM_BLOCK_BYTES))
            require(block, f"truncated captured input: {source}")
            second.write(block)
            remaining -= len(block)


def compare_unit(expected, actual):
    require(expected.result["outputs"] == actual.result["outputs"] and
            expected.result["output_digest"] == actual.result["output_digest"],
            f"output references changed: {expected.task}")
    size = sum(item["bytes"] for item in expected.result["outputs"])
    with expected.path.open("rb") as first, actual.path.open("rb") as second:
        first.seek(expected.offset)
        second.seek(actual.offset)
        require(chunk_equal(first, second, size) and not second.read(1),
                f"output bytes changed: {expected.task}")


def asset_index(units):
    return {ref["blake3"]: (unit.path, offset, ref["bytes"]) for unit in units.values()
            for ref, offset in unit.outputs()}


def leaf_request(specs, assets, video, scratch, tools):
    inputs = {}
    for spec in specs:
        for name, ref in spec["inputs"].items():
            key = ref["blake3"]
            if name == "source":
                inputs[key] = str(video)
            else:
                path = scratch / "inputs" / key
                if not path.exists():
                    copy_payload(*assets[key], path)
                inputs[key] = str(path)
    request = {"scratch": str(scratch), "inputs": inputs, "jobs": [{"spec": spec} for spec in specs],
               "ffmpeg": tools["ffmpeg"]["path"]}
    if "sherpa" in tools:
        request["sherpa"] = tools["sherpa"]["path"]
    return request


def leaf_result(spec, row, outputs, destination):
    task = spec["task_id"]
    require(row["task"] == task and row["result"]["task_id"] == task, f"unexpected leaf output: {task}")
    payload = destination / "actual"
    with payload.open("xb") as combined:
        for ref in row["result"]["outputs"]:
            with (outputs / ref["blake3"]).open("rb") as source:
                shutil.copyfileobj(source, combined, length=STREAM_BLOCK_BYTES)
    return Unit(spec, row["result"], payload, 0, ""), row["elapsed_ms"]


def dependency_ids(specs, spec):
    waiting = list(spec["depends_on"])
    needed = set()
    while waiting:
        task = waiting.pop()
        if task not in needed:
            require(task in specs, f"missing prerequisite {task} for {spec['task_id']}")
            needed.add(task)
            waiting.extend(specs[task]["depends_on"])
    return needed


def prerequisites(units, spec):
    needed = dependency_ids({task: unit.spec for task, unit in units.items()}, spec)
    return [unit for task, unit in units.items() if task in needed]


def stage_request(report, video, tools, scratch, units):
    request = {"source": str(video), "scratch": str(scratch),
               "threads": report["thread_plan"]["plan"],
               "ffmpeg": tools["ffmpeg"]["path"], "ffprobe": tools["ffprobe"]["path"], "before": []}
    if "sherpa" in tools:
        request["sherpa"] = tools["sherpa"]["path"]
    inventory = next((unit for unit in units.values() if unit.kind == "inventory.media_ingest"), None)
    if inventory:
        request["probe"] = stage_state(inventory, "foundation")["probe"]
    return request


def planner_request(request, main, units):
    inventory = next(node["spec"] for node in main["plan"]
                     if node["spec"]["task_type"] == "inventory.media_ingest")
    windows = [unit.spec for unit in units.values() if unit.kind == "track.window"]
    ocr = sorted((unit.spec for unit in units.values() if unit.kind == "ocr.frame_batch"),
                 key=lambda spec: spec["task_id"])
    return request | {
        "plan_only": True, "session": inventory["build_session_id"],
        "build_inputs_blake3": inventory["parameters"]["build_inputs_blake3"],
        **({"source_ref": windows[0]["inputs"]["source"]} if windows else {}),
        "ocr": ocr,
    }


def recorded_staging(units, capture_scratch):
    color = next(unit for unit in units.values() if unit.kind == "color.timeline")
    paths = stage_state(color, "foundation")["foundation_color_staging"]["staging_paths"].values()
    roots = {path.relative_to(capture_scratch).parts[0]
             for value in paths if (path := Path(value)).is_relative_to(capture_scratch)}
    require(len(roots) <= 1, "ambiguous recorded staging path")
    return next(iter(roots), None)


def fixed_staging(capture_scratch, name):
    require(capture_scratch.resolve(strict=True) == capture_scratch and name.startswith("svp-builder-")
            and Path(name).name == name, "invalid recorded private staging path")
    root = capture_scratch / name
    require(not root.exists() and not root.is_symlink(), f"recorded staging path is occupied: {root}")
    return root


def compare_stage_evidence(validator, case, output, windows, kind):
    if kind == "tracking.visual_entities" and windows:
        actual = read(output / "inline-windows.json")
        for first, second in zip(windows, actual, strict=True):
            require({k: v for k, v in first.items() if k != "file"} ==
                    {k: v for k, v in second.items() if k != "file"},
                    "inline tracking frame evidence changed")
            with (case / "trace" / first["file"]).open("rb") as old, (
                output / "inline" / second["file"]
            ).open("rb") as new:
                require(chunk_equal(old, new), "inline tracking bytes changed")
    if kind == "package.write":
        result = compare(validator, case / "package.svp", output / "replayed.svp")
        write(output / "identity.json", result)
        require(result["normalized"], f"replayed package identity failed: {result}")


def run_stage(config, spec, expected, case, report, video, scratch, main_units, all_units,
              graphs, source_commit, capture_scratch, recorded_path, tools, windows):
    kind = spec["task_type"]
    request = stage_request(report, video, tools, scratch, all_units)
    before = prerequisites(main_units, spec)
    request.update(spec=spec, before=[unit.stage_row() for unit in before], source_commit=source_commit)
    staging = None
    if kind in FIXED_STAGING and recorded_path:
        staging = fixed_staging(capture_scratch, recorded_path)
        request["stage"] = str(staging)
    if kind == "package.entities":
        # Pin the creation input. Output bytes still have to match exactly.
        with ZipFile(case / "package.svp") as archive:
            utc = json.loads(archive.read("manifest.json"))["created_utc"]
        request["clock_epoch"] = int(datetime.fromisoformat(utc).timestamp())
    if kind in {"package.validation", "package.write"}:
        request.update(package=str(scratch / "replayed.svp"), rebuild_draft=kind == "package.write")
    if kind == "ocr.observations":
        request["ocr"] = sorted((unit.spec for unit in before if unit.kind == "ocr.frame_batch"),
                                key=lambda spec: spec["task_id"])
    if kind == "tracking.visual_entities" and any(unit.kind == "track.window" for unit in before):
        request.update(session=spec["build_session_id"], source_ref=source_commit)
    types = NESTED.get(kind, set())
    request["nested"] = [[all_units[node["spec"]["task_id"]].stage_row() | {
        "spec": node["spec"], "ordinals": node["ordinals"],
    } for node in graph["plan"]] for graph in graphs
        if graph["plan"] and graph["plan"][0]["spec"]["task_type"] in types]
    try:
        if kind == "tracking.visual_entities" and windows:
            inline = scratch / "inline"
            inline.mkdir()
            env = measurement_environment(inline, config.capture_bytes)
            with (scratch / "inline.log").open("wb") as log:
                answer = json.loads(command([config.helper("tasks")], env=env, stderr=log,
                                            input=json.dumps(request).encode()))
            actual = sorted((row for event, row in events(scratch / "inline.log")
                             if event == "inline_window"), key=lambda row: row["ordinal"])
            require(len(actual) == len(windows) and
                    all(row["count"] == len(actual) and row["ordinal"] == i for i, row in enumerate(actual)),
                    "incomplete inline tracking rerun")
            for row in actual:
                require(CAPTURE_NAME.fullmatch(row["file"]), "invalid inline trace name")
                native(config.helper("capture"), row, inline / row["file"])
            write(scratch / "inline-windows.json", actual)
        else:
            answer = native(config.helper("tasks"), request)
    finally:
        if staging and staging.exists():
            shutil.rmtree(staging)
    result = Unit(spec, answer["result"], scratch / "actual", 0, "")
    if expected is not None:
        compare_unit(expected, result)
        compare_stage_evidence(config.binary("svp-validator"), case, scratch, windows, kind)
    elif kind == "package.write":
        strict(config.binary("svp-validator"), scratch / "replayed.svp")
    return result, answer["elapsed_ms"]
