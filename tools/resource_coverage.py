"""Static ECL/ANM opcode coverage matrix for planning the next level.

Cross-references the opcodes actually used by the DAT's per-level resources
against the opcodes the port implements, so missing VM/ANM capabilities are
known before a replay run hits them mid-flight. Read-only.

Implemented opcode sets are parsed from the source switches themselves:
  - ECL:  the outer `switch (command.opcode)` in src/scenes/level_sim_vm.cpp
  - ANM:  the `switch (i.opcode)` in src/formats/anm.cpp
Both switches use literal `case N:` labels; nested switches (ECL op 118's
callback switch, ANM op 67's mode handling) sit at a deeper brace depth and
are excluded.

Usage:
  python tools/resource_coverage.py [--resources build/audit-th095]
                                    [--source-dir src] [--output report.md]
The resources directory is a `th95.exe --extract` dump; it is created from
build/th095.dat automatically when missing.
"""
import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Per-level resource prefixes; extend when a level enters alignment.
ECL_PATTERN = re.compile(r"ecl(\d+)_[a-d]\.ecl$")
ENM_PATTERN = re.compile(r"enm(\d+)\.anm$")
SHARED_ANMS = ["bullet.anm", "front.anm", "player.anm"]


def implemented_opcodes(source_path, marker):
    """Collect `case N:` labels at the brace depth of the matched switch."""
    text = source_path.read_text(encoding="utf-8")
    start = text.index(marker)
    depth = 0
    opcodes = set()
    switch_depth = None
    for match in re.finditer(r"[{}]|\bcase (\d+):", text[start:]):
        token, case = match.group(0), match.group(1)
        if token == "{":
            depth += 1
            # The first brace after the marker is the switch's own opening.
            if switch_depth is None:
                switch_depth = depth
        elif token == "}":
            depth -= 1
            if switch_depth is not None and depth < switch_depth:
                break
        elif switch_depth is not None and depth == switch_depth:
            opcodes.add(int(case))
    return opcodes


def ecl_opcodes(data):
    """Opcode usage per script: mirrors ecl_inspect.py's 12-byte layout."""
    count, _ = struct.unpack_from("<HH", data, 4)
    usage = {}
    for script in range(count):
        pointer = struct.unpack_from("<I", data, 0x48 + script * 4)[0]
        seen = set()
        position = pointer
        while position + 12 <= len(data):
            _, opcode, size, _, _ = struct.unpack_from("<IHHHH", data, position)
            if size < 12 or position + size > len(data):
                raise ValueError(f"ecl script {script}: bad size {size} at {position:#x}")
            seen.add(opcode)
            position += size
            if opcode == 65535:
                break
        usage[script] = seen
    return usage


