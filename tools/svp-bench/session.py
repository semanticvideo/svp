"""Capture and seal baseline evidence; qualify benchmark inputs on reuse."""
from pathlib import Path
import time

import decoder
import identity
from build import build, reach, sources
from capture import evidence, recorded_tools, run_build, verify_streams
from common import digest, read, require, write
from forecast import calibration
from schedule import is_main, replay
from tasks import graph_units, recorded_staging

# Change this when the evidence schema changes. Old receipts fail closed.
FORMAT_VERSION = 5


def seal(root, name, payload):
    document = {"format": FORMAT_VERSION, "sealed_ns": time.time_ns(), **payload}
    proof = write(root / f"{name}.json", document)
    with (root / f"{name}.sha256").open("x") as stream:
        stream.write(proof + "\n")
    return proof


def open_seal(root, name, expected_hash=None):
    json_path = root / f"{name}.json"
    require((root / f"{name}.sha256").read_text().strip() == digest(json_path),
            f"{name} digest mismatch: {root}")
    if expected_hash:
        require(digest(json_path) == expected_hash, f"{name} no longer matches the prediction")
    value = read(json_path)
    require(value["format"] == FORMAT_VERSION, f"unsupported {name} format")
    return value


def capture(config, root, work, distributed):
    build(config, root / "compile.log")
    before = sources(config.checkout)
    reachable = reach(config)
    toolchain = config.toolchain_receipt()
    videos = config.video_receipt()
    cases = {}
    for name, video in config.videos.items():
        print(f"Capturing {name}", flush=True)
        case = root / name
        report = run_build(config, case, video, work, distributed=distributed)
        tools = recorded_tools(report)
        identity.strict(config.binary("svp-validator"), case / "package.svp")
        write(case / "eof.json", decoder.evidence(case / "package.svp", video, tools))
        trace = verify_streams(config.helper("capture"), case)
        write(case / "graphs.json", trace)
        write(case / "replay.json", replay(config, case, trace["graphs"]))
        main, = [graph for graph in trace["graphs"] if is_main(graph)]
        staging = recorded_staging(graph_units(case, main), work / name)
        cases[name] = {"evidence": evidence(case), "tools": tools, "scratch": str(work / name),
                       "staging": staging}
        if distributed:
            cases[name]["calibration"] = calibration(case / "builder.log", report)
    require(before == sources(config.checkout) and toolchain == config.toolchain_receipt() and
            videos == config.video_receipt(), "capture inputs changed during execution")
    proof = seal(root, "capture", {"distributed": distributed, "cases": cases,
                                    "sources": before, "reach": reachable, "binaries": toolchain,
                                    "videos": videos})
    print(f"Capture sealed {proof}", flush=True)


def baseline(config, root, expected_hash=None):
    capture_record = open_seal(root, "capture", expected_hash)
    require(capture_record["videos"] == config.video_receipt(), "video manifest or source bytes changed")
    for name, item in capture_record["cases"].items():
        case = root / name
        require(evidence(case) == item["evidence"], f"baseline evidence changed: {name}")
        for tool in item["tools"].values():
            path = Path(tool["path"])
            require(path.is_absolute() and digest(path) == tool["sha256"],
                    f"baseline decoder or runtime library changed: {path}")
    return capture_record
