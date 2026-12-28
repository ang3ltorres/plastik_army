# Field command playtest · 28 December 2026

Play the current Linux build from the Plastik Army folder with `./build/plastik_army`. The changes are on `feat/field-command` with simplegl at `711f76e`. The [command card](COMMAND_CARD.html) fits on one page. A printable copy is available locally at `build/Plastik-Army-Controls.pdf`.

## Try a sortie

1. Choose **Singleplayer**, **A Hose Too Far** and a color. Turn on **F12** for the optional Boot camp guide. Vehicles use the two fords. Foot soldiers can cross the creek directly.
2. Press **Ctrl+H**, train a bulldozer, then use **7** and **N** to build a barracks. Train a Grunt and start the HQ upgrade. Try **7** then **I** to build a guard tower covering the approach to HQ. Keep new recruits there while you take the starting pair out.
3. Press **1**, then **F** and right-click a crossing. Shift-right-click adds another stop. Follow the squad in person with **C** for Sarge. Press **Q** to call them over, aim at nearby ground and press **F** to send them ahead, or **H** to hold. **Tab** returns to command.
4. Scout the road between bases at 1:30. Win a supply case by keeping rivals out of its circle. Look for yellow chevrons for speed, orange rounds for rapid fire or a mint cross for first aid. The whole army benefits.
5. Select your barracks with **Ctrl+N** and right-click Sarge. New recruits will follow him. Use **F2** to cycle through reports of attacks at home. After battle, inspect the graph with **1–3** and press **Enter** to play again with new starting positions.

**F9** saves solo play. **F10** or **Continue** reconstructs it and opens paused. There is one normal slot and a separate debug slot. Use matching builds and media. A long save replays the battle and can take several seconds. Esc cancels the load.

## What changed in battles

Squads form up around the click, work past stalled allies and can queue up to eight more orders. Ctrl-click gathers matching units or production buildings on screen. A saved squad keeps its roster when a casualty's slot is reused. The [controls and rules](GAME_DESIGN.md) cover squad buttons, factory shortcuts, rally flags and direct control.

The AI keeps its column together, clears blocking wire, competes for field kits and saves heavy ammunition for structures. In 33 paired four-AI tests, the revised siege tactics raised finishes within 25 minutes from 12 to 22. In the twelve trials reserved for evaluation, finishes rose from five to ten. The cutoff is for testing only. **Test Range still runs long** with three finishes in twelve runs. See [the trial log](DEVELOPMENT_LOG.md#2026-12-28--siege-crews-and-assault-objectives) for the setup and discarded alternatives.

## Verification

- All 189 mission checks passed in GCC Release and with AddressSanitizer and UndefinedBehaviorSanitizer on the game and checks. Dependencies kept their regular build. Leak detection was off.
- All five LAN exercises passed on one PC, including eight peers, a late join and AI takeover. Use protocol `0x434e5155` on every machine. A physical network test remains open.
- The guided opening, a multi-stage solo save and a construction handoff each passed on all three maps with all four colors. The 12-minute AI saves reproduced the next two minutes on each map.
- Verified the menu, fullscreen change, direct control, quickload and rematch with the game executable. All testing was muted. Audio checks used an in-memory mixer.
- The [performance log](PERFORMANCE.md) covers idle CPU, large formations, active combat and rendering on the local Radeon. The [testing guide](TESTING.md) lists the repeatable checks. The [next steps](NEXT_STEPS.md) prioritize long-distance assaults and a human playtest.

A final first-person playtest caught a missed advance along a terrain seam on Hose. The 189-case runs preceded this last targeting fix. Both captured saves and focused Release and sanitizer checks exercised the fix afterward. The normal weapon and network simulation are unchanged.
