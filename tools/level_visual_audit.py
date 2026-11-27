"""Capture the same replay input ticks in retail and port, without rescaling.

Requires the original executable, GDB, a D3D desktop and Pillow/numpy. The
retail screenshot hotkey is injected after logic/rendering, never into the
replay input stream. Results are paired by result-page display frame 60.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from retail_replay_trace import sha


def checkpoints(trace):
    rows = [json.loads(line) for line in trace.read_text().splitlines()]
    ticks = [r for r in rows if r.get("type") == "tick"]
    shots = [r["tick"] for r in ticks if "shutter" in r]
    points = {0, 60, 120, 240, len(ticks)-1}
    for shot in [shots[0], shots[1], shots[-1]]:
        points.update(shot+delta for delta in (-10, -1, 0, 4, 20, 36, 65))
    points = sorted(p for p in points if 0 <= p < len(ticks))
    return rows[0], points


def capture_script(seed, points, input_ticks):
    template = Path("tools/retail_trace.gdb").read_text()
    # Keep only the two browser-navigation probes; no simulation state writes.
    start = template.index("break *0x435130")
    template = template[:start]
    template = template.replace("lv2-trace.log", "capture.log")
    condition = " || ".join(f"$tick == {p}" for p in points)
    return template + f'''set $last = -2
set $resultFrame = -1
set $capture = 0
set $endTick = {input_ticks}
break *0x434830 if *(unsigned int *)$ecx == 1 && *(unsigned short *)(*(char **)($ecx + 32) + 4) == {seed}
commands
  silent
  set $tick = *(int *)($ecx + 28)
  continue
end
break *0x428e90 if $tick >= $endTick - 1
commands
  silent
  set $resultFrame = 0
  printf "RESULT_OPEN %d\\n", $tick
  continue
end
break *0x4288b0 if $tick >= $endTick - 1
commands
  silent
  set $resultFrame = 0
  printf "RESULT_OPEN %d\\n", $tick
  continue
end
break *0x420981 if $tick >= 0
commands
  silent
  if $tick >= $endTick - 1 && $resultFrame >= 60 && *(int *)0x4c4b98 == 0
    quit
  end
  if $resultFrame >= 0
    set $resultFrame = $resultFrame + 1
  end
  if ($tick != $last && ({condition})) || $resultFrame == 60
    set $last = $tick
    set $capture = 1
    set $key = *(unsigned short *)0x4be21e
    set *(unsigned short *)0x4be21e = $key | 0x800
    if $resultFrame == 60
      printf "CAPTURE result\\n"
    else
      printf "CAPTURE %d\\n", $tick
    end
  end
  continue
end
break *0x420a03 if $capture == 1
commands
  silent
  set $capture = 0
  set *(unsigned short *)0x4be21e = $key
  continue
end
run
'''


REGIONS = {"full": (0, 0, 640, 480), "playfield": (128, 16, 512, 464),
           "photoCentre": (192, 144, 448, 336), "resultBackground": (128, 16, 512, 464),
           "bestPhoto": (128, 16, 384, 208), "hudAndGutters": None,
           "hudTop": (0, 0, 640, 32)}


def compare(directory, points):
    import numpy as np
    from PIL import Image, ImageChops, ImageEnhance
    target = directory / "comparison"
    target.mkdir(exist_ok=True)
    report = []
    for label in [str(p) for p in points] + ["result"]:
        retail = Image.open(directory / "retail" / (label+".png")).convert("RGB")
        port = Image.open(directory / "port" / (label+".png")).convert("RGB")
        if retail.size != (640, 480) or port.size != retail.size:
            raise ValueError("capture size mismatch; recapture without resizing")
        diff = ImageChops.difference(retail, port)
        pixels = np.asarray(diff, dtype=np.float64)
        metrics = {}
        for name, box in REGIONS.items():
            if box:
                x0, y0, x1, y1 = box
                selected = pixels[y0:y1, x0:x1]
            else:
                mask = np.ones((480, 640), dtype=bool)
                mask[16:464, 128:512] = False
                selected = pixels[mask]
            metrics[name] = float(selected.mean())
        canvas = Image.new("RGB", (1280, 960))
        for im, xy in zip((retail, port, diff, ImageEnhance.Brightness(diff).enhance(4)),
                          ((0, 0), (640, 0), (0, 480), (640, 480))):
            canvas.paste(im, xy)
        canvas.save(target / (label+".png"))
        report.append(dict(checkpoint=label, meanAbsoluteError=metrics))
    (directory / "visual-diff.json").write_text(json.dumps(report, indent=2))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--scenes", nargs="+", default=["11", "21", "31", "45"])
    parser.add_argument("--traces", type=Path, default=Path("build/alignment/thaw-order"))
    parser.add_argument("--game", type=Path, default=Path("build/th95.exe"))
    parser.add_argument("--retail", type=Path, default=Path("build/lv2-retail"))
    parser.add_argument("--gdb", type=Path, default=Path("D:/tool/scoop/apps/mingw/current/bin/gdb.exe"))
    parser.add_argument("--compare-only", action="store_true")
    parser.add_argument("--retail-captures", type=Path,
                        help="reuse immutable retail PNGs/metadata in a fresh output directory")
    args = parser.parse_args()
    for key in args.scenes:
        directory = (args.output/key).resolve()
        header, points = checkpoints(args.traces/f"ud{key}.jsonl")
        if args.retail_captures and not args.compare_only:
            source = args.retail_captures/key
            metadata = json.loads((source/"metadata.json").read_text())
            replay = Path(f"th95样本/全通关REPLAY/th95_ud{key}.rpy").resolve()
            if (metadata["checkpoints"] != points
                or metadata["hashes"]["replay/th95_01.rpy"] != sha(replay)
                or metadata["hashes"]["th095.dat"] != sha(args.retail/"th095.dat")):
                raise ValueError("retail capture fixture/checkpoints mismatch")
            directory.mkdir(parents=True, exist_ok=False)
            (directory/"retail").mkdir()
            for label in [str(p) for p in points]+["result"]:
                os.link((source/"retail"/(label+".png")).resolve(),directory/"retail"/(label+".png"))
            metadata["retailCaptureSource"] = str(source.resolve())
            metadata["portSha256"] = sha(args.game.resolve())
        elif not args.compare_only:
            directory.mkdir(parents=True, exist_ok=True)
            retail = directory/"retail"
            retail.mkdir(exist_ok=True)
            if (retail/"snapshot").exists():
                raise ValueError("use a new output directory to preserve earlier raw captures")
            for name in ("th095.exe", "th095.dat", "thbgm.dat"):
                source, dest = (args.retail/name).resolve(), retail/name
                if not dest.exists(): os.link(source, dest)
                if sha(source) != sha(dest): raise ValueError("retail fixture hash mismatch")
            shutil.copy2(args.retail/"th095.cfg", retail/"th095.cfg")
            replay = Path(f"th95样本/全通关REPLAY/th95_ud{key}.rpy").resolve()
            (retail/"replay").mkdir(exist_ok=True)
            shutil.copy2(replay, retail/"replay/th95_01.rpy")
            (retail/"capture.gdb").write_text(
                capture_script(header["seed"], points, header["inputTicks"]))
            metadata = dict(header=header, checkpoints=points, resultDisplayFrame=60,
                hashes={n:sha(retail/n) for n in ("th095.exe", "th095.dat", "th095.cfg", "replay/th95_01.rpy")},
                portSha256=sha(args.game.resolve()),
                regions={k:list(v) if v else "outside playfield" for k,v in REGIONS.items()})
            print(f"LV{key} retail: {len(points)} checkpoints", flush=True)
            run = subprocess.run([str(args.gdb.resolve()), "-batch", "-x", "capture.gdb"],
                cwd=retail, capture_output=True, timeout=max(240, header["inputTicks"]//8),
                creationflags=subprocess.CREATE_NO_WINDOW)
            (retail/"console.log").write_bytes(run.stdout+run.stderr)
            log = (retail/"capture.log").read_text(errors="replace")
            labels = re.findall(r"^CAPTURE (\w+)$", log, re.M)
            snapshots = sorted((retail/"snapshot").glob("*.bmp"))
            if run.returncode or len(snapshots) != len(points)+1 or labels != [str(p) for p in points]+["result"]:
                raise ValueError(f"incomplete retail capture: {len(snapshots)} files, labels={labels}")
            from PIL import Image
            for label, snapshot in zip(labels, snapshots):
                im = Image.open(snapshot)
                if im.size != (640, 480): raise ValueError("retail resolution mismatch")
                im.convert("RGB").save(retail/(label+".png"))
        if not args.compare_only:
            environment = dict(os.environ, TH95_REPLAY_CHECKPOINTS=",".join(map(str, points)))
            port = directory/"port"
            port.mkdir(exist_ok=True)
            run = subprocess.run([str(args.game.resolve()), "--replay-frames", str(replay), str(port),
                                  str((args.retail/"th095.dat").resolve())],
                                 cwd=port, env=environment, capture_output=True, timeout=240,
                                 creationflags=subprocess.CREATE_NO_WINDOW)
            (port/"console.log").write_bytes(run.stdout+run.stderr)
            if run.returncode: raise ValueError(f"port capture failed: {run.returncode}")
            (directory/"metadata.json").write_text(json.dumps(metadata, indent=2))
        report = compare(directory, points)
        print(f"LV{key}: {len(report)} paired images; result MAE {report[-1]['meanAbsoluteError']['full']:.3f}", flush=True)


if __name__ == "__main__":
    main()
