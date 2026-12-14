"""Price committed inputs and replay the production scheduler in virtual time."""
from collections import Counter, defaultdict
from statistics import median

from capture import events
from common import native, require
from tasks import NESTED, graph_units

# Both clocks use a common epoch per graph. Round the boundaries before
# subtraction so a chain of sub-millisecond tasks does not accumulate drift.
MICROSECONDS_PER_MILLISECOND = 1000
POLICY_KEYS = ("lease_ms", "lease_factor", "heartbeat_ms", "deadline_ms",
               "deadline_factor", "attempt_limit")
COMMIT_IDENTITY = ("task_type", "task_type_version", "cache_key", "inputs", "parameters", "model_refs")


def graph_type(graph):
    return graph["plan"][0]["spec"]["task_type"]


def is_main(graph):
    return any(node["spec"]["task_type"] == "inventory.media_ingest" for node in graph["plan"])


def attempts(log):
    result = defaultdict(dict)
    for kind, row in events(log):
        if kind == "attempt":
            key = (row["session"], row["task"], row["lease"], row["executor"])
            result[key][row["event"]] = row
    return result


def schedule_input(graph, telemetry, units):
    specs = {node["spec"]["task_id"]: node["spec"] for node in graph["plan"]}
    grants = {row["lease"]: row for row in graph["events"] if row["event"] == "leased"}
    require(grants, "production graph has no leases")
    begin = min(row["wall_us"] for row in grants.values())

    def timestamp(row):
        return round((row["wall_us"] - begin) / MICROSECONDS_PER_MILLISECOND)

    states = {row["id"]: {"id": row["id"], "capacity": [[0, row["slots"]]], "first": {},
                          "declined": [], "dynamic": row["dynamic"], "quarantine": row["quarantine"]}
              for row in graph["header"]["executors"]}
    fees, observed = defaultdict(lambda: defaultdict(list)), {}
    for grant in grants.values():
        task, executor = grant["task"], grant["executor"]
        spec = specs[task]
        lane = states[executor]
        telemetry_row = telemetry[(spec["build_session_id"], task, grant["lease"], executor)]["leased"]
        start = timestamp(grant)
        slots = telemetry_row["slots"]
        if slots != lane["capacity"][-1][1]:
            lane["capacity"].append([start, slots])
        kind = spec["task_type"]
        ready = start if not lane["capacity"][0][1] or kind == "track.window" else 0
        lane["first"][kind] = min(lane["first"].get(kind, ready), ready)
    for row in graph["events"]:
        if row["event"] not in ("committed", "rejected"):
            continue
        grant = grants[row["lease"]]
        task, executor = row["task"], row["executor"]
        spec = specs[task]
        lane = states[executor]
        start, end = timestamp(grant), timestamp(row)
        observations = telemetry[(spec["build_session_id"], task, row["lease"], executor)]
        if row["event"] == "rejected":
            lane["declined"].append([task, end - start, row["detail"]])
            continue
        require("committed" in observations and row["attempt"] == units[task].result["attempt"] and
                task not in observed and units[task].executor == executor, f"inconsistent commit: {task}")
        kind = spec["task_type"]
        observed[task] = (executor, end - start)
        fees[kind][executor].append(end - start)
    require(set(observed) == set(specs), "unpriced production tasks or resumed capture")
    costs = defaultdict(dict)
    for task, (original, duration) in observed.items():
        rates = fees[specs[task]["task_type"]]
        original_median = median(rates[original])
        for executor, samples in rates.items():
            costs[executor][task] = (duration if executor == original else
                                     round(duration * median(samples) / original_median)
                                     if original_median else round(median(samples)))
    eligible = [state for executor, state in states.items() if executor in costs or state["declined"]]
    unpriced = sorted(states.keys() - costs.keys())
    for state in eligible:
        costs.setdefault(state["id"], {})
    return {"header": graph["header"], "plan": graph["plan"], "executors": eligible,
            "costs": costs, "unpriced_executors": unpriced}, observed


def reprice(request, observed, additions, compute_change, plan):
    costs = request["costs"]
    for task, change in compute_change.items():
        if not change or task not in observed:
            continue
        executor, duration = observed[task]
        new_duration = max(0, duration + change)
        for lane in costs.values():
            if task in lane:
                lane[task] = round(lane[task] * new_duration / duration if duration else new_duration)
    if plan is None:
        return
    previous = {node["spec"]["task_id"]: node for node in request["plan"]}
    template = next(node for node in previous.values() if node["spec"]["task_type"] == "inventory.media_ingest")
    coordinator, = [lane for lane in request["executors"] if template["spec"]["task_id"] in costs[lane["id"]]]
    converted = []
    for node in plan:
        spec = node["spec"]
        task = spec["task_id"]
        prior = previous.get(task)
        if prior is not None:
            actual_spec = additions[task][0].spec if task in additions else prior["spec"]
            require(all(spec[key] == actual_spec[key] for key in COMMIT_IDENTITY),
                    f"planner changed committed inputs without executing them: {task}")
        else:
            require(task in additions and "staging_scope" in spec["parameters"],
                    f"no executor for the candidate task {task}")
            coordinator["first"].setdefault(spec["task_type"], 0)
            costs[coordinator["id"]][task] = round(additions[task][1])
        converted.append({key: (prior or template)[key] for key in POLICY_KEYS} | node)
    request["plan"] = converted


