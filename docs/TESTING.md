# Linux validation

From the game checkout with the sibling simplegl tree and local assets present, run

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --parallel 8 --target plastik_army
./build/plastik_army --mute
```

The game compiles Jolt with GCC -O2 in Debug to keep character sweeps within the simulation budget. Debug symbols, checks and normal game stepping remain enabled. Use --mute during all tests. This skips the audio engine entirely. Omit it for normal play. It also works with --lan.

The helicopter needs the separate gun node. To regenerate only this local model from the private extract before building, use

```sh
python3 - <<'PYTHON'
from pathlib import Path
from tools.rts_assets import Model, export_helicopter
source = next(Path("assets/ripp/army_men_rts/extracted").rglob("army_chopper.god"))
export_helicopter(Model(source), Path("assets"))
PYTHON
```

## Silent simulation checks

The optional Python script links the existing GCC Unix Makefiles objects with a different entry point. Rebuild the game first. It uses the real renderer and game data, needs a display, and never opens an audio device.

```sh
export SDL_VIDEO_DRIVER=x11
xvfb-run -a python3 tools/check_mission.py
xvfb-run -a build/mission_check formation
xvfb-run -a build/mission_check full
xvfb-run -a build/mission_check limits
xvfb-run -a build/mission_check crew
xvfb-run -a build/mission_check sights
xvfb-run -a build/mission_check defenses
xvfb-run -a build/mission_check manual
xvfb-run -a build/mission_check camera
xvfb-run -a build/mission_check debug
xvfb-run -a build/mission_check controls
xvfb-run -a build/mission_check demolition
xvfb-run -a build/mission_check colors
xvfb-run -a build/mission_check shop
xvfb-run -a build/mission_check arsenal
xvfb-run -a build/mission_check traffic
xvfb-run -a build/mission_check destruction
xvfb-run -a build/mission_check idle
xvfb-run -a build/mission_check attack
```

The short exercise checks routes to every corner, possession, all weapon selections, continuing orders, driver seats, retraining, production, land purchase, footprint rejection, both structures, flag delivery, carrier death, time expiry, result drawing and restart. The arsenal exercise tests explosive damage, friendly exclusion, projectile arcs, fire range, all new vehicles, airborne dismount refusal, hover and orbit. Traffic tests squad passage and yielding. Controls checks HQ selection, bulldozer training and travel, delayed construction, rally orders, AI builders, cancellation and builder loss. Demolition tests Supr, enemy fire, plot release and repurchase, the generator limit, collision removal and actual mesh debris through physics freeze. It verifies five HQ components and checks that the can rises above the platform. Colors reads back the first-person and held rifle pixels for all four teams. The shop exercise checks building requirements, prices, blocked exits, permanent wrecks, driver possession and AI spending. The formation check orders 41 infantry around two books, verifies one shared field, checks arrival at each slot and exercises blocked destinations, eviction and invalidation. The full exercise measures 60 simulation steps with four full armies and renders 256 simultaneous casualties. This excludes rendering time from the live tick average. The limits exercise fills all 64 slots, verifies orders and deletion in the upper half of the selection mask, checks Sarge after a crew loss and exercises HQ elimination, flag cleanup and last-team victory.

Full runs omit frame pacing. Idle should lose. Attack issues orders every five seconds and invests in production and supply. Both log all four scores and carrier IDs, with -1 for a flag at home. Inspect results for stalemates and pacing. The scripts do not require any specific team to win.

The defenses check clicks the bulldozer menu, checks ownership, prices and completion, screens enemies with a temporary wall, and runs the firing tick and projectile contacts for each model. It also checks the number of wreck parts. The eight-player LAN scenario builds all three defense types across the four teams. Both teammates request each gun and verify exclusive control, firing and release.

The manual check exercises the three gun sights against solid targets, verifies firing intervals and checks handoff, destruction and HQ elimination. To reproduce with a mouse, double-click a completed defense, aim at a stationary building and fire with and without right mouse held. Press Tab to return and check that the defense can engage targets independently.

The sights check fires each mounted weapon at physical targets in two directions, checks the contact against the optical axis and returns to chase view. It compares the chase prediction with actual projectile contacts at 12 and 74 units and checks the tabletop seam at z = -70. The crew check also verifies that a split driver has observation optics.

The camera check covers projection round trips, wheel anchoring, both mouse button orders and flight endpoints. The controls check turns a barracks toward the map edge, verifies rejection, rotates back and confirms from an oblique view.

For manual checks, try drag and Shift selection, Ctrl+4 then 4, patrol, zoom and Home. Double click a soldier, fire, reload and return with Tab. Select the HQ, train a bulldozer, wait 12 seconds, then press 7. Use B to buy the next plot north of the northeast corner of Green territory. With the bulldozer selected, place a garage there with V. Wait for completion. Select the garage, order a tank once you have 90 PLASTIK and wait 24 seconds. Select 3 and press Tab to drive. Fire, dismount, reboard and press Tab again. In solo play, press Escape twice to pause and resume in command view and direct control. Pause again and restart with F5.

## LAN

Use matching binaries and assets on a trusted local network. Run these in separate terminals on the same PC.

```sh
./build/plastik_army --mute --lan
./build/plastik_army --mute --lan 127.0.0.1
```

For another PC replace 127.0.0.1 with the host’s LAN IPv4 address. UDP defaults to 24680. Append --port 25000 to both commands to change it. Wait for two players on the briefing card and press Enter in the host window. Switch focus between the windows. Give Tan a move order, train a Green bulldozer, take Sarge with C, fire and return with Tab. Check for matching actors and independent selections. Join a third client mid-round and disconnect it in direct control. Watch the host log for slot changes. Esc on the host ends the match.

After rebuilding, exercise eight independent processes on loopback with an ephemeral UDP port.

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
PLASTIK_TEST_CREW=1 SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_lan.py
```

