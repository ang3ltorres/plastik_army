# Conquest economy and upgrades

## First five minutes

Select the HQ and order a bulldozer. Press **7**, then **N** and place a barracks. While it rises, send a scout to find a battery or walkie-talkie. Press **8** and right-click the object to collect energy. **J** gives collection decisions back to your trucks.

When the barracks finishes, select HQ and pay for **Super HQ**. The pump appears when the upgrade completes. You can now upgrade the barracks for heavy infantry or build a garage. Complete a garage, keep a barracks standing, and buy **Super-Duper HQ**. Look for the spinning dish. Each factory needs its own upgrade, so keep a second line available while the first one changes over.

Keep a guard near the HQ exit before ordering radio support. A Radio Operator takes 60 seconds to train, and a drop needs another 45 seconds to prepare. You can leave the operator behind cover and send scouts to provide sight for the landing.

Gold **P** means PLASTIK. Cyan **E** means energy. Both are stockpiled at depots and paid when you place an order. Right-click a production card to cancel the newest matching order. Cancelling unfinished work returns the reservation, less any PLASTIK already knocked loose. Finished equipment consumes energy. Reclaim its PLASTIK from the wreck.

## Melting buildings

Select a finished structure to preview its refund. Double-click **Melt** or press **Shift+Delete**. This returns half the remaining PLASTIK, including completed upgrades. A building with an energy cost also returns half the share of its energy corresponding to its remaining health. The game rounds down to whole units. A radar at 25 of 50 HP returns 50 P and 37 E. Trucks can collect the remaining 50 P from its stain.

The footprint clears immediately while the model sinks into the puddle. A factory also refunds all unshipped orders in full. HQ, occupied structures and walls reserved for a door cannot be melted. Ordinary **Delete** still blows up a finished building and leaves all its material on the ground. On an unfinished site **Delete** cancels the order.

## Sources

The PC skirmish maps use the starting banks in each mission's `game.cfg`, placements in `objects.cfg` and the currency and capacity in each source configuration. The extra Test Range has four symmetric resource clusters. No multiplier is applied at load time.

| Map | Starting P / E per team | Sources on the ground | Field P / E | Whole match P / E |
| --- | --- | --- | --- | --- |
| King of the Hill | 2,000 / 1,000 | 20 | 42,000 / 15,200 | 54,600 / 19,200 |
| A Hose Too Far | 2,000 / 800 | 14 | 34,000 / 34,000 | 46,600 / 37,200 |
| Test Range | 2,000 / 1,000 | 4 matching sets | 84,000 / 32,000 | 96,600 / 36,000 |

The last column includes the four banks and four deployed starting groups. Each team has 1,150 P in its HQ, depot, truck and two Grunts. Sarge respawns while HQ stands and carries zero P. Each team has one HQ. Losing it removes the team from Conquest.

| Original yard object | Currency | Capacity | Hill | Hose |
| --- | --- | ---: | ---: | ---: |
| Water gun | P | 6,000 | 2 | 4 |
| Dog bowl | P | 5,000 | 4 | 0 |
| Mega robot | P | 5,000 | 2 | 2 |
| Lamp | E | 12,000 | 0 | 2 |
| Walkie-talkie | E | 2,000 | 4 | 4 |
| Battery | E | 1,000 | 4 | 2 |
| Watch, including digital | E | 800 | 4 | 0 |

The four garden gnomes are solid scenery in the original Hill map. Trucks ignore them. A truck loads at 30 per second up to **150**. It can top up from nearby sources of the same material. Assigning the other material sends a loaded truck to a depot first. If the truck is destroyed, its energy load becomes a separate cyan pickup. A PLASTIK load merges with its chassis value.

## Technology and prices

Prices, production times and original prerequisites come from the supplied PC edition's `base.x/objects/army/configs/obj_army_*.cfg`. Times are simulation seconds for one production line or one building after the first pour. Allow for travel and a single setup stroke of 0.9 seconds per structure or 0.4 seconds per wall section or wire post. Each site finishes independently. Loading and factory exit time are additional.

A damaged foundation automatically replaces up to one lost PLASTIK per simulation tick from the team bank. It waits when the next payment is unavailable. Extra dozers have no effect on that rate. Completed buildings still need a dozer to repair them.

| Requirement | Structure or local upgrade | P | E | Seconds |
| --- | --- | ---: | ---: | ---: |
| Starting building | HQ | 400 | 0 | 15 |
| HQ | Resource depot | 500 | 0 | 30 |
| HQ | Barracks | 300 | 0 | 15 |
| HQ | Guard tower | 200 | 0 | 20 |
| HQ | Barbed wire post | 50 | 0 | 5 |
| Barracks | Upgrade HQ to level 2 | 400 | 0 | 40 |
| HQ 2 | Garage | 400 | 0 | 15 |
| HQ 2 | Anti-aircraft gun | 150 | 0 | 15 |
| HQ 2 | Pillbox | 300 | 0 | 30 |
| HQ 2 | Super barracks | 400 | 0 | 40 |
| HQ 2, barracks and garage | Upgrade HQ to level 3 | 600 | 0 | 40 |
| HQ 3 | Super garage | 400 | 0 | 40 |

