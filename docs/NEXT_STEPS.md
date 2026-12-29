# Next session

## Start here

Both repositories are on `perf/android`. The debug-signed APK is
`build/android/plastik_army.apk`. The latest signed release is
`build/android/plastik_army-release.apk` (SHA-256 prefix `fd37a01b21ec0939`).
The same signed release is in `~/Downloads/plastik_army-release.apk`.
The POCO last received the previous fullscreen fix (`3e31f3b5d12531de`).
Use the same release package and signing key for updates.
On the next phone check, compare truck beams against bright ground and check exhaust and vat bubbles at close zoom. The new effects have only been visually checked on desktop.
Use matching builds for tank and AA ballistics. Check the tank optic and chase dot against a scouted target at 90 m. Check a moving aircraft
near the 72 m boundary when testing across Android and Linux.
Singleplayer always exposes Debug. Test edited and spectator saves
through Multiplayer → Host saved game whenever the save layout changes.
The standard Android target builds the debug-signed app.
Build with `cmake --build build --target android` and keep the existing
local test key for updates. See the [Android checks](TESTING.md#android).

Keep testing on emulators unless the owner opts in to using a phone.
For HUD work, start with the muted `labels`, `touch` and `roles` cases.
On the next phone playtest, check the 400 ms order menu, close targets,
box selection and reaching Unselect with one hand. Check a depot while
a truck is unloading. The selected structure should keep its name until
the selection changes. The previous touch release was tested on emulators.
Keep Android 13 in the startup checks. The earlier fullscreen fix reached the
menu on the physical phone once after an in-place update. Test fresh
installs on disposable emulators. Avoid running old builds on this phone
because a rejected startup buffer preceded a system freeze.
The [current results](PERFORMANCE.md#android-emulator--29-december-2026)
measure emulators with host graphics. Next compare the same live sequence
on a physical device with GPU timing, thermal data and battery use. Try a
busy late fight on Doubles, an eight-army lobby and the 72-section wall
preview. Test display cutouts and tablet window changes. Check both Wi-Fi
hosting directions when a physical LAN is available. The Linux guest
used a local UDP relay to account for emulator NAT in the virtual test.
See the [USB update command](../README.md#play-on-android).

For the browser target, use these same checkouts and follow [the browser checks](TESTING.md#webassembly). Rebuild with `cmake --build build --target wasm`. Repeat `tools/check_web.cjs` after changing loading, input, saves, rendering or networking. The local runs used Chrome with software WebGL 2 and a loopback relay. Next test two physical machines on a trusted LAN with hardware rendering, high-DPI scaling and mouse capture, then compare frame pacing on Test Range. Include a slow connection in the side-by-side check of the desktop and browser loading screens. Use `?mute` for game tests.

On a physical LAN, test the team marker in mixed resolutions on a slope and while flying. Check that the commander can mark with Ctrl+G if the desktop intercepts Alt-click. Check the soldier’s turn cue and confirm the opposing team sees no marker.

Use the matching game branch and simplegl `83fa5f0` or newer. Run `savebrowser`, `snapshot` and `tools/check_resume.py` in the [testing guide](TESTING.md#lan). Verify the host file picker, roster changes, new launch and host quick save across two physical machines. Try a busy eight-army Doubles save with an old player driving and a guest assigned to another army. Compare the same saved state across peers. A fresh physics solver can settle debris slightly differently from the original uninterrupted battle.

For HUD work, see the [testing guide](TESTING.md). Verify the right-side map, construction portraits and command tray on physical high-DPI displays. Software-rendered checks cover 4:3, 3:2 and 16:9.

Test protocol `0x434e5167` across two Linux machines on a real LAN. Loopback and software rendering are covered. Repeat the `roles` checks with real latency, including a commander taking over a moving vehicle, then two soldiers dying close together. Watch camera continuity and input during the transfers. Repeat the second-seat soldier walk across F11 on a hardware display with foreground and background host windows. Compare with the lanmotion test. Check the IP shown on hosts with VPNs, confirm the loading wait on slower clients and try switching command before Start. Re-run the [LAN suite](TESTING.md#lan) after changes. Check the eighth seat on Doubles and Take the 8-Train as well as the older four-army saves.

Start with the [worker route checks](TESTING.md#worker-routes). The south Hill check uses the intact robot, the real opening depot and a reconstructed sandbag enclosure. The west Hill depot in the earlier screenshot fixture is at its former location after the nearby toy has been collected. On a fresh match the west and east depots move forward to clear their toys. Use a new match or a quick save from the matching rules build. Older checkpoints require their original executable.

Run `hairpin` for the Blue wall corner and `pedestrians` for infantry contact. The latter needs simplegl commit `b61dff9` or later. Run `truckqueue`, `passing`, `junction` and `narrowcolumn` for moving traffic. The first checks three trucks collecting one robot with one depot. Follow up at the creek on Hose with player-driven vehicles crossing an AI column. Log time spent waiting and keep the friendly yield orders separate from physical contact with enemy vehicles. Keep chassis and team access masks distinct when changing navigation.

Read the [field command report](SHIFT_REPORT.md) for the earlier controls and paired results. Print the [one-page card](COMMAND_CARD.html) for a new player.

Prioritize a Test Range comparison of losses en route against losses after contact. Start with the [siege seeds](DEVELOPMENT_LOG.md#2026-12-28--siege-crews-and-assault-objectives) and record escort size, mortar ammo and the time from reaching 65 m to the first HQ hit. Check whether an arriving wave can still see the target. Keep the 25-minute test cutoff separate from match rules. Wide flanks, chasing reserves and an extra mortar failed to increase finishes on those seeds.

Use matching revisions of Plastik Army and simplegl. The current game requires simplegl `83fa5f0` or newer. Check status, recent history, the project instructions and the last [development log](DEVELOPMENT_LOG.md) entries in both working trees. Use Git LFS for binary media. Run `git lfs pull` before building a checkout that contains asset pointers. Keep the offline extraction tree and the old fixture branches private.

1. Follow [the muted GCC build instructions](TESTING.md) and use the [updated runtime models and maps](TESTING.md#local-prototype-media). Use the eleven infantry GLBs with 26 melee clips and the four new `rts_melee_*.wav` files along with the three HQ variants and typed layouts. `python3 tools/check_economy.py` compares the compiled game to the private PC configuration. Check the [order and price guide](ECONOMY.md) before changing balance.
2. On Hose try a solo match on Normal. Start with a bulldozer, finish a barracks, upgrade HQ, build a garage and upgrade HQ again. Scout both fords. Watch a truck switch between an energy lamp and a water gun mid-load. Compare the ramp choice with and without a wall. Test the visibility of last-known resource pins when the scout leaves.
3. Hire a Radio Operator. Prepare a drop in command view, aim from first person, and check the landing on a busy shoreline. Repeat with a narrow target in partial fog. Use Ctrl+L to protect a remote depot, then try to infiltrate beside the tower. Review the range of the 200 P / 150 E radar at HQ 2. Test energy income and troop survival with and without coverage.
4. Re-run the [full mission checks](TESTING.md#simulation) and the [five LAN exercises and save transfer](TESTING.md#lan) on matching builds with protocol `0x434e5167`. The current tests use software rendering and ENet loopback. Check on two real machines, including a late join with a pending drop, simultaneous refunds on an upgraded factory, one disconnect and a replayed takeover of an AI team.
5. Compare commanders with `tools/check_commanders.py`. Use `--map hose` for creek crossings. Use Hill with `--setbacks` for seven recovery scenarios per difficulty. Record both cargo totals, tech levels and support use as well as the outcome. The nine final trial matches give a small sample. On Test Range try more seeds and track whether supporting a drop delays reinforcements on long supply routes.

Try [Boot camp](GAME_DESIGN.md#boot-camp) with a first-time player. Check how quickly they locate HQ, rotate the barracks entrance and understand Q switching from selection to follow in first person. Try letting them find the minimap hint without prompting.

Try [field orders](GAME_DESIGN.md#leading-from-the-field) from a helicopter door on two PCs. Compare a driver's observation dot with the gunner's sight. Use Alt+1 to recall the starting pair and Q to call them over, then verify F rejects a mark in fog and H preserves a truck's assignment.

Test [rally flags](GAME_DESIGN.md#rally-flags) with a friend on LAN. Have one player drive a jeep and the other set both factories to reinforce that jeep. Try it across the creek with mixed air and ground production. Check leader loss and keep an eye on crowding at the bridges.

Run [savequeue](TESTING.md#solo-saves) for the exact tick between barracks and tower construction. Next try a damaged first structure and a second builder joining just before the handoff. Compare the completion tick, both balances and the final checksum in a disposable profile. Use a matched rules build. Re-run the solo restore and LAN checks when changing the command format.

For [field kits](TESTING.md#field-kits), visit the first two frontiers at 1:30 and 2:45. Try claiming a kit beside an opponent and issuing a group order from the minimap. Compare the timer in direct control and command view.

For close combat, try a dry Grunt trapped in wire with a friendly ammo tent outside. Watch it reach a post, open a path and resume the original order. Then take Sarge with **C** and use **V** while reloading and while backing away. Compare the two animations on each kit. Run `stepin`, `layers`, `cutwire`, `meleerigs`, `meleesfx` and `scorch` for changes to reach, timing or audio. Keep automated checks muted. Ask a playtester to judge the body thud, barrier timbre and volume against gunfire during normal play. Playtest near a moving enemy before changing the 1.55 m hit distance.

Run the [vision checks](TESTING.md#focused-vision-checks) after changing targets, maps, AI or materials. The [vision design](ARCHITECTURE.md#team-vision) distinguishes simulation queries from display-only checks. A new unit needs its own sight range independent of its weapon reach. Confirm the terrain returns to black after withdrawing a scout.

For camera checks, zoom all the way in on a Test Range squad, drag the middle button down, and orbit across a plateau slope. Check that the horizon stays black at all command angles, fades to light blue in direct control and clears the slope without clipping. Try Tab from both low and high angles, then reverse it halfway through the approach. Check close passes through dense buildings because the transition currently clears terrain only.

During the next large battle, check squad visibility at maximum zoom without the unit type icons. Selection brackets should remain visible at full health. For HUD regressions, switch teams with F1–F4 while both bases are building. Only the controlled team should show damage, cargo and construction bars. F5 should hide all three.

For future spawn experiments, feed generated placements into `PlaceResource` in `src/resources.cpp` before collision registration. Preserve deterministic ordering across peers and equal value per corner. The current layouts load once at match start. Changing sources mid-match would also require updating Jolt, blocked cells and truck targeting. Normal seed 123 on Test Range reached a winner at tick 132,411 with fog and armed mine vision. Compare multiple shuffled starts before changing expansion timing.

## Testing large armies and outposts

Use the Linux GCC build and the [simulation procedure](TESTING.md#simulation). Run `squads`, `limits`, `full`, `fieldworks`, `garrison` and `interdict` first. They cover slot 511, selection, full-army losses, guard rotation and supply attacks. Keep the 128-slot population separate from the 64-unit command limit. Check both Q selections on a full team and confirm that an ordered truck keeps its route.

For a four-AI comparison, use Test Range on Normal. The ten paired seeds are 123, 333, 731, 2468, 1979, 117, 441, 903, 1463 and 4095. For all 24 permutations with this GCC shuffle, also use 1001, 1002, 1004, 1007, 1008, 1009, 1013, 1015, 1017, 1024, 1026, 1027, 1032 and 1039. Recheck with `starts` after changing the seed or toolchain. Report the number of working depot samples alongside staffing, gun and wall coverage. Review Hard and Very Hard seed 333 past the 40-minute mark before diagnosing a stalemate. Watch for units getting stuck between a depot ramp and its wall, and check whether the sole truck can return home when its escort is recalled.

## Counterfire and expansion

Run `crossfire`, `convoystray`, `reports`, `ambush`, `relocate`, `ridgeline`, `hulldown`, `overwatch`, `shelter`, `sandbags` and `recall` on Hill and Hose. Follow with `forwardbase`, `scrapbase`, `energybase`, `wallpatterns` and `guncover`. For manual balance checks, try a tank on a ridge 90–95 m out against a fresh base and then an established one. Check whether the defender still has anti-armor weapons and a clear shot. Try changing firing lanes after a wall goes up. Verify the collector can still reach the depot from either end.

A historical 100-game Hose sample with the previous economy gave Blue 46 wins and a median first forward delivery at 156 seconds. Green, Tan and Gray received theirs at 203, 224 and 215 seconds respectively. Check starting haul distances and ford access across fresh seeds before changing costs or AI rules. The association alone does not establish a cause.

## Regression notes

Run `teams`, `boarding` and `clinic` after changes to control, crews or tent timing. Use `./build/plastik_army --mute` and F5 to watch AI crews. Test abandoning a loaded collector by a friendly gate and watch for a nearby Grunt taking over. Check that a player who boards first keeps the seat.

Regenerate machinery and uniforms with the [local conversion instructions](TESTING.md#local-prototype-media) when the source art or rigs change. Update the tracked runtime GLBs and keep the generated previews in the build tree.

For animation changes run `machinery`, `motors`, `recoil`, `soldiers`, `specialists`, `exits` and `speed`. Inspect the HQ in slow motion and at normal speed. Check the instant a destroyed building separates, the end of a delivery and the transition from running to aimed fire. Give Sarge the mortar and switch back to command to see the two-handed pose. Keep the pistol and first-person views intact.

When changing the physical section count of a model, compare full battle traces with the previous build. Changing the number of random impulses can move unrelated wrecks. The 25 replay cases cover seeds 333, 123, 731, 1979 and 2468 on all five difficulties. Retest all four LAN scenarios with identical assets.

For changes to recovery routes, run `blackout`, `damageddepot`, `reserve`, `dualloss`, `lostroute`, `lostconvoy`, `lostcolumn`, `lasttruck`, `convoy`, `breach`, `rearm`, `repulse`, `breakthrough`, `siegeresponse`, `bombard`, `east`, `west`, `twocrews`, `sealedstock`, `outpost`, `salvagepost`, `salvageai`, `recovery`, `priority`, `topup`, `ramps` and `rescue`. Hard seed 333 on the pre-wall build produced a natural Blue elimination. Use the controlled test for repeatable coverage as strategy changes alter battle outcomes. Check loaded trucks with a destroyed delivery depot and another on the far flank.

Profile the first tick of the [512-slot casualty workload](PERFORMANCE.md#test-range-with-128-slots-per-team-on-27-december-2026). Separate ragdoll creation from the first Jolt solve. Three repeat runs had exactly one over-budget tick each. Keep salvage accounting and explosive impulses intact.

Start with [the Conquest benchmark](PERFORMANCE.md#conquest-on-24-december-2026) and [muted test commands](TESTING.md#cpu-and-gpu-stress-tests). Investigate the combat GPU time during bursts of explosions. Compare 240 frames with the same camera orbit. Check a 5× full solo match, including rapid Tab changes. Use the speed test and all five LAN cases after timing changes. Preserve fixed 60 Hz simulation and replay checksums. Skipping parked vehicle updates diverged at tick 8,576.

For commander access changes, run `encircled`, `diamond`, `blockade`, `breakout`, `shortcut`, `flanks` and `towercover`. Check Very hard deliveries at five minutes on fresh seeds and compare them with combat losses and travel time. Then test a second ring outside the first and a dozer trapped separately from its HQ. The current planner looks for one crossing between the base and the outside road. Nested enclosures and isolated outposts need separate evaluation. Compare hauler trip times after disrupting the crew halfway through construction.

The current four-piece door uses the metal crate atlas, and both projects need the matching glTF and Jolt changes. The final muted crossing is local at `build/wall-checks/door.mp4`. Use `doors`, `contacts`, `joins`, `colors` and all five LAN checks for regressions. To investigate a bad crossing, record the team, wall direction, driver type and whether a vehicle was parked in the lane.

For later vehicle work start with `driving`, `ramps`, `tower` and `siege` against a rebuilt game. Try driving a loaded truck onto the lane from both directions while a teammate dispatches a second truck. Test reversing off the deck beside a wall. Verify that a tank needs to close the final four metres under tower fire. Compare the stronger tower on the five commander seeds before adjusting costs again.

Run `workshop`, `dumdum`, `scorch` and `groups` after changing production. Watch a siege from the Half-track gun and take control of Scorch in the same squad. Check the airfield lock before, during and after a Super garage upgrade. Run `expansion`, `perimeter` and `raid` for commander changes. Use the per-minute reports from complete `battle` runs to compare collector losses, upgrade timing, attacks and eliminations. Check the latest development log for the comparison conditions.

Run `retreat` and `care` when changing medical behavior. Try pulling back a mixed group through a narrow lane. Watch the cyan routes, aircraft landing clearance and crowding during full recovery. Check whether commanders spend too long sending crews to exposed outposts while the home front is under attack.

Run `repair` for dozer changes. Defend a damaged base with two idle dozers and compare the 32 m search radius and four HP per second against sustained fire. Watch whether the AI's replacement reserve delays repairs at low income.

Run `passages` and `lane` after changing factory release, truck ownership or banking. In a manual match build a rotated depot beside an active construction site. Check delivery if a new wall closes a ramp during an existing crossing. The lane is chosen before entry. Check whether long truck queues need marked waiting spots, and compare helicopter and plane clearance on adjacent airfields.

After changing the economy run `conservation`, `clumps`, `gnomes`, `energy`, `progression`, `melt`, `selloff`, `radiobudget` and `medic`. Preserve the full PLASTIK / energy totals, including spent energy. Hill has 54,600 / 19,200, Hose has 46,600 / 37,200 and Test Range has 96,600 / 36,000. The four gnomes on Hill stay solid after the watches are collected. Keep audio and rendering independent of gameplay randomness.

A team that loses every depot needs at least 500 PLASTIK for a new one, plus 200 for a missing dozer and 150 for a missing truck. Check paid reservations and spare structures before diagnosing a dead end. Salvage can sustain a long match. Compare deliveries and surviving armies across several seeds before changing recovery or income rules.

All local prototype media, captures and original extraction files stay outside Git.
