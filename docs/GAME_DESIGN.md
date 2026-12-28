# Conquest

Four armies fight to keep the last HQ standing. Choose King of the Hill, A Hose Too Far or Test Range in the briefing. You can run production, manage supply routes and direct a combined push from the strategy view. Take a unit yourself for a difficult fight. The camera travels directly from your current view to the unit, lifting only to clear terrain. Your other units keep their orders and an exposed base can still fall.

## The first match

1. Select Singleplayer or host from Multiplayer. Click a map and difficulty or use Up/Down for the map and Left/Right for difficulty. Enter starts the match. The LAN host chooses both. The minimap keeps north at the top.
2. You start with 400 plastik, a home HQ, a resource depot, Sarge, two grunts and a crewed dump truck. The truck immediately looks for a reachable load. Buy a bulldozer at HQ for 50. A second truck costs 45.
3. Select your bulldozer with **7**. Press **N**, check the ghost and build barracks on clear ground. Click the finished building to train troops. A garage adds tanks, jeeps and mobile repair. Leave a clear factory exit and a lane for trucks.
4. Clear a supply route. Press **M** to center the camera. Send a unit ahead to scout. On Hill the four ramps lead to collectible watches and gnomes. On Hose watch the two creek crossings. Infantry can wade through the water. Ground vehicles need a dry route and buildings need dry foundations.
5. After spotting a rival HQ, select troops and right-click its team on the top bar. Keep a scout nearby to maintain the attack. Cover your heavy weapons, destroy defensive guns and interrupt deliveries. In direct control the compass points to the nearest enemy HQ your army has discovered.
6. The top bar shows elapsed time and which teams remain. Health bars appear only for damaged units, vehicles and buildings on your team. Your HQ percentage appears on the top bar while it needs repairs. Only your team sees its construction plans, progress bars and truck loads. Scouts can spot enemy construction once work begins. Each team has one 150 HP headquarters. Losing it eliminates that army and spills its PLASTIK. Keep yours standing and destroy all three enemy HQs to win. Simultaneous destruction of the last HQs is a draw.
7. A solo match ends when you win or lose. Press Enter on the result screen to play again. Eliminated LAN players can watch surviving teams, including when the host is eliminated.

## Fog of war

Every team has its own map. In command view, the sky and all ground outside current sight are black, even on the minimap. Possessing a unit fades the sky and fog to light blue. Ground outside sight looks the same whether or not anyone has visited it. HQ locations and last reported PLASTIK remain available for orders. Panning, zooming, switching seats and taking direct control do not reveal ground.

| Sight radius | Sources |
| ---: | --- |
| 10 m | Wall, door |
| 24 m | Armed jeep mine |
| 57 m | Mine sweeper, bulldozer, dump truck, clinic, ammo tent |
| 65 m | Grunt, grenadier, bazooka man, machine gunner, mortar man, Scorch, tank, jeep, helicopter, medic jeep, Half-track, Dumdum, barracks, garage, airfield |
| 73 m | Sarge, HQ, depot, pillbox, Super barracks and Super garage |
| 81 m | Plane, AA gun, guard tower |
| 89 m | Sniper |
| 125 m | Radar tower |

The radius is measured horizontally. Vehicle crews share the vehicle's sight. Only finished buildings contribute. Terrain and walls still block direct shots. A spotter can guide a mortar over cover. You can also shoot manually into the fog. Unseen fire still travels and can hit you, but you only see the part of the flight inside your team's vision.

Order a squad onto dark ground to scout it. Once you lose sight of a moving target your troops continue to the last destination. They need fresh contact to track it again. A new building needs sight of its center and corners. A paid project stays yours when the scout leaves.

When a truck is selected, a hollow gold pin on the minimap marks PLASTIK last seen outside current vision. Right-click to investigate. A rival may have collected it in the meantime. Enemy HQs become shortcuts after discovery. Elimination is public. Defeated spectators and **F5** in solo debug mode can see the battlefield.

## Strategy controls

Click an idle Grunt, Sarge or Scorch with their usual weapon to see them acknowledge the selection. Group selection stays quiet. A soldier can start moving or shooting immediately during a gesture.

