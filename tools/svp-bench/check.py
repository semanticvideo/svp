"""Run the affected candidate handlers and seal an independent prediction."""
from concurrent.futures import ThreadPoolExecutor
from collections import defaultdict
from pathlib import Path
import time

from build import CONTROL_ROOTS, LEAF_ROOTS, build, impact, reach, sources, stage_roots
from common import digest, native, read, require, write
from identity import strict
from schedule import COMMIT_IDENTITY, is_main, replay
from session import baseline, seal
from tasks import (Unit, asset_index, compare_stage_evidence, compare_unit, graph_units, leaf_request, leaf_result,
                   planner_request, run_stage, stage_request)
import workers

def directory(root, name):
    location = root / name
    location.mkdir(mode=0o700)
    return location


def task_selection(plan, old, affected, withheld):
    chosen = set()
    for node in plan:
        spec = node["spec"]
        task, kind = spec["task_id"], spec["task_type"]
        prior = old.get(task)
        if (kind in affected or kind in withheld or not prior or spec["depends_on"] != prior.spec["depends_on"] or
                any(spec[key] != prior.spec[key] for key in COMMIT_IDENTITY)):
            chosen.add(task)
    return chosen


def execute_leaves(config, args, mac, jobs, scratch):
    if not jobs:
        return []
    specs = [job["spec"] for job in jobs]
    assets, video, tools = (jobs[0][key] for key in ("assets", "video", "tools"))
    request = leaf_request(specs, assets, video, scratch, tools)
    if not mac.target:
        answer = native(config.helper("tasks"), request)
    else:
        paths = {}
        entries = {}
        for ref, name in request["inputs"].items():
            source = Path(name)
            target = Path("source") / video.name if source == video else Path("inputs") / ref
            paths[ref] = str(target)
            entries[str(target)] = source
        request.pop("sherpa", None)
        request.update(inputs=paths, scratch="output", ffmpeg=jobs[0]["matching_decoders"][mac.target]["ffmpeg"],
                       worker_models=mac.layout["models"])
        write(scratch / "request.json", request)
        entries["request.json"] = scratch / "request.json"
        answer = workers.execute(mac, config.helper("tasks"), args.remote_scratch, entries, scratch)
    rows = []
    for job, row in zip(jobs, answer, strict=True):
        unit, elapsed = leaf_result(job["spec"], row, scratch, job["scratch"])
        if job["expected"]:
            compare_unit(job["expected"], unit)
        rows.append((job, unit, elapsed, mac.target))
    return rows


def leaf_jobs(config, args, folder, video, all_units, plan, chosen, withheld, tools, machines):
    visible = {task: unit for task, unit in all_units.items() if unit.kind not in withheld}
    assets = asset_index(visible)
    matching = {mac.target: match for mac in machines if mac.target and
                (match := workers.matching_decoders(mac, tools))}
    candidate_specs = {node["spec"]["task_id"]: node["spec"] for node in plan}
    jobs = [{
        "spec": candidate_specs.get(task, unit.spec), "assets": assets, "video": video, "tools": tools,
        "expected": visible.get(task), "scratch": directory(folder, f"leaf-{index}"),
        "portable": unit.kind != "diarize.window", "matching_decoders": matching,
    } for index, (task, unit) in enumerate(all_units.items())
        if unit.kind in LEAF_ROOTS and (task in chosen or unit.kind in withheld)]
    assignments = workers.assign(jobs, machines)

    with ThreadPoolExecutor(max_workers=len(machines)) as pool:
        futures = [pool.submit(execute_leaves, config, args, mac, selected, directory(folder, f"lane-{index}"))
                   for index, (mac, selected) in enumerate(zip(machines, assignments, strict=True)) if selected]
        rows = [row for future in futures for row in future.result()]
    answer = {}
    measurements = []
    remote_groups = defaultdict(list)
    for job, unit, elapsed, target in rows:
        if target:
            remote_groups[target, unit.kind].append((job, unit, elapsed))
    anchors = []
    for (target, _), probes in remote_groups.items():
        # Use the longest measured candidate task as a paired anchor to limit
        # startup and timer noise. Price the other jobs from the same lane.
        comparable = [item for item in probes if machines[0].supports(item[0]["spec"])]
        require(comparable, f"no capacity for a coordinator price anchor for {probes[0][1].kind}")
        job, unit, remote_elapsed = max(comparable, key=lambda item: item[2])
        require(remote_elapsed > 0, f"non-positive candidate timing: {unit.task}")
        anchors.append((job | {"scratch": directory(folder, f"price-{len(anchors)}"), "anchor_worker": target}, unit, remote_elapsed))
    rates = {}
    for (_, local, local_elapsed, _), (job, remote, remote_elapsed) in zip(
        execute_leaves(config, args, machines[0], [job for job, _, _ in anchors],
                       directory(folder, "price-lane")), anchors, strict=True,
    ):
        compare_unit(remote, local)
        rates[job["anchor_worker"], remote.kind] = (remote.task, local_elapsed / remote_elapsed)
    for _, unit, elapsed, target in rows:
        anchor, rate = rates[target, unit.kind] if target else (None, 1.0)
        calibrated = elapsed * rate
        answer[unit.task] = (unit, calibrated)
        measurements.append({"task": unit.task, "kind": unit.kind, "mac": target, "anchor": anchor,
                             "measured_ms": elapsed, "coordinator_ms": calibrated})
    return answer, measurements


