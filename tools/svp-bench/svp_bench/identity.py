"""Compares two packages with the validator's RC2 Default Equivalence Profile.

Build-host paths and wall-clock fields are normalized, so the classification
reflects what the packages observe, not where or when they were built.
"""

import json
import subprocess
from dataclasses import dataclass
from pathlib import Path

from .install import Install


@dataclass(frozen=True)
class Equivalence:
    classification: str
    findings: list[dict]
    # False when the validator did not produce a comparison report.
    compared: bool = True


def same_differences(first: Equivalence, second: Equivalence) -> bool:
    """True when two comparisons differ in exactly the same entries and rules.

    Repeat builds of the same code are not always byte-identical (the index
    and manifest record build details), so the candidate's output counts as
    unchanged when it differs from the baseline exactly as the baseline differs
    from its own repeat. A comparison that did not run proves nothing.
    """
    if not (first.compared and second.compared):
        return False
    def shape(equivalence: Equivalence):
        return (equivalence.classification,
                sorted({(str(f.get("entry")), str(f.get("rule"))) for f in equivalence.findings}))
    return shape(first) == shape(second)


def compare_packages(validator_install: Install, left: Path, right: Path) -> Equivalence:
    result = subprocess.run(
        [str(validator_install.validator), "validate", "--json", "--equivalent",
         str(left), str(right), "--ignore-build-metadata"],
        capture_output=True, text=True,
    )
    try:
        report = json.loads(result.stdout)
    except json.JSONDecodeError:
        detail = (result.stderr or result.stdout).strip().splitlines()
        return Equivalence(f"comparison failed (exit {result.returncode})", [{"detail": d} for d in detail[-5:]],
                           compared=False)
    return Equivalence(report["classification"], report.get("findings", []))
