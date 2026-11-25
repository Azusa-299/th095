"""Run the LV1--LV4 replay corpus without treating a clean VM as alignment."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
from replay_alignment_diff import compare


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--game", type=Path, default=Path("build/th95.exe"))
    parser.add_argument("--archive", type=Path, default=Path("build/th095.dat"))
    parser.add_argument("--replays", type=Path, default=Path("th95样本/全通关REPLAY"))
    parser.add_argument("--retail-baselines", type=Path,
                        help="full per-scene retail.log/metadata.json directories; compare fail-closed")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    game, archive = args.game.resolve(), args.archive.resolve()
    report = {"game": str(game), "gameSha256": digest(game),
              "archive": str(archive), "archiveSha256": digest(archive), "scenes": []}
    environment = dict(os.environ, TH95_DIAG_DEBUG="1")
    passed = True
    for lv, count in ((1, 6), (2, 6), (3, 8), (4, 9)):
        for scene in range(1, count + 1):
            key = f"ud{lv}{scene}"
            replay = (args.replays / f"th95_{key}.rpy").resolve()
            trace = output / f"{key}.jsonl"
            run = subprocess.run([str(game), "--replay-trace", str(replay), str(trace), str(archive)],
                                 cwd=output, env=environment, capture_output=True, timeout=60)
            (output / f"{key}.log").write_bytes(run.stdout + run.stderr)
            rows = [json.loads(line) for line in trace.read_text().splitlines()] if trace.exists() else []
            header = next((r for r in rows if r.get("type") == "header"), {})
            summary = next((r for r in rows if r.get("type") == "summary"), {})
            item = {"level": lv, "scene": scene, "replaySha256": digest(replay),
                    "exitCode": run.returncode, "header": header, "summary": summary,
                    "shutters": [{"tick": r["tick"], **r["shutter"]} for r in rows if "shutter" in r],
                    "collisions": [{"tick": r["tick"], **r["collision"]} for r in rows if "collision" in r]}
            item["outcomeMatchesHeader"] = bool(header and summary and run.returncode == 0
                and summary.get("stop") == "input_exhausted"
                and summary.get("consumedTicks") == header.get("inputTicks")
                and summary.get("score") == header.get("recordedScore")
                and summary.get("photos") == summary.get("requiredPhotos")
                and summary.get("cleared") and not summary.get("dead")
                and not summary.get("fault") and summary.get("unsupported") == 0)
            # A matching outcome is only a triage result, never a retail trace pass.
            item["alignment"] = "unverified"
            passed = passed and item["outcomeMatchesHeader"]
            if args.retail_baselines:
                baseline = args.retail_baselines / f"{lv}{scene}"
                try:
                    metadata = json.loads((baseline / "metadata.json").read_text())
                    if metadata["hashes"]["th095.dat"] != report["archiveSha256"]:
                        raise ValueError("retail and port archives differ")
                    if metadata["hashes"]["replay/th95_01.rpy"] != item["replaySha256"]:
                        raise ValueError("retail and port replay fixtures differ")
                    difference = compare(baseline/"retail.log", trace)
                except (OSError, ValueError, KeyError) as error:
                    difference = dict(aligned=False, coverageErrors=[str(error)])
                (output/f"{key}-diff.json").write_text(json.dumps(difference, indent=2), encoding="utf-8")
                item["alignment"] = "aligned" if difference["aligned"] else "diverged"
                item["comparison"] = difference
                passed = passed and difference["aligned"]
            report["scenes"].append(item)
            print(f"LV{lv}-{scene}: {summary.get('consumedTicks')}/{header.get('inputTicks')} "
                  f"score={summary.get('score')}/{header.get('recordedScore')} "
                  f"photos={summary.get('photos')}/{summary.get('requiredPhotos')} "
                  f"dead={summary.get('dead')} unsupported={summary.get('unsupported')} "
                  f"alignment={item['alignment']}", flush=True)
    (output / "audit.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
