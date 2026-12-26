"""Writes a comparison as a Markdown table for people and JSON for tools."""

import json
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Optional

from .identity import Equivalence, same_differences
from .verdict import Comparison


@dataclass(frozen=True)
class ClipResult:
    clip: str
    rows: list[tuple[str, Comparison]]
    peak_rss: Comparison
    cpu: Comparison
    worker_busy: Comparison
    validation: dict[str, list[str]]
    candidate_vs_baseline: Optional[Equivalence]
    baseline_vs_baseline: Optional[Equivalence]


def _seconds(value: Optional[float]) -> str:
    return "-" if value is None else f"{value / 1000:.2f}"


def _signed_seconds(value: Optional[float]) -> str:
    return "-" if value is None else f"{value / 1000:+.2f}"


def _gib(value: Optional[float]) -> str:
    return "-" if value is None else f"{value / 2**30:.2f}"


def _amount_verdict(comparison: Comparison) -> str:
    """Memory and CPU are amounts, so a smaller value reads as lower, not faster."""
    return {"faster": "lower", "slower": "higher"}.get(comparison.verdict, comparison.verdict)


def _equivalence_line(label: str, equivalence: Optional[Equivalence]) -> str:
    if equivalence is None:
        return f"- {label}: not compared (partial build)"
    line = f"- {label}: **{equivalence.classification}**"
    if equivalence.findings:
        entries = sorted({str(f.get("entry") or f.get("detail")) for f in equivalence.findings})
        line += f" ({len(equivalence.findings)} findings: {', '.join(entries[:8])})"
    return line


def render_markdown(header: list[str], clips: list[ClipResult]) -> str:
    lines = ["# SVP benchmark", "", *header, ""]
    for clip in clips:
        lines += [f"## {clip.clip}", "",
                  "| Stage | Baseline s | Candidate s | Change s | Noise s | Verdict |",
                  "| --- | ---: | ---: | ---: | ---: | --- |"]
        for stage, row in clip.rows:
            lines.append(
                f"| {stage} | {_seconds(row.baseline_median)} | {_seconds(row.candidate_median)} | "
                f"{_signed_seconds(row.delta)} | {_seconds(row.noise)} | {row.verdict} |")
        lines += ["",
                  f"- Peak memory GiB on this Mac: baseline {_gib(clip.peak_rss.baseline_median)}, "
                  f"candidate {_gib(clip.peak_rss.candidate_median)} ({_amount_verdict(clip.peak_rss)})",
                  f"- CPU s on this Mac: baseline {_seconds(clip.cpu.baseline_median)}, "
                  f"candidate {_seconds(clip.cpu.candidate_median)} ({_amount_verdict(clip.cpu)})"]
        if clip.worker_busy.baseline_median or clip.worker_busy.candidate_median:
            lines.append(f"- Worker Mac busy s: baseline {_seconds(clip.worker_busy.baseline_median)}, "
                         f"candidate {_seconds(clip.worker_busy.candidate_median)} "
                         f"({_amount_verdict(clip.worker_busy)})")
        for arm, statuses in clip.validation.items():
            lines.append(f"- Strict validation, {arm}: {', '.join(statuses) or 'not run (partial build)'}")
        lines += [_equivalence_line("Candidate vs baseline", clip.candidate_vs_baseline),
                  _equivalence_line("Baseline vs baseline repeat", clip.baseline_vs_baseline)]
        if clip.candidate_vs_baseline is not None and clip.baseline_vs_baseline is not None:
            if not (clip.candidate_vs_baseline.compared and clip.baseline_vs_baseline.compared):
                lines.append("- Output: **unknown** (a package comparison failed; read its detail above)")
            elif same_differences(clip.candidate_vs_baseline, clip.baseline_vs_baseline):
                lines.append("- Output: **unchanged** (differs from the baseline only as the baseline differs from itself)")
            else:
                lines.append("- Output: **changed** (read the candidate findings above)")
        lines.append("")
    return "\n".join(lines)


def write_summary(out_dir: Path, header: list[str], clips: list[ClipResult]) -> str:
    markdown = render_markdown(header, clips)
    (out_dir / "summary.md").write_text(markdown)
    (out_dir / "summary.json").write_text(json.dumps(
        {"header": header, "clips": [asdict(clip) for clip in clips]}, indent=2) + "\n")
    return markdown