| Input | Action |
| --- | --- |
| WASD, wheel | Pan and zoom toward the cursor |
| Middle drag or arrows | Orbit and tilt down to 6° above level on flat ground. Zoom in for a side view |
| Right drag or Shift + middle drag | Pan along the ground |
| Middle + right drag | Turn and travel at the same time |
| Home, Space, M | Reset view, frame the selection, view map center |
| Top team panels | Click to visit a known base or its ruins. Right-click to attack a visible HQ or move to its known position |
| F2 | Locate the last attack on your base, bulldozer or collector. A flashing square lasts eight seconds. Use Tab first when in direct control |
| F4 | Toggle minimap. Click or drag to look, wheel to zoom, right-click to order |
| Left click or drag, Shift | Pick a unit or building. Shift-click toggles individual units or factories |
| Ctrl + drag | Select completed friendly factories even among troops. Shift-drag adds to a factory selection |
| Q | Select infantry and combat vehicles in groups of up to 64. Press again to cycle. Support vehicles keep working. |
| 1, 2 | Starting grunts, new infantry |
| 3, 4, 5, 6 | Tanks / jeeps, Half-tracks and Dumdums / helicopters / planes |
| 7, 8, 9 | Bulldozers, dump trucks, medic jeeps |
| F | Toggle Auto-Repair for selected bulldozers |
| Ctrl + 1 through 9 | Replace the corresponding selection group |
| Right click ground | Move in formation, then guard. Set one rally point for all selected factories on the field or minimap |
| Right click enemy | Attack. Pursue moving targets and stop with a clear shot. Amber lines mark attacks |
| Right click unselected friend | Escort the moving ally with a squad or medic |
| P then right click, H | Patrol a route, hold position |
| Double click, Tab, C | Possess clicked unit or defense, toggle direct control, take Sarge |
| Delete / Supr | Destroy selected units or a single building. Select one building before demolition. Demolishing home HQ eliminates your team |
| F11 | Toggle fullscreen |
| Esc, F5 | Esc opens or closes the menu. F5 resets from solo pause. LAN keeps running. Choose Disconnect to leave |

Sarge on a human team waits for your orders. Other infantry engage visible enemies on their own. Sarge returns 30 seconds after death if the home HQ is standing. If his usual spot is blocked, he uses a clear HQ exit or waits until one opens. A team can field **128 units** including queued units and a reserved slot for Sarge. An order or a control group can select up to **64 units**. When Q or a unit type key matches more, press the same key again for the rest. Shift-click preserves the other selected units when the squad is full.

## How plastik moves

Hill and Hose each start with **42,960 plastik**. Test Range starts with **83,280 plastik**. Each team owns 660, including 400 in the bank, a 75-plastik HQ, a 60-plastik depot, two 40-plastik grunts and a 45-plastik truck. Sarge drops zero plastik and respawns for free.

Each match randomly assigns Green, Tan, Blue and Gray to four distinct starts. The same assignment holds for the whole match, including late LAN joins. Your team color and F1–F4 debug controls stay the same.

**Test Range** has one base on a level plateau in each corner. Each plateau rises 16 m above the open center. Build on the summit or expand into the valley. A toy robot and a studded brick start on each plateau. The others require traveling down the slopes. Its 992 × 992 m terrain contains an 800 × 800 m playable square. Both areas are four times those of the original maps. The open field has 40 m checkers, dashed axes and a center square. Each quadrant has the same six toys. Find a race car, a die, a token stack and a handheld game in the valley. Each object holds 3,360 plastik, giving 20,160 per quadrant and 80,640 across the field. Use **M** and zoom out to follow your scouts down from the plateau.

**King of the Hill** has north, south, east and west starts.

| Map object | Count | Plastik each | Total |
| --- | ---: | ---: | ---: |
| Water gun | 2 | 2,400 | 4,800 |
| Robot | 2 | 2,400 | 4,800 |
| Walkie-talkie | 4 | 1,600 | 6,400 |
| Dog bowl | 4 | 3,200 | 12,800 |
| Battery | 4 | 960 | 3,840 |
| Watches, both models | 4 | 960 | 3,840 |
| Garden gnomes | 4 | 960 | 3,840 |
| **Map stock** | **24** | | **40,320** |

**A Hose Too Far** uses the four corners. Each corner has a water gun and walkie-talkie. The robots and lamps reward expanding along the bank, while the batteries sit at the crossings.

