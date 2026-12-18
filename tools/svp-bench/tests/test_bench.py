import argparse
import os
from pathlib import Path
import signal
import subprocess
from types import SimpleNamespace
import tempfile
import time
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from capture import events, measurement_environment, verify_streams
from check import leaf_jobs, ready_leaves, task_selection
import common
from common import Config, digest
from decoder import compare_eof, decoder_window
from forecast import compare_calibration, require_warm_capture, score_stages, stage_forecast
from identity import (archive_headers, CENTRAL, END, LOCAL, ZIP32_LIMIT, ZIP64_END,
                      ZIP64_EXTRA_ID, ZIP64_LOCATOR, ZIP_EXTRA_HEADER, ZIP64_WORD)
from schedule import compute_delta, price_holdout, reprice, schedule_input
from session import baseline, open_seal, seal
from tasks import Unit, compare_unit, dependency_ids
from workers import Mac, assign, execute, matching_tools, ssh

# Bound a failed synchronization in the supervisor test. The stand-in
# decoder stays alive throughout this deadline unless the supervisor kills it.
WORKER_TEST_TIMEOUT_SECONDS = 5
WORKER_TEST_DECODER_SECONDS = 60


class CaptureTests(unittest.TestCase):
    def test_measurement_parser_accepts_plain_and_json_records(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "builder.log"
            log.write_text(
                'SVP_MEASURE phase_start demux\n'
                'SVP_MEASURE graph_open capture-1-2\n'
                'SVP_MEASURE graph_closed {"records": 3}\n'
            )
            self.assertEqual(list(events(log)), [
                ("graph_open", "capture-1-2"), ("graph_closed", {"records": 3}),
            ])

    def test_rejects_announced_graph_whose_stream_never_opened(self):
        with tempfile.TemporaryDirectory() as tmp:
            case = Path(tmp)
            (case / "trace").mkdir()
            (case / "trace/capture-1-2").touch()
            (case / "builder.log").write_text(
                'SVP_MEASURE graph_started {"graph_id": 0}\n'
                'SVP_MEASURE graph_started {"graph_id": 1}\n'
                'SVP_MEASURE graph_open capture-1-2\n'
                'SVP_MEASURE graph_closed {"file": "capture-1-2"}\n'
            )
            with patch("capture.native", return_value={"header": {"graph_id": 0}}):
                with self.assertRaisesRegex(ValueError, "missing scheduler capture stream"):
                    verify_streams(Path("helper"), case)

    def test_measurement_budget_ignores_inherited_values(self):
        with patch.dict("os.environ", {"SVP_MEASURE": "1", "SVP_MEASURE_DIR": "old",
                                       "SVP_MEASURE_MAX_BYTES": "16", "SVP_MEASURE_CAPACITY": "1"}):
            self.assertNotIn("SVP_MEASURE_MAX_BYTES", measurement_environment(Path("new"), None))
            self.assertEqual(measurement_environment(Path("new"), 128)["SVP_MEASURE_MAX_BYTES"], "128")
            self.assertNotIn("SVP_MEASURE_DIR", measurement_environment(None, 128))
            self.assertNotIn("SVP_MEASURE_CAPACITY", measurement_environment(None, 128))

    def test_baseline_verifies_saved_decoder_without_using_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            case = root / "case"
            case.mkdir()
            (case / "builder.log").touch()
            tool = root / "decoder"
            tool.write_bytes(b"decoder")
            tools = {"ffmpeg": {"path": str(tool.resolve()), "sha256": digest(tool)}}
            seal(root, "capture", {"videos": {}, "cases": {"case": {
                "tools": tools, "evidence": {"builder.log": digest(case / "builder.log")},
            }}})
            with patch.dict("os.environ", {"PATH": str(root / "missing")}):
                self.assertEqual(baseline(SimpleNamespace(video_receipt=dict), root)["cases"]["case"]["tools"], tools)
            tool.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "baseline decoder or runtime library changed"):
                baseline(SimpleNamespace(video_receipt=dict), root)

    def test_interruption_blocks_late_launch_and_registration(self):
        with patch.object(common, "INTERRUPTED", True), patch("common.subprocess.Popen") as spawn:
            with self.assertRaises(KeyboardInterrupt):
                common.command(["late"])
            spawn.assert_not_called()
        with patch.object(common, "INTERRUPTED", False), patch("common.signal_group") as signal_group, (
            patch("common.subprocess.Popen")
        ) as spawn:
            process = spawn.return_value.__enter__.return_value
            process.pid = 42

            def interrupted_after_spawn(*args, **kwargs):
                common.interrupt_groups()
                return spawn.return_value

            spawn.side_effect = interrupted_after_spawn
            with self.assertRaises(KeyboardInterrupt):
                common.command(["racing"])
            process.communicate.assert_not_called()
            signal_group.assert_any_call(process.pid, common.signal.SIGKILL)

    def test_manifest_paths_are_relative_to_the_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            build = root / "build"
            build.mkdir()
            (build / "CMakeCache.txt").write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={root}\n")
            media = root / "movie with spaces.mp4"
            media.touch()
            manifest = root / "videos.json"
            manifest.write_text('{"example": "movie with spaces.mp4"}')
            args = argparse.Namespace(checkout=root, build=build, output=root / "out",
                                      scratch=root / "scratch", manifest=manifest,
                                      jobs=None, capture_bytes=None)
            self.assertEqual(Config.load(args).videos, {"example": media})
            manifest.write_text('{"../escape": "movie with spaces.mp4"}')
            with self.assertRaisesRegex(ValueError, "invalid case name"):
                Config.load(args)


