# Development log

## 2026-12-22

Both master trees started clean at game d30fbe5 and simplegl 2e49c01. Built and launched the baseline under Xvfb. The existing map has narrow disconnected vehicle routes and fixed patrols. Chose a compact new arena with shared collision and visual geometry to support actual squad maneuvers.

### Local asset provenance

User-supplied prototype files under ignored assets include the animated Sarge model, tank, rifle, barrel, map, Comic Sans, soundtrack and effects. Treat all as uncleared for redistribution. The supplied Sarge's Heroes PS1 BIN contains 588 MDL, 715 TEX and 41 TIM files. Extracted native files locally and decoded indexed TIMs. The supplied army_men.z64 has 0x1640 byte records starting at 0x1d45d0. Decoding a 256-entry RGBA5551 palette followed by 72x72 CI8 indices yielded level maps. Local outputs and source offsets are in assets/ripp/extracted/visuals and sources.txt. These are reference material only. No ROM data is included in Git. Native MDL files have not been converted to renderable meshes.
Built a flat 160 by 110 tray with book and eraser cover. The Jolt smoke test reached all three goals from 24 starts on the navigation grid and checked floor contact after five seconds.

The first no-input simulation ended at 362 seconds. Raised the goal from 1050 to 1740, retained the 12-minute timeout and moved destroyed tanks back to HQ after 24 seconds. A split attack ran for 720 simulated seconds. First X11 playthrough under Xvfb verified orders to three lanes, casting, tank control, infantry control and pause. The overview needs larger infantry symbols and better contrast.

A two-lane assault lost 697 to 1123. Added a generator bonus to shorten replacement waits and set Tan's production ceiling to ten. The scripted three-group run won 873 to 766 after 720 seconds. Idle Green lost 0 to 1740 after 592 seconds. Enlarged infantry symbols, added damage and press feedback, and moved the command audio listener toward the playing surface. Verified three consecutive live runs with pause and F5 using X11 input, including dismount and re-entry.

Test launches now use --mute and tools/sim.cpp verifies no music or voice pools. Two restarts in the same muted process succeeded. Added ruler ticks and lane paint to one static render mesh and reduced 72 individual ring segments to three mesh draws. Rebuilt with GCC, ran the short simulation, inspected command and first-person screenshots under Xvfb, and confirmed a muted local LAN join displayed 2/8 with the original map. Xvfb reported DRI3 unavailable. Graphical validation used software rendering. Automated results are not a human assessment of difficulty.

## Friendly traffic

Reproduced two riflemen stuck at x = -59.5 for eight seconds against the stationary Green hull. Added short sidesteps for idle unselected infantry and crewed tanks. The muted traffic regression verifies passage to all three formation slots, return to guard, selected-unit protection, infantry yielding and cancellation by new orders. Also reproduced the five-unit diagonal order with SDL input under Xvfb and confirmed the soldiers passed the hull. The short mission suite passed.

## Ragdolls and wrecks

Added terrain-only Jolt assemblies to simplegl and separate game effects for soldier and tank deaths. Inspected the launch, landing and frozen poses in muted Xvfb runs. Upside-down turrets exposed an open underside, so detached wreck meshes render two-sided. A 720-second simulated battle finished with 572 knockouts and a Green victory, 862 to 779. The final destruction, traffic, short mission, core physics and GLES mesh tests passed. Cosmetic debris is simulated locally on each peer.

Soldier ragdolls now render two-sided through motion, freeze and fade. Live soldiers retain backface culling. The muted destruction test passed after rebuilding.

## Four Flags

Branched feat/four-flags from 81bea63 with both working trees clean. Left simplegl unchanged. Replaced the two-team press mission with four corner flags on a 320 × 220 desk, a stable 48-slot roster, 16 vehicles, and a 16 × 11 land grid. Added guarded placement, generators and field depots. Reused the skirmish flag model and the existing character, kinematic and debris APIs.

Initial 10-point simulations ended after 255 and 317 seconds. Raised the target to 30 with a 12-minute time limit. Two full runs reached 720 seconds. In Green, Tan, Blue, Gray order, idle finished 0/28/15/17 and scripted attacks finished 9/16/19/12. These runs preceded the last plane steering and depot changes.

Converted local single-page PS1 textures and polygon data with tools/arsenal.py. Both M16 variants use MW_M160. See TESTING.md for provenance. All nine generated models matched their local source and staged copies byte for byte. The earlier rifle is backed up in the ignored assets directory. No ROMs or derived assets were added to Git.

Muted Xvfb runs showed missing lowercase HUD glyphs and aircraft geometry intruding into the camera. Expanded the glyph set and hid the local aircraft mesh in its gun view. Retested both aircraft, terrain placement, the textured rifle, held semi versus automatic fire, crew changes and restart. The short mission, arsenal, traffic and destruction exercises passed. No playtest used an audio device.

The next 720-second scripted attack with circling planes ended 13/18/14/16 before depots were added. Verified depot purchase on a newly claimed plot with SDL input. The jeep gun intersected its operator camera, so the local jeep is hidden in direct view as well. A repeat drive confirmed clear sights. The result tests exercise a timed tie, a Gray win and Green delivering the decisive flag.

## Motor pool

Added V for immediate purchases on owned land, with four additional crews per team. A muted Xvfb input run bought a plane for 100 PLASTIK, entered it with Tab and reached 12 m altitude. An initial footprint test rejected a helicopter near the rim because it applied clearance twice. Parking now samples terrain elevation at its edges and keeps the vehicle grid check at the center.

The muted shop, mission, arsenal, traffic and destruction checks passed. The shop test advances spending to an eligible AI wave and checks independent infantry production while buying all four vehicle types. Full match pacing with the new economy remains unmeasured.

## Slower Four Flags and production buildings

Game changes only. Replaced immediate placement with independent paid queues at the barracks, garage and airfield. Each army starts with two riflemen, Sarge, one generator and one barracks. Reduced mission sprint, steering speed and AI fire rate. Added a 45-second opening period and longer casualty recovery. Green Sarge responds to player orders and direct control. Added coverage for idle loadout preservation, exit congestion and simultaneous repairs.

### Local asset provenance

The supplied Army Men RTS 2.0.0.2 GOG installer yielded 881 GOD files and 1,273 TGA files under assets/ripp/army_men_rts/extracted. The private exports use army_tank, army_minejeep with the halftrack gunner, army_chopper, army_barracks_mold and army_garagemold. The plane was reconstructed from resource_planewreckage, mirroring surviving parts and animating the propeller. The original obj_army_chopper.cfg requires garage1 with garage2. No separate airfield model was identified. The new airfield uses the garage platform and army_hq_3 tower with an H marking.

Army Rust was downloaded from the author's DaFont listing. Its letter and digit atlas follows the framebuffer height. A small Comic subset supplies missing punctuation. Font and decoded assets remain outside Git.

### Verification

GCC Unix Makefiles build passed. Muted Xvfb runs verified the production panels, garage and helipad at close zoom, possession, and F11 from 960×640 to 1920×1080 and back. Mission, controls, shop, arsenal, traffic and destruction checks passed. The controls check queues a rifleman, jeep and plane concurrently, deselects the building and verifies separate rally orders. The shop check includes AI investment and sequential recovery on an occupied pad.

Two unpaced 720-second simulations after the production split, before the final repair and idle captain adjustments, ended with Green/Tan/Blue/Gray scores of 0/2/4/6 for idle and 1/0/4/1 for the infantry attack. Neither reached eight early. These runs measure pace, not competitive balance.

## HQ, construction and destructible bases

Replaced the starting barracks with an HQ and raised opening funds to 400 PLASTIK. Each team has Sarge, two riflemen and a generator. Converted army_hq_1 and army_bulldozer from the private RTS extract. The dozer uses the hull, arms and blade as three separate vehicle parts. Each force can operate two alongside its four combat vehicles.

Production now depends on standing facilities. Both AI and human commanders must send an unarmed bulldozer to a reachable work position. Cancelled jobs and interrupted production queues return their reserved funds. The four-generator cap includes the starting generator. The last building on a plot releases its owner on destruction. The flag remains a mission objective when HQ falls.

The first demolition prototype used generic chunks. Replaced them with original textured triangles weighted to independent rigid sections. Generator, depot and helipad details share the same component transforms during ordinary drawing and at the instant of destruction. Verified by zooming in on the HQ in a muted Xvfb run and pressing Supr. The textured roof lettering and panels separated and fell independently. The game also showed green and red previews, bulldozer delivery, selection and building progress.

All eight short checks passed. The colors check reads back actual GLES output for all four team tints. The demolition scenario covers a live AI firing on a generator, bazooka damage, plot release and multiple debris assemblies through the ten-second freeze. A test placement exactly on the plot boundary was sensitive to floating-point rounding. The scripted builders now aim a unit inside the border.

The updated idle simulation ended after 423 seconds at 0/3/2/8. The scripted attack lasted 689 seconds at 4/2/4/8. Gray won both. The active run reached the intended 10–20 minute window. More runs are needed to assess balance.

## 2026-12-22 · Four Flags LAN and vehicle routes

Ground vehicles used to turn in place at each cardinal grid waypoint. They now trace an unobstructed segment to the goal or to a visible bend in the existing distance field. The bulldozer travels at 11.2 units per second, up from 7.28. The controls scenario exercises a 36-unit diagonal in under four seconds, a detour around a book and an actual construction order.

Retired the old skirmish loop, glTF terrain loader, barrel actors, bot logic, separate crew protocol and 40-actor snapshots. Moved the local map_002.glb and its Blender source outside the project to ~/plastik_army_legacy_backup. No proprietary assets were committed. The existing simplegl ENet transport was sufficient.

Four Flags uses host-ordered inputs and fixed simulation ticks. Each team has up to two commanders. Local selections become masks on commands. A team can give orders while its other commander drives or fires. AI handles unoccupied factions. A late join replays the seed and ordered history with historical sounds muted.

The first eight-process exercise exposed a mouse capture stall when several windows tried to possess at once. Moving SDL capture out of simulation and into focused frame handling resolved it. Eight muted processes then passed 7,201 ticks including competing requests for the same captain, firing, ownership checks, construction and production. A separate rendered X11 run put Green and Tan side by side. Green queued a bulldozer, Tan ordered infantry and fired as Sarge, and Blue joined at tick 836 and disconnected at tick 1086. Loopback testing leaves cross-machine determinism and network jitter unverified.

The GCC build and all eight short simulation and rendering checks passed. The CLI rejects --skirmish. The full idle simulation ended at 419 seconds with Green/Tan/Blue/Gray scores of 0/2/1/8. The scripted attack reached the 720-second limit at 3/3/3/7. Gray won both runs.

## Solo pause and generator study

Escape resumes a paused solo game. Enter still resumes and F5 resets. The muted GCC simulation exercised the SDL event queue. An X11 run verified the updated prompt and returning to command and first-person play. LAN exit behavior is unchanged.

Compared the existing generator against two local Army Men RTS models through BuildingModel::Draw. The 544-triangle army_resource_depot.god with all rigid groups and original textures fits 4 × 4.43 × 3.94 units after centering X/Z, grounding Y and uniformly scaling by 0.164285. The standing 9V battery looks like a pickup. The private comparison is under assets/ripp/army_men_rts/generator_preview. No runtime model changed.

## Generator replacement and HQ destruction

Converted army_resource_depot.god into the live generator.glb and verified it matches the private preview. The existing footprint and economy remain unchanged. Removed the old rotor and its timing parameters. Bumped the LAN protocol because the debris count affects the shared simulation. Keep both converted models local.

Inspected connected components of army_hq_1.god. The can shell, end caps and inset door stay together. The platform, mast and two panels each have separate Jolt bodies. The hollow can tips away with a small randomized roll. Fixed the HQ material offset that hid the landing ramp. Rebuilt with GCC and ran muted mission, controls, demolition and eight-process LAN checks. Rendered the generator placement ghost, finished model, generator debris and HQ before and during separation. The final demolition test checks dimensions and relative launch heights.

## 2026-12-22 • Perspective command view

Added combined mouse steering, anchored zoom, orbit, perspective picking and reversible possession flights. Building footprints snap to owned cells with rotated exits. The simulation enforces placement for solo, AI and LAN. Updated simplegl to draw projected highlights. GCC build, nine muted checks and eight LAN peers through tick 7201 passed. Inspected X11 captures of steering, flight, zoomed grids and rejected exits.

## 2026-12-22 • Barracks destruction

Reproduced floating shards from centroid cuts in a muted rendered fixture. Grouped complete connected shells of barracks_mold into seven Jolt bodies at load time and rotated local impulses for both HQ and barracks. Captured the intact building, launch and landing. The four-orientation regression checks initial pose agreement, component dimensions, slab and stack height, and lateral separation before freezing. All nine short checks passed.

## 2026-12-22 • Team paint

The plane had baked green paint. Neutralized textures during upload across vehicles, weapons and buildings and removed the vehicle tint offset. Inspected side-by-side renders of all four armies on planes, helicopters, HQs and barracks. The simplegl mesh tests and nine muted checks passed. Extended colors to check infantry, all vehicle types and all buildings under white light and reran it successfully.

## 2026-12-22 • Jeep crew

Removed the fixed 336-face half-track gunner from the local jeep conversion. Replaced the opaque windshield with rails, added cushions, steering wheel and gun pedestal, and reduced the jeep scale by 16 percent after checking side views. Saved the previous mesh privately as original/jeep_with_gunner.glb. All ten converted files reproduced byte for byte. Updated LAN protocol to 0x464c4704 for the revised shot origin and collision bounds.

Verified occupied and empty renders, dismount, reboarding, barrel clearance and factory crew assignments. Nine muted checks passed, the muted executable launched and eight LAN slots passed 7201 ticks.

## 2026-12-23 • Possession views and solo cheats

Added the opt-in F3 deployment panel, animated local body, weapon-space arms and a collision-aware third-person camera for all five vehicles. Captured the muted game in X11 while spawning a jeep, driving, dismounting, aiming, crouching, going prone and looking down. Moved elbows away from the sights and raised the chase ray above the tank turret after a clearance test caught a self-hit. All ten short checks, simplegl mesh tests and eight LAN peers through tick 7201 passed.

## 2026-12-23 — Shared vehicle crews

Added two-seat combat vehicles, two additional helicopter door positions and automatic handoff between active players. The bulldozer alone has zero seats and bypasses crew assignment. Added the host's --coop layout so the first four players can share one helicopter. Retained the default four-team rotation.

Rebuilt with GCC. All eleven short muted checks passed. Eight local LAN processes passed 7,201 ticks in the default layout and 1,081 ticks with two full helicopter crews. Inspected rendered driver, gunner and both door views under Xvfb. Physical LAN disconnects during flight still need a manual check.

## 2026-12-23 — 64 units and HQ elimination

Replaced the infantry, vehicle and builder quotas with one 64-slot budget per team. Queues reserve slots across all facilities. Vacancies can be trained into again. The only automatic return is Sarge on foot after 30 seconds with a surviving HQ. HQ loss releases territory, cancels production, retires the flag and destroys remaining assets. Eliminated LAN players can still watch the match. The last surviving HQ wins. Bumped the protocol to 0x464c4706 for full-team orders and updated the replay checksum to distinguish slot 255 from an unclaimed flag.

GCC Debug passed all 13 short exercises under Xvfb with audio disabled. Release also passed full, limits and demolition. A 60-step test with all 256 infantry averaged about 5 ms per simulation tick in Release and 56 ms in Debug on this machine. The timing excludes rendering. The exercise also drew the scene and 256 simultaneous ragdolls. This is a stationary formation test. It does not estimate frame rate in combat. Reviewed the Sarge countdown, OUT marker and spectator HUD in rendered frames.

The idle run ended at 229 seconds with the loss of Green HQ. In the scripted attack, Gray scored its eighth flag at 453 seconds. Investigate the short sessions with human defenders before changing balance. The eight-process default loopback scenario now demolishes Green HQ at tick 6,700 and checks that play continues through tick 7,201. An accelerated helicopter run missed its second-shot checkpoint. Increased the test host delay for that fixture from 3 to 16 ms per four simulation steps and added command history diagnostics. Two subsequent eight-process crew runs passed 1,081 ticks each. The game clock is unchanged.

## 2026-12-23 — Large formation orders

Reproduced the two-sided 41-soldier order around the books. Distinct formation goals triggered 41 full grid floods. A full cache purged all routes. Debug Jolt also exceeded the 16.7 ms tick budget during movement. Shared approaches now split at cover and release soldiers to their individual goals on clear ground. Searches for blocked destinations stop locally. Each grid recycles a cold field and reuses queue storage. The game enables -O2 for Jolt in Debug. Updated LAN protocol to 0x464c4707 because steering changed.

Compared the first 12 ticks after the same center order in a muted Xvfb fixture. In Debug, peak Mission::Tick fell from 11.98 to 1.86 ms, average entity and physics time from 18.01 to 1.54 ms, and new fields from 41 to one. A separate order over a book fell from 16.67 to 0.13 ms to issue. Release peak Mission::Tick for the center order fell from 3.01 to 0.44 ms. Software drawing was about 43 ms with or without movement. These CPU timings do not measure physical GPU frame rates.

All 14 short exercises passed in Debug and Release, including all 41 units arriving. The Release traffic fixture initially skipped its tank purchase because the linker command redefined NDEBUG after the harness enabled assertions. Filtered that flag and reran the suite. Both eight-process loopback modes passed at 7,201 and 1,081 ticks.

## 2026-12-23 — Vehicle optics and helicopter gun

Adapted a fixed side gun from the supplied RTS helicopter into a wider central chin mount. The local GLB now has a fourth node. Regeneration produced the same bytes as the staged asset. Both rotors still spin separately. Mounted sights share the firing pose and use the 2× overlay. A close tracer obscured the dot in sustained fire, so vehicle tracers within four units of the eye are hidden. Updated simplegl to d9990c1 for shooter exclusions and bumped the LAN protocol to 0x464c4708.

Passed the simplegl physics exercise, 15 muted Debug game checks, Release sights, crew, shop and arsenal, and both eight-slot loopback checks. Verified eight physical impacts across four vehicles. Xvfb captures showed the gun turning and a simulated mouse press firing six rounds before release restored chase view. Physical GPU and separate-machine latency remain untested.

## 2026-12-23 — Chase reticle alignment

The chase HUD stopped tracing at 50 units and missed infantry. Shared the projectile trace and weapon range with the marker. Removed edge clamping that could place the cross over an unrelated target. A plane test aimed at z = -70 exposed a ray slipping through the planks and hitting the underside. Jolt now uses one slab. LAN protocol advanced to 0x464c4709 for the collision change.

Muted Xvfb tests fired all four vehicles at the desktop and opposing barracks. At 960 × 640 the old helicopter marker was 13.1 pixels below the ground contact and 8.6 below the barracks contact. Projected heights now match the measured contacts to 0.001 logical pixels in those fixtures. Inspected rendered frames. All 15 Debug checks, four Release checks and both eight-slot loopback tests passed. Building collisions remain boxes. Door weapons with spread or gravity show the initial firing line.

## 2026-12-23 — Three automatic defenses

Converted local Army Men RTS gun, tower and pillbox geometry with tools/rts_assets.py. Removed the seated AA operator and helpers, adjusted the support height and tower barrel, and replaced the pillbox muzzle marker with a scaled barrel. The three indexed exports have 322, 267 and 176 triangles respectively. Re-exports matched the build assets byte for byte. Inspected all three models from overhead and at a low angle. The bulldozer menu now has two rows to fit the additional buttons.

Added construction, placement and selection rings, team tint, target acquisition, projectile lead, cover checks and destruction from the current gun pose. Changed the LAN protocol to 0x464c470a for the updated structure IDs. A LAN test initially tried to build in the path of a departing squad. After the squad cleared the site, all four teams finished construction. Both eight-player loopback modes passed, along with all 16 short Debug checks and five targeted Release checks. Tests ran muted under Xvfb. Balance against human players and physical GPU performance remain unmeasured.

## 2026-12-23 — Direct defense control

Friendly AA guns, guard towers and pillboxes now accept Tab, the Possess button or double-click. A fixed first-person view and 2× optic share the manual firing axis. The AI yields until release and keeps the same firing cooldown. Ownership is exclusive and replicated through protocol 0x464c470b. Manual targeting can engage air and ground without assigning an infantry unit.

A muted Xvfb run used mouse events to enter the tower, aim, zoom, fire and return to command. The manual exercise checked impact alignment and cooldown for all three defenses, automatic handoff, ownership rejection and building and HQ destruction. All 17 Debug checks, six targeted Release checks and both eight-slot loopback runs passed. The LAN fixture contested each mount from two clients. Disconnect during manual operation on separate PCs remains untested.

## 2026-12-23 — Backyard terrain

Converted the supplied four-player `missions/mp/4koth.x` terrain block, material rotations, foliage, landmark transforms, fences and 20 resource placements using `tools/yard.py`. The converter keeps the original grid, softens the wooden ramps for the capsule controller and levels the four deployment aprons. Converted media remains local. The old tabletop was removed. Game assets are staged by CMake.

Added triangle-exact sampling and ray queries to simplegl. Checked the indexed mesh, reverse and grazing rays and the existing mesh rendering tests. In the muted game, all eight routes from the four vehicle exits to the summit were unreachable while gated and open after fence removal. Manually simulated holding W for a tank from (8,84) up the south ramp, dismounted on the summit and verified five projection round trips. Checked three 1280×800 renders under Xvfb. The host reports software EGL under Xvfb.

## Hauling, salvage and moving parts

Replaced periodic payouts and combat bonuses with delivered loads. One crewed truck per faction starts on automatic collection. HQ can train more. The former generator model now functions as the resource depot it represents. A parked, possessed truck can collect and deliver, and returning to command resumes hauling. The field clinic retains the old healing function. Depot transfers display a tipping bucket and a moving stream. Buildings rise from team-colored pools.

Tested the new simplegl material offset with a repeating checker and verified the next draw resets the offset. Converted jeep and dump truck wheels are four rigid joints in one mesh per vehicle. Travel is signed. Tank and bulldozer belts use UV scrolling. Captured the truck, jeep, load, construction pool and beam in the renderer. A 140-second four-way economic test exposed a range mismatch at corners. After matching the interaction tolerance to the vehicle grid, all sides delivered 600–680 plastik without receiving passive credit. A separate test created a casualty and jeep wreck, verified active physics through tick 299, frozen poses at 300, persistence past the old timeout, then collected both and delivered exactly 30 plastik.

### Native infantry and specialist production

The local converter reads eight weighted GOD soldier rigs, rebuilds their hierarchy and samples sparse animation tracks for simplegl. The animated GLB loader now optionally retains textured material batches. The normal barracks trains grunts, grenadiers and mine sweepers. An upgrade in the same queue unlocks bazooka men, machine gunners, snipers and mortar men. Roles survive possession, death and slot reuse. The first person sleeves and alternate weapons retain the original custom rig. The ten-body ragdoll drives the individual uniforms without adding physics bodies.

Rendered the standing, moving, firing and fallen lineups in muted Xvfb. Verified the upgrade cost, roster limits, role weapons, possession transfers and analytical grenade and mortar trajectories at 21 and 49 units. Mine detection still calls for hazards in the yard. Keep the generated GLBs local.

### Recoil and terrain contact

A local six-axis Jolt spring now receives the impulse at the firing point. Tanks have a sliding barrel, jeeps and helicopters have lighter kick, and heavy incoming rounds can rock the target. Idle and settled vehicles release their spring bodies. The four terrain samples orient each ground vehicle on slopes. Physics hulls, sights and the barrel share the same transform. Verified six firing angles across the tank, jeep and helicopter, exact muzzle positions, stable navigation centers and sleep within 150 ticks. Drove up the south ramp, dismounted and rechecked terrain projection.

### Drag-to-build defenses

Converted the local straight sandbag prop. Select an idle bulldozer, press L and drag a row or column on owned ground. A single click honors the R rotation. The preview shows all cells and their total cost. The server reserves the row, then the dozer builds one section at a time from a reachable side. H refunds the unfinished portion. Verified eight sections costing 96 PLASTIK via SDL events, refused an occupied run, breached the wall and canceled the next order after one section. The test also confirmed that demolishing a plot's last wall returns the plot to neutral.

### Commander baseline

Replaced timed purchases and tabletop coordinates with a per-side economy report, rebuilding priorities, construction search, specialist and vehicle production, home reserves and assaults. The five host-selectable levels share the human economy. Left/right or the briefing buttons choose the level. Played a full 20-minute simulation per level at seed 123. At gate opening Normal had 16–20 units per side and all four teams had a garage, upgraded barracks and airfield. Found late-match issues with trucks trying to reach isolated depot approaches and the last reserves being spent too soon. These are the next tuning targets.

### Salvage follows the latest five-second melt rule

Four converted resource blob meshes replace long-lived poses. After exactly 300 ticks the original ragdoll, vehicle or structure releases its bodies. Nearby deposits within 5.5 units on the same level can absorb the material, preserving the older position and ID for incoming trucks. A deposit costs 24 bytes here versus 704 bytes per earlier frozen pose. Twenty soldiers merged into one 240 PLASTIK pool. A barracks added 15 while a driver was assigned, and all 255 were collected and delivered. Empty deposits are removed. Building debris now contributes a quarter of construction cost when hauled.

### Routes and supply recovery

A truck using the nearest face of a destination could reject an entire depot or stay on a stale route after a building changed. Evaluate reachable cells around the target with a shared field from the truck, remember the navigation revision, and use HQ if the preferred depot is unavailable. The commanders protect funds for another truck. The Normal seed 123 green team rose from 28 trips in the first run to 71 in the next. Four reruns through the time limit or a win completed. Infantry now follow longer clear segments and ease into turns at the simulation rate. Rechecked manual movement, deliveries, walls, salvage and hill capture.

## 2026-12-23 — King of the Hill

Started on game branch `feat/hill-salvage` and library branch `feat/terrain-and-salvage`. The earlier tray and Four Flags entries above are historical. The current mission uses the local 4koth terrain, surface tile rotations, props, four starts, resource objects, gates and original five-minute preparation and four-minute summit defense rule. The yard is 400 by 400 world units. The only ongoing income comes from unloading a dump truck. Every side gets a crewed truck in addition to Sarge, two Grunts, the primary HQ, depot and 400 PLASTIK.

Converted the original infantry rigs, role weapons, fire cycles and idle gestures. First-person meshes use the same skin data with camera-relative elbow and shoulder anchors. Reviewed ten loadouts at hip, aim and recoil in the muted renderer. A simplegl test verifies derived meshes can still sample shared textures after the source mesh is released. Tested Jolt suspension at zero and 90 degrees on the tank, jeep and helicopter. A cannon's rendered muzzle and physical ray agree throughout recoil.

The demolition and salvage test combined 20 casualties and a barracks in one 255-PLASTIK pile. Drivers can finish a pickup as new wrecks are added. Only the first five seconds retain a physics rig. Rendered and checked a rocket impact at tick 24 from the side and overhead. Smoke, flashes and waves are depth tested. The radio and soundscape test mixed 43 clear, filtered and radio voices offline without opening a playback device.