| Map object | Count | PLASTIK each | Total |
| --- | ---: | ---: | ---: |
| Water gun | 4 | 3,600 | 14,400 |
| Robot | 2 | 4,000 | 8,000 |
| Walkie-talkie | 4 | 2,400 | 9,600 |
| Garden lamp | 2 | 2,400 | 4,800 |
| Battery | 2 | 1,760 | 3,520 |
| **Map stock** | **14** | | **40,320** |

The collectible objects on every map are finite. Broken soldiers, vehicles, buildings and spilled cargo can also be reclaimed. The killing blast throws soldiers and broken parts. Nearby explosions can throw them again for ten seconds. The original timer then turns the material into a small pile. If debris flies over the map edge or lands on inaccessible terrain, its plastik settles on the nearest truck route inside the yard. Nearby piles merge without losing value. Anyone can collect them. Vehicles retain the price of their bundled driver even if the driver gets out. A separately trained passenger still carries their own value. Spent and disarmed mines leave their full 15 plastik. A defeated team's remaining money and orders become salvage at its base and factories. Debug grants are the only exception to the fixed supply.

Hits on foundations and finished buildings throw team-colored clumps from the impact. They tumble and bounce before trucks can pick them up. Small hits may throw a fleck before enough damage has accumulated to release a whole unit of plastik. A completed depot that loses 9 of its 36 HP releases 15 of its original 60 plastik. Destroying it then leaves 45 in the wreck.

Only a completed friendly resource depot can unload a dump truck and credit your treasury. An HQ never accepts deliveries. Select a depot to see the total PLASTIK received there. Green rays show loading and gold rays show unloading. If your last depot falls, loaded trucks outside the building keep their cargo and wait for another reachable depot. Keep 60 plastik and a bulldozer available to rebuild.

Leave room at both ends of the striped platform. A loaded truck compares the routes to both entrances. It lines up under the suction head, tips its bed and drives down the far ramp. Opposing arrivals wait for the crossing to clear. With one open end they back out. When driving, stop at either open ramp or on the lane beneath the nozzle to let the depot take over. The whole crossing takes 5.3 seconds. The bank receives the load when the pump finishes, before the truck leaves.

A truck holds **100 plastik**. It extracts 10 plastik per second from both objects and stains. A 12-plastik stain takes 1.2 seconds. A truck already carrying 85 needs only 1.5 seconds to fill from a larger source. The stock counter drops as the bed fills, and an interrupted truck keeps every unit it has collected.

Your automatic trucks choose the safe, reachable known source closest to their unloading depot, regardless of how much plastik it contains. If you have several depots, a truck uses the nearest reachable friendly one unless you chose a specific depot. With no reachable depot it searches from its own position.

Computer opponents survey distant toys and clusters of wrecks when the nearby supply falls below two loads per truck. A forward depot costs 60 PLASTIK and needs enough safe stock for two or three loads. A secure team can send a spare truck to a new route earlier if the site has at least six loads. It waits for results before opening a third route. Commanders avoid overlapping a rival’s investment and prefer sites their advancing troops can cover. Cutting the route or threatening the unloading lane can delay expansion.

Busy forward depots become small bases. The first priority is a guard tower. A barracks needs to put troops closer to a surviving enemy. The commander can add walls, ammunition, a pillbox or an anti-air gun depending on available space, traffic, budget and threats. A small mobile guard holds the approaches while trucks pass. Guards can be relieved or recalled to save HQ.

On Normal or above, watch exposed supply lines as a column marches past. Two to four attackers may break away to hit a working depot they can see. Cover, an escort or a gun can discourage the diversion. Most of the column continues toward the main objective.

A commander with less than 200 PLASTIK can divert an empty truck to a scouted, eliminated base with known salvage. Each team can send one dedicated truck per fallen base while the others keep working locally. A lone truck takes a full load within 60 m first. If local supplies run out, even a wealthy commander can send a recovery trip. Fighters can cut off the direct route, so watch the outer roads as well as the summit. The truck still needs a working depot to bank its cargo.

After a partial pickup, an automatic truck checks for another safe object or salvage pile within six cells (24 m). It repeats this after each pickup until full, out of nearby sources or under fire. Long detours around obstacles do not qualify. If destroyed, a truck leaves 45 plastik from its chassis plus every unit still in its bed. A full truck leaves 145, enough for two trips.

Select trucks with **8**. The order line connects each truck to the object or pile it is collecting, then to its delivery depot. Right-click an object or pile to collect it, or a depot to immediately return a partial load. **J** resumes automatic hauling and **H** stops it. You can also possess a truck and park beside a source or at an open unloading ramp.

