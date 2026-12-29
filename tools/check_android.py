"""Exercise the installed Android game on a disposable, unlocked emulator.

By default, launch a muted solo match and check rendering after surface
replacement. Use --sample to measure a match already in progress.
"""

import argparse
from io import BytesIO
from math import ceil
from pathlib import Path
import re
import shlex
import subprocess
from time import monotonic, sleep

from PIL import Image

PACKAGE = "com.plastikarmy.game"
GOLD = (255, 202, 80)
TILE = (38, 55, 49)
PAPER = (248, 246, 228)
LIME = (165, 231, 127)


class Emulator:
    def __init__(self, serial, capture):
        if not re.fullmatch(r"emulator-\d+", serial):
            raise SystemExit("Specify the serial of a disposable Android emulator")
        self.adb = ["adb", "-s", serial]
        if self.shell("getprop", "ro.kernel.qemu") != "1":
            raise SystemExit("This check only runs on an Android emulator")
        self.capture = capture
        self.hz = int(self.shell("getconf", "CLK_TCK"))
        self.activity = ("am", "start", "-W", "-n", PACKAGE + "/com.plastikarmy.game.PlastikActivity",
                         "--ez", "mute", "true")

    def shell(self, *args):
        return subprocess.check_output([*self.adb, "shell", *args], text=True, timeout=30).strip()

    def launch(self):
        self.shell("am", "force-stop", PACKAGE)
        self.shell(*self.activity)
        self.pid = int(self.shell("pidof", PACKAGE))
        self.wait_for("menu", self.menu_ready)
        # A software GPU can recover from a rejected first buffer and still
        # show the menu. Check the surface history before testing Home.
        startup = self.shell("logcat", "-d", f"--pid={self.pid}", "-s", "SDL", "BLASTBufferQueue", "GED")
        sizes = set(re.findall(r"Window size: (\d+x\d+)", startup))
        if len(sizes) > 1 or "rejecting buffer:" in startup or "didn't signal in" in startup:
            raise SystemExit(f"Unstable Android startup surface {sorted(sizes)}. Check logcat for PID {self.pid}")
        print(f"Android {self.width}x{self.height}, game PID {self.pid}")

    def screenshot(self):
        png = subprocess.check_output([*self.adb, "exec-out", "screencap", "-p"], timeout=20)
        image = Image.open(BytesIO(png)).convert("RGB")
        self.width, self.height = image.size
        self.scale = min(self.width / 940, self.height / 640)
        return image

    # The surface is centered in tall windows and uses the full width on
    # wider phones. Touch coordinates within it use 640 units vertically.
    def point(self, x, y):
        return round(self.width / 2 + x * self.scale), round(self.height / 2 + (y - 320) * self.scale)

    def tap(self, x, y):
        self.shell("input", "tap", *map(str, self.point(x, y)))

    def hold(self, x, y):
        point = list(map(str, self.point(x, y)))
        self.shell("input", "swipe", *point, *point, "550")

    def double_tap(self, x, y):
        # Send both taps over a single adb connection.
        command = "input tap %d %d" % self.point(x, y)
        self.shell(command + " && " + command)

    def contains_text(self, image, x, y, w, h, ink):
        region = image.crop((*self.point(x, y), *self.point(x + w, y + h)))
        colors = region.getcolors(region.width * region.height)
        return any(n >= 5 and color == ink for n, color in colors)

    def menu_left(self):
        return -min(self.width / self.scale * .405, 575)

    def menu_ready(self, image):
        return self.color(image, self.menu_left() + 248, 280, GOLD)

    def color(self, image, x, y, expected):
        # Sample the solid part of a button, clear of localized text.
        pixel = image.getpixel(self.point(x, y))
        return all(abs(a - b) <= 5 for a, b in zip(pixel, expected))

    def wait_for(self, name, ready):
        deadline = monotonic() + 35
        while True:
            image = self.screenshot()
            if ready(image):
                break
            if monotonic() > deadline:
                self.save(image, "unexpected-" + name)
                raise SystemExit(f"Did not see {name}. Check the emulator display and logcat.")
            sleep(.18)
        self.save(image, name)

    def save(self, image, name):
        if self.capture:
            self.capture.mkdir(exist_ok=True, parents=True)
            image.save(self.capture / (name + ".png"))

    def thread_ticks(self):
        # stat fields 14 and 15 are user and kernel time. Sampling just
        # SDLThread excludes Java GC, binder callbacks and the compositor.
        rows = self.shell(f"cat /proc/{self.pid}/task/*/stat")
        for row in rows.splitlines():
            fields = row.split()
            if len(fields) >= 15 and fields[1] == "(SDLThread)":
                return int(fields[13]) + int(fields[14])
        raise SystemExit("Lost the original SDL game thread")

    def check_idle(self, label):
        sleep(.4)
        start = self.thread_ticks()
        sleep(2)
        elapsed = (self.thread_ticks() - start) / self.hz
        print(f"{label} used {elapsed * 1000:.0f} ms of game-thread CPU in 2 s")
        if elapsed > .06:
            raise SystemExit(f"{label} did not go idle")

    def presentations(self, surface):
        # The second timestamp is the actual presentation time. Skip empty
        # slots and the sentinel for buffers still waiting on a fence.
        rows = self.shell("dumpsys", "SurfaceFlinger", "--latency", shlex.quote(surface))
        stamps = set()
        for row in rows.splitlines()[1:]:
            fields = row.split()
            if len(fields) == 3 and fields[1].isdigit():
                stamp = int(fields[1])
                if 0 < stamp < 2**63 - 1:
                    stamps.add(stamp)
        if not stamps:
            raise SystemExit("No frame timestamps. Keep a running match in the foreground")
        return stamps

    def sample_match(self, seconds):
        # Attach without restarting the game so a LAN host can be measured.
        pid = self.shell("pidof", PACKAGE)
        if not pid.isdigit():
            raise SystemExit("Start a muted match before sampling")
        self.pid = int(pid)
        layers = self.shell("dumpsys", "SurfaceFlinger", "--list")
        surfaces = [row.split("{")[-1].split(" parentId=")[0] for row in layers.splitlines()
                    if f"SurfaceView[{PACKAGE}/" in row and "(BLAST)" in row]
        if len(surfaces) != 1:
            raise SystemExit("Expected one active game surface. Finish switching apps and retry")

        surface = surfaces[0]
        latest = max(self.presentations(surface))
        stamps = [latest]
        cpu_start = self.thread_ticks()
        start = monotonic()
        last_change = start
        stalled = False
        while monotonic() - start < seconds:
            # Sample faster than SurfaceFlinger's history wraps. Refuse
            # incomplete data instead of counting missing frames as stalls.
            sleep(.5)
            history = self.presentations(surface)
            if latest not in history:
                raise SystemExit("Lost part of the presentation history. Repeat the sample")
            if max(history) > latest:
                stamps.extend(sorted(t for t in history if t > latest))
                latest = stamps[-1]
                last_change = monotonic()
            elif monotonic() - last_change >= 1:
                stalled = True
        cpu = (self.thread_ticks() - cpu_start) / self.hz
        elapsed = monotonic() - start
        frames = len(stamps) - 1
        if not frames:
            raise SystemExit("No new frames. Resume the match and retry")
        if stalled:
            print("No frame for at least one second. Check for a pause or an end-of-match screen.")
        gaps = sorted((b - a) / 1e6 for a, b in zip(stamps, stamps[1:]))
        print(f"{frames} presentations in {elapsed:.2f} s, {frames / elapsed:.1f} FPS")
        print(f"SDLThread used {100 * cpu / elapsed:.1f}% of one CPU, {1000 * cpu / frames:.2f} ms/frame")
        print("Frame intervals in ms, " + ", ".join(
            f"p{p} {gaps[ceil(frames * p / 100) - 1]:.2f}" for p in (50, 95, 99, 100)))
        if self.capture:
            self.capture.mkdir(exist_ok=True, parents=True)
            (self.capture / "presentations.txt").write_text("".join(f"{t}\n" for t in stamps))

    def restore(self, name, ready):
        self.shell("input", "keyevent", "KEYCODE_HOME")
        sleep(.8)
        self.shell(*self.activity)
        self.wait_for(name, ready)
        if int(self.shell("pidof", PACKAGE)) != self.pid:
            raise SystemExit("The process restarted while returning from Home")

    def exercise(self):
        self.launch()
        self.restore("menu-restored", self.menu_ready)
        self.check_idle("Main menu")
        self.tap(self.menu_left() + 174, 285)
        self.wait_for("briefing", lambda image: self.color(image, 400, 592, GOLD))
        self.tap(280, 592)

        def paused(image):
            return self.color(image, -144, 202, GOLD) and self.color(image, 144, 202, GOLD)

        left = -self.width / self.scale / 2

        def playing(image):
            return not paused(image) and self.contains_text(image, left + 20, 75, 86, 32, PAPER)

        def selected(image):
            return self.contains_text(image, left + 16, 134, 100, 32, LIME)

        def hq_label(image):
            return self.contains_text(image, 35, 315, 46, 64, GOLD)

        def possessed(image):
            return not paused(image) and self.contains_text(image, -left - 103, 393, 56, 38, GOLD)

        self.wait_for("playing", playing)
        if self.color(self.screenshot(), 0, 582, TILE):
            raise SystemExit("The desktop command tray is covering the battlefield")
        start = self.thread_ticks()
        sleep(1)
        if self.thread_ticks() == start:
            raise SystemExit("No simulation or drawing activity in the match")
        self.shell("input", "keyevent", "KEYCODE_BACK")
        self.wait_for("paused", paused)
        self.restore("pause-restored", paused)
        self.check_idle("Pause screen")
        self.tap(0, 202)
        self.wait_for("resumed", playing)
        self.tap(left + 65, 151)
        self.wait_for("unselected", lambda image: playing(image) and not selected(image))
        # The starting camera faces down the home lane from every spawn.
        self.tap(58, 425)
        self.wait_for("hq", lambda image: selected(image) and hq_label(image))
        self.tap(left + 65, 151)
        self.wait_for("hq-cleared", lambda image: not selected(image) and not hq_label(image))
        self.tap(52, 293)
        self.wait_for("selected", selected)
        self.tap(left + 165, 151)
        self.wait_for("confirm-delete", lambda image: self.color(image, 25, 333, (144, 50, 35)))
        self.tap(-90, 346)
        self.wait_for("cancelled", lambda image: playing(image) and selected(image))
        self.hold(0, 400)
        self.wait_for("orders", lambda image: self.color(image, 0, 400, GOLD) and
                      all(self.color(image, x, 286, TILE) for x in (-160, -44, 72)))
        self.shell("input", "keyevent", "KEYCODE_BACK")
        self.wait_for("dismissed", lambda image: playing(image) and not self.color(image, 0, 400, GOLD))
        self.double_tap(52, 293)
        self.wait_for("possessed", possessed)
        self.restore("auto-paused", paused)
        self.tap(0, 202)
        self.wait_for("direct-restored", possessed)
        self.tap(left + 143, 38)
        self.wait_for("command", playing)
        # The old Possess card consumed this area. A tap must give a
        # movement order and leave the game in strategic view.
        self.tap(left + 158, 92)
        self.tap(96, 600)
        self.wait_for("move", lambda image: playing(image) and selected(image) and
                      self.contains_text(image, -87, 62, 174, 28, GOLD))
        self.shell("input", "keyevent", "KEYCODE_BACK")
        self.wait_for("paused-again", paused)
        self.tap(0, 376)
        self.wait_for("disconnected", lambda image: self.color(image, 400, 592, GOLD))
        self.tap(-360, 592)
        self.wait_for("back", self.menu_ready)
        print("Menu, deployment, touch orders, deletion guard, possession, Home, resume and disconnect passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("serial", help="emulator serial, for example emulator-5554")
    parser.add_argument("--release", action="store_true", help="exercise the com.plastikarmy.release APK")
    parser.add_argument("--capture", type=Path, help="optional folder for screenshots or frame timestamps")
    parser.add_argument("--sample", type=int, metavar="SECONDS",
                        help="measure a running match without restarting or sending input")
    options = parser.parse_args()
    if options.release:
        PACKAGE = "com.plastikarmy.release"
    if options.sample is not None and options.sample <= 0:
        parser.error("--sample must be positive")
    try:
        emulator = Emulator(options.serial, options.capture)
        if options.sample:
            emulator.sample_match(options.sample)
        else:
            emulator.exercise()
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
        raise SystemExit(f"ADB command failed on {options.serial}. Check the emulator and retry") from error
