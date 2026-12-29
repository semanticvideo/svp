"""Runs one build with one install and, for a complete package, validates it."""

import json
import subprocess
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from .install import Install


@dataclass(frozen=True)
class BuildOutcome:
    package: Path
    report: Path
    log: Path
    exit_code: int
    validation_status: Optional[str]


def run_build(
    install: Install,
    clip: Path,
    package: Path,
    builder_args: list[str],
    validate: bool,
) -> BuildOutcome:
    package.parent.mkdir(parents=True, exist_ok=True)
    report = package.with_name(package.name + ".report.json")
    log = package.with_name(package.name + ".log")
    command = [
        str(install.builder), "build", "--fresh", "--progress", "plain",
        "--run-report", str(report), "--out", str(package),
        *builder_args, str(clip),
    ]
    with log.open("w") as handle:
        handle.write(" ".join(command) + "\n")
        handle.flush()
        exit_code = subprocess.run(command, stdout=handle, stderr=subprocess.STDOUT).returncode

    status = None
    if exit_code == 0 and validate:
        status = validation_status(install, package)
    return BuildOutcome(package, report, log, exit_code, status)


def validation_status(install: Install, package: Path) -> str:
    result = subprocess.run(
        [str(install.validator), "validate", "--json", str(package)],
        capture_output=True, text=True,
    )
    try:
        return json.loads(result.stdout)["status"]
    except (json.JSONDecodeError, KeyError):
        return f"unreadable (exit {result.returncode})"