## Construction

All four teams can build on any accessible, clear ground within current team sight, even beside a rival base. Placing a site reserves its listed price. Protect the build to avoid paying for replacements. The guide around the preview shows four-metre cells. The entire footprint must fit on suitable terrain inside the map, clear of resources, other buildings and reserved construction sites.

Select one or more bulldozers, choose a building and left-click to place it. **R** rotates the preview clockwise and **Shift + R** turns it back.

- **Clear the site.** You can place a ghost over units. Friendly troops and vehicles move aside when a dozer starts the assignment. A queued order waits its turn. Construction stays at 0% until the footprint is empty. Move possessed units and driverless vehicles yourself. An enemy on the site keeps its orders and can delay your build until it moves or dies.
- **Build together.** Every selected dozer drives to a work position. Their order lines meet at the current building or wall section. Each one that arrives adds its full build speed. The team pays once when placing the site. The building rises from a pool of plastik as work progresses.
- **Protect construction.** The first pour of plastik creates the finished building’s full hitbox. A depot at 50% has 18 of its 36 HP. Losing 9 HP sends it back to 25%. That damage knocks 15 plastik into collectible clumps around the site. An active dozer spends from your bank to replace the lost material. Small hits accumulate. A paused site costs nothing until workers return. When replacement funds run out, the crew waits for more plastik and resumes automatically. Even a paused site can be attacked. Right-click an enemy site to focus fire. At zero health the site is lost without a refund and its dozers move on to queued jobs. A wall loses only the section hit.
- **Queue sites.** Hold **Shift** while placing each building or releasing a wall drag. Choose another building with a hotkey or card as needed. Right-click to close the preview. The numbered markers show the first selected working dozer's route. Each dozer keeps its own queue.
- **Automatic help.** When a dozer finishes its last queued job, it heads to the nearest reachable friendly site within eight cells (32 m). It can pick up a paused foundation, start a paid ghost or join another crew. Each completion triggers another search. A wall drag counts as one project. If there is no nearby work, the dozer parks.
- **Auto-Repair.** Every bulldozer starts with this on. Press **7** to select the crew, then **F** or click **Repair**. A mixed group switches on together. Idle bulldozers drive to the closest reachable damaged friendly building within eight cells (32 m). Each dozer on site restores four HP per second. The order line points to the target and the HUD shows the remaining cost. A move, patrol, build order or direct control takes priority. **H** holds position until another order or **F**.
- **Repair cost.** Your bank pays for the plastik restored to the building, one HP at a time. Restoring 9 HP to a depot costs 15 plastik. The crew waits when the next HP is unaffordable and resumes when a delivery covers it. A small hit that released no whole plastik may cost zero to reverse. AI crews keep 45 plastik for a replacement truck, or 60 when they have lost all depots.
- **Interrupt and resume.** Moving, pressing **H**, taking control or losing a dozer clears its assignments. Paid sites keep their footprints and progress. Right-click an unfinished site with dozers selected to resume or help. **Shift + right-click** adds it after existing jobs. For a wall, click any unfinished section.
- **Cancel.** Left-click the unfinished site and press **Delete / Supr** to refund only its remaining reservation. Completed wall sections stay built. Demolishing a nearby building leaves your other projects intact. Unstarted ghosts are passable.

| Key | Building | Cells | Plastik | Purpose |
| --- | --- | --- | ---: | --- |
| G | Depot | 3 × 3 | 60 | Required for unloading. Forward depots shorten the return trip |
| L | Sandbag wall | 1 × 1 | 12 each | Click or drag in any direction. Start on an existing section to extend or turn a wall |
| B | Door | 3 existing wall cells | 24 | Select a dozer and click a straight run of finished friendly wall. Shift queues more doors |
| T | Field clinic | 2 × 2 | 45 | Restore 1 health or 2 armor and one spare magazine every three seconds |
| E | Ammo tent | 1 × 1 | 35 | Restore one spare magazine per weapon every half second |
| U | AA gun | 2 × 2 | 85 | Automatic air defense out to 48 |
| I | Guard tower | 2 × 2 | 75 | Elevated ground defense out to 60 m, 4 m beyond tank acquisition |
| O | Pillbox | 2 × 2 | 65 | Rapid ground fire out to 26 |
| K | Radar tower | 1 × 1 | 65 | Unarmed lookout with a 125 m sight radius and 50 HP |
| N | Barracks | 3 × 3 | 60 | Infantry and specialist training |
| V | Garage | 3 × 3 | 70 | Armor and support vehicles |
| Y | Airfield | 4 × 4 | 90 | Aircraft |

