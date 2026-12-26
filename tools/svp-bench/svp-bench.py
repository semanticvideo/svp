#!/usr/bin/env python3
"""Compare two SVP installs by building the same clips with each.

Usage:
  svp-bench.py --baseline PREFIX --candidate PREFIX --clip VIDEO [--clip VIDEO ...]
               --out DIR [--repeats N] [--warmups N] [-- BUILDER_ARGS ...]

Arguments after `--` go to every `svp-builder build`, for example
`-- --stop-after foundation-color` to time only the early stages, or
`-- --distributed` to build across the paired workers.
"""

import argparse
import sys
import time
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from svp_bench.identity import compare_packages  # noqa: E402
from svp_bench.install import open_install  # noqa: E402
from svp_bench.package_output import COMPLETE_BUILD_STOPS, package_suffix  # noqa: E402
from svp_bench.runner import run_build  # noqa: E402
from svp_bench.schedule import BASELINE, CANDIDATE, plan_runs  # noqa: E402
from svp_bench.stages import TOTAL, read_timings, stage_order  # noqa: E402
from svp_bench.summary import ClipResult, write_summary  # noqa: E402
from svp_bench.verdict import SIGNIFICANCE, compare, repeats_needed  # noqa: E402


def split_builder_args(argv: list[str]) -> tuple[list[str], list[str]]:
    if "--" in argv:
        index = argv.index("--")
        return argv[:index], argv[index + 1:]
    return argv, []


def option_value(args: list[str], name: str) -> str | None:
    for index, arg in enumerate(args):
        if arg == name and index + 1 < len(args):
            return args[index + 1]
        if arg.startswith(name + "="):
            return arg.split("=", 1)[1]
    return None


def main() -> int:
    own_args, builder_args = split_builder_args(sys.argv[1:])
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--baseline", required=True, help="install prefix of the reference tools")
    parser.add_argument("--candidate", required=True, help="install prefix of the changed tools")
    parser.add_argument("--clip", action="append", required=True, help="source video (repeatable)")
    parser.add_argument("--out", required=True, help="new or empty directory for packages and the summary")
    parser.add_argument("--repeats", type=int, default=repeats_needed(),
                        help=f"measured builds per install and clip (default {repeats_needed()}, the fewest "
                             f"that can show a difference at the {SIGNIFICANCE:.0%}% significance level)")
    parser.add_argument("--warmups", type=int, default=1, help="unmeasured builds per install and clip first (default 1)")
    args = parser.parse_args(own_args)

    installs = {BASELINE: open_install(args.baseline), CANDIDATE: open_install(args.candidate)}
    clips = [Path(clip).expanduser().resolve() for clip in args.clip]
    for clip in clips:
        if not clip.is_file():
            parser.error(f"{clip} does not exist")
    out_dir = Path(args.out).expanduser().resolve()
    if out_dir.exists() and not out_dir.is_dir():
        parser.error(f"{out_dir} is not a directory")
    if out_dir.exists() and any(out_dir.iterdir()):
        parser.error(f"{out_dir} is not empty; use a new directory for each comparison")
    out_dir.mkdir(parents=True, exist_ok=True)

    partial = option_value(builder_args, "--stop-after") not in COMPLETE_BUILD_STOPS
    output_format = option_value(builder_args, "--output-format") or "svp"
    runs = plan_runs(len(clips), args.repeats, args.warmups)

    outcomes: dict[tuple[int, str], list] = {}
    started = time.monotonic()
    for number, run in enumerate(runs, 1):
        clip = clips[run.clip_index]
        kind = "r" if run.measured else "w"
        package = out_dir / f"{run.clip_index + 1:02d}-{clip.stem}" / run.arm / f"{kind}{run.repeat + 1}{package_suffix(output_format, clip)}"
        print(f"[{number}/{len(runs)}] {clip.name} {run.arm} {'measured' if run.measured else 'warm-up'} {run.repeat + 1}",
              flush=True)
        run_started = time.monotonic()
        outcome = run_build(installs[run.arm], clip, package, builder_args, validate=run.measured and not partial)
        print(f"    exit {outcome.exit_code} in {time.monotonic() - run_started:.1f} s"
              + (f", {outcome.validation_status}" if outcome.validation_status else ""), flush=True)
        if outcome.exit_code != 0:
            print(f"build failed; see {outcome.log}", file=sys.stderr)
            return 1
        if run.measured:
            outcomes.setdefault((run.clip_index, run.arm), []).append(outcome)

    results = []
    for index, clip in enumerate(clips):
        base_runs, cand_runs = outcomes[(index, BASELINE)], outcomes[(index, CANDIDATE)]
        base_timings = [read_timings(o.report) for o in base_runs]
        cand_timings = [read_timings(o.report) for o in cand_runs]
        rows = [(stage, compare([t.stage_ms[stage] for t in base_timings if stage in t.stage_ms],
                                [t.stage_ms[stage] for t in cand_timings if stage in t.stage_ms]))
                for stage in stage_order(base_timings + cand_timings)]
        rows.append((TOTAL, compare([t.total_ms for t in base_timings], [t.total_ms for t in cand_timings])))
        validation = {BASELINE: [o.validation_status for o in base_runs if o.validation_status],
                      CANDIDATE: [o.validation_status for o in cand_runs if o.validation_status]}
        results.append(ClipResult(
            clip=clip.name,
            rows=rows,
            peak_rss=compare([t.peak_rss_bytes for t in base_timings], [t.peak_rss_bytes for t in cand_timings]),
            cpu=compare([t.cpu_ms for t in base_timings], [t.cpu_ms for t in cand_timings]),
            worker_busy=compare([t.worker_busy_ms for t in base_timings],
                                [t.worker_busy_ms for t in cand_timings]),
            validation=validation,
            candidate_vs_baseline=None if partial else compare_packages(
                installs[CANDIDATE], base_runs[0].package, cand_runs[0].package),
            baseline_vs_baseline=None if partial else compare_packages(
                installs[CANDIDATE], base_runs[0].package, base_runs[1].package),
        ))

    header = [
        f"- Date: {datetime.now().astimezone().isoformat(timespec='seconds')}",
        f"- Baseline: `{installs[BASELINE].root}`",
        f"- Candidate: `{installs[CANDIDATE].root}`",
        f"- Measured builds per install and clip: {args.repeats}, after {args.warmups} warm-up",
        f"- Builder arguments: `{' '.join(builder_args) or 'none'}`",
        f"- Session wall time: {time.monotonic() - started:.0f} s",
        f"- A row is faster or slower only when every run of one install beats every run of the other, "
        f"and identical code would split that cleanly less than {SIGNIFICANCE:.0%} of the time. "
        "Each row is judged on its own, so with many stages an occasional row can split by chance; "
        "the total and the stage your change touches are the rows to trust.",
        "- Noise is the widest spread between repeats of one install.",
    ]
    print()
    print(write_summary(out_dir, header, results))
    return 0


if __name__ == "__main__":
    sys.exit(main())
