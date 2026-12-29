"""Run a muted workload against the existing Unix Makefiles game objects."""
import argparse
from pathlib import Path
import subprocess
from battlefields import by_key
from check_mission import build, link

scenes = ("base", "close", "fp", "truck", "factory", "production", "tools", "squads", "debug", "pause",
          "full", "zoom", "orders", "redirect", "combat", "melee", "loss", "fleet",
          "workers", "walls", "fort", "blueprint", "bursts", "battle")


def positive(value):
    number = int(value)
    if not 1 <= number <= 1_000_000:
        raise argparse.ArgumentTypeError("expected a positive number up to one million")
    return number


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("sim", "draw", "play", "startup", "textures"),
                        help="fixed ticks, frozen simulation, one tick per frame, first-use timings, or map texture sharing")
    parser.add_argument("scenes", nargs="+", choices=(*scenes, "all"))
    parser.add_argument("-n", "--count", type=positive, help="ticks or frames per scene")
    parser.add_argument("--width", type=positive, default=1920)
    parser.add_argument("--height", type=positive, default=1080)
    parser.add_argument("--map", choices=by_key, default="hill")
    parser.add_argument("--seed", type=positive, default=123)
    parser.add_argument("--orbit", action="store_true", help="one full strategic camera turn")
    parser.add_argument("--capture", type=Path, metavar="DIR", help="save each final draw or play frame as a BMP")
    parser.add_argument("--android", metavar="SERIAL", help="run in a separate app on the specified Android device")
    parser.add_argument("--abi", choices=("x86_64", "arm64-v8a"), help="Android ABI to install")
    parser.add_argument("--installed", action="store_true", help="reuse the Android benchmark already installed")
    args = parser.parse_args()
    if args.capture:
        if args.mode not in ("draw", "play"):
            parser.error("--capture requires draw or play")
        args.capture = args.capture.resolve()
        args.capture.mkdir(parents=True, exist_ok=True)
    if args.android:
        if bool(args.abi) == args.installed:
            parser.error("choose the Android --abi to install or pass --installed")
    elif args.abi or args.installed:
        parser.error("--abi and --installed require --android")
    if args.mode in ("startup", "textures") and (args.count or args.orbit):
        parser.error(f"{args.mode} uses a fixed sequence without --count or --orbit")
    if args.mode == "textures" and args.scenes != ["base"]:
        parser.error("textures measures the selected map at load time, use textures base --map NAME")
    if max(args.width, args.height) > 16384:
        parser.error("resolution exceeds 16384 pixels")
    if args.mode != "sim" and (args.count or 0) > 10000:
        parser.error("use at most 10000 frames per draw run")
    if args.android:
        from benchmark_android import Android
        device = Android(build, args.android)
        if not args.installed:
            device.install(args.abi)
    else:
        binary = link("benchmark")
    for scene in scenes if "all" in args.scenes else args.scenes:
        default_ticks = {"battle": 22000, "loss": 295, "combat": 250}
        default = default_ticks.get(scene, 1200) if args.mode == "sim" else 300
        arguments = [args.mode, scene, str(args.count or default), str(args.width),
                     str(args.height), str(args.seed), str(int(args.orbit)), args.map]
        if args.capture:
            image = args.capture / f"{args.mode}-{args.map}-{scene}.bmp"
            arguments.append("capture" if args.android else str(image))
        if args.android:
            device.run(arguments)
            if args.capture:
                device.capture(image)
        else:
            subprocess.run([binary, *arguments], cwd=build, check=True)


if __name__ == "__main__":
    main()