A radar tower takes one bulldozer eight seconds of uninterrupted work. While placing or selecting it, the cyan circle on the minimap shows its coverage. The tower shares live sight in every direction with the whole team. The dish rotation is cosmetic. Weapons retain their own range limits and enemy mines still require a sweeper. A damaged tower works at full range until it falls. You lose sight of any ground that no other observer covers.

Automatic defenses need no soldier. AA guns engage aircraft first. Guard towers and pillboxes engage ground units first. With no eligible unit in view, all three fire on the nearest visible enemy building in range, including active foundations. Select a gun and right-click an enemy building on the battlefield or minimap to focus on it. A red outline marks the target. While cover blocks it, the gun engages other threats. Press **H** or click **Auto fire** to clear the order. You can possess them with Tab or double click and shoot manually. Their normal cooldowns still apply. Direct control allows you to aim a tower out to 320 m or a tank shell out to 300 m. Cover still stops shots. Destroyed buildings lose their collision and services immediately. Any team can reuse the freed cells.

### Walls and doors

Use **7** to select your bulldozers. Drag with **L** to build a five-layer sandbag wall, 2.75 m tall. Diagonal runs and corners join on the same grid. Reusing an existing friendly section costs nothing.

Press **B** and point at the middle of three finished, aligned sections of your wall. Both arrows show the travel axis. The door follows the wall automatically, including on diagonals. Corners and junctions must remain intact. One dozer needs four seconds on site. The old wall keeps blocking during the work. If a required section falls, the crew cancels the job and refunds the 24 PLASTIK upgrade.

Only the owning team can cross. An approaching soldier or ground vehicle triggers the door from either side. The lane clears on the first tick, while the panels slide for 0.6 seconds. A straight door opens 8.8 m wide. It stays open for another 0.9 seconds once the lane clears. Bullets can pass through an open lane in either direction. The posts always stop shots. At full strength the door has 120 HP and holds 60 PLASTIK including the three wall sections. Destroying it frees all three cells.

Commanders shield guard towers with angled walls. Vehicles keep lanes through the yard and out to supply routes. The first positions cover threatened approaches, with longer wings on higher difficulties where space allows. A commander can spend 12 PLASTIK to close a breach between surviving sections after a raid.

## Field support

Select a bulldozer and press **E** for the small tent with brass markings or **T** for the large tent with white crosses. Both have an 11 m radius. E still boards or leaves a vehicle during direct control. The gold ring covers friendly troops, armed vehicles, crews and aircraft overhead. Clinics serve troops and vehicles near the ground. Only finished structures provide service. Overlapping zones never double the refill rate.

Autonomous units seek a clinic below 20% health or armor, or at their last hit point. A grunt runs at 1 of 4 HP. A tank keeps fighting at 4 of 20 armor and retreats at 3. The cyan line shows where the unit is going. Infantry sprint and aircraft land. A directly controlled unit stays under your control.

The closest reachable friendly clinic takes priority over ammo. If it falls, a wounded unit looks for another. Without a reachable clinic, the unit continues its normal orders and combat. Treatment continues until full health, then the previous task resumes.

A gold magazine icon flashes when supplies arrive. The nearest delivery produces one positional sound per pulse. An empty weapon starts a normal reload. A partially used magazine stays in the gun. Sarge can also replenish stowed weapons.

When the last round and all reserves are gone, autonomous troops and armed vehicles seek the nearest reachable friendly ammo tent. Select a returning unit to see its gold route. A detour preserves its orders until its weapon is loaded and reserves are full. Take direct control to steer it yourself. Your idle Sarge stays under your command. Keep a tent close to the front so units spend less time walking back. Each team must build and protect its own support buildings.

## Training

The buildings show what is happening on the production line. Watch the reservoir drain as an order progresses, the mold open to release the unit, and the intake lower when a truck delivers its load. The home HQ flag and pump run continuously. Pausing freezes the scene and the speed setting affects all of these motions.

