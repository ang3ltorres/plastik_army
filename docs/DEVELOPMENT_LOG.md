# Development log

## 2026-12-22

Both master trees started clean at game d30fbe5 and simplegl 2e49c01. Built and launched the baseline under Xvfb. The existing map has narrow disconnected vehicle routes and fixed patrols. Chose a compact new arena with shared collision and visual geometry to support actual squad maneuvers.

### Local asset provenance

User-supplied prototype files under ignored assets include the animated Sarge model, tank, rifle, barrel, map, Comic Sans, soundtrack and effects. Treat all as uncleared for redistribution. The supplied Sarge's Heroes PS1 BIN contains 588 MDL, 715 TEX and 41 TIM files. Extracted native files locally and decoded indexed TIMs. The supplied army_men.z64 has 0x1640 byte records starting at 0x1d45d0. Decoding a 256-entry RGBA5551 palette followed by 72x72 CI8 indices yielded level maps. Local outputs and source offsets are in assets/ripp/extracted/visuals and sources.txt. These are reference material only. No ROM data is included in Git. Native MDL files have not been converted to renderable meshes.
Built a flat 160 by 110 tray with book and eraser cover. The Jolt smoke test reached all three goals from 24 starts on the navigation grid and checked floor contact after five seconds.

The first no-input simulation ended at 362 seconds. Raised the goal from 1050 to 1740, retained the 12-minute timeout and moved destroyed tanks back to HQ after 24 seconds. A split attack ran for 720 simulated seconds. First X11 playthrough under Xvfb verified orders to three lanes, casting, tank control, infantry control and pause. The overview needs larger infantry symbols and better contrast.
