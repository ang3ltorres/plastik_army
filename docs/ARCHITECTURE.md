# Architecture

Game owns SDL input, the fixed 60 Hz loop, simplegl GLES rendering and audio. Map owns Jolt, geometry and actors. The sibling simplegl project builds dependencies including Jolt, fastgltf, miniaudio, FreeType and ENet. Keep mission-specific rules out of the engine.

## Mission path

All launches use Four Flags on the desktop. The --lan option enables a host or client transport. On restart the outer loop destroys Game before constructing a fresh one. --mute skips creating the audio engine and voices.

table.cpp creates a shared triangle mesh for collision and rendering. DeskPaint and CaptureRing provide non-colliding graphics. The desktop uses a two-unit grid. A copy inflated by two cells routes tank centers around obstacles. FormationRoutes shares an approach cell among slots connected by clear ground. Infantry and ground vehicles use separate approach cells, with a second set for the return leg of patrols. Each unit heads directly to its own slot when the way opens. Construction invalidates cached fields and RouteGoal checks that the final stretch is still clear. NearestOpen scans outward for blocked destinations. Each grid reuses a flood queue and recycles the least recently used field at 128 entries. Ground vehicles drive directly to a visible goal or follow the field to the last visible cell before a blind turn. ClearSegment walks crossed cells and rejects diagonal squeezes between blocked corners. Steering eases the throttle through turns. The bulldozer travels at 11.2 units per second and turns at 3.5 radians per second. Vehicles use the existing kinematic hull and turret bodies. Navigation is planar. Building changes refresh both clearance grids. Mission::ClearLane handles local traffic separately. Moving AI checks the next stretch for idle teammates. Solo selection protects a unit from yielding. LAN selection is local, so only direct control and active orders protect units there. A temporary waypoint uses the blocker’s own clearance grid and expires after the squad passes. New orders replace the waypoint immediately. This does not reroute around empty hulls or solve moving crowds.

Mission stores 256 stable slots in four consecutive blocks of 64 referencing map-owned actors. Parked soldiers stay outside the arena and skip update and targeting. Possession transfers combat state to Player, leaving one active capsule. Releasing restores the AI, or leaves the soldier parked as a driver. Team and physics state continue ticking. Empty combat vehicles cannot act. The bulldozer uses a dedicated roster slot for orders and remote control. Its placeholder soldier stays parked outside the simulation.

Each Force owns four stable ProductionSite entries. Recruitment stores an optional vehicle type. A missing type trains infantry. Game::Train checks selectedSite, then Mission::Recruit or Mission::Purchase validates resources and capacity. Force::HasSlot counts active units, the Sarge reservation and every queue. Mission::Produce ticks each occupied queue. Mission::Deliver activates the first vacant non-captain slot and assigns the site's current rally point. Vehicle delivery uses YardClear. AI uses Build and Purchase as well. There is at most one active production site per category.

buildings.cpp owns placement, construction, routes and damage. Mission::Build requires an available bulldozer and assigns an approach point on the vehicle grid. Work rechecks the foundation before commissioning. Only initial deployment and test fixtures call Construct outside that workflow. Active buildings have a stable index and a Jolt box. DamageBuilding removes the body, refunds pending training, updates the economy and frees the plot if empty. Zero-health records remain for safe order references. RefreshRoutes starts from terrain masks to preserve overlapping clearances.

Mission::Strike handles direct and splash impacts. Explicit attacks stop at firing range when line of sight reaches the target collider. AI raiders and ground vehicles can focus production buildings. Other units fire opportunistically if there is no visible enemy soldier or vehicle.

Mission::Casualty releases possession, clears focus references and parks the old soldier. ResetAt initializes a newly trained recruit or a returning captain. Vehicle seats retain their order until all casualties have been processed, so one wreck earns one kill. Mission::Eliminate cancels production, clears assets and ownership, returns flags and retargets the AI. LAN keeps the host clock running for spectators until all peers can finish the round.

Each team’s first slot is Sarge. Mission::Tick bypasses autonomous control for human captains until ordered. Captains on unoccupied teams follow Mission::Plan.

HudFont rasterizes Army Rust at the framebuffer density using FreeType. It reuses the atlas until the native pixel size changes. A small fallback subset renders missing punctuation. The panel and pointer use the same 640-unit logical height.

camera.cpp shares the perspective basis between rendering, ground rays and HUD projection. CameraFlight follows a reversible quintic timeline in local frame time. command.cpp handles SDL input and MissionStep. Right-click commits on release after ruling out a camera drag. grid.cpp clips projected cells and uses simplegl Renderer::fill_triangle for fills.

Snap aligns footprint corners with the four-unit lattice. Action::Build sends quarter turns relative to the team front in target. The simulation resolves world facing for the model, exit, spawn and debris. LAN peers require protocol 0x464c4708 and matching builds. The mission tick resolves projectile impacts, economy, AI decisions staggered across six ticks, and flag pickup and delivery, then updates movement and Jolt. panel.cpp renders bases, structures, plot previews and UI in a 640-unit high logical view. The direct camera uses perspective and projects flag markers from the same view matrix. Game owns pause, input mode and sound.

Mission::Capture uses map-owned flags and stable roster indices, including the possessed slot. A flag's home stays fixed while its position follows its carrier. The 16 × 11 ownership grid is independent of the movement grid. Placement previews check the footprint, price and nearby work positions. Confirmation also checks route connectivity. Generators affect income. Depots pulse every 300 ticks. Per-plot generator counters include the starting generator.

