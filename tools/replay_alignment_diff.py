"""Fail-closed retail pre-input versus port post-input trace comparison.

Retail TICK N is port tick N-1. Missing or partial samples never pass.
"""
import argparse
import json
import math
from pathlib import Path
import re
import sys


def read_retail(path):
    ticks, events = {}, {"shutter": {}, "collision": {}, "photo": {}, "input": {}}
    for line in path.read_text(errors="replace").splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "TICK":
            if len(f) < 13:
                raise ValueError(f"incomplete TICK: {line}")
            index = int(f[1])
            if index in ticks:
                raise ValueError(f"duplicate retail tick {index}")
            row = dict(seed=int(f[2]), score=int(f[3]), player=list(map(float, f[4:6])),
                       camera=list(map(float, f[6:8])), charge=float(f[8]),
                       cameraState=int(f[9]), boss=list(map(float, f[10:12])),
                       remaining=float(f[12]))
            for field in f[13:]:
                if "=" in field:
                    key, value = field.split("=", 1)
                    row[key] = float(value) if key == "timeScale" else int(value)
                elif re.fullmatch(r"\d+", field):
                    row["draws"] = int(field)
            ticks[index] = row
        elif f[0] == "INPUT":
            index = int(f[1])
            if index in events["input"] or len(f) != 5:
                raise ValueError(f"duplicate or malformed INPUT: {line}")
            events["input"][index] = dict(zip(("held", "pressed", "released"), map(int, f[2:])))
        elif f[0] in ("SHUTTER", "COLLISION"):
            kind, tick = f[0].lower(), int(f[1])
            events[kind][tick] = events[kind].get(tick, 0) + 1
        elif f[0] == "PHOTO":
            tick = int(f[1])
            if tick in events["photo"]:
                raise ValueError(f"duplicate photo at tick {tick}")
            row = {"score": int(f[2])}
            for field in f[3:]:
                key, value = field.split("=", 1)
                row[key] = float(value) if key == "distance" else int(value)
            events["photo"][tick] = row
    if not ticks:
        raise ValueError("retail baseline contains no TICK samples")
    return ticks, events


def read_port(path):
    records = [json.loads(line) for line in path.read_text().splitlines() if line.strip()]
    headers = [r for r in records if r.get("type") == "header"]
    summaries = [r for r in records if r.get("type") == "summary"]
    rows = [r for r in records if r.get("type") == "tick"]
    if len(headers) != 1 or len(summaries) != 1 or not rows:
        raise ValueError("port trace requires one header, ticks, and one summary")
    if [r["tick"] for r in rows] != list(range(len(rows))):
        raise ValueError("port ticks are not contiguous from zero")
    return headers[0], rows, summaries[0]


def differences(retail, port, tolerance):
    result = []
    for key, expected in retail.items():
        if key == "draws":
            continue
        actual = port.get(key, [0.0, 0.0] if key == "boss" else None)
        if isinstance(expected, list):
            equal = isinstance(actual, list) and len(expected) == len(actual) and all(
                isinstance(b, (int, float)) and math.isfinite(b) and abs(a-b) <= tolerance
                for a, b in zip(expected, actual))
        elif isinstance(expected, float):
            equal = isinstance(actual, (int, float)) and math.isfinite(actual) and abs(expected-actual) <= tolerance
        else:
            equal = expected == actual
        if not equal:
            result.append(f"{key} {expected} vs {actual}")
    return result


def compare(retail_path, port_path, tolerance=1e-3):
    retail, events = read_retail(retail_path)
    header, rows, summary = read_port(port_path)
    total = header["inputTicks"]
    errors, mismatches = [], []
    missing = [i for i in range(1, total + 1) if i not in retail]
    if missing:
        errors.append(f"retail coverage missing {len(missing)} samples; first={missing[0]}")
    missing_inputs = [i for i in range(total) if i not in events["input"]]
    if missing_inputs:
        errors.append(f"retail input coverage missing {len(missing_inputs)} samples; first={missing_inputs[0]}")
    if len(rows) != total or summary.get("consumedTicks") != total:
        errors.append(f"port consumed {summary.get('consumedTicks')}/{total} inputs")
    if summary.get("fault") or summary.get("unsupported") or summary.get("stop") != "input_exhausted":
        errors.append(f"port runtime incomplete: {summary}")
    compared = 0
    for row in rows:
        index = row["tick"] + 1
        if index not in retail:
            continue
        compared += 1
        diff = differences(retail[index], row, tolerance)
        if diff:
            mismatches.append({"tick": row["tick"], "differences": diff})
    observed_end = max(retail)-1
    for row in rows[:observed_end+1]:
        tick = row["tick"]
        diff = []
        if tick in events["input"] and events["input"][tick] != row.get("input"):
            diff.append(f"input {events['input'][tick]} vs {row.get('input')}")
        for kind in ("shutter", "collision"):
            if bool(events[kind].get(tick)) != (kind in row):
                diff.append(f"{kind} event {bool(events[kind].get(tick))} vs {kind in row}")
        if tick in events["photo"]:
            photo = events["photo"][tick]
            actual = row.get("shutter", {})
            for rk, pk in (("score", "score"), ("count", "bullets"), ("distance", "distanceMultiplier")):
                if rk in photo and (pk not in actual or abs(photo[rk]-actual[pk]) > tolerance):
                    diff.append(f"photo.{pk} {photo[rk]} vs {actual.get(pk)}")
        if diff:
            mismatches.append({"tick": tick, "differences": diff})
    mismatches.sort(key=lambda r: r["tick"])
    return dict(aligned=not errors and not mismatches, tolerance=tolerance,
                comparedTicks=compared, inputTicks=total, coverageErrors=errors,
                firstDivergence=mismatches[0] if mismatches else None, mismatches=mismatches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("retail", type=Path)
    parser.add_argument("port", type=Path)
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--tolerance", type=float, default=1e-3)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    try:
        report = compare(args.retail, args.port, args.tolerance)
    except (ValueError, KeyError, OSError) as error:
        print(f"INVALID BASELINE: {error}")
        return 2
    if args.json:
        args.json.write_text(json.dumps(report, indent=2), encoding="utf-8")
    for error in report["coverageErrors"]:
        print(f"INCOMPLETE: {error}")
    for mismatch in report["mismatches"] if args.all else report["mismatches"][:1]:
        print(f"DIVERGENCE port tick {mismatch['tick']}: " + "; ".join(mismatch["differences"]))
    print(f"compared {report['comparedTicks']}/{report['inputTicks']} ticks; aligned={report['aligned']}")
    return 0 if report["aligned"] else 1


if __name__ == "__main__":
    sys.exit(main())
