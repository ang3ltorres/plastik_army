# Architecture

The executable owns one King of the Hill session at a time. It uses the sibling simplegl checkout for SDL3, OpenGL ES, text, glTF, sound, ENet and Jolt. The game defines the mission, team colors, jobs, production rules, tactics, animation choices, camera, HUD and LAN command vocabulary. No external content parser runs at game startup.

## From input to a frame

- `main.cpp` parses options and recreates `Game` on restart. The chosen difficulty survives the restart. The default solo game begins at a briefing.
- `game.cpp` pumps SDL, samples continuous movement and look inputs, drives fixed 60 Hz ticks and renders interpolated frames. `command.cpp` distinguishes clicks from camera drags, projects onto the yard and controls placement, selection and possession. `camera.cpp` implements the strategy camera and transitions.
- `orders.cpp` translates intentions to simulation actions. Strategic orders use a 64-bit team selection split into two 32-bit fields. Host and local execution use the same checks for recipients, costs, seats and targets. Production cards carry a signed code shared by training and cancellation.
- `Game::MissionStep` updates active shots before `Mission::Tick`. Tick resolves buildings, production, commanders, pilots and order execution, then accounts for casualties and hill timing. Direct driving, walking, firing, entity animation, collider poses and one Jolt step follow. Contact sounds and effects are consumed once.
- `panel.cpp` draws the building preview, construction, transfers, markers and HUD. `minimap.cpp` bakes the terrain and scenery into an offscreen texture. Live objects, routes to targets, the camera footprint and interaction stay separate. Neither render rate nor visibility grants income or advances an order.

## World and ownership

`Map` stores shared art, the baked yard, the physics world and owning entity pointers. The soldier and vehicle views are non-owning. Four teams have 64 fixed roster slots each. Each soldier has an independent Jolt virtual character. Vacant, mounted and transferred bodies are parked outside play. Slot zero stays reserved for Sarge. Production reserves slots up front, except upgrades. A vehicle with a driver uses the driver's slot and each extra passenger already owns a slot.

A `SquadMember` links its soldier, optional human pilot, vehicle, orders, selection groups and a queue of construction IDs. `Mission::Take` and `Release` transfer state between the soldier and the local or remote player. Each recruit starts with the equipment in its InfantrySpec. Only Sarge can change weapons. ArmyMen::Equip enforces this for local and network commands, including door passengers. Seat promotion is stable, with active human pilots first. The first seat drives and shares the weapon until a gunner takes over. A bulldozer uses a command slot with no physical crew. Automated defense guns have independent operator ownership.

A casualty releases possession and invalidates follow and focus orders before a roster slot can be reused. After crew release, `Map::UpdateCollisions` removes a destroyed vehicle's boxes, creates its independent wreck and retires the active vehicle. Shots store the launch platform's stable collider handles. Wrecks borrow the shared rig and never hold a freed vehicle pointer.

## Yard, navigation and orders

`tools/yard.py` converts the local 4koth mission to four GLBs and the text file `hill.yard`. The KOTH1 header describes 125 × 125 samples with spacing four. The remaining records describe scenery bounds and finite resource instances. `Yard` loads these, retains the seven resource meshes and creates the removable barriers. `simplegl::HeightField` supplies matching triangle interpolation, collision geometry and picking. The playable area spans 400 × 400 around the origin. The summit is at (0, 5, 0).

Infantry and vehicles have separate 201 × 201 navigation grids at spacing two. The vehicle grid expands obstacle clearance. `RefreshRoutes` rebuilds the dynamic masks after an obstacle, gate, resource or structure changes. Version changes invalidate cached plans. `NavigationGrid` caches up to 128 reverse distance fields per grid and uses 16-bit distances and cell IDs. Keep the cell count within 65,535 or widen both types. A formation shares a field whenever each destination has a clear last leg. Long straight segments remove grid turns. Jolt still resolves local character motion.

`Mission::Act` staggers decisions over six ticks. Explicit focus targets interrupt movement only with line of sight. A moving target updates the shared approach and individual formation destinations. A patrol swaps both endpoints and shared approach cells. A temporary lane-clearing order lets stationary allies yield. `support.cpp` tracks moving escorts and handles line-of-sight repair. `mines.cpp` runs detection and disarming before proximity damage.

## Production and resource accounting

`buildings.cpp` owns territory, footprint checks, site clearance, adjacent work positions, construction and demolition. Each paid site lives in `Mission::projects` under a monotonically increasing ID. Footprints, pending depot limits and the cost of all remaining sections stay reserved while paused. The first work tick assigns the active section a stable building index and its finished Jolt box. It also updates both route grids. Unstarted sections stay passable. Combat and picking use the same targets as completed buildings. Building::Ready gates services, manual defense control, repairs and finished-model rendering. Plot ownership is checked at all footprint corners, which covers every touched plot because the largest building spans 16 units and each plot spans 20. Losing a required plot cancels and refunds the remaining work.

`SquadMember::work` names the current project and `buildQueue` holds subsequent IDs. `LeaveWork` clears only the individual dozer's assignments. `Mission::Work` counts arrivals before applying one fixed tick per contributor. The approach search favors separate work positions. Before the first pour, `ClearFootprint` checks only sites with assigned crews. Passengers share the driver's movement. Enemies, directly controlled allies and driverless vehicles block work without receiving orders. A queued or paused ghost has no effect on traffic.