VehicleKind selects a rig and handling values on the shared Tank actor. All five rigs expose base, turret and cannon nodes. The unarmed bulldozer uses the last two for blade arms and blade. Aircraft reuse the turret node for rotor or propeller rotation. The helicopter also has a gun node. Its muzzle and visible gun share Tank::CannonTransform. Game::VehicleRay uses Tank::Shell or the door arc for both cameras. The sight uses the firing pose at the simulation tick and omits the local vehicle mesh. Shots keep a pointer to the firing vehicle, which remains allocated for the match. The Jolt ray filter excludes its hull and turret during flight, sight projection and AI visibility checks. Helicopters and planes climb above cover before following a route. Planes steer into a circuit. Ground vehicles use the inflated grid. The tactical mission combines steering and firing for one operator.

WeaponSpec holds firing mode, capacity and projectile parameters. ArmyMen stores ammunition per weapon, with the equipped magazine in rounds and magazines. Transfer copies it across possession. ShotEffects sweeps projectile segments, applies gravity to lobbed rounds and checks occlusion for splash. Both M16 variants share one GPU mesh. WeaponView uses the wielder’s team tint in both camera paths.

## Ragdolls and wrecks

Map::Step consumes recorded deaths, advances Jolt and ages the remains in fixed ticks. Map::UpdateCollisions removes both vehicle colliders permanently on destruction. Each Remains temporarily owns a simplegl::Debris assembly. Soldier joint centers and limits in remains.cpp correspond to the ten joints of the current GLB. The arms share Grip. Tank parts use GLB bounds and transforms. Gameplay and cosmetic randomness are separate. LAN peers share the initial random seeds for gunfire, impact variants and debris.

After 600 ticks the interpolated transforms are baked and the assembly is destroyed. Rendering uses a depth-writing Bayer dissolve from tick 3600 to 3780. The sibling simplegl branch feat/physics-debris supplies both APIs. Its physics and mesh3d tests cover body recycling, ray exclusion, landing and pixel coverage.

BuildingModel::Load partitions textured triangles into rigid sections. HQ uses gaps between the platform, can, mast and two panels in the scaled army_hq_1 mesh. Barracks welds coincident positions at load time to identify complete shells across material and UV seams. Shell bounds assign each to the platform, press, hopper, mold, hose or one of two stacks. Launch directions rotate with the model. Other mesh buildings use triangle centroids. One joint per section and duplicated corners prevent torn or stretched triangles. The standing model, placement ghost and remains share the same mesh. Shatter builds Jolt bodies from the section bounds. The generator uses the original RTS melting tank. Field depot blocks and helipad markings reuse their visible dimensions and transforms.

## Four Flags networking

The host orders commands and advances the 60 Hz clock. Every peer simulates the same mission and Jolt world. The host never waits for a player to send an input for the next tick. simplegl::NetworkHost carries reliable ordered messages via ENet. Commands occupy 28 bytes. A record adds the tick and player slot. The protocol assumes matching little-endian Linux builds. Bump the protocol constant when the record layout or simulation changes.

orders.cpp converts a local selection to a 64-bit team-relative mask split across two 32-bit fields. The host assigns the sender slot from the connection. Game::Execute validates the command against current simulation state, including possession, costs, target team and available units. Every slot has a Player capsule and shares the same weapon meshes. SquadMember::Actor identifies the current combatant for damage, targeting, supply and capture. The pilots run in stable slot order. Local input and drawing must never change gameplay state outside this path.

multiplayer.cpp retains ordered changes and periodic checksums for one round. Late joins receive the seed and replay batches of records up to the committed tick. Input and old sounds are suppressed during catch-up. A disconnect releases the pilot and returns an unoccupied team to AI planning. Every 120 ticks clients compare a sample of gameplay state with the host. A mismatch ends that client with the offending tick. There is no automatic state correction or host migration.

## Team paint

CreateTeamMesh in world.cpp assigns a simplegl texture upload callback for vehicles, weapons and buildings. NeutralPaint takes the brightest channel and lifts midtones while preserving alpha. The conversion runs before mip generation. The original GLBs stay unchanged. Draw calls supply TeamColor through the existing GLES tint uniform. Infantry already uses an untextured neutral skinned mesh. Keep new team meshes free of baked vertex colors.

## Jeep and crew

Every combat vehicle starts with a roster soldier. Tank::crew holds stable roster pointers. ArrangeCrew keeps active players ahead of AI occupants while preserving order within each group. Only the first seat updates movement, accepts vehicle orders and earns knockout credit for the attacker. DriveTank reads the second player's cannon input when present and the two helicopter door shooters' personal triggers before clearing any input. The host sends the team layout in the welcome record before replay. Seat indices and vehicle ammunition participate in the LAN checksum.

Mission::SetCrew parks the on-foot character while mounted. The open jeep renders that soldier's mesh with a shared seated pose in hull space. The gun and driver rotate independently. The last exit clears the driver and settles the interpolation endpoints so the empty vehicle stays parked. Closed vehicles use the same crew rules.

The jeep GLB contains the chassis, rear yoke and gun. The hull collider ends at seat-back height so the open windshield does not intercept outgoing fire. AI sights from the rear mount and Tank::Shell uses the transformed muzzle for automatic rounds. The local generator in tools/rts_assets.py excludes half-track group 3 and fits the seat and steering wheel to the infantry rig.

## Local rendering and debug deployment

simplegl can return the skinned bind mesh during animated GLB loading. SoldierModel uses this once to extract the local body and arms. The head stays on the complete model used by other players, drivers and debris. The body uses the normal motion clips and the arms share the camera-space weapon transform. The chase camera casts from above the rig toward the desired camera position and tilts down when constrained.

Mission::Deploy activates one roster slot for either normal production or solo debug spawning. Delivery handles queue timing. DebugSpawn validates slot reservations, grid and occupancy without touching queues. The command-line parser rejects combined LAN and cheat flags.