Ran five full four-way matches at seed 123. Adding truck retreat, contested-source escorts and regrouping increased the number of factions still fielding a truck at the finish from 14 to 18 out of 20. Very Easy and Easy ran to the tiebreaker. Normal, Hard and Very Hard finished at 826, 958 and 978 seconds respectively. These are observations on one seed. Local eight-process tests passed 7,201 standard ticks and 1,081 shared helicopter ticks.

### Mines, minimap and large matches

Jeep drivers can plant a 15 PLASTIK mine with X, including from command mode. The two-second fuse, disarming, allied crossings, manual driving and splash are covered by the mines scenario. A fixed north-up tactical map shares the real yard geometry through one offscreen pass. It supports drag, camera zoom, enemy targeting, rally and collection orders. F4 hides it. The minimap case exercises real input coordinates and draws a frame.

Release measurements here used GCC and muted Xvfb fixtures. A 128-entry cache of 201 × 201 route fields dropped from 19.73 to 9.86 MiB per grid. Over 806 destinations, the median of three samples fell from 817 to 229 microseconds per infantry field and 617 to 178 for vehicles. The routes test compares complete fields against a reference flood before and after gate opening.

Jolt's virtual character checks were recalculating the bounds of every other registered capsule, including parked units. simplegl now caches those bounds and passes nearby candidates to Jolt in the same order. An early version differed at frame 198 in a 256-character test. Including movement validation padding in the sweep fixed that and the oblique case is in the library regression tests. All 53,760 poses matched, as did 2,100 further randomized ticks. Four full teams went from 6.70 to 2.57 ms per simulation tick in one Release comparison. Five seed 1979 matches before and after both optimizations had identical team scores, deliveries, production counts and durations. Three ended by a full hold and two by timeout. These measurements exclude rendering.

### Ballistic sights and support

The grenade and mortar sight samples the same trajectory and swept contact routines as live shots. Tested cover, invalid throws, ammo spent, flight duration and world impact. A medic jeep from the local RTS set now repairs the most damaged visible friendly in reach. It uses the same steering, crew, damage and possession rules as other vehicles. Right-clicking a friend assigns an escort that follows moving trucks or armor. Verified a moving escort, occluded and enemy cases, structure repairs and direct control.

### Economy and AI experiments

With a previous commander profile Green won all four sampled Normal matches. Added low-supply spending, medic deployment for established armies and caution before replacing a last truck at an overrun HQ. Ran 15 full matches across Normal, Hard and Very hard with seeds 123, 333, 731, 2468 and 1979. On that revision 54 of 60 armies still had an active truck at the finish. The five Normal winners included three different sides. These are small regression samples, not balance guarantees.

### Long-match costs, controls and library integration

- Measured 500,000 alternating terrain and platform rays per trial in Release. After 2,502 historical handles, the median fell from about 975 ns to 315 ns on this machine. Jolt slots now resolve stable handles directly and deduplicate movement submissions. Added 1,024 platform create/move/remove cycles with old ray exclusions.
- Destroyed vehicle actors are released independently from their five-second wrecks. Firing platforms supply stable box handles to projectiles. Verified a shell continues moving after its source leaves both entity views.
- The queue UI shows copy marks and progress. Right click refunds the newest matching item. Duplicate orders, head removal, upgrade refund, invalid codes and host/client queue agreement were checked. Eight peers finished 7,201 ticks. The new command changes the protocol to 0x4b4f540a.
- Focus orders follow moving enemies in formation and stop with a clear shot. Tested a moving enemy stepping into and out of range and casualty invalidation. Seed 123 finished by timeout on Very easy and Easy and by full hold on Normal, Hard and Very hard.
- Rebuilt 58 files in a separate directory from the supplied RTS material and compared them byte for byte to local game inputs. All matched. The complete library build exposed a missing matrix link for physics-only clients. Moved terrain and matrices into the shared core for configurations using either feature. Standalone Release CTest passed five tests with rendering and two with 3D disabled.

### Final hill validation, December 23

- All 32 scenarios passed in Debug, Release and a GCC ASan/UBSan run of the game and harness with prebuilt dependencies and leak detection disabled. Fixed a stale pointer in the jeep destruction test.
- Reproduced a helicopter taking off at tick 8 when an approaching passenger requested lane clearance. Excluded aircraft from that behavior. Eight loopback peers completed the crew and team checks at 1,081 and 7,201 ticks respectively.
- The five Normal matches ended by full summit holds. Seeds 123, 333, 731, 1979 and 2468 took 1,110, 835, 851, 639 and 886 seconds respectively. All four teams won at least once. The 256-unit Release simulation took 2.67 ms per tick without rendering.
- Checked fullscreen restart, possession, aiming, pause and effects with muted audio under Xvfb and Openbox. Compared contested construction at tick 19,036 before and after showing only one rising HQ. Rebuilt both configurations and reran ten targeted scenarios after that visual change.
- All 61 regenerated local RTS files matched the game inputs byte for byte. Captures and logs stay local in build/hill-validation-2026-12-23. Physical LAN, hardware GPU frame rates, speaker playback and human balance still need playtesting.

## 2026-12-23 — Shared construction sites

Construction used to live on the assigned bulldozer. A move or casualty erased its ghost and refunded the order. The mission now reserves each foundation once and stores progress in fixed ticks. Workers can leave, resume and share it. Shift queues buildings, wall lines and existing sites. Delete on a selected site refunds the unfinished work. AI commanders can reassign paid sites to replacements. The LAN protocol is now `0x4b4f540b`.

The new builders scenario measured 90 work ticks over 45 simulation ticks with two dozers, 30 more over 30 with one, and no change during a 60-tick pause. Both resumed at zero available plastik. A queued wall test found that the departing dozer could block its own reservation. Selected dozers can now leave the footprint and every hull is checked again before completion. Also verified another crew finishing a queued job, duplicate orders, plot loss, interrupted wall refunds, loss of a dozer and a rival's paused hill claim.

All 33 muted scenarios passed in GCC Debug and Release under Xvfb. Inspected captures of numbered jobs, the two construction beams, a paused site and the finished buildings. A Normal four-AI match at seed 123 ended with Green holding the hill at 912 seconds. The eight-process LAN tests passed 7,201 and 1,081 ticks on loopback, including a teammate taking over a paused site and rejection of enemy cancellation. Logs and captures remain local in `build/construction-checks/`. No simplegl changes were required.

## 2026-12-23 — Infantry equipment and possession

The renderer used a second soldier mesh when the selected weapon differed from a role’s starting equipment. Possession transferred the changed weapon back to the AI, so releasing a unit changed its appearance. Only Sarge can now switch weapons. All other infantry keep their assigned equipment, even in helicopter doors. LAN protocol `0x4b4f540c` includes the weapon in the state checksum.

Removed the old game mesh, separate weapon loading, unused conversion script and rig-specific animation code. The current RTS uniforms supply the body, equipment, driver and ragdoll meshes. The first pose check exposed distorted legs on wide stances. Seated and low poses now use the proportions of each uniform. These poses are approximations. Sarge’s alternate guns follow his right wrist and do not yet have authored support-hand grips.

All 33 muted scenarios passed in GCC Debug and Release under Xvfb. Fixed-camera portraits of each of the seven regular roles matched pixel for pixel before and after trying all ten slots during possession. Sarge switched to the bazooka and kept it after release. Both eight-process Release LAN runs passed on loopback at 7,201 and 1,081 ticks. Inspected the front and side pose renders and the live muted game with keyboard input for grunt and Sarge. Local captures and logs are in `build/loadout-checks/`. No simplegl changes or new media required.

## 2026-12-23 — Destructible construction sites

The first work tick creates the finished building’s Jolt box and blocks routes. Unstarted orders are still reservations. Damage undoes exactly the corresponding share of construction, even when paused. A lethal hit destroys only the active section without a refund. Buildings keep the same target and collider through completion. Services wait for completion. Rival hill projects share a single target belonging to the visible leader. The LAN protocol is now `0x4b4f540d`.

The new foundations scenario fired across the future roof of a depot, checked friendly fire and ordered an enemy to attack. The 50% depot had 18 of 36 HP. One rifle hit and six splash damage left 11 HP. Rebuilding took 334 ticks including the original remaining 240. Also checked collider removal, queue advancement, a lost wall section and the lead changing at the summit. Adjusted the shared builder test to look for a completed wall because a later-starting depot can now enter the building list before the wall finishes.

All 34 scenarios passed with muted GCC Debug and Release builds under Xvfb. The two eight-process loopback exercises passed 7,201 and 1,081 ticks. The first included deterministic damage to four unfinished barracks. A Normal four-AI game at seed 123 ended at 677 seconds with Green holding the hill for 240 seconds. Inspected the HUD and destruction captures at 18, 6 and 0 HP. Logs and images stay local in `build/site-checks/`. No simplegl changes were required.

## 2026-12-23 — Clearing occupied building sites

Reproduced the tight garage placement beside the barracks and airfield. The old checks rejected mobile occupants and reserved extra land for factory exits. Placement now reserves the building cells. Assigned dozers wait for a clear footprint before the first pour. Friendly units take temporary detours. Enemy, possessed and driverless blockers stay under their existing control. A factory can use an alternate pad if another structure covers its usual exit. LAN protocol advanced to `0x4b4f540e`.

The muted clearance scenario placed a west-facing garage over Sarge, a grunt and a jeep. They moved outside before the first tick of progress. The neighboring airfield deployed a helicopter from another pad. Checked enemy and player control, waiting in the queue, stopping a dozer and resuming by right-click with three dozers selected while a fourth moved aside. Inspected the preview, waiting HUD and completed layout under Xvfb. Local captures and logs are in `build/clearance-checks/`.

All 35 muted scenarios passed in GCC Debug and Release. Repeated builders and clearance in both builds after extending the mouse input checks. Both eight-process loopback runs passed for 7,201 and 1,081 ticks. The four-AI Normal match at seed 123 reached the 1,200 second limit with Gray holding the hill for 230 seconds. No simplegl changes.

## 2026-12-23 — Independent factories

Recreated the Green layout at x = −10, z = 150 with a garage and barracks on the north edge. Even after clearing the nearby toy, adding the first barracks turned a valid preview red. Removed the one-per-type rule from completed and pending factories. Placement now uses each resource's horizontal collision bounds and reports the specific reason for rejected clicks. Production, upgrades, cancellation and rallies belong to the selected building. Protocol `0x4b4f540f` identifies each by its building index.

All 36 muted scenarios passed in GCC Debug and Release under Xvfb. Checked the green preview, two completed barracks, parallel deliveries, separate upgrades, refunds and stale commands after replacement. Captures and logs are in `build/repeat-checks/`. Both eight-process LAN runs passed on loopback, including one teammate training troops at a second barracks built by the other. A Normal four-AI game at seed 123 ended at 774 seconds with Green holding the summit for 240 seconds.

## 2026-12-23 — Building capacity and accessible exits

Removed the remaining four-depot plot limit, 16-section wall drag limit and five-order queue limit. Wall validation uses the full width of the map. Factories share the 64-unit roster reservation rule. The summit remains the single King of the Hill objective. Existing occupied cells, owned land, terrain and plastik costs still apply. LAN protocol advanced to `0x4b4f5410`.

Exit selection checks all four sides, the strip of ground from the building to the pad, nearby units and the route to the rally point. An early run deployed a jeep on a bank at x = 40, z = 120 beside a parked tank, changing its sight elevation and seat rendering. Preferring level pads moved the jeep to x = 20, z = 120 and restored the existing aim and rendering checks. Slopes remain available when necessary. A sealed building keeps its order and retries once per second. Sarge also tries an HQ exit if construction covers his return point.

The new exits scenario queued nine grunts inside a walled base and removed only the western wall. One grunt left through the opening and eight remained queued. A sealed garage delivered one tank through the reopened rear at no extra cost. The same scenario verified a blocked Sarge spawn and a paid 20-cell wall. Demolition coverage includes five depots on one plot. Captures and logs stay in `build/exit-checks/`.

All 37 muted scenarios passed in GCC Debug and Release under Xvfb. Both eight-process Release LAN exercises passed on loopback at 7,201 and 1,081 ticks. The Normal seed 123 four-AI game ended at 1,048 seconds with Blue completing the 240-second hold. No simplegl changes.

## 2026-12-23 — Mixed factory groups

Added Shift-click and box selection for completed production buildings. A combined panel lists the unit types and upgrades available across the group. It reports total orders, work in progress and counts per card. A click chooses the shortest queue in seconds. Shift-click orders one per eligible site while funds and slots last. Right-click refunds one matching order on a card or assigns a shared rally on the field or minimap. Demolition still requires an individual building selection.

The new groups exercise selected three barracks and two airfields through SDL events. Three rapid grunt orders and a helicopter batch filled all five lines. We checked an unselected HQ, both rally inputs, cancellations, upgrades, loss of a selected site, targets across multiple ID masks, partial spending and a full 15-card panel. Review caught Space framing the sum of building coordinates. The camera now uses the mean and the exercise verifies that position. Local 960×640 captures and logs are in `build/group-checks/`.

All 38 muted scenarios passed in GCC Debug and Release under Xvfb. After the camera correction the full Release run and the Debug groups, controls, camera, factories and minimap checks passed again. Both eight-process Release LAN exercises passed on loopback at 7,201 and 1,081 ticks. The longer run includes a teammate changing two barracks and HQ to a shared rally and submitting rapid training and cancellation orders. Peers need protocol `0x4b4f5411`. No simplegl changes.

## 2026-12-23 — Tents and autonomous rearming

Converted the two yard tents from the private RTS assets. The 105-triangle clinic replaces the block model. The 54-triangle ammo shelter fits one cell and costs 35 plastik. Team-tinted canvas, white crosses and brass roof markings distinguish the buildings. The tags, rings and completed models were checked at 960 × 640. A fresh converter run reproduced both staged tent models byte for byte.

Removed the global resupply command, shortcut, cooldown, HUD prompt, team-wide heal and AI purchase. All difficulties can build supply tents. When weapons run dry, ground units use shared searches for the nearest reachable service area and aircraft return by horizontal distance. The plane's usual 14 m orbit exceeded the 11 m service radius, so it tightens to 8.5 m on the trip. A squad refill plays one nearby positional cue from the local N64 sample. The ammo and clinic pulse rates are independent. Local evidence is in `build/tent-checks/`.

The clinic test now checks the tick before and on a five-second boundary. The builder tests cover the 13-card menu. A LAN fixture initially placed one runner at y = 0 below the northern bank at x = 26 and z = −90. Sampling the terrain at spawn let both runners complete the exercise. All 40 muted scenarios passed in GCC Debug and Release under Xvfb. The two eight-process Release loopback runs passed at 7,201 and 1,081 ticks with protocol `0x4b4f5413`. Audio was mixed offline. The Normal seed 123 four-AI match produced four ammo tents by 240 seconds and recorded 38 starts of resupply trips. It reached the 1,200-second limit with Tan's 79-second hold ahead. These figures cover one seed. No simplegl changes.

## 2026-12-23 — Open construction grid

Removed area purchases, starting territories, the B shortcut, territory shading, AI expansion spending and the LAN purchase command. Every team can reserve any available footprint for the building price. Demolition frees the building's cells while nearby projects retain their paid reservations. A placement guide follows the snapped ghost and the full length of a wall drag. The central 4 × 4 cells stay clear for the hill HQ. Closed fences block overlapping foundations until the gates open.

All 41 muted scenarios passed in GCC Debug and Release under Xvfb. The new grid scenario verifies placement outside the original base with exactly 60 plastik, denial of a competing reservation and reuse after demolition. Checked a rendered 960 × 640 placement and the view after demolition. Both eight-process Release loopback exercises passed at 7,201 and 1,081 ticks with protocol `0x4b4f5414`. In the Normal seed 123 four-AI match, Green completed its 240-second hold at 888 seconds. Local logs and captures are under `build/grid-checks/`. No simplegl changes.

## 2026-12-23 — Bulldozers continue nearby construction

After successful completion, each dozer follows its explicit queue and then searches for friendly projects within eight cells (32 m). It tries the nearest first, using project IDs to settle ties, and can join an active crew. Idle dozers do no periodic searches. Cancellation, destruction and Hold never trigger an automatic search. A wall line remains one job until the last section.

All 42 muted mission scenarios passed under Xvfb in GCC Debug and Release. The new autobuild exercise checks queued orders, paused and unstarted sites, team and range limits, cancellation and destruction. The builders case now checks that a second crew joins a depot from a distinct work position. A separate local fixture blocked all approaches to the closest site and the worker picked the next reachable one. Both eight-process loopback runs passed on protocol `0x4b4f5415`, including an unqueued Green wall completed after the barracks. The Normal seed 123 AI match again ended at 888 seconds with Green holding the hill. Evidence is under `build/assist-checks/`.

## 2026-12-23 — Short collection trips, depot deliveries and truck spills

A partially loaded truck searches for safe pickups within six cells. The 24 m limit applies both to the object edge and the route to the loading bay. A direct delivery order overrides the detour. Only completed friendly depots accept cargo. Loaded trucks wait and retry if the last available depot is lost. AI teams with trucks prioritize rebuilding or resuming a depot. Keep 60 plastik for a replacement or plan for a queue or site refund.

The first test placed a third pile 24.57 m from the stopped truck. It correctly returned with 24 plastik. Moving the pile two metres closer produced a single 40-plastik delivery and four left for a second trip. In the depot replacement test, a truck released from direct control recovered an additional 25 from the nearby toy before parking. The test checks the full 40 until delivery resumes. The existing wreck formula preserves all cargo plus 15 for the chassis. A new test destroyed a full truck, recovered all 55 in two trips, then checked that a 7-plastik load and its chassis merged with a 12-plastik pile for 34.

All 45 muted mission scenarios passed under Xvfb in GCC Debug and Release. Both eight-process Release loopback exercises passed with protocol `0x4b4f5416`. The crew exercise now checks a 12 plus 28 pickup on each team. Verified the depot-loss notice and loaded truck status at 960 × 640. On Normal seed 123, Green finished a four-minute hold at 572 seconds. This is one seed. Local evidence is in `build/haul-checks/`.

## 2026-12-23 — Worker order lines

Selected dump trucks show the active resource or salvage pile and then the receiving depot. Bulldozers point at their current construction section. The vehicle still drives to its separate approach position. Drawing lines under the resource labels keeps the remaining plastik readable. This HUD change leaves simulation and LAN commands unchanged.

Eight focused GCC Debug checks and all 46 Release scenarios passed muted under Xvfb. The lines exercise right-clicked the large robot, checked the target before movement and during loading, orbited, verified the depot destination and issued a regular move. Inspected the 960 × 640 driving and loading captures under `build/line-checks/`.

## 2026-12-23 — Gradual extraction and 100-plastik trucks

Raised the truck bed capacity to 100 and kept the original full-load rate of 10 plastik per second. Each six-tick transfer deducts one unit from the source and adds one to the bed. The load display, stock marker and bed model reflect the transfer. Interrupted extraction preserves collected units. Unloading still takes 100 ticks.

All 47 muted scenarios passed in GCC Debug and Release under Xvfb. The new extraction case covers exact tick boundaries, an interruption and two trucks sharing 17 units. At 50 and 100 cargo the robot showed 550 and 500 remaining in the rendered checks. A destroyed full truck left 115 recoverable plastik. A second truck destroyed during loading retained seven units in its wreck. Both eight-process LAN tests passed on protocol `0x4b4f5417`. The Normal seed 123 AI match ended in a Green win after 712 seconds. Local evidence is in `build/extraction-checks/`.

## 2026-12-23 — Collect from the closest source to the depot

Automatic trucks rank safe, reachable sources by distance from the unloading depot to the edge of each object or the origin of a stain. The old score penalized a one-plastik pile by 54.45 m and added 24 m for each other truck heading there. Both penalties are gone. A truck uses the requested depot or the nearest reachable friendly one. The short detour limit still applies to partial loads. Direct orders and manual collection retain priority.

The new priority case collected a one-plastik stain near the depot ahead of 500 plastik under the truck. It also exercised a forward depot, explicit commands and recovery after its loss. Eight focused Debug cases, all 48 Release cases and both eight-process loopback exercises passed muted under Xvfb with protocol `0x4b4f5418`. Normal seed 123 ended at 761 seconds with a Green win. Logs are under `build/priority-checks/`.

## 2026-12-23 — Conserve plastik across the battlefield

The loaded yard contains 10,080 plastik in 20 objects. Four teams start with 1,600 in their banks and 1,040 in buildings, vehicles and soldiers. The previous salvage discounts, free repairs, disappearing mines and faction teardown changed that supply. Wrecks now retain their full price plus cargo. Drivers are included in the vehicle price. Sarge drops nothing.

A two-dozer depot test recycled 240 plastik from 144 one-HP hits. Exhausting the bank stopped both dozers. A truck recovered a full load and construction resumed. The test also verified partial cancellation, four Sarge respawns and elimination with a damaged foundation, a paid jeep passenger, cargo, a mine and queued production. A muted Xvfb capture showed separate green clumps around a damaged depot.

GCC Debug and Release passed all 49 muted scenarios. Rechecked conservation, foundations and mines in both builds after adding more assertions. Both eight-process loopback exercises passed at 7,201 and 1,081 ticks with protocol `0x4b4f5419`. The 30 AI matches covered difficulties 0–4 with seeds 123, 333, 731, 2468 and 1979 on each plus one extra per difficulty (100, 223, 346, 469 and 592 respectively). Normal attack and idle used seed 123. Across all 32 complete matches the independent recount stayed at 12,720 through 2,206,612 fixed ticks. These tests check the supply. They cannot guarantee that a truck can reach every pile or that full recovery is balanced in human play.

## 2026-12-23 — Flying plastik and unit-only medic jeeps

Building hits now launch one to three spinning pieces. Each follows gravity, rebounds once and settles into the existing deposit system. The 144-hit depot replay again spent 240 plastik and returned 240 to the ground. A finished depot hit for 9 HP threw 15 plastik, leaving 45 in its wreck when destroyed during flight.

The first full simulations showed the total rising when medic jeeps healed a damaged building. The final rule limits medic service to friendly infantry and vehicles. Commanders no longer dispatch medics to damaged structures. A jeep near a damaged HQ left all seven missing HP unchanged both autonomously and under player control. The AI then chose a living escort target. Bulldozer work on unfinished sites still consumes replacement material.

The final GCC Debug and Release builds each passed 50 muted scenarios under Xvfb. Both eight-client loopback checks passed at 7,201 and 1,081 ticks with protocol `0x4b4f541a`. Fifteen complete AI matches across all five difficulties conserved 12,720 plastik for 1,013,960 ticks. Seeds were 123 and 333 on every difficulty plus one each of 100, 223, 346, 469 and 592 in increasing difficulty order. A local Release timing of 500 bursts of 128 pieces averaged 6.93 microseconds per tick for stepping and settlement over 32,907 ticks. That measurement excludes rendering and launch. The normal-speed replay and profiling harness stay in ignored build directories.

## 2026-12-23 — Remove airborne clump shadows

Removed the per-frame terrain sample and shadow mesh for each flying clump. The muted depot replay at tick 558 had eight airborne pieces. Instrumenting DrawContext::DrawMesh showed 66 calls before and 58 after. Both runs had 50 calls and identical rendered frames after settlement at tick 1200. Debug and Release rebuilt successfully. Release passed the clumps and conservation cases. The replay still returned 240 plastik after 144 hits.

## 2026-12-23 — Working molds and drive-through depots

Game commit `6a86e8b` uses the local building models' named parts, motion keys and entry and exit markers. The barracks releases a live infantryman between two hinged mold halves. A garage press rises above a departing vehicle. The 3 × 3 depot takes one truck across its platform at a time. All sides start with the depot to the same relative side of HQ to leave both ramps clear. The scripted movement and machinery share a 60 Hz clock. A unit caught inside a collapsing building dies through the existing casualty system. A truck that has already unloaded leaves only its own salvage value.

Rendered checks exposed a support moving with the pump and a sealed rally route in the capture setup. Separated the stationary arms, used clear rally routes and checked the new capture. The private 14-second muted 30 fps preview is in `build/dock/factory-floor.mp4` on this workstation. It skips queue times and plays the actual exit, delivery and collapse ticks at normal speed. The animation curves were fitted to the converted meshes. No new media went into Git.

GCC Debug and Release built successfully. All 52 muted mission cases passed in Release. The new `passages` case recovers 112 plastik from a truck carrying 67 when the depot falls one tick before payment. The `lane` case recovers 45 after payment, releases its human pilot and checks a walled-off, rotated depot with one ramp reopened. Both cases also passed in Debug. Separate Xvfb displays keep focus changes in other test windows from pausing the SDL controls case. Both eight-client LAN runs passed at 7,201 and 1,081 ticks with protocol `0x4b4f541b`. The last five AI runs used seeds 568, 691, 814, 937 and 1060 across the five difficulty levels. Each ran 72,000 ticks and conserved 12,720 plastik throughout.

## 2026-12-23 — Paid Auto-Repair

Game commit `cbc2947` enables Auto-Repair on new bulldozers. Idle crews share the existing construction approach search and work on finished friendly structures within eight cells. F and the Repair card set the selected crew's mode. A mixed selection switches on together. The AI keeps enough plastik for a replacement truck or, after losing its last depot, a new depot. The controller can still assign the crew to build. Protocol `0x4b4f541c` carries the toggle.

The two-dozer test restored 9 HP on a depot for exactly 15 plastik. A bank containing 1 could not buy the next 2-plastik step. Refilling the bank resumed the job. Checked integer costs across the building types and recounted the whole map each tick during the exercise. Inspected the HUD, order lines and both beams under Xvfb. All 53 muted Release cases, five focused Debug cases and both eight-client LAN exercises passed. Five instrumented AI battles on seeds 777, 900, 1023, 1146 and 1269 recorded net HP gains on completed buildings at every difficulty. Each match preserved 12,720 plastik throughout.

## 2026-12-23 — Medical retreats and commander support

Game commit `d625266` adds clinic detours for autonomous infantry and vehicles. Below 20% or on the final HP, the unit looks for a reachable clinic, stays until full health and resumes orders. The last-point rule covers the three-, four- and five-HP infantry classes while preserving existing damage and healing values. Aircraft land. Direct control still belongs to the player. Shared tent searches cache inaccessible and missing destinations. The LAN protocol is `0x4b4f541d`.

Game commit `9e36c4a` makes every difficulty respond to wounded troops, favors wounded escort targets for medics and sends idle construction vehicles beyond local repair range. The new care scenario exercised each commander's clinic purchase with 90 plastik, then watched the patient recover and the same dozer restore a distant HQ and depot for 30 plastik.

All 55 muted Release scenarios and seven focused Debug cases passed. A rendered check showed two low-health grunts with cyan destinations in the clinic ring. Both eight-process loopback tests passed, including two simultaneous medical returns in the crew fixture. The five final AI simulations used seeds 513, 636, 759, 882 and 1005 and held the full 12,720 plastik balance through each final tick.

## 2026-12-23 — Production, raids and perimeter defense