You can build multiple barracks, garages and airfields. They produce units in parallel. Each has its own rally point and queue. Any one factory can use all available team slots. An upgrade takes 25 seconds and 125 plastik. It occupies that factory’s queue and needs no population slot. Watch the attachment rise on the factory and the label change when the upgrade completes. All buildings draw from the same team supply of plastik and share the 128-unit limit.

Select a finished barracks, garage, airfield or home HQ, then Shift-click others to add or remove them. Dragging a box picks units first and picks factories when no units are inside. Ctrl-drag always targets factories. Press Space to center the camera on the group.

The panel combines every available unit and upgrade into one set of cards. The summary counts buildings by type, busy factories and all queued orders including work in progress. Each card shows the total for that type and progress toward the next completion. Hover to see the price, training time and number of eligible and active factories. With a mix of regular and upgraded buildings, specialists go to eligible sites. You can upgrade the others while production continues.

- **Click** a card to spend once at the eligible factory with the least training time left in its queue.
- **Shift-click** a card to order one per eligible factory, up to your remaining plastik and team slots. For example, with three barracks and two airfields, Shift-click Grunt and then Plane to start five orders in parallel.
- **Right-click a card** to refund one matching order. Waiting orders go first. If every matching order is active, the least advanced one is cancelled.
- **Right-click open ground** on the field or minimap to send new units from every selected factory to that point. Select an individual building to give it a separate rally again.

Watch the mold split open as a recruit runs out of the barracks. The garage lifts its press for new vehicles. Give a rally order before delivery or wait until the unit clears the exit to take control.

A collapsing factory or depot kills its occupant while the center of the unit is inside the footprint. Waiting trucks and units already outside survive the collapse. A destroyed truck leaves its chassis value plus any undelivered cargo. Trained units inside the building count as casualties. Orders still in the queue are refunded.

If the front exit is blocked, infantry and vehicles try nearby lanes on all four sides. Ground units need a route to their rally. If every lane is blocked, the factory keeps the paid order and retries once a second. Open a gap or change the rally point to resume delivery. Losing a building refunds only its own pending orders.

| Producer | Unit or upgrade | Plastik | Seconds |
| --- | --- | ---: | ---: |
| HQ | Bulldozer / dump truck | 50 / 45 | 12 / 12 |
| Barracks | Grunt / grenadier / mine sweeper | 40 / 50 / 35 | 10 / 12 / 9 |
| Barracks | Super barracks upgrade | 125 | 25 |
| Super barracks | Bazooka man / machine gunner | 75 / 70 | 16 / 15 |
| Super barracks | Sniper / mortar man | 80 / 90 | 17 / 18 |
| Super barracks | Scorch | 80 | 16 |
| Garage | Tank / jeep / medic jeep | 90 / 55 / 75 | 24 / 16 / 24 |
| Garage | Half-track | 80 | 21 |
| Garage | Super garage upgrade | 125 | 25 |
| Super garage | Dumdum | 50 | 15 |
| Airfield | Plane | 100 | 24 |
| Airfield with a completed friendly Super garage | Helicopter | 85 | 24 |

A Super barracks or Super garage keeps its original production choices. Its neighbors still need their own upgrades. Helicopters use the airfield for takeoff and require one completed Super garage anywhere on the team at order time. Losing the last one blocks new helicopter orders. A paid order can still finish or be cancelled.

**Scorch** carries a flamethrower with 60 fuel per tank and has 7 HP. Close to within 14 m. Hold fire to sweep a small group. The stream travels through the air and stops at cover. The flames reach enemies within 3.2 m of the impact. On his own he fires short bursts from within 13 m. You can train more than one Scorch. Sarge is still the only soldier who returns for free.

**Half-track** has 15 armor, a two-person crew capacity and 64 rounds. It gives aircraft priority when it has no explicit target. Use one to cover tanks and trucks. **Dumdum** is a small remote demolition robot with 7 armor. Send it near an enemy on the ground or a building to light its fuse. Take direct control and press left mouse to time the blast yourself. The fuse burns for 0.3 seconds, so the enemy can intercept it. The blast can reach 13 m and a direct hit on a building deals 55 damage. Its chassis still leaves salvage.

