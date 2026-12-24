# Plastik Army

A Linux RTS/FPS prototype set in a miniature backyard. Command an army, jump into a soldier or vehicle and fight over the hill while the rest of the battle keeps running.

## Launch

Use this checkout with the matching sibling `../simplegl` and your local prototype media in `assets/`. The Git repositories contain the code and conversion tools. The media stays private.

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --parallel 8 --target plastik_army
./build/plastik_army
```

For single-player speed controls, launch `./build/plastik_army --cheats`. Press **F3** in command view and click a speed along the bottom of the panel. **−** and **+** (or **=**) step through 0.2×, 0.5×, 1×, 1.5×, 2×, 3× and 5×, including while possessing a unit. The HUD shows the active speed beside KOs. Each new game starts at 1×. LAN games always run at 1×.

Choose the difficulty with the arrows and press Enter. Select HQ and order a bulldozer. Your dump truck is already collecting plastik. Select the dozer with **7**, then press **N** to build barracks. Train a squad, right-click to send it to the ramp and press **Tab** to take control. Tab again returns to command.

Select multiple bulldozers to build faster. Hold **Shift** while placing buildings to queue them, then right-click to leave placement. Redirecting a dozer preserves the site. Right-click the site with dozers selected to resume or assist. Damage knocks collectible plastik off a site. Working dozers spend from the bank to replace it. Select the site and press **Delete** to refund the material still reserved.

Watch both approaches while you build. Select a barracks and buy **Super barracks** for heavy weapons and Scorch. Select a garage to order a Half-track or upgrade it to **Super garage** for a remote Dumdum. A finished Super garage also unlocks helicopters at your airfields. Shift-click several factories to share a rally or split production.

To give your troops a way through a wall, select a dozer and use **L** to drag a line. Once it is built, press **B** and click the middle of three aligned sections. The door costs 24 PLASTIK and opens automatically for your team, including vehicles.

The ramp gates open after five minutes. Use **M** to see the summit. Select your dozers and press **K** with 75 plastik to build the hill HQ. Defend it for four uninterrupted minutes. Losing your home HQ eliminates the team.

[Controls and rules](docs/GAME_DESIGN.md) · [Build, local media and LAN tests](docs/TESTING.md) · [Architecture](docs/ARCHITECTURE.md) · [Development log](docs/DEVELOPMENT_LOG.md) · [Roadmap](docs/ROADMAP.md) · [Next steps](docs/NEXT_STEPS.md)
