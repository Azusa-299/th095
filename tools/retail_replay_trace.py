"""Stage immutable original fixtures and observe replay state using retail GDB.

This launches the original GUI executable. Each scene has an isolated writable
directory; replay, EXE, DAT and BGM inputs are copied or linked without edits.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import struct
from replay_payload import decode_payload


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def script(seed, count, detail_ticks=(), anm_events=False, world_state_ticks=(), visual_state_ticks=()):
    template = Path("tools/retail_trace.gdb").read_text()
    template = template.replace("set $seed = 33000", f"set $seed = {seed}")
    template = template.replace("set $endTick = 2132", f"set $endTick = {count}")
    template = template.replace("lv2-trace.log", "retail.log")
    start = template.index("  set $bx = 0.0")
    end = template.index("  if $tick >= $endTick", start)
    # Direct expressions avoid a MinGW GDB bug with negative float convenience
    # variables (legacy logs printed $bx as nan for a perfectly finite value).
    fields = ', *(unsigned short *)0x4be208, *(int *)($level + 0x114), *(float *)($player + 0x1e30), *(float *)($player + 0x1e34), *(float *)($player + 0x2a00), *(float *)($player + 0x2a04), *(float *)($player + 0x29bc), *(int *)($player + 0x1e3c)'
    prefix = '  printf "TICK %d %u %d %.9g %.9g %.9g %.9g %.9g %d ", $tick' + fields + '\n'
    extra = '''  if $boss != 0
    printf "%.9g %.9g ", *(float *)($boss+10400), *(float *)($boss+10404)
  else
    printf "0 0 "
  end
  printf "%.9g enemyCount=%d bulletCount=%d photos=%d attempts=%d timeScale=%.9g draws=%u\\n", *(float *)($level+0x10c), *(int *)(*(char **)0x4bddc0+2534956), *(int *)(*(char **)0x4bdd98+2606516), *(int *)($player+10724), *(int *)($player+10728), *(float *)0x4bded8, *(unsigned short *)0x4be20c
  printf "INPUT %d %u %u %u\\n", $tick, **(unsigned short **)($ecx+16), (*(unsigned short **)($ecx+16))[1], (*(unsigned short **)($ecx+16))[2]
'''
    sample = prefix + extra.split('  printf "INPUT')[0]
    details = ''
    if detail_ticks:
        condition = ' || '.join(f'$tick == {tick}' for tick in detail_ticks)
        details = f'''  if {condition}
    set $enemySlot = 0
    while $enemySlot < 128
      set $enemy = *(char **)0x4bddc0 + 19968 + 19648 * $enemySlot
      if (*(int *)($enemy + 11252) & 1) != 0
        printf "ENEMY %d %.9g %.9g %.9g %.9g %d\\n", $enemySlot, *(float *)($enemy + 10400), *(float *)($enemy + 10404), *(float *)($enemy + 10424), *(float *)($enemy + 10428), *(int *)($enemy + 11252)
      end
      set $enemySlot = $enemySlot + 1
    end
    printf "PLAYER %d scale=%.9g\\n", $tick, *(float *)($player + 10776)
    eval "dump binary memory enemies-%d.bin %p %p", $tick, *(char **)0x4bddc0+19968, *(char **)0x4bddc0+19968+128*19648
    eval "dump binary memory bullets-%d.bin %p %p", $tick, *(char **)0x4bdd98+76, *(char **)0x4bdd98+76+1600*1628
    eval "dump binary memory items-%d.bin %p %p", $tick, *(char **)0x4c45dc+4, *(char **)0x4c45dc+4+150*760
    if $boss != 0
      eval "dump binary memory boss-%d.bin %p %p", $tick, $boss, $boss+11500
    end
  end
'''
    # The final input has no subsequent input callback. Observe its completed
    # state after all draw tasks. The priority-3 replay draw callback is too
    # early: the level's remaining timer is finalised later in the frame.
    tail = template[end:]
    tail = tail.replace('  if $tick >= $endTick - 1\n    quit\n  end\n', '')
    final = '''break *0x420981 if $tick == $endTick - 1
commands
  silent
  set $tick = $endTick
''' + sample + '''  quit
end
'''
    animation = ''
    if visual_state_ticks:
        condition = ' || '.join(f'$tick == {tick}' for tick in visual_state_ticks)
        animation += f'''break *0x420981 if {condition}
commands
  silent
  eval "dump binary memory player-visual-%d.bin %p %p", $tick, *(char **)0x4c4e70, *(char **)0x4c4e70+10820
  set $visual = *(char **)(*(char **)0x4ca1b8 + 3676180)
  set $visualIndex = 0
  while $visual != 0
    eval "dump binary memory independent-%d-%d.bin %p %p", $tick, $visualIndex, $visual, $visual+716
    set $visualIndex = $visualIndex + 1
    set $visual = *(char **)$visual
  end
  continue
end
'''
    if world_state_ticks:
        condition = ' || '.join(f'$tick == {tick}' for tick in world_state_ticks)
        animation += f'''break *0x402750 if {condition}
commands
  silent
  eval "dump binary memory world-%d.bin %p %p", $tick, $ecx, $ecx+8220
  eval "dump binary memory world-anms-%d.bin %p %p", $tick, *(char **)($ecx+244), *(char **)($ecx+244)+716* *(unsigned short *)(*(char **)$ecx+2)
  eval "dump binary memory camera-%d.bin 0x4c4854 0x4c4a14", $tick
  continue
end
'''
    if anm_events:
        animation += '''break *0x445060 if $tick >= 0
commands
  silent
  printf "ANM_CREATE %d script=%d scale=%.9g seed=%u\\n", $tick, *(int *)($esp+8), *(float *)0x4bded8, *(unsigned short *)0x4be208
  continue
end
break *0x441710 if $tick >= 0
commands
  silent
  printf "ANM_RING %d object=%p script=%d clock=%d/%.9g scale=%.9g seed=%u fctrl=%u\\n", $tick, $ecx, *(short *)($ecx+570), *(int *)($ecx+88), *(float *)($ecx+84), *(float *)0x4bded8, *(unsigned short *)0x4be208, $fctrl
  continue
end
'''
        if detail_ticks:
            condition = ' || '.join(f'$tick == {tick}' for tick in detail_ticks)
            details += f'''  if {condition}
    set $anm = *(char **)(*(char **)0x4ca1b8 + 3676180)
    while $anm != 0
      printf "ANM_STATE %d object=%p script=%d clock=%d/%.9g flags=%u\\n", $tick, $anm, *(short *)($anm+570), *(int *)($anm+88), *(float *)($anm+84), *(unsigned int *)($anm+552)
      set $anm = *(char **)$anm
    end
  end
'''
    return (template[:start] + prefix + extra + details + tail).replace('\nrun\n', '\n'+final+animation+'run\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--scenes", nargs="+", default=[f"{lv}{s}" for lv, n in ((1,6),(2,6),(3,8),(4,9)) for s in range(1,n+1)])
    parser.add_argument("--audit", type=Path, default=Path("build/alignment/bullet-callbacks/audit.json"))
    parser.add_argument("--retail", type=Path, default=Path("build/lv2-retail"))
    parser.add_argument("--gdb", type=Path, default=Path("D:/tool/scoop/apps/mingw/current/bin/gdb.exe"))
    parser.add_argument("--ticks", type=int)
    parser.add_argument("--detail-ticks", nargs="*", type=int, default=[])
    parser.add_argument("--anm-events", action="store_true")
    parser.add_argument("--world-state-ticks", nargs="*", type=int, default=[])
    parser.add_argument("--visual-state-ticks", nargs="*", type=int, default=[])
    parser.add_argument("--replay", type=Path, help="override fixture for one scene (e.g. a port-recorded replay)")
    args = parser.parse_args()
    if args.replay and len(args.scenes) != 1:
        parser.error("--replay requires exactly one scene")
    audit = json.loads(args.audit.read_text(encoding="utf-8"))
    passed = True
    for key in args.scenes:
        scene = next(s for s in audit["scenes"] if f"{s['level']}{s['scene']}" == key)
        target = (args.output / key).resolve()
        target.mkdir(parents=True, exist_ok=True)
        for name in ("th095.exe", "th095.dat", "thbgm.dat"):
            source, dest = (args.retail / name).resolve(), target / name
            if not dest.exists():
                os.link(source, dest)
            if sha(source) != sha(dest):
                raise ValueError(f"fixture hash differs: {dest}")
        shutil.copy2(args.retail / "th095.cfg", target / "th095.cfg")
        replay = args.replay or Path(f"th95样本/全通关REPLAY/th95_ud{key}.rpy")
        (target / "replay").mkdir(exist_ok=True)
        shutil.copy2(replay, target / "replay/th95_01.rpy")
        header = scene["header"]
        if args.replay:
            body, size = decode_payload(replay.read_bytes())
            if len(body) != size or len(body) < 248:
                raise ValueError("invalid override replay body")
            if body[2] != scene["level"]-1 or body[3] != scene["scene"]-1:
                raise ValueError("override replay belongs to a different scene")
            header = dict(mission=struct.unpack_from('<H', body)[0],
                          seed=struct.unpack_from('<H', body, 4)[0],
                          inputTicks=struct.unpack_from('<I', body, 240)[0]//6,
                          recordedScore=struct.unpack_from('<I', body, 20)[0])
        count = min(args.ticks, header["inputTicks"]) if args.ticks else header["inputTicks"]
        (target / "trace.gdb").write_text(script(header["seed"], count, args.detail_ticks, args.anm_events,
                                               args.world_state_ticks, args.visual_state_ticks), encoding="utf-8")
        metadata = {"level":scene["level"], "scene":scene["scene"], "header":header,
                    "requestedTicks":count, "hashes":{n:sha(target/n) for n in ("th095.exe","th095.dat","th095.cfg","replay/th95_01.rpy")}}
        print(f"Observe LV{scene['level']}-{scene['scene']}: {count} ticks", flush=True)
        try:
            result = subprocess.run([str(args.gdb), "-batch", "-x", "trace.gdb"], cwd=target,
                capture_output=True, timeout=max(180, count//(5 if args.anm_events else 10)), creationflags=subprocess.CREATE_NO_WINDOW)
            (target / "gdb-console.log").write_bytes(result.stdout+result.stderr)
            metadata["exitCode"] = result.returncode
        except subprocess.TimeoutExpired as error:
            metadata["timeout"] = True
            (target / "gdb-console.log").write_bytes((error.stdout or b"")+(error.stderr or b""))
        lines = (target / "retail.log").read_text(errors="replace").splitlines() if (target / "retail.log").exists() else []
        ticks = [int(l.split()[1]) for l in lines if l.startswith("TICK ")]
        metadata["sampledTicks"] = len(ticks)
        metadata["lastSample"] = max(ticks, default=-1)
        metadata["complete"] = (metadata.get("exitCode") == 0 and not metadata.get("timeout")
                                and ticks == list(range(count+1)))
        passed = passed and metadata["complete"]
        (target / "metadata.json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
        print(f"LV{key}: samples={len(ticks)} last={metadata['lastSample']} exit={metadata.get('exitCode')} timeout={metadata.get('timeout',False)}", flush=True)
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
