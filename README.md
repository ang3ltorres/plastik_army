# Plastik Army

An RTS/FPS prototype for Linux, Android and WebAssembly set in a miniature backyard. Lead an army in **Conquest** on [ten multiplayer maps](docs/MAPS.md). Jump into a soldier or vehicle while your other orders keep running.

Open the [one-page command card](docs/COMMAND_CARD.html) in a browser to read or print the controls. See the [upgrade and price guide](docs/ECONOMY.md) and [how commanders plan a match](AI.md).

## Launch

Use matching checkouts in the same parent directory on Linux. This revision requires the simplegl texture batch API from `83fa5f0` or later. Use GCC, CMake 3.24 or newer and Python 3. Install [Git LFS](https://git-lfs.com/) before cloning to download the game’s runtime assets. CMake stages the files beside the executable and generates the briefing previews.

```sh
git lfs install
git clone https://github.com/ang3ltorres/simplegl.git
git clone https://github.com/ang3ltorres/plastik_army.git
cd plastik_army
```

| Folder | Contents |
| --- | --- |
| `assets/models/` | Units, vehicles, buildings, effects and reusable collectible GLBs |
| `assets/maps/` | Static battlefield GLBs, matching resource placements and generated relief maps |
| `assets/sound/` | Sound effects and radio voices |
| `assets/music/` | Soundtrack |
| `assets/fonts/` | Interface and title fonts with license notices |
| `assets/menu/` | Yard backdrop and color selector textures |

If you cloned without Git LFS, install it and run `git lfs install` followed by `git lfs pull` in `plastik_army` before configuring. Git stores the map layout text files directly. The offline extraction directory `assets/ripp/` stays outside version control and the build.

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --parallel 8 --target plastik_army
./build/plastik_army
```

Use `-DSIMPLEGL_SOURCE_DIR=/path/to/simplegl` for a different library checkout or `-DPLASTIK_ASSET_DIR=/path/to/assets` for a separate asset pack. The [media notes](docs/TESTING.md#local-prototype-media) describe the sources and optional conversion tools. Third-party models, textures, fonts and audio retain their own licensing terms.

### Play on Android

The same Linux build tree has an optional Android target. Install the
[Android prerequisites](docs/TESTING.md#android) and run

```sh
cmake --build build --target android &&
"${ANDROID_HOME:-$HOME/Android/Sdk}/platform-tools/adb" -d install -r build/android/plastik_army.apk
```

Use a single USB phone with USB debugging enabled. Keep it unlocked and
approve any installation prompt. `-d` chooses the USB device even with an
emulator running. `-r` updates the installed game while keeping its data.

The APK is signed with a local test key that stays in `~/.android/`.
It includes ARM64 and x86-64, requires Android 8 or later and uses GLES 3.
Keep the key to install updates over the same copy. Use your own release
signing process for distribution.

For LAN play, use matching builds on Android or Linux. Choose Multiplayer,
create a LAN game, then enter the host's IPv4 address on the other device.
Use the same UDP port on both screens and allow local network access when
prompted. Wait for everyone to appear before starting. Web rooms stay separate.

Tap a unit to select it. Tap the ground to move, an enemy to attack or
a resource to send a dump truck. Hold a destination for 0.4 seconds,
lift your finger and choose **Attack move**, **Patrol** or **Hold**.
Tap outside the choices or use Back to cancel. **Unselect** clears the
selection and leaves existing orders intact. **Delete** asks for confirmation.

Drag to pan, hold and drag to select a group, or pinch to zoom.
Double-tap the same friendly unit to take control. Drag on the left to
move and on the right to look. Tap **RTS** to return to command mode.
Back opens the pause menu when no other menu or tool is active.

**Squads** above the minimap opens the group numbers. Tap a number to
select that squad. Hold a number to assign your selection, or hold it
with no selection to restore the automatic group. With a bulldozer selected,
choose a building on the left, use **Rotate** or **Queue** if needed, then
drag to position it and release to place the order. The dozer presses
its blade down and leaves a bubbling pool. The building finishes on its own.
To stop the dozer before it pours, hold on the ground and choose **Hold**.
Tap the paid ghost with a dozer selected to send it back.

### Play in a browser

With the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) installed, run these commands from the configured game checkout.

```sh
cmake --build build --target wasm
python3 ../simplegl/tools/serve_web.py build/wasm/web
```

Open [Plastik Army](http://127.0.0.1:8000/) or the [muted test version](http://127.0.0.1:8000/?mute). Choose a battlefield and press Start to download it. Keep the same browser profile and origin to retain local saves.

The local server requires Python 3.10+ and `websockets` 15. For a browser LAN match, bind the server to its LAN address with `--bind`, open that address on each device and select the same web room number. One player creates the lobby. Everyone else joins before the host presses Start. Browser rooms and Linux ENet lobbies are separate. See [browser testing](docs/TESTING.md#webassembly) for a singleplayer-only server and the automated checks.

### Controls

For a guided opening, turn on **Boot camp tips** in the solo briefing or press **F12** during play. Gold corners point out the next building, production card or map location. You keep control of your army throughout.

After a match, press **1–3** and hover over the graph to compare army size and both resource banks. In solo play **Enter** starts a rematch with the same settings and reshuffles random starts and **Esc** returns to the briefing.

Press **Esc → Save game** in singleplayer or as the LAN host. Pick one of five numbered slots or use **F9** to replace the quick save. **L** opens the file list from the menus. In solo play, **F10** continues the quick save. Choose **Multiplayer → Host saved game** to replay from a saved position with different people, including armies previously run by AI. Guests need a matching build and assets. Only the host needs the file. This release requires new saves. Older files stay on disk and appear as incompatible. [Save details](docs/GAME_DESIGN.md#saving-a-mission)

Singleplayer always includes **Debug**. In command view, tap the top-right **Debug** button or press **F6**. Pick a color to target an army. On Android, use **Take command** to play that team or **All AI** to spectate. You can also add resources, choose a speed, tap the ground to spawn units or buildings and drag to place walls.

Solo and LAN share the same quick save and five numbered slots. **Multiplayer → Host saved game** can continue a solo match, including changes made with the debug tools. Reassign players before starting. LAN always uses 1× speed and disables debug controls. A LAN host can save again and continue in Singleplayer.

Press **F1–F4** for lobby rows 1–4 (Green, Tan, Blue and Gray by default), **Shift+F1–F4** for rows 5–8 on larger fields, or **F5** to let the AI play all active teams. Switch back at any time while the chosen HQ is standing. In solo, **F7** cycles through recent attacks and **F8** toggles the minimap. Debug controls are disabled in Multiplayer.

Press **F6** in command view and click a speed along the bottom of the panel. **−** and **+** (or **=**) step through 0.2×, 0.5×, 1×, 1.5×, 2×, 3× and 5×, including while possessing a unit. The HUD shows the active speed beside the unit count. Each new game starts at 1×. LAN games always run at 1×.

### Set up a match

Choose **Singleplayer** or **Multiplayer → Create LAN game**. Press **M** or click **Map** to see all ten battlefields. Each starts with two, four, six or eight army slots. Pick an army in solo play. Click any army’s lamp for the nine-color selector, click its start for a fixed or random location, and click each AI difficulty or On/Off switch. Right-click cycles backward. Occupied colors and fixed pads swap. The resource controls apply to all active armies. Keep at least two armies in play.

For LAN, the host chooses the player limit and waits in the lobby. Guests choose **Multiplayer → Join LAN game** and enter the host’s IPv4 address. Both use the same UDP port, initially 24680. Use **127.0.0.1** on one PC. The host clicks a connected player’s color to move them between teams and clicks a role to transfer command. **Start game** locks the roster. All peers need this build. Rejoining a live match is disabled.

A player alone on an army gets **Both** and can press **Tab** to switch control. Shared armies have one commander and up to seven soldiers, with eight humans total. Everyone can press **Tab** to open the RTS camera and double-click a friendly unit to possess it. Only the commander can give orders or take over another player's unit. A displaced soldier gets the RTS camera. First-person deaths automatically switch soldiers and commanders to the closest free friendly unit, including in solo play. Use **E** to board vehicles. If a guest commander leaves, a remaining teammate takes command. Closing the host ends the session.

### In the field

Each army has 128 slots. Select up to 64 units at once. **Q** selects combat troops and cycles to the rest on a second press. **Ctrl-click** selects units of the same type on screen. Add **Shift** to extend the selection. **Ctrl+1** through **Ctrl+9** save a squad. Press the number to recall it or double-tap to frame it. Support vehicles keep working when you press **Q**.

Click an **Under fire** location to visit it. Press **F7** in solo or **F2** on LAN to cycle through up to four recent attacks, including off-screen squad contacts. This keeps your current selection.

For a fighting advance press **F** and right-click a destination on the ground or minimap. The squad stops to engage and resumes the march when the way clears. A plain right-click keeps troops moving through a fight. **H** holds position. With bulldozers selected **F** toggles auto-repair.

Keep your camera at the front and use **Ctrl+N** for all barracks, **Ctrl+V** for garages or **Ctrl+Y** for airfields. Hold **Shift** to combine them. **Ctrl+H** selects your HQ and takes you home.

**Mark a position for teammates** with **Alt + left click** or **Ctrl+G** over the terrain or minimap. In direct control aim and press **G**. **Backspace** clears the marker. Only the commander or a solo player can change it. The arrow, ground ring and minimap pulse follow your team color. Marking a position leaves orders and fog unchanged.

Lead the squad yourself with **C** for Sarge or **Tab** for a selected unit. In direct control, **Q** calls your squad over, **F** sends them toward the crosshair, **H** holds position and **Alt+1–9** recalls a different squad. [Field orders](docs/GAME_DESIGN.md#leading-from-the-field) work on foot and in vehicles.

Hold **Shift** and right-click more points on the battlefield or minimap to queue up to eight additional stops. Press **F** before a Shift-right-click to add a fighting advance. Green markers mean movement and orange markers mean attack-move. A new plain order replaces the route.

Press **Esc** during play to resume, adjust SFX and music, disconnect to the setup or multiplayer menu or exit. LAN matches keep running while this menu is open. Music starts at 0% in every match. Your SFX setting lasts until you quit.

Use **↑ / ↓** to cycle maps and **← / →** for a common difficulty. **1–8** chooses the solo army by row. **Enter** starts the match. The menu loads fonts, artwork and small previews. World loading begins at Start.

Hold **Shift** to queue several buildings. Right-click to leave placement. The first bulldozer on a clear site lifts and presses its blade, then moves on. Each building rises from a bubbling PLASTIK pool while the dozer visits the next site. Send separate dozers to start distant sites in parallel.

Redirect a dozer before the pour and the paid ghost stays put. Right-click it with a dozer selected to resume. After the pour, even losing the dozer leaves construction running. Damage knocks collectible PLASTIK off the site. The site draws replacements from the team bank and waits if funds run out. Select it and press **Delete** to refund the material still reserved.

Double-click **Melt** or press **Shift+Delete** to recycle one unoccupied building. The button previews the immediate refund. Ordinary **Delete** still demolishes the building.

Finish a barracks and upgrade HQ to level 2. This opens garages, AA guns, pillboxes, radar and the Super barracks upgrade. With a barracks and garage, upgrade HQ to level 3 for Super garages, airfields and Radio Operators. Super garages train Dumdums and unlock helicopter production at airfields. Select an airfield to train aircraft. Shift-click several factories to share a rally or split production.

With a barracks, garage or airfield selected, **right-click a friendly unit** to send new recruits to escort it. Try reinforcing Sarge while you lead from first person. **Right-click ground** to set a fixed flag, or press **F** first for an attack-move rally. All three work on the minimap. [Rally flags](docs/GAME_DESIGN.md#rally-flags) explains the colors.

Press **C** to take Sarge or double-click another soldier. Tap **V** on foot for a close strike, hold it for follow-ups and press **Tab** to return to command. Left click also strikes when unarmed or completely out of ammo, except when using the radio. Infantry under orders defend themselves at close quarters. [Melee and escape](docs/GAME_DESIGN.md#melee-and-escape) covers reach, fighting through a reload and breaking barriers.

Scout the routes between bases for [field kits](docs/GAME_DESIGN.md#field-kits) from 1:30 onward. Right-click a case with troops selected or take it in person. The whole team gets the benefit.

Press **Z** to select a trained Radio Operator. Choose a support card, wait for it to become ready, click it again and designate visible ground. In first person use **1** for Paratroopers, **2** for a magnifying glass or **3** for a bombing run. Left-click to launch. Press **0** to refund a request before launch.

Drive with **W/S** and steer with **A/D**. Hold **W + Shift** for nitro. On Android, steer and control speed with the left thumb and hold **Nitro** with the right. For a first jump, drive up a wooden ramp on King of the Hill. To drop back down, drive over the white rim beside a ramp.

Take off in a plane with **W** or **Space**. Use **A/D** to bank, **S** for a tighter turn, **Space** to climb and **Left Ctrl** to descend and land. Release the controls to level out at cruising speed. On Android use the left stick, **Climb** and **Land**. Aim with the mouse or drag on the right.

Select or drive a Jeep to deploy mines with **X**, glue bombs with **Shift+X**, or anti-vehicle thumbtacks with **Ctrl+X**. A mine sweeper clears all three.

Select trucks with **8** and right-click a source. A battery gives energy, a water gun gives PLASTIK. One truck carries 150 of either resource to a depot. **J** restores automatic collection. See [the complete tech tree, map totals and prices](docs/ECONOMY.md).

To give your troops a way through a wall, select a dozer and use **L** to drag a line. Once it is built, press **B** and click the middle of three aligned sections. The door costs 50 PLASTIK and opens automatically for your team, including vehicles.

With a dozer selected, press **Ctrl+L** and drag to lay barbed wire. A post costs 50 PLASTIK and links to friendly posts or guard towers within 16 m. Your team can pass through the wire. To break an enemy fence, shoot a post or walk up and hit it. A trapped soldier can do this even after spending the last magazine.

Select a bulldozer and press **K** for a radar tower. Its cyan circle on the minimap previews the 125 m sight radius. It requires HQ level 2, costs 200 PLASTIK and 150 energy and has 50 HP. Protect it with a guard tower or troops.

In command view, ground outside your team’s sight turns black on the battlefield and minimap. Direct control keeps the light blue sky and fog. Ground disappears from both views as soon as the last friendly spotter leaves. Both you and the AI need current sight to see enemies and their shots. A Sniper can spot an enemy from 89 m away. Leave a scout in place while your squad approaches, or send a plane ahead. Selecting a dump truck marks previously spotted resources on the minimap with hollow squares. [Sight and scouting](docs/GAME_DESIGN.md#fog-of-war) explains the ranges.

The last team with a standing HQ wins. After discovering a base, click its team at the top to visit it. Right-click to attack a visible HQ or to send your squad to its last known location. **M** centers the view on the center of the current battlefield. Infantry can wade through the creek. Ground vehicles use the two dry crossings. Build depots near rich PLASTIK sources to shorten return trips. You can also reclaim destroyed armies, including their spilled bank balances.

[Field command playtest](docs/SHIFT_REPORT.md) · [Controls and rules](docs/GAME_DESIGN.md) · [Build, local media and LAN tests](docs/TESTING.md) · [Architecture](docs/ARCHITECTURE.md) · [Development log](docs/DEVELOPMENT_LOG.md) · [Roadmap](docs/ROADMAP.md) · [Next steps](docs/NEXT_STEPS.md)
