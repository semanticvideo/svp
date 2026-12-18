"""Score real build wall time and output against an already sealed prediction."""
from pathlib import Path
import time

from build import sources
from capture import recorded_tools, run_build
from common import digest, read, require, write
import decoder
from forecast import calibration, compare_calibration, score_stages
import identity
from session import baseline, open_seal


def verify_prediction(config, index, committed):
    prediction = open_seal(index, "prediction", committed)
    require(read(index / "comparison.json") == {"prediction_sha256": committed, "withheld_exact": True},
            "no passing withheld comparison for this prediction")
    for relative, expected in prediction["evidence"].items():
        path = (index / relative).resolve()
        require(path.is_relative_to(index) and digest(path) == expected, f"sealed evidence changed: {relative}")
    require(config.toolchain_receipt() == prediction["binaries"] and
            sources(config.checkout) == prediction["sources"], "candidate changed since the prediction")
    require(prediction["sealed_ns"] <= time.time_ns(), "prediction timestamp is in the future")
    return prediction


def score(config, root, work, args):
    index = args.check.resolve(strict=True)
    committed = digest(index / "prediction.json")
    prediction = verify_prediction(config, index, committed)
    reference = Path(prediction["baseline"])
    captured = baseline(config, reference, prediction["baseline_sha256"])
    selected = args.case or list(prediction["forecast"])
    require(len(set(selected)) == len(selected) and set(selected) <= prediction["forecast"].keys(),
            "choose distinct scored cases from the prediction")
    rows = {}
    for name in selected:
        print(f"Scoring {name}", flush=True)
        require(time.time_ns() >= prediction["sealed_ns"], "clock predates the seal")
        case = root / name
        report = run_build(config, case, config.videos[name], work, distributed=captured["distributed"],
                           measure=False)
        before = reference / name
        selected_tools = recorded_tools(report)
        require(selected_tools == captured["cases"][name]["tools"], f"real build used different tools: {name}")
        identity_row = identity.compare(config.binary("svp-validator"), before / "package.svp",
                                        case / "package.svp")
        eof = decoder.evidence(case / "package.svp", config.videos[name], selected_tools)
        write(case / "eof.json", eof)
        expected = prediction["forecast"][name]["predicted_ms"]
        measured = report["total_wall_ms"]
        rows[name] = {"predicted_ms": expected, "measured_ms": measured, "error_ms": expected - measured,
                      "stages": score_stages(prediction["forecast"][name]["stages"], report),
                      "identity": identity_row, "decoder_eof": decoder.compare_eof(read(before / "eof.json"), eof)}
        if captured["distributed"]:
            rows[name]["calibration"] = compare_calibration(captured["cases"][name]["calibration"],
                                                           calibration(case / "builder.log", report))
    verify_prediction(config, index, committed)
    write(root / "score.json", {"prediction_sha256": committed, "cases": rows})
    for name, row in rows.items():
        print(f"{name}: predicted {row['predicted_ms'] / 1000:.3f} s, "
              f"measured {row['measured_ms'] / 1000:.3f} s", flush=True)
    require(all(row["decoder_eof"] != "different" and row["identity"]["normalized"] for row in rows.values()),
            f"real build identity or decoder EOF differs; see {root / 'score.json'}")
    require(all(row.get("calibration", {}).get("matched", True) for row in rows.values()),
            f"real build calibration differs from the warm capture; see {root / 'score.json'}")
