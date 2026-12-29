# Roadmap

## Playable now

Linux and Android players can share a Conquest lobby over ENet. The signed Android test build has touch controls for command, possession, construction and squads. The WebAssembly build uses separate browser rooms. The three targets share the menu, briefing, command HUD and battle report.

All seven ground vehicles carry momentum over ramps and drops under direct control. Nitro, analog touch steering, banked flight and AI attack runs work in the same simulation. The nine vehicle models store attachment positions and collision shapes in glTF.

Solo and LAN share map setup, nine colors, fixed or random starts, resources and per-bot difficulty. The host assigns up to eight seats and seals the roster before loading. Solo offers optional [Boot camp tips](GAME_DESIGN.md#boot-camp). [Squad buttons](GAME_DESIGN.md#squad-buttons), [reinforcements](GAME_DESIGN.md#rally-flags), [attack reports](GAME_DESIGN.md#attack-reports), staggered formations, attack-move, queued stops and [field kits](GAME_DESIGN.md#field-kits) support multi-front play. [Field orders](GAME_DESIGN.md#leading-from-the-field) link the same squads to direct control. The end report compares troop counts and both banks over time, with a solo rematch on a new seed.

[Mission saves](GAME_DESIGN.md#saving-a-mission) capture the live battlefield in five numbered slots and one quick slot shared by Singleplayer and LAN. A host can save during LAN play and start from a solo or LAN snapshot with different people, commanders and AI difficulties.

Team fog of war covers all ten maps, direct control and the minimap. AI commanders scout, work from remembered resources and investigate unseen fire. The renderer skips hidden actors, effects and uncharted terrain where depth permits.

Conquest supports [all ten multiplayer maps](MAPS.md). Unassigned starts shuffle every match. Compare relief maps and choose the battlefield at the solo or LAN host briefing. The last surviving HQ wins. Each army can field 128 units in squads of up to 64. Commanders can build and staff forward supply bases. Up to eight armies share finite supplies and can build on any clear, accessible ground. The player can command a squad, operate a building, ride or drive a vehicle, and take direct control of infantry. The backyard, units, effects and audio use privately converted prototype content. The demo supports solo play with five AI settings and eight players over LAN. See [game design](GAME_DESIGN.md) for the actual rules and controls.

[HQ progression](ECONOMY.md) ties both currencies to the original PC skirmish prices and technology requirements. A battery powers vehicles and special orders. A water gun supplies PLASTIK. At HQ 2 a team can build garages and upgrade individual barracks. HQ 3 unlocks Super garages, airfields and Radio Operators. The operator can call paratroopers, a magnifying glass or a bombing run. The Minelayer can deploy explosive mines, glue bombs and thumbtacks. Friendly posts and guard towers connect with barbed wire.

Ground units use model-specific clearance beside toys, sandbags and buildings. Drivers can back out of tight turns. Commanders survey toys and wreck clusters for forward depots. They check the loading route before paying, then transfer an automatic truck. After successful deliveries, the AI can fortify the outpost and train reinforcements there. Select a depot to check deliveries. Melt a spare factory to help pay for a new supply route. A stranded AI can do the same if the refund will cover its missing equipment.

A bulldozer prepares each [construction site](GAME_DESIGN.md#construction) and moves on. Poured buildings can rise in parallel, take damage and replace lost PLASTIK. Recruits and vehicles leave their production buildings in play. Each 3 × 3 depot serves one truck at a time. Both ramps accept deliveries. [Work vehicles](GAME_DESIGN.md#planning-a-route) compare drivable approaches, pass through gaps beside buildings and ask idle guards to move aside. Ground vehicles can drive on the platform. Defensive guns attack buildings and accept designated targets, and guard towers outrange tanks. Attacking a facility while it is occupied can destroy both the building and the unit.

Five-layer walls support diagonal joins and owner-only sliding doors. Commanders can retrofit a sealed perimeter, focus fire on hostile walls and build cover beside their guns. Ground vehicle contacts follow the visible structures. The rebuilt plane fires splash missiles and the flamethrower reaches a wider group. Team paint preserves the original fixed details.

[Melee](GAME_DESIGN.md#melee-and-escape) gives every infantry kit two strikes in first person and command view. Soldiers can defend themselves at arm’s length and break through layered fences to reach supplies. Test close encounters around ramps and doorways during the next playtest.

Autonomous shots cross the yard. Long-range hits from a controlled unit can draw a local search and return fire. Repeated fire on HQ can prompt protective walls, with repair crews working from the safer faces of the building.

The HQ flag, pump and final dish, factory machinery, depot, radar and guns animate on the mission clock. Vehicle parts follow travel and recoil. Soldiers have individual idle cycles, weapon actions and fitted driving poses. Grunt, Scorch and Sarge also acknowledge individual selection.

[Field kits](GAME_DESIGN.md#field-kits) reward scouting. Infantry and ground vehicles can contest a team-wide speed boost, faster weapon cycling or a one-time heal.

## Next milestones

Track [simulation and rendering cost](PERFORMANCE.md) alongside these milestones, especially at the team cap and during large firefights. The muted benchmark can replay both stresses on the current Linux build.

1. **Human playtesting.** Observe first-time players through their first energy delivery, first HQ upgrade, first collector loss, first ramp assault and one restart. Measure how soon they can field a dozer, understand the objective and recover from setbacks. Rebalance only after comparing several starts and seeds.
2. **Movement and battlefield feedback.** Evaluate the creek crossings with several haulers and opposing vehicle columns. Inspect close terrain, slope clearance, camera obstruction and hover labels at small window sizes. Track time spent stuck and the number of cancelled jobs.
3. **Stronger opponents.** Compare reserve policies, escort survival, mine responses and anti-air purchases over a wider seed matrix. Reduce repeated unsuccessful assaults and improve vehicle formation spacing without granting opponents additional income.
4. **Network hardening.** Exercise mid-round joining, reconnection and command history on separate PCs. Bound replay cost with state snapshots if measurements justify it. Keep command validation and checksums covered.
5. **Art and delivery.** Replace or secure rights to every restricted prototype asset. Refine the fitted low and seated poses with authored clips and add two-handed grips for Sarge’s alternate weapons. Measure sustained CPU and GPU frame times on an Android device, then check the touch layout against display cutouts. Use the [emulator results](PERFORMANCE.md#android-emulator--29-december-2026) as a repeatable CPU and draw-count baseline.
