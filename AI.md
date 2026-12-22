# Capture the flag demo

The host runs the simulation. Each of the four teams has six bots. Two board
their assigned tanks and drive between the endpoints of a lane. Four run for
enemy flags. Human players are additional units, assigned Green, Tan, Blue
and Gray in LAN slot order, repeating for slots four through seven.

The overview uses the navigation grid as its background. Team squares mark
bases, the colored centers follow the flags, and the white marker shows the
local player and facing direction. The overview shows all teams, including
units outside the player's view.

## Rules

- A runner picks up a flag by reaching its base. Returning the flag to the
  runner's base scores one point, even if its own flag is away.
- An eliminated carrier returns the flag to its original base. Foot soldiers
  respawn after three seconds. Players respawn immediately.
- Soldiers shoot visible opponents within 32 world units. Four hits eliminate
  a soldier. Friendly fire is disabled. Tank crews patrol without firing.
- This demo gives the flag task to bots. Human players can fight alongside
  them. There are no ammunition or weapon pickups yet.

## Adding a map

1. In `map.cpp`, set the navigation grid origin, dimensions and sample spacing
   to cover the playable ground. The origin's Y coordinate is the reference
   ground height. The sampler accepts elevations within 2.6 units of it.
2. Set each sector's base X/Z, two lane X coordinates and the start and end Z
   coordinates. Keep the entire tank footprint and turning circle clear.
   Vehicles follow authored endpoints. They do not plan around terrain.
3. Check that each base is reachable from every other base. The grid supports
   one floor per cell. A bridge over a second walkable surface needs a
   different navigation representation.

`ai.cpp` builds shared distance fields for fixed destinations. Supply a stable
goal such as a base, since each distinct destination cell adds a cached field.
Agents choose nearby steps down the gradient at 10 Hz. Jolt moves them at
60 Hz. `battle.cpp` selects tasks, checks visibility and issues fire orders.
The host sends poses, flag scores and shots. Each client resolves damage
to its own human player locally.

All LAN peers must use the same build. The demo uses all 40 actor slots.
A full snapshot with eight players is 1,192 bytes, just below the transport's
1,200-byte limit. Split or compress snapshots before adding more actors.