`Order::clearing` identifies a temporary detour for a friendly unit. The search favors separate straight exits, falling back to a distance field around obstacles. The order ends when work starts, the site loses its crew, the project ends or a player takes control. Guards whose posts are now blocked stay outside. Collectors keep their hauling state through the detour.

Progress uses integer units of 1 / (duration in ticks × maximum HP). A worker adds maximum HP per tick. One point of damage subtracts the duration. The HUD rounds remaining fractional HP up. A lethal hit removes the collider and advances the queue or wall line without granting a refund. Completion activates services on the existing target. `EndProject` removes the ID from every friendly queue, advances affected dozers and refunds unfinished sections only on cancellation. A replacement AI dozer can rejoin paid work.

Summit construction allows one project per team. LeadingClaim selects the most advanced project, breaking ties by earliest ID. Rendering and the single shared collider use that same claimant. The first completion wins and refunds the other teams' outstanding claims. A hill HQ shares the model of the home HQ but has no production site and does not control team survival.

`Force::Enqueue` spends once. `Mission::Deliver` checks vehicle exits at delivery time. A preferred pad blocked on the vehicle grid triggers a deterministic search along the four faces. A unit temporarily occupying the normal pad delays delivery. `Force::Cancel` removes the newest matching queued order and returns its original cost. The active timer restarts only when its item is removed. `Force::HasSlot` includes outstanding orders and Sarge's return.

`economy.cpp` distinguishes fixed objects by positive ID and deposits by negative ID. Zero means no assignment. The hauler evaluates reachable pickup and delivery perimeters, loads for 240 ticks and unloads for 100. Loading reduces the source and increases cargo. Only unloading credits the side. A destroyed truck contributes its cargo to the wreck. Route danger can trigger a retreat and escort request. Direct control and explicit collection orders take precedence.

`remains.cpp` derives fragments from the model. Corpses and wrecks simulate for 300 fixed ticks, then transfer their value to a nearby compatible deposit or create one. Merging keeps the older ID and position so an inbound truck stays valid. The four original blob shapes represent different pile sizes. Empty piles are erased. This keeps long fights from accumulating inactive skeletons or vehicle entities.

## Opponents and victory

`commander.cpp` takes one report per planning decision. It counts queued and deployed forces, checks enemy pressure, selects construction sites in a team-relative coordinate frame and reserves funds for a replacement collector and summit attempt. A second pass assigns guards, escorts, raids, assembly positions and siege formations. The five strategies vary cadence, reserves and composition. Bot orders go through the same production, construction and supply methods as player orders. No OpenRA code or runtime is used.

`Mission::Capture` opens the gates after 300 seconds and records the owner's continuous hold. Demolition resets the active clock. The longest completed whole-second hold remains for timeout scoring. Eliminated teams cannot win. Solo defeat ends the local round. An eliminated LAN host continues simulating and serving other players.

## Combat and rendering

- `weapon.cpp` sweeps each fixed-step projectile against Jolt and enemy soldiers. The launcher's own boxes are excluded. A nearer soldier supersedes a more distant solid hit. Splash uses distance and cover. `Trajectory` samples the same travel function in six-tick segments for the grenade and mortar sight. The displayed arc is a preview. Moving targets and shot spread still matter.
- `effects.cpp` separates simulation from bounded visual pools. Tracers, rockets, spinning grenades, mortar shells and flame jets use the local ordnance art. A blast expands through a dome, ground ring, flash and drifting smoke. Opaque geometry writes depth first. Alpha and additive passes depth-test without overwriting it.
- `vehicle.cpp` uses traveled distance for wheels and track UVs, terrain samples for suspension and an on-demand simplegl spring body for physical impacts. Hull, turret, muzzle and sight derive from the same sampled pose. Vehicle pathing stays kinematic. The local suspension settles and releases its dynamic body.
- `armymen.cpp` selects native uniform clips. `first_person.cpp` partitions the skinned mesh by joint influence. The camera sees a headless lower body, arms and weapon sharing the original GPU textures. Each role keeps its own RTS skeleton for all views and ragdolls. The game fits seated, crouching and prone poses once per uniform from its default pose. Sarge attaches alternate equipment to his animated wrist in world view. In first person he uses the matching specialist’s arms and weapon. `world.cpp` handles team tint. `sfx.cpp` applies distance, direction and cover filtering and handles order acknowledgments.
- `--mute` skips the audio device. Effects and sound choices must never change the gameplay random sequence. Attack warnings are local. Home HQ and hill HQ reports take priority over ordinary buildings and supply units. F2 can revisit the last position after the warning fades.

## LAN

`multiplayer.cpp` runs host-ordered input replication over simplegl's ENet transport. The host assigns slots, shares seed, participants, difficulty and team layout, and releases commands for fixed ticks. Clients replay the history on late joins. The host checks mission state every 120 ticks. Protocol `0x4b4f540e` supports automatic site clearance. Checksums include building ownership, project IDs, clearance assignments, equipped weapons, the next construction ID, paid projects, progress and individual queues. Bump it when changing the wire format or command meanings. Use matching Linux builds and local content on a trusted LAN. State checks detect divergence. There is no snapshot correction, platform-independent physics guarantee or public matchmaking.