Select or drive an armed jeep and press **X** to drop a mine behind it. It costs 15 plastik, arms after two seconds and needs eight seconds to reload. Once armed, each mine watches a 24 m radius for its owner. A mine sweeper detects enemy mines within 21 m and disarms them within 7 m. The mine stops providing sight when disarmed or detonated. Medic jeeps heal friendly infantry and repair friendly vehicles within 15 m, one target at a time. They require line of sight and cannot service buildings or themselves. Right-click your lead tank with a medic selected to keep it nearby.

## Direct control

On foot, use WASD, Shift to sprint, Space to jump, C to crouch and Z to go prone. Left mouse fires, right mouse aims with reduced sensitivity, and R reloads. A reload discards the partial magazine. Aiming a grenade or mortar displays a ballistic path, time and landing point. Check for obstructions and watch moving targets. Shots take time to travel.

A missed shot can still hit you. When a unit or defensive gun fires on its own, including on your attack order, its bullets and rockets keep flying until they hit something or leave the yard. The gunner still needs a target in acquisition range. Grenades and mortars follow gravity. The flamethrower still reaches 14 m. Firing while possessing infantry, a vehicle or a gun keeps that weapon’s direct-control range, even if you return to command while a round is in flight.

Each soldier keeps the equipment assigned to their role, including when firing from a helicopter door. A mine sweeper carries a detector. **Only Sarge can switch weapons.** Each of his weapons keeps its own ammunition when you switch or return to command.

When you return to command, Sarge keeps his own uniform and uses the stance and hand movements of the soldier trained on that weapon. Watch him shoulder the launcher or plant the mortar and handle the shell. Both M16 variants use the Grunt's technique. His pistol retains his original actions.

| Key | Sarge’s loadout |
| --- | --- |
| 0 | Empty hands |
| 1, 2 | M16 semi-auto and automatic |
| 3, 4, 5 | M1 bazooka, frag grenade, flamethrower |
| 6, 7, 8, 9 | Mortar, M-60, sniper rifle, Sarge pistol |

**E** boards or exits a grounded friendly vehicle. **Tab** returns to command, leaving the soldier aboard. W/S drives, A/D steers and the mouse aims. Hold right mouse for the sight. Use Space to climb and left Ctrl to descend. Aircraft lift 8 m above the local ground before moving forward. Land before leaving an aircraft.

The plane fires twelve small missiles per load. A missile travels at 96 m/s, splashes within 3.6 m and has a 110 m limit under direct control. Lead a moving target when firing manually. AI pilots lead at launch, and a sharp turn can dodge the missile.

The driver also controls the gun when alone in a tank, jeep, Half-track, plane or helicopter. A second player takes the gun. The helicopter has two extra door seats with individual weapons and ammunition. A truck and a medic jeep each have one driver. Bulldozers and Dumdums are remote. All other vehicles start with a driver.

Autonomous Grunts look for empty friendly vehicles within ten building cells (40 m). They walk to the vehicle and take the driver seat. A held position, a supply trip or direct control takes priority. A Grunt following your explicit movement order can board when already within reach. Specialists and Sarge keep their roles.

## Opponents and sandbox

If a scout saw you fire, its commander can investigate your launch position. An unseen hit gives away the direction of incoming fire. Guards have to find you before they can shoot back. A guard checks for a clear firing angle while reinforcements approach from the sides. At most three units investigate. Under repeated fire Sarge can switch to a sniper rifle or a bazooka, spending his own ammunition. Nearby defenses can check the reported patch at extended range while their team has sight. A wall still blocks their shots. Move after firing to leave the guards searching your old position.

A missed round from a distant firefight can damage a truck without sending a squad off to hunt the gunner. Under repeated aimed fire, bulldozers try to repair from the side of HQ and a spare crew can build sandbags across a low firing lane. Shoot from a different direction to get around new cover.

Commanders can run multiple production lines and attack from the perimeter or across the middle. Their first raid needs enough available troops and an unthreatened base. A rally at the bend helps keep the faster vehicles with their infantry. Guards respond to local threats. If a wave loses over half its fighters, the survivors fall back, leaving a guard while they build a larger force. An opponent close to finishing your HQ can press the attack. After a failed attack through the middle, watch the sides of the yard. An opponent can march through a fallen base to reach your weaker flank. Repeated losses to towers make a mortar crew a priority. Order a mortar crew to attack a building to lob shells over cover. High obstacles can still stop the projectile. The crew needs a clear view to pick targets on its own. A commander with too little income to reach the larger target eventually tries a smaller group again.