def anm_scripts(data):
    """Script id -> opcode set; mirrors anm_inspect.py's page walk."""
    scripts = {}
    base = 0
    for _ in range(4096):
        if len(data) - base < 64:
            break
        count_sprites = struct.unpack_from("<I", data, base)[0]
        count_scripts = struct.unpack_from("<I", data, base + 4)[0]
        next_offset = struct.unpack_from("<I", data, base + 56)[0]
        span = next_offset if next_offset else len(data) - base
        if struct.unpack_from("<I", data, base + 40)[0] != 4:
            raise ValueError(f"anm page at {base:#x}: unsupported version")
        limits = [span]
        if struct.unpack_from("<I", data, base + 52)[0]:
            limits.append(struct.unpack_from("<I", data, base + 48)[0])
        starts = [struct.unpack_from("<I", data, base + 64 + count_sprites * 4 + j * 8 + 4)[0]
                  for j in range(count_scripts)]
        for i in range(count_scripts):
            descriptor = base + 64 + count_sprites * 4 + i * 8
            script_id, start = struct.unpack_from("<II", data, descriptor)
            end = min(limits + [s for s in starts if s > start])
            seen = set()
            cursor = start
            while base + cursor + 8 <= base + end:
                opcode, size = struct.unpack_from("<HH", data, base + cursor)
                if opcode == 0xFFFF:
                    break
                if size < 8 or cursor + size > span:
                    raise ValueError(f"anm script {script_id}: bad size {size}")
                seen.add(opcode)
                cursor += size
            merged = scripts.setdefault(script_id, set())
            merged |= seen
        if not next_offset:
            break
        base += next_offset
    return scripts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--resources", type=Path, default=Path("build/audit-th095"),
                        help="th95.exe --extract dump (created when missing)")
    parser.add_argument("--source-dir", type=Path, default=Path("src"))
    parser.add_argument("--output", type=Path, help="write a markdown report")
    parser.add_argument("--check", action="store_true",
                        help="print the parsed implemented sets and exit")
    args = parser.parse_args()

    ecl_implemented = implemented_opcodes(
        args.source_dir / "scenes/level_sim_vm.cpp", "switch (command.opcode)")
    anm_implemented = implemented_opcodes(
        args.source_dir / "formats/anm.cpp", "switch(i.opcode)")
    if args.check:
        print(f"ECL implemented ({len(ecl_implemented)}): {sorted(ecl_implemented)}")
        print(f"ANM implemented ({len(anm_implemented)}): {sorted(anm_implemented)}")
        return 0
    if not ecl_implemented or not anm_implemented:
        sys.exit("error: implemented-opcode parse produced an empty set")

    resources = args.resources.resolve()
    if not resources.exists():
        game = ROOT / "build/th95.exe"
        archive = ROOT / "build/th095.dat"
        if not game.exists() or not archive.exists():
            sys.exit(f"error: {resources} missing; run th95.exe --extract first")
        print(f"extracting {archive.name} -> {resources}", flush=True)
        subprocess.run([str(game), "--extract", str(resources), str(archive)],
                       check=True, timeout=120)

    ecl_files = sorted(p for p in resources.iterdir() if ECL_PATTERN.search(p.name))
    anm_files = sorted(p for p in resources.iterdir() if ENM_PATTERN.search(p.name)) \
        + [p for name in SHARED_ANMS if (resources / name).exists()
           for p in [resources / name]]
    if not ecl_files:
        sys.exit(f"error: no ecl files found in {resources}")

    lines = ["# Resource opcode coverage", ""]
    for level in sorted({int(ECL_PATTERN.search(p.name).group(1)) for p in ecl_files}):
        lines.append(f"## LV{level}")
        lines.append("")
        missing_any = False
        for path in [p for p in ecl_files if int(ECL_PATTERN.search(p.name).group(1)) == level]:
            usage = ecl_opcodes(path.read_bytes())
            used = set().union(*usage.values())
            missing = used - ecl_implemented - {65535}
            detail = [f"script {script}" for script, seen in usage.items() if missing & seen]
            lines.append(f"- `{path.name}`: {len(usage)} scripts, "
                         f"{len(used)} opcodes used"
                         + (f", **missing {sorted(missing)}** ({', '.join(detail)})"
                            if missing else ""))
            missing_any = missing_any or bool(missing)
        for path in anm_files:
            match = ENM_PATTERN.search(path.name)
            if match and int(match.group(1)) != level:
                continue
            scripts = anm_scripts(path.read_bytes())
            used = set().union(*scripts.values()) if scripts else set()
            missing = used - anm_implemented - {65535}
            lines.append(f"- `{path.name}`: {len(scripts)} scripts, "
                         f"{len(used)} opcodes used"
                         + (f", **missing {sorted(missing)}**" if missing else ""))
            missing_any = missing_any or bool(missing)
        lines.append("")
        if not missing_any:
            lines[-1] = "_no unimplemented opcode in this level's resources_\n"
        else:
            lines.append("_check the missing opcodes against the retail jump tables "
                         "before starting replay alignment_")
            lines.append("")
    report = "\n".join(lines)
    print(report)
    if args.output:
        args.output.write_text(report, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
