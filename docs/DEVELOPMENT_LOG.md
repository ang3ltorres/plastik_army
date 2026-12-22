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