This accelerated exercise covers ownership rejection, simultaneous possession requests, direct movement and firing, builders, barracks, recruitment, formation orders and elimination of the host team at tick 6,700. It runs 7,201 ticks and checks for divergence every 120 ticks. It needs a display and launches muted. Test across physical machines separately. Different physics builds or floating-point behavior can diverge. Late joins replay from tick zero, so startup cost grows with match age.

The destruction exercise kills a rifleman and destroys a tank in the same tick. It checks turret and cannon flight, ray clearance at the wreck site, landing, Jolt body release at tick 600, a fixed pose through tick 3600, half coverage at tick 3690 and deletion at tick 3780. It requires the sibling simplegl branch feat/physics-debris.

## Local prototype assets

CMake stages local GLBs and fonts from the ignored assets directory. The previous rifle is backed up locally as rifle_original.glb. Rebuild the prototype models from the private PS1 extract with Python 3 only when needed. Generate into a scratch directory first to avoid replacing hand edits.

```sh
python3 tools/arsenal.py assets/ripp/extracted/visuals build/preview
```

The M16, bazooka, grenade, flamethrower, mortar and machine gun use MW_M160, MW_BAZ0, GRENADE, MW_FLM0, MW_MRT0 and MW_MGN0 respectively. Three single-page textures come from the corresponding M16, bazooka and machine gun TEX files. The older PS1 vehicle experiments in that script are superseded. Keep the private inputs and generated GLBs out of Git.

### Army Men RTS local conversion

The private GOG 2.0.0.2 installer was unpacked with innoextract into assets/ripp/army_men_rts/app. With Python, NumPy and Pillow installed, run the following from the checkout to reproduce the exports. Skip --extract if the archives have already been decoded.

```sh
python3 tools/rts_assets.py assets/ripp/army_men_rts --extract
```

Review converted/ under that directory before copying the thirteen GLBs to assets/. Include generator.glb and the corrected hq.glb on every LAN peer. Keep the backups in original/. The local [Army Rust font](https://www.dafont.com/army-rust.font) is staged as army_rust.ttf with comic.ttf for punctuation. Check the font author's commercial terms and obtain asset rights before distribution. F11 should switch window sizes without blurry labels. During a muted game, check C and Tab, building selection, rally placement and queue progress after resizing.

The three private defense exports use army_aa_gun.god, army_guard_tower.god and army_pillbox.god from the same extract. The pillbox borrows one barrel from the AA model. Run this from the project root to update just those three assets before rebuilding.

```sh
python3 - <<'PYTHON'
from pathlib import Path
from tools.rts_assets import export_defenses
export_defenses(Path("assets/ripp/army_men_rts/extracted/base.x/objects/army/art"), Path("assets"))
PYTHON
```

The shop scenario verifies crew assignment, parked controls and firing. It compares the rendered jeep before exiting, while empty and after reboarding, and casts a ray forward from the depressed muzzle. The controls scenario checks unmanned bulldozer deployment. The crew exercise checks two-seat vehicle limits, firing authority, reassignment, shared loss and remote driving. PLASTIK_TEST_CREW runs two four-player helicopter crews and checks independent door ammunition, release and role promotion. To inspect manually, train a jeep at the garage, zoom in with Space and orbit to see the seat. Possess it, press E to dismount and Tab to inspect the empty cab. Possess the nearby soldier and press E to board again.

Use `./build/plastik_army --mute --cheats` to test F3 in command view. The debug exercise checks the disabled default, adding PLASTIK, overlapping deployments, driver assignment and camera clearance. Verify `--mute --lan --cheats` exits with status 2. Check the feet in motion, crouching, aiming and unarmed views, then approach the rim in a jeep.
