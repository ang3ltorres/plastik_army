# Next session

## Start here

Team fog of war is active in Conquest. Use the sibling simplegl `main` at `711f76e` or newer. Game `029693e` uses its planar overlay and conservative range culling. The projectile regression is in `c649919` and armed mine vision in `1a544ea`. Rebuild both sides of every LAN match with protocol `0x434e5143`. Run the [focused checks](TESTING.md#focused-vision-checks) after changing target selection, map logic, AI or materials. The [vision design](ARCHITECTURE.md#team-vision) describes which queries belong in the simulation and which are display-only.

The next useful playtest is a human scouting run on Hose. Try finding a second supply route and taking a mortar crew across the creek with one spotter. Check whether players recognize hollow resource pins and understand why a lost focus becomes a move. Try the same scenario on two physical LAN machines, including one late join. Current coverage uses loopback. If adding a unit, set its sight independently of weapon reach. If adding scenery taller than the existing props, keep the pixel comparisons in `fogdraw` passing.

For camera checks, zoom all the way in on a Test Range squad, drag the middle button down, and orbit across a plateau slope. Check that the horizon stays black at all command angles, fades to light blue in direct control and clears the slope without clipping. Try Tab from both low and high angles, then reverse it halfway through the approach. Check close passes through dense buildings because the transition currently clears terrain only.

During the next large battle, check squad visibility at maximum zoom without the unit type icons. Selection brackets should remain visible at full health. For HUD regressions, switch teams with F1–F4 while both bases are building. Only the controlled team should show damage, cargo and construction bars. F5 should hide all three.

For future spawn experiments, feed generated placements into `PlaceResource` in `src/resources.cpp` before collision registration. Preserve deterministic ordering across peers and equal value per corner. The current layouts load once at match start. Changing sources mid-match would also require updating Jolt, blocked cells and truck targeting. Normal seed 123 on Test Range reached a winner at tick 132,411 with fog and armed mine vision. Compare multiple shuffled starts before changing expansion timing.

The commander work is on `feat/respond-to-fire` in Plastik Army. The sibling simplegl checkout is on `main`. Check each working tree and recent history before editing. Keep the older local simplegl branches with private fixtures off the remote. See [the current commander guide](../AI.md) and [the development log](DEVELOPMENT_LOG.md) for the Conquest changes.

1. Rebuild with GCC and Unix Makefiles. Follow [the muted test procedure](TESTING.md). Use the same [five runtime folders](../README.md#launch) on every peer. Keep the map GLBs and layouts together in `assets/maps/` and the shared toys in `assets/models/`. The map requires simplegl’s `load_gltf_scene`. Check [deferred loading](TESTING.md#check-deferred-loading) after startup changes. Run `conservation`, `gnomes`, `hose`, `blast` and `bounds` after changing either map. Repeat `bounds --map hose`. A new map must link its bases on the permanent truck grid for salvage recovery. Conquest is the only ruleset. The original four HQs determine victory and all three maps are open immediately. For long raids, run `build/mission_check battle 2 123 --csv 90 --map range` under Xvfb and compare other seeds. Check time to first HQ damage, travel and reinforcement spacing across the slopes. Use the range test to verify all four uphill deliveries and both aircraft on a high runway.
2. Play a full solo match on Normal on A Hose Too Far. Check both fords with a loaded truck, then test an infantry crossing and a shoreline build. Scout rival HQs, then use the team strip to inspect and attack them. Check the first dozer, barracks, wall, escort and forward depot. Take Sarge into a fight, return to command, toggle F11 and restart. Record the time of the first raid and whether a new player understands how to protect the supply line.
3. Profile attacks and recovery with `tools/check_commanders.py`. Use `--map hose` for the corner layout. On Hill add `--setbacks` to cover the six recovery scenarios at each difficulty. The seed sets and interpretation of income and collapse results are in the December 24 log. Track delivery gaps when a full truck loses its last depot. Check if three or more collectors converge on a nearly exhausted stain. Test a dozer isolated from HQ behind a second ring of walls.
4. Run `tools/check_mission.py all` and all five LAN exercises after gameplay changes. Use matching builds with protocol `0x434e5143`. The loopback tests include a late guest taking control of an AI team. Use Multiplayer to create or join with the same UDP port. Try the volume sliders while possessing a unit and check that Resume does not fire a shot. A second physical machine and a congested network still need testing.

## Testing large armies and outposts

Use the Linux GCC build and the [simulation procedure](TESTING.md#simulation). Run `squads`, `limits`, `full`, `fieldworks`, `garrison` and `interdict` first. They cover slot 511, selection, full-army losses, guard rotation and supply attacks. Keep the 128-slot population separate from the 64-unit command limit. Check both Q selections on a full team and confirm that an ordered truck keeps its route.

For a four-AI comparison, use Test Range on Normal. The ten paired seeds are 123, 333, 731, 2468, 1979, 117, 441, 903, 1463 and 4095. For all 24 permutations with this GCC shuffle, also use 1001, 1002, 1004, 1007, 1008, 1009, 1013, 1015, 1017, 1024, 1026, 1027, 1032 and 1039. Recheck with `starts` after changing the seed or toolchain. Report the number of working depot samples alongside staffing, gun and wall coverage. Review Hard and Very Hard seed 333 past the 40-minute mark before diagnosing a stalemate. Watch for units getting stuck between a depot ramp and its wall, and check whether the sole truck can return home when its escort is recalled.

## Counterfire and expansion

Run `crossfire`, `convoystray`, `reports`, `ambush`, `relocate`, `ridgeline`, `hulldown`, `overwatch`, `shelter`, `sandbags` and `recall` on Hill and Hose. Follow with `forwardbase`, `scrapbase`, `wallpatterns` and `guncover`. For manual balance checks, try a tank on a ridge 180–225 m out against a fresh base and then an established one. Check whether the defender still has anti-armor weapons and a clear shot. Try changing firing lanes after a wall goes up. Verify the collector can still reach the depot from either end.

The 100-game Hose sample gave Blue 46 wins and a median first forward delivery at 156 seconds. Green, Tan and Gray received theirs at 203, 224 and 215 seconds respectively. Check starting haul distances and ford access across fresh seeds before changing costs or AI rules. The association alone does not establish a cause.

## Regression notes

Run `teams`, `boarding` and `clinic` after changes to control, crews or tent timing. Use `./build/plastik_army --mute --debug` and F5 to watch AI crews. Test abandoning a loaded collector by a friendly gate and watch for a nearby Grunt taking over. Check that a player who boards first keeps the seat.

Keep the local animated models together with the game and the sibling simplegl checkout at `711f76e` or newer. Regenerate the 25 machine and scenery files and nine uniforms using the [local conversion instructions](TESTING.md) when the source art or rigs change. The private GLBs and previews are outside Git.

For animation changes run `machinery`, `motors`, `recoil`, `soldiers`, `specialists`, `exits` and `speed`. Inspect the HQ in slow motion and at normal speed. Check the instant a destroyed building separates, the end of a delivery and the transition from running to aimed fire. Give Sarge the mortar and switch back to command to see the two-handed pose. Keep the pistol and first-person views intact.

When changing the physical section count of a model, compare full battle traces with the previous build. Changing the number of random impulses can move unrelated wrecks. The 25 replay cases cover seeds 333, 123, 731, 1979 and 2468 on all five difficulties. Retest all four LAN scenarios with identical assets.

For changes to recovery routes, run `blackout`, `damageddepot`, `reserve`, `dualloss`, `lostroute`, `lostconvoy`, `lostcolumn`, `lasttruck`, `convoy`, `breach`, `rearm`, `repulse`, `breakthrough`, `siegeresponse`, `bombard`, `east`, `west`, `twocrews`, `sealedstock`, `outpost`, `salvagepost`, `salvageai`, `recovery`, `priority`, `topup`, `ramps` and `rescue`. Hard seed 333 on the pre-wall build produced a natural Blue elimination. Use the controlled test for repeatable coverage as strategy changes alter battle outcomes. Check loaded trucks with a destroyed delivery depot and another on the far flank.

Profile the first tick of the [512-slot casualty workload](PERFORMANCE.md#test-range-with-128-slots-per-team-on-27-december-2026). Separate ragdoll creation from the first Jolt solve. Three repeat runs had exactly one over-budget tick each. Keep salvage accounting and explosive impulses intact.

Start with [the Conquest benchmark](PERFORMANCE.md#conquest-on-24-december-2026) and [muted test commands](TESTING.md#cpu-and-gpu-stress-tests). Investigate the combat GPU time during bursts of explosions. Compare 240 frames with the same camera orbit. Check a 5× full match under --debug, including rapid Tab changes. Use the speed test and the four LAN cases after timing changes. Preserve fixed 60 Hz simulation and replay checksums. Skipping parked vehicle updates diverged at tick 8,576.

For commander access changes, run `encircled`, `diamond`, `blockade`, `breakout`, `shortcut`, `flanks` and `towercover`. Check Very hard deliveries at five minutes on fresh seeds and compare them with combat losses and travel time. Then test a second ring outside the first and a dozer trapped separately from its HQ. The current planner looks for one crossing between the base and the outside road. Nested enclosures and isolated outposts need separate evaluation. Compare hauler trip times after disrupting the crew halfway through construction.

The current four-piece door uses the metal crate atlas, and both projects need the matching glTF and Jolt changes. The final muted crossing is local at `build/wall-checks/door.mp4`. Use `doors`, `contacts`, `joins`, `colors` and all three LAN checks for regressions. To investigate a bad crossing, record the team, wall direction, driver type and whether a vehicle was parked in the lane.

For later vehicle work start with `driving`, `ramps`, `tower` and `siege` against a rebuilt game. Try driving a loaded truck onto the lane from both directions while a teammate dispatches a second truck. Test reversing off the deck beside a wall. Verify that a tank needs to close the final four metres under tower fire. Compare the stronger tower on the five commander seeds before adjusting costs again.

Run `workshop`, `dumdum`, `scorch` and `groups` after changing production. Watch a siege from the Half-track gun and take control of Scorch in the same squad. Check the airfield lock before, during and after a Super garage upgrade. Run `expansion`, `perimeter` and `raid` for commander changes. Use the per-minute reports from complete `battle` runs to compare collector losses, upgrade timing, attacks and eliminations. Check the latest development log for the comparison conditions.

Run `retreat` and `care` when changing medical behavior. Try pulling back a mixed group through a narrow lane. Watch the cyan routes, aircraft landing clearance and crowding during full recovery. Check whether commanders spend too long sending crews to exposed outposts while the home front is under attack.

Run `repair` for dozer changes. Defend a damaged base with two idle dozers and compare the 32 m search radius and four HP per second against sustained fire. Watch whether the AI's replacement reserve delays repairs at low income.

Run `passages` and `lane` after changing factory release, truck ownership or banking. In a manual match build a rotated depot beside an active construction site. Check delivery if a new wall closes a ramp during an existing crossing. The lane is chosen before entry. Check whether long truck queues need marked waiting spots, and compare helicopter and plane clearance on adjacent airfields.

Use `conservation`, `clumps`, `gnomes` and `medic` under Xvfb after changing the economy. Keep 42,960 plastik on Hill and Hose or 83,280 on Test Range across the whole match. The four central gnomes contribute 960 each. Verify their hats can be selected, a truck can collect from every direction and paths reopen after the final load. Keep audio and rendering independent of gameplay randomness.

Two constraints remain worth exercising. A team with no working depot, less than 60 PLASTIK and nothing refundable can lose its source of income. Full-value salvage also lets evenly matched armies keep recycling one another for a long time. Compare delivery counts and surviving armies across multiple seeds before changing either rule. Never add passive income to resolve a stalled test.

All local prototype media, captures and original extraction files stay outside Git.
