#!/usr/bin/env python3
"""Capture SVP builds, measure changes, and score sealed schedule predictions."""
import argparse
import fcntl
from pathlib import Path
import platform
import signal
import subprocess
import sys
import tempfile

from common import Config, interrupt_groups, require
from session import capture


def positive(value):
    result = int(value)
    if result < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return result


def parser():
    cli = argparse.ArgumentParser(description=__doc__)
    for flag in ("checkout", "build", "output", "scratch", "manifest"):
        cli.add_argument(f"--{flag}", required=True, type=Path)
    cli.add_argument("--jobs", type=positive, help="CMake parallel compilation limit")
    cli.add_argument("--capture-bytes", type=positive, help="override SVP's per-build measurement budget")
    subcommands = cli.add_subparsers(dest="subcommand", required=True)
    acquire = subcommands.add_parser("capture", help="record and validate a baseline for each video")
    acquire.add_argument("--distributed", action="store_true", help="capture the builder's normal distributed mode")
    check = subcommands.add_parser("check", help="rerun affected tasks and seal a prediction")
    check.add_argument("--baseline", required=True, type=Path)
    check.add_argument("--withhold", action="append", default=[], metavar="TASK_TYPE")
    check.add_argument("--workers", action="store_true", help="use idle paired Macs for eligible task reruns")
    check.add_argument("--worker-builder", type=Path, help="installed builder used for pairing discovery")
    check.add_argument("--worker-ssh-config", type=Path, help="OpenSSH config for paired worker management routes")
    check.add_argument("--remote-scratch", type=Path, help="existing writable directory on discovered workers")
    score = subcommands.add_parser("score", help="run a real build and score the sealed prediction")
    score.add_argument("--check", required=True, type=Path)
    score.add_argument("--case", action="append", default=[], help="score only the named manifest case")
    return cli


def main():
    args = parser().parse_args()
    if platform.system() != "Darwin" or platform.machine() != "arm64":
        raise ValueError("native SVP benchmarks require an Apple Silicon Mac")
    config = Config.load(args)
    require(not any(config.output.iterdir()), f"use a fresh output directory: {config.output}")
    require(config.scratch != config.output, "output and scratch directories must be distinct")
    require(not args.__dict__.get("remote_scratch") or args.remote_scratch.is_absolute(),
            "remote scratch must be an absolute path on every worker")
    if args.subcommand == "check" and args.worker_ssh_config:
        require(args.workers, "--worker-ssh-config requires --workers")
        args.worker_ssh_config = args.worker_ssh_config.resolve(strict=True)
        require(args.worker_ssh_config.is_file(), "worker SSH config must be a file")
    # Different result folders may share a scratch directory. Keep timing and
    # compilation from overlapping when invoked through the tool there.
    with (config.scratch / ".svp-bench.lock").open("a") as scratch_lock, (
        config.build / ".svp-bench.lock"
    ).open("a") as build_lock:
        for lock in (scratch_lock, build_lock):
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        work = Path(tempfile.mkdtemp(dir=config.scratch, prefix=f"{args.subcommand}-"))
        if args.subcommand == "capture":
            capture(config, config.output, work, args.distributed)
        elif args.subcommand == "check":
            from check import check
            check(config, config.output, work, args)
        else:
            from score import score
            score(config, config.output, work, args)


def interrupt(_signal, _frame):
    interrupt_groups()
    raise KeyboardInterrupt


if __name__ == "__main__":
    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, interrupt)
    try:
        main()
    except KeyboardInterrupt:
        print("svp-bench: interrupted", file=sys.stderr)
        sys.exit(130)
    except (ValueError, OSError, KeyError, subprocess.SubprocessError) as error:
        print(f"svp-bench: {error}", file=sys.stderr)
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            print(error.stderr, file=sys.stderr)
        sys.exit(1)