| Difficulty | Planning interval | Earliest raid | First assault size before reserves | Ordinary truck target |
| --- | ---: | ---: | ---: | ---: |
| Very easy | 9 s | 3:30 | 4 | 1 |
| Easy | 6 s | 2:42 | 5 | 2 |
| Normal | 4 s | 1:54 | 6 | 3 |
| Hard | 2 s | 1:36 | 6 | 3 |
| Very hard | 1 s | 1:22 | 6 | 3 |

Even a Very Easy commander can pay for a second truck when two depots are working. This lets one crew take the long road while another finishes the short trips near home.

A prosperous commander can run up to three home barracks, two garages and two airfields on Normal and above. Working remote depots can grow into defended bases with a tower, an extra barracks and ammunition supplies. A forward barracks can train reinforcements close to the fighting and serve as a meeting point for an assault.

Towers cover the departure roads. Pillboxes, AA guns and short runs of wall protect exposed approaches. Each commander varies the positions of the guns and the shapes of the walls. A confirmed attack can change which side gets the next line. On Normal and above, siege units concentrate on the objective and lighter guns cover them.

After a heavy attack or a hit on HQ, a commander holds new attacks for twelve seconds and remembers the threatened approach for a minute. Guards cover that side while a bulldozer rebuilds. A force with a working barracks can set aside part of its first new delivery for a tower or an AA gun. Holding a road under pressure can force an enemy to spend on defenses and delay its next wave.

With only one mature depot, a commander can save its 60 PLASTIK replacement cost plus the price of the most expensive worker without a backup. That means 105 with one truck and spare dozers, or 110 with only one dozer. Even with several depots, a lone collector on a mature route warrants a 105 reserve in case an enemy follows it home. After a failed attack or an incursion, a commander with two collectors on such a network keeps this reserve while regrouping. Both trucks can fall together on the same road. Under attack, replacing the depot and both workers can require 155. It can spend part of those savings to preserve HQ, the last depot or a threatened flank. If the route collapses, the commander can cancel queued orders or unfinished optional sites to restore it. A missing dozer adds 50 to the bill. A commander that cannot afford a new truck can assign one or two fighters to the last collector. They escort the moving truck on the way out and back. Once the team has another 45 PLASTIK they can rejoin their squad. Without enough recoverable PLASTIK a commander can still go broke.

A commander cut off from the yard will train or recall a bulldozer to fit a 24 PLASTIK door in a friendly wall. If the enclosure belongs to an enemy, a fire team targets a breach. Without an affordable retrofit, the commander can dismantle its own sandbags to widen a gap. When a route already exists, a well supplied army can use a spare builder for a shortcut that saves at least 40 m of grid travel to the ramp. A threatened flank can receive sandbag cover beside its pillbox before the usual base expansion.

AI players use the same queues and finite economy. They build an ammo tent near their departure road as they mobilize. A team with empty weapons can prioritize a replacement while saving enough for a new dump truck. A human player taking a team over LAN replaces that team's strategic planner.

On every difficulty, a commander can prioritize building a field clinic after a soldier or vehicle loses at least half its health. A mobile medic favors wounded units. Idle AI bulldozers can be sent beyond their usual eight-cell radius to repair damaged buildings. The HQ and last depot take priority. The cost comes from the same plastik bank as construction.

### Debug menu

Launch solo with `--debug`. **F1** takes Green, **F2** Tan, **F3** Blue and **F4** Gray. **F5** returns all teams to AI control. Losing your HQ also switches to observation while the fight continues. Press a surviving team's key to take over. These shortcuts work during possession. Switching releases your unit and returns to command view. In debug mode **F7** locates an attack, **F8** toggles the map and **F5** also selects observation during pause.

Press **F6** in command view. Choose a team, then **Troops**, **Fleet** or **Buildings**. Click a card and then click the map as often as needed. The **+500** button adds plastik to the chosen team. Unit slots still apply and Sarge remains unique. Right click, Esc or F6 closes the menu.

Buildings appear fully built for free. **R** rotates the preview and **Shift+R** rotates it back. Drag a wall to place a row. Right click cancels a drag. Red cells mean the whole placement is blocked. The bottom panel explains why. Move units off the footprint first, since instant placement skips the normal clearing step. Super factories start upgraded and operate just like paid buildings. The four home HQs remain unique. Debug actions are unavailable on LAN.
