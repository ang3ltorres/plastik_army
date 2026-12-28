"""Compare complete muted battles. Start under Xvfb like check_mission.py."""
import argparse
import csv
from concurrent.futures import ThreadPoolExecutor
from io import StringIO
from pathlib import Path
from statistics import mean, median
import subprocess

from check_mission import build, link


def recovery(army):
    """A new delivery proves that the entire supply chain is working again."""
    lost = None
    outages = resumed = longest = waves = flank = rallies = alerts = 0
    collapses = rebuilt = 0
    mobilized = recovering = False
    previous = {}
    for row in army:
        if row["out"]:
            break
        # Require an established army and a deep loss. This excludes
        # the opening climb from four starting units to a full squad.
        if row["units"] >= 10:
            rebuilt += recovering
            mobilized, recovering = True, False
        elif mobilized and row["units"] <= 5:
            collapses += 1
            mobilized, recovering = False, True
        if row["attackers"] and not previous.get("attackers"):
            waves += 1
            flank += row["road"] >= 0
        rallies += row["regroup"] and not previous.get("regroup")
        alerts += row["guard"] and not previous.get("guard")
        if lost is None and (not row["trucks"] or not row["depots"]):
            outages += 1
            lost = row
        if lost is not None:
            longest = max(longest, row["tick"] - lost["tick"])
            if row["trips"] > lost["trips"]:
                resumed += 1
                lost = None
        previous = row
    # Losing the HQ in the same fight does not imply a broken planner.
    stranded = lost is not None and previous["tick"] - lost["tick"] >= 120*60
    return dict(outages=outages, resumed=resumed, longest_outage_s=round(longest/60, 1),
                stranded=int(stranded), collapses=collapses, rebuilt=rebuilt,
                waves=waves, flanking=flank, regroups=rallies, alerts=alerts)


setbacks = ("blackout", "selloff", "reserve", "dualloss", "lostroute", "lostconvoy", "lostcolumn")


