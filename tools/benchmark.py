"""Run a muted workload against the existing Unix Makefiles game objects."""
import argparse
import subprocess
from check_mission import build, link

scenes = ("base", "close", "fp", "full", "zoom", "orders", "redirect", "combat", "melee", "loss", "fleet",
          "workers", "walls", "fort", "blueprint", "bursts", "battle")


def positive(value):
    number = int(value)
    if not 1 <= number <= 1_000_000:
        raise argparse.ArgumentTypeError("expected a positive number up to one million")
    return number


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("sim", "draw", "play", "startup"),
                        help="fixed ticks, frozen simulation, one tick per frame, or first-use timings")
    parser.add_argument("scenes", nargs="+", choices=(*scenes, "all"))
    parser.add_argument("-n", "--count", type=positive, help="ticks or frames per scene")
    parser.add_argument("--width", type=positive, default=1920)
    parser.add_argument("--height", type=positive, default=1080)
    parser.add_argument("--map", choices=("hill","hose","range"), default="hill")
    parser.add_argument("--seed", type=positive, default=123)
    parser.add_argument("--orbit", action="store_true", help="one full strategic camera turn")
    args = parser.parse_args()
    if args.mode == "startup" and (args.count or args.orbit):
        parser.error("startup uses a fixed sequence without --count or --orbit")
    if max(args.width, args.height) > 16384:
        parser.error("resolution exceeds 16384 pixels")
    if args.mode != "sim" and (args.count or 0) > 10000:
        parser.error("use at most 10000 frames per draw run")
    binary = link("benchmark")
    for scene in scenes if "all" in args.scenes else args.scenes:
        default_ticks = {"battle": 22000, "loss": 295, "combat": 250}
        default = default_ticks.get(scene, 1200) if args.mode == "sim" else 300
        subprocess.run([binary, args.mode, scene, str(args.count or default),
                        str(args.width), str(args.height), str(args.seed), str(int(args.orbit)), args.map],
                       cwd=build, check=True)


if __name__ == "__main__":
    main()