A single barracks and a team-wide recruitment clock left surplus income idle. The new base planner counts factories, projects, crews and queued orders, then fills independent lines while protecting a replacement collector. Each commander checks both road approaches and responds to aircraft and ground attacks with different guns. Testing several rotated starts exposed a blocked Gray unloading route and a dozer sealed behind a new building. The planner now reserves the lanes and checks for pockets on the vehicle grid.

The planning references were the local OpenRA checkout at 858393b16c, especially its separate base, unit and squad managers, and [Petra’s attack manager](https://github.com/0ad/0ad/blob/master/binaries/data/mods/public/simulation/ai/petra/attackManager.js). The implementation here uses our existing fixed-step commands, actual funds and four-team layout. No code or runtime dependency was imported.

At 300 seconds on Normal seed 759, the four-team mean rose from 17.5 trained units to 24.0. An isolated stress run added 2,500 to each bank on Normal seed 1777. In that run the old commanders averaged 17.8 units trained and 2,614 unspent at five minutes. The revised ones averaged 53.0 trained and 213.5 unspent. These are two illustrative seeds. The committed expansion fixture instead transfers funds between factions to conserve the normal total.

An early assault prototype sent light infantry into the guns while tanks got distracted. Separating siege and cover improved the result. In a subsequent set of 40 four-way games, two revised and two previous commanders competed independently. Swapping sides on four fresh seeds per level produced 35 winners from the revised group. The comparison used the updated simulation and let the older commander choose planes to avoid a locked helicopter order. This measured the pre-Scorch tuning, before further upgrade experiments. The battle harness now observes every surviving team after Green falls.

## 2026-12-23 — Super factories, reinforcements and destruction

Compared factory requirements in the locally supplied RTS unit definitions. Kept tanks and Half-tracks in regular garages and made Dumdum exclusive to a finished Super garage. Helicopters retain airfield takeoff and require that technology. Both upgraded molds now grow visible attachments. The Half-track has a moving gun, wheels, tracks and a handoff between two occupants. Dumdum uses a remote slot, moving boots and a short fuse. The new orders were checked in the grouped production menu, under direct control and on eight loopback clients.

The local burst and particle definitions informed separate impact, vehicle, demolition and building timelines. The old 18-cube flames and smoke still ran in the wreck renderer after the new effects were added. Removed that pass, moved airfield lettering to paint and checked the resulting explosions and broken parts in a muted recording. The initial 60-case Release sweep and both LAN runs passed before adding Scorch.

Scorch is a trainable Super barracks specialist here. Reused the supplied rig, including its equipment and existing first-person grip. The new combat check exercises a real production queue, two grouped opponents, friendly immunity, weapon lock, fuel and salvage. Inspection of close shots exposed detached squares in the existing flame effect. The new traveling strips use the beam texture with feathered ends, a separate hot tip and space for the view weapon. Checked first person and command views under Xvfb. The two local order responses load through the offline audio test. No source assets or captures are in Git.

## 2026-12-23 — Debug construction

The offline F3 menu gained 13 building cards. Previews and placement use a shared snapped plan with the chosen team's orientation. An entire wall drag is checked before any collision boxes are created. Instant construction uses the ordinary factory, support, defense and navigation paths. The special summit card respects gates, existing claims and the victory clock.

The SDL `debugbuild` exercise placed all 13 cards for Tan with zero plastik. It checked supers, collisions, duplicate clicks, an obstructed wall drag and a LAN host's inability to open the menu. Debug and Release passed alongside the existing unit, construction and clearance cases. A muted run of the real executable confirmed that a rotated Super barracks appears immediately.

## 2026-12-23 — Fire support and depot lanes

All three defenses now acquire hostile structures through a clear line of fire and accept focus orders. A controlled duel verified tower hits at 60 m and the tank's first response at 56 m. Possession retains the existing 300 m shell travel and gives a tower round 320 m.

Trucks choose the shortest reachable approach at each depot. Two opposite arrivals credited 115 plastik in two transfers. The infantry clearance grid used to stop drivers before the platform. Direct driving now tests oriented hulls against the motor and posts, follows the ramp and allows unloading from the deck.

The GCC Release run passed 67 mission scenarios and two eight-peer localhost games at 7,201 and 4,801 ticks. Five seeds at every difficulty completed with 12,720 plastik checked each tick. All 100 armies operated multiple barracks. Normal trained 22.9 units by gate opening and averaged 4.2 peak defenses. Earlier garage spending trials weakened Very Hard in paired battles. Keep the current reserve policy and watch expensive upgrades, since just one of 20 Very Hard armies reached a Super garage in this sample.

## 2026-12-23 — Vehicle contacts, cover and team paint

Rebuilt the missing garage press faces and moving rails. Direct driving now uses the actual bases and separate depot obstacles. Resolving the deepest contact first removed the snag between adjacent wall sections. A reversible snapped drag connects straight and diagonal sections, reuses anchors and gives the AI bends around pillboxes. The wall went from three layers to four and finally five. Jolt and the mesh use the same 2.75 m height.

Widened flame hits to 3.2 m and gave planes finite, straight-flying blast missiles. Reconstructed the fighter from the supplied wreck, leveling its fuselage, wings and tail. Updated its propeller, collision parts, launch position and camera. Source material flags and paint masks preserve fixed colors on the HQ can, glass, ordnance and equipment. The private conversion tools reproduce the staged media. The earlier simplegl changes provide compound kinematic shapes and optional vertex or texture paint masks.

## 2026-12-23 — Sliding wall doors

A 24 PLASTIK retrofit replaces three aligned walls. The original walls retain their health, collision and salvage during the job. Losing a required section cancels and refunds the order. Friendly traffic can plan through the lane. Jolt groups and the driver contact solver keep enemy traffic out. Verified a blast in the open lane leaves both posts intact at 3.6 m and a closer blast damages the housing.

The first model used eight parts and 816 triangles. The final version uses two posts and two panes, 96 vertices, 48 triangles and one draw. Of the local fort, garage and crate surfaces tried, the 128 × 128 army crate kept Gray neutral and the center seam visible. Blender imported the 33,120-byte GLB with both clips. The measured gaps at start, midpoint and end were 0, 4.56 and 8.8 m, with the reverse sequence on closing. The simplegl loader bakes synchronized scale keys along with translation. The clean offline asset build, normal conversion, Debug and Release staging all produced identical door files.

A local Release benchmark on the i5-10400F timed one door over seven batches. Median checks were 0.25 microseconds at initial strength, 1.91 microseconds with 64 active units and 0.08 microseconds with a nearby early match. A compound shape switch took 1.02 microseconds. No animation tick invalidated the cached routes. These are isolated CPU measurements.

GCC built both configurations. All 72 Release mission cases and five simplegl tests passed under Xvfb. Debug repeated doors, contacts, team colors and debug building placement. All seven ground types drove from both sides on four axes for each access outcome. The 2,688 closed approaches had a maximum 0.001 m gap. The two eight-peer loopback runs reached 7,201 and 4,801 ticks. All four teams ordered diagonal doors in the first scenario. A 25-battle sweep across five difficulties and seeds 123, 333, 731, 2468 and 1979 completed with conservation assertions enabled. Average durations by difficulty were 10.6, 13.8, 11.8, 14.6 and 12.2 minutes. The silent tank crossing and validation captures remain local under `build/wall-checks/`. Physical LAN machines and GPU performance were outside this run.

## 2026-12-23 — Commanders and wall access

Reproduced the stalled rectangular and diagonal bases. Neither had a door after 95 simulated seconds. Commanders now compare the home vehicle grid with the two roads out of the base. Friendly walls receive paid retrofits, enemy obstructions receive focus fire, and crews protect both approaches to a door. A first zero-budget version removed 20 scattered sandbag sections. Preferring the end of a broken run reduced that to three adjacent sections on the same fixture. A well supplied commander can also buy a shortcut. Short barricades stay intact.

Moved flank cover relative to the actual pillbox. Both a routine expansion and a response to a raid use the same three-section placement checks. Tested both flanks on four rotated starts with the guns displaced from the usual plan.

The new Normal cases had usable routes at 25.5 seconds. Both trucks crossed and delivered outside supplies. Another local sweep used an irregular wall around each of the four bases on all five settings, skipping illegal cells. All 20 enclosures initially blocked vehicles and each commander built one door. With route checks every half second, the first usable routes appeared at 60, 42, 26, 22 and 20 seconds from Very easy to Very hard, including the first dozer. The silent 16-second Gray clip is at `build/wall-checks/ai-ring/escape.mp4`.

A seven-batch local Release measurement of the planning check gave medians of 0.05 microseconds without walls, 19 with a sealed ring and a queued dozer, and 0.44 with an existing friendly door. Clearing the distance cache before every check raised the two wall cases to 372 and 342 microseconds. These checks run at commander cadence.

GCC Debug repeated the five access checks and `flanks`. All 77 Release cases and both eight-peer loopback exercises passed. The 25 full battles with seeds 123, 333, 731, 2468 and 1979 kept 12,720 PLASTIK. Average minutes by difficulty were 10.6, 13.8, 11.3, 10.9 and 10.6. On Hard and Very hard the averages were shorter than the previous sample of 14.6 and 12.2. Check a wider set of seeds before attributing a balance change to cover placement. LAN protocol is now `0x4b4f5430`.

## 2026-12-23 — CPU and GPU stress tests

Compared the original game and simplegl builds against the optimized versions on an i5-10400F and RX 5500 XT. Added a muted benchmark with frozen cameras, isolated mission ticks and one-step-per-frame play. The [performance report](PERFORMANCE.md) explains the hardware, samples, workloads and limits.

Physical debris was the largest CPU spike. Jolt now uses a small worker pool during heavy solves. In the 256-loss test p95 tick time fell from 17.222 to 5.486 ms with about 2% more total CPU work. Simpler character filtering, shared enemy aim points and faster route checks reduced formation-order CPU time. GCC uses speed optimization on selected hot files and keeps the larger dependency archives on the size profile. The resulting Release executable grew 5.0%.

Grouped repeated models, HUD elements and particles. Kept original terrain index order after a spatial reorder changed overlapping geometry. The 1080p fleet draw count fell from 2,324 to 502 and median GPU elapsed time from 1.936 to 0.470 ms. The 64-explosion case fell from 2,008 to 405 draws. Smoke remains sorted. The largest additive blending difference was three channel levels.

Verified all 77 Release scenarios, 20 Debug scenarios, both eight-peer LAN tests and five library tests. Replayed 48,050 ticks against the original checksums. All 25 full AI matches produced the same summary as the last access sweep. The game rules and LAN command format are unchanged. The first gameplay frame and shader startup remain separate from the warmed measurements.

## Additional profiling and solo speed control

Ran 26 more paired stress workloads, including placement, rapid redirects and 4K rendering. See [the follow-up measurements](PERFORMANCE.md#follow-up-stress-tests) for the costs, caveats and discarded vehicle experiment. All 25 commander matches repeated the same team summaries and conserved 12,720 PLASTIK.

Added seven solo speeds behind --cheats. F3 offers direct selection and minus/plus work during possession. Camera input retains real time while mission ticks and soldier animations follow game time. Tested all rates, keyboard limits, normal play, host and client restrictions, both eight-peer LAN exercises and the 720p menu.

## 2026-12-23 — Recovering fallen bases

A straight-line danger test treated the occupied summit as a blockade between opposite bases. The nearest-depot preference also sent empty trucks after local scraps. Added an AI-only recovery assignment with one outbound truck per friendly team per fallen base, a threat mask for each trip, saved turns and a fresh route home. Explicit orders, player priorities and partial-load limits remain in force. No income bypasses a depot.

Against 14 guards, Gray previously left all 660 PLASTIK at Blue after three minutes. The new truck reached Blue's side after 34 seconds and banked 100 at 99.23 seconds with full armor. All 24 side and fleet combinations and seven mid-trip interruptions delivered. With 25 guards, both Tan and Gray delivered across all 15 competing trials. In the pre-wall Hard 333 match, stock within 55 m of Blue at match end fell from 1,777 to 404. Instrumented deliveries from that area were 596 for Tan, 477 for Green and 100 for Gray. The area total also changes with combat, cargo and fresh wrecks.

Ran 79 muted Release scenarios, 17 focused Debug checks, 25 commander battles and both eight-peer LAN scripts. A separate host and client ran the guarded route with an autonomous Gray truck for 7,801 ticks and agreed on 100 delivered and 12,720 total. Tested a synthetic 1,367-pile search at about 1.48 ms median CPU per recovery decision on this machine. An ordinary four-pile recovery decision took 0.64 ms. The search runs when a hauler picks a destination. The muted local replay and temporary instrumented fixtures are outside Git.

## 2026-12-23 · Tower cover and vehicle lanes

Commanders now budget early for short angled walls beside guard towers, keep the roads accessible and rebuild isolated breaches. A preview of the whole run caught layouts that would have cut off a garage or the working dozer. Reducing the number of candidate layouts brought the largest sampled preview cost per tick from 2.93 to 0.76 ms locally. Updated the deterministic LAN protocol to `0x4b4f5432`.

Compared 25 battles before and after on five difficulties and seeds 123, 333, 731, 1979 and 2468. Teams building walls rose from 36 of 100 to 100 of 100. Average peak completed sections rose from 1.23 to 7.90. Median first completion among builders moved from 249 to 99.5 seconds. Average PLASTIK delivered by gate opening went from 1,676 to 1,679 and units trained from 21.45 to 21.15. Very hard deliveries fell from 1,993 to 1,850 in this sample. Another 48 teams across four fresh seeds all built walls. A separate route check found no severed connections in 140 plans over 15 matches.

Passed 80 muted Release cases, 28 focused Debug cases and both eight-peer exercises. Two peers also ran 15,001 ticks with ten Blue and ten Gray sections and agreed on 12,720 PLASTIK. Checked rendered views at 294 seconds on seed 333.

## 2026-12-23 · Working machinery

Restored the HQ flag and pump as independent 1.5 s and 1 s motions in a single three-second loop. The local RTS data supplies the airfield radar, barracks and garage production cycles, depot blender, suction bell and AA recoil. Factory doors stay open for the passenger. The transfer beam follows the bed and nozzle. Animated details freeze with the correct piece when the building breaks.

Checked six rendered scenes in the muted game. A first pass exposed a bell intersecting a full truck load. Shortened its rim and verified clearance throughout the transfer. The sibling renderer now keeps skin indices when rebuilding flat normals, clamps one-shot endpoints and draws blended glass after the contents. The indexed HQ ramp omits two degenerate source triangles. Verified 81 muted mission cases in both builds and all five simplegl tests. The conversion, validation and local captures use the supplied game files. No third-party media are tracked.

The separate summit flag now uses the yard banner's weighted 1.5 s wave. Checked both sides of the cloth and the transition from cream to gold at gate opening. All model clocks now use interpolated mission time. The CPU glTF overload in simplegl permits the existing canvas paint mask to run before texture upload.

## 2026-12-24 · Infantry gestures and firing

Restored all 32 idle variations across nine roles. The body in first person stays clear of these gestures. Remote aim and AI target visibility now drive weapon poses, and the return clip follows the final shot. Combat timing is unchanged. Keep pre- and post-fire poses for the equipped role. Dialogue and cinematic actions are outside the match.

Skipping keys moved some weapon tips several centimeters. Instead, the exporter removes helper joints from the skin palette while retaining their hierarchy. Compared all 5,646 frames before and after the change. The transformed vertices were identical and the palette needs 1,171,712 fewer bytes. Checked rendered idles and firing action from every role and passed all 82 muted Release cases.

## 2026-12-24 · Moving machinery on the road

The bulldozer uses the authored arm linkage. Dumdum has a six-part gait and three wreck bodies. The collector, jeep and medic share the suspension path. The medic uses the seated roster member and its original roof insignia. The cargo and nozzle still align when the truck stops on the platform. Combined the animated rigid pieces by material inside a single skinned root. The named-root loader permits independently controlled static equipment beside that root.

Checked moving footage of all five vehicles, side and overhead views of the medic and a full depot delivery. The exported bounds for all three collision sections were identical to the matching older GLBs. Passed 23 focused muted mission cases including motors, vehicle contacts, aim, cargo and demolition.

## 2026-12-24 · Rotor and gun tracks

Restored the helicopter's original fuselage, main rotor and tail rotor movement. A separate chin mount keeps the gun steady. The tank plays the source stroke over the physical recoil. The Half-track has two different kicks in a single clip, which now alternate on successive rounds. An exact sight check caught a small discrepancy on the initial key. Both the shot and the view now use the unmodified launch transform on that tick.

All 34 model exports from the building, vehicle and infantry converters reproduced the installed GLBs byte for byte. Bounds matched for all eight vehicle conversions. Both GCC builds passed all 83 muted scenarios. All eight peers agreed through 7,201 competitive and 4,801 cooperative ticks in local loopback runs. The new checks measure the gun returning to rest, the rotor cycle and independent aim.

## 2026-12-24 · Fixed poses on moving mounts

The fleet now includes 60 additional visible medic drivers. Skinning the same seated poses each frame added about 0.04 ms on the GPU in a controlled driver comparison. Added `simplegl::bake_pose` to freeze the seated mesh once per uniform. It also freezes the weapon Sarge carries on his animated wrist. The texture slots stay shared. The held weapon and cab still follow their animated parents.

Compared 27 close-ups of all nine roles in both vehicle types and Sarge carrying each weapon setup. One pixel differed by more than two channel levels from the GPU-skinned form. Added an actual board, dismount and portrait check for Sarge in both jeeps. The game passed ten focused checks and simplegl passed all five suites with a framebuffer comparison for weighted baked geometry.

The views exposed the sniper's leaf protruding through the medic canopy and several hands missing the steering wheel. The converter now fits the seat and all 18 palms offline. It preserves the original limb lengths and checks the result after applying vertex weights. Maximum grip error was 7.5 mm. The sniper stores the leaf while driving. Both wheels share the respective cab material. Repeated both 83-case suites and both LAN runs after installing all fitted poses.

## 2026-12-24 · Firing on the move

Full-body shot clips could freeze the feet for up to 1.76 seconds. Moving soldiers now keep the walk or run on their hips and legs. Upper-body action follows the moving waist, including on rigs that kneel to fire. Stopped soldiers still play the complete source animation. Taking and releasing control carries the individual gesture and stride clocks across the switch.

Compared clean strides with firing strides for all eight armed roles. Leg matrices match at each instant, change over time and keep the same waist position during a shot. Checked normal, aimed and moving poses in three rendered groups. The muted soldiers, specialists, motors and crew cases passed.

## 2026-12-24 · Selection gestures

Previewed extra local clips for the three roster members with suitable gestures. Grunts come to attention, Sarge can wave and Scorch gestures with his free hand. A single click alternates between two responses per role. They use the mission clock without adding LAN orders or changing the shared random stream. Original jump sequences displaced a soldier by several metres and wounded sequences ended on the ground. Kept the existing movement and ragdoll controls for these situations.

The SDL mouse regression checks Sarge's response, a repeat click and a switch to first person. Verified six responses in the pose tests and inspected the staged squad footage. All 34 exports reproduced the installed assets byte for byte at five destinations. Both builds passed all 83 scenarios, simplegl passed five suites, and the eight clients in each loopback exercise agreed through ticks 7,201 and 4,801 respectively. Rechecked the normal muted launcher, briefing, strategic view, Sarge, pause and resume.

## 2026-12-24 · Between simulation ticks

Reproduced jumps at the frame boundary in the propeller and gun recoil and a lost fractional tick when pausing. At 0.2× speed on a 60 Hz screen, five frames share each simulation step. Interpolate steering, pitch, recoil, bed lift and the propeller over that step. Pausing keeps the fractional tick. The firing and collision paths continue to use the exact end pose.

The speed, motors and recoil regressions failed before the fix and passed afterward. Checked intermediate rendered angles through a propeller wrap, the first 25 frames of each gun stroke straight ahead and across the hull, both front and rear wheel behavior, the tipping tray, missile alignment, optics and siege controls.

## 2026-12-24 · Returning to the field

New recruits and returning captains now reset their animation at the spawn tick. A captain retains the offset that keeps his stride distinct from the other soldiers. The blocked-HQ exit regression puts Sarge in a running pose with aim and selection state set before his death. His replacement appears standing at an alternate exit with those actions cleared. The eight focused scenarios and both full 83-case builds passed.

## 2026-12-24 · Wrecks and replay parity

Replayed five seeds (333, 123, 731, 1979 and 2468) at every difficulty against the pre-animation game at `0b6c8f7`. Twenty of the 25 battles changed despite both builds passing the original checks. Cab motion shifted the first Jolt body, changing a wreck's landing point and the next truck route. Keeping that body on the hull and freezing the visible cab relative to it restored 14 matches.

In the remaining six, the first difference occurred on the tick an airfield exploded. The initial animated radar used three pieces. Separating the bearing and antenna feed restored the five original launches and the subsequent random sequence. The dish and feed still turn together. Re-rendering the radar produced identical video frames. A stale three-piece model now fails the loader's validation.

All 75,264 per-team reports and the initial and final material breakdowns matched. Temporary probes also compared the LAN checksum, debris random stream, positions of live actors, first bodies of fallen units, deposits and counts at each of 1,128,337 ticks. All matched. The material check counted 12,720 PLASTIK throughout. The permanent `machinery` and `motors` cases cover the physical and visual transforms at breakup. Both 83-case builds and the two eight-peer loopback runs passed.

## 2026-12-24 · Sarge's alternate equipment

A side-by-side comparison showed Sarge used pistol poses even with a mortar. He now uses each specialist's action with his own uniform. The simplegl loader at `c40f564` reads inverse bind matrices once per rig. The game fits both palms at load time. The mortar stand unfolds and its spare shell moves with his hand.

The first attempt missed one grip by 9 cm. The corrected fit passed 8,502 palm checks over 4,251 frames. All 80 comparisons of first-person equipment views matched the prior renderer. The specialists case cycles all ten slots through possession and command view. Both LAN matches and all 25 replay traces passed after retargeting. All 34 local GLBs regenerated byte for byte. The four silent previews in `build/model-motion` are machinery, fleet, infantry and equipment.

## 2026-12-24

### Collectible garden gnomes

Moved the four garden gnomes from permanent scenery into the same harvest system as the other toys. The YARD2 conversion keeps the original 20 IDs. Each watch and gnome now carries 240 PLASTIK, keeping 10,080 on the map and 12,720 in play. Eight boxes follow each gnome's silhouette, with a single removable Jolt body. Mouse picking checks actual ray hits before the existing minimum screen target.

The muted Release exercises for gnomes, conservation, routes, core, lines, minimap, priority and hauling passed. All four trucks harvested separate gnomes through different approaches. The test recounts material every tick and checks the newly clear routes after collection. Local conversion products stay out of Git.

### Conquest rules and first commander comparison

Removed the center post, race, control time, timed barriers, flag, gate audio, scores and game clock limit. All four teams start with one HQ. Damage resolves before checking survivors. Solo elimination ends the match and eliminated LAN hosts continue serving the match. A simultaneous final loss draws. LAN protocol 0x434e5131 rejects older commands and peers. The top strip shows base health and supports camera and attack shortcuts. Direct control shows the closest rival HQ.

The collector detour fixture initially failed because all approaches are now open. It now verifies the open road first and then builds a rival wall to check the detour. All 85 muted Release scenarios passed. Both eight-player loopback runs completed at 7,201 and 4,801 ticks. Verified the briefing, HUD and possession with the actual muted Linux game under Xvfb. The new converter reproduced the three map GLBs and the YARD2 data exactly.

The first Conquest commanders assembled a strike group and left guards at home. In 25 AI matches on seeds 123, 333, 731, 2468 and 1979, 23 finished before the 40-minute diagnostic cutoff. Very easy seeds 123 and 333 stalled. Normal median duration was 683 s. Only three of 100 armies operated multiple depots. This is the comparison point for economic expansion and recovery. The diagnostic limit never affects gameplay.

### 2026-12-24 · Forward supply routes

Replaced the spare home depot rule with a survey of remaining stock and real truck routes. A poor result in Normal 731 exposed two competing reservations around one dog bowl. A second replay showed the exposed depot falling while its first truck was loading. Counting paid foundations, leaving space on the safer side of a field and coordinating with the opening assault fixed the route. In the direct depot tests both a toy and a group of small stains produced 200 PLASTIK in roughly a minute through paid construction and normal extraction.

Ran 40 four-commander matches on 44, 100, 2048, 2468, 123, 333, 731 and 1979 across all five difficulties. All 160 armies unloaded at least 60 PLASTIK through forward depots. All 40 battles resolved before the diagnostic cutoff. Normal median was 781 s. These are intermediate results for the logistics pass. Every tick retained 12,720 PLASTIK. All 87 muted Release cases passed, as did the two eight-client loopback runs. Next check setbacks and the time to rebuild an army after a costly battle.

### 2026-12-24 · Recovery budget

Reproduced two dead ends. The controller could miss a full replacement budget in paid projects, or spend the final 45 PLASTIK on a truck while defenders were fighting across the yard. One replacement died five seconds after deployment. Added a full-chain cost check, an emergency reserve and a check for actual home defenders. A first attempt held too much back for critical repairs, the ammo tent and a first gun on each flank. Their emergency exceptions preserve the basic truck fund.

A paid tower and recruit now stay intact with 154 available and fund a complete recovery with 155. The first replacement load landed in 47.7 simulated seconds. Restoring a damaged depot with exactly 110 took 59.3 s from the start of its first build. The 105 reserve case recovered in 34.7 s and the last-truck test collected after the ambush cleared. All 91 Release cases, both loopback runs and 40 commander battles passed. In these battles time spent without a truck or depot at less than 45 PLASTIK fell from 2,038 to 604 combined team-seconds relative to the logistics pass.

### 2026-12-24 · Private source repositories

Created private `main` branches for the game and simplegl. The library’s source history omits the private Comic Sans and Sarge fixtures. Their original bytes and branches remain on the workstation. The library accepts a local proportional TTF and passed seven tests locally and six in a source-only build with DejaVu Sans. A clean game checkout builds and provides `--help`. Tested configuring again with `PLASTIK_ASSET_DIR` pointing at the existing media, staging 81 runtime inputs and launching the game muted under Xvfb. Verified the briefing, command mode, Sarge view, return, pause and resume in screenshots. The external door conversion produced the same GLB as the staged one.

### 2026-12-24 · Regrouping and siege response

Tracked actual assault members, remembered setbacks and raised the next wave target. A nearly destroyed enemy HQ gets a finishing push. Two failed assaults against towers make a Super Barracks and mortar worth saving for. The controlled retreat brought survivors home, collected 667 PLASTIK and launched eight fighters in place of six. The siege exercise paid for the 125 upgrade and 90 crew.

All 94 Release cases and the 7,201 and 4,801 tick LAN runs passed. In 40 matched battles the median launch grew from eight to nine fighters. Completed waves that kept going for over 20 s after losing at least half their fighters fell from 84 to nine. All 40 battles resolved. Of 20 additional Very Easy runs, 19 finished within the 40-minute observation window. Extending seed 181 gave Tan a victory at 43:43. An economic trace on seed 333 also caught Blue losing its last builder and depot close together, leaving a five-PLASTIK shortfall. Check this when improving defense.

### 2026-12-24 · Losing a depot and a builder

The old 105 PLASTIK reserve assumed a 45 truck and a 60 depot. Replacing a 50 dozer first left only 55. A paired test now kills the dozer, waits until its replacement is on the HQ line, then levels the last depot. With 110 saved, the crew rebuilt it and banked a load in 37.6 s. The separate truck loss case kept working. All 95 scenarios and 40 matches passed with balanced ledgers. Blue on Very Easy 333 earned another 100 before losing its economy again. On seed 2048 the last truck was hit returning from a stain near HQ. Follow the unloading lane and home defense on the next pass.

### 2026-12-24 · Commander layout

Split tactical orders into `squads.cpp` and production choices into `recruitment.cpp`. Centralized the horizontal distance helper for commander decisions. Compared the complete one-second traces of seeds 333, 731 and 2048 on Very Easy and Normal before and after the split. All six files were identical.

### 2026-12-24 · Covering the collector

At 786 s on Very Easy 2048, Blue had one truck, 12 PLASTIK in its bed and no money at HQ. It was lost before the ramp. Assigned the closest spare fighter to follow an irreplaceable truck, including the return leg. In the same match Blue had unloaded an extra 372 at 1,000 s. A controlled delivery and escort release took 28 s. All 96 cases and 40 matches passed. Those 160 teams spent 1,404 seconds without either a depot or a truck and with less than 45 in the bank, down from 2,247 in the preceding build. A stranded force can still be defeated.

### 2026-12-24 · Defending a breach

An attacker that left between two decisions could take down a tower without a response. Commands now remember a major incursion or home loss for 60 s, cover that approach and briefly hold new raids. In the strike test three fighters covered the breach and a paid tower finished in 12.5 s. The next assault launched in 35 s. A poor team used to spend the next load on a second truck and a recruit. It now puts a guard tower on the last attacked flank in 28 s and retains 135 PLASTIK.

All 98 Release cases passed. The AI state is part of LAN checksums. Updated the compatibility marker to `0x434e5132` and verified both eight-client exercises. A 40-match development pass ended 39 within 40 minutes. Very Hard seed 123 ended at 59:01 when extended. Two well-supplied opponents could attack down the same defended middle lane many times. Investigate flanking as a follow-up.

### 2026-12-24 · Backup unloading lanes

A defense replay lost the last truck and its remote depot, then lost the home depot while the next truck was training. Keeping the price of two trucks left only 45 for a new ramp. With 105 saved, `lostroute` logged a real delivery 34.7 s after the first loss. Across the same 40 matches, teams going at least 120 s without an unloading point or truck through the end of their run fell from ten to two. The opening attacks still started on schedule and all 40 simulations resolved. Checked the live collection and removal of the four central gnomes in a separate Xvfb run.

### 2026-12-24 · Outer roads

Long matches often ended in a duel across the same pair of central ramps. After a failed frontal attack, a new wave can use a fallen base to outflank those ramps. Each of two mirrored checks sent nine soldiers through the less defended bend and into the opposing base in about 45 s. All 101 muted cases and both eight-client checks passed.

Compared 40 battles and 45 more on seeds 25008, 61469, 74710, 88893, 77669, 46136, 14028, 51012 and 99245. In the first group, the median opposing-base duel rose from 395 s to 414 s. In the second, it fell from 286.5 s to 220 s. Normal 74710 finished at 13:08 after previously passing 40 minutes. Hard 731 took 41:05 in a longer run. The new CSV fields distinguish actual flanking orders, rallies, defense holds and income restored through new deliveries. A four-match Normal check reported 14 of 78 waves flanking, 9 of 14 interrupted supply lines earning again and all 16 armies using forward depots.

### 2026-12-24 · Indirect fire

A commander could save up for a mortar crew and then have it hold fire because of a wall in a straight line to the target. An explicit player or commander order now allows a high arc. In `bombard` the bazooka held fire, the mortar cleared a friendly barracks and the actual shell damaged the pillbox. Automatic acquisition and physical impacts keep their previous checks.

All 102 Release checks passed. The same 85 autonomous matches ended in under 40 simulated minutes with a median of 13:25. Forward depots handled 55% of all deliveries by value. 329 of 340 armies delivered at least 60 PLASTIK through those sites before the match ended or the army fell. These are repeatable runs on one map, with several seeds sharing an opening.

### 2026-12-24 · Staffing the second depot

Nine repeatable Very Easy openings lost the home base's supply line before the first forward delivery. The same truck was busy at home. With two working depots, a commander can now use part of the replacement reserve to put a real backup truck on the road. In seed 100 the additional crew unloaded 224 PLASTIK through the threatened depot. In 17 Very Easy matches all 68 armies made at least one depot's cost through forward deliveries. Gray won 11 of those games. The test covers different seeds but the same fixed starts, so victory counts are not evidence of balanced spawns.

Nine focused checks passed. In `twocrews`, an army with 148 PLASTIK paid 45 for a second truck and unloaded 100 at each depot within 37.3 s. The last-route recovery check still protected the 105 reserve when funding was low.

### 2026-12-24 · Reachable local supply

The new `sealedstock` check reproduced a false abundance of PLASTIK. A 300 pile inside an impassable area suppressed an affordable depot at a remote dog bowl. The planner now checks loading and unloading on the truck grid. Both the accessible and blocked cases passed, along with 11 other focused checks.

Across 85 matches all games resolved within 31 minutes. The median was 13:04. 339 of 340 armies unloaded 60 PLASTIK or more through forward sites. On Hard 14028 Tan lost its remote depot and was defeated at 3:52 without delivering there. That is a live risk of expanding. Forward depots took 57% of all deliveries by PLASTIK value.

### 2026-12-24 · LAN commander handoff

Added a three-process loopback scenario. The first test sent a random seed in the welcome packet before assigning a fixed one, and the existing checksum caught the discrepancy. Assigning the seed before polling fixed the test. Blue's first 7,200 ticks ran under the computer. The guest replayed them, took Sarge, then disconnected on tick 9,001. The AI took over and won on tick 26,138. Both permanent peers reported 3,770 PLASTIK through forward depots. Repeated the match and ran the 7,201 and 4,801 tick eight-process exercises. All checks ran with audio muted on the same PC.

### 2026-12-24 · Conquest briefing and results

The briefing now identifies King of the Hill as the map and shows the HQ objective, team shortcuts and truck controls separately. The final tally previously credited every army with training its free truck. Paid production now updates the tally once on deployment. The separate deployment count preserves factory exit choices. Upgrades and debug spawns do not add recruits. New comparisons should allow for one less trained unit per army when comparing with older CSVs.

All 104 Release checks passed. The eight-process tests and the live takeover passed on protocol `0x434e5133`. A muted Xvfb launch covered briefing, play, Sarge, return, pause and resume. The direct gnome capture showed 206 left and 34 aboard on the first pass, then full removal at tick 5,915.

### 2026-12-24 · Strategic vehicle markers

GCC AddressSanitizer caught a one-byte read beyond the old seven-letter vehicle string in the debug, workshop and motors checks. The Half-track was reading the terminator and the Dumdum read after it. The marker table now has one entry per fleet spec, checked at compile time. A marks the anti-air vehicle and X the explosive one. The debug control check also verifies that free spawns do not count toward trained units. All 105 game scenarios passed with GCC AddressSanitizer and UndefinedBehaviorSanitizer on the game and harness code. The linked dependencies were ordinary Release builds. Leak checking was disabled for this run.

### 2026-12-24 · Recovering after counterattacks

In Very Easy 1979 Blue lost two collectors on one road and both depots. An affordable replacement truck then stood loaded with nowhere to unload and only 51 PLASTIK left. One rule kept the larger reserve after a recent incursion. Another limited that to smaller convoys. The most useful version covered a failed assault too, while the commander was rebuilding. In the replay Blue reopened the lane, banked 100 and launched a six-member sortie. Two controlled cases with 105 saved, `lostconvoy` and `lostcolumn`, restored income in 34.8 and 34.7 s respectively. All ten focused cases passed on the final version.

On 85 matched battles, the number of armies still stranded at the end after at least 120 s without recovering income fell from 11 to 7. A recent incursion alone left 10, or 12 with the two-truck restriction. With both recent incursions and regrouping covered, 164 of 287 interruptions ended with renewed delivery. 51 of 266 falls from ten units to five or fewer were followed by a return to ten. These counts include defenses that ended in the immediate loss of HQ. All 85 matches resolved. The median was 12:28. Very Easy 123 required extending the observation past 40 minutes. Blue won after 41:54.

Another 50 matches used ten fresh seeds (873376, 789343, 757034, 942324, 840786, 873864, 801023, 768517, 905473 and 854339) on all difficulties with a 60-minute diagnostic cutoff. All ended with a winner. Median 13:04, longest 53:57 on Easy 873864. Both sides were still trading losses, flanking and recycling at 50 minutes. Across the two samples, 538 of 540 armies each unloaded at least 60 PLASTIK through forward depots. Income from those sites was about 58% of all deliveries by value. This threshold measures throughput, not the net profit from a depot.

In 25 idle-player and 25 simple rush exercises the computer opponents eliminated Green each time. On Normal the median idle defeat was at 3:34, or 4:20 with a scripted single-barracks attack. Those scripts provide no base defense. Human playtesting is still needed.

### 2026-12-24 · Choosing a route that trucks can use

Compared two siege experiments against the same 135 seeded matches. Sending an entire column straight to the HQ left one fight unresolved at 60 minutes and raised the number exceeding half an hour from two to eight. Sending only mortars after two failed waves cut the median from 12:44 to 12:22, but the 90th percentile rose from 20:19 to 22:24. Kept the existing target selection and flanking rules.

The depot survey had a different failure. A dozer and a rich field could be on the same side of a wall while the only truck was trapped outside. The new assertion in `sealedstock` failed on that setup. The survey now checks every live truck against the entry ramp's shared distance field. It saves the 60 PLASTIK until a truck can use the site. Adding a second truck on the builder's side makes the exact same site eligible. The other route checks still unloaded 200 PLASTIK in 62.1 s at a toy and 64.4 s at eight stains.

Repeated 27 seeds on all five difficulties with a 60-minute observation limit. All 135 fights finished by HQ destruction, with 12,720 PLASTIK conserved at every tick. Median duration was 12:35. Very Easy seed 123 fell from 41:54 to 20:56. The only match over 30 minutes was Easy 873864 at 53:57. All 540 armies completed a forward depot. Of those, 538 unloaded at least 60 through forward sites. They handled 1,190,760 of 2,038,308 PLASTIK delivered (58.4%). Across the teams that used one, median first forward delivery was at 2:27. These are gross flows, including recycled material.

Fresh deliveries followed 249 of 452 interruptions. Eleven teams spent at least two minutes without reestablishing supply at the end of their run. All eleven lost their HQ, with no depot and at most two units in their last live sample. In 83 of 426 drops from at least ten units to five or fewer, the army rebuilt to ten before the end. Reserves can buy a recovery, but the rules still allow a team to run out of money or lose the last ramp under siege.

Bumped LAN compatibility to `0x434e5134` so older planners cannot join the same simulation. Both eight-player loopback runs passed at 7,201 and 4,801 ticks. In a third run a late guest replayed 7,200 ticks, controlled Blue for 1,801 and disconnected. Blue won under computer control at tick 29,834. Both permanent peers agreed on 4,370 PLASTIK of forward income.

All 106 cases passed separately in Debug, Release and a GCC AddressSanitizer and UndefinedBehaviorSanitizer build of the game and test code. External libraries remained uninstrumented and leak checking was off. Also launched the muted game through SDL, fired as Sarge, returned to command, reached defeat through a real HQ loss at 5× and restarted at 1×. A temporary X11 window manager verified 1440 × 900 fullscreen, possession, fullscreen restart and return to windowed play. A bare virtual display without a window manager had ignored the fullscreen request.

### 2026-12-24 · Independent matches and interrupted supply

Ran ten additional seeds (8083940, 1542295, 9560903, 1772185, 9604962, 5739807, 6806297, 4648085, 8808451 and 6802956) on all five difficulties. All 50 matches finished. Forward depots supplied 457,120 of 782,712 PLASTIK delivered. Of 179 interruptions, 105 were followed by another delivery. Five teams remained cut off for at least two minutes when eliminated.

Across both sets the 185 matches covered 43.99 simulated hours. All ended with a single HQ. Median duration was 12:52 and three matches ran longer than 30 minutes. The longest lasted 53:57. The median on Normal was 11:37. Of 740 armies, 737 unloaded at least 60 PLASTIK through forward depots. The economy retained 12,720 PLASTIK per match. This run measures commander play against other commanders, so a human opponent may see different timings.

Two emergency fixtures used to force Normal difficulty. The harness now applies the requested level before running them. A preliminary exercise of six controlled losses on all difficulties with seeds 100, 333, 731 and 2468 restored income in 120 of 120 cases. Losing both ramp and truck while regrouping took 31.7 to 36.7 seconds to recover. Having to rebuild every link, including the dozer, took 44.7 to 49.7 seconds. A real enemy can destroy a replacement before it starts working. The optional `--setbacks` check in [commander comparisons](TESTING.md#commander-comparison) separates purchasing and routing failures from losses under continuing attack. The committed check passed 150 starts on seeds 123, 333, 731, 2468 and 1979. Its 25 subsequent full matches reproduced the reference CSV. All 106 scenarios passed again in Debug, Release and the instrumented test build.

### 2026-12-24 · Private source builds

Created private GitHub repositories for [Plastik Army](https://github.com/ang3ltorres/plastik_army) and [simplegl](https://github.com/ang3ltorres/simplegl). The published library history omits the two local test fixtures. The original branches and media remain on the development machine. Six library tests ran with the portable fixtures and seven with the local assets.

Cloned both default branches into a clean directory. Configured Release with GCC and Unix Makefiles, letting simplegl fetch its dependencies through CMake. The source build linked without warnings and showed command help with no game assets. After configuring the same build with `PLASTIK_ASSET_DIR`, all 81 staged files matched the local playable build. The new build passed the fullscreen restart exercise and its 25-match CSV matched the local Release CSV byte for byte. The local Debug replay matched all 100 team records checked for outcomes, deliveries, treasury balances and recovery. Test peers ran on one computer.

### 2026-12-24 · One GLB for the backyard

Moved the entire map into `assets/hill.glb` (8,637,460 bytes). The default scene uses Terrain, Scenery, Deposits and Collision roots. The static importer in simplegl `79478d3` decodes each referenced mesh once and preserves the node hierarchy. The 24 deposit placements reuse eight meshes and keep their order IDs. Nineteen empty box markers supply static obstacle bounds. The ground vertices now provide the height field directly. Removed the sidecar reader, separate map loads and obsolete staging inputs. The game no longer needs the retired flag, gates or gate sound.

A second conversion produced a byte-identical GLB. Blender imported all four roots, 10 meshes, 24 pickups and 19 collision markers. The Khronos validator reported zero errors and zero warnings. All 15,625 sampled heights and 19 obstacle records matched the previous inputs. The terrain is now rounded to the original collision precision. In six muted screenshot comparisons the largest difference affected 0.073% of JPEG pixels or fewer. The last gnome in the four-truck exercise disappeared at the same tick, 5,915.

All seven simplegl tests and all 106 game scenarios in both Debug and Release passed. The complete battle CSVs for seeds 123 and 333 matched the previous build byte for byte across all five difficulties. The three-peer loopback takeover again finished at tick 29,834 with Blue winning. Checked briefing, command, possession, pause and resume in the rebuilt executable. Converted assets, backups and test images remain outside Git.

### 2026-12-24 · A Hose Too Far and map selection

Converted the locally supplied Army Men RTS mission `4hose.x` into `assets/hose.glb` (10,351,732 bytes). The larger original field needed a different tile offset and stride. Cropping the outer margin preserves the game’s 125 × 125 height samples. Blender imported six named roots, seven meshes, 14 collectible instances, 34 obstacle markers and four corner starts. The Khronos validator reported zero errors and zero warnings. A second conversion reproduced both GLBs byte for byte. All media remains local.

The first rendered pass showed a submerged hose coil. Raised the lower sections to match the shallower creek and blended the bend into the original bank. Water uses the supplied yard texture in the static scenery batch. Infantry can wade. Vehicles use the dry fords, and foundations require dry ground. Adjusted the four starts to fit both production footprints. Changed raid assembly to keep squads on their own bank before crossing. The previous calculation for two adjacent Hill bases could place their rally point beyond a yard edge on Hose.

The briefing supports clicks, Up/Down for the map, Left/Right for difficulty and Enter to launch. The backdrop is the initial map until confirmation. GameSession keeps the window, sound and LAN connection while the world is replaced. Host map selection travels in protocol `0x434e5135`. Tested mouse selection, RTS and first-person views, pause, restart and keyboard switching back to Hill in the muted executable under Xvfb. Checked the four base views, both fords, lamps and minimap. Startup rendering checks ran on Mesa llvmpipe. Hardware GPU and separate-machine LAN testing remain open.

All 107 scenarios passed in GCC Debug and Release. The extra Hose checks cover short crossings on each bank, all 56 truck routes, opening income, path floods and both Conquest outcomes. Each of the 15 final battles on Hose (seeds 123, 333 and 731 at all five difficulties) reached one winner and conserved 12,720 PLASTIK at 60 Hz. Normal had a median of 723 seconds. Ten Hill battle CSVs matched the previous build byte for byte. Both eight-player LAN exercises passed. The three-peer exercise replayed 7,200 ticks before the late guest took Blue, then restored AI control. Hill ended at tick 29,834 and Hose at tick 34,886 with matching peer results.

### 2026-12-24 · Menu before world loading

Replaced the briefing overlay with a separate 2D menu. Selection changes, resizing and restarting no longer load a preview world. The session owns the window, fonts and optional LAN connection. Game owns the 3D renderer, physics, mission, map and audio. Startup benchmarks now time those costs under mission setup.

File traces of the muted executable showed only fonts from the assets directory before Start. Selecting Hose opened only `hose.glb`. Returning to the menu with F5 caused no further map opens. Starting Hill then opened `hill.glb` once. A separate two-process LAN trace showed both peers waiting for the host and loading Hose exactly once each.

The first eight-player run exposed an early-command race while the clients were loading. Protocol `0x434e5136` adds a client readiness signal outside the order history. Initial peers get up to 15 seconds before the host starts ticking. Late joins still use replay.

All 107 scenarios passed in Debug and Release. Both eight-player loopback tests passed after the readiness change. Late joins still replayed 7,200 ticks and produced matching final states at 29,834 ticks on Hill and 34,886 on Hose. The Debug fullscreen menu exited with Escape without touching either map. One muted 960 × 640 Mesa software run measured 37 ms of session setup and 13 ms for the first briefing. The 487 ms Hose world setup cost came after Start.

## 2026-12-25 — Main menu, LAN setup and pause controls

Moved host, co-op, join and UDP port selection into Multiplayer. Removed LAN launch flags. The session retains the window, map choice, difficulty and audio levels across matches. Disconnect drops the transport and returns to the solo map picker. The pause menu freezes solo play and leaves LAN ticks running. Music and SFX sliders update independently, including active spatial voices.

Used muted Xvfb sessions to exercise solo start, sliders, resume, disconnect, another start and exit. An occupied default port exposed the need for port selection. Two game processes connected on 24681 through the menus. File traces showed no map or gameplay audio before Start and one Hose GLB open per process after confirmation. The guest disconnected at tick 312. Invalid IP and timeout checks returned to address entry. Confirmed obsolete LAN arguments return status 2.

The initial Release audio harness still referenced a missing fixture. Relinking against the corrected local grunt clip gave 107 passing scenarios in both Debug and Release. Both eight-player tests and both late joins passed on loopback. Physical LAN and speaker output remain untested.

## 2026-12-26 — Explosive debris

Extended ragdoll physics to 600 ticks. Applied blast motion after casualty creation, including to sleeping pieces. The first pass launched foundations twice. Wrecks now ignore their own breakup burst while retaining the incoming projectile kick. Bumped LAN compatibility because debris timing and pickup positions affect the economy.

Checked Jolt wake-up and additive motion in simplegl. Ran 108 scenarios in Debug and Release plus both eight-player and both late-join LAN cases. In the rendered blast case a second volley at six seconds lifted the soldier 1.24 m, turret 2.35 m and press 1.98 m over the next quarter second. The conservation run retained 12,720 plastik.

### Recoverable edge salvage

Reproduced a soldier leaving the yard before melting. All spills now use a cached mask of dry terrain connected to the truck network. The first pass merged two valid stains on a narrow verge. Using the same 7.5 m loading reach as the collector preserved the eight-pile AI outpost test.

The bounds case tests 244 off-map drops, a moving ragdoll and a ballistic clump. It also tests the middle of the creek on Hose. Verified a loading route to all 184 resulting piles on Hill and 168 on Hose. A separate truck trip banked all 100 plastik on each map. The full 109-case suite passed in Debug and Release, including conservation. Both eight-player layouts and both late joins passed on loopback.

## 2026-12-26 — Team switching, vehicle crews and clinic timing

Replaced the former `--cheats` launch flag with single-player `--debug`. F1 through F4 release possession and take a surviving army. F5 hands all four to their commanders. The cheats panel, attack location and minimap use F6, F7 and F8 in this mode. A muted Xvfb run switched to Tan, observed all four, opened the debug panel and switched to Blue. Verified the old launch flag exits with status 2.

Empty grounded crew vehicles recruit one eligible friendly Grunt within ten building cells. The first test placed the Grunt below sloped terrain. Using the map height allowed the simulation to verify an approach from 40 m with the commander running. Clinics now heal every 180 ticks. Updated the previous five-second assertion and checked HP and armor immediately before and on two consecutive pulses. Ammo tent timing is unchanged.

All 112 muted cases passed in GCC Debug and Release. Four LAN loopback exercises passed with protocol `0x434e5138`. Eight slots finished 7,201 and 4,801 ticks. Late guests replayed 7,200 ticks on each map. The Hill and Hose matches completed at 40,001 and 31,714 ticks respectively. Physical LAN hardware remains untested.

## 2026-12-26

### Long-range combat

Separated the distance at which an autonomous gunner picks a target from how far the launched round can fly. A Grunt can miss at 30 m and hit a different enemy at 345 m. Manual weapon limits and short fuel jets remain. Live projectiles survive bursts above the old 512-slot limit. Reusing infantry poses per sweep reduced median tick time in a local 1,024-round stress fixture from 3.96 to 1.10 ms. Thirty seeded match summaries agreed before and after caching.

Reproduced Sarge shooting Tan HQ from 110 m. A stationary shooter initially drew no return fire in 35 seconds. Sending a patrol alone missed a ledge on Hose with no path to its top. Guards now search for a reachable firing angle and give priority to nearby, exposed threats at the last reported location. Testing a second aim angle caught the muzzle clipping a ridge the guard could see across. Allowing clearance below the eye let the first round through.

The initial 160-attack sweep covered both maps, all difficulties, four bearings and four attack types. Of 139 attacks that damaged the chosen target, zero drew return fire before the change. The revised patrols answered 139, with a median delay of 4.27 seconds after damage. These are stationary scripted shooters. Fifty observer matches with the battery response reached a winner. Median duration rose from 12.2 to 15.6 minutes. Subsequent checks covered releasing guards after losing sight, taking back a faction and replaying live rounds over LAN. All 117 muted Release cases and the four loopback exercises passed.

### Patrol limits and counter-battery fire

A second sweep exercised 240 attacks with tanks, occupied towers, moving infantry and helicopters. Against a prepared base, 22 tank attacks at 180–225 m hit HQ. Giving defenders with anti-armor weapons priority and letting a tank respond to a located cannon at its own manual range increased survival from four to twelve HQs.

Added intended range to autonomous shots. This affects the evidence available to commanders and never shortens projectile flight. Verified two strays hitting a third team 345 m away caused two HP of damage and no report on either map. Repeated hits 72 m away from a 30 m shot also produced no report. Guard destinations stay tied to the starting post even across successive decisions. The original 139 damaging attacks all drew return fire with this restriction. In a wider set of 432 attacks, 387 damaged the designated target and 376 of those drew return fire within 35 s. A blocked approach or an unavailable garrison can still let a shooter escape.

### Expanding along working supply lines

In a thirty-match sample, 113 of 120 commanders established remote depots and none protected one with a nearby tower. Added a survey of real deliveries, traffic, approach routes and the home reserve. Corrected an access check that measured the road from the map origin instead of the team's HQ on Hose. Tested both a single toy and a field of salvage through unloading, tower construction, a funded forward barracks and infantry deployment.

Before varying the wall plans, fifty seeded games finished with a median of 13.8 minutes. Across 200 teams the simulation saw 83 with a forward tower, 47 with a forward barracks, 44 that placed training orders there and 39 with a forward ammo tent. The checks counted all 12,720 PLASTIK each tick.

### Defensive layouts and access

In thirty observer games the previous 194 tower screens started from only five different positions relative to HQ. Varied the two flanks independently, kept the gameplay random streams unchanged and added eight wall profiles. Repair uses the original connections of the lost section. On Hose, some old lane tests pointed beyond the map or into unreachable pockets even before construction. Both the wall and door planners now check actual routes along the bank and across the creek.

An expanded sweep found that 11 of 64 layouts put the low test ray inside the tower. Left at least 10 m between the tower center and its screen. All 128 runs over 64 seeds on each map passed the four-way construction, sight, access, demolition and paid repair checks.

### Supply route protection

Extended sandbag placement to productive forward towers. A nearby build must preserve both ramp connections and the ability to load reachable stock within a short drive. Reproduced a wall covering the only loading spot at a stain. The revised planner chose another row. Across 32 toy and salvage runs a fully developed outpost accepted another 100 PLASTIK through automatic collection. All 120 Release cases passed. Reviewed muted rendered views of a Hill depot under attack and an angled screen at a Hose riverside tower.

### Pillbox wings

An army with at least 120 surplus PLASTIK can buy a second short wing beside a pillbox. A first wing on a threatened road takes precedence. In a 580-second observation of thirty games, wall orders increased from 265 to 340. Tower starts varied across 41 relative positions, up from five. With both wings in place the ground gun retained its three firing lanes in 64 trials. A horizontal test ray hit rising terrain even before construction, so the check aims at the chest of a soldier on that ground.

In fifty full games, average peak wall sections per team rose from 7.8 to 10.1. Five-minute deliveries averaged 2,065 PLASTIK. All games finished, with a median duration of 14.2 minutes. The longest ran 52 minutes on Hose, Hard, seed 1979. Its last two teams were still trading kills and recycling PLASTIK at minute 50. All 121 Release cases passed.

### Finding a firing lane

Repeated direct hits narrow the search to a navigation cell. A guard can sidestep, approach along the incoming line or check a nearby angle around cover. The leader reconsiders the firing lane after changing kit or taking over from the previous leader. On Hose, Very Hard reacted so quickly that Sarge sometimes inherited a flanking destination at the foot of a ridge. The new leader found a shot in 10.03 s in the failing replay. A second visibility check can find an exposed shoulder or tank turret above a ridge.

All 123 muted Release cases passed, plus 150 targeted runs across five difficulties, three seeds and both maps. All 139 damaging attacks in the original 160-position sample drew return fire. Median time from hit to reply fell from 4.27 to 2.85 s. In a wider sample, 384 of 386 damaging attacks drew return fire. In the other two the rockets killed the available defenders. In 240 tests against vehicles, moving infantry and emplacements, established bases fired back at 21 of 22 damaging tank attacks from 180–225 m. Twelve of those HQs survived. A fresh base with only starting infantry could still be overrun at that range.

### Convoy alerts

Replayed 200 battles across both maps. All resolved with one HQ left and a 15-minute median. Of 800 armies, 340 defended remote depots with towers and 161 established forward barracks. Twenty armies lost income for at least two minutes before elimination. Several exhausted their savings after losing replacement workers in the same attack.

Tracing those trips revealed a second source of patrol orders. A single stray could make a truck abandon a remote pickup and direct infantry to the very same pickup. The new convoystray case failed on both maps before the change. Both passed afterwards alongside 15 logistics, defense and expansion checks. The same avoidance window now governs resource surveys and support requests. An incoming round can scare the driver away without sending the army to the wrong place.

### Patrol search cost

A long obstruction could trigger 24 full route fields while selecting two guards. Bounded floods now reuse the same breadth-first search as movement. One temporary field per candidate covers all its firing angles without evicting cached orders. Check reachability before spending a physics ray on an inaccessible position. In twelve blocked approaches with 8, 32 or 64 roster slots on both maps, the mean of median CPU times was 2.73 ms before and 0.30 ms after with cold routes. With warm routes it went from 0.51 to 0.30 ms. These numbers measure the response decision alone.

Both limited searches matched full distances inside their budgets in the reports case. All 124 Release cases passed. The outcome, economy, army and expansion summaries of 50 matched battles were identical across 200 team records. The larger sample before this search optimization resolved 200 of 200 matches with one surviving HQ, a 14.4-minute median and 15 armies cut off for two minutes before losing. A separate row and column index for projectiles gave inconsistent gains with small armies, so the game keeps the shared per-tick capsule snapshot.

### LAN counterfire and team handoff

Protocol `0x434e513a` separates the revised commander decisions from earlier builds. The state check includes the collector's escort, route avoidance and retry timing. The host now uses real commands to shoot from a distant test ridge in the two AI loopback cases. A late peer must observe the retaliation during replay and clear the AI report on taking control. Both eight-player exercises passed, followed by complete matches at 27,738 ticks on Hill and 66,071 ticks on Hose. All peers ran locally.

### Repair positions and emergency sandbags

On both maps, a fixed battery fired ten rockets toward a damaged HQ, one every 100 ticks. The exercise used Normal difficulty, two paid dozers, an idle truck and a PLASTIK recount each tick. Of 64 clear approaches, the earlier planner kept 7 HQs alive. Keeping workers on repairs improved that to 51. Calling one repairer away to build a wall under rocket fire reduced it to 47. The replay on Hose showed a rocket already past the fresh wall hitting the worker and destroying the foundation.

The final policy reserves the assigned repairers under heavy fire and prefers reachable work positions to the side or rear. All 64 HQs survived the same barrage. For a low rifle volley a second worker can build two sandbag sections. Frame captures and impact coordinates on both maps confirmed that subsequent rounds hit the new cover. These are controlled volleys without a live shooter to kill. The separate possession fixtures exercise return fire.

Both GCC builds and the address and undefined behavior sanitizer run passed 126 cases each. The sanitizer build instrumented game and check code with the normal library dependencies and leak checking off. Another 20 construction scenarios and 150 counterfire scenarios passed. A 50-game comparison retained identical summaries across all 200 teams. Four loopback runs passed with protocol `0x434e513b`, which includes the screen decision in the contact checksum. The AI matches again ended at 27,738 ticks on Hill and 66,071 on Hose.

### Recall a builder before losing HQ

A second bulldozer ordered after a bombardment started produced the same outcomes as leaving the queue alone in 192 matched single-worker trials. When HQ was already making a dump truck, the second vehicle left too late. That purchase rule was discarded.

The commander can instead pause a nearby build after at least two heavy direct hits leave HQ below 75% health. It requires enough funds to repair and respects Auto-Repair. Depot work, doors, queued work, service and possession take precedence. The builder can return to the same paid project.

With one worker building a garage and seven rockets 135 ticks apart, 64 of 64 HQs survived, up from 26. All 57 recalled workers resumed construction. With eight rockets 110 ticks apart survival rose from 1 to 20 of 64. A sufficiently fast assault can still win.

The new `recall` case tracks the original paid garage through completion. All 127 cases passed in Debug, Release and with address and undefined behavior sanitizers. The 30 two-map builder checks, 150 response checks and four LAN exercises passed on matching builds with protocol `0x434e513c`. On a private Xvfb display the muted Debug executable entered Hose, switched from spectator to Tan, possessed Sarge, fired a sniper round, returned to command and exited through the pause menu.

### Final counterfire checks

A two-map sweep exposed an invalid tower test location on Hose. The Hill coordinates stood on a 15.9 m ridge on Hose, blocking the positive visibility case. The fixture now uses the clear bank and asserts sight before adding cover. All 120 combinations of stray fire, convoy, contact and battery checks passed across five difficulties, two maps and three seeds.

The final 50 repeated matches reproduced all 200 team records. Every team built walls, 191 built a remote depot, 79 fortified an outpost, 33 built a forward barracks and 31 trained there. In the separate 240 attack scenarios 207 HQs survived, up from 197 before the emergency repair changes. Established bases survived 21 of 22 damaging tank attacks from 180–225 m. Fresh bases survived none of the 22 at that range. See the [performance measurements](PERFORMANCE.md#autonomous-fire-and-response-26-december-2026).

## 2026-12-27 — Random starts and Test Range

The match seed now assigns colors to physical starts before the first deployment. Base orientation travels with the slot. The AI resolves adjacent and opposite bases using that mapping. All 24 permutations passed on all three maps, including starting camera, facing, HQs, infantry, trucks and depot access. LAN peers check the map and permutation with protocol `0x434e513d`.

Test Range uses one generated GLB. Its 992 × 992 m terrain and 800 × 800 m playable square both have four times the original area. The first placement check caught an off-grid HQ pivot. Moving the first home to (−324, 326) and rotating it for the other corners aligned every building. Routing checks use the open road eight meters forward because vehicle clearance reaches the pivot. All 96 routes from starting trucks to bricks passed.

The original raid timer expired during long trips. On Normal with seed 123, three armies still stood at the 40-minute test cutoff. After adding time for travel beyond 400 m, Green won at tick 116,694 (32 minutes 25 seconds). The ledger held 12,720 plastik on every tick. More seeds are needed to evaluate balance.

All 129 muted mission cases and five loopback LAN exercises passed. The eight-peer Test Range drill verified deliveries and movement outside the original bounds. The original two late-join runs completed at 17,766 and 66,071 ticks. Under Xvfb with Mesa software rendering the mouse and keyboard both selected Test Range. The overview showed all four HQs and the center markings. File tracing showed no GLB open in the menu and exactly one map open after Start. Physical LAN and GPU testing remain separate.

### Elevated Test Range starts

Raised the four corner bases 16 m. Each has a level construction area with two supplies and 56 m slopes leading to the central field. The field stays open. Terrain paint follows the perimeter elevations. Aircraft now measure takeoff, cruise and flight ceiling from the surface below, which stops units on a high runway from moving as if already in flight. LAN protocol is `0x434e513e`.

All 24 starting orders passed the Test Range exercise. It checks building sites, the 96 truck routes, four trucks collecting on the valley floor and returning to their original depots, and both aircraft lifting off. Normal seed 123 ended at tick 149,916 with Tan winning and 12,720 plastik accounted for throughout. Inspected a muted software-rendered overview and a close view of the plateau. All five loopback LAN drills passed. Of 129 mission cases, 128 passed in the shared-display run. The pause assertion in core failed there and passed in four isolated Xvfb runs. Keep focus-sensitive tests on a separate display.

### 2026-12-27 — Independent resource placements

Removed all harvestable geometry and placements from the three static GLBs. The Hill and Hose converter now emits nine shared toy models and two layouts. Compared all 38 placements, yaw, mesh buffers, embedded textures, terrain, scenery and blocker transforms with the previous local files. Rebuilt the private copies. Only Terrain and Scenery remain in each mesh table. The original maps retain their stock.

Test Range uses six original vertex-colored toys per corner, each worth 840. A muted Xvfb launch opened the selected layout and each model once after Start. Reviewed an overview and a close-up render of all six. In an isolated copy, replacing one robot with a moved and rotated 777-plastik gnome changed the total from 22,800 to 22,737 with identical map bytes. The one-minute simulation retained that exact total.

The 129 mission cases passed. A parallel repeat lost focus in the pause fixture, which passed again on a dedicated X display. All five loopback exercises passed with protocol `0x434e513f`. All 24 permutations passed the Range route and delivery checks. The salvage boundary test used the old 200 m half-width, so it launched a ragdoll into the middle of Test Range. It now uses the playable limit and passes on all three maps. On Normal with seed 123, all 20,160 plastik in the toys had been harvested by tick 144,000. The recount held at 22,800 on every tick. Green and Blue still had their HQs at the 40-minute simulation cutoff.

### 2026-12-27 — Runtime asset folders

Moved 106 local files into models, maps, sound, music and fonts. Verified the contents of each file by SHA-256. The 98 active files include map layouts next to their terrain GLBs and all collectible geometry in models. The eight unused models remain available locally. CMake requires a reviewed door GLB. Neither the build nor the game reaches into the offline extraction workspace.

The Debug build staged into an empty runtime directory. A clean GCC Release build using a separate media root with spaces and the tracked default Range layout produced the same 98 files byte for byte. A second Debug build copied nothing. All 129 muted mission checks passed. The offline mixer exercised the game audio loader including FLAC streaming, voice responses and hit variants. File traces from outside the repository covered every staged file across the three maps. A muted Xvfb launch confirmed deferred map loading and rendered Test Range.

### 2026-12-27 — Armies, selection and supply routes

Decoupled a team's 128 stable roster slots from the 64 soldiers and vehicles in one selection or assault. Four 32-bit words cover any mix of slots and leave commands at 36 bytes. The host checks the count. Repeating Q or a type key cycles through the remaining units. The full-roster test exercises 512 actors and simultaneous casualties. A remote LAN order included slots 31, 32, 63, 64, 95, 96 and 127. The drag, Shift, saved group and oversize order checks passed on Test Range.

Multiplied each authored toy's contents by four at load time. Recovered cargo, salvage, starting property and banks keep their exact values. Every tick must account for 42,960 plastik on Hill or Hose and 83,280 on Range. A first test on Hose revealed that the new wealth could keep the original ramp busy until victory without a single remote delivery. A secure, staffed base with a spare truck can now expand before the original deposits run dry. The additional route must prove useful before the next one opens. The corrected late-join scenarios recorded 2,000 forward plastik on Hose and 12,540 on Hill.

### 2026-12-27 — Staffed depots and attacks on supply routes

Compared ten Normal four-commander matches on Test Range with seeds 123, 333, 731, 2468, 1979, 117, 441, 903, 1463 and 4095. The control used the earlier garrison, expansion and construction decisions with the same 128 slots, order cap, enriched deposits and maps. Both sets finished all ten matches within the 40-minute cutoff. Mean duration changed from 25.61 to 24.21 minutes. The counts below use one sample per active remote depot per second. See [the definitions](TESTING.md) for the delivery and distance criteria.

| Measure | Earlier decisions | Revised decisions |
| --- | ---: | ---: |
| Active depot samples | 16,855 | 49,688 |
| Ground gun nearby | 83.9% | 92.5% |
| At least two wall sections | 62.4% | 72.2% |
| Mobile sentry present | 41.8% | 89.9% |
| Sentry and gun together | 41.5% | 85.0% |
| Armies operating at least two remote depots at once | 9/40 | 40/40 |
| Armies training at a forward barracks | 22/40 | 39/40 |
| Cumulative forward deliveries | 149,385 | 296,980 |

The revised commanders sent 43 small groups to intercept supply lines. Of the 40 armies, 23 went over 64 units, with a peak of 111. The largest single assault remained at 64. Inspecting the muted seed 123 replay under Xvfb showed one attempted attack without any depot damage and four targeted depots falling while those detachments were active. Other troops were also fighting in the area. The isolated test checks line of sight, damage and reassignment. All five same-build LAN scenarios passed with protocol `0x434e5142`, including 7,200 ticks of late-join replay and 1,801 ticks under guest control on both original maps.

A 127-candidate test of `Closest` matched the previous picker across 7,500 masks, counts and target points. Selecting 64 cost about 2.2 microseconds per call compared with 58.8 on the original repeated scan. A single pick went from 1.3 to 1.9 microseconds. These are isolated timings on this machine. All sampled fields in three 12-minute four-team runs matched before and after the change. The 512-actor benchmark now sends two legal groups per team during repeated redirects.

### 2026-12-27 — Final Conquest validation

Verified all 24 color-to-corner assignments in the game using the seeds in [next steps](NEXT_STEPS.md#testing-large-armies-and-outposts). Played one Normal four-AI Test Range match per assignment, including the ten comparison seeds above. The additional 14 used a 60-minute cutoff. All 24 reached an HQ victory. Green won five, Tan seven, Blue six and Gray six. Mean duration was 26.8 minutes and median duration was 24.3 minutes. One game per layout is too little to establish color or corner balance.

All 96 armies operated multiple forward depots and 55 exceeded 64 units. Across 126,719 active depot samples, 89.7% had a sentry, 92.5% had a gun, 72.4% had walls and 85.0% had both a sentry and a gun. The 24 matches had 113 supply diversions. The largest assault had 64 units. The full-roster fixture separately filled all 512 slots.

Also ran three matches per remaining difficulty with seeds 123, 333 and 731. On seed 333 the Hard and Very Hard games exceeded the initial 40-minute cutoff. Extended runs reached victory at 40.7 and 41.8 minutes. The highest observed population was 120 on Very Hard. Three Normal battles apiece on Hill and Hose averaged 13.6 and 15.8 minutes. All 18 scripted supply-loss scenarios on Hill passed. The running ledger balanced every tick. A separate check matched all 62 resource positions and amounts to their authored rows multiplied by four. No starting bank, cargo or salvage multiplier was applied.

All 133 muted mission cases passed in GCC Release. Fourteen targeted mission cases also passed with GCC address and undefined-behavior sanitizers on the game objects. Leak detection was disabled. The eight-peer Test Range run passed again in Debug. In a four-minute replay of seed 123 every one-second CSV sample matched between Debug and Release. Another 120,000 random combinations, complements and differences matched the corresponding `std::bitset<128>` reference including iteration order. The full squad test covers the final team's highest roster index, including construction, truck orders, escorts and removal.

Launched the rebuilt Debug executable muted under Xvfb, chose Test Range, transferred all four teams to the AI, took Green back, selected troops, possessed Sarge and exited through the menu. The 128-unit render fixture displayed 64 and 63 combat units on alternating Q selections, leaving the initial truck alone. The local comparison CSV in `build/outpost-ai/commander-results.csv` contains 184 team records, including the earlier ten control matches. It is a disposable build artifact. The screenshots used software rendering. LAN validation used loopback.

## 2026-12-27 — Command view health bars

Removed overhead unit type icons at every zoom. Only damaged members and buildings of the controlled team show health bars. The scoreboard reports Active or Out for other teams. Units with no visible indicators skip screen projection.

GCC Debug and Release builds succeeded. The muted squads, teams and draw checks passed. Rendered a Test Range scene under Xvfb with two teams of infantry, tanks and barracks. Damaging only the opponent produced a byte-identical frame. Damaging the local team showed its bars and HQ percentage. Healing it restored the original frame exactly. All-AI spectator mode hid the bars for both damaged teams.

### Team visibility for construction and cargo

Reproduced enemy construction progress and truck load bars on Test Range. Scoped unit overlays to the controlled roster and filtered project markers by owner. Queued ghosts are private until construction begins. Started sites stay visible and targetable.

Built Debug and Release with GCC. Checked 24 screen regions across Green, Tan and spectator captures using empty and half-loaded trucks, queued sites and active construction. Repeated the health capture comparison and ran the muted teams, builders, foundations, groups, squads and controls checks. All passed.

### Low command camera

Lowered the orbit limit from 31° to 6° with automatic clearance over rising ground. Sky drags pan at the pivot scale and sky zooms stay centered. Off-map clicks cannot assign a destination or rally point. Rendered four soldiers and a tank on Test Range through a muted SDL middle drag. At minimum zoom the camera dropped from 9.93 m to 2.02 m, lifted to 15.37° on a slope and returned to 6.02° on the reverse angle. Added low-angle projection, zoom, drag and slope checks. GCC Debug and Release builds and the camera, groups, lines, controls, teams, builders and range simulations passed.

### Direct possession transition

The camera now interpolates directly from the current orbit eye to the live unit view. Rotation and lens use the same easing curve. Terrain clearance can raise the path over a ridge. Entering and returning share the same reversible timeline. Added straight-path and pitch checks at low and overhead angles. The muted Test Range capture tracked a continuous descent from 2.024 m to 1.650 m with a midpoint of 1.837 m. Inspected approach and first-person frames. Both GCC builds and the camera, debug, controls and teams checks passed.

## 2026-12-27 — Team fog of war

Started from game `2f5880e` and simplegl `48c98e3`. Used the [Empire Earth manual](https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/254760/manuals/EE_Manual.pdf?t=1779813922#page=71) as a reference for the distinction between unexplored terrain, explored land and current sight. Checked the user-supplied Army Men RTS `base.x` object configurations for `SeeingRange`. The [sight table](GAME_DESIGN.md#fog-of-war) uses those values where applicable. Chose comparable values for the plane, airfield, tents and door. Checked OpenRA's local shroud implementation for how it separates exploration history from visibility. Kept the implementation and data structures specific to this project. No third-party code or media entered Git.

Game `7eed8d8` and simplegl `43ab428` added independent team maps, shared observation for allies, a local filtered mask and a generic optional planar overlay. The current map governs all control modes, combat decisions, HUD and minimap, muzzle flashes, rounds, explosions, debris, spatial sounds and construction. Unknown territory remains a valid move destination. Opponents scout, can send empty trucks to seek deposits and can plan against public starts before anyone has seen the HQ there. Remembered PLASTIK can be gone when a truck returns.

### What testing changed

- A sniper firing from beyond team sight must still provoke a defense. The anonymous bearing in `6ac81aa` sends a patrol without disclosing the shooter's location or identity. Capture the witness mask at launch. Discovering an attacker while a shell is in flight cannot rewrite the initial report. `d265954` restricts depot delivery observations to witnesses.
- `e6b529d` fixed bright edges outside the playable square, construction previews over uncharted ground and pieces thrown across the boundary. `44c2aa8` uses a packed four-word span for a mirrored pair of rows. `4d0f9af` compares decisions in worlds with different hidden opponents. `5c29671` gives selected haulers hollow minimap pins for remembered sources.
- Shading the entire yard left avoidable submissions. Game `029693e` and simplegl `711f76e` let the renderer skip whole ranges. A first pass kept the area below the camera even over uncharted land. Testing the explored area first removed those draws while retaining hills in front of visible terrain. All 45 saved frames across three maps matched the uncropped rendering pixel for pixel. A close overhead view of an unseen HQ submits zero yard triangles. See the [performance measurements](PERFORMANCE.md#team-vision-and-hidden-geometry-on-27-december-2026).
- `c649919` follows a stray for 188 m through a third team's view. The reticle cannot use the unseen victim to find the range. The tracer appears and disappears at the two boundaries and the hidden impact still kills the intended fixture. `1a544ea` gives an armed mine the observed 24 m radius until it is swept or detonated. Its owner sees the road. Other teams still need a sweeper to see the mine.

### Verification

Both the default Debug executable and the Release game were rebuilt with GCC. The muted game passed all 139 checks in Release and all 139 with GCC AddressSanitizer and UndefinedBehaviorSanitizer on the game and harness. Leak detection was disabled for the renderer exercise. The seven sibling library tests passed. Repeated the 14 documented focused cases on the default Debug build. Checked the actual Debug menu, all four team views, an unscouted center, F5 observation, Sarge possession, return, pause and menu exit with X11 input under Xvfb. No audio device was opened.

Across all 24 shuffled assignments on each of the three maps, `sight`, `intel`, `blindraid` and `fogdraw` passed 288 cases. Repeated `sight` across the 72 assignments after adding armed mines. The additional moving-shot test passed across 24 Test Range seeds. Ambush, ridgeline and hull-down responses passed 60 exercises over Hill and Hose, five difficulty levels and two seeds.

All five loopback exercises passed under protocol `0x434e5143`. The eight-player runs reached 7,201, 4,801 and 3,601 ticks. Host and guest agreed on Hill at 60,257 ticks and Hose at 38,586 ticks, including a third player taking and releasing Blue after replay. These use trusted clients that simulate every army. Visibility limits gameplay and rendering. It does not hide the world state from modified clients.

Four-AI Conquest results with the final mine rules follow. Each original map retained 42,960 PLASTIK and Test Range retained 83,280. Each table entry gives the winner and final simulation tick at 60 Hz.

| Difficulty and seed | King of the Hill | A Hose Too Far | Test Range |
| --- | --- | --- | --- |
| Normal 123 | Gray 56,177 | Blue 46,691 | Gray 132,411 |
| Hard 333 | Green 41,733 | Tan 56,197 | Green 125,782 |
| Very Hard 355 | Gray 69,611 | Green 47,903 | Blue 128,871 |

The nine games ended naturally. On Test Range, the Normal match extended from 100,998 ticks to 132,411 after mines gained sight. The two higher-difficulty samples finished at their previous ticks. Use more seeds to evaluate balance.

## 2026-12-27 — Command and direct view fog

The command camera now clears to black at every pitch. The same black covers all unseen terrain and the minimap, including places the team remembers. Direct control keeps the original light blue sky and fog. Possession blends both color and remembered terrain opacity using the camera curve. No sight, AI or LAN state changed.

GCC Debug and Release built. All 18 focused vision, camera, controls, debug and minimap checks passed under muted Xvfb. The stationary mask check exercises both directions of the switch. On all three maps, the low orbit returned to the same image after possession, the two halfway images matched and the first-person frames matched the previous build pixel for pixel. Unseen shots and blasts produced the same black frame as an empty location.

## 2026-12-27 — Terrain follows current sight only

Removed the explored grid, the intermediate opacity for visited ground and the matching texture history. The terrain draw bounds contract when the last scout leaves. Both cameras and the minimap use the same current sight mask. Direct control keeps the light blue background and command keeps black. HQ shortcuts now use confirmed base reports. Scouts check off the same 24 m destinations in the same order. LAN protocol `0x434e5144` checks remaining destinations instead of a second terrain grid.

Muted captures on all three maps matched pixel for pixel before and after a second scout visited, in first person, low orbit and overhead. In the Hill first-person check, the scout raised the frame from 35,524 to 60,826 triangles and withdrawing it returned the count to 35,524. The full 139-case Release suite and all five loopback LAN checks passed. Normal four-AI matches on seed 123 reproduced every per-second CSV row from the previous Hill, Hose and Range runs.

The old focused checks always used the fixed spawn layout even with an explicit seed. Corrected the harness and tested all 24 permutations. Six Hill layouts put the HQ near the original range probe. Moving the probe away from home exposed an asymmetric garage snap at minus 60 m. The fixture now uses a snapped 62 m center on either side and checks the outside corners separately. All 288 combinations of sight, intelligence, blind raids and rendered fog across three maps passed.

## 2026-12-27 — Radar towers

Game `08f29fa` adds a one-cell lookout for 65 PLASTIK. One dozer needs eight seconds of work. The tower has 50 HP, no attack and a 125 m sight radius. The guard tower costs 75 and sees 81 m. The extra sight trades firepower for advance warning. The cyan minimap outline works across changes in elevation and never exposes ground during placement. The team's current sight updates on completion and loss.

Converted the dish from the local `army_hq_3.god` into a standalone, team-colored four-part rig with the 2.5-second rotation. The separate five-part airfield and garage conversions matched their existing files byte for byte. The local runtime file is `assets/models/radar.glb`. See [local prototype media](TESTING.md#local-prototype-media) for conversion and staging. Use LAN protocol `0x434e5145` on all peers.

Eleven four-commander Release matches ran to a single surviving HQ. Tested Normal 123, Hard 333 and Very Hard 355 on all three maps, plus Easy and Very Easy 123 on Test Range. The per-tick ledger conserved 42,960 PLASTIK on Hill and Hose and 83,280 on Range. In one-second samples 36 of 44 armies completed radar. Of those, 26 peaked at one tower, nine at two and one at three. The median first sighting was 183.5 seconds. Twenty armies used forward radar and 22 used home radar. No team had more than one at home at once. These samples check spending and timing. Human opponents may find different ways to use the range advantage.

Both forward depot tests initially expected walls immediately after the ammo tent. They now verify the paid radar, duplicate suppression, walls, both ramps and another successful delivery. A pause test that missed its expected state on a shared X display passed in isolation. The full Release suite passed twice on independent Xvfb displays, 140 of 140 each time. Ten focused Debug checks passed. All five muted loopback exercises passed, including completed AI matches on Hill and Hose at ticks 41,871 and 29,406. The extended Test Range exercise verified a remote player's order and the resulting radar sight on all eight peers. Inspected muted captures of the rotating dish, fog boundary and placement. Launched the Debug binary with `--debug --mute`, placed and selected a tower on Range and exited via the pause menu.

## 2026-12-27 · Two resources and factory progression

Used the supplied PC skirmish configuration files for costs, prerequisites, construction times, starting banks and deposits. Added three separate animated HQ rigs. Barracks and garages keep local upgrades. The AI plans advancement, repairs and recovery against both banks. A first experiment had no Super garages in 32 teams. Reserving research and placing upgrades behind one paid unit brought that to 28 on the same seeds after 15 simulation minutes. One expensive side effect was repair starvation. Production savings now leave emergency repairs available.

The 142-case muted mission run passed in Release. All five loopback exercises passed, including the two AI games with late replay and departure. A direct comparison between the GCC tables and the PC configs checked 27 shared entries, eight starting banks and 34 supply objects. Rendered the three HQ levels, both local factory upgrades and a 960-pixel-wide construction menu. The dual ledger found a door conversion error under the new prices. The retrofit now preserves the value of the original walls. The shelter drill no longer depends on an early truck taking the final rocket. Both crews have to repair at least 100 HP during the volley and finish restoring HQ afterwards.

See [prices, unlocks and map totals](ECONOMY.md). Private converted assets were staged locally. No game media is tracked.

### HQ 3 and support orders

The PC manual and the radio constructor configuration place the Radio Operator in the final HQ tier. Added the operator and the five-soldier drop, magnifying glass and bombing run. The LAN test exercises the purchase, cancellation, targeting and five landings. Gray spent 200 energy on all eight peers. Prices and timers now match 31 PC entries. The new tests cover direct aim, visibility, early launch, resource recovery and cleanup. A centered strike uncovered a zero-length physics ray in splash damage, now skipped.

The Paratrooper's default pose exactly matches its bind pose. Retaining a constant channel keeps the rest clip in the converted GLB. Checked the first-person grips, landing, support HUD and aerial effects in muted GLES captures.

Nine seeded four-AI runs across the three maps, with a limit of 25 simulated minutes per run, reached HQ 3 on 35 of 36 teams. Seventeen teams trained an operator and requested support. Five teams landed Paratroopers. The resource recount stayed balanced on every tick. The broader mission checks needed one fixture update because the new radio command occupied the previous first invalid training code.

### Minelayer production

Added the two remaining traps in the supplied skirmish configuration, with the local glue bottle and thumbtack art. Both use the existing placement cooldown, detection and disarm process. Ground units shed glue over 15 seconds. A sweeper can prevent activation on the same tick. The special trap test checks the two resource balances, fire restrictions, possession, slowing, target filters and sweeper clearance. Checked all three models and the glue effect in a muted GLES session. Thirty-three price and timer entries match the original data.

### Barbed wire defenses

Added drag placement and queued corners for the 50 P, five-second wire posts. Strands use a pair of textured strips, Jolt pass groups and team-specific infantry and vehicle routing. Unchanged links keep their collider when another building changes. The tower planner can fence an exposed flank after protecting its front and checking the hauler routes. Fitted the expanded troop and structure lists above the debug bank buttons.

The crossing drill drives allied and enemy vehicles, moves two Jolt soldiers, shoots through a span and destroys the middle post. Checked the placement ghost, close-up wire, tower joins and debug cards in GLES. Eight peers completed 3,601 Test Range ticks with a remote queued fence, thumbtacks, radar and radio drop. Protocol 0x434e5149.

Nine four-team runs across all maps and five difficulties reached HQ 3 on 34 of 36 teams. Thirty-five armies built a working fence and 30 fielded a Super garage. Five matches finished within 35 simulated minutes. All runs retained both resources in the ledger, including consumed energy.

Replayed the four long matches through to a win. The longest took 259,526 ticks on Test Range. Updated the click tests to locate blueprint cards by type after the palette grew, and the two forward depot drills to verify the extra flank posts before driving a loaded truck back. The two click cases and both outpost cases passed on rerun.

### Repeatable PC comparison

Added an offline audit of the compiled game against the supplied PC data. All 35 prices match, including the 60 P that belongs to each Paratrooper. Twenty-eight independent gates matched across 27 combinations of factory levels. Both original maps matched all four starting banks and 38 placement records, including the four Hill gnomes. Test Range passed its rotation and total checks. Deliberately changing only a temporary copy of Hill's first battery to PLASTIK caused the audit to reject row 13.

### Upgrade and cargo readability

A close camera put the old HQ label across the level-three dish. Factory selection now uses the current GLB height and completed attachments while damage and construction retain their own volumes. Labels can move below tall factories. The shared picker works before the first font bake. The truck's existing load mesh takes the same cyan tint as the energy beam. Verified all three HQ levels, both factory upgrades, a mixed selection and side-by-side truck loads in muted GLES. Twelve focused cases passed, including the added low-angle click checks.

### Building recovery

The PC manual describes returning half the resources when a player melts an obsolete building. Added a single-building Melt action and Shift+Delete. Paid upgrades add to the quote. Damage reduces it. Outstanding orders are refunded separately. The remaining PLASTIK becomes one collectible stain. Ordinary Delete retains its demolition behavior.

On a half-damaged 200 P / 150 E radar the owner received 50 P and 37 E and a truck could recover the other 50 P left in the structure. A Super garage returned 400 P plus the 200 P and 250 E from an unshipped tank. Checked the reverse pour in rendered frames. All eight peers finished 9,901 ticks with an enemy sale attempt and competing requests for the same Tan factory. Protocol now uses `0x434e514a`.

The model converter now accepts an optional staging directory. Rebuilt 57 outputs under the ignored build tree while keeping the supplied archives and extraction tree untouched. The three previous factory and AA exports differ only by an unused constant rest clip. They still load the named operating clips.

### Emergency funding

A prepared paratrooper drop reserves five roster slots and 500 P, enough for a new depot. The commander can now refund pending support in an emergency and melt spare lines as a last resort. It protects the best working line of each type, checks the whole replacement budget before dismantling anything and holds back the emergency reserve before ordering new support. A launched strike remains independent.

The selloff exercise offered a 650 P recovery against a 651 P need. The team kept both the upgrade and its pending request. It then recovered the 500 P reservation when that alone sufficed. With its only truck destroyed and both banks set up for a shortage, a spare barracks funded a new truck and a real delivery while the Super barracks stayed operational. All 13 selected recovery and support exercises passed.

### Energy routes and commander comparison

A depot on an energy-only route was invisible to parts of the outpost and guard planners. They now count unloaded cargo of both kinds when measuring traffic. The two banks and delivery statistics stay separate. The commander comparison now checks both starting totals for each map and includes energy deliveries, HQ timing, support and wire activity.

The energy-only drill collected 300 E and 0 P in 74.1 simulated seconds, opened an armed outpost, trained a guard and checked another delivery after adding the wall and wire. A scouting truck briefly covered a blind sector, so the drill now waits for a return to the lane before checking radar demand. Added fresh salvage to the scrap fixture to test driving through the completed defenses even if the original piles are already empty. All three outpost drills passed. The comparison tool completed a seven-minute sample on each map and all 35 scripted supply setbacks across five difficulties.

### Funding radio support

Nine four-army matches with the previous emergency reserve policy produced nine operators and no paratroopers across 36 teams. Cheaper orders usually spent a delivery before the next truck started home. Giving the operator priority over optional recruitment, then allowing two loads to accumulate during steady deliveries, got 23 operators and two teams using drops.

The final planner lets airborne commanders with multiple trucks wait for one more delivery. Only PLASTIK renews the 20-second hold. Under attack or without recent deliveries the planner counts at most one load that is actually returning. The supply reserve stays protected. The new `radiobudget` test checked both purchases with exactly one load to go, then verified that a delivery of energy alone allowed the cheaper magnifying glass after the hold expired.

All nine final matches ended with one HQ left after 38,002 to 243,484 ticks. Ran Normal 123 and Very Hard 355 on all three maps, Easy 432 on Hose, Very Easy 231 and Hard 125 on Test Range. In one-second samples, 34 of the 36 teams reached HQ 3, 34 completed a Super barracks, 32 completed a Super garage, 21 had a Radio Operator and a support request, and seven deployed paratroopers. All 36 spent energy, 33 delivered energy, 28 built radar and 20 built airfields. The simulation recounted PLASTIK and energy each tick. The sample checks feature use and completion across difficulties. It does not measure competitive balance.

Passed all 35 scripted supply losses on Hill with seed 333. The Release mission suite and the GCC AddressSanitizer and UndefinedBehaviorSanitizer build each passed all 150 cases. Sanitizers covered game and exercise sources, with external libraries uninstrumented and leak checks disabled.

### Playthrough and LAN verification

Rebuilt the GCC Debug executable in `build/` and the Release executable. The local model and layout copies match the source files. The compiled comparison with the supplied PC configuration passed 35 prices and times, 756 unlock decisions, both truck limits, eight opening banks, 34 resource placements and four scenery records. The separate Test Range passed the symmetry and total checks.

Muted keyboard and mouse runs on Test Range started at the main menu. Paid for a dozer, built a barracks, upgraded HQ, built a garage and upgraded HQ again. The production cards, model changes and bank deductions matched the completed buildings. Ordering a truck to the robot showed 150 E in the bed. In one exposed start raiders killed the operator before launch. The energy returned and the support card cleared. In the defended start the debug palette added towers for protection. Hired the operator through the normal HQ card, ordered the 500 P / 200 E drop and aimed it at 1×. The five landings raised the count from six to eleven and the canopy cursor showed 40 P. Exited through the pause menu. These runs used Xvfb and software rendering.

All five muted loopback exercises passed with protocol `0x434e514a`. The eight peers completed the 9,901-tick Conquest, 7,201-tick co-op and 3,601-tick Test Range drills. The two late-join AI matches on Hill and Hose ended at 50,057 and 60,384 ticks respectively. A second physical machine and a hardware GPU were not part of these tests.

## 2026-12-28 · Infantry melee and escape

Started on `feat/infantry-melee` from game `2fea4ea` with simplegl `711f76e`. Implemented a shared on-foot strike for direct control, autonomous squads and LAN. Tap or hold V. A fresh empty click also works, except for the radio. A loaded gun still fires on left click. Hits require a target at contact. Cover, height, hostile wire, facing and team sight matter. Victims can trade lethal hits. Direct control can change mid-swing.

The first six four-commander trials on Hill, Hose and Test Range produced only two contacts over 90 simulated minutes. Troops sometimes passed within a step without reacting. Testing a real step during wind-up exposed an overlap when two opponents advanced together. The second soldier now braces. A Grunt approaching from 2.12 m covered 0.59 m in the fixed-step test. A defender that backed away avoided the hit. Repeated the three maps on Normal with seed 731 and Very Hard with seed 100 using a 25-minute cutoff. Both Hill games finished. The other four reached the cutoff. Five blows landed across these six ranged battles. The controlled duels exercise the close-range behavior more often.

A dry Grunt on Hill broke the 14 HP post in a four-post wire enclosure in seven strikes, reached a tent, reloaded and headed back to its guard point. On Test Range the original clearance margin hid walkable ground between tight walls. Marking the central stack and arms directly restored the route. The final trial covered sixteen arrangements with both individual soldiers and small squads. All 80 runs opened a gap. Every soldier rearmed in the 32 runs with a tent. A second set of sixteen nested layouts initially failed because no single break led all the way to supplies. A bounded flood now distinguishes a small enclosed pocket from an open route. All sixteen rearmed. Choosing the next row ahead cut the thickest escape from four destroyed sections to three. The regression cases check 48 hits on three rows, 26 on a wire-and-wall pair and 25 on a closed door. Existing PLASTIK and energy checks still balance.

Baked 26 original skeletal actions across eleven local uniforms. Each kit has two attack directions. First-person hands and world meshes use the same tracks. Contact holds for two ticks, rocks the victim’s shoulders and emits short team-colored flecks. The 11 updated GLBs grew by 242,396 bytes combined. Rebuilt the GLBs and all four new WAVs twice from local source material and checked byte equality with the copies staged by both builds. The [conversion notes](TESTING.md#local-prototype-media) describe the inputs. Mixing the four cues in memory at 48 kHz gave peaks of 0.269 for air, 0.694 for a body and 0.754 / 0.708 for hard contacts. Automated testing remained muted.

Verified GCC Debug and Release builds. All 162 mission cases passed in Release and under GCC AddressSanitizer and UndefinedBehaviorSanitizer. The final Release run split the same cases across four displays. The sanitizers covered game and test sources, with leak detection off and dependencies built normally. Muted SDL runs exercised the main menu, Test Range, C, V, left click with empty hands, the pistol and bazooka, Tab and the exit button. A local 54.15 s recording at 1280 × 720 and 60 fps shows 26 hits from both views, two armed Grunts choosing melee, and a Grunt escaping wire. The movie and converted media remain outside Git. See the [paired rendering measurements](PERFORMANCE.md#infantry-melee--28-december-2026). The rebuilt benchmark recorded 14,880 contacts over 1,800 ticks with no tick over 16.667 ms.

The Scorch test initially allowed two mine sweepers to fight before Scorch fired. The observed fuel count was still 60. The three test bystanders now hold position and the test rejects melee contacts while measuring the stream. The production audit still passes all 35 prices and times, 756 unlock states, cargo limits and map checks.

All five muted ENet loopback exercises passed with protocol `0x434e514b`. The three eight-player cases ran for 9,901, 7,201 and 3,601 ticks. On Test Range, a remote Tan captain used both melee input paths and every peer checked the same four HP lost by Green. The two late-join AI matches finished after 61,077 and 105,027 ticks. Two physical computers and listening on an audio device remain manual checks.

## 2026-12-28 · Contested field kits

Added paired supply drops inspired by the three bonus types described in the supplied PC manual. Cases use original procedural art and sound. The first Hose test missed a pair because the midpoint sat deep in the creek. Snapping to the permanently connected road mask before looking for a free site gave two valid arrivals in each of 12 waves on every map. Ground squads can target a case from either view of the map. One nearby AI fighter can divert without losing its assigned task.

GCC Release passed 167 mission cases. All five muted loopback tests passed on protocol `0x434e514c`. The two late-join matches finished at ticks 53,697 and 71,181. The offline mixer verified that the local SFX gain scales the opening cue and that replay and rival pickups are silent. Inspected close, distant, contested, descending and first-person views using a hidden GLES window.

Twelve paired four-AI runs used Normal 731 and 471, Hard 109 and Very hard 100 on each map. The original build completed four before the 25-minute cutoff. With cases, five finished. Both versions retained the full economy at every tick. Test Range still had survivors in every match at the cutoff. This small sample motivates looking at assault behavior separately.

## 2026-12-28 · Marching columns

Long raids now pace faster vehicles against the median ground unit. One stuck soldier cannot hold up the column. Guards, urgent counterfire, air strikes and medical detours keep their own movement rules. The march fixture measured 118.4 metres moved by the jeep and 98.1 by the middle soldier in 20 seconds, with the slowest member over 108 metres behind the leader.

Nine paired four-AI simulations sampled every second until victory or 25 minutes. On Test Range, 64 of 143 waves got within 60 metres of the objective compared with 53 of 144 before. At that point the mean lead over the middle member fell from 119.6 to 26.5 metres. Hose went from 40.1 to 18.1 and Hill from 28.9 to 18.3. The number of Range waves coinciding with at least 50 HQ damage stayed at four. Keeping the column together helps arrival but the next problem is fighting effectively on contact.

GCC Release passed all 168 mission checks and the five muted LAN exercises with protocol `0x434e514d`. Both late-join matches concluded, at 31,249 and 63,331 ticks.

## 2026-12-28 · Attack-move

Press F and right-click a destination to advance under fire. This goes to a fixed point even when the click lands on an enemy. The squad stops for an open shot and carries on once the contact is lost. New cards expose attack-move, patrol and hold. Sarge can participate under an explicit order. F still toggles repairs for builders. A dry vehicle keeps rolling and a grenadier closes until a throw is possible.

The new exercise hid an enemy, established contact and broke it again. The Grunt fired once and resumed to 107.9 metres from an initial 100 on the Z axis. Sarge moved at 38 metres and braced for a grenade at 22. Inspected six muted GLES views showing the toolbar, command lines and a live engagement. All 169 Release cases passed. Five ENet loopback checks passed with protocol `0x434e514e`, including an advance across all four words of Tan's selection mask. The two AI matches with a late join finished at ticks 47,633 and 53,644.

In nine paired AI trials through 25 minutes the two Hill matches and two of three Hose matches finished. On Test Range the four runs went from 13 surviving teams to ten. There were fewer arrivals within 60 metres of the target, 42 of 125 waves versus 64 of 143. Waves coinciding with at least 50 damage to the target HQ rose from four to nine. A wave and damage can coincide even when another army fired the decisive shot.

## 2026-12-28 · Clearing a route and holding a breach

An attack-move can shoot an enemy post or sandbag across its march. Checking the finite wire span also lets a Grunt leave a parallel fence alone. The test soldier shot out one post, moved past Z 121, left the other post at 20 HP and preserved both economy totals. Dry troops retain their physical melee fallback.

Normal and stronger commanders can press on with less than half a wave left when at least three survivors near a visible HQ outweigh the visible defenders. An invasion at home cancels this exception. A tower on the approach tipped the fixture back to withdrawal.

Tried three other ways to reduce late stalemates. Ignoring all posts as strategic targets reduced successful attacks. Reserving the next delivery for more hardware after every failure cost too much at the creek. Dispatching reserves in pairs helped some shorter battles but six of 21 four-AI matches finished in 25 minutes with it, compared with ten without. Kept the existing reserve policy. The comparisons include the original nine scenarios plus Normal 211 and 145, Hard 862 and Very hard 672 on all maps. Only one of the eight Test Range matches finished within the cutoff with the retained approach. It remains the long-distance stress map.

GCC Release passed all 171 checks. The five loopback tests passed with protocol `0x434e514f`, including late joins ending at ticks 32,738 and 47,598.

## 2026-12-28 · Return to a solo match

The supplied PC manual lists F9 and F10 on page 9. Added local quick save and load with those controls, a Continue card on the home and map screens, separate debug and ordinary slots, atomic file replacement and a cancellable restore. Resume opens paused. The harness creates disposable profiles.

Saved at two minutes with 4,683 orders, including mouse aim and movement, on all three maps. Each file used 207,176 bytes. In three separate four-AI runs the 12-minute save restored tick 43,200 and matched the original through tick 50,400. Reconstructing the three long games concurrently under Xvfb took 14.5 s on Hill, 15.5 s on Hose and 19.1 s on Range, plus about 1.1 s each for world setup. Save size tracks input count. Restore time tracks the cost of simulating the battle.

Inspected the pause buttons, progress bar and Continue cards in hidden GLES captures. A separate muted X11 run saved Sarge from first person, returned to command, restored from the pause button, saved from command view and continued after disconnecting. The sandbox test also rebuilds a drag of wall segments, a door and diagonal wire. All 173 GCC Release cases passed.

Both restore tests also passed an SDL cancellation and retry. The five LAN exercises passed with local saves disabled and empty solo journals on all peers.

## 2026-12-28 · Idle solo pause

The old loop froze time but still submitted the battlefield on every paused frame. A solo pause or finished match now waits for an SDL event after presenting the frame. Local menus wait the same way. Resetting the frame clock after the wait prevents elapsed pause time from entering the simulation. LAN continues polling.

The [paired idle measurements](PERFORMANCE.md#idle-solo-menus-on-28-december-2026) showed process CPU of about 0.03% in the hidden GLES window. Muted regression checks covered both saves, the two large maps, core input, controls and a visible X11 run with slider drag, keyboard adjustment, window resizing, fullscreen and resume.

## 2026-12-28 · Solo traffic on restore

Inspection of the traffic rule exposed a local input that can change movement even with no command. A selected soldier stays in place when another ally wants to pass. Format 2 records changes to the solo selection mask at tick boundaries. Reproduced a selected blocker holding position until deselection, then checked that the restored battle matched five seconds beyond the save. Repeated the two-minute shooting and movement test on all three maps with the additional selection event. All three files used 207,220 bytes and matched the subsequent simulation.

## 2026-12-28 · Routes with mixed engagement orders

Shift-right-click appends up to eight more destinations in the world or on the minimap. F before the click makes that leg a fighting advance. Numbered green and orange waypoints display the longest selected route. Reviewed six rendered stages and moved the pin drawing after the lines so the numbers stay readable.

All 175 Release checks and all five LAN exercises passed on protocol `0x434e5150`. A Grunt turned twice, paused to fire and continued. A friendly clinic blocked Sarge's next point, so he found an open cell and moved on. Ground vehicles and the helicopter finished within a meter. The fighter settled into a 14.1 m orbit. The eight-peer Test Range checked both queued actions on remote slots up to 127.

## 2026-12-28 · Centered ranks

Large mixed formations used to stretch beyond the click, particularly with vehicles in the squad. Ordered ranks now follow the approach, reserve distinct positions and fit inside the edge. The previous stop sets the orientation of each queued leg. Tested a helicopter turnaround at the flight limit and a full armored column. The existing shared-field test uses a longer obstacle so the centered approach still requires pathfinding.

All 177 Release cases and five LAN exercises passed on protocol `0x434e5151`. Repeated the new `ranks` case on Hose and Test Range. Reviewed squad movement in six GLES captures. See [measurements](PERFORMANCE.md#formation-spacing-on-28-december-2026) for the 12,000-click stress test.

## 2026-12-28 · Squad controls and command view

Ctrl-click selects the same infantry role or vehicle type on screen. Ctrl-Shift-click keeps the rest of the current squad. Double-tapping its number or pressing Space fits the selected points into the usable camera area, up to the overview limit. Oversized groups keep the original paging action. The controls test includes a high-index pick, a full squad, other teams, off-screen units, vehicles and two pages of grenadiers.

Reviewed six matched GLES captures of a 64-unit column before and after grouping movement lines by shared path cell. Zoomed-out selections now leave tiny soldiers visible, while large vehicle silhouettes keep four corners. The medic jeep hint now lists only its actual patients. Passed the input, camera, combat, traffic, restoration, selection, minimap and fog checks. All changes use existing orders.

## 2026-12-28 · Fire past stalled armor

Direct assault orders now let an outer rank close on a visible enemy when it reaches its formation slot without a shot. An infantryman about to hop after three stalled decisions first tests a local step around an allied chassis or another soldier. The original route, target and ability to jump at terrain edges remain. Tested the alternative of compressing attack ranks and kept the reactive approach. In the [measured stress scene](PERFORMANCE.md#fire-team-movement-on-28-december-2026) more than twice as many Scorch troops found a shot at the barracks.

All 179 Release cases passed. The independent moving-target check with a hold order on another flank saw 56 of 56 attackers fire. Five LAN matches passed on protocol `0x434e5152`, including late joins on Hill and Hose. Both AI matches ended with a single standing HQ.

## 2026-12-28 · Choose a solo army

The local PC manual's pregame color choice fits solo Conquest. The briefing now assigns a command team while the match seed assigns the four starts. Checkpoint format 3 remembers the initial choice, so switching to a different team in debug still replays from the same opening.

Verified all four hotkeys, mouse selection, visible HQ ownership, Sarge possession, AI participation, loaded orders and five more simulated seconds for Green, Blue and a Gray sandbox that changed to Tan. A muted X11 game selected Gray on Hose, saved in first person, restored from the pause panel and continued from the briefing after a disconnect. Rechecked randomized starts, shared seats, both larger maps and debug switching.

## 2026-12-28 · Battle debrief

Replaced the click-anywhere restart overlay with a team comparison, three inspectable graphs and explicit buttons. Enter starts a fresh solo game with the same map, difficulty and color. The host can return to Multiplayer. Clients can disconnect. The report captures its own small sample series, including during replay.

Watched the end of a four-AI Very Hard Hill game at tick 53,493 with 180 samples. Blue won after Tan, Gray and Green lost their HQs. Checked a second renderer run with the pointer over all three curves. An early Tan defeat showed an artificial slope from the start to the last tick. The graph now drops vertically at elimination. Two separate X11 games went through defeat, graph inspection, a live rematch, another defeat and back to the briefing. Verified `core`, `conquest`, `draw`, `debrief` and identical graph samples after restoring all three checkpoint cases.

## 2026-12-28 · Siege crews and assault objectives

A Hard Hose game with seed 109 saw 22 raids enter the last 65 m by minute 25 and all four HQs get back to full health. In six baseline matches, raiding mortar crews fired 166 of 323 bombs at troops or vehicles while still more than 80 m from the destination. Four bombs were aimed at the designated HQ. In the same six games with the final changes, 32 of 181 were aimed at HQs, 77 at guns and 72 at other designated structures. Simply sending everyone after HQ changed four finishes to two in the first nine trials. Keeping rifle screens until sight, ignoring unrelated fences and saving scarce ammunition worked better. The original PC manual describes mortar men as structure attackers. We use that role on AI raids while keeping direct fire orders, defensive reactions and emergency breaches.

Ran matched four-AI missions from the camera-independent mission loop with a resource recount each tick. The 25 minute limit is a test cutoff. Normal 471 and Very Hard 100 ran on Hill, Normal 471 and 731 and Hard 109 on Hose, and all four pairs on Test Range. Added Normal 145 and 211, Hard 862 and Very Hard 672 across the three maps for 21 tuning runs per build. The separate 12 held-out runs used Normal 283, Hard 357 and 1986 and Very Hard 1083 on all maps.

| Matches finished by 25 minutes | Before | After |
| --- | ---: | ---: |
| Tuning set | 7/21 | 12/21 |
| Fresh seeds | 5/12 | 10/12 |
| Hill, both sets | 6/10 | 9/10 |
| Hose, both sets | 4/11 | 10/11 |
| Range, both sets | 2/12 | 3/12 |

Twenty games ended sooner, four took longer and nine reached the cutoff on both builds. Range remains the hardest map to finish. These counts measure autonomous pacing with finite supplies and ordinary fog. Human opposition and real-network latency need separate playtests.

Confirmed the 182 muted mission checks and all five loopback exercises on protocol `0x434e5153`. The AI matches with takeover finished in 77,309 and 135,425 ticks. `siegecrew` covers a tank intercept, tower bombardment, two fence angles and team takeover. `breachhead` also verifies that a closer depot does not distract the rifle escort.

## 2026-12-28 · Squad controls

The original PC manual describes four clickable squads. Added a compact panel for all nine existing shortcuts. Its numbers and the keyboard share one action. Default groups page through a large army. Shift merges selections up to 64. A saved squad no longer silently acquires recruits. A released slot loses its assignments. Ctrl + right click restores the role including new arrivals. The command code and fixtures now name actual hotkeys instead of internal bits. Quick save format 4 records which keys are manual per team.

Ran 183 muted cases including mouse, keyboard, casualty, panel visibility, solo saves and group overflow. A Gray Hose X11 test saved, added a truck, restored the role, loaded and focused the saved group. The first F11 capture showed a stale tooltip after the window moved under a stationary cursor. Window changes now refresh HUD coordinates. The second run tracked the building under the pointer immediately.

The first LAN rerun was interrupted at the crew stage. A fresh complete five-exercise sequence passed with the same takeover checksums. Squad bindings have no wire fields. A player command sends only the chosen members.

## 2026-12-28 · Reinforcements

Extended the rally flags described on page 14 of the supplied PC manual. A barracks, garage or airfield can feed reinforcements directly to a friendly leader, including a possessed unit. Another option sends recruits on a fighting advance. A mixed HQ keeps its own fixed flag. Each incoming guard fills a free place around the leader. In the initial ground capture the flag obscured Sarge at a distance. The cyan pointer now floats above the model.

All 184 muted exercises passed. The new case trains from two barracks, follows a possessed Sarge, replaces a fallen escort, loses Sarge, forces a fixed flag through an occupied point and deploys a jeep and plane from separate lines. The resource recount passed at both stages. All five LAN exercises passed on protocol `0x434e5154`. The eight-peer match checked that three selected buildings could share a ground flag, then hold three different orders. The AI takeovers finished at 77,309 and 135,425 ticks.

## 2026-12-28 · Multiple fronts

The map controls on page 14 of the supplied PC manual suggested making under-fire markers interactive. Up to four local hotspots are clickable. Press F2 or debug F7 repeatedly to revisit them. Outside the eight-second flashing interval the notification gives the age of each recalled contact. After 45 seconds a report expires. Ordinary troop alerts leave the radio clear. A single explosion affecting several friends does not fill the history.

All 185 muted checks passed, including the in-memory voice test. Fired across 94 m of fog and verified that only the victim was marked. Selection and mission checksum survived clicking and cycling. Inspected six rendered states on Test Range including an urgent HQ warning, four simultaneous locations, active kit timers, first person and a squad fighting under the camera. Replayed the 33 AI trials after the formation changes to escorts. All four-team telemetry CSVs matched their earlier runs byte for byte.

## 2026-12-28 · Lead from the field

A possessed soldier or gunner can direct a squad without leaving the fight. Q calls them over, F sends them toward a visible point under the sights and H stops them. Alt with a squad key recalls that group without changing weapon. The ray follows the actual sight and skips targets beyond shared vision. Infantry, drivers, passengers and uncrewed vehicles retain their own controls. A unit trained to follow the leader joins their next signal.

Inspected six rendered states, including first person and tank orders. All 186 muted exercises passed. The three save cases restored the following squad and reproduced the next 300 ticks. All five LAN checks passed on protocol 0x434e5155, including eight peers issuing follow and hold signals. The two AI takeovers finished at 77,309 and 135,425 ticks.

## 2026-12-28 · Briefing terrain cards

The local PC manual describes previewing a map in the staging room. CMake now draws relief cards from the three playable grids. Choosing one in the solo or LAN briefing shows the slopes, road layout and crossings without exposing team positions or resources. The previews cost about 35 KB on disk and 469 KiB of decoded RGBA while choosing.

Ran a muted X11 executable with just fonts and the PNGs. A file trace confirmed only fonts at home. Mouse, keyboard, Back, co-op, narrow 520 × 780 and a fullscreen resize from 960 × 640 to 1280 × 800 worked on Xvfb with a fullscreen event handler. The Hose, Range and color restore cases passed. A hidden RX 5500 XT startup check took 2.8 ms for the first briefing and 0.4 ms on redraw. The Hose mission then took 1.08 seconds to set up. Rebuilding unchanged inputs did not regenerate the previews.

## 2026-12-28 · Learn through a live opening

The Boot Camp entry in the supplied PC manual suggested an optional guide to building, fighting and possessing a unit. F12 turns it on or off in a solo briefing or live match. The hints and gold corners use actual production rectangles, queues and work assignments. A looted or cancelled plan sends the player back to the next useful action. Successful attack-move and field escort flags follow the real orders, including during solo save replay.

Ran the guided opening in all twelve map and color combinations against live AI with a muted, hidden GLES window. Took Sarge and led the first squad while Super HQ was upgrading. Also exercised the regular 960 × 640 mission fixture on all three maps with a resource recount, an interrupted job and a camera pan away from the barracks. A camera test initially assumed exactly two clicks for every HQ upgrade. The extra minimap trip can move HQ completely out of view. The revised check follows the actual top bar marker in that case. All three solo save checks restored the escort milestone. The guide stays off by default and has no LAN controls.

## 2026-12-28 · Production from the front

Adapted the PC manual's return-to-HQ shortcut to Ctrl+H so H still holds position. Ctrl+N, Ctrl+V and Ctrl+Y recall completed production buildings across the map. Ctrl-click follows the viewport rule for troops. Shift extends either selection. The shortcuts feed the existing grouped order path. All sites keep their own upgrade requirements and queues.

The muted Test Range exercise combined a garage, an airfield and two barracks, then selected a third distant barracks by keyboard. Three friendly lines each received one Grunt, the enemy received none, and demolition removed only the lost factory. Both resource totals balanced. Inspected the production cards, rally flags, shortcut hints and return camera in GLES. The muster, squads, reinforcements, grouped production and Boot camp regressions passed.

## 2026-12-28 · End the graph on the first result

GCC UndefinedBehaviorSanitizer found an overflow in the graph interval during the seven-minute expansion exercise. The harness keeps stepping after Green loses its HQ to measure Gray’s economy. The old recorder appended a final sample on every later tick. Those extra samples kept triggering interval doubling. Ordinary play already stops stepping at the result.

The first terminal sample now closes the graph. Repeating a live sample at an existing tick refreshes that point. The debrief exercise verifies a 3,600-update continuation after defeat and the existing eight-hour thinning case. Both the Release and instrumented runs of the original expansion case passed. Gray still trained 73 units and made 58 deliveries.

## 2026-12-28 · Protect the home road

A scripted opening exposed a weakness in the original Boot camp advice. Calling the entire army to follow Sarge could leave no one at HQ. Tried four openings with the same Normal opponents, seed 6, every player color on every map. Each run used the guided sequence, including an interrupted build, then trained two more Grunts. The scripted player fought on foot, called followers, and sent repeated attack-moves toward the center. The run stopped at local defeat or six minutes. Both resource totals were checked.

| Opening after the HQ upgrade | HQ standing at six minutes | Mean time observed | Total kills |
| --- | ---: | ---: | ---: |
| Send everyone | 0/12 | 210 s | 14 |
| Keep new recruits home | 1/12 | 233 s | 33 |
| Keep recruits and build one guard tower | 9/12 | 337 s | 120 |
| Keep recruits and build two towers | 10/12 | 346 s | 135 |

The tower orders targeted the road toward the center about 19 m in front of HQ, moving to a nearby legal cell as needed. The three maps and four colors share a seed, so these are paired openings, not a win rate. Boot camp now suggests the starting squad and offers the first tower during the HQ upgrade. No structure is free and there is no extra completion requirement.

All 12 map and color openings reached the end of the revised guide through the live HUD. The exercise checks the selection fallback when squad 1 has a custom binding. Green also ordered the tower. The other colors skipped the suggestion. Reviewed the rendered highlight, placement tip and completed defenses on Hose.

## 2026-12-28 · Three rejected Test Range tactics

Kept the siege commander from `b6c49a3`. Compared variants on the same twelve Test Range seeds used in the siege trial. The counters measure attack waves reaching within 65 m and waves during which the targeted HQ lost health. Simultaneous actions can also contribute to that damage.

| Tactic | Matches finished by 25 minutes | HQs lost | Waves near HQ | Waves with HQ damage |
| --- | ---: | ---: | ---: | ---: |
| Current column | 3 | 24 | 151 | 110 |
| Stage a wider flank after failure | 0 | 23 | 155 | 122 |
| Send reserves to catch up | 1 | 19 | 164 | 127 |
| Buy a second mortar on a long failed route | 3 | 25 | 162 | 124 |

More attacks got close in all three experiments. None finished more matches, and the extra mortar increased mean time observed from 1,417 to 1,438 seconds. Keep those changes out of the shipping simulation. A useful next comparison would distinguish losses in transit from losses while already in weapons range.

## 2026-12-28 · Defended opening and save checks

Repeated the six-minute opening with four fresh Normal seeds on all three maps. Green used 471, Tan 731, Blue 145 and Gray 109. In the twelve paired trials, nine HQs survived when the player kept recruits at home and built the suggested tower. Two survived when everyone left the base. The comparison changes both the squad choice and the tower. It cannot isolate the effect of either one alone.

Played the same scripted solo sortie as all four colors on all three maps with seed 6. It included production, rally flags, a queued attack, Sarge, squad signals and 2,400 ticks of direct input. All 12 runs matched after both restores. The second slot write held more than 2,500 recorded commands. Reapplying later orders from the last live save reproduced defeat on the original tick in every case. An eliminated team could not overwrite the live save.

Saved a worker on the exact tick it switched from a paid barracks to a queued tower. Used seeds 41, 58, 75 and 92 respectively for the four colors on all three maps. All twelve restores matched the uninterrupted completion tick, resource checks and checksum. The permanent `savequeue` test uses a smaller site search on Hill. It switched on tick 2,250 and completed on tick 3,508 in both Release and the instrumented build.

## 2026-12-28 · Field command verification

All 189 distinct mission cases passed in GCC Release and again with GCC AddressSanitizer and UndefinedBehaviorSanitizer. Both sets match the complete list in `tools/check_mission.py`. The sanitizer run resumed after its first process group stopped. No test or sanitizer diagnostics were present in the combined results. The game sources and exercise code were instrumented with `-O1 -g1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined`. The linked dependencies kept their normal build and leak detection was off.

On the final simulation, repeated the four-AI 12-minute save on Hard with seed 109. All three worlds matched at tick 43,200 and again at tick 50,400. Reconstructing Hill, Hose and Range took 16.85, 19.01 and 21.31 seconds respectively, plus 1.20 to 1.54 seconds of setup. The three restores ran concurrently with other tests on a single PC. These are loading examples, not a comparison against the earlier timings.

All five ENet exercises passed on protocol `0x434e5155`. The eight-peer runs reached ticks 9,901, 7,201 and 3,601. Two late joins replayed 7,200 ticks and took Blue for another 1,801. Those games ended at ticks 77,309 and 135,425. These checks used loopback. The economy comparison covered 35 price and time entries, 756 production states, both cargo limits, all starting banks and the three map layouts. All runs were muted and used disposable save directories.

## 2026-12-28 · Marking the ground from first person

The real Gray solo run on Hose lost an advance order while looking down along a shared edge at Z = −108. From (−108.72, 1.65, −108), the physics ray missed the ground across five downward pitches. The squad command now tests the height field and checks for visible objects in front of that ground. Weapon simulation remains unchanged. Replaying the captured save accepted the mark at (−100.902, −108). A second save still accepted (130.318, 107.361). Both executable builds were refreshed. Repeat by facing east along the edge with a squad selected and pressing F at pitch −0.208. Recheck sky rejection and a target behind fog.

## 2026-12-28 · Worker routes through crowded bases

Rebuilt the west Hill base from the screenshots. The detour around the bat also occurred with no moving blockers. A tank's extra turning margin sealed two gaps that a worker could use. The old depot approach compared four-direction grid hops. A parked tank could also miss the request to move aside when the ray hit the moving vehicle itself, when only the blade reached the tank or when a 10 m sidestep did not fit.

Measured the same layout on `0058ffc` and `c0e443d` after harvesting the water pistol. The original west depot, towers, barracks, clinic and ammo tent were in the same locations. These are reconstructed positions. No player save was used.

| Trip | Previous distance | New distance | Previous time | New time |
| --- | ---: | ---: | ---: | ---: |
| Bulldozer to the far side of the medical tent | 181.99 m | 71.80 m | 1,024 ticks (17.07 s) | 403 ticks (6.72 s) |
| Truck carrying 150 PLASTIK to ramp entry | 176.20 m | 72.32 m | 1,320 ticks (22.00 s) | 571 ticks (9.52 s) |

The truck approached from the south, delivered the full load and left the platform. The permanent [worker checks](TESTING.md#worker-routes) check platform clearance, unloading, nearby traffic, alternate work faces, repair access, explicit crew orders and automatic crew selection. A separate check compared the projected vehicle hulls to the platforms on both trips. The minimum separations along a separating axis were 1.48 m and 1.45 m respectively.

Bulldozers and trucks now share a pass for the space left free around building platforms. Combat vehicles retain their wider turns. A reverse search compares reachable approaches, allows diagonals with two open flanks, skips long stretches and preserves only clear bends. The reference search in `routes` covers 512 layouts. A separate generated-grid comparison with seed 6 passed 997,170 queries, including 141,268 unreachable ones. The AI can still pay extra to avoid a recent line of fire or a reserved work spot.

Two starting depots on Hill overlapped toys. The new deployment clears both without moving any supplies or changing the HQs. Tested all 24 team permutations on each map. Both ramps were usable and the opening PLASTIK and energy ledgers matched. Another 2,464 synthetic passes varied starting distance, lane angle, tank heading and offset. All workers arrived, the tank returned to its post and the projected hulls stayed separate. These trials used one parked tank with an available pull-off.

Ran four Normal commanders for seven minutes on each map with seeds 123, 333 and 731. Recounted both resources on every tick. For completed construction and repair approaches, the total distance driven plus the final arrival gap exceeded direct distance by 52.3% on the old build (1,150 legs) and 23.9% on the new build (1,161 legs). The matches diverge as building and combat timings change. The nine new runs repeated with identical route traces and final checksums. See the [64-worker benchmark](PERFORMANCE.md#worker-routing--28-december-2026) for simulation cost.

All 192 mission checks passed in GCC Release and again with AddressSanitizer and UndefinedBehaviorSanitizer on the game and harness. Dependencies used their normal builds. Leak detection was off. The Debug executable passed the nine focused checks and a separate muted SDL run with F6 placement, 7 selection, a right-click move and normal exit. Five ENet loopback tests passed. Eight peers reached ticks 9,901, 7,201 and 3,601. The other two matches replayed 7,200 ticks for a late join and ended at ticks 33,904 and 42,872. Protocol `0x434e5156` includes worker route state in checksums. Older quick saves need their original executable. All captures and benchmark artifacts remain private.

## 2026-12-28 · Sandbags beside the robot

Reconstructed the south Hill start from the screenshots. The red robot's 5.1 m vehicle margin and square wall margins closed the only road. In the earlier executable a truck at (−22, 152) held 150 PLASTIK for 2,100 ticks without finding a ramp. A manually parked dozer also drove 10 m on release to find space for a tank.

Measured the fixed chassis including the bed and blade, gave workers a narrower route around toys and followed the connected arms of each wall. A close turn shares the manual driver's oriented contact solver. Verified the [robot check](TESTING.md#worker-routes) with ordinary orders, manual handoff, two trips worth 300 PLASTIK, a sealed road and reopening without another click. The outbound truck drove 30.23 m and the dozer drove 34.87 m from a different starting point. A muted 21.43 s local recording shows one collection and unloading at normal speed.

The separate local steering sweep tried 39,733 valid starts, including 8,626 inside a turning margin. It tested both directions and an extra wall section. All arrived, with no intersection over 0.5 mm against projected wall sections, toy boxes or depot posts. One, two and three trucks each cleared a 4,500 PLASTIK toy in 30 deliveries per run. In the latter two trials moving trucks could overlap one another. The earlier tests cover parked traffic separately.

On Hill, Hose and Test Range, four Normal commanders ran for seven minutes with seeds 123, 333 and 731. Repeated runs matched all nine route traces and checksums. Both resources balanced at every tick. Across finished construction and repair trips, excess distance fell from 23.9% (1,161 legs) to 18.6% (1,174 legs) in these diverging games. No tracked trip went five seconds without progress.

All 193 muted checks passed in Release and with GCC AddressSanitizer and UndefinedBehaviorSanitizer on the game and harness. Dependencies were built normally. Leak detection was off. The reopening assertions also passed in both builds. Debug passed 12 focused checks and a separate SDL smoke test. An overloaded loopback run failed the timed remote melee check on every peer. The isolated Range exercise and the full five-exercise rerun passed under protocol 0x434e5158. Both late joins replayed 7,200 ticks. Captures, probes and old executables remain outside Git.

## 2026-12-28 · Ground unit collision and navigation

Extended the Hill reproduction to a Grunt and all seven ground chassis. A tank backed out before turning. Every unit reached the far side in under eight seconds. The test projects the vehicle and each wall arm onto both pairs of axes independently of the driver. The truck and bulldozer in the original check took 29.04 and 31.39 m. Closing the short route left a real alternate path for a dozer, so the sealed-road test now closes the far side too.

The ramp, blender and posts share geometry across route planning, drivers and Jolt. Separate chassis masks also apply to medical and ammo trips, escorting, factory exits and attack orders. Adjusted pickup safety around a hostile approach and kept garrisons and yielding builders near the factory. An energy test counted a PLASTIK load towards an energy goal. It now requests the battery explicitly above the automatic energy reserve and verifies the change in delivered energy alone.

All 194 muted mission cases passed in Release. All five LAN exercises passed on 0x434e5159, including the two late joins. Four Normal teams on three maps and seeds 123, 333 and 731 finished 1,243 construction and repair legs in nine seven-minute trials. No recorded leg went five seconds without progress. Both resources balanced at every tick. Separate wall-opening trials found that some vehicles still demanded turning space when they could drive straight through.

## 2026-12-28 · Straight wall crossings

One missing sandbag section leaves 3.93 m. The 3.78 m blade fits with little room for yaw. Requiring a full turn at the opening sent even a medic jeep around the end. Using width alone left the dozer stuck on 203 of 325 approaches. Align the hull in advance, allowing for actual turning speed and the full length of the nose.

A local Test Range sweep covered 17,162 initial positions and angles at three openings. It checked the 15,568 direct trips against the actual wall pieces and identified 1,594 required detours for the tank and dump truck. The permanent `wallslots` test follows both detours all the way to the final order. The 195-case Release suite passed.

## 2026-12-28 · Solid vehicle traffic and depot queues

Three trucks could empty the robot while occupying the same space for 1,344 ticks. Test the entire rotated hull against nearby vehicles during autonomous movement, direct control and scripted passages. Prioritize the driver already entering a bend. Allow a temporary pull-off or a reverse to the mouth of a single-file road. Keep the task, formation slot and queued orders through the detour. Reserve work faces across adjacent construction sites.

All 199 muted Release cases passed. The three-truck case delivered 4,500 PLASTIK without overlap. The tank and half-track stopped 1 mm apart and exchanged ends of a single-file road in just over 21 seconds. In separate local sweeps, all 2,220 units across 85 formations reached their assigned stops. All 27,216 approaches to mirrored and rotated tight junctions passed. The 39 seven-minute matches on Hill, Hose and Range produced 7,138 deliveries with all four Normal AI teams active. Both resources balanced. Traffic delays still occurred, including waits over 20 seconds, but no observed active ground move stalled for 40 seconds during those runs.

The first eight-player run caught the two Tan clients rejecting a reinforcement order. Tan's captain had stepped aside for a passing vehicle. His idle AI stopped updating before clearing the last walking velocity, sending him into combat. Added the idle captain to `workertraffic`, observed the stale velocity, then kept his return order active until he stopped. All 199 cases and the five unchanged LAN exercises passed on protocol `0x434e515a`. The three eight-player runs ended at 9,901, 7,201 and 3,601 ticks. The late-join matches finished at 33,440 and 75,856 ticks.

## 2026-12-28 · Tight turns and infantry clearance

Rebuilt the Blue truck screenshot as a permanent Test Range exercise. The vehicle fitted between the wall faces, but requiring full turning room at each grid centre broke the route through the bend. The route grid now tests clearance at small offsets near sandbag corners. A driver starts turning when the bumper reaches the next lane and can slide along a wall while clearing a second contact. The oriented hull remains solid. In the muted replay the truck reached the first destination at 3.08 seconds, rounded the inner wall and finished the return at 18.70 seconds. All seven ground vehicle classes pass the same route.

A formation of 32 tanks exposed a second failure. One tank rocked by 8 cm per frame, which counted as motion even while it stayed in place. Traffic now checks half a second of net travel as well as the latest step. All 2,220 formation moves reached their slots. The tower repair planner now checks whether a dozer can drive out of the work area. Builders avoid standing in a depot lane when another work face is available.

Infantry use simplegl commit `539979d` to identify the actual Jolt contact on a stalled stride. A soldier can clear an empty enemy vehicle without asking its owner to move. The wing and tail of a parked plane can require a backward step followed by a sidestep. All 1,800 oblique plane approaches passed. The full 201-case muted Release suite passed. Start a new match on protocol `0x434e515c`. Retain the matching old executable for earlier replay saves.

The rebuilt Debug game passed all 21 focused exercises. All five ENet loopback runs passed, including late joins and complete AI matches on Hill and Hose.

## 2026-12-28 · Public checkout and runtime assets

Integrated the ground navigation fixes on `main` and staged the approved runtime pack in the five asset folders. A clean checkout includes all three maps, the two fonts and the game audio. The Test Range layout links to the versioned `data/range.txt`. The generated map and six toy models matched their tracked copies byte for byte. Git ignores `ripp/` at every depth in both repositories. The offline archives and extraction workspace stay local.

The matching simplegl checkout at `5c697f7` includes the optional viewer and font fixtures. All seven library tests passed. The muted game checks covered the opening map, Test Range, A Hose Too Far and audio decoding. See [Launch](../README.md#launch) for the two-clone build.

## 2026-12-28 · Git LFS

The first runtime asset commit uses Git LFS for 71 GLB files, 44 WAVs, two fonts and one FLAC file. The Hill and Hose layout files and the Test Range link stay in ordinary Git. A complete local bundle preserves the original pre-migration checkout. The parent commit and earlier history are unchanged.

## 2026-12-28 · Music starts at zero

The first match and each rematch start at 0% music. The SFX slider still carries over. The muted audio and debrief checks passed, including an offline mix at the initial gain and a rematch after adjusting both sliders.

## 2026-12-28 — Conquest setup and LAN roles

Solo and LAN now share a nine-color picker, per-army spawn pads and bot controls, starting banks and map previews. The PC shell textures are staged through LFS. Match creation uses protocol `0x434e515d` and solo save format 5. Earlier saves cannot be loaded. Team IDs and access bits stay fixed when uniforms change. Disabled rows have no army, bank, buildings or truck.

Ran muted GCC Debug and Release builds with SDL X11 and Xvfb. The rendered checks covered changing the home color, fixed start, resources, closing an army, a two-seat cap refusing a third game, swapping host and guest roles and regaining possession when a teammate left. The first two-window capture targeted the same window twice. Matching both PID and title isolated the two clients. A second pass caught the old possession and field order hints in locked seats and removed them.

All five loopback exercises passed. Four separate commanders completed 9,901 ticks and Test Range completed 3,601. Seven soldiers and one remote commander shared a team, four boarded one helicopter and the host was promoted after the commander left at tick 900. Hill and Hose rejected a third player mid-match and finished in 71,786 and 39,911 ticks respectively. Solo checks included starts, recoloring, all nine lamp choices, invalid opponent count, checkpoint replay including a customized third army, debug saves, crew and team handoffs, core controls, briefing, debrief, energy and conservation. Default Hill retained 54,600 PLASTIK and 19,200 energy at tick 8,539. Physical LAN and hardware GPU testing remain open.

## 2026-12-28 — LAN soldier movement across fullscreen changes

Reproduced with two muted processes on loopback under Xvfb and JWM. The commander hosted Hill seed 6. Seat two held W across F11 from 960 × 640 to 1920 × 1080, strafed, switched back and walked backwards. The guest was consuming all host ticks at once and forcing interpolation to 1. The simulation stayed in sync while the camera repeated poses and skipped forward. Clients now use elapsed time between confirmed poses and flush controls before rendering. The command format is unchanged.

Measured mean absolute per-frame deviation from 2.4 m/s over steady W samples using the interpolated camera position and frame-start timestamps. At 29.3 FPS in software fullscreen, error fell from 41.12% to 0.30%. A repeat gave 0.01% at 27.9 FPS. Windowed stationary samples during the walk fell from 46 of 156 to 0 of 150 and 0 of 147. The two fullscreen runs averaged 1.16 and 1.02 physics ticks of presentation delay after the newest received pose. These are camera timing measurements on one PC.

Passed lanmotion, speed, core, crew, camera and controls in Debug. All five Release loopback exercises passed including eight players and both complete AI matches. No simplegl changes.

## 2026-12-28 — Shared army possession

Enabled commander possession and takeover of controlled units and defenses. A soldier can browse the RTS map without issuing orders. Only death triggers automatic selection of the closest available unit. If none is free, the search resumes when one becomes available. Kept the fallen body’s rank and salvage across a same-tick handoff. Camera travel now scales with distance and tracks the new target from the last view. Protocol `0x434e515e` includes control assignments and pending deaths in LAN checksums.

Both GCC builds passed. Ran the muted roles, camera, controls, lanmotion, crew, core, signals, tower, savegame and conservation cases. Inspected software-rendered frames of the picker, the handoff and the new unit. All five Release loopback exercises passed, including eight seats sharing one army, helicopter takeover, promotion, casualty replacement and complete Hill and Hose matches. No physical second PC was used.

## 2026-12-28 — Commander transfers after first-person deaths

Solo and LAN commanders now fly to the nearest free friendly unit after losing a soldier, a fixed gun or a vehicle while using its sight. An automatic transfer skips all human-controlled units. A commander who loses a vehicle in chase view or has no free replacement returns to RTS. Manual Tab still releases control. Protocol `0x434e515f` keeps these decisions consistent. Earlier format 5 saves can fail the state check if a first-person death changes their replay.

The eight-seat LAN test killed the promoted commander with an occupied soldier 1 m away and an available reinforcement 3 m away. Every remaining peer chose the reinforcement and kept the other pilot. The solo fixture initially assumed a moving grunt was closest. Measured distances were 4 m to Sarge and 7.6 m to the grunt. The fixture now verifies proximity before checking the camera handoff.

Both GCC builds, all five muted loopback exercises and the core, limits, crew, roles, manual, full, camera, lanmotion, lane, workshop, signals, teams, savegame and conservation checks passed. The solo handoff rendered under Xvfb.

## 2026-12-28 — Field interface

Compared the supplied PC manual and HUD configuration with the command screen. Adapted the original medallions, order badges, portraits, panel artwork and counters. Moved construction tools to the left and the map to the lower right. Generated additional portraits from six in-game models. Replaced hard-coded test click positions with card geometry and moved the mock garage clear of the squad controls.

GCC built the game. All 33 selected muted checks passed, including controls, groups, minimap, bootcamp and roles. Four loopback clients completed 9,901 ticks together including the host. Checked Xvfb captures at 800 × 600, 960 × 640 and 1920 × 1080. Clicked through LAN hosting and joining screens, opened solo setup, started, paused and exited the actual executable. A file trace showed no GLB opens before Start.

## 2026-12-28 — Airfield production

Both aircraft use the airfield. The Super garage still unlocks helicopters and produces Dumdums. Removed the garage-specific AI aircraft order and the second production path. The menu, grouped training, direct purchases and command validation share the same factory rule. LAN protocol is now `0x434e5160`. Earlier journals with the same event layout must pass replay verification.

An initial incremental test link retained the old inline factory rules. Rebuilt the checks against the updated header. The vehicle shop check also expected the helicopter to share the tank pad. It now checks the helicopter and plane together at the airfield and the tank and jeep together at the garage. All 21 targeted scenarios passed after the corrections, including resource conservation and mixed production. Verified the two menus by rendering and ordering a helicopter. The five loopback exercises passed, including full AI matches on Hill and Hose.

## 2026-12-28 · Multiplayer maps and army slots

Converted the eight remaining PC multiplayer fields, corrected terrain seam orientation, and added a shared map catalog, relief previews and a keyboard/mouse picker. [Maps](MAPS.md) records the adaptations and local provenance. The original four-row lobby missed half the armies on Doubles. Size the deployment, AI, fog, rosters, HUD and report to the map's two, four, six or eight pads. Keep eight independent player seats. Shift the chassis flags above all eight pass bits. Preserve the original signed zeros on Hill so old journals replay correctly.

Verified all eleven fields through the muted catalog check. Ran 20-minute AI simulations or until victory on all ten imports with independent resource recounts. All armies delivered supplies. A rendered pass led to separate raised decks and ground piers on the railway, followed by another ten-minute run there. Checked 35 prices, 756 production states, both cargo limits and all map stocks. Five loopback exercises passed. Rebuilt the earlier revision in a scratch directory and matched state checksums for 12 saves spanning startup through two minutes on Hill, Hose and Range. Rendering used software OpenGL ES under Xvfb.

## 2026-12-28 · Live mission saves

Switched the writer from an input journal to a bounded PSAV snapshot with one LZ4 block. Kept the two recent journal readers. The simplegl changes supply optional compression, stable public collider IDs, character contact state and physical wreckage. This fixes a case where restoring a crowded footpath let a soldier step through the previous tick’s contact plane.

Verified the quick, custom-color, sandbox and paid queue exercises, the eleven-map catalog and twelve older fixtures. The new Doubles regression compressed 763,636 bytes to 80,486 and independently resumed eight armies twice for 600 matching ticks. Checked both resources throughout. All eight simplegl tests passed under Xvfb. Jolt rebuilds its internal solver caches on load. A settling fragment can differ by a tiny amount from a game that never stopped.

## 2026-12-28 · Resume with new controllers

Added reliable, bounded file transfer on lobby launch. The host alone can save a live match. The roster can change before the next launch without moving the saved bases or restarting the economy. The first test left the previous solo army unattended for over three minutes. Taking the fixture earlier kept the captain in first person so the round trip tests returning a possessed body.

On loopback, four participants loaded tick 6,313, then eight loaded the next file at 6,564 with a new commander. The final state matched in each group after 480 ticks and the host could continue the latter match in solo. Every process used a separate temporary profile. All five existing LAN checks also passed, including two full AI conquests.

## 2026-12-28 · Map-specific command bounds

Running the full mission checks exposed two tests that treated the end of a four-army roster as the limit for all network commands. Check both the protocol ceiling and the selected battlefield on submission and receipt. Verify the last valid and first invalid reinforcement, possession, escort and radio targets across the entire catalog. Reinforcement and radio cases passed.

## 2026-12-28 · Save picker and eight-army briefing

Added Quick and five numbered mission files per profile, with timestamps and overwrite confirmation. The home, solo, network and pause screens share the picker. Saved lobbies show current banks, clock, actual pad assignments and a roster separate from army rows. Guests only see host selections. A family of click checks caught an overlap between the resource controls and New game and an invalid eighth solo choice on return from a duel.

Confirmed both the normal and LAN paths using the UI. The default Debug executable, driven by X11 events under Xvfb, reproduced the reported Doubles screen at 960 by 640 with SSE, ENE and NNW fixed. Chose Teal, deployed all eight armies, saved slot 5 from pause, hosted that file, quick-saved midmatch and exited through the pause panel. The separate profile test repeated both launches and live saves with four and eight players. No test wrote to the player profile.

## 2026-12-28 · Full roster and release checks

Ran all 206 mission exercises, all five standard LAN cases, the solo-to-LAN-to-LAN-to-solo test and the price and map audit. Rechecked twelve journal fixtures and eight simplegl tests. The extended full-roster exercise passed on all eleven maps. On Doubles and Take the 8-Train the last of 1,024 soldiers was possessable, and a second snapshot restored 1,024 simultaneous wrecks with both ledgers intact. The Hill fixture retains its previous layout for performance comparisons.

Two fresh restores stayed in sync for 180 ticks at each of 97 save points across the eleven maps. An additional loopback stress run placed 1,024 active ragdolls in one 1,298,636-byte save, transferred it to four players, saved again and resumed with eight. These results use CPU rendering on one Linux machine. Physical networking and dedicated GPU performance remain unmeasured.

## 2026-12-28 · Commander team markers

Added one persistent team marker per army. In command view use Alt-click or Ctrl+G over the ground or minimap. G marks through the sight during possession and Backspace removes it. Reused squad targeting, team colors and the host command stream. Protocol `0x434e5164` adds the marker to checksums and saves. The previous snapshot format remains readable.

Created the two-part GLB with the Test Range mesh writer. A close-range first-person capture caught the terrain ring painting over the rifle. Moved the indicator before the weapon pass and checked the corrected view, a slope, overhead fog and the turn cue under Xvfb. The cached ring follows terrain and the billboard moves through 60 to 120 logical pixels at normal framing.

Built Debug and Release with GCC. Passed marker, roles, signals, minimap, controls, fogdraw, savegame, savequeue and snapshot. All five muted LAN exercises passed on loopback, including a remote commander and seven soldiers. A marked Doubles save went from solo to four participants to eight and back to solo, with team visibility checked after reassigning seats. Physical LAN and hardware GPU testing remain open.

## 2026-12-28 · Shared WebAssembly and Linux runtime

Added an optional `wasm` target alongside the native GCC build. CMake selects platform files. The menu, lobby, launch, fixed-tick mission and drawing run through one `simplegl::Application`. Deployment and waiting for players yield between frames. Linux waits for events on idle screens. On the web the menu arrives first, the selected battlefield loads on demand and saves persist in IndexedDB. Browser players share a relay on the page's server. Linux players continue to use ENet.

The Test Range minimap exposed a framebuffer sampling conflict in WebGL 2. The shared simplegl renderer now unbinds a texture before drawing to it and samples single-channel coverage in the shader. Streaming audio needed a larger WebAssembly stack. The simplegl probes exercised decoded and streaming sound with muted output. No game media changed.

GCC Debug and Release built. All 207 mission checks, five muted LAN scenarios and the solo to four-player to eight-player save cycle passed. A Linux window test exercised input, possession, pause, quick save and disconnect. Menu and pause used zero measured CPU ticks in two-second idle samples under Xvfb.

Ran all eleven maps in Chrome with SwiftShader. Verified the initial menu fetches no 3D assets, possession locks the pointer, Tab returns to command, resize updates the canvas and a saved match resumes after a page reload. One test originally waited for 150 draws. A paused restore rendered the correct scene in 145, then went idle. The test now checks the saved map and resumes play before requiring more frames. Also verified recovery from a failed terrain request, a two-browser match, duplicate host and late-join rejection, and seven simulated guests exchanging full-sized packets with a host including slot reuse.

## 2026-12-29 · Desktop loading screens in the browser

Removed the HTML loading title, text and progress bar from startup, deployment and save restoration. The shared menu draws the loading screen. The web page can replace the canvas with a restart link after exit or a fatal error. The browser check waits for the first menu draw and reports any unexpected HTML message during gameplay.

Held menu and terrain requests open in muted Chrome, reproduced the overlap and compared the corrected deployment screen with Linux at 954 × 668. All eleven maps, possession, resize, quick save, reload and a two-player room passed. A temporary map failure allowed a retry inside the game. Restart worked after a missing script, a failed menu request and a normal exit.

## 2026-12-29 · Android and native LAN

Added the optional Android target to both projects. The game builds a single
locally signed APK for ARM64 and x86-64. Shared native networking supports
Linux and Android hosts. Browser rooms remain separate. Added landscape
touch controls, a numeric join pad and Android Back handling.

Found a GLES compiler issue in the dissolve shader, uncompiled program
cleanup on return to the menu, a different standard-library shuffle and
a divergence during salvage placement after physical debris settled.
Replayed mixed-platform matches after each fix. Linux hosting x86-64 Android
reached 42,000 ticks. The reverse reached 48,000. ARM64 hosting Linux reached
38,000 and ARM64 hosting Android x86-64 reached 21,000. Each pair agreed
on its final checksum. Android hosting Linux needed a test-only UDP bridge
for the emulator's translated source port. ARM64 ran through the emulator's
native bridge. These were muted tests on virtual devices.

A nine-second pause during host loading disconnected a ready guest with
the default ENet timeout. With the temporary loading grace both devices
entered play. Also exercised the full activity, touch input and disconnect.
The baseline passed 207 Linux scenarios, five LAN exercises, save resumption,
eight simplegl tests and the standalone simplegl WebAssembly build.

## 2026-12-29 · Shared menus and mobile controls

Kept the yard art and stencil title. Flat controls use Barlow Condensed
SemiBold and share their geometry with input handling. The setup screen
makes room for eight armies and a separate eight-seat roster. The HUD
shows contextual actions, compact status and touch controls for squads,
placement, possession and fighting. Touch players see placement
gestures where the desktop shows construction shortcuts.

Android tests uncovered two separate idle problems. SDL was generating a
poll sentinel that kept waking its own lifecycle queue. With simplegl
`4613978` the paused SDL thread slept, with no CPU ticks in the measured
interval. Recreating the surface could still leave it black until another
touch. Presenting once more on restore or a change in pixel size fixed
the title, strategy view, first-person pause and an already paused game.
Changing display density in a running emulator kept the same process.

Linux passed all 207 scenarios, five LAN exercises, the eight-seat
save/resume test and the eight simplegl tests. Chrome passed eleven maps,
possession, resize, persistent saves and a two-seat browser match.
A Linux host and Android ARM64 and x86-64 guests played together. The
host and ARM64 guest recorded the same winner, time (9:46) and results.
A second run with the lifecycle fixes included movement, shooting and a
return to command before both clients disconnected at tick 5,553.
Both emulators saved and restored a solo match. The phone test verified
a USB installation and update on Android 13 ARM64 by checking the installed
APK against the signed package. On-device gameplay and physical Wi-Fi
performance remain separate checks.

## 2026-12-29 · Android performance and controls

Profiled a muted game on Android 17 x86_64 with KVM and host graphics.
Started from game `e80a116` and simplegl `4613978`. Added an isolated
Android benchmark package and fixed presentation fixtures that could
hide the subject behind fog. The [measurements](PERFORMANCE.md#android-emulator--29-december-2026)
include workloads, baselines, limitations and cases where CPU time barely changed.

Registering many reserve soldiers at the same point dominated deployment.
Park each one immediately and reuse duplicate textures during map setup.
The median warm eight-army Doubles launch fell from 1,331 ms to 375 ms.
Android now streams packaged files into its private cache in 64 KiB blocks.
The cold extraction test on Hose used 3.56 MiB of additional peak memory
instead of 16.46 MiB. The peak for the fully loaded world barely changed.

Jolt virtual characters query a spatial index in the original contact
order. Stationary characters on terrain check for nearby movers before
reusing contacts. The game skips distant traffic candidates and reuses
equal rows when stamping sight circles. Nine simulation workloads retained
their checksums on each platform. The moving fleet view averaged 185.1
draws after batching beams, wreckage and rounds. Lighting state reuse,
packed bone transforms and draw batching also cut work on the command tray
and placement previews. Dense opaque scenery now has tighter culling bounds.

Split the command HUD, input, navigation menus and mission into focused
source files. Keep one logical pointer path for taps and clicks, one
button layout for drawing and hit testing, and one ordered simulation
tick across platforms. See the [file guide](ARCHITECTURE.md#from-input-to-a-frame).

Caught two touch problems in the signed APK. Start could pass the same
press to Possess, and a physical Back press could pause and resume at once.
Added regression checks for both. Pinching now ignores a third finger
and a canceled touch stops firing. Live resizing also exposed overlapping
controls in a portrait tablet window. Centering the SDL surface and
limiting its height keeps drawing and picking together.

The final APK passed signature and alignment checks and the Android
controls suite at 1120 × 640, 2400 × 1080, 1280 × 1024 and 1080 × 2400.
The emulators reported zero SDL game-thread ticks during two-second
menu and pause samples. A separate three-contact gesture test on both
emulators pinched across the Menu button, preserved the selection and
checked movement, firing, cancellation and the next tap.

Linux passed all 208 mission scenarios, five LAN exercises and eight-seat
save transfer. All eight native and four WebAssembly library tests passed.
Chrome exercised eleven maps, possession, resize, persistent saves and a
two-browser match. A Linux host and two Android clients tested shared
control, a team marker and a saved match with a former AI team. The
remaining soldier gained command after the commander disconnected.
An Android ARM64 host also saved and resumed an eight-army Doubles match
with a Linux guest and an Android x86_64 guest. The Linux guest used
loopback UDP translation for the emulator. LAN protocol `0x434e5165`
and the save format are unchanged. The physical phone was left alone.

The final Test Range run used an Android host and an Android guest on
the same army. Both averaged 60.0 presented frames per second over
100 seconds. The guest disconnected normally at tick 6,731.
See [live timing](PERFORMANCE.md#live-android-sessions) for the two
different workloads and the distinction between host CPU and GPU timing.

## Android 13 fullscreen startup, 29 December 2026

The POCO's first launch after installation resized the surface from
2177 × 987 to 2400 × 1080. Android rejected the old buffer 23 ms later.
The Mali fence then stayed unsignalled for over 100 seconds and the
phone required a restart. No Java or native crash trace appeared.
The Android 13 emulator reproduced the buffer rejection on both clean
installs of the original release, though its GPU recovered.

Starting fullscreen in Java alone still allowed SDL_CreateWindow to
request a temporary windowed surface. PlastikActivity now suppresses
both early windowed requests until GameSession requests fullscreen.
Subsequent fullscreen changes still use SDL. The new startup check
failed against the original release and passed with the fix.

The updated release reached the menu on 11 fresh emulator installs
(three Android 13, four Android 16 ARM64 via translation, four Android
17 x86_64). All three passed the muted gameplay and Home checks after
dismissing the Android 13 fullscreen tutorial. The debug-signed build
also passed the Android 13 launch check. One cold launch after an
in-place release update on the POCO rendered the menu at 2400 × 1080
without resizing, a rejected buffer or a fence timeout. Repeated clean
installs on the physical device remain unverified.

## Shared Conquest saves and solo controls, 29 December 2026

Singleplayer now enables Debug automatically. The command header opens
the panel by mouse or touch. Android adds Take command, All AI, Rotate
and Close. The desktop and web launchers no longer take a debug flag.
Multiplayer keeps normal speed and excludes debug controls.

All matches use one quick slot and five numbered slots. Version 1 keeps
the original header layout and checksum. If a shared slot is empty, the
reader also checks the former debug filename. A shared file takes priority
when both exist. The old command journals still need one solo load and save
to become self-contained snapshots.

Verified the Linux controls, touch input, shared save browser and snapshot
restoration. Five LAN exercises passed. A solo save with extra PLASTIK,
5× speed and all teams controlled by AI resumed with four human seats.
The host saved again, eight seats resumed and the result loaded back into
solo. LAN peers agreed on checksums at 1×. The browser suite passed all
maps, storage and two-player checks. On the Android 13 emulator the signed
release opened the panel, granted PLASTIK, changed speed, switched armies
and entered spectator mode. The physical phone was left on its prior build.

## 2026-12-29 — Building selection

Building outlines and production labels now follow selection on every
platform. The selected label stays clickable. Hidden labels no longer
intercept clicks. Idle factories skip their projection and draw calls.
Damage and active production retain their separate progress indicators.

Checked progression at two camera angles, factories, producers, controls,
groups and Boot camp. A muted framebuffer check held the pointer over HQ
through selection and deselection. The idle and deselected site passes
drew no pixels. The selected pass drew the outline and name.

The same outline and name now appear on selected utility buildings,
defenses, walls, doors and construction sites. The HUD and debug palette
share the structure names. Checked every non-production building type
with the pointer over it before, during and after selection. The name's
click target disappeared with the label on every pass.

## 2026-12-29 — HQ deletion checks

The mobile Delete work exposed two stale assumptions from before Debug
became available in every solo match. Deleting HQ removes the army and
enters spectator mode if several rivals survive. The debrief opens after
the final result. Updated the demolition and debrief fixtures to exercise
both transitions. Both passed along with Conquest victory and draw.

## 2026-12-29 — Android battlefield controls

A short tap selects a friendly unit or gives an order at the destination.
Holding for 400 ms opens contextual orders at a marked point. The target
stays fixed until the choice is made. A drag can become a box selection
and a second finger takes over for camera gestures. A double tap must
hit the same unit. Unselect preserves orders. Delete confirms its target
and cancels if the original selection changes.

The ordinary tactics row now leaves space for the field on Android. The
minimap, pointer handling and overlays share that edge. Factories, builders,
radio operators and Debug keep their tools. Updated the mobile field coach.

The signed release passed muted checks on Android 13 at 2400 × 1080 and
1280 × 720 and Android 16 using translated ARM64 at 1120 × 640 and
1080 × 810. Reviewed movement, possession, a depot occupied by a
truck, HQ selection, order cards and Delete. Checked Home and Back. The
main menu and pause checks each recorded zero SDL-thread CPU ticks over
two seconds. The physical phone was left alone.

GCC, both Android ABIs and WebAssembly built successfully. All five native
LAN exercises and the solo and LAN resume sequence passed. The browser
loaded all eleven maps, restored a save and exchanged commands between
a host and a guest. The APK in Downloads uses the existing release key
and passes signature and 16 KiB alignment checks.

## 2026-12-29 — Selected building labels at the viewport edges

Kept selected labels inside the field as a roof crosses the top or side
of the view. The new muted `labels` check reads the actual HUD pixels
for all 14 structure types and a pending barracks. It verifies both the
outline and the text. Android checks also select HQ and then clear it.
All 44 distinct targeted mission cases passed, including production,
construction, multi-selection, LAN roles, demolition and team switching.

## 2026-12-29 — AA gun reach and speed

Increased the AA battery's automatic radius from 48 to 72 m, direct
reach from 80 to 120 m and projectile speed from 80 to 120 m/s.
The twin barrels and the target lead calculation use the same mounted
round. Damage, cooldown, vision and the flight of stray AI rounds retain
their existing rules. Other automatic weapons still use their own profiles.

The defense checks measured distance flown per tick, tracked a crossing
helicopter at 72 m and ignored it at 73 m. A manual shot hit a target
at 110 m with a scout revealing it. An AA round survived a snapshot
round trip. The LAN handshake now requires matching ballistics on both
sides, while the loader continues to accept the earlier snapshot rules.

Built Linux, WebAssembly and both signed Android ABIs. Five loopback LAN
exercises, save transfer, the browser map suite and a browser host and
guest passed. The Android package passed signature and alignment checks.
This balance pass did not use a physical device.

## 2026-12-29 — Tank shell range and drop

Player-fired tank shells detonate on contact or after 100 m of travel
at muzzle speed. The 80 m/s launch and 9.81 m/s² gravity produce 7.66 m
of drop in 1.25 seconds for a level shot in clear air. The guard tower
retains its independent 320 m manual range. AI gunners compensate for
drop, normally acquire at 56 m and can return reported fire at 100 m.
Their stray shells keep falling until contact or the yard boundary.

The optic, chase dot and field marks follow the arc without revealing
hidden hits. Rendered pixel checks found the dot at the projected
contact in two optic directions and at 12 and 74 m in chase view.
Moved the Hill and Hose counterfire fixtures within the new reach.
Both demonstrated a hit on the HQ and return fire damaging the tank.

All 27 targeted mission runs, five LAN loopback exercises, save transfer
and browser tests passed. Rebuilt Linux, WebAssembly and signed Android
arm64-v8a and x86_64. Verified APK signing and alignment without deploying
to a phone. LAN peers need matching protocol 0x434e5167.

## 2026-12-29 — Worker and factory effects

The truck conversion had omitted the collector, and the HUD used the construction strips for both resources. Compared the supplied reference frames with the local rig attachment points and particle settings. Added a swiveling intake, a yellow PLASTIK stream, three energy arcs, cargo bubbles and sparks, depot suction, bulldozer exhaust and team-colored bubbles in both barracks vats and the garage press. The collector and translucent shapes are generated in code. This changes rendering only.

Inspected muted desktop renders with a dog bowl, battery, barracks and garage. The new industry pixel check and 20 related desktop cases passed, including fog, hauling, machinery, destruction, save and snapshot checks. The browser suite passed all eleven maps, possession, resize, save restoration and host/guest commands. Built and verified the signed Android release for arm64-v8a and x86_64 with 16 KiB alignment. Phone rendering remains unverified.

## 2026-12-29 — Independent construction

A clear site now needs a single bulldozer visit. The existing blade joints lift, tip and press over 54 ticks, or 24 for wall sections and wire posts. The supplied dozer had no distinct construction clip, so the stroke is procedural. The team-colored pool spreads on contact. Buildings emerge roof first at full scale. Bubbles originate at ground level, share the factory batch and respect fog. Removed the old dozer strips and moving cubes. The truck collector and depot transfer effects remain independent.

On the first pour the structure acquires its full hitbox and takes over its clock. The dozer follows its queue and then looks for unattended paid ghosts. Each poured wall section becomes an independent target. An interrupted setup preserves its reservation. Damage drops collectible PLASTIK. A growing foundation replaces it automatically while funds last. Completed structures still require a repair crew. AI supply recovery now budgets for a truck when a depot is already growing. LAN protocol 0x434e5168 includes the setup ticks. Older snapshots release their parked crews at load time.

The forward salvage test exposed a truck parked clear of one section but inside the next. Recheck its destination against the advancing footprint and the driver's stopping tolerance. Sample clearance before handing off any projects so new orders affect traffic on the same tick regardless of ID order.

- A normal-speed Hill run with one dozer started four towers by tick 469. All were ready at tick 1668. The new pour check destroys the only dozer after the fourth stroke and recounts PLASTIK and energy on every step. The conservation test recovered 1,000 PLASTIK over 72 hits, then stalled and resumed on a truck delivery.
- The savequeue check restored a blade partway through a second stroke at tick 1482. Both runs finished at tick 2715 with the same checksum. A separate pre-change snapshot loaded an active depot and three queued wall sections without charging again.
- All 211 muted mission checks, the extra recall seed, five LAN loopback exercises and the four-player to eight-player to solo save transfer passed. The AI peer pairs stayed in sync through 159,310 ticks on Hill and 32,650 on Hose.
- In the desktop debug build, 301 batches of 1,000 work ticks with four rising towers took a median 0.78 microseconds per tick. This isolates construction between the initial pour and completion. It excludes routing, rendering and other game work.
- Checked the desktop render and recorded a muted preview. Rebuilt WebAssembly and checked all 11 browser maps, save and restore, possession, resizing and host/guest commands. Verified signing and 16 KB alignment of the arm64-v8a and x86_64 Android release. Android 13 x86_64 passed touch and lifecycle checks and a four-tower touch queue. No phone install.

## 2026-12-29 — Ten multiplayer maps

Removed the extra field, its generators and its six exclusive models. Audited every runtime file against the CMake and Android lists and retired 14 unused menu, font and weapon files. The marker exporter retains its own small GLB writer. All 152 runtime files plus ten generated previews appear in the staging list. The extraction archive was untouched.

The map indices changed. PSAV v2 requires matching rules for loading and hosting. Incompatible files remain on disk. Removed command journal replay and the old slot lookup. Moved the flat-ground tests to real terrain, including the creek banks on A Hose Too Far and the 64-vehicle exercise on Cheeseburger Hill. All 210 muted GCC mission cases passed. The four-peer Sandbox exercise passed 3,601 ticks with the wire running along the other side of the radar.

## 2026-12-29 — Driving, nitro and planter drops

Direct ground control now has acceleration, braking, coasting, steering response and rechargeable nitro. A fixed 60 Hz contact and gravity step preserves speed over crests. Hard landings wake the existing suspension. Returning to command during a jump defers the AI handoff until contact. The two thumbstick magnitudes share the desktop input word, so all peers apply the same steering and throttle.

On King of the Hill the terrain originally ended inside the white trim and a downward probe stopped the Jeep near 47 m. Corrected 64 height samples and the rounded planter skirt in the map GLB and its exporter. The driver checks positive steps separately from falling. In the muted chase and side views a Jeep cleared the lip at 52 m and landed around 62 m without nitro. The seven chassis passed 112 drop runs and 56 uphill checks. On the wooden ramp the Jeep reached 0.82 m of clearance normally and 2.92 m with nitro.

A changed route exposed a flaw in the western flanking test. The column chose a safe entry then took a shortcut through the defended center. It now uses the entry until the majority reaches the outskirts. The recoil check parks the tank on the ramp and the other vehicles clear of the drop.

All 213 muted GCC missions passed. Five LAN exercises and LAN-to-solo save transfer passed, including a remote driver using analog steering and nitro.

## 2026-12-29 — Vehicle GLB equipment

Grouped static parts and attachment points in the nine vehicle models. Booster outlets, the dozer exhaust, truck intake, helicopter gun mount, Jeep and Dumdum height limits, and the fighter's three hull boxes and prop sweep now live in the GLBs. The static scene loader reads them together. The conversion retained each binary mesh, texture and animation buffer byte for byte. No new runtime files or engine dependencies.

Compared the loaded bounds for all nine vehicles to the original dimensions at millimeter precision. All eleven focused vehicle checks passed, including shooting between the tail and wing, and the muted Jeep chase view shows both jets leaving the rear bumper.

## 2026-12-29 — Banking flight and attack runs

Shared the plane controller between direct control and AI. At full throttle the measured turn rate was 1.21 rad/s. Braking increased it to 2.44 rad/s. Pilots steer into a bank, level out, climb, descend onto clear ground and recover from map edges. The camera follows a fraction of the bank and the sight keeps the roll level.

At corners a first version failed to allow for the second boundary. Comparing the left and right turning circles fixed all 80 runs across the ten fields. A separate regression showed that an aircraft could land 1.64 m before its clinic spot, outside the healing radius. Matching the navigation margin restored treatment and the previous order. Added 48 approaches from different distances and headings to the fighter check.

All 216 muted mission cases passed. The attack scenarios recorded 17 hits across nine passes on a stationary building and three hits on a moving truck. Save, restore and LAN exercises include a moving aircraft. Use protocol `0x434e516b` for this change.

## 2026-12-29 — Twelve-metre field support

Increased the medical and ammo tent radii from 11 m to 12 m. A shared gameplay value drives the service test, AI destinations, preview, finished rings and selection hints. The generic mesh still draws other types of range indicators at their original sizes. The clinic interval remains three seconds and the ammo interval remains half a second. LAN protocol `0x434e516c` includes this change.

Both tents served troops at 11.5 and 12 m and excluded them at 12.01 m. Inspected the rendered circles and supply hint. All 216 gameplay cases passed, along with 15 focused checks against the optimized Linux executable's objects.

The new coverage changed the outcome of the Hill LAN scenario. With default resources the match ended on tick 26,713. Two trucks had been dispatched to the new outpost and had yet to unload. The Hill logistics test now grants the cost of one depot at setup, 2,500 PLASTIK total per team. Kept the normal game settings and all delivery, response, victory and conservation assertions. The two peers agreed on 10,405 forward PLASTIK on Hill and 3,450 on Hose.

## 2026-12-29 — Driving and flight release verification

All five ENet loopback drills and transfer of a LAN save back to solo passed on the final rules. The browser deployed all ten maps, restored a save and exchanged host and guest commands. Compared every staged file against the 152 tracked runtime assets and ten generated previews. Both Linux builds, WebAssembly and both APKs had matching asset contents. Git LFS verified the local objects.

The signed release contains arm64-v8a and x86_64. APK v2 and v3 signatures and 16 KiB alignment passed. Android 13 software emulation covered startup, pause, resume, selection, possession, disconnect and simultaneous touch input for steering with nitro and banking while climbing. The physical phone was left untouched. The signed APK and a 13.7 second muted video of the ramp, the white rim and a banked flight were saved in Downloads. The preceding APK remains in `build/drive/before-release.apk`.