class EvidenceTests(unittest.TestCase):
    def test_seal_rejects_tampering(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            checksum = seal(root, "prediction", {"predicted_ms": 10})
            self.assertEqual(open_seal(root, "prediction", checksum)["predicted_ms"], 10)
            path = root / "prediction.json"
            path.write_text(path.read_text().replace("10", "20", 1))
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                open_seal(root, "prediction", checksum)
            (root / "prediction.sha256").write_text(digest(path))
            with self.assertRaisesRegex(ValueError, "no longer matches"):
                open_seal(root, "prediction", checksum)

    def test_exact_output_checks_bytes_even_if_references_match(self):
        with tempfile.TemporaryDirectory() as tmp:
            first, second = (Path(tmp) / name for name in ("first", "second"))
            first.write_bytes(b"prefixcommit")
            second.write_bytes(b"commit")
            spec = {"task_id": "task"}
            result = {"output_digest": "digest", "outputs": [{"bytes": len(b"commit")}]}
            expected = Unit(spec, result, first, len(b"prefix"), "executor")
            actual = Unit(spec, result, second, 0, "local")
            compare_unit(expected, actual)
            second.write_bytes(b"Commit")
            with self.assertRaisesRegex(ValueError, "bytes changed"):
                compare_unit(expected, actual)
            second.write_bytes(b"commit!")
            with self.assertRaisesRegex(ValueError, "bytes changed"):
                compare_unit(expected, actual)

    def test_zip_local_extract_version_and_member_bytes_remain_visible(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "package.zip"
            with ZipFile(path, "w") as archive:
                archive.writestr("payload", b"contents")
            with ZipFile(path) as archive:
                before = archive_headers(path, archive)
            with path.open("r+b") as stream:
                header = list(LOCAL.unpack(stream.read(LOCAL.size)))
                header[1] = 45  # ZIP64 extraction version
                stream.seek(0)
                stream.write(LOCAL.pack(*header))
            with ZipFile(path) as archive:
                after = archive_headers(path, archive)
            self.assertNotEqual(before[0]["payload"], after[0]["payload"])
            self.assertEqual(after[0]["payload"]["extract_version"], 45)
            self.assertEqual(before[1:], after[1:])

    def test_zip64_member_with_large_sizes_and_large_offset(self):
        # Build a sparse stored archive. archive_headers seeks over stored
        # payloads, so this exercises genuine 64-bit offsets without 8 GiB of I/O.
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "sparse.zip"
            size = ZIP32_LIMIT + 1
            members = {}
            with path.open("wb") as stream:
                local_extra = ZIP_EXTRA_HEADER.pack(ZIP64_EXTRA_ID, 2 * ZIP64_WORD.size)
                local_extra += ZIP64_WORD.pack(size) * 2
                for name in (b"prefix", b"original-video"):
                    members[name] = stream.tell()
                    stream.write(LOCAL.pack(b"PK\x03\x04", 45, 0, 0, 0, 0, 0, ZIP32_LIMIT,
                                            ZIP32_LIMIT, len(name), len(local_extra)) + name + local_extra)
                    stream.seek(size, 1)
                central = stream.tell()
                for name, offset in members.items():
                    extended_offset = offset >= ZIP32_LIMIT
                    extra = local_extra
                    if extended_offset:
                        extra = ZIP_EXTRA_HEADER.pack(ZIP64_EXTRA_ID, 3 * ZIP64_WORD.size)
                        extra += ZIP64_WORD.pack(size) * 2 + ZIP64_WORD.pack(offset)
                    stream.write(CENTRAL.pack(b"PK\x01\x02", 45, 45, 0, 0, 0, 0, 0,
                                              ZIP32_LIMIT, ZIP32_LIMIT, len(name), len(extra),
                                              0, 0, 0, 0, ZIP32_LIMIT if extended_offset else offset))
                    stream.write(name + extra)
                central_end = stream.tell()
                count = len(members)
                stream.write(ZIP64_END.pack(b"PK\x06\x06", ZIP64_END.size - 12, 45, 45, 0, 0,
                                            count, count, central_end - central, central))
                stream.write(ZIP64_LOCATOR.pack(b"PK\x06\x07", 0, central_end, 1))
                stream.write(END.pack(b"PK\x05\x06", 0, 0, count, count, central_end - central, ZIP32_LIMIT, 0))
            with ZipFile(path) as archive:
                item = archive.getinfo("original-video")
                self.assertGreater(item.header_offset, ZIP32_LIMIT)
                self.assertGreater(item.file_size, ZIP32_LIMIT)
                local, directory, _ = archive_headers(path, archive)
                self.assertEqual(set(local), set(directory))
                self.assertEqual(local["original-video"]["extract_version"], 45)


class PlanningTests(unittest.TestCase):
    def test_candidate_input_changes_and_holdouts_are_selected(self):
        spec = {
            "task_id": "task.frames", "task_type": "frames.canonical", "task_type_version": 1,
            "cache_key": "a", "inputs": {}, "parameters": {}, "model_refs": [], "depends_on": [],
        }
        prior = {"task.frames": Unit(spec, {}, Path("trace"), 0, "local")}
        self.assertEqual(task_selection([{"spec": spec}], prior, set(), set()), set())
        self.assertEqual(task_selection([{"spec": spec}], prior, set(), {"frames.canonical"}),
                         {"task.frames"})
        changed = {"spec": spec | {"cache_key": "b"}}
        self.assertEqual(task_selection([changed], prior, set(), set()), {"task.frames"})

    def test_leaf_waits_for_the_candidate_producers_exact_input(self):
        spec = {"task_id": "asr", "inputs": {"audio": {"blake3": "wav"}}, "depends_on": []}
        pending = {"asr": spec}
        self.assertEqual(ready_leaves(pending, {}, {}), {})
        self.assertEqual(ready_leaves(pending, {}, {"different_wav": "path"}), {})
        self.assertEqual(ready_leaves(pending, {}, {"wav": "candidate/path"}), pending)

    def test_readiness_includes_transitive_stage_dependencies(self):
        specs = {
            "leaf": {"task_id": "leaf", "inputs": {}, "depends_on": ["retained"]},
            "retained": {"depends_on": ["producer"]},
            "producer": {"depends_on": []},
        }
        required = {"leaf": dependency_ids(specs, specs["leaf"])}
        pending = {"leaf": specs["leaf"]}
        self.assertEqual(ready_leaves(pending, {"retained": True}, {}, required), {})
        self.assertEqual(ready_leaves(pending, {"retained": True, "producer": True}, {}, required), pending)

    def test_assignment_obeys_measured_capacity_and_local_only(self):
        local = Mac(None, 1, 4 * 1024**3)
        fast = Mac("test", 4, 8 * 1024**3)
        spec = {"task_id": "task", "resources": {"est_seconds": 10, "est_cpu_threads": 4,
                                                "est_peak_rss_mb": 500}, "model_refs": []}
        job = {"spec": spec, "worker_tools": {"test"}}
        self.assertEqual(assign([job], [local, fast]), [[], [job]])
        self.assertEqual(assign([job], [local]), [[job]])
        local_only = job | {"worker_tools": {}}
        self.assertEqual(assign([local_only], [local, fast]), [[local_only], []])
        needs_model = job | {"spec": spec | {"model_refs": [{"bundle_blake3": "digest"}]}}
        self.assertEqual(assign([needs_model], [local, fast]), [[needs_model], []])


class ForecastTests(unittest.TestCase):
    def test_calibration_matches_warm_profiles_across_runtime_versions(self):
        profile = {"owner": "worker", "type": "ocr.frame_batch", "hit": True, "slots": 2,
                   "os_build": "example", "os_version": "example", "cpu": "example", "threads": 4,
                   "memory": 1024, "parameters": "params", "models": "models", "runtime": "old"}
        old = {"warm": True, "records": [profile], "stages_ms": {"worker_calibration": 6}}
        new = {"warm": True, "records": [profile | {"runtime": "new"}], "stages_ms": {"worker_calibration": 8}}
        self.assertTrue(compare_calibration(old, new)["matched"])
        new["records"] = [profile | {"slots": 1}]
        self.assertFalse(compare_calibration(old, new)["matched"])
        new["records"] = []
        self.assertFalse(compare_calibration(old, new)["matched"])
        cold = old | {"warm": False, "records": [profile | {"hit": False}]}
        self.assertFalse(compare_calibration(old, cold)["matched"])
        with self.assertRaisesRegex(ValueError, "needs warm calibration"):
            require_warm_capture(cold, "case")

    def test_stage_forecast_reports_overlaps_and_preserves_actual_calibration(self):
        def report(**stages):
            return {"stages": [{"stage": name, "wall_ms_sum": time} for name, time in stages.items()]}

        def replay(finish):
            return {"graphs": {"root": {"tasks": [["ocr.frame_batch", "one", "local", 10, finish],
                                                   ["ocr.frame_batch", "two", "remote", 12, 15]]}}}

        forecast = stage_forecast(report(ocr=30, worker_calibration=8), replay(26), replay(22),
                                  distributed=True)
        result = score_stages(forecast, report(ocr=28, worker_calibration=11, new_stage=2))
        self.assertEqual(result["ocr"], {"predicted_ms": 26, "measured_ms": 28, "error_ms": -2,
                                        "basis": "ocr.frame_batch"})
        self.assertEqual(result["worker_calibration"]["error_ms"], -3)
        self.assertEqual(result["worker_calibration"]["basis"], "warm_calibration")
        self.assertEqual(result["coordinator_calibration"]["measured_ms"], 0)
        self.assertEqual(result["new_stage"]["error_ms"], -2)


class WorkerTests(unittest.TestCase):
    def test_discovered_address_preserves_saved_ssh_identity(self):
        args = ssh(Mac("account@example.test", 4, 1024, address="fe80::1%en0"), "true")
        self.assertIn("HostName=fe80::1%%en0", args)
        self.assertIn("HostKeyAlias=example.test", args)
        self.assertIn("StrictHostKeyChecking=yes", args)
        self.assertNotIn("-F", args)
        self.assertEqual(args[-2], "account@example.test")
        self.assertIn("BatchMode=yes", args)

    def test_remote_batch_returns_results_without_model_view_symlinks(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            binary = folder / "helper"
            binary.write_text(
                '#!/bin/sh\nset -eu\n'
                'mkdir -p session/model-views\n'
                'ln -s ../../existing-model session/model-views/model\n'
                'printf "%s" "[]"\n'
            )
            binary.chmod(0o700)
            request = folder / "job.json"
            request.write_text("{}")
            worker = Mac("account@example.test", 4, 1024)
            def local_remote(_mac, script, *args):
                return ["/bin/sh", "-c", script, "worker", *args]
            with patch("workers.ssh", side_effect=local_remote), patch("workers.runtime_libraries", return_value={}):
                self.assertEqual(execute(worker, binary, folder, {"request.json": request}, folder), [])
                self.assertFalse((folder / "model-views").exists())
                binary.write_text('#!/bin/sh\nset -eu\nln -s ../session output/unexpected\nprintf "%s" "[]"\n')
                with self.assertRaisesRegex(ValueError, "unexpected remote archive member"):
                    execute(worker, binary, folder, {"request.json": request}, folder)

    def test_changed_task_uses_its_recorded_executor_even_if_a_peer_is_faster(self):
        local = Mac(None, 4, 2**30)
        original = Mac("account@original.test", 2, 2**30, pairing="original")
        fast = Mac("account@fast.test", 8, 2**30, pairing="fast")
        spec = {"task_id": "task", "resources": {"est_seconds": 2, "est_cpu_threads": 8,
                                                "est_peak_rss_mb": 100}, "model_refs": []}
        job = {"spec": spec, "worker_tools": {original.target, fast.target},
               "expected": object(), "captured_pairing": "original"}
        self.assertEqual(assign([job], [local, original, fast]), [[], [job], []])
        with self.assertRaisesRegex(ValueError, "captured executor is unavailable"):
            assign([job], [local, fast])

    def test_remote_diarization_requires_matching_sherpa_on_the_recorded_mac(self):
        local = Mac(None, 4, 2**30)
        recorded = Mac("account@recorded.test", 2, 2**30, pairing="recorded")
        spec = {"task_id": "task", "task_type": "diarize.window", "model_refs": [],
                "resources": {"est_seconds": 2, "est_cpu_threads": 2, "est_peak_rss_mb": 100}}
        old = Unit(spec, {}, Path("trace"), 0, "worker.recorded")
        paths = {"ffmpeg": "ffmpeg", "ffprobe": "ffprobe"}
        def record(_config, _args, mac, jobs, _scratch):
            return [(job, old, 40, mac.target) for job in jobs]

        with tempfile.TemporaryDirectory() as temp, patch("check.workers.matching_tools") as match:
            accepted, rejected = Path(temp) / "accepted", Path(temp) / "rejected"
            accepted.mkdir()
            rejected.mkdir()
            with patch("check.execute_leaves", side_effect=record):
                match.return_value = paths | {"sherpa": "verified-shared-library"}
                _, measured = leaf_jobs(None, None, accepted, None, {"task": spec}, {},
                                        {"task": old}, set(), {}, [local, recorded])
                self.assertEqual(measured[0]["worker_ms"], {"recorded": 40})
                match.return_value = paths
                with self.assertRaisesRegex(ValueError, "captured executor is unavailable"):
                    leaf_jobs(None, None, rejected, None, {"task": spec}, {},
                              {"task": old}, set(), {}, [local, recorded])

    def test_worker_probe_requires_equal_sherpa_bytes(self):
        with tempfile.TemporaryDirectory() as temp, patch.dict(os.environ, {"SHERPA_ONNX_LIB_PATH": ""}):
            paths = {name: Path(temp) / name for name in ("ffmpeg", "ffprobe", "sherpa")}
            for name, path in paths.items():
                path.write_text(name)
                if name != "sherpa":
                    path.chmod(0o700)
            tools = {name: {"path": str(path.with_suffix(".missing")), "sha256": digest(path)}
                     for name, path in paths.items()}
            worker = Mac("account@recorded.test", 2, 2**30, layout=paths)
            def local_remote(_mac, script, *args):
                return ["/bin/sh", "-c", script, "worker", *args]

            with patch("workers.ssh", side_effect=local_remote):
                self.assertEqual(matching_tools(worker, tools, need_sherpa=True)["sherpa"], str(paths["sherpa"]))
                paths["sherpa"].write_text("different bytes")
                self.assertNotIn("sherpa", matching_tools(worker, tools, need_sherpa=True))

    @unittest.skipUnless(os.environ.get("SVP_BENCH_TASKS"), "native worker supervisor requires a CMake build")
    def test_worker_supervisor_waits_for_decoder_processes_on_term(self):
        with tempfile.TemporaryDirectory() as temp:
            program = Path(temp) / "worker"
            ready = Path(str(program) + ".ready")
            # The sleep represents a subprocess that has no pipe observing the helper's exit.
            program.write_text(f'#!/bin/sh\nsleep {WORKER_TEST_DECODER_SECONDS} &\n'
                               'printf "%s %s\\n" "$$" "$!" > "$0.pending"\n'
                               'mv "$0.pending" "$0.ready"\nwait\n')
            program.chmod(0o700)
            with subprocess.Popen([program, "--reserve-worker"], executable=os.environ["SVP_BENCH_TASKS"]) as supervisor:
                deadline = time.monotonic() + WORKER_TEST_TIMEOUT_SECONDS
                while not ready.exists() and supervisor.poll() is None and time.monotonic() < deadline:
                    time.sleep(0.01)
                try:
                    helper, decoder = map(int, ready.read_text().split())
                    supervisor.terminate()
                    self.assertNotEqual(supervisor.wait(timeout=WORKER_TEST_TIMEOUT_SECONDS), 0)
                    for pid in (helper, decoder):
                        with self.assertRaises(ProcessLookupError):
                            os.kill(pid, 0)
                finally:
                    if supervisor.poll() is None:
                        supervisor.kill()
                    if ready.exists():
                        helper = int(ready.read_text().split()[0])
                        try:
                            os.killpg(helper, signal.SIGKILL)
                        except ProcessLookupError:
                            pass


class SchedulerTests(unittest.TestCase):
    def test_capacity_comes_from_grant_order_and_refusals_are_bound_to_tasks(self):
        def event(kind, task, executor, at, attempt=1):
            return {"event": kind, "task": task, "executor": executor, "wall_us": at * 1000,
                    "lease": f"{task}-{executor}", "attempt": attempt, "detail": "memory: busy"}

        def spec(task):
            return {"task_id": task, "task_type": "stage", "build_session_id": "build"}

        runs = [("long", "local", 5, 30), ("short", "local", 10, 15)]
        grants = [event("leased", task, executor, start) for task, executor, start, _ in runs]
        commits = [event("committed", task, executor, end) for task, executor, _, end in reversed(runs)]
        reject = event("leased", "long", "worker", 6)
        rejected = reject | {"event": "rejected", "wall_us": 7000}
        graph = {"plan": [{"spec": spec(task)} for task, _, _, _ in runs],
                 "header": {"executors": [{"id": lane, "slots": 1, "dynamic": True,
                                           "quarantine": "never"} for lane in ("local", "worker")]},
                 "events": [grants[0], reject, rejected, grants[1], *commits]}
        telemetry = {("build", row["task"], row["lease"], row["executor"]): {
            "leased": {"slots": 2 if row["executor"] == "local" else 1}, "committed": {}}
            for row in [*grants, reject]}
        units = {task: Unit(spec(task), {"attempt": 1}, Path("trace"), 0, executor)
                 for task, executor, _, _ in runs}
        request, _ = schedule_input(graph, telemetry, units)
        self.assertEqual(request["executors"][0]["capacity"], [[0, 1], [0, 2]])
        self.assertEqual(request["executors"][1]["declined"], [["long", 1, "memory: busy"]])
        self.assertEqual(request["costs"]["worker"], {})

    def test_zero_duration_and_zero_delta_keep_alternate_lane_price(self):
        costs = {"first": {"task": 0}, "second": {"task": 7}}
        reprice({"costs": costs}, {"task": ("first", 0)}, {}, {"task": 0}, None)
        self.assertEqual(costs["second"]["task"], 7)

    def test_unchanged_compute_on_a_slower_worker_is_not_a_speedup(self):
        unit = Unit({"task_id": "task"}, {"execution": {"timing_ms": {"compute": 80}}},
                    Path("trace"), 0, "worker.original.tracking")
        self.assertEqual(compute_delta(unit, 40, {"original": 80}), 0)
        self.assertEqual(compute_delta(unit, 35, {"original": 70}), -10)
        with self.assertRaisesRegex(ValueError, "no same-executor candidate timing"):
            compute_delta(unit, 40, {"other": 80})

    def test_holdout_prices_candidate_executor_rates_only(self):
        costs = {name: {"task": 900} for name in ("in-process", "worker.a.tracking", "worker.b")}
        omitted = price_holdout(costs, "task", 80, {"a": 40}, 5)
        self.assertEqual(costs, {"in-process": {"task": 85}, "worker.a.tracking": {"task": 45}, "worker.b": {}})
        self.assertEqual(omitted, ["worker.b"])

    def test_replan_requires_the_executed_candidate_spec(self):
        from schedule import COMMIT_IDENTITY, POLICY_KEYS
        old = {key: key for key in COMMIT_IDENTITY}
        old.update(task_id="task", task_type="inventory.media_ingest")
        new = old | {"cache_key": "different"}
        unit = Unit(old, {}, Path("trace"), 0, "local")
        request = {"plan": [{key: 1 for key in POLICY_KEYS} | {"spec": old}],
                   "costs": {"local": {"task": 10}}, "executors": [{"id": "local", "first": {}}]}
        with self.assertRaisesRegex(ValueError, "without executing"):
            reprice(request, {"task": ("local", 10)}, {"task": (unit, 10)}, {}, [{"spec": new}])


class DecoderTests(unittest.TestCase):
    def test_no_probe_is_untested_and_a_changed_result_is_different(self):
        before = {"windows": [], "tracking": True}
        tested = before | {"windows": [{"confirmed": True}]}
        self.assertEqual(compare_eof(before, before), "untested")
        self.assertEqual(compare_eof(before, tested), "different")
        self.assertEqual(compare_eof(tested, tested), "equal")

    def test_single_sample_probe_uses_the_configured_sampling_rate(self):
        with patch("decoder.command", return_value=b"rgb") as command:
            evidence = decoder_window("ffmpeg", Path("video"), {"width": 1, "height": 1},
                                      0, 250_000, [0])
        options = command.call_args.args[0]
        self.assertEqual(options[options.index("-map") + 1], "0:v:0")
        self.assertEqual(options[options.index("-vf") + 1], "fps=4,scale=1:1")
        self.assertEqual(options[options.index("-t") + 1], "0.250000")
        self.assertEqual(evidence["decoded"], [0])


if __name__ == "__main__":
    unittest.main()