def play(game, level, seed, minutes=40, check_setbacks=False, battlefield="hill"):
    # Apply the same losses to each difficulty before letting the AI
    # fight normally. Each controlled start has its own treasury assertions.
    if check_setbacks:
        for name in setbacks:
            case = subprocess.run([game, name, str(level), str(seed)], cwd=build,
                                  capture_output=True, text=True)
            if case.returncode:
                raise RuntimeError(f"{name} failed at difficulty {level}, seed {seed}\n{case.stderr}")

    # Each process owns a separate game and a 60 Hz conservation check.
    result = subprocess.run([game, "battle", str(level), str(seed), "--csv", str(minutes), "--map", battlefield],
                            cwd=build, capture_output=True, text=True)
    plastik, energy = {"hill": (54600, 19200), "hose": (46600, 37200), "range": (96600, 36000)}[battlefield]
    if (result.returncode or result.stderr.count(f"   {plastik} PLASTIK   sources ") != 2 or
            result.stderr.count(f"  {energy} energy   sources ") != 2):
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
                   opening_energy=opening["energy"], opening_energy_delivered=opening["energy_delivered"],
                   first_hq2=next((r["tick"]//60 for r in army if r["hq_level"]>=2), None),
                   first_hq3=next((r["tick"]//60 for r in army if r["hq_level"]>=3), None),
                   opening_walls=opening["walls"], opening_delivered=opening["delivered"],
                   first_wall=next((r["tick"]//60 for r in army if r["walls"]), None),
                   first_outpost=next((r["tick"]//60 for r in army if r["outposts"]), None),
                   first_remote=next((r["tick"]//60 for r in army if r["remote"] or r["remote_energy"]), None))
        for name in ("trained", "bank", "delivered", "trips", "kills", "recycled", "remote",
                     "energy", "energy_delivered", "energy_spent", "remote_energy"):
            row[name] = last[name]
        for name in ("units", "busy", "barracks", "super_barracks", "garages", "super_garages",
                     "airfields", "defenses", "trucks", "halftracks", "dumdums", "scorch", "aircraft", "walls",
                     "doors", "depots", "dozers", "attackers", "outposts", "outpost_guards",
                     "forward_lines", "forward_training", "forward_supply", "strikers", "radars", "forward_radars",
                     "hq_level", "operators", "paratroopers", "calls", "wire_posts", "wire_links"):
            row["peak_"+name] = max(r[name] for r in army)
        for name in ("working_posts", "armed_posts", "walled_posts", "staffed_posts", "combined_posts"):
            row[name] = sum(r[name] for r in army)
        row.update(recovery(army))
        rows.append(row)
    return rows


def report(level, rows):
    first = [r["first_ko"] for r in rows if r["first_ko"] is not None]
    contact = f"{median(first):.0f}s" if first else "none"
    resolved = [r["ticks"]/3600 for r in rows if r["survivors"]<=1]
    length = f"{mean(resolved):.1f} min" if resolved else "no results"
    trained = mean(r["opening_trained"] for r in rows)
    defenses = mean(r["peak_defenses"] for r in rows)
    # Delivery counters survive destruction. Weigh by material rather
    # than averaging the fractions of rich and nearly bankrupt teams.
    delivered = sum(r["delivered"] for r in rows)
    remote = sum(r["remote"] for r in rows)
    remote_energy = sum(r["remote_energy"] for r in rows)
    share = f"{remote/delivered:.1%}" if delivered else "no deliveries"
    first_load = [r["first_remote"] for r in rows if r["first_remote"] is not None]
    debut = f"{median(first_load):.0f}s" if first_load else "none"

    def fielded(name, minimum=1):
        return sum(r["peak_"+name] >= minimum for r in rows)

    print(f"Level {level}  {len(resolved)//4}/{len(rows)//4} resolved  {length}  first KO {contact}  "
          f"{trained:.1f} trained at 5 min  {defenses:.1f} peak defenses")
    print(f"  Of {len(rows)} teams  {fielded('barracks', 2)} multiple barracks  "
          f"{fielded('super_garages')} Super garage  {fielded('scorch')} Scorch  "
          f"{fielded('halftracks')} Half-track  {fielded('dumdums')} Dumdum")
    print(f"  {fielded('hq_level', 2)} HQ 2  {fielded('hq_level', 3)} HQ 3  {fielded('operators')} radio  "
          f"{fielded('calls')} requested support  {fielded('paratroopers')} airborne  {fielded('wire_links')} wire")
    print(f"  {sum(r['energy_delivered'] for r in rows)} energy delivered  "
          f"{sum(r['energy_spent'] for r in rows)} energy spent")
    print(f"  {fielded('walls')} teams built walls  {mean(r['peak_walls'] for r in rows):.1f} peak sections  "
          f"{fielded('depots', 2)} multiple depots  "
          f"{mean(r['opening_delivered'] for r in rows):.0f} PLASTIK delivered at 5 min")
    print(f"  {fielded('outposts')} teams built forward depots, {sum(r['remote']+r['remote_energy']>0 for r in rows)} "
          f"used them for {remote} PLASTIK ({share} of PLASTIK income) and {remote_energy} energy, median first load {debut}")
    print(f"  {fielded('outpost_guards')} teams built forward towers, {fielded('forward_lines')} forward barracks, "
          f"{fielded('forward_training')} trained there and {fielded('forward_supply')} added ammo tents")
    print(f"  {fielded('strikers')} teams split off to attack an active enemy depot")
    working = sum(r["working_posts"] for r in rows)
    if working:
        def share_of_working(name):
            return sum(r[name+"_posts"] for r in rows) / working

        print(f"  {working} working depot samples  {share_of_working('armed'):.1%} ground gun  "
              f"{share_of_working('walled'):.1%} wall  {share_of_working('staffed'):.1%} sentry  "
              f"{share_of_working('combined'):.1%} gun and sentry")
    print(f"  {sum(r['resumed'] for r in rows)}/{sum(r['outages'] for r in rows)} supply losses recovered  "
          f"{sum(r['regroups'] for r in rows)} regroups  {sum(r['alerts'] for r in rows)} defensive holds  "
          f"{sum(r['flanking'] for r in rows)}/{sum(r['waves'] for r in rows)} waves flanked")
    print(f"  {sum(r['stranded'] for r in rows)} teams stranded for two minutes or longer  "
          f"{sum(r['rebuilt'] for r in rows)}/{sum(r['collapses'] for r in rows)} armies rebuilt to ten units")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", choices=("hill","hose","range"), default="hill")
    parser.add_argument("--levels", type=int, choices=range(5), nargs="+", default=range(5))
    parser.add_argument("--seeds", type=int, nargs="+", default=[123, 333, 731])
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--minutes", type=int, default=40, help="Simulation cutoff, from 1 to 240 minutes")
    parser.add_argument("--setbacks", action="store_true",
                        help="Check supply losses before each match")
    parser.add_argument("--out", type=Path, help="Save one CSV row per team per battle")
    args = parser.parse_args()
    if not 1 <= args.minutes <= 240:
        parser.error("--minutes must be in [1, 240]")
    if args.setbacks and args.map!="hill":
        parser.error("The scripted setbacks use fixed King of the Hill positions")
    game = link("sim")
    results = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for level in args.levels:
            matches = [pool.submit(play, game, level, seed, args.minutes, args.setbacks, args.map)
                       for seed in args.seeds]
            rows = [row for match in matches for row in match.result()]
            report(level, rows)
            results.extend(rows)
    if args.setbacks:
        print(f"Passed {len(setbacks)*len(args.seeds)*len(args.levels)} supply recovery cases")
    if args.out:
        with args.out.open("w", newline="") as output:
            writer = csv.DictWriter(output, fieldnames=results[0])
            writer.writeheader()
            writer.writerows(results)
