"""Link the mission exercise against a built Unix Makefiles game (GCC)."""
from pathlib import Path
import shlex
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
build = root / "build"
target = build / "CMakeFiles/plastik_army.dir"

def link(source):
    output = "mission_check" if source == "sim" else "lan_check"
    args = shlex.split((target / "link.txt").read_text())
    # Release link flags can redefine NDEBUG after -UNDEBUG and skip fixture setup.
    args = [arg for arg in args if arg != "-DNDEBUG" and not arg.startswith("-Wl,--dependency-file")]
    flags = (target / "flags.make").read_text().splitlines()
    includes = next(line.split("=", 1)[1] for line in flags if line.startswith("CXX_INCLUDES"))
    args[args.index("CMakeFiles/plastik_army.dir/src/main.cpp.o")] = str(root / f"tools/{source}.cpp")
    args[args.index("-o") + 1] = output
    subprocess.run([args[0], "-std=c++20", "-I../src", "-UNDEBUG", *shlex.split(includes), *args[1:]], cwd=build, check=True)
    return build / output


if __name__ == "__main__":
    subprocess.run([link("sim"), *sys.argv[1:]], cwd=build, check=True)