| Trained at | Unit | P | E | Seconds |
| --- | --- | ---: | ---: | ---: |
| HQ | Bulldozer | 200 | 0 | 20 |
| HQ | Dump truck | 150 | 0 | 20 |
| HQ 3 | Radio Operator | 400 | 0 | 60 |
| Barracks | Grunt | 50 | 0 | 10 |
| Barracks | Grenadier | 75 | 0 | 15 |
| Barracks | Mine sweeper | 50 | 0 | 10 |
| Super barracks | Bazooka man | 125 | 0 | 30 |
| Super barracks | Machine gunner | 100 | 0 | 20 |
| Super barracks | Sniper | 250 | 0 | 40 |
| Super barracks | Mortar man | 150 | 0 | 30 |
| Garage | Jeep (minelayer) | 100 | 100 | 30 |
| Garage | Medic jeep | 100 | 150 | 30 |
| Garage | Half-track | 100 | 150 | 40 |
| Garage | Tank | 200 | 250 | 50 |
| Super garage | Dumdum | 50 | 150 | 15 |
| Airfield | Helicopter | 150 | 250 | 40 |
| Airfield | Plane | 200 | 300 | 50 |

Super factories keep their basic production lines. Helicopters require an operational Super garage to start production. All aircraft launch from airfields.

## Barbed wire

Select a bulldozer, press **Ctrl+L** and drag in any direction. Hold **Shift** to queue another stretch. Posts reuse corners, including paid posts still under construction. A finished post connects automatically to friendly posts and guard towers within four cells (16 m) along clear, reasonably level ground. Posts are solid. The strands stop enemy ground units while allowing the owner through. Shots and aircraft can cross. Take out a post to open a gap.

The AI builds wire at guard towers after screening the approach with sandbags. It checks the truck route before ordering the post and keeps a reserve for another Grunt.

## Minelayer

Select a Jeep or drive it directly. The jeep places a trap behind its rear wheels on clear ground. All three arm after 2 seconds, grant 24 m of sight, and require 8 seconds between deployments.

| Key | Trap | P | E | Effect |
| --- | --- | ---: | ---: | --- |
| X | Mine | 50 | 0 | Blasts enemy ground troops and vehicles |
| Shift+X | Glue bomb | 100 | 0 | Traps enemy ground units in a 20 m area, releasing them over the last 3 of 15 seconds |
| Ctrl+X | Thumbtacks | 100 | 200 | Destroys enemy ground vehicles that drive within 6 m and remains in place |

Move a mine sweeper within 21 m to detect an enemy trap and within 7 m to clear it. Swept or consumed traps leave their PLASTIK on the ground. Energy is spent on placement.

## Radio Operator

Press **Z** to cycle through unoccupied operators on foot. They stay out of the **Q** army selection. Choose a request on the operator's command bar. When it is ready, click its card again, then left-click ground that your team can see. Right-click on the battlefield to stop aiming or right-click the card to refund an unlaunched request.

Take direct control with **Tab**. Use **1**, **2** or **3** to request support, then left-click to designate a visible point through the reticle. **0** cancels the request. Both views use the same operator, countdown, bank and sight check.

| Key | Request | P | E | Preparation | Result |
| --- | --- | ---: | ---: | --- | --- |
| 1 | Paratroopers | 500 | 200 | 45 s | Five machine gunners, starting after 3 s, half a second apart |
| 2 | Magnifying glass | 100 | 300 | 60 s | A focused burn for 8 s after a 2 s warning |
| 3 | Bombing run | 200 | 400 | 75 s | 18 impacts along a strip from the direction of your base, beginning after 2 s |

Each operator can prepare one request. A drop reserves five of the team's 128 slots. Each successful landing transfers 60 P into a soldier and leaves a 40 P canopy deposit. A blocked landing returns the entire 100 P package as salvage. Spent strikes leave their PLASTIK at the target. Energy is consumed at launch. Losing an operator before launch leaves the reserved PLASTIK on the ground and releases the energy. A launched mission survives the operator. Losing HQ ends all outstanding calls and transfers their remaining material to the defeated base.

## Conquest additions

| Requirement | Addition | P | E | Seconds |
| --- | --- | ---: | ---: | ---: |
| HQ | Wall per cell | 25 | 0 | 3 |
| HQ | Door retrofit on three walls | 50 | 0 | 5 |
| HQ | Ammo tent | 100 | 25 | 10 |
| HQ | Medical tent | 150 | 50 | 15 |
| HQ 2 | Radar | 200 | 150 | 20 |
| HQ 3 | Airfield | 350 | 150 | 25 |
| Super barracks | Scorch | 150 | 0 | 25 |
| Airfield | Plane | 200 | 300 | 50 |

Two wall cells cost as much as one original wire post. A door uses three existing sections, so it retains the value of the surviving material. Basic cover and infantry remain available to a team that has run out of energy. A radar costs the PLASTIK of a tower and the energy of a Half-track for its long sight radius. The two tents together cost half a depot and 75 E. The airfield and one plane commit 550 P and 450 E after the final HQ upgrade.
