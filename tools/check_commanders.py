"""Compare complete muted battles. Start under Xvfb like check_mission.py."""
import argparse
import csv
from concurrent.futures import ThreadPoolExecutor
from io import StringIO
from pathlib import Path
from statistics import mean, median
import subprocess

from check_mission import build, link


def play(game, level, seed, minutes=40):
    # Each process owns a separate game and a 60 Hz conservation check.
    result = subprocess.run([game, "battle", str(level), str(seed), "--csv", str(minutes)],
                            cwd=build, capture_output=True, text=True)
    if result.returncode or result.stderr.count("12720 PLASTIK") != 2:
        raise RuntimeError(f"Battle failed at difficulty {level}, seed {seed}\n{result.stderr}")

    teams = [[] for _ in range(4)]
    for sample in csv.DictReader(StringIO(result.stdout)):
        teams[int(sample["side"])].append({k: int(v) for k, v in sample.items()})

    survivors = sum(not army[-1]["out"] for army in teams)
    rows = []
    for army in teams:
        last = army[-1]
        opening = next((r for r in army if r["tick"] >= 300*60), last)
        first = next((r["tick"]//60 for r in army if r["kills"]), None)
        row = dict(level=level, seed=seed, side=last["side"], ticks=last["tick"],
                   out=last["out"], hq=last["hq"], first_ko=first, survivors=survivors,
                   first_loss=next((r["tick"]//60 for r in army if r["out"]), None),
                   first_attack=next((r["tick"]//60 for r in army if r["attackers"]), None),
                   opening_trained=opening["trained"], opening_bank=opening["bank"],
                   opening_walls=opening["walls"], opening_delivered=opening["delivered"],
                   first_wall=next((r["tick"]//60 for r in army if r["walls"]), None))
        for name in ("trained", "bank", "delivered", "trips", "kills", "recycled", "remote"):
            row[name] = last[name]
        for name in ("units", "busy", "barracks", "super_barracks", "garages", "super_garages",
                     "airfields", "defenses", "trucks", "halftracks", "dumdums", "scorch", "aircraft", "walls",
                     "doors", "depots", "dozers", "attackers", "outposts"):
            row["peak_"+name] = max(r[name] for r in army)
        rows.append(row)
    return rows


def report(level, rows):
    first = [r["first_ko"] for r in rows if r["first_ko"] is not None]
    contact = f"{median(first):.0f}s" if first else "none"
    resolved = [r["ticks"]/3600 for r in rows if r["survivors"]<=1]
    length = f"{mean(resolved):.1f} min" if resolved else "no results"
    trained = mean(r["opening_trained"] for r in rows)
    defenses = mean(r["peak_defenses"] for r in rows)

    def fielded(name, minimum=1):
        return sum(r["peak_"+name] >= minimum for r in rows)

    print(f"Level {level}  {len(resolved)//4}/{len(rows)//4} resolved  {length}  first KO {contact}  "
          f"{trained:.1f} trained at 5 min  {defenses:.1f} peak defenses")
    print(f"  Of {len(rows)} teams  {fielded('barracks', 2)} multiple barracks  "
          f"{fielded('super_garages')} Super garage  {fielded('scorch')} Scorch  "
          f"{fielded('halftracks')} Half-track  {fielded('dumdums')} Dumdum")
    print(f"  {fielded('walls')} teams built walls  {mean(r['peak_walls'] for r in rows):.1f} peak sections  "
          f"{fielded('depots', 2)} multiple depots  "
          f"{mean(r['opening_delivered'] for r in rows):.0f} PLASTIK delivered at 5 min")
    print(f"  {fielded('outposts')} teams built forward depots, {sum(r['remote']>0 for r in rows)} "
          f"used them for a total of {sum(r['remote'] for r in rows)} PLASTIK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--levels", type=int, choices=range(5), nargs="+", default=range(5))
    parser.add_argument("--seeds", type=int, nargs="+", default=[123, 333, 731])
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--minutes", type=int, default=40, help="Simulation cutoff, from 1 to 240 minutes")
    parser.add_argument("--out", type=Path, help="Save one CSV row per team per battle")
    args = parser.parse_args()
    if not 1 <= args.minutes <= 240:
        parser.error("--minutes must be in [1, 240]")
    game = link("sim")
    results = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for level in args.levels:
            matches = [pool.submit(play, game, level, seed, args.minutes) for seed in args.seeds]
            rows = [row for match in matches for row in match.result()]
            report(level, rows)
            results.extend(rows)
    if args.out:
        with args.out.open("w", newline="") as output:
            writer = csv.DictWriter(output, fieldnames=results[0])
            writer.writeheader()
            writer.writerows(results)
