# Capture the flag demo

The host runs the simulation. Each of the four teams has six bots. Two board
their assigned tanks and drive between the endpoints of a lane. Four run for
enemy flags. Human players are additional units, assigned Green, Tan, Blue
and Gray in pairs. The host and first joining player are both Green.

The overview uses the navigation grid as its background. Team squares mark
bases, the colored centers follow the flags, and the white marker shows the
local player and facing direction. The overview shows all teams, including
units outside the player's view.

## Rules

- A runner picks up a flag by reaching its base. Returning the flag to the
  runner's base scores one point, even if its own flag is away.
- An eliminated carrier returns the flag to its original base. Foot soldiers
  and players both respawn after three seconds.
- Soldiers walk around bases and during firefights, run across open ground and sprint home with captured flags. Walking speed is 2.4 units per second. Shift runs at five times that speed.
- Soldiers shoot visible opponents within 32 world units. Four hits eliminate
  a soldier. Friendly fire is disabled. A bot moved from the driver seat to the turret can fire the cannon.
- Players and bots collect and deliver flags on foot. Boarding a tank returns a carried flag. There are no ammunition or weapon pickups yet.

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

## Tank controls and ammunition

Approach a friendly tank and press **E** to enter or exit. **F1** requests
the driver seat and **F2** requests the gunner seat, including from outside.
The host grants each seat to one human at a time. Taking the wheel moves the AI driver into the empty gunner seat. If a human claims that seat, the bot returns to infantry duty. Joining as gunner leaves an AI driver in place.
An empty driver seat leaves the tank stationary.

Use **W/S** for forward and reverse and **A/D** for steering. The gunner
aims with the mouse, zooms with right click and fires with left click.
At zero armor, a tank ejects its players and repairs for 12 seconds.

**R** replaces the magazine and discards any rounds still inside it. Empty
weapons reload automatically while spares remain. A rifle starts with 30
rounds and four spare magazines. Reloading takes 1.8 seconds. Each tank
shares one 12-shell cannon magazine and three spares between successive
gunners. Reloading it takes four seconds. The HUD shows remaining rounds
and counts spare magazines separately.


## Rifle handling

Hold the left mouse button to fire or tap for a single round. The right mouse
button steadies the rifle. Running increases spread. Crouching and going prone
reduce it. Repeated shots raise the muzzle until the rifle settles. Bots use
the same rifle and usually pause after three shots. They make decisions at
10 Hz and choose when to fire, change stance, reload or run.