def run_case(config, args, root, folder, name, case_record, affected, withheld, machines):
    video = config.videos[name]
    tools = case_record["tools"]
    case = root / name
    strict(config.binary("svp-validator"), case / "package.svp")
    trace = read(case / "graphs.json")
    graphs = trace["graphs"]
    main, = [graph for graph in graphs if is_main(graph)]
    original = graph_units(case, main)
    all_units = {}
    for graph in graphs:
        units = graph_units(case, graph)
        require(not all_units.keys() & units.keys(), f"duplicate graph task IDs: {name}")
        all_units.update(units)
    source_commit = next((unit.spec["inputs"]["source"] for unit in all_units.values()
                          if "source" in unit.spec["inputs"]), None)
    if source_commit is None:
        source_commit = native(config.helper("tasks"), {"fingerprint": str(video)})
    plan = [{key: node[key] for key in ("spec", "lane", "ordinals")} for node in main["plan"]]
    missing_types = withheld - trace["types"].keys()
    replan = bool((CONTROL_ROOTS.keys() - {"scheduler"}) & set(affected) or missing_types)
    report = read(case / "report.json")
    if replan:
        visible = {task: unit for task, unit in all_units.items() if unit.kind not in withheld}
        request = stage_request(report, video, tools, folder, visible)
        plan = native(config.helper("tasks"), planner_request(request, main, visible))
        require(set(original) <= {node["spec"]["task_id"] for node in plan},
                f"candidate removed captured tasks: {name}; run a fresh capture")
    chosen = task_selection(plan, original, affected, withheld)
    chosen.update(task for task, unit in all_units.items() if unit.kind in affected)
    replacements, measurements = leaf_jobs(config, args, folder, video, all_units, plan, chosen, withheld, tools, machines)
    hidden = {task for task, unit in all_units.items() if unit.kind in withheld}
    committed = {task: unit for task, unit in original.items() if task not in hidden and task not in chosen}
    committed.update({task: unit for task, (unit, _) in replacements.items() if task in original})
    available = {task: unit for task, unit in all_units.items() if task not in hidden}
    available.update({task: unit for task, (unit, _) in replacements.items()})
    pending = {node["spec"]["task_id"]: node["spec"] for node in plan
               if node["spec"]["task_id"] in chosen and node["spec"]["task_id"] not in replacements}
    while pending:
        ready = [spec for spec in pending.values() if set(spec["depends_on"]) <= committed.keys()]
        require(ready, f"candidate graph has blocked prerequisites: {sorted(pending)}")
        for spec in ready:
            task, kind = spec["task_id"], spec["task_type"]
            require("staging_scope" in spec["parameters"], f"no candidate task adapter for {kind}")
            exact = original.get(task) if task not in hidden else None
            scratch = directory(folder, f"stage-{len(measurements)}")
            unit, elapsed = run_stage(config, spec, exact, case, report, video, scratch,
                                      committed, available, graphs, source_commit, Path(case_record["scratch"]),
                                      case_record["staging"], tools, trace["windows"])
            committed[task] = available[task] = unit
            replacements[task] = (unit, elapsed)
            measurements.append({"task": task, "kind": kind, "mac": None,
                                 "measured_ms": elapsed, "coordinator_ms": elapsed})
            del pending[task]
    require(not hidden - replacements.keys(), f"withheld inputs were skipped: {sorted(hidden - replacements.keys())}")
    base = read(case / "replay.json")
    candidate = replay(config, case, graphs, base["graphs"], replacements,
                       plan if replan else None, withheld=hidden)
    write(folder / "replay.json", candidate)
    write(folder / "measurements.json", measurements)
    baseline_ms = base["graphs"][base["main"]]["wall"]
    candidate_ms = candidate["graphs"][candidate["main"]]["wall"]
    predicted = report["total_wall_ms"] + candidate_ms - baseline_ms
    require(predicted >= 0, f"negative whole-build prediction: {name}")
    held = {task: unit for task, (unit, _) in replacements.items() if task in hidden}
    return {
        "baseline_instrumented_ms": report["total_wall_ms"], "baseline_replay_ms": baseline_ms,
        "candidate_replay_ms": candidate_ms, "predicted_ms": predicted,
        "measurements": len(measurements), "withheld": sorted(held),
        "new_tasks": sorted(replacements.keys() - all_units.keys()),
        "executed_types": sorted({row["kind"] for row in measurements}),
    }, held, all_units, trace["windows"]


