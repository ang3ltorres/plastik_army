# Architecture

Game owns SDL input, the fixed 60 Hz loop, simplegl GLES rendering and audio. Map owns Jolt, geometry and actors. The sibling simplegl project builds dependencies including Jolt, fastgltf, miniaudio, FreeType and ENet. Keep mission-specific rules out of the engine.

## Mission path

main.cpp selects the desktop by default. --skirmish and --lan use the existing glTF map and flag mode. On restart the outer loop destroys Game before constructing a fresh one. --mute skips creating the audio engine and voices.

table.cpp creates a shared triangle mesh for collision and rendering. DeskPaint and CaptureRing provide non-colliding graphics. The desktop uses a two-unit grid. A copy inflated by two cells routes tank centers around obstacles. Navigation fields are shared per goal. Vehicles use the existing kinematic hull and turret bodies. Navigation is planar and static. Mission::ClearLane handles local traffic separately. Moving AI checks the next stretch for idle, unselected teammates. A temporary waypoint uses the blocker’s own clearance grid and expires after the squad passes. New orders replace the waypoint immediately. This does not reroute around empty hulls or solve moving crowds.

Mission stores 64 stable slots in four consecutive blocks of 16 referencing map-owned actors. Parked soldiers stay outside the arena and skip update and targeting. Possession transfers combat state to Player, leaving one active capsule. Releasing restores the AI, or leaves the soldier parked as a driver. Team and physics state continue ticking. The tank belongs to a crew slot until dismount. Empty tanks cannot act.

Mission::Purchase checks the selected vehicle's price, quota and parking space before creating a vehicle. Preview and AI use the same checks. Map::SpawnVehicle creates the actor and its two Jolt bodies for both initial and purchased vehicles. The next free soldier slot becomes its driver. Force::strength counts all enlisted soldiers and Force::purchases counts extra vehicles. Rifleman production uses their difference, so a vehicle can arrive during a pending infantry order.

command.cpp handles SDL events, orthographic projection, ground picking, orders and MissionStep. The mission tick resolves projectile impacts, economy, AI decisions staggered across six ticks, and flag pickup and delivery, then updates movement and Jolt. panel.cpp renders bases, structures, plot previews and UI in a 640-unit high logical view. The direct camera uses perspective and projects flag markers from the same view matrix. Game owns pause, input mode and sound. LAN replication continues to use its original 40 actors and separate seat logic.

Mission::Capture uses map-owned flags and stable roster indices, including the possessed slot. A flag's home stays fixed while its position follows its carrier. The 16 × 11 ownership grid is independent of the movement grid. Buy and Build perform the same validation in preview and commit mode. Generators affect income and replacement timers. Depots pulse every 300 ticks. Building markers do not modify navigation or collision.

VehicleKind selects a rig and handling values on the shared Tank actor. All four rigs expose base, turret and cannon nodes. Aircraft reuse the turret node for rotor or propeller rotation. Helicopters and planes climb above cover before following a route. Planes steer into a circuit. Ground vehicles use the inflated grid. The tactical mission combines steering and firing for one operator. Legacy network seats are separate.

WeaponSpec holds firing mode, capacity and projectile parameters. ArmyMen stores ammunition per weapon, with the equipped magazine in rounds and magazines. Transfer copies it across possession. ShotEffects sweeps projectile segments, applies gravity to lobbed rounds and checks occlusion for splash. The mission alone exposes the full inventory. Both M16 variants share one GPU mesh.

## Ragdolls and wrecks

Map::Step consumes recorded deaths, advances Jolt and ages the remains in fixed ticks. Map::UpdateCollisions swaps the live tank colliders out of play on destruction and restores them at repair. Each Remains temporarily owns a simplegl::Debris assembly. Soldier joint centers and limits in remains.cpp correspond to the ten joints of the current GLB. The arms share Grip. Tank parts use GLB bounds and transforms. Gameplay and cosmetic randomness are separate. LAN peers derive local effects from death transitions, so final poses can differ.

After 600 ticks the interpolated transforms are baked and the assembly is destroyed. Rendering uses a depth-writing Bayer dissolve from tick 3600 to 3780. The sibling simplegl branch feat/physics-debris supplies both APIs. Its physics and mesh3d tests cover body recycling, ray exclusion, landing and pixel coverage.