def worker_pairing(executor):
    # OCR and tracking can have separate executor lanes on one paired Mac.
    if executor.startswith("worker."):
        return executor.removeprefix("worker.").split(".", 1)[0]
    return None


def compute_delta(original, coordinator_ms, worker_ms):
    pairing = worker_pairing(original.executor)
    if pairing is None:
        candidate_ms = coordinator_ms
    else:
        require(pairing in worker_ms, f"no same-executor candidate timing for {original.task}")
        candidate_ms = worker_ms[pairing]
    return candidate_ms - original.result["execution"]["timing_ms"]["compute"]


def price_holdout(costs, task, coordinator_ms, worker_ms, nested_ms):
    """Use only independently measured candidate service on each eligible Mac."""
    omitted = []
    for executor, lane in costs.items():
        if task not in lane:
            continue
        pairing = worker_pairing(executor)
        if pairing is not None:
            if pairing not in worker_ms:
                del lane[task]
                omitted.append(executor)
                continue
            lane[task] = round(worker_ms[pairing] + nested_ms)
        else:
            lane[task] = round(coordinator_ms + nested_ms)
    require(any(task in lane for lane in costs.values()),
            f"no candidate timing for a recorded executor of held-out task {task}")
    return omitted


def replay(config, case, graphs, baseline=None, replacements=None, plan=None, withheld=(), worker_prices=None):
    replacements = replacements or {}
    worker_prices = worker_prices or {}
    telemetry = attempts(case / "builder.log")
    graphs = [g for g in graphs if g["plan"]]
    mains = [g for g in graphs if is_main(g)]
    main, = mains
    ordered = [g for g in graphs if g is not main] + [main]
    baseline = baseline or {}
    nested_elapsed = Counter()
    nested_delta = Counter()
    nested_candidate = Counter()
    results = {}
    for graph in ordered:
        original_units = graph_units(case, graph)
        units = dict(original_units)
        request, observed = schedule_input(graph, telemetry, units)
        key = graph["receipt"]["file"]
        active = {task: value for task, value in replacements.items() if task in units}
        for task, (unit, _) in active.items():
            units[task] = unit
        changed_cost = {}
        if graph is main:
            for node in request["plan"]:
                spec = node["spec"]
                task, kind = spec["task_id"], spec["task_type"]
                owner_delta = nested_delta[kind]
                if task in active and task not in withheld:
                    delta = compute_delta(original_units[task], active[task][1], worker_prices.get(task, {}))
                    changed_cost[task] = delta + nested_elapsed[kind] + owner_delta
                elif owner_delta:
                    changed_cost[task] = owner_delta
            if plan is not None:
                for node in plan:
                    task = node["spec"]["task_id"]
                    if task in replacements:
                        units[task] = replacements[task][0]
            reprice(request, observed, replacements, changed_cost, plan)
        else:
            for task, (_, elapsed) in active.items():
                if task not in withheld:
                    changed_cost[task] = compute_delta(original_units[task], elapsed, worker_prices.get(task, {}))
            reprice(request, observed, replacements, changed_cost, None)
        omitted = {}
        for task in withheld:
            if task in active:
                nested = nested_candidate[units[task].kind] if graph is main else 0
                omitted[task] = price_holdout(request["costs"], task, active[task][1],
                                              worker_prices.get(task, {}), nested)
        request["outputs"] = [units[node["spec"]["task_id"]].row() for node in request["plan"]]
        answer = native(config.helper("replay"), request)
        require(answer["committed"] == len(request["plan"]), f"not all tasks replayed: {case.name}/{key}")
        answer["reassigned"] = sum(task in observed and observed[task][0] != executor
                                     for _, task, executor, _, _ in answer["tasks"])
        answer["unpriced_executors"] = request["unpriced_executors"]
        answer["recorded_rejections"] = graph["rejections"]
        answer["heldout_unpriced_executors"] = omitted
        answer["recorded_ms"] = max(end for _, end in observed.values()) if len(units) == 1 else round(
            (max(row["wall_us"] for row in graph["events"]) -
             min(row["wall_us"] for row in graph["events"] if row["event"] == "leased")) /
            MICROSECONDS_PER_MILLISECOND)
        results[key] = answer
        if graph is not main and key in baseline:
            owners = [owner for owner, types in NESTED.items() if graph_type(graph) in types]
            require(len(owners) == 1, f"no owner for nested graph: {graph_type(graph)}")
            nested_elapsed[owners[0]] += answer["recorded_ms"]
            nested_delta[owners[0]] += answer["wall"] - baseline[key]["wall"]
            nested_candidate[owners[0]] += answer["wall"]
    return {"graphs": results, "main": main["receipt"]["file"]}
