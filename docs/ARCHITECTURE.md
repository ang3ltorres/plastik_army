# Architecture

Game owns SDL input, the fixed 60 Hz loop, simplegl GLES rendering and audio. Map owns Jolt, geometry and actors. The sibling simplegl project builds dependencies including Jolt, fastgltf, miniaudio, FreeType and ENet. Keep mission-specific rules out of the engine.

## Mission path

main.cpp selects the desktop by default. --skirmish and --lan use the existing glTF map and flag mode. On restart the outer loop destroys Game before constructing a fresh one. --mute skips creating the audio engine and voices.

table.cpp creates a shared triangle mesh for collision and rendering. DeskPaint and CaptureRing provide non-colliding graphics. The desktop uses a two-unit grid. A copy inflated by two cells routes tank centers around obstacles. Navigation fields are shared per goal. Vehicles use the existing kinematic hull and turret bodies. Navigation is planar and static. Mission::ClearLane handles local traffic separately. Moving AI checks the next stretch for idle, unselected teammates. A temporary waypoint uses the blocker’s own clearance grid and expires after the squad passes. New orders replace the waypoint immediately. This does not reroute around empty hulls or solve moving crowds.

Mission stores 24 stable slots referencing map-owned actors. Parked soldiers stay outside the arena and skip update and targeting. Possession transfers combat state to Player, leaving one active capsule. Releasing restores the AI, or leaves the soldier parked as a driver. Team and physics state continue ticking. The tank belongs to a crew slot until dismount. Empty tanks cannot act.

command.cpp handles SDL events, orthographic projection, ground picking, orders and MissionStep. The mission tick resolves projectile impacts, economy, AI decisions staggered across six ticks, and press control, then updates movement and Jolt. panel.cpp renders press graphics and UI in a 640-unit high logical view. The direct camera uses perspective and projects press markers from the same view matrix. Game owns pause, input mode and sound. LAN replication continues to use its original 40 actors and separate seat logic.
