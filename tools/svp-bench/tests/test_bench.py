import argparse
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from capture import events
from check import task_selection
from common import Config, digest
from decoder import decoder_window
from identity import archive_headers, LOCAL
from schedule import reprice, schedule_input
from session import open_seal, seal
from tasks import Unit, compare_unit
from workers import Mac, assign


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

    def test_assignment_obeys_measured_capacity_and_local_only(self):
        local = Mac(None, 1, 4 * 1024**3)
        fast = Mac("test", 4, 8 * 1024**3)
        spec = {"task_id": "task", "resources": {"est_seconds": 10, "est_cpu_threads": 4,
                                                "est_peak_rss_mb": 500}, "model_refs": []}
        job = {"spec": spec, "portable": True, "matching_decoders": {"test"}}
        self.assertEqual(assign([job], [local, fast]), [[], [job]])
        self.assertEqual(assign([job], [local]), [[job]])
        local_only = job | {"portable": False}
        self.assertEqual(assign([local_only], [local, fast]), [[local_only], []])
        needs_model = job | {"spec": spec | {"model_refs": [{"bundle_blake3": "digest"}]}}
        self.assertEqual(assign([needs_model], [local, fast]), [[needs_model], []])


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
    def test_single_sample_probe_uses_the_configured_sampling_rate(self):
        with patch("decoder.command", return_value=b"rgb") as command:
            evidence = decoder_window("ffmpeg", Path("video"), {"width": 1, "height": 1},
                                      0, 250_000, [0])
        options = command.call_args.args[0]
        self.assertEqual(options[options.index("-vf") + 1], "fps=4,scale=1:1")
        self.assertEqual(options[options.index("-t") + 1], "0.250000")
        self.assertEqual(evidence["decoded"], [0])


if __name__ == "__main__":
    unittest.main()
