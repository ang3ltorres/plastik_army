# Four Flags

The default mission takes place on a 320 × 220 desk. Green starts southwest, Tan northwest, Blue northeast and Gray southeast. In solo play you command Green. Each team begins with a flag, an HQ, one generator, two riflemen, Sarge and 400 PLASTIK. No vehicles start on the field. AI teams train bulldozers and build their own barracks. The AI plans its first offensive after 45 seconds and reviews orders every 45 seconds.

Sarge has 12 health, triple a rifleman's four, and starts with an M-60. The gold S marks your captain. Press C in command view to take control. He follows explicit player orders and never automatically selects a target or runs home with a flag. The other teams command their own captains.

## LAN play

By default the host takes Green. The next three slots command Tan, Blue and Gray. Slots five through eight are a second commander on each team in the same order. Each team shares its army, production queues and PLASTIK. Selections, control groups, cameras and possession are individual. A soldier or vehicle under direct control shows an FPS label and cannot be commandeered by a teammate.

For shared vehicles, host with `./build/plastik_army --lan --coop`. Slots 1–4 share Green and 5–8 share Tan. Blue and Gray remain AI-controlled. Join with `./build/plastik_army --lan HOST_IP` in either layout.

The host presses Enter to start. Players may join during the round. Computers run unoccupied factions. Esc leaves a LAN match immediately. Leaving as host ends the session for everyone. A new hosted round requires clients to reconnect.

## Scoring

Send a soldier into an opposing base's dashed ring. One runner picks up the flag and heads home. A carried flag has a gold outline in command view. In direct control follow the HOME bearing. Returning it to your own ring scores one point and awards 25 PLASTIK, even when your own flag is away. Carriers cannot board. Killing a carrier instantly returns the flag. Win by keeping the last HQ standing, capturing eight flags or leading the surviving teams after 12 minutes. Tied leaders draw. Enter restarts after the result in solo play.

For a solo opening, click the green HQ, then Bulldozer. After 12 seconds press 7, then N and click a green preview near the southeast of your starting plots. Wait for the bulldozer to arrive and finish the barracks. Send squad 1 north to Tan and train reinforcements for squad 2. Keep Sarge at home or lead a raid toward Gray. Take over a runner with Tab. A second Tab returns to command. Ordinary riflemen resume the flag run. A group movement order leaves the carrier heading home. Select just the carrier to reroute them.

## Command

| Input | Action |
| --- | --- |
| Enter, Esc, F5 | Solo start or resume, toggle pause, restart from pause |
| WASD, wheel, Home | Pan, zoom toward cursor, reset |
| Middle drag or arrows | Orbit and tilt |
| Right drag or Shift + middle drag | Pan across the ground |
| Middle + right drag | Steer horizontally and travel forward or backward vertically |
| Space | Center on the selection |
| R or Shift + R during placement | Turn the ghost 90 degrees clockwise or counterclockwise |
| Click or drag, Shift | Select, box select, toggle additional units |
| Q, 1, 2 | All, first squad, second squad with recruits |
| 3, 4, 5, 6 | Tank, turret jeep, helicopter, plane |
| Ctrl + 1 through 7 | Save selected group |
| Right click | Move in formation, run for a flag or focus an enemy unit or building |
| P then right click, H | Patrol, hold |
| Double click, Tab | Possess clicked unit, toggle first selected live unit |
| B | Buy land |
| 7 | Select bulldozers |
| G, T | Order generator or depot construction |
| N | Order barracks construction |
| U, I, O | AA gun, guard tower, pillbox |
| Supr / Delete | Kill selected units or demolish a selected building in command view |
| C, F | Possess Sarge, resupply |
| V, Y | Place garage, place airfield |
| R with barracks selected | Train rifleman |

Possession dives from the command view to eye level in 1.15 seconds. Tab reverses the flight. The battle continues throughout.

Each owned plot contains 5×5 cells. Generators occupy 1×1, depots 2×2, barracks and garages 3×3, and HQs and airfields 4×4. Every cell must be owned and free. Rotate to point the exit arrow into clear space. Left-click a green preview to dispatch a builder or right-click to cancel.

## Production

Click the friendly production building and choose a unit along the bottom. Right-click open ground with that building selected to set its rally point. Each building can train up to five queued orders, one at a time. Spending and slot reservations happen immediately. Select troops or click open ground to return to command. Production continues in the background.

| Building | Construction cost | Orders and training time |
| --- | --- | --- |
| HQ | Included, irreplaceable | Bulldozer 50 PLASTIK, 12 seconds |
| Barracks | 60 PLASTIK | Rifleman 40 PLASTIK, 12 seconds |
| Garage | 70 PLASTIK | Tank 90, 24 seconds or jeep 55, 16 seconds |
| Airfield | 90 PLASTIK | Helicopter 85 or plane 100, both 24 seconds |

Each team can operate all four production lines concurrently with one of each production building. Leave a clear departure lane along the arrow. Each team has 64 slots shared across infantry, crewed vehicles and unmanned bulldozers. A new vehicle and its starting driver take one slot together. Extra passengers keep their infantry slots. The HUD shows active units. Queued orders and a recovering Sarge also reserve space.

Only Sarge respawns. He returns on foot at HQ after 30 seconds with full health and his M-60, including after dying aboard a vehicle. Other casualties free their slots permanently. Train replacements at the corresponding production building.

## Construction and demolition

Select an idle bulldozer to open construction commands. A green ghost indicates a potential site. Red indicates a blocked, unaffordable or unowned site. A confirmed order reserves the PLASTIK. The bulldozer drives into position and spends 8 seconds building a generator, depot or defense, or 14 seconds on a production building. H, a new move order, loss of the builder or invalidation of the site cancels work and refunds the cost.

