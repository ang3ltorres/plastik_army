"""Link the mission exercise against a built Unix Makefiles game (GCC)."""
from pathlib import Path
import os
import shlex
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
build = Path(os.environ.get("PLASTIK_BUILD_DIR", root / "build")).resolve()
target = build / "CMakeFiles/plastik_army.dir"

def link(source):
    output = {"sim": "mission_check", "lan": "lan_check", "resume": "resume_check", "benchmark": "benchmark", "price_list": "price_list"}[source]
    args = shlex.split((target / "link.txt").read_text())
    # Release link flags can redefine NDEBUG after -UNDEBUG and skip fixture setup.
    args = [arg for arg in args if arg != "-DNDEBUG" and not arg.startswith("-Wl,--dependency-file")]
    flags = (target / "flags.make").read_text().splitlines()
    includes = next(line.split("=", 1)[1] for line in flags if line.startswith("CXX_INCLUDES"))
    args[args.index("CMakeFiles/plastik_army.dir/src/main.cpp.o")] = str(root / f"tools/{source}.cpp")
    if source == "sim":
        args[1:1] = [str(root / "tools" / name) for name in ("map_checks.cpp", "yard_checks.cpp", "commander_checks.cpp", "vision_checks.cpp", "melee_checks.cpp", "field_checks.cpp", "input_checks.cpp", "snapshot_checks.cpp")]
    elif source == "benchmark":
        args.append("-Wl,--wrap=SDL_CreateWindow,--wrap=SDL_GL_SwapWindow")
    args[args.index("-o") + 1] = output
    subprocess.run([args[0], "-std=c++20", "-O2", "-I"+str(root / "src"), "-UNDEBUG", *shlex.split(includes), *args[1:]], cwd=build, check=True)
    return build / output


if __name__ == "__main__":
    binary = link("sim")
    if sys.argv[1:] == ["all"]:
        modes = ("catalog fog sight intel blindraid fogcombat fogdraw labels core starts camera controls touch debug teams boarding clinic speed lanmotion roles debugbuild colors crew shop manual sights missiles crossfire defenses tower siege arsenal "
                 "formation traffic workertraffic pedestrians worksites squads drops kits kitsignals kitconvoy runners advance firelane waypoints flightplan fighter sortie airstrike ranks armoredcolumn muster producers squadbuttons reinforce alerts signals marker closein bootcamp debrief savegame colorsave sandboxsave savequeue snapshot savebrowser limits destruction blast demolition full conquest draw hose gnomes pursuit routes workerlanes workergap unitgaps truckqueue wallslots hairpin junction passing narrowcolumn minimap walls wires melee closecontrols meleesfx meleerigs knifeedge stepin layers pockets cutwire bashgate disengage brawl joins doors grid builders pour repair autobuild radar tents retreat ammo clearance factories groups exits foundations conservation clumps bounds salvage lines hauling extraction priority topup progression energy melt radio radioai radiobudget machinery passages lane ramps driving nitro cliffs jumpsave contacts depots spill "
                 "salvageai outpost salvagepost sealedstock twocrews recovery rescue blackout selloff damageddepot reserve dualloss lostroute lostconvoy lostcolumn lasttruck convoy breach rearm soldiers specialists scorch workshop dumdum mines traps medic care expansion perimeter flanks towercover wallpatterns encircled diamond blockade breakout shortcut raid repulse breakthrough siegeresponse bombard west east "
                 "ambush relocate ridgeline hulldown convoystray sandbags shelter recall reports overwatch fieldworks garrison interdict march breachhead siegecrew forwardbase scrapbase energybase guncover motors recoil arcs effects industry audio")
        for mode in modes.split():
            subprocess.run([binary,mode],cwd=build,check=True)
    else:
        subprocess.run([binary, *sys.argv[1:]], cwd=build, check=True)
