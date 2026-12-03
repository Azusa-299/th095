"""Compare a port --replay-trace JSONL against a retail GDB TICK log.

Retail logs the state before the input tick runs, so retail tick N lines up with
port row N-1. The first divergent tick matters more than the final score: once
the shared RNG stream or a player coordinate differs, every later input runs on a
state the original never had.

usage: python tools/replay_diff.py <retail.log> <port.jsonl> [--all]

The retail log is produced by the observation recipe in
docs/lv2-replay-observation.md (gdb breakpoint on the replay input feeder).
"""
import argparse
import json
import sys
from pathlib import Path

TOLERANCE = 1e-3


def read_retail(path):
    ticks = {}
    for line in path.read_text(errors="replace").splitlines():
        if not line.startswith("TICK "):
            continue
        field = line.split()
        row = {
            "seed": int(field[2]),
            "px": float(field[4]),
            "py": float(field[5]),
            "cx": float(field[6]),
            "cy": float(field[7]),
            "charge": float(field[8]),
            "state": int(field[9]),
        }
        # Columns from index 13 on are either the bare rotation counter
        # (old docs/lv4 script) or `key=value` fields appended by the newer
        # retail_replay_trace.py template. Accept both; never treat a
        # `name=value` token as an integer draw count.
        draws = None
        for token in field[13:]:
            if "=" in token:
                key, value = token.split("=", 1)
                if key == "draws":
                    draws = int(value)
                elif key == "bossX":
                    row["bossX"] = float(value)
                elif key == "bossY":
                    row["bossY"] = float(value)
                elif key == "remaining":
                    row["remaining"] = float(value)
                elif key == "timeScale":
                    row["timeScale"] = float(value)
            elif token.lstrip("-").isdigit():
                draws = int(token)
        row["draws"] = draws
        ticks[int(field[1])] = row
    return ticks


def rotations_between(before, after, limit=4096):
    """Return how many 16-bit seed rotations turn `before` into `after`."""
    seed = before
    for step in range(1, limit + 1):
        seed = ((seed ^ 0x9630) - 25939) & 0xFFFF
        seed = ((seed << 2) | (seed >> 14)) & 0xFFFF
        if seed == after:
            return step
    return None


def read_port(path):
    rows = []
    for line in path.open():
        record = json.loads(line)
        if record.get("type") == "tick":
            rows.append(record)
    return rows


def report_draws(retail, port):
    """Compare the per-frame 16-bit seed rotations of both sides.

    Retail's count comes from the sampled counter column; the port's count is
    derived by walking the rotation chain from one trace row to the next. A
    frame whose counts differ but whose end seeds still agree means the draws
    happened in a different order inside the frame, which is the usual cause of
    a later state divergence.
    """
    mismatches = 0
    compared = 0
    for row, following in zip(port, port[1:]):
        frame = row["tick"] + 1
        retail_before = retail.get(frame, {}).get("draws")
        retail_after = retail.get(frame + 1, {}).get("draws")
        if retail_before is None or retail_after is None:
            continue
        compared += 1
        seed_after = retail.get(frame + 1, {}).get("seed")
        if seed_after is not None and seed_after != following["seed"]:
            # Past this frame the streams are different streams, so the derived
            # per-frame counts are no longer comparable.
            print(f"frame {frame} ends the aligned seed stream: retail "
                  f"{retail_after - retail_before} rotations to {seed_after}, port "
                  f"{rotations_between(row['seed'], following['seed'])} to "
                  f"{following['seed']}")
            mismatches += 1
            break
        port_draws = 0 if row["seed"] == following["seed"] else rotations_between(
            row["seed"], following["seed"])
        if port_draws is None:
            print(f"frame {frame}: port seed {following['seed']} is not on the rotation chain "
                  f"from {row['seed']}")
            mismatches += 1
            break
        retail_count = retail_after - retail_before
        if port_draws != retail_count:
            mismatches += 1
            if mismatches <= 40:
                print(f"frame {frame}: retail {retail_count} rotations, port {port_draws}")
    print(f"compared {compared} frames, {mismatches} with different rotation counts")
    return 0 if mismatches == 0 else 1


def differences(retail, port_row):
    out = []
    if retail["seed"] != port_row["seed"]:
        out.append(f"seed {retail['seed']} vs {port_row['seed']}")
    for name, expected, actual in (
        ("px", retail["px"], port_row["player"][0]),
        ("py", retail["py"], port_row["player"][1]),
        ("cx", retail["cx"], port_row["camera"][0]),
        ("cy", retail["cy"], port_row["camera"][1]),
        ("charge", retail["charge"], port_row["charge"]),
    ):
        if abs(expected - actual) > TOLERANCE:
            out.append(f"{name} {expected:.5f} vs {actual:.5f}")
    if retail["state"] != port_row["cameraState"]:
        out.append(f"state {retail['state']} vs {port_row['cameraState']}")
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("retail")
    parser.add_argument("port")
    parser.add_argument("--all", action="store_true",
                        help="list every divergent tick instead of the first")
    parser.add_argument("--draws", action="store_true",
                        help="compare per-frame seed rotations instead of state")
    args = parser.parse_args()

    retail = read_retail(Path(args.retail))
    port = read_port(Path(args.port))
    if args.draws:
        return report_draws(retail, port)
    diverged = 0
    first = None
    for index in sorted(retail):
        if index < 1 or index - 1 >= len(port):
            continue
        diffs = differences(retail[index], port[index - 1])
        if not diffs:
            continue
        diverged += 1
        if first is None:
            first = index
            print(f"FIRST DIVERGENCE retail tick {index} (port tick {index - 1}): "
                  + "; ".join(diffs))
            if not args.all:
                break
        elif args.all:
            print(f"tick {index}: " + "; ".join(diffs))
    if first is None:
        compared = min(len(port), max(retail))
        print(f"no divergence over {compared} ticks")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
