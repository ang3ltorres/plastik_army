# Development and validation

## Linux

Use GCC, CMake 3.24 or newer and Unix Makefiles. Put simplegl `4613978` or newer next to the game or set `-DSIMPLEGL_SOURCE_DIR=/path/to/simplegl`. The game asks simplegl for rendering, physics, networking, audio, LZ4 block compression and text. That project handles its dependencies through CMake. Install [Git LFS](https://git-lfs.com/) and run `git lfs install` before cloning. If LFS downloads were skipped, run `git lfs pull` in the game checkout before configuring. Use `git lfs fsck` to verify the local media. To use a different asset pack, configure with `-DPLASTIK_ASSET_DIR=/absolute/path/to/assets`.

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --parallel 8 --target plastik_army
./build/plastik_army --mute
```

Run muted while developing. Debug retains symbols and checks, with GCC `-Og` on frequently executed game and simplegl code and `-O2` for Jolt. Some local variables may be optimized out. The build stages changed inputs beside the executable. Rebuild after every source or asset change.

## Android

Use the Linux configure above with a JDK providing `javac` and `keytool`
(tested with JDK 25, Java 17 source level). Install Android SDK platform
37, Build Tools 37.0.0, platform-tools and a side-by-side NDK. The verified
NDK is 30.0.16248370. Use the [official Android SDK tools](https://developer.android.com/tools)
and review the license when installing. The default SDK path is `~/Android/Sdk`.
Override it with `-DSIMPLEGL_ANDROID_SDK=/path/to/sdk` or set `ANDROID_HOME`
before configuring. Optional overrides include `-DSIMPLEGL_ANDROID_NDK=...`,
`-DANDROID_ABIS=arm64-v8a` and `-DANDROID_BUILD_JOBS=4`.

```sh
export ANDROID_HOME="${ANDROID_HOME:-$HOME/Android/Sdk}"
export PATH="$ANDROID_HOME/platform-tools:$ANDROID_HOME/build-tools/37.0.0:$PATH"
cmake --build build --target android
apk=build/android/plastik_army.apk
apksigner verify --verbose --print-certs "$apk"
zipalign -c -P 16 4 "$apk"
adb install -r "$apk"
adb shell am start -W -n com.plastikarmy.game/.PlastikActivity --ez mute true
```

Set `ANDROID_SERIAL` when multiple devices are connected. Prefer a phone
and an x86-64 emulator. Check menu text, landscape rotation, pause, drag,
pinch, direct control, placement, exit and a second map in one session.
Try both host directions on the same LAN. Test local network permission
denial and retry on Android 17+. A stock Android emulator uses `10.0.2.2`
for a host on its development machine. Hosting inside that emulator may
also require UDP source port translation. This is specific to its virtual
network. Peers on Wi-Fi use ENet directly.

Check the Android lifecycle on both the title screen and a solo match.
Press Home and bring the app back without touching the game. In a match,
repeat from command mode and while possessing a unit. Check for a visible
pause panel, unchanged mission time and a responsive Resume button.
Repeat with an already paused game. During a stationary screen the SDL
thread should sleep. Also change the display size on an emulator and
verify the same process stays alive. Test Squads by saving a selection
with a hold, recalling it, then holding with no selection to reset it.
Verify save and load from pause, then disconnect and return to the lobby.

The build uses [zipalign](https://developer.android.com/tools/zipalign)
before [apksigner](https://developer.android.com/tools/apksigner). It
publishes only the verified APK. `~/.android/plastik-army-debug.keystore`
is a local test identity with a public debug password. Keep it off Git.
See [Android signing](https://developer.android.com/studio/publish/app-signing)
for production distribution.

### Emulator controls and idle CPU

Use an unlocked, disposable Android emulator with the signed game already
installed and Python with Pillow.
The check stops any existing game on that emulator and starts a muted solo
match. It refuses physical devices. It leaves the game on the main menu.

```sh
python3 tools/check_android.py emulator-5554 --capture build/check-android
```

Use `--release` for the separately signed `com.plastikarmy.release` package.
On a new emulator dismiss Android's first fullscreen tutorial and rerun.
Include Android 13 with system bars and a display cutout. The check reads
the game's startup log before going Home. A size change, rejected buffer
or GPU fence timeout can indicate a problem even if the menu appears.

Run it at 16:9, a wide phone resolution such as 2400 × 1080 and a tall
tablet size. In a window narrower than the 940 × 640 layout the surface is
centered with space above and below. Check that a game starts in command
view and Back opens pause. The exercise selects HQ, checks its name,
clears selection and verifies that the name disappears. It also cancels
Delete, opens the order cards with a stationary hold, closes them with
Back and double-taps a soldier to possess. After returning to command, it
sends troops to the space formerly occupied by the desktop command bar.
It tests Home from three screens, the same process surviving, and
disconnecting. Each idle check reads
the SDL thread's user and kernel ticks over two seconds, allowing 60 ms for
scheduling noise. This measures game-thread activity only. The optional
capture directory includes the unexpected frame if screen detection times out.

On Linux, use the muted `touch`, `roles` and `labels` cases below to test
the commands and rendered selections without an Android emulator.

### Live Android frame timing

Start a muted match on an emulator. Wait for deployment to finish and keep
the game in the foreground. This command attaches without sending input or
restarting the app. It works on a guest or host in a LAN match.

```sh
python3 tools/check_android.py emulator-5554 --sample 90 --capture build/android-frames
```

The tool reads presentation timestamps from SurfaceFlinger and CPU ticks
from `SDLThread`. It samples overlapping histories twice a second and
rejects gaps in the history. A pause or the results screen stops
presenting. The tool flags a second of inactivity and includes the idle
time in the average. Use a continuous gameplay segment for comparisons.
`--capture` saves the ordered timestamps in
nanoseconds in `presentations.txt`, including the frame just before sampling.
A long interval can include work outside the game. Use the [benchmark](#android-benchmarks)
to isolate simulation or draw submission. The live check requires an
emulator that exposes the game's BLAST surface and timing history. It ran
on Android 16 and 17 with the signed APK.

## WebAssembly

The native build exposes `wasm` as an optional target. It keeps the GCC cache and native objects intact. Install and activate the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) once. On this machine `emcmake` is on the user PATH and the SDK is in `~/.local/opt/emsdk`. To select another installation, pass `-DEMCMAKE=/path/to/emcmake` when configuring the native build.

```sh
cmake -S . -B build -G "Unix Makefiles"
cmake --build build --target wasm
python3 ../simplegl/tools/serve_web.py build/wasm/web --bind 127.0.0.1 --port 8000
```

Use a recent desktop browser with WebGL 2, WebAssembly SIMD and exception handling, and IndexedDB. Open [the muted game](http://127.0.0.1:8000/?mute) over HTTP. The server uses Python 3.10+ and `websockets` 15. For solo play without the relay use `python3 -m http.server 8000 --bind 127.0.0.1 --directory build/wasm/web`. Serve only the contents of `build/wasm/web`. The WebAssembly MIME type is `application/wasm`. A file URL cannot load the runtime files.

- The outer target builds Release with six jobs by default. Use `-DWASM_BUILD_JOBS=4` or `-DWASM_BUILD_TYPE=Debug` in the outer configure to change it. For a direct web-only configure use `emcmake cmake -S . -B build-web -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release` and `cmake --build build-web --parallel 6`. The web folder then lives under `build-web`.
- Throttle a map download and check that the original deployment screen stays visible, with no HTML title, loading message or progress bar. On a cold start the background stays plain until the first menu frame. Repeat with a saved game and check the in-game restore screen.
- Check that the initial requests include menu art, fonts and previews. Click Start and confirm only the chosen terrain GLB and resource layout arrive with shared models. `?mute` skips the audio files. If a map request fails, restore the file and retry Start.
- Press C to possess Sarge, click the canvas if necessary for pointer lock, walk and fire, then Tab to return. Resize the window and inspect the minimap and HUD. Use F9, reload the page, then F10. A restored solo game starts paused. Browser storage is local to the site and profile. Clearing site data also clears saves.
- Open two windows from the same server. On Multiplayer, use the arrows to choose the same room. Create the game on one, join from the other, then start. Room numbers are distinct from the HTTP port. On a trusted LAN, change `--bind` to the machine's LAN address. The relay has no authentication. A browser cannot join a native UDP lobby. Keep host tabs visible, because background browsers can throttle simulation callbacks.

For an automated muted run, leave the relay running and use the following commands in a second shell. The optional test driver is isolated under `build`. Set `CHROME` to another Chromium executable if necessary.

```sh
npm install --no-save --prefix build/web-check playwright-core@1.66.1
NODE_PATH="$PWD/build/web-check/node_modules" node tools/check_web.cjs http://127.0.0.1:8000/
```

The driver starts fresh profiles, counts real WebGL mesh draws, checks every map, exercises pointer lock, resize and persistent saves, and plays a two-seat room. It uses software rendering. The full native LAN and simulation checks below still apply.

## Android benchmarks

Build `android` first. The benchmark driver links the same objects into a **separate** debuggable app, `com.plastikarmy.benchmark`. Its process, saves and asset cache are independent of the game. Always specify the test device. For an x86_64 emulator on port 5554, run

```sh
python3 tools/benchmark.py --android emulator-5554 --abi x86_64 startup base
python3 tools/benchmark.py --android emulator-5554 --installed draw base fp blueprint bursts --capture build/frames
python3 tools/benchmark.py --android emulator-5554 --installed play fleet combat --orbit -n 240
python3 tools/benchmark.py --android emulator-5554 --installed sim full redirect battle
```

Use `--map` with any key from `tools/battlefields.py`, for example `startup base --map hose`. The three RSS values are process high-water marks in KiB taken after the menu, after preparing assets and after the first mission tick. The values overlap and must not be added. To measure extraction on a disposable emulator, clear only the separate test package with `adb -s emulator-5554 shell pm clear com.plastikarmy.benchmark` and launch the installed benchmark again. Repeat without clearing it to measure a warm start.

Use `--abi arm64-v8a` on an ARM emulator. Use `--abi` again after rebuilding or changing the harness. `--installed` reuses the last benchmark APK. The unstripped symbols for simpleperf stay in `build/android/<abi>/benchmark/libmain.so`. To remove the test app, run `adb -s emulator-5554 uninstall com.plastikarmy.benchmark`.

Android uses its actual surface size. Both drivers skip presentation and mute the mixer. Optional BMP captures of the last draw or play frame happen **after** timing. Inspect them to check the working set. Zoom and fort now follow the starting pad, observers reveal the explosions and wall preview, and the AI battle uses the spectator view. Compare like fixtures and seeds. Emulator CPU and graphics translation times depend on the host. A missing or disjoint GPU timer is reported explicitly.

## CPU and GPU stress tests

Use a real display with hardware acceleration for GPU measurements. The driver below creates a hidden, muted game, skips presentation and links the game objects directly. It requires Unix Makefiles and GCC. No extra game target is needed.

```sh
cmake -S . -B build/release -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build/release --parallel 6 --target plastik_army
export PLASTIK_BUILD_DIR="$PWD/build/release"
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py sim orders redirect full combat loss battle
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py sim workers --map range -n 1800
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py draw fleet walls fort blueprint bursts fp
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py play fleet combat --orbit -n 240
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py play melee --map range -n 240
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py draw bursts --width 3840 --height 2160
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py startup base fp bursts
SDL_VIDEO_DRIVER=x11 python3 tools/benchmark.py startup base fp --map hose
unset PLASTIK_BUILD_DIR
```

The default directory is `build`. Check that the reported GPU name matches your hardware. Xvfb usually uses software rendering. Use the same build type, seed, resolution, sample count and camera for comparisons. Avoid concurrent builds and other heavy workloads. See [the performance report](PERFORMANCE.md) for the workload definitions, measurement limits and a reference run.

`sim` and `play` print the slowest one-based tick and count ticks above the 60 Hz budget. Compare recurring spikes across seeds and repeat a run before attributing an isolated maximum to the game. `startup` launches a fresh process per scene. The load time covers the 2D window and session. The home screen includes font setup. The first briefing loads the terrain cards. Mission setup includes the selected GLB, gameplay assets, 3D renderer and physics. The first scene timings follow that work. It synchronizes the GPU after each stage and excludes the cost of arranging extra test units. Omit `--orbit` and `-n` for this mode. On Mesa, prefix the startup command with `MESA_SHADER_CACHE_DISABLE=true` to test a cold shader cache without deleting files.

## Check deferred loading

Check the command HUD at 800 × 600, 960 × 640 and 1920 × 1080. Select a bulldozer. Hover the two columns on the left, check prices and prerequisites and start a barracks. Check that the ghost vanishes over the palette. Use the lower right map to move the camera and the squad buttons above it to recall units. Select multiple factories, queue and cancel a unit, then check the active progress line and count. Run `controls`, `squadbuttons`, `bootcamp`, `minimap` and `groups` for the corresponding click paths.

Run `strace -f -e trace=openat -o build/menu-files.log ./build/plastik_army --mute`. Select Singleplayer. Choose a different map, change difficulty, resize the window and leave the menu open. In a second terminal, `grep /assets/ build/menu-files.log` should show only fonts and menu textures until the briefing opens. The briefing adds three 200 × 200 PNGs, about 35 KB together. Choosing a different card reuses them. Start A Hose Too Far. The first map open should be `hose.glb`, exactly once. Pause and select Disconnect. Returning to the briefing reloads the menu art and previews. Select King of the Hill and start to see one `hill.glb` open. Repeat with Test Range and verify one `range.glb` open. For LAN, trace the host and client separately. Both should wait for the host to confirm.

## Multiplayer map catalog

See [Maps](MAPS.md) for the local PC source, scope, adaptations and expected resource totals. Run the muted catalog check in a normal display session or under Xvfb.

    xvfb-run -a python3 tools/check_mission.py catalog

The exercise chooses every field through the picker, edits the last army, takes its captain, checks roads and loading bays for all sides, runs ten seconds of gameplay, recounts both resources and draws a frame. Use tools/check_economy.py with the locally extracted pack for the source comparison. The price audit supplies an airfield for helicopters while checking their Super garage requirement.

## Test Range and randomized starts

CMake generates `build/assets/maps/range.glb` from `tools/range.py` using Python 3 with no extra packages. To export an editable copy, run `python3 tools/range.py assets/maps/range.glb`. The build uses the generator as its source. Start from Singleplayer or Create LAN game, select Test Range and press Enter. No debug option is required.

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_mission.py range
SDL_VIDEO_DRIVER=x11 xvfb-run -a build/mission_check starts 2 123 --map range
SDL_VIDEO_DRIVER=x11 xvfb-run -a build/mission_check battle 2 123 --csv 90 --map range
```

The map keys are `hill`, `hose` and `range`. The starts check prints the physical start indices in Green, Tan, Blue, Gray order. Compare seeds for variety and repeat a seed for reproducibility. The starts, range and battle checks shuffle with the supplied seed. Coordinate-specific fixtures use the original arrangement via GCC shuffle seed 6.

### Change resource placements

Edit `maps/hill.txt`, `maps/hose.txt` or `maps/range.txt` under the runtime asset directory. If `maps/range.txt` is absent at configuration time, CMake uses the tracked `data/range.txt` default. Reconfigure when adding a local override. Run the ordinary build to stage the file. Each non-comment row has six fields. In `robot -358 300 0.0 energy 4000`, the robot is at X −358 and Z 300 with zero yaw and 4,000 energy. The final number is the actual amount. Use radians and a positive quantity with `plastik` or `energy`. Use `prop 0` for permanent scenery. Use a lowercase model stem containing only letters, digits or underscores. Blank lines and lines starting with `#` are ignored. Keep all peers on matching files. Restart the match to load changes.

CMake generates six reusable toy GLBs with `tools/toys.py`. To export local copies run `python3 tools/toys.py assets/models`. Each map GLB should have only two meshes, Terrain and Scenery. Trace a Test Range launch to check that only the six referenced resource files load, once each. The four trucks should reach all 24 objects, including the two per corner on the plateau.

## PC economy comparison

After building the game, run `python3 tools/check_economy.py`. The script links `tools/price_list.cpp` against the same GCC objects as the game. It reads the supplied PC installation's extracted skirmish data without modifying it. No window or audio device is needed.

- `--source` selects the directory containing `base.x` and `missions`. The default is `assets/ripp/army_men_rts/extracted`.
- `--maps` selects the directory containing the three deployed text layouts. The default is `$PLASTIK_BUILD_DIR/assets/maps`, or `build/assets/maps` if the variable is unset.
- Check all 35 shared prices including the Paratrooper's salvage value, the construction times, 28 production gates at 27 combinations of HQ, barracks and garage levels, and both truck capacities.
- Check starting banks, every source transform, resource type, amount and the four scenery gnomes in the original yards. Test Range has no PC counterpart. Check its quarter-turn symmetry and its resource totals separately.

Use the gameplay checks below for queue cancellation, damage, interrupted construction, blocked exits, energy expenditure and transport. The price comparison does not run the simulation.

## Simulation

The `all` run covers 201 cases. The harness links a replacement main against the actual game objects in a Unix Makefiles build. It requires a working OpenGL ES display. On a headless Debian desktop the following commands use Mesa and Xvfb. Assertions stay enabled in the harness for Release runs too.

```sh
export SDL_VIDEO_DRIVER=x11 LP_NUM_THREADS=2
xvfb-run -a python3 tools/check_mission.py all
xvfb-run -a python3 tools/check_mission.py hose
xvfb-run -a python3 tools/check_commanders.py --map hose --seeds 123 333 731 --jobs 3
xvfb-run -a python3 tools/check_mission.py speed
xvfb-run -a python3 tools/check_mission.py machinery
xvfb-run -a python3 tools/check_mission.py builders
xvfb-run -a python3 tools/check_mission.py pour
xvfb-run -a python3 tools/check_mission.py autobuild
xvfb-run -a python3 tools/check_mission.py radar
xvfb-run -a python3 tools/check_mission.py progression
xvfb-run -a python3 tools/check_mission.py energy
xvfb-run -a python3 tools/check_mission.py melt
xvfb-run -a python3 tools/check_mission.py radio
xvfb-run -a python3 tools/check_mission.py radioai
xvfb-run -a python3 tools/check_mission.py radiobudget
xvfb-run -a python3 tools/check_mission.py traps
xvfb-run -a python3 tools/check_mission.py wires
xvfb-run -a python3 tools/check_mission.py cutwire
xvfb-run -a python3 tools/check_mission.py stepin
xvfb-run -a python3 tools/check_mission.py layers
xvfb-run -a python3 tools/check_mission.py meleerigs
xvfb-run -a python3 tools/check_mission.py meleesfx
xvfb-run -a python3 tools/check_mission.py tents
xvfb-run -a python3 tools/check_mission.py ammo
xvfb-run -a python3 tools/check_mission.py clearance
xvfb-run -a python3 tools/check_mission.py factories
xvfb-run -a python3 tools/check_mission.py groups
xvfb-run -a python3 tools/check_mission.py exits
xvfb-run -a python3 tools/check_mission.py foundations
xvfb-run -a python3 tools/check_mission.py conservation
xvfb-run -a python3 tools/check_mission.py clumps
xvfb-run -a python3 tools/check_mission.py medic
xvfb-run -a python3 tools/check_mission.py pursuit
xvfb-run -a python3 tools/check_mission.py workshop
xvfb-run -a python3 tools/check_mission.py scorch
xvfb-run -a python3 tools/check_mission.py dumdum
xvfb-run -a python3 tools/check_mission.py expansion
xvfb-run -a python3 tools/check_mission.py perimeter
xvfb-run -a python3 tools/check_mission.py flanks
xvfb-run -a python3 tools/check_mission.py towercover
xvfb-run -a python3 tools/check_mission.py towercover 3 731 --map hose
xvfb-run -a python3 tools/check_mission.py wallpatterns
xvfb-run -a python3 tools/check_mission.py encircled
xvfb-run -a python3 tools/check_mission.py diamond
xvfb-run -a python3 tools/check_mission.py blockade
xvfb-run -a python3 tools/check_mission.py breakout
xvfb-run -a python3 tools/check_mission.py shortcut
xvfb-run -a python3 tools/check_mission.py raid
xvfb-run -a python3 tools/check_mission.py battle 2 123
```

Set `PLASTIK_BUILD_DIR` to another configured and built directory to test it. Running two harness link steps in the same build directory at once can replace the same executable. Run each group serially.

| Cases | What they cover |
| --- | --- |
| fog | Compare packed visibility with uncompressed discs at all 401 X offsets. Check both grid sizes, custom radii, full fog and shrinking draw bounds after withdrawal, filtered mask pixels, partial uploads and team switches |
| sight | Grunt, Sniper, passenger, tank, tower, destruction, mine arming and disarming, build permissions and observer separation |
| intel | Reject guessed target IDs, lose a moving target, remember HQ health, recheck old PLASTIK, sample actual minimap pins and observe depot deliveries |
| blindraid | Change an unobserved HQ and spawn a hidden jeep. Compare the chosen start, selected slots and individual orders. Scout the HQ and repeat before and after a hidden repair |
| fogcombat | Exercise shared spotters, long shots, turrets, anonymous reports from two launch distances, launch-time witnesses, Dumdum fuses and a live 188 m shot through both edges of a scout’s vision |
| fogdraw | Compare pixel readback with and without ground culling. Check picks, minimap orders, infantry, jeeps, barracks, six weapon effects, blasts and separated wreck islands |
| labels | Read back the site HUD over every building type and a construction site. Check the outline and gold text on selection and their absence after clearing it |
| touch | Check tap movement, hold timing, Attack move, Patrol, Hold, cancellation, Delete confirmation, pinch, pan, box selection, HQ production, depot interaction, possession, firing and Android menu handoff |
| core, camera, controls, debug, colors | Mission loop, low orbit, sky drags, direct possession paths from low and overhead views, a solo commander’s continuous flight on death, construction and queue clicks, refunds, rendering and team paint |
| teams | Switch teams during possession, hand all four to the AI, lose an HQ, rejoin and verify host and guest restrictions |
| boarding | Approach an empty jeep from ten cells with an AI commander active. Check distance, rank, control, occupancy, allegiance, remote vehicles and aircraft |
| clinic | Check infantry health and vehicle armor on ticks 179, 180, 359 and 360 |
| lanmotion | Drive a second-seat soldier with pairs of confirmed ticks at 30 Hz. Change frame rates from 120 to 30 to 60 to 120 Hz. Check walking speed, the last confirmed pose during a stall, recovery and the catch-up cap. |
| roles | Render the soldier picker, double-tap to possess, reject unauthorized touch and keyboard orders, transfer infantry and defenses, check the nearest death handoff, fallen rank and salvage, vehicle loss and waiting for an available unit |
| speed | All seven F6 speeds over 60 input frames each, pausing between ticks, shortcut limits, possession, HUD rendering, normal mode and the host and join restrictions |
| crew, shop, sights, arsenal | Deployment, boarding, weapons and flight. Compare optic and chase predictions with simulated hits, including gravity at 8, 12 and 74 m |
| savequeue | Save during the second blade stroke while the first building grows. Restore the paused pose and compare finish tick, balances and checksum |
| bootcamp | Follow real HUD targets with SDL events, interrupt and resume a build, find the barracks on the minimap, train, upgrade, test a custom squad, lead on foot and try the optional guard tower. Repeat with `--map hose` and `--map range`. |
| debrief | Eight hours of graph samples, a defeat followed by 3,600 extra updates, tab clicks, inspection, rematch, return to briefing, disconnect and exit |
| closein | A short-range attacker closes the last gap at a barracks, a double line of tanks keeps firing and the rear infantry pass it to engage a moving target |
| marker | Place and replace the team marker by keyboard, Alt-click, minimap and sight. Check ground height, fog, selection, opposing views, invalid input, clearing and drawing |
| signals | From a possessed Sarge, follow, hold, advance, recall a group and lead with a former escort. Protect workers and ignore an expired possession. Compare a tank's march marker with its gun sight while facing away |
| alerts | Fire from fog, preserve the selection, prioritize simultaneous contacts, click a truck, cycle live and expired markers, check debug affiliation changes and compare checksums. Run `audio` for radio priority |
| reinforce | Use the field and minimap to set mixed rally flags. Take Sarge into first person, replace a lost escort, lose the leader, deploy with attack-move, then send a jeep and plane to the same leader. Check one building lost and both currencies |
| squadbuttons | Combine two groups via the minimap panel. Assign a worker shortcut to fighters, select trucks from the action card, restore defaults, replace a casualty in the same slot and hit the selection cap. Check that spectator and placement hide the panel |
| producers | Ctrl-click nearby factories, add off-screen lines by keyboard, issue a mixed order, lose a factory, return to HQ and recount both resources |
| muster | Ctrl-click an on-screen role, extend across vehicles, preserve an overflow selection, double-tap a squad to frame it and cycle a larger group |
| ranks, armoredcolumn | Verify unique open footprints on 480 mixed-squad orders per map, bring a 32-tank and 32-jeep column to rest on Test Range and redirect a helicopter from the rim |
| workerlanes | Recreate the west Hill base after collecting the water pistol. Move the bulldozer through the guard towers, drive a loaded truck to the depot and verify that all 150 PLASTIK arrive. Check both model clearance and the resource ledger every tick on approach |
| workergap | On Hill, send both workers past the toy robot and an inner wall. Hand back a loaded truck partway through, order one delivery and let the second run automatically. Check parking, conservation and a sealed lane |
| unitgaps | March a Grunt and all seven ground chassis through the robot lane one at a time. Check the full oriented vehicle against each wall arm and the toy every tick. Include a tank facing away from the exit |
| wallslots | Approach one missing wall section at an angle. The dozer, both jeeps, Dumdum and half-track must fit. Both the tank and dump truck must reach the destination by going around the wall |
| junction | Send a dozer and a half-track through the tight turns between a tower, barracks, tent and walls. Check that the ends of each hull clear the junction. |
| passing | Drive a tank manually up to a stationary half-track in a single-file lane. Switch to orders, swap their ends of the lane and check every tick for overlap. |
| hairpin | Send the Blue dump truck and every other ground vehicle through the diagonal corner, around the inner wall and back. Check clearance on each tick. |
| pedestrians | Order a Grunt past every parked enemy vehicle, including a plane approached between the wing and tail. Verify the Grunt reaches the goal and every vehicle stays parked and empty. |
| narrowcolumn | Move 16 tanks from a four-wide formation through a narrow opening and into their individual slots. Check every pair of hulls and the sandbags throughout. |
| truckqueue | Deliver the entire 4,500 PLASTIK robot with three trucks sharing a depot. Measure hull separation throughout collection, crossings and unloading. |
| workertraffic | A parked tank, Grunt and idle Sarge move aside. Verify Sarge returns to his station and stops. Repeat with a tank partly in the truck lane between towers, with only 8 m available to pull over. Check that the guard resumes its post |
| worksites | Close a route without covering the destination. Switch work faces, finish a tower, repair it, open a shortcut, choose an AI crew by driving cost and respect an explicit crew selection |
| formation, pursuit, traffic, limits, full | Shared routing, moving focus, blocked lanes, roster reservations and simultaneous losses across 512 slots |
| bounds | Launch a ragdoll and a clump over the boundary. Test all edges and corners, verify truck routes and bank 100 plastik from a recovered pile. Repeat with `python3 tools/check_mission.py bounds --map hose` for the creek and `--map range` for the larger boundary. |
| blast | Kill a grunt, tank and barracks with one rocket each. At six seconds fire again at the landed soldier, turret and press. Check movement and release on tick 600. |
| destruction, demolition, salvage | Projectiles outliving vehicles, part motion, physics release, merging, five nearby depots, value and building loss |
| grid | All four teams can build on the same clear ground. Check that B cannot place a door on bare ground, exact depot cost, open approaches, map bounds, reservations, construction and reuse by rivals after demolition |
| repair | Toggle via F and SDL click, mixed selection, shared work, exact depot cost, insufficient funds, move and hold priority, AI reserve, destruction and rounding for every building type |
| autobuild | Explicit queue priority, automatic visits to unassigned paid ghosts, range, team filtering, Hold, cancellation and destruction |
| builders | SDL Shift placement, interrupting and resuming setup, one pour per crew, independent progress and removing a shared job from a second queue |
| pour | Queue four towers, check the blade joints, kill the only dozer after the fourth pour and verify the last completion tick, all four health totals and the resource ledger |
| clearance | Garage placement over Sarge, a grunt and a jeep, alternate airfield delivery, hostile and possessed blockers, postponed clearance, pause and resume with three selected dozers and one idle dozer |
| radar | Click the card and use K, reject a 199 P budget at HQ 2, build for 200 P and 150 E, verify the 125 m boundary, partial damage, sight loss at destruction, four wreck bodies and the full ledger |
| tents | Build card, E shortcut, actual construction, unfinished and destroyed sites, half-second refill, team and radius limits, overlap, Sarge, vehicle reload and silent full reserves |
| retreat | Last-HP combat, route choice, obstruction, destroyed clinics, manual takeover, full healing, armor threshold, aircraft landing and ammo priority |
| care | All five commanders budget for a clinic, a patient recovers, a crew repairs a distant HQ before a depot and the medic selects the wounded |
| ammo | Blocked or lost tents, possession during a trip, infantry, tanks, helicopters, planes, restoration of orders, absence of global resupply and AI replacement on an 80-plastik budget |
| groups | Three barracks and two airfields, Shift selection and batches, Ctrl-drag, queue balancing, mixed upgrades, refunds, rally on terrain and minimap, destruction, sparse building IDs, all 19 cards, limited funds and camera centering |
| factories | A second barracks at the southwest edge of Green’s base, resource bounds, simultaneous training, separate rallies and upgrades, cancellations, destruction refunds, stale orders and additional vehicle factories |
| exits | Nine queued recruits, sealed barracks and garage, side and rear delivery after demolition, blocked Sarge spawn and a paid 20-cell wall |
| clumps | Strike a finished depot, destroy it during flight, verify the rebound and final value, then overload the 128-piece budget and eliminate the owner |
| medic | Wounded infantry, truck repair, line of sight, unchanged HQ health during direct control and AI escort selection beside a damaged HQ |
| gnomes | Verify scenery collision at the boots, arms and hats, air gaps and navigation. Harvest the four watches on the hill. |
| progression | Reject tier skips, duplicates and early purchases. Upgrade each line, exhaust energy, cancel a paid vehicle, lose the upgraded factory, then destroy HQ. Check both ledgers. |
| energy | Collect 37 energy from a battery, redirect to a dog bowl, check the automatic unload and return. Lose a full truck and check that both drops are selectable. |
| melt | Reject a hostile sale, HQ, busy depot, unfinished radar and multi-selection. Melt the damaged radar by double click and a Super garage with a tank in its queue by keyboard. Recheck both ledgers. |
| radiobudget | Hold one more load for a Radio Operator and a drop. Check that an energy delivery cannot extend the 20-second savings window. |
| radio, radioai | HQ recruitment, targeting with current sight, refunds, slot reservations, landings, warnings, strike timing, losses and automated support |
| traps | Buy each of the Minelayer’s three traps, sweep them, trigger the glue release, verify persistent tacks, input modifiers and the two balances |
| melee, closecontrols | Resolve a hit on tick 18, dodge, look away, reload, hand off control, tap and hold V, test a fresh empty click, preserve loaded fire and reject vehicle melee |
| knifeedge, stepin | Match an armed Grunt against a dry one, resolve simultaneous lethal hits, verify material, take a real step, miss a retreating soldier, counter on Hold and check separation |
| cutwire, pockets, layers | Find a damaged post, cross diagonal wire with a squad, leave narrow yards, cut through three joined rows or a wire-and-wall enclosure, rearm and preserve orders |
| bashgate, disengage, brawl | Count 25 blows on a door, open a second route mid-swing, handle no tent, test glue, friendly barriers, ordinary buildings and hostile strands |
| meleerigs | Read back both swing variants on all eleven uniforms and Sarge’s alternate kits in first person and in the world. Exercise SDL key events, movement and hit timing |
| meleesfx | Load the local WAVs, mix to memory, compare misses with body and hard contacts, verify the shoulder response and expiry of the flecks |
| wires | Snap and extend a wire line, share a corner, join a tower, compare friendly and hostile access, check damage, a broken link and the cost to the team |
| conservation | Count the opening 54,600 PLASTIK and 19,200 energy, kill and respawn Sarge four times, hit an unattended depot 72 times for 1,000 PLASTIK in clumps, exhaust funds, recycle lost material, resume, cancel and eliminate an army carrying cargo and orders |
| foundations | Full-height projectile hits, friendly fire protection, focus fire, paused splash damage, exact rebuild time, intact collider on completion, queue advancement and wall gaps |
| doors | B and mouse placement, cancellation, loss of a support, 54,600 PLASTIK recount, model keyframes, clear shooting lane, splash, owner passage, hostile lock, driving AI and demolition |
| joins, flanks | Diagonal orders, bends, physical cover, breaches and AI cover around displaced pillboxes on both flanks at all four starts |
| encircled, diamond | A sealed commander trains a dozer and fits one door. A truck must travel outside the perimeter and complete a delivery. The fixture exhausts nearby sources and transfers their PLASTIK to a different treasury |
| blockade, breakout | Focus fire on a hostile enclosure and widen a single opening through friendly cover with an empty bank. The rectangular fallback can sacrifice at most three sections |
| shortcut | Preserve a short wall, defer an expensive detour while short on funds, resume an interrupted retrofit without double payment and avoid ordering a second door |
| contacts | 2,688 straight approaches, 72 glancing approaches, 12 wall runs and 112 owner or enemy vehicle crossings in four orientations |
| crossfire | Order a Grunt to fire at 30 m, move the target, check a hit at 345 m and compare the same manual shot. Two more hits on an AI victim must cause damage without identifying a shooter. Stop 768 simultaneous bullets with cover and check missile expiry at the yard edge. Repeat with `--map hose`. |
| convoystray | Shoot a truck headed for a pickup over 150 m away. Verify the driver retreats, the commander does not send troops to the abandoned destination and a later escort request still works. Repeat with `--map hose`. |
| ambush, relocate | Possess Sarge and fire from over 100 m. Compare staying on the ridge with relocating before impact. Also run both with `2 355 --map hose` to test the disconnected ledge. Recount PLASTIK every tick. |
| ridgeline, hulldown | Use a possessed sniper or a tank firing from 90–100 m away. Verify delayed counterfire that actually damages the shooter. Run both with `4 355 --map hose` too. On Very Hard a flanker can take the lead and must find a fresh angle. |
| sandbags | Send a fixed low rifle volley at HQ. Check that a two-section order needs a surplus, cannot repeat for this contact and intercepts a subsequent shot. Repeat with `sandbags 2 731 --map hose`. |
| shelter | Launch ten rockets down the road at HQ. Both bulldozers should keep repairing and HQ should survive. Repeat with `shelter 2 731 --map hose`. These two cases use Normal planning intervals. |
| recall | Put the only dozer on a garage, fire seven rockets at HQ and check that repairs and the independent garage build can overlap. Recount PLASTIK on every tick. Repeat with `recall 2 73`. |
| reports, overwatch | Confirm distant reports, protect a raid, clear a casualty and hand control to a human. Check battery delay, visibility, cover, relocation and expiry. Unrelated hits must never refresh an existing alert. |
| missiles, sights, colors | Airborne fire, moving targets, cover, projected impact and all four armies' paint masks |
| starts, range | Check distinct starts, inward facing, HQ placement, both depot ramps, clearance from resources, opening camera, six shared toys, 84,000 PLASTIK and 32,000 energy in sources, 96 Test Range loading routes, loaded uphill deliveries, construction on the plateaus, helicopter and plane takeoff, and the extended grid. |
| hose | Exercise preview allocation, map and label clicks, Back, arrow keys, all 56 start-to-deposit routes, HQ positions, infantry access, dry construction, both fords, depot ramps and two minutes of deliveries with 60 Hz accounting. |
| conquest, draw, routes, minimap, walls | Initial ramp access, HQ commands, matches beyond 20 minutes, solo defeat and simultaneous losses, reference BFS, 512 randomized road searches against Dijkstra, map clicks and sandbag lines |
| towercover | All four bases, ground fire blocked and tower sight clear, center and flank routes, one 25-PLASTIK replacement after a breach and a full material recount |
| wallpatterns | On one site, pay for and refund 64 layouts twice. Verify repeatability, varied bends and starts, contiguous cells, a work lane, no duplicate purchases, and a change of facing only for a confirmed active report. |
| guncover | Build both sides of a low pillbox with separate budgets. Test a lean budget, an active attack, duplicate prevention and actual sight lines toward infantry ahead and on either side. |
| expansion, perimeter, raid | Transfer surplus from idle teams, check simultaneous production and independent defenses, then follow an early raiding party to a rival base and back |
| workshop | Regular and upgraded garages, duplicate and premature orders, group eligibility, refunds, helicopter access, crew and upgrade debris |
| dumdum, scorch | Timed demolition, manual detonation, flamethrower range, a clustered enemy pair, friendly immunity, possession, loadout and salvage |
| soldiers | Exercise all 32 idle clips and six selection gestures. Check possession, aim, fire and leg movement while walking or running. Check both of Sarge's palm centers at every frame of the seven alternate weapon rigs. |
| specialists | Train each role, try every weapon key and replicated equip command, compare rendered portraits across possession and switch Sarge through all ten slots |
| lines | Right-click the large robot, check the order endpoint before and during loading, orbit the camera, then check the return depot and an ordinary move |
| extraction | Verify the first unit on tick six, a 12-unit stain on tick 72, Hold during extraction and two trucks splitting an odd remainder |
| priority | A one-plastik stain by the depot wins over 500 plastik at the truck. Check a second depot, explicit pickup and drop-off commands, destruction and fallback |
| topup | Three piles fill one truck, the remaining four return alone, and a closed ramp or depleted source ends a detour |
| passages | Walk out of the mold, destroy it on the next recruit, destroy a garage during release and hit a loaded truck one tick before credit. Recount plastik after each loss |
| machinery | Check three HQ levels, flag and pump periods, the five-part airfield and standalone four-part radar sweep, recoil, both factory exits, intake clearance over a full truck, beam alignment and the first pose of the wreck |
| driving | Drive both ways over the deck, check post and motor contact at four rotations, stop to unload, and repeat the motor approach with every ground chassis |
| ramps | Both ramps across all four starts, a detour after placing a barrier, reopening the short route and opposing arrivals |
| defenses, manual | Check AA acquisition at 72 m and rejection at 73 m, lead on a moving helicopter, projectile speed, and a spotted manual target at 110 m |
| tower, siege | Tower versus tank at 61, 60, 58 and 56 m, cannon return fire, level shell drop and detonation at 100 m, continuing autonomous fire, automatic building damage, command and minimap targeting, cover and foundations |
| rescue, debugbuild | Restore the last income chain and exercise all offline instant building cards |
| lane | Two waiting trucks, possession from the far end, collapse after credit, a rotated depot with both ramps blocked and a single-ramp return |
| depots | HQ and enemy rejection, loss on approach, manual control, topping up from a yard object, replacement depot and AI recovery |
| spill | Destroy a full truck, recover its 300 PLASTIK in two trips, then check a partial wreck merging into an existing pile |
| east, west | Leave two opposing HQs, cover one route with a tower and check that a new wave assembles on the open road and reaches the enemy from that side. Mirror the setup. |
| repulse, breakthrough | Break a six-member squad at the bend. Check that survivors return, the army earns reinforcements and eight march together. Repeat with the target HQ at 20 HP and check the finishing order. |
| bombard | Designate a hostile pillbox behind a friendly barracks. Check an actual mortar shell clears the roof and damages the pillbox, while a direct-fire weapon holds fire. |
| siegeresponse | Check that even a Very Easy opponent pays for a Super Barracks and a mortar after repeated losses, and waits until the crew exits before counting it in the next sortie. |
| selloff | Check an unaffordable complete recovery, a cancelled radio request and melting a spare factory to replace a lost truck. Protect the best line and require a real delivery. |
| blackout, damageddepot | Test a 599/600 PLASTIK cutoff with a reserved tower and a queued recruit, then restore a damaged half-built depot with 125 PLASTIK plus 150 for a new truck. Verify delivery without a replacement dozer. |
| breach, rearm | Lose a tower between decisions with an active raid, then check the recall, guarded flank, replacement and next attack. Probe both flanks of a poor team and verify that the next truckload buys a tower on the most recently threatened side. |
| convoy | With an empty bank, escort the last truck to a 150 PLASTIK stain, follow it outside the home guard radius, then release the escort after delivery. |
| lostconvoy, lostcolumn | After a raid on home or a failed push, lose both trucks on a forward route, followed by both depots. Require a paid replacement and an actual delivery. |
| reserve, dualloss, lostroute, lasttruck | Preserve a 700 PLASTIK budget during repairs. Lose the truck and depot or the builder followed by the depot while HQ trains a dozer. Also lose a forward depot, its only truck and then the home ramp, with exactly 650 saved. Require a real delivery. Hold the last truck purchase until the HQ exit is safe. |
| sealedstock | Put a 300 PLASTIK pile on an open route, then seal every loading position. The commander must save money while local stock is reachable. With that stock sealed, cut the only truck off from the bulldozer. The distant dog bowl route must receive funding only after a second truck can reach it. |
| twocrews | Give a Very Easy commander a second depot and 700 PLASTIK. Keep one truck on the local route, pay for a second and unload a full cargo at each without other orders. |
| outpost, salvagepost | Check forward depots beside a dog bowl and eight separate stains. Require normal costs, two real deliveries and ledger balance. Also cover sufficient local stock, insufficient funds, a rival reservation, a sealed route, a hostile tank and an inaccessible nearest chip. |
| squads | Drag-select from a full Test Range roster. Exercise Shift toggling, Q cycling, Ctrl+5, slot 127, rejection of a 65th pick and a 64-unit AI raid. On Gray, address overlapping bits in all four words for dozer, truck and escort orders. Remove the leader at global slot 511. |
| fieldworks | Vary cargo, budget, aircraft and traffic on Test Range. An incoming load justifies a tower, a tight budget buys three wall sections, and the nearest free builder takes the job. |
| garrison | On Test Range, put two productive depots under guard during an assault. Check relief for a wounded sentry, a quiet route, a lost depot, recall to HQ and transfer to a human commander. |
| interdict | On Test Range, send twelve attackers past a recently used depot. Check obstruction, stale deliveries, mortar retention, real damage from three attackers, orders after recall, strong guards and destruction. |
| forwardbase, scrapbase, energybase | Expand a depot serving a toy, a scrap field or energy alone. Verify worker and budget constraints, a paid tower, a barracks, both ramps, recruiting from a small delivery, a real factory exit and a local guard order. Build the ammo tent, one radar, sandbags and a wire flank, then require at least 100 more units of cargo delivered automatically. |
| salvageai | A poor Gray commander crosses past 14 guards, recovers a full load at Blue and banks it intact. Also checks a sealed road, explicit collection, player priority, adequate funds and all 54,600 PLASTIK every tick |
| hauling, recovery, mines, traps | Finite collection, danger and replacement, upgrades and mine detection |
| motors | Exercise forward, reverse and stalled movement on five vehicle rigs, front-wheel steering, the tipping bed, a complete rotor cycle and intermediate propeller angles. Check both the physical chassis and the visible cab pose when a vehicle breaks apart. |
| industry | Compare pixels for idle and moving exhaust, truck cargo and transfer effects, factory vats, construction bubbles, interrupted funds, private ghosts and fog |
| recoil, arcs, effects, audio | Jolt impulse response, forward and broadside recoil across frame boundaries, muzzle alignment, return to rest, impact lifetime, effect cleanup and offline sample mixing |

The `battle`, `idle` and `attack` modes print a breakdown at launch and finish. Each checks both resources after every 60 Hz step. A change to either total aborts the run with the expected and actual counts. Include consumed energy when comparing traces. The dedicated `conservation` case pins the initial values to this yard. For a longer run, link once with the conservation command above, then reuse the resulting executable from its build directory.

```sh
cd "${PLASTIK_BUILD_DIR:-build}"
xvfb-run -a sh -ec '
  for difficulty in 0 1 2 3 4; do
    for seed in 123 333 731 2468 1979; do
      ./mission_check battle "$difficulty" "$seed"
    done
  done'
```

`battle` observes all four commanders even after Green falls. The report includes elapsed ticks, HQ health, elimination, units, purchases, equipment, deliveries and defenses. Use `./mission_check battle 2 731 --csv 40` for a per-second trace with a 40-minute diagnostic limit. `idle` and `attack` exercise scripted human opposition. The numeric difficulty is 0 through 4, followed by the seed. Compare several seeds and record surviving teams, first losses, squad sizes, deliveries through remote depots and final HQ health. A trace with multiple survivors ends inconclusively. Only HQ elimination settles a battle. Simulation throughput excludes normal frame presentation.

### Focused vision checks

Link once against the selected build and use the same executable for all maps. The harness mutes playback. The `fogcombat` setup uses Test Range.

```sh
export SDL_VIDEO_DRIVER=x11 LP_NUM_THREADS=2
export PLASTIK_BUILD_DIR="$PWD/build"
xvfb-run -a python3 tools/check_mission.py fog
xvfb-run -a sh -ec '
  cd "$PLASTIK_BUILD_DIR"
  ./mission_check fogcombat
  for map in hill hose range; do
    for check in sight intel blindraid fogdraw; do
      ./mission_check "$check" --map "$map"
    done
  done
'
```

For a seed-dependent failure, repeat a single check with e.g. `xvfb-run -a ./build/mission_check blindraid 2 123 --map hose`. The first number is the difficulty from 0 to 4. For `sight`, `intel`, `blindraid` and `fogdraw`, an explicit seed also shuffles team starts. With no seed these tests use the canonical layout. A hidden HQ changing from full health to 1 HP should have no effect until Green discovers it. Healing the HQ in fog should preserve the stale decision until the next visit. In `fogdraw`, an overhead close-up of an uncharted base must submit zero yard triangles and match the reference rendering exactly.

## LAN

Run `marker` and `savequeue` in the simulation harness. In CREW the remote commander marks ground, then moves the marker while possessing a soldier. All seven teammates try to clear it without permission before the commander clears it. The resume test checks visibility after changing teams. For a visual check, mark a Test Range slope, orbit overhead, take a unit and turn away. Check the arrow at both ends of the bounce, the ring under the weapon and the distance cue. The original mesh is generated with `python3 tools/marker.py` using the Test Range GLB writer and no third-party artwork.

Use `xvfb-run -a python3 tools/check_resume.py` on the same build. Each process has its own disposable profile. A Doubles game starts with one inactive army. The host changes files with guests already present, reassigns human seats to former AI armies and swaps the commander. Four participants resume the solo save. The host takes a new save during play, eight participants resume that file, then a solo player continues again. Guests must have no file, every participant must report matching checksums and both resource ledgers must balance.

For fullscreen movement, put the guest and host on one army. Leave the host in command, hold W on the guest across F11, strafe and switch back. Check for repeated poses and sudden double steps, including with different display refresh rates. Run `SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_mission.py lanmotion` for a repeatable synthetic timing test.

Launch two copies with `./build/plastik_army --mute` using matching builds and assets. Open Multiplayer on both. Use Left/Right or the port buttons to select the same free UDP port on both copies. The default is 24680.

1. Choose Create LAN game on the host. Set the limit to two. Check that a third process is refused.
2. Choose Join LAN game on the client. Enter the host’s LAN IPv4 address or 127.0.0.1 on the same PC. Select Connect.
3. Assign both seats to one army. Transfer command by clicking its role. Verify both screens agree on the slots, bot levels, starts, colors and resources. Start from the host.
4. Press Tab on the soldier, select a friendly unit and press Tab again. Check that right-click movement, training and deletion are unavailable. Have the commander double-click the same unit. Verify the soldier returns to RTS and can pick another unit. Kill that soldier’s unit and check the flight to the closest available friendly unit. Leave from the client and check that the host retains both controls. Try to join mid-match and confirm rejection. Escape opens the pause panel while other players continue.
5. Test an invalid address, an unused port and an occupied host port. Each should allow another attempt. Test Exit from the home and pause menus.

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
PLASTIK_TEST_CREW=1 SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
PLASTIK_TEST_AI=1 SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
PLASTIK_TEST_HOSE=1 PLASTIK_TEST_AI=1 SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
PLASTIK_TEST_RANGE=1 SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
```

The Test Range LAN exercise also fills a remote commander’s roster and issues an order across slots 31, 32, 63, 64, 95, 96 and 127. Every peer checks the affected slots and untouched neighbors. A second remote commander trains a dozer and builds a radar. Each peer verifies one completed radar and its matching team sight source. The same commander deploys thumbtacks and connects two wire posts. Gray cancels a magnifying glass, launches a drop, lands all five Paratroopers and spends exactly 200 energy.

The default test runs four solo commanders through 9,901 ticks of construction, production, possession, doors and elimination. CREW runs eight processes on one team with two distinct bots and one disabled army. The remote commander trains a dozer. Soldiers try forbidden commands, choose new bodies, board a four-seat helicopter, fire and change seats. The commander takes over infantry and the helicopter driver. A later casualty must transfer to the nearby reinforcement on every peer. At tick 900 the commander leaves and the host inherits command. Kill the new commander with a human one meter away and an available unit three meters away. Every peer must assign the free unit and leave the other player in control. Use matching protocol `0x434e5168`.

The Test Range check runs four peers for 3,601 ticks with shuffled starts. A remote commander possesses Tan’s captain, taps V, uses the held button, then returns to command. Each peer checks the four points of damage to Green’s captain. It verifies that commands reach the right army beyond the old boundary and that every truck delivers.

The AI checks start two muted peers with two Hard opponents, once on each original map. A long-range attack triggers a response. After two minutes a third process must be refused before Welcome. The original pair compare victory, tick count and forward income while checking resource conservation.

## Marching columns

Run `siegecrew` to send a rifleman, a bazooka man and a mortar crew past a patrol. A tank intercepts the group before they shell a tower. Check which shots launch and where each arc lands. Put the last crew beside a wall and then obstruct its path. Switching the team to a player restores ordinary target selection.

The `breachhead` test requires a visible HQ to take priority over a nearer depot. It covers a depleted wave that still has an advantage near a visible HQ. Add a guard tower and verify that it withdraws. Remove the tower and withdraw the scouts to test lost sight. The `firelane` check requires a fighting advance to break one post, pass the remaining wire and leave a parallel fence alone. Run `cutwire` to check the separate dry melee fallback.

The `advance` check sends a grunt through hidden, visible and lost contacts on Test Range. It exercises the command bar, keys and minimap, preserves the direct movement order, compares an impossible and a reachable grenade throw for Sarge, and checks the bulldozer binding. The eight-peer Range exercise also sends this order to slots 31, 32, 63, 64, 95, 96 and 127 from Tan.

The `march` check runs on Test Range. A jeep and a plane advance with five riflemen. Another rifleman starts 108 m late. After 20 seconds the main group must have moved at least 80 m, with the jeep within 34 m of the middle soldier. A manual order must clear any speed restriction. Follow with `interdict`, `garrison`, `repulse` and `breakthrough` to cover detachments and recalls.

## Squad routes

Run `waypoints` and `flightplan`. Try Shift-right-clicks on the minimap and in the field. Confirm that mixed move and attack-move legs retain their own colors, that a soldier who stops to fire keeps the current marker and that H clears the queue. The aircraft check uses the plane's normal orbit. The Range LAN test orders two more stops across all four words of a remote squad's selection.

### Worker routes

Build first, then link once and run each check on the same virtual display.

```sh
export SDL_VIDEO_DRIVER=x11 LP_NUM_THREADS=1
xvfb-run -a -s '-screen 0 1280x800x24 -noreset' sh -ec '
  python3 tools/check_mission.py workerlanes
  cd "${PLASTIK_BUILD_DIR:-build}"
  for test in workergap unitgaps wallslots hairpin pedestrians junction passing narrowcolumn truckqueue workertraffic worksites routes ramps lane contacts driving doors autobuild fieldworks savequeue
  do
    ./mission_check "$test"
  done
'
```

The west-base check recreates the old depot at (−134, −18) after harvesting its overlapping toy. Both comparisons use the same positions. Fresh matches place the depot farther forward. The bulldozer starts at (−104, −62), moves between towers and ends within 1.1 m of (−106, 10). Its trip must stay below 76 m. The truck starts at (−80, −30) and must enter the ramp in under 83 m. Distances end on arrival, before the scripted platform crossing. The HUD line points to the objective and can differ from the route around cover.

The robot check uses the south Hill start with the toy at (−14, 160). The wall runs along z = 146. Send the truck from (−2, 156) and the bulldozer from (−2, 160) toward (−30, 152). Both need the strip along z = 152. Check that the truck can cross in both directions, enter the depot, deliver 300 PLASTIK over two trips and leave. Parking the bulldozer and releasing it should produce no unsolicited movement for 90 ticks. Close both routes around the robot with wall sections at x = −18 and z = 150, 154, 166, 170 and 174. Leave a move order pending for two seconds, then melt the first two sections. The existing order must take the dozer back to its parking spot.

In `routes`, a separate eight-neighbor Dijkstra search checks possible and impossible paths across 512 generated grids with gates, solid obstacles and different stop costs. Each diagonal must clear both adjoining cells. Test the grid cost of the chosen endpoint before smoothing and check every returned segment and the final length. A straight, unobstructed approach can beat the discrete grid path.

For a manual traffic check, park a tank between two towers 32 m apart on Test Range. Leave it unselected. Send a bulldozer or loaded truck through the middle, then try offsetting the tank by half a cell. Check its original post after the pass. Leave room for the tank to pull clear. A possessed driver keeps control.

## Solo saves

To exercise all 1,024 slots, run `full 2 733 --map doubles` and `full 2 733 --map train` with the simulation harness. The last army possesses its last recruit. Restore once during possession and again during simultaneous casualties. Each step checks the world checksum and resource ledger. The `full` case without a map retains the original 512-slot Hill timing layout.

Run `snapshot` to restore a single eight-army Doubles save in two new worlds after 12,000 simulation ticks. The test compares checksums and independent resource totals for 600 more ticks. It runs in memory and never writes to a player slot.

Use `savequeue` on Hill at seed 41. The solo controls commission a dozer, a barracks and a guard tower. Save on tick 20 of the tower’s blade stroke, with the first structure rising independently. Restore into a fresh game and check the order, setup tick, blade pose, team marker, final completion tick and checksum. The test recounts both resources at every step.

Run `savegame`, `colorsave` and `sandboxsave` via the [simulation harness](#simulation). The color exercise changes the third row to Purple, fixes a pad, disables Gray and sets custom banks and difficulty. The three exercises start in rows one, three and four, visit every briefing color key and redirect SDL preferences to temporary directories. They compare the report samples after restoration and exercise a live shot at the save tick, possession, groups, a second save after continuing, factory selection, truncated and damaged data, a changed protocol and shared slot access. The sandbox also switches teams, grants resources and deploys troops, a Jeep, a Super Barracks, a wall, a door and a wire run. An idle blocker holds its lane while selected and yields after deselection, including after a restore.

Use `XDG_DATA_HOME="$(mktemp -d)" ./build/plastik_army --mute` for a disposable profile. Press C, move, save with F9 and return with Tab. Open Esc, click Load game, select Quick and confirm. Resume with Esc and verify the first-person view. Save from the pause panel, disconnect and click Continue. For an old journal, cancel during the load bar and retry. The normal path is `$XDG_DATA_HOME/PlastikArmy/Conquest/quick.sav` with a fallback under `~/.local/share`. Numbered saves are `mission-1.pasav` through `mission-5.pasav` in the same directory. Older debug saves remain readable when the shared slot is empty. Never use a player's real slot for automated testing.

Run `savebrowser` for keyboard and SDL mouse clicks at two resolutions, the fifth slot, overwrite cancellation, hosting an existing match, changing to a duel and checking shared slot priority over older debug filenames. Verify **Esc → Save game** and **F9** on the LAN host. On the guest verify the save controls are absent. Test **Multiplayer → Host saved game** with a guest who has no save file. Resume a formerly AI-controlled army, switch commanders and check the saved banks. Use **New game** before launching to go back to map selection with the same guests.

## Field kits

Run `drops` on each map with `--map hill`, `--map hose` and `--map range`. The test checks 12 waves per battlefield. Run `kits`, `kitconvoy`, `kitsignals` and `runners` for contested pickup, health and cadence, a two-jeep order from the minimap, current fog, offline audio and an AI return trip. The battle CSV ends with the cumulative number of cases recovered by each army in `kits`.

For a visual check, launch muted. Use F5 to observe every army. Find the two descending chutes at 1:30, zoom in and inspect the colored case and marker. Join a team, confirm that distant icons vanish, then approach on foot and drive. A pickup should show one timer in both camera modes and spend no currency.

The local PC manual, page 25, and the three bonus definitions in the supplied game's private data informed the design. The case meshes, canopy, symbols and short nonmusical pickup sound are generated by this project. No additional media import is required.

## Render and interaction checks

For melee, launch with `--mute`, pick Test Range and press **C** from command view. Tap **V**, then hold it through two attacks. Check the alternating arms and the unchanged ammunition counter. Try **0** for empty hands, **1** and **2** for the two M16 modes and **4** for the grenade. Return with **Tab** mid-swing. Try a friendly wall and a hostile post. Only a valid hit should produce the short reticle X. With a dry Grunt selected, follow the attack line to the post, then the gold line to supplies. A teammate breaking a different exit should end the detour.

**Fog of war.** Run a solo match with `--mute`. Press M before scouting. Compare F1–F4 with F5 over the same place. Only the observer sees the entire world. Send a unit to the center and recall it. Check that the terrain turns black on the battlefield and minimap while enemy troops, structures, PLASTIK quantities, bullets, effects and mine markers disappear. Orbit down to the horizon. The sky should stay black. Possess a soldier, check the light blue horizon and return to command. Reverse the transition halfway and check for color jumps. In first person, let another friendly reveal distant terrain and then leave. Check that the terrain disappears completely into blue fog. Select a truck to see hollow pins at old deposits. Scout the enemy HQ before using its shortcut. Check that a footprint over unknown territory requests a scout, that plans already paid for persist and that an enemy’s unstarted plans remain private. Try a low orbit and Tab through the boundary, then check escaped artillery, low-flying planes and wreckage near the edge. A hit in fog can still do damage.

To test the commander, start a muted solo game. Use F6 Buildings to surround Tan’s HQ and depot with Tan walls. Include at least one straight stretch of five cells and space on either side for a vehicle. Let the AI train its first bulldozer. Watch the automatic door installation and the next truck departure. Repeat with Green walls to check the response to hostile cover.

For a fast wall test, start with `./build/plastik_army --mute`. In F6 Buildings, drag five wall cells on level ground, choose Door and click the middle. Drive a tank through from each side. Try the same with a diagonal. A hostile tank should remain blocked even while your soldier holds the passage open. For paid construction train a dozer at HQ and press **7**, **L**, drag, wait for completion, then **B** and click the middle. Repeat with two dozers, Shift and Delete.

For a progression playthrough follow [the opening guide](ECONOMY.md). Verify the pump appears when HQ 2 finishes and the spinning dish at HQ 3. The normal garage must be able to order a tank with 200 P and 250 E. Cancel before delivery to restore both banks. Check both garage tiers for the absence of aircraft cards. Select a Super garage and an airfield together. Shift-click Helicopter and verify that only the airfield queues one. Confirm the card turns red after the last Super garage falls and that an existing order can still be cancelled.

1. Run `./build/plastik_army --mute`. Select Singleplayer. Choose Hose by mouse, adjust difficulty with Left/Right and press Enter. Check both creek crossings, the hose coil, minimap and first-person view. Try F11, Esc twice, F1 through F4, then F5. Check that every army runs autonomously. Rejoin with F1, disconnect and use Up/Down to switch to Hill. Check font sharpness at native size and fullscreen.
   Select a pair of bulldozers with **7** near a damaged friendly building. Press **F** to stop repairs, click **Repair** to resume and compare the HUD cost with the drop in the bank. Check the on/off label and the target’s health at window size and fullscreen.
   Queue four guard towers with one bulldozer. Watch the blade lift and press, then the pool spread under each ghost. The roof should emerge first and keep its shape. Bubbles start at the ground, follow the team color and disappear by completion. Watch the dozer leave a growing site with no construction beam. Stop the dozer during another stroke and send it back to the paid ghost.

2. Watch a truck’s wheels, beam and delivery. Keep the striped lane visible. Verify the load shrinks under the suction head, the treasury changes once and the empty truck drives off. Train a grunt and a jeep. Check the two halves of the mold and the garage press. Demolish one factory during release and another after the unit has left. During loading, check the bed and source counters at 50/100 and 100/100. Right-click the HQ with a loaded truck selected and check the depot reminder. Destroy the only depot, check the warning and build a replacement before the truck unloads. Select HQ. Queue truck, dozer, truck. Cancel one truck and verify the first timer keeps running. Select two dozers, place a rotated factory and Shift-drag a wall. Close placement with right click. Move one away, then stop the other with H. Confirm the model and progress stay visible. Right-click the site with both selected and Shift-right-click the wall. Check that two beams appear and the queue advances. Select the unfinished wall and press Delete. Only unbuilt sections should refund. Shoot a scouted, partially built enemy depot near its future roof. Switch to its owner to check the smaller progress bar. Confirm the site and collision disappear at zero HP.
3. Use F6 in command view to deploy units. In Buildings, choose Tan and preview a Super barracks. Rotate it both ways, then click a clear site and check the exit arrow against the completed model. Try dragging a wall through a truck. No part should appear until the whole run fits. The `debugbuild` case covers all 13 cards with an empty bank, both upgrade types, occupied ground and the LAN restriction. Test group selection, formations around a prop, right-click escort, mine placement and sweeping. Trigger an attack on a truck or base and use F7 to locate it (F2 without debug mode). Check the minimap and camera frustum while orbiting and zooming.
4. Possess a grunt, try keys 0 through 9, crouch with C, go prone with Z and return with Tab. Check the uniform, weapon and ammunition. Repeat on Sarge and try both ballistic sights. E boards a nearby friendly vehicle with an open seat. Compare a ground or wall impact against the reticle. Check the turret kick from the side. Death should return control, launch the model pieces and leave one collectible pile after ten seconds.
5. Start Conquest. Try a rival panel before scouting, then after spotting its HQ. Select your army and right-click the panel while the HQ is visible. Look for the attack line. Check the elapsed clock, HQ meters, loss or victory and restart. On Hill press 8 to select a truck, M to center the view and right-click a scouted watch. Check that the cyan cargo rises to 150 E and unloading credits energy. The four gnomes should remain in place.
6. Upgrade one garage. Shift-click three barracks and two airfields. Set a rally on open ground and check five lines. Shift-click Grunt and Helicopter with sufficient funds. Expect five busy factories, three grunts and two helicopters. Right-click Helicopter to cancel one. Upgrade one barracks and check that both specialists and the upgrade are available. Ctrl-drag across nearby soldiers and factories, press Space and check the group center.
7. Build the clinic and ammo tent with T and E. Rotate the ghosts, check the roof symbols, and fire the last round of a magazine near a tent. Verify spare counts, normal reload time and the gold icon. Send an empty squad toward an attack, then demolish its nearest tent. Watch the gold route switch to another tent and the original order resume. The audio check uses the game loader to mix all effects, voices and the streaming FLAC in memory with the output device disabled.

## Local prototype media

Keep the [six runtime folders](../README.md#launch) under `assets/` or your chosen `PLASTIK_ASSET_DIR`. The following steps are for offline conversion only. Keep `assets/ripp/` separate from runtime media and out of the build. Runtime files are tracked in Git. Source archives, ROMs and extraction directories stay local. The local GOG Army Men RTS 2.0.0.2 game files were unpacked with innoextract under `assets/ripp/army_men_rts/app`. Python 3, NumPy and Pillow run the offline tools. Treat the supplied `extracted/` tree as read-only. The following Bash commands put output in a separate local directory. Review existing edits and back them up before replacing any deployed media.

```sh
root="$PWD/assets/ripp/army_men_rts"
output="$PWD/build/private-media"
mkdir -p "$output"
export PYTHONDONTWRITEBYTECODE=1
python3 tools/rts_assets.py "$root" "$output"
python3 tools/yard.py "$root" "$output"
python3 tools/infantry.py "$root" "$output"
python3 tools/effects.py "$root" "$output"
python3 tools/sounds.py "$root" "$output"
```

- `door.py` creates two posts and two sliding metal panels. Their original box geometry and the Open and Close clips use one texture from the local RTS file `base.x/objects/army/art/props/army_crate.tga`. Run `python3 tools/door.py` to regenerate `assets/models/door.glb` alone. The standard GLB has 48 triangles, four joints and one embedded PNG. CMake requires the reviewed GLB in the models folder. Keep the source archive local.
- `rts_assets.py` exports the army models including the resource depot under the historical filename `generator.glb`. The jeep combines available vehicle components, the pillbox borrows a gun barrel and the airfield uses adapted structures. The yard props `worlds/yard.x/art/tent/army_tent_base.god` and `army_tent.god` plus their matching TGA files produce `clinic.glb` and `ammo_tent.glb`. The truck, medic, sandbags, mines and four salvage shapes come from the same local material.
- The named `vehicle` subtree contains the moving assembly. After conversion run `cp "$output"/{dumdum,bulldozer,dumptruck,medic,jeep,tank,halftrack,huey}.glb assets/models/`. Movement comes from `army_dum_dum`, `army_bulldozer`, `army_dumptruck`, `army_medicjeep` and `army_minejeep`. The combat rigs use `army_tank.god`, `army_halftrack.god` and `army_chopper.god`. The fighter uses a separate spinning propeller on a static wreck conversion.
- `army_barracks_mold_upgrade.god` and `army_garagemold_upgrade1.god` supply `upgrades.glb`. Use the local `objects/army/configs` unit prerequisites as a reference. Scorch is trainable here. Both aircraft require our airfield. A Super garage unlocks helicopter orders there.
- Regenerate older buildings with `python3 tools/rts_assets.py "$root" "$output"` and stage them with `cp "$output"/{hq,hq2,hq3,airfield,radar,barracks,garage,generator,turret}.glb assets/models/` in Bash. Rebuild the game with the sibling simplegl checkout. The new files require skinned meshes, clamped one-shot clips and alpha blending for the glass and entrance shadow. The loader rejects the early three-piece airfield. Every LAN peer needs the five-piece airfield and the four-piece standalone radar so that later wrecks receive identical impulses.
- `machinery.py` exports three animated HQ variants. The flag comes from `army_hq_1.god`, the second level adds the pump and rails from `army_hq_2.god`, and the third adds the dish from `army_hq_3.god`. The airfield and standalone radar both use `army_hq_3.god`. The other clips come from `army_barracks_mold.god`, `army_garagemold.god`, `army_resource_depot.god` and `army_aa_gun.god` under the local `objects/army/art` directory. The depot is 12 m across after conversion. The bell and garage guides fit our trucks. Watch the yellow-striped exit, the waving cloth and the intake during a delivery at normal speed and at 0.2×.

For an existing pack that already contains the radar, install the three HQs, the wire post and span, the traps, the radio and airborne assets, and the two revised layouts. The old five-field rows cannot specify resource type. The terrain and reusable yard meshes can stay if they already match this revision. Test Range can use the new tracked `data/range.txt` by default. Update a private override if present.

```sh
cp "$output"/{hq,hq2,hq3,wirepost,wire,mine,gluemine,tackmine}.glb assets/models/
cp "$output"/{unit_radio,unit_paratroop,parachute,air_support}.glb assets/models/
cp "$output"/resources/{hill,hose}.txt assets/maps/
cmake --build build --parallel 8 --target plastik_army
python3 tools/check_economy.py
```

- `yard.py` reads `missions/mp/4koth.x`, `missions/mp/4hose.x`, `worlds/yard.x` and `base.x`. Both GLBs are built by default. Pass `--map hill` or `--map hose` to rebuild one. Back up any edited layouts first. Stage the reviewed maps with `cp "$output"/{hill,hose}.glb "$output"/resources/{hill,hose}.txt assets/maps/` and their shared toys with `cp "$output"/resources/*.glb assets/models/`. Older GLBs with embedded deposits need conversion. Check the [scene roots](ARCHITECTURE.md#yard-navigation-and-orders) in Blender. Hill has 20 deposits and four scenery gnomes sharing eight meshes and 19 obstacle markers. Hose has 14 deposits sharing five meshes, 34 obstacle markers, four spawn transforms and a waterline. The converter crops only the outer margin of the larger Hose terrain, raises the creek bed and fits the coil to the shallower channel. The animated weed is baked in its resting pose.
- `infantry.py` creates eleven `unit_*.glb` files with equipment and animation clips. Copy the reviewed files with `cp "$output"/{unit_*,parachute,air_support}.glb assets/models/`. The paratrooper has one idle. Other uniforms have three or four. `army_radio.god` supplies the operator and handset. `army_paratrooper.god` supplies the landing and `army_paratroop.god` supplies the fighting rig. `prop_magglass_interface.god` and `army_bomb1.god` supply the two aerial effects. Firing units also need `prefire`, `fire` and `postfire`. `army_scorch.god` supplies the Scorch unit and Sarge’s flamethrower view. The `select` clips come from the Grunt's `attention` and `sir`, Sarge's `wave` and `bark`, and Scorch's `whatwegonna` and `game`. Click an idle unit with its standard weapon, let the gesture finish, then click it again. Aim, fire, move or press Tab during a gesture to check interruption.
- `tools/infantry.py` calls `tools/melee.py` to add 26 original melee clips to the eleven local GLBs. Each pair has a contact key at 0.30 s and ends at 0.70 s. A checkout with older infantry assets needs all eleven rebuilt before launching. The exact files to stage for this change are `"$output"/unit_*.glb` in `assets/models/` and `"$output"/rts_melee_*.wav` in `assets/sound/`. Rebuild the executable to stage them in the build tree.
- Both jeeps use the same grip points relative to the seat. `driver.py` creates the additional held `driver` pose as part of the infantry conversion. It checks hand alignment within 1 cm and the canopy clearance. Run `specialists` to check that Sarge can get in and out of both vehicles while keeping his weapon. Check the sniper's leaf on foot and in the cab.
- Worker and factory effects use local Army Men RTS references from `base.x/effects/config` for timing and colors. The bulldozer smoke, truck collector and factory bubbles follow attachment locations measured in the supplied vehicle and factory rigs. The blade stroke, spreading pool and construction bubbles are procedural. The two existing blade joints use an original pose timed against the pour. `industry.cpp` generates the nozzle, bubble and beam geometry and reuses the existing smoke and flare art. No additional binary media is required.
- `effects.py` makes `ordnance.glb` from the grenade, mortar shell, adapted finned bomb, explosion meshes and effect textures. `sounds.py` selects 32 local cues and responses from `base.x` and `base.x-e`. It also layers four short impact and movement sounds from the supplied `base.x/sound/interface` clips `stat_slide`, `stat_smack`, `start_thump` and `menu_tock`. The temporary extraction is outside the source tree. The resulting WAVs are `rts_melee_swing`, `rts_melee_thud`, `rts_melee_clack` and `rts_melee_knock`.
- For explosion changes, regenerate `ordnance.glb`. The supplied `base.x/effects` files contain the spiked shell, geometric burst, fire, shock ring, crater, debris and beam textures. The timing references are `fx_dumdum.cfg`, `fx_tank_death.cfg`, `fx_barracks_death.cfg` and `fx_weapon_flame_particles.cfg`. Check a simultaneous robot and building explosion up close, then watch the smoke, scorch mark and salvage separately. Verify the jet from both cameras.
- The refill cue comes from the private Sarge’s Heroes N64 extraction. Copy `assets/ripp/extracted/sfx/sfx_019.wav` to `assets/sound/sfx_019.wav` before rebuilding. It is a mono 11,025 Hz PCM sample.
- Stage the reviewed unit and building GLBs in `assets/models/` and the `rts_*.wav` files in `assets/sound/`. The CMake asset list is authoritative. Keep `attack.flac` in `assets/music/`, the gunshot, three impacts and three hurt sounds in `assets/sound/`, and the TTF files in `assets/fonts/`. All infantry and personal weapons come from the eleven RTS models, including `unit_sarge.glb`.
- [Army Rust](https://www.dafont.com/army-rust.font) is staged as `army_rust.ttf` for the title. The controls use [Barlow Condensed SemiBold](https://github.com/jpt/barlow) from the local Google Fonts collection. Keep `Barlow-OFL.txt` alongside the TTF under the SIL Open Font License 1.1. The bundled media retains its own licensing terms. Verify permission for new third-party material. Keep game archives and raw extractions out of Git.

The `fieldworks` conversion uses the local mine and post models and the original barbed wire texture. Keep `mine.glb`, `gluemine.glb`, `tackmine.glb`, `wire.glb` and `wirepost.glb` together on all peers.

Run `radio` and `radioai` to exercise HQ production, hotkeys, possession, sight, cancellation, unit reservations, blast timing, casualties and resource conservation. The eight-player Range exercise has Gray request a magnifying glass, refund it and call five Paratroopers through the LAN host. The battle CSV records operators, paratroopers and pending or active calls per team.

## Library tests

Configure the sibling repository separately with `SIMPLEGL_BUILD_TESTS=ON` and `SIMPLEGL_BUILD_EXAMPLES=OFF`. Build it, then run `SDL_VIDEO_DRIVER=x11 xvfb-run -a ctest --test-dir /path/to/library-build --output-on-failure`. Its audio tests use an offline device. See the simplegl README for dependencies.

## Commander comparison

Add `--setbacks` to run seven controlled supply losses before each match. These tests check the replacement budget, paid rebuilding and the first actual delivery. The five levels and five seeds below run 150 controlled starts plus 25 full battles with that option. For one specific loss use `xvfb-run -a python3 tools/check_mission.py lostcolumn 4 333`. Here 4 selects Very Hard and 333 is the seed.

Run against the Release build with the same five seeds on each level. The diagnostic cutoff defaults to 40 simulated minutes. Adjust it with `--minutes`. The `remote` and `remote_energy` fields count lifetime deliveries of each kind through depots more than 50 m from home, including buildings later destroyed. `peak_outposts` counts simultaneous active forward depots. `first_outpost` and `first_remote` give the first observed forward depot and the first delivery through one in elapsed seconds. The report gives median first delivery time for teams that used a forward depot. The PLASTIK share uses the sum of forward PLASTIK deliveries divided by all PLASTIK deliveries on that difficulty. A match with multiple survivors is recorded as unresolved. Reported mean time includes only completed matches. Each match checks [both starting totals](ECONOMY.md#sources) on every tick, including energy spent. It records a sample each second.

The coverage counters sample each operating depot separately. A working post is over 75 m from home, has received at least 150 cargo units across both resources and has taken a delivery within the past minute. A ground gun is a completed tower or pillbox within 36 m. A wall means at least two intact sections within 44 m. A sentry is a combat unit with ammunition within 44 m whose order ends within 36 m, excluding assault, factory and service assignments. Combined coverage requires both a gun and a sentry at the same site. The report divides each count by the total working depot samples. Use the same difficulty, seeds, simulation cutoff and build type when comparing commanders.

The CSV column `strikers` counts the members of a wave assigned to a supply raid. These units also count toward `attackers`. The aggregate report uses `peak_strikers` to count teams that tried at least one detour. Measure the actual depot health in a replay to tell whether the attack succeeded.

The summary also records the first time each HQ level is reached, deliveries and spending by resource, active Radio Operators, support requests, Paratroopers, wire posts and spans. A support request can be pending or in flight.

The comparison counts a supply interruption when the team loses either its last truck or its last depot. A new delivery ends the interruption. An unresolved outage contributes time until the last live sample. `waves` counts starts of attack groups and `flanking` counts their outer-road starts. `regroups` and `alerts` count transitions into rally and defensive holds. These values are sampled once a second and can miss briefer events. `stranded` counts armies still waiting for a delivery at their final live sample after at least 120 seconds of interruption. `collapses` counts falls from at least ten units to five or fewer, and `rebuilt` counts subsequent returns to ten. Workers count toward these thresholds. The opening climb from four units does not count.

```sh
PLASTIK_BUILD_DIR="$PWD/build/construction-checks/release" LP_NUM_THREADS=1 \
  xvfb-run -a python3 tools/check_commanders.py --levels 0 1 2 3 4 \
  --seeds 123 333 731 2468 1979 --jobs 5 --out build/commanders.csv
```

### Lobby art

The runtime TGA files under `assets/menu/` come from the user-supplied Army Men RTS PC extraction. The backdrop, shell, lamps and three shell medallions come from `client/p/shell.x/`. The metal panel, alpha icons and panel background come from `client/p/ingame.x/`. The portrait and cursor sheets come from `base.x/interface/ingame/` and `base.x/interface/cursors/`. The command bar uses individual cursor images as order badges. The menu crops `if_background1.tga` below the original title and uses the socket and grayscale lamp from `if_interface_shell.tga` and `if_interfacealpha_shell.tga`. The [multiplayer color reference](https://armymen.com.ar/wp-content/uploads/2023/10/RTS-Colors.jpg) shows nine colors. The empty black socket indicates a selection. The tint values are tuned for this renderer. Keep the extraction workspace untracked and verify rights before redistributing media.
