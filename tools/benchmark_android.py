"""Run the same muted benchmarks on Android, outside the installed game.

Use the NDK command line recorded by CMake so the benchmark links against
the actual app objects. Only the entry point and swap wrapper differ.
"""

from pathlib import Path
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic, sleep
from types import SimpleNamespace

import package_android

package = "com.plastikarmy.benchmark"
tools = Path(__file__).resolve().parent


def link(tree, output):
    target = tree / "CMakeFiles/plastik_army.dir"
    flags = (target / "flags.make").read_text().splitlines()
    includes = next(line.split("=", 1)[1] for line in flags if line.startswith("CXX_INCLUDES"))
    args = shlex.split((target / "link.txt").read_text())
    # The diagnostic link must not update CMake's normal dependency file.
    args = [arg for arg in args if not arg.startswith("-Wl,--dependency-file")]
    if any(arg.startswith("--dependency-file=") for arg in args):
        index = next(i for i, arg in enumerate(args) if arg.startswith("--dependency-file="))
        if index and args[index - 1] == "-Xlinker":
            del args[index - 1:index + 1]
        else:
            del args[index]
    args[args.index("CMakeFiles/plastik_army.dir/src/main.cpp.o")] = str(tools / "benchmark.cpp")
    args[args.index("-o") + 1] = str(output)
    args.extend(["-std=c++20", "-ffp-contract=off", "-I" + str(tools.parent / "src"),
                 *shlex.split(includes), "-Wl,--wrap=SDL_CreateWindow,--wrap=SDL_GL_SwapWindow"])
    subprocess.run(args, cwd=tree, check=True)


class Android:
    def __init__(self, build, device):
        cache = (build / "CMakeCache.txt").read_text().splitlines()
        paths = {line.split(":")[0]: Path(line.split("=", 1)[1])
                 for line in cache if line.startswith("SIMPLEGL_ANDROID_")}
        self.build = build
        self.sdk = paths["SIMPLEGL_ANDROID_SDK"]
        self.ndk = paths["SIMPLEGL_ANDROID_NDK"]
        self.command = [self.sdk / "platform-tools/adb", "-s", device]

    def adb(self, *args):
        return subprocess.check_output([*self.command, *args], text=True, timeout=90).strip()

    def install(self, abi):
        native = self.build / "android"
        tree = native / abi
        if not (tree / "lib/libmain.so").is_file():
            raise SystemExit(f"Build the android target with {abi} first")
        supported = self.adb("shell", "getprop", "ro.product.cpu.abilist").split(",")
        if abi not in supported:
            raise SystemExit(f"Device supports {supported}, requested {abi}")
        with TemporaryDirectory(dir=native) as tmp:
            dest = Path(tmp)
            library = dest / abi / "lib"
            library.mkdir(parents=True)
            # Preserve the matching symbols outside the stripped diagnostic APK.
            symbols = tree / "benchmark"
            symbols.mkdir(exist_ok=True)
            link(tree, symbols / "libmain.so")
            (library / "libmain.so").symlink_to(symbols / "libmain.so")
            (library / "libSDL3.so").symlink_to(tree / "lib/libSDL3.so")
            shutil.copy(tree / "sdl-java.txt", dest / abi)
            shutil.copy(native / "assets.txt", dest)
            work = dest / "work"
            work.mkdir()
            config = SimpleNamespace(build=dest, sdk=self.sdk, ndk=self.ndk, abis=[abi],
                                     assets=self.build / "assets")
            package_android.build(config, work, launcher=tools / "android/BenchmarkActivity.java")
            print(self.adb("install", "-r", "--abi", abi, dest / "plastik_army.apk"), flush=True)

    def capture(self, image):
        data = subprocess.check_output(
            [*self.command, "exec-out", "run-as", package, "cat", "files/frame.bmp"], timeout=30)
        if not data.startswith(b"BM"):
            raise SystemExit("Unable to retrieve the benchmark frame")
        image.write_bytes(data)

    def run(self, arguments):
        # Mark this run without clearing other applications' device logs.
        marker = f"benchmark-{monotonic()}"
        self.adb("shell", "log", "-t", "PlastikBench", marker)
        self.adb("shell", "am", "start", "-S", "-n", f"{package}/.BenchmarkActivity",
                 "--es", "scenario", ":".join(arguments))
        deadline = monotonic() + 300
        stopped = False
        while monotonic() < deadline:
            sleep(.35)
            log = self.adb("logcat", "-d", "-v", "raw", "-s", "PlastikBench", "SDL/APP")
            report = log.partition(marker)[2].strip()
            if "BENCH DONE" in report:
                print(report.partition("BENCH DONE")[0].strip(), flush=True)
                return
            if "BENCH ERROR" in report or stopped:
                raise SystemExit(f"Benchmark stopped. Check logcat.\n{report}")
            # Drain any lines written between the log read and process exit.
            stopped = not self.adb("shell", f"pidof {package} || true")
        self.adb("shell", "am", "force-stop", package)
        raise SystemExit(f"Benchmark timed out.\n{report}")
