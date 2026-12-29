"""Exercise the installed Android game on a disposable, unlocked emulator.

Launch a muted solo match, check rendering after surface replacement and
measure the SDL game thread directly. No benchmark instrumentation, root,
device setting changes or access to app storage are needed.
"""

import argparse
from io import BytesIO
from pathlib import Path
import re
import subprocess
from time import monotonic, sleep

from PIL import Image

PACKAGE = "com.plastikarmy.game"
GOLD = (255, 202, 80)
TILE = (38, 55, 49)


class Emulator:
    def __init__(self, serial, capture):
        if not re.fullmatch(r"emulator-\d+", serial):
            raise SystemExit("Specify the serial of a disposable Android emulator")
        self.adb = ["adb", "-s", serial]
        if self.shell("getprop", "ro.kernel.qemu") != "1":
            raise SystemExit("This check only runs on an Android emulator")
        self.capture = capture
        self.hz = int(self.shell("getconf", "CLK_TCK"))
        self.activity = ("am", "start", "-W", "-n", PACKAGE + "/.PlastikActivity", "--ez", "mute", "true")

    def shell(self, *args):
        return subprocess.check_output([*self.adb, "shell", *args], text=True, timeout=30).strip()

    def launch(self):
        self.shell("am", "force-stop", PACKAGE)
        self.shell(*self.activity)
        self.pid = int(self.shell("pidof", PACKAGE))
        self.wait_for("menu", self.menu_ready)
        print(f"Android {self.width}x{self.height}, game PID {self.pid}")

    def screenshot(self):
        png = subprocess.check_output([*self.adb, "exec-out", "screencap", "-p"], timeout=20)
        image = Image.open(BytesIO(png)).convert("RGB")
        self.width, self.height = image.size
        self.scale = min(self.width / 940, self.height / 640)
        return image

    # The menu uses a centered canvas, with the left column moving outward
    # on wider phones. In-game touch coordinates use 640 units vertically.
    def point(self, x, y):
        return round(self.width / 2 + x * self.scale), round(self.height / 2 + (y - 320) * self.scale)

    def tap(self, x, y):
        self.shell("input", "tap", *map(str, self.point(x, y)))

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
            if self.width >= self.height * 1.47 and ready(image):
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

        def playing(image):
            return self.color(image, 0, 582, TILE) and not paused(image)

        def possessed(image):
            # The gold Fire label only appears after the camera reaches the unit.
            x = self.width / self.scale / 2 - 75
            region = image.crop((*self.point(x - 28, 393), *self.point(x + 28, 431)))
            colors = region.getcolors(region.width * region.height)
            return not paused(image) and any(n >= 5 and color == GOLD for n, color in colors)

        self.wait_for("playing", playing)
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
        # The fourth of the five starting cards is Possess. On a wide
        # phone its footprint can overlap the briefing's Start button.
        width = self.width / self.scale
        self.tap(6 + .7 * (width - 188) - width / 2, 600)
        self.wait_for("possessed", possessed)
        self.restore("auto-paused", paused)
        self.tap(0, 202)
        self.wait_for("direct-restored", possessed)
        self.tap(143 - width / 2, 38)
        self.wait_for("command", playing)
        self.shell("input", "keyevent", "KEYCODE_BACK")
        self.wait_for("paused-again", paused)
        self.tap(0, 376)
        self.wait_for("disconnected", lambda image: self.color(image, 400, 592, GOLD))
        self.tap(-360, 592)
        self.wait_for("back", self.menu_ready)
        print("Menu, deployment, pause, Home, possession, resume and disconnect passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("serial", help="emulator serial, for example emulator-5554")
    parser.add_argument("--capture", type=Path, help="optional folder for PNGs of the tested screens")
    options = parser.parse_args()
    Emulator(options.serial, options.capture).exercise()
