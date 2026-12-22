"""Link the mission exercise against a built Unix Makefiles game (GCC)."""
from pathlib import Path
import shlex
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
build = root / "build"
target = build / "CMakeFiles/plastik_army.dir"
args = shlex.split((target / "link.txt").read_text())
args = [arg for arg in args if not arg.startswith("-Wl,--dependency-file")]
flags = (target / "flags.make").read_text().splitlines()
includes = next(line.split("=", 1)[1] for line in flags if line.startswith("CXX_INCLUDES"))
args[args.index("CMakeFiles/plastik_army.dir/src/main.cpp.o")] = str(root / "tools/sim.cpp")
args[args.index("-o") + 1] = "mission_check"
subprocess.run([args[0], "-std=c++20", "-I../src", "-UNDEBUG", *shlex.split(includes), *args[1:]], cwd=build, check=True)
subprocess.run([build / "mission_check", *sys.argv[1:]], cwd=build, check=True)