### Defensive buildings

Select an idle bulldozer with 7. The bottom row shows three defenses and their PLASTIK prices. Each occupies 2 × 2 cells. The ring shows horizontal reach during placement and when selected. Cover still blocks shots.

| Key | Building | PLASTIK | Health | Range | Role |
|---|---|---:|---:|---:|---|
| U | AA gun | 85 | 55 | 48 m | Alternating twin barrels against airborne helicopters and planes |
| I | Guard tower | 75 | 40 | 42 m | Elevated, slower shots over low cover |
| O | Pillbox | 65 | 85 | 26 m | Fast ground defense at close range |

These emplacements work automatically without a crew or a roster slot. Ground defenses also engage landed aircraft. They fire traveling rounds and can miss a target that changes direction. Computer commanders retain their existing construction priorities.

Double-click a friendly AA gun, guard tower or pillbox to operate it. You can also select it and press Tab or click Possess. Move the mouse to aim, hold left mouse to fire, and hold right mouse for the 2× sight. Tab hands control back to the automatic gunner. Manual control uses no soldier or additional roster slot. Only one teammate can operate a defense at a time.

The range ring and target categories govern automatic acquisition. In manual control you can aim freely at air or ground targets. The same gun cooldown applies and rounds still travel through the world. Destroying the defense returns its operator to command.

### Demolition

Right-click an enemy structure with troops selected to attack it. Enemy forces can also attack your buildings. Destruction removes the collider and services immediately. Pending training orders are refunded. Destroying the last building centered in a plot releases it for purchase. Units and buildings destroyed with Supr give no enemy kill credit.

Destroying an HQ, including with Supr, immediately eliminates the team. Its army, buildings, queues, income and flag leave play. Occupied plots become neutral. Any enemy flags held by that team return home. Solo play ends in defeat if Green loses its HQ. Eliminated LAN players spectate until the match ends. Keep the host connected.

## Territory and PLASTIK

Each team starts with 400 PLASTIK and four 20 × 20 plots around its base. B buys a free plot sharing an edge with owned land for 25. Place anywhere on clear owned ground. The entire foundation must fit. Left click confirms a green preview and right click cancels. Buildings block routes and take damage. Up to four generators can occupy a plot, counted by the position of their centers.

- A generator costs 60. Each adds three to the base income of two every five seconds.
- A depot costs 45. Its ring restores one health and one spare magazine to nearby friendly infantry every five seconds. Grounded vehicles gain two armor and one spare. Overlapping zones never stack.
- Infantry knockouts pay three and crewed vehicle kills pay ten. A recruit costs 40 and takes 12 seconds. A full field resupply costs 30 with a 35-second cooldown.

## Direct control

WASD moves, Shift sprints, Space jumps, C crouches, Z goes prone, left click fires, right click aims and R reloads. Reloading discards the partial magazine. Each weapon retains its ammunition when switching or returning to command. Switching waits for a reload to finish.

| Key | Weapon |
| --- | --- |
| 0 | Empty hands |
| 1 | M16 Semi-Rifle, one shot per click |
| 2 | M16 Auto-Rifle, hold to fire |
| 3 | M1 Bazooka, explosive anti-armor rocket |
| 4 | FRAG Grenade, short arc |
| 5 | Flamethrower, short continuous burst |
| 6 | Mortar, high arc |
| 7 | M-60, heavier automatic rounds |

Combat vehicles arrive with a soldier driving. Select the vehicle and press Tab to take control. Teammates can possess nearby infantry and press E within seven units of a grounded friendly vehicle with a free seat. E also dismounts. Tab returns to command and leaves the soldier aboard. A teammate can take over a seated soldier with Tab.

The jeep, tank and plane seat two. The first player drives and fires until a second takes over the gun. The helicopter also has left and right door seats. Door shooters use their own weapons, magazines and reloads within an outward arc. Active players move up in boarding order when someone leaves direct control. The last player gets both controls. The bulldozer alone operates remotely with no seats. Use Tab to control it and Tab to return.

W/S controls speed, A/D steers and the mouse aims the gun. W or Space launches aircraft, Space climbs and left Ctrl descends over clear ground. The helicopter hovers while the plane cruises and circles its order. Land before exiting. Losing the unit returns you to command.

Soldier bodies and wreck parts simulate for ten seconds, freeze and dissolve between 60 and 63 seconds. They never block movement or shots.

## Direct view and sandbox controls

On foot, look down to see the animated uniform and boots. Hands follow the weapon through recoil and aiming. Boarding with E or possessing a crewed vehicle gives a third-person view. Mouse look orbits independently of driving. The chase reticle marks the first obstruction or enemy on the firing line. In open space it marks maximum range, 80 units for mounted machine guns and 300 for tank shells. It disappears when that point leaves the playable view. The jeep driver is visible in the open cab.

Hold right mouse for a 2× gun sight in a tank, jeep, helicopter or plane. Left mouse fires. Release right mouse to return to chase view. The gold dot follows the mounted gun even at its elevation limits. Lead moving targets because rounds take time to arrive. Helicopter door seats keep the spread and drop of their own weapons. A driver with a human gunner and a bulldozer operator get observation optics without a firing dot.

Launch with `--cheats` for solo testing. In command view press F3, click Rifleman or a vehicle, then click clear ground to deploy it for free. Click again to deploy more. The +500 PLASTIK button works repeatedly. Esc, F3 or a right click closes the panel. Normal army limits and reserved production slots still apply.
