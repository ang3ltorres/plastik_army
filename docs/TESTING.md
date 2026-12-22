# Linux validation

From the game checkout with the sibling simplegl tree and local assets present, run

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --parallel 8 --target plastik_army
./build/plastik_army --mute
```

Use --mute during all tests. This skips the audio engine entirely. Omit it for normal play. It also works with --skirmish and --lan.

## Silent simulation checks

The optional Python script links the existing GCC Unix Makefiles objects with a different entry point. Rebuild the game first. It uses the real renderer and game data, needs a display, and never opens an audio device.

```sh
export SDL_VIDEO_DRIVER=x11
xvfb-run -a python3 tools/check_mission.py
xvfb-run -a build/mission_check traffic
xvfb-run -a build/mission_check destruction
xvfb-run -a build/mission_check idle
xvfb-run -a build/mission_check attack
```

The short exercise checks projection, routes, possession, shots, continuing squad orders, tank boarding, death and recovery, casting, a generator, time expiry, result drawing and restart request. Full runs skip frame pacing. Idle should lose. Attack uses fixed random seed 100 and issues orders to all three groups every five seconds while investing in troops, generators and supply. Exact scores may vary with physics and compiler settings.

For manual checks, try drag and Shift selection, Ctrl+4 then 4, patrol, zoom and Home. Double click a soldier, fire, reload and return with Tab. Select 3 and press Tab to drive. Fire, dismount, reboard and press Tab again. Pause with Escape and restart with F5. Check the original map with --mute --skirmish, and host and join with --mute --lan and --mute --lan 127.0.0.1.

The destruction exercise kills a rifleman and destroys a tank in the same tick. It checks turret and cannon flight, ray clearance at the wreck site, landing, Jolt body release at tick 600, a fixed pose through tick 3600, half coverage at tick 3690 and deletion at tick 3780. It requires the sibling simplegl branch feat/physics-debris.