def check(config, root, work, args):
    start = time.monotonic()
    reference = args.baseline.resolve(strict=True)
    captured = baseline(config, reference)
    build(config, root / "compile.log")
    candidate_sources = sources(config.checkout)
    binaries = config.toolchain_receipt()
    delta = impact(captured["reach"], reach(config), captured["sources"], candidate_sources)
    withheld = set(args.withhold)
    affected = delta["affected"]
    require(not delta["unmapped_files"],
            f"changed production code is outside the recorded task entries: {delta['unmapped_files']}")
    require(not delta["removed"], f"removed registered task types: {delta['removed']}")
    require(affected or withheld, "no reachable task change; use --withhold to test a recorded type")
    require(withheld <= set(stage_roots(config.checkout)) | LEAF_ROOTS.keys(),
            f"no adapter for withheld type: {sorted(withheld)}")
    write(root / "impact.json", delta | {"rerun_types": affected})
    machines, skipped = workers.discover(config, args.worker_builder if args.workers else False)
    write(root / "machines.json", {"usable": [{"target": mac.target, "cores": mac.cores, "bytes": mac.memory}
                                              for mac in machines], "skipped": skipped})
    forecast, comparisons = {}, {}
    for name, case_record in captured["cases"].items():
        print(f"Checking {name}", flush=True)
        forecast[name], held, original, windows = run_case(
            config, args, reference, directory(root, name), name, case_record, affected, withheld, machines)
        comparisons[name] = (held, original, windows)
    require(withheld <= {kind for result in forecast.values() for kind in result["executed_types"]},
            "a withheld task type was absent from all captured cases")
    require(sources(config.checkout) == candidate_sources and config.toolchain_receipt() == binaries,
            "candidate changed during the check")
    evidence_files = {"actual", "measurements.json", "replay.json", "impact.json", "machines.json",
                      "inline-windows.json", "replayed.svp"}
    files = [path for path in root.rglob("*") if path.is_file() and
             (path.name in evidence_files or path.parent.name == "inline")]
    evidence = {str(path.relative_to(root)): digest(path) for path in sorted(files)}
    proof = seal(root, "prediction", {
        "baseline": str(reference), "baseline_sha256": digest(reference / "capture.json"),
        "binaries": binaries, "sources": candidate_sources, "forecast": forecast,
        "evidence": evidence, "elapsed_ms": round((time.monotonic() - start) * 1000),
    })
    # Performance predictions are immutable before opening withheld task
    # outputs for the independent byte comparison.
    for name, (held, original, windows) in comparisons.items():
        for task, actual in held.items():
            compare_unit(original[task], actual)
            compare_stage_evidence(config.binary("svp-validator"), reference / name,
                                   actual.path.parent, windows, actual.kind)
    write(root / "comparison.json", {"prediction_sha256": proof, "withheld_exact": True})
    print(f"Prediction sealed {proof}", flush=True)
    for name, result in forecast.items():
        print(f"{name}: {result['predicted_ms'] / 1000:.3f} s, {result['measurements']} task reruns", flush=True)
