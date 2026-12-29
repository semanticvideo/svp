import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from svp_bench.identity import Equivalence, same_differences  # noqa: E402
from svp_bench.schedule import BASELINE, CANDIDATE, plan_runs  # noqa: E402
from svp_bench.stages import read_timings, stage_order  # noqa: E402
from svp_bench.verdict import (  # noqa: E402
    FASTER, ONLY_CANDIDATE, SIGNIFICANCE, SLOWER, TOO_FEW_REPEATS, WITHIN_NOISE,
    chance_of_complete_split, compare, repeats_needed)


class ScheduleTests(unittest.TestCase):
    def test_warmups_precede_measured_runs_for_each_clip(self):
        runs = plan_runs(clip_count=2, repeats=2, warmups=1)
        for clip in range(2):
            clip_runs = [run for run in runs if run.clip_index == clip]
            first_measured = next(i for i, run in enumerate(clip_runs) if run.measured)
            self.assertTrue(all(not run.measured for run in clip_runs[:first_measured]))
            self.assertEqual({run.arm for run in clip_runs[:first_measured]}, {BASELINE, CANDIDATE})

    def test_measured_runs_alternate_in_abba_pairs(self):
        arms = [run.arm for run in plan_runs(clip_count=1, repeats=4, warmups=0)]
        self.assertEqual(arms, [BASELINE, CANDIDATE, CANDIDATE, BASELINE] * 2)

    def test_each_install_gets_the_requested_measured_repeats(self):
        runs = plan_runs(clip_count=3, repeats=3, warmups=2)
        for arm in (BASELINE, CANDIDATE):
            for clip in range(3):
                measured = [r for r in runs if r.arm == arm and r.clip_index == clip and r.measured]
                self.assertEqual(len(measured), 3)

    def test_noise_needs_at_least_two_repeats(self):
        with self.assertRaises(ValueError):
            plan_runs(clip_count=1, repeats=1, warmups=0)


class VerdictTests(unittest.TestCase):
    def test_overlapping_runs_are_noise(self):
        result = compare([100, 110, 105, 103], [102, 108, 104, 101])
        self.assertEqual(result.verdict, WITHIN_NOISE)

    def test_equal_timings_are_noise_not_a_change(self):
        self.assertEqual(compare([2630, 2630, 2630, 2630], [2630, 2630, 2630, 2631]).verdict, WITHIN_NOISE)

    def test_complete_split_with_enough_repeats_reports_its_direction(self):
        self.assertEqual(compare([100, 102, 101, 103], [80, 81, 79, 82]).verdict, FASTER)
        self.assertEqual(compare([100, 102, 101, 103], [120, 121, 119, 122]).verdict, SLOWER)

    def test_complete_split_with_too_few_repeats_is_not_a_result(self):
        self.assertEqual(compare([100, 101], [120, 121]).verdict, TOO_FEW_REPEATS)
        self.assertEqual(compare([100, 101, 102], [120, 121, 122]).verdict, TOO_FEW_REPEATS)

    def test_repeats_needed_is_the_first_count_below_the_significance_level(self):
        needed = repeats_needed()
        self.assertLess(chance_of_complete_split(needed, needed), SIGNIFICANCE)
        self.assertGreaterEqual(chance_of_complete_split(needed - 1, needed - 1), SIGNIFICANCE)

    def test_one_outlier_does_not_move_the_median(self):
        result = compare([100, 100, 100], [100, 100, 500])
        self.assertEqual(result.delta, 0)

    def test_stage_only_one_install_ran_is_named_as_such(self):
        self.assertEqual(compare([], [5, 6]).verdict, ONLY_CANDIDATE)


class StageTests(unittest.TestCase):
    def test_repeated_stage_spans_are_summed_and_cpu_includes_children(self):
        report = {
            "total_wall_ms": 900,
            "process": {"peak_rss_bytes": 7, "user_cpu_ms": 10, "system_cpu_ms": 1,
                        "children_user_cpu_ms": 100, "children_system_cpu_ms": 2},
            "stages": [
                {"stage": "audio", "spans": [{"wall_ms": 300}, {"wall_ms": 50}]},
                {"stage": "ocr", "spans": [{"wall_ms": 200}]},
                {"stage": "audio", "spans": [{"wall_ms": 25}]},
            ],
        }
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.json"
            path.write_text(json.dumps(report))
            timings = read_timings(path)
        self.assertEqual(timings.stage_ms, {"audio": 375, "ocr": 200})
        self.assertEqual(timings.total_ms, 900)
        self.assertEqual(timings.cpu_ms, 113)
        self.assertEqual(stage_order([timings]), ["audio", "ocr"])
        self.assertEqual(timings.worker_busy_ms, 0)

    def test_worker_busy_time_counts_only_other_macs(self):
        report = {
            "total_wall_ms": 900,
            "process": {"peak_rss_bytes": 7},
            "stages": [],
            "workers": [{"this_mac": True, "busy_ms": 500},
                        {"this_mac": False, "busy_ms": 300},
                        {"this_mac": False, "busy_ms": 200}],
        }
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.json"
            path.write_text(json.dumps(report))
            self.assertEqual(read_timings(path).worker_busy_ms, 500)


class IdentityTests(unittest.TestCase):
    def test_matching_differences_mean_unchanged(self):
        first = Equivalence("structurally_equivalent", [{"entry": "manifest.json", "rule": "r"}])
        second = Equivalence("structurally_equivalent", [{"entry": "manifest.json", "rule": "r"}])
        self.assertTrue(same_differences(first, second))

    def test_failed_comparisons_never_mean_unchanged(self):
        failed = Equivalence("comparison failed (exit 2)", [{"detail": "x"}], compared=False)
        self.assertFalse(same_differences(failed, failed))


if __name__ == "__main__":
    unittest.main()
