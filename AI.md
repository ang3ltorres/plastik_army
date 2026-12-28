# Conquest commanders

Each team starts with one HQ. Destroying it eliminates that team. The last surviving HQ wins. On King of the Hill the center opens immediately and the four watches contain 800 energy each. The garden gnomes provide cover. On A Hose Too Far commanders assemble on their bank of the creek before a crossing. Ground vehicles route through dry fords. Infantry can wade.

Each match shuffles team colors among the four starts. Opening raids and forward supply planning follow neighboring bases. On Test Range an infantry column can take over two minutes to reach a rival. For routes longer than 400 m, commanders allow one extra second per five additional meters along the route through the rally point.

## Following an opponent

Run `./build/plastik_army --debug --mute` and start a solo match on Normal. Press F5 for an unrestricted view of the four commanders. Click a rival's name in the top bar to watch its base. Look for the bulldozer leaving HQ, trucks unloading on the depot deck and the first barracks going up. Click another team to compare its opening. Orders keep running when you possess a unit.

The [difficulty table](docs/GAME_DESIGN.md#opponents-and-sandbox) describes the earliest assault times and planning intervals. The AI pays the same prices, uses the same crews and factory queues, and can run out of PLASTIK. The numbers in the table guide its decisions. A commander may wait longer to replace a truck, repel an attack or assemble a larger wave.

## What commanders know

The four commanders use the same [sight radii](docs/GAME_DESIGN.md#fog-of-war) on every difficulty. Switching to F5 changes only what the spectator can see. Use F1 through F4 to take over an army and inspect its own map. At the start of a match a commander knows the possible starting locations. The shuffle that assigns colors stays hidden until a scout finds a base.

A spare Grunt can check the next reachable scouting waypoint. When any unit sees that waypoint, the commander crosses it off the list. An automatic truck without a known source can look for one. Commanders remember scouted HQs, towers and last-known PLASTIK and energy sources. A new delivery counts as enemy traffic only if someone saw it. Guards need a current sighting to aim. Losing the target leaves a ground destination, so withdrawing a scout can make a whole assault lose its focus.

### Placing radar

At HQ 2 or higher, a commander with 150 E and at least 250 P above its reserve samples eight directions around the base or a working depot at 90% of radar range. At least two points inside the map must be out of sight. A friendly radar or radar project within 100 m of the site center already covers that request. The commander waits out a defensive alert and keeps enough PLASTIK for a Grunt after the purchase.

At home the AI aims behind a completed guard tower once it has a working economy, five fighters and a defender. A forward depot needs a gun, active traffic and at least 300 units of cargo delivered across both resources. A frontline barracks and an ammo tent can take priority. Raiding squads can target visible radar to cut off the defender's view.

## Marching together

On Normal and above, a long assault with at least four attackers and three ground units uses the middle of the ground column as its reference. Fast vehicles ease off if they outrun the line. The aircraft cover a point about 32 m ahead and keep their normal flight behavior. Inside 112 m the vehicles can break formation. A fighter sent to cut a supply line or help defend the base can also use its full speed.

The center is measured by remaining distance to the objective. A single scout out in front or a replacement still crossing the yard has little influence. The local OpenRA ground squad implementation was a useful reference for the idea of keeping a group together around a representative member.

## Field kits

A commander can send one nearby fighter to a visible supply case. It checks for a clear route within 36 m and yields to local threats, treatment and explicit guard work. The detour borrows the fighter for up to 18 seconds at a time without overwriting the original order. Taking human control ends the detour. A unit that simply happens to pass through a case can claim it too.

## Drawing fire

Fire a bazooka from the ridge above an enemy base and move after firing. [The response planner](src/response.cpp) remembers the launch cell only if the defending team saw the shot leave the weapon. Otherwise it searches along the incoming direction, with no shooter ID or exact distance. A guard can move sideways to see past the ridge, while a second soldier approaches from another angle. Breaking sight and leaving the patch lets you evade them. Camping there risks a duel with Sarge or a nearby tower.

Direct hits beyond a Grunt's usual firing range can start an investigation. For autonomous fire the commander ignores hits more than two cells past the intended range or farther than 84 m. Even a stream of cross-map strays can only deal damage. Two qualifying hits from one area within eight seconds confirm a volley. A guard responding to these hits gets a destination within eight cells of its original post. For a direct attacker the limit is 18 cells for infantry and 24 for vehicles. A commander keeps one report at a time and prioritizes damage around home. Repeated attacks on remote buildings can draw a mobile relief force.

Repeated hits justify another search. They cannot reveal a hidden attacker by themselves. Guards check short sidesteps along the incoming line and look for a visible shoulder or turret above cover. A guard taking the lead chooses a new firing position. A wall or hill that covers the whole target still blocks the shot.

Watch the bulldozers as you fire along a base road. Repair crews prefer the sides of the building or a position behind it. A spare dozer can try to block repeated low shots with a short wall. Changing your angle can expose the HQ again. Rocket barrages keep the repair crews busy because a single blast can flatten a new section. When HQ falls below 75% health under repeated heavy fire, a worker can pause nearby construction, repair HQ and finish the original project afterward.

An empty truck hit on the road can turn back. The commander ignores the abandoned destination while the truck avoids it. The next survey can still ask for support at a contested pickup. Protection for a team's last truck remains independent of reports about incoming fire.

## A soldier trapped behind wire

A Grunt can use its rifle stock even with no magazines left. [Close combat](src/melee.cpp) runs on individual soldiers between commander decisions. A nearby infantry threat takes precedence over rearming. A mobile soldier can take a short step into a blow. An opponent can back out of reach.

An empty soldier seeks a reachable ammo tent first. When cut off, it looks for a visible post, wall section or door leading back to supplies. If no tent is available, it checks the path home. It favors an opening requiring fewer hits and tries to cut straight through a thick wall. A new gap ends the detour. The guard or patrol order stays in place. Hold prevents automatic breaching. The human captain waits for an order.

## Following a decision in code

1. [Mission](src/mission.cpp) advances at 60 Hz. A team without a human commander gets a decision when its next planning tick arrives.
2. [Commander](src/commander.cpp) builds an `ArmyReport`. Orders already paid for count toward the production plan. Each army has 128 stable slots. The [unit mask](src/unit_mask.hpp) records any combination of these slots in four 32-bit words. A wave can take at most 64 available fighters. A soldier inside a factory or on the way to a medical tent cannot fill a place in the next attack.
3. [Perimeter planning](src/perimeter.cpp) checks whether the base has an exit. A friendly wall can accept a door. An enemy barrier calls for a breach.
4. [Base planning](src/base_planner.cpp) protects the budget for workers and unloading. When a supply line fails, commanders check the cost of a dozer, truck and depot, including any stalled work. A full recovery can justify cancelling optional orders, pending radio requests and unfinished sites. As a last resort they can melt spare factories, keeping their strongest line of each type. Surviving dozers resume paid work, repair priority structures and rebuild exposed defenses. A secure base can save for research. The first barracks allows HQ 2. With a garage, a barracks and four fighters, an established commander can pursue HQ 3. The planner prefers a short queue for a Super upgrade, leaving other factories available.
5. [Depot planning](src/depot_planner.cpp) checks how much stock a truck can reach nearby. It considers both intact toys and clusters of wrecks, estimates driving saved over several loads and tests the proposed building on a temporary road grid. Both ramps must remain usable and at least one truck must have a route to the site. A defended base can open a second collection route while local supplies last. It needs a spare truck, enough stock for six loads and enough money left to reinforce. A third route also needs a proven first expansion. [Truck orders](src/economy.cpp) use the same loading and unloading checks. Before starting an empty truck, the AI estimates incoming loads. It aims to keep 500 P and enough energy for at least two tanks. The nearest reachable source of the chosen kind wins. A partial load can top up only from a matching source. Both currencies enter the bank on delivery.
6. [Outpost planning](src/outposts.cpp) looks for working forward depots when the home garrison is secure. A tower covers the likely approach. A barracks becomes worthwhile after two full loads if it saves a substantial march to a surviving rival. Busy outposts can add ammunition tents. A passing aircraft can justify an AA gun. When the next factory would add little or cannot fit, crews can screen a tower with walls. The planner checks both loading ramps and nearby pickup routes before issuing a paid job. [Wire flank planning](src/fortifications.cpp) can add a barbed wire post to a tower that already has cover. It needs room for truck traffic and keeps the price of a Grunt in reserve.
7. [Recruitment](src/recruitment.cpp) fills gaps and runs extra production lines when income allows. [Squad orders](src/squads.cpp) leave guards, escort collectors and gather the attackers before advancing. A failed wave can retreat and wait for reinforcements. The next column can meet at a forward barracks or use a fallen base to approach from the side.
8. [Radio support](src/recruitment.cpp) needs HQ 3, an open HQ queue, a depot, a truck, a dozer, seven fighters and 200 E. Commanders budget 400 P for the operator and keep at least 300 P for recovery. A secure base can save across two deliveries. Some commanders with two trucks save for a third load to send paratroopers. After 20 seconds without a PLASTIK delivery, only a returning load can justify waiting. Other options include the magnifying glass and a bombing run. The [targeting code](src/commander.cpp) needs current vision to aim even if the commander remembers the target from an earlier raid.

[Garrisons](src/garrison.cpp) reserve available ground troops at up to three outposts before choosing a new attack. A truck on the way in, a delivery in the past 65 seconds or a working field barracks can justify the assignment. Nearby enemies change the direction of the watch. Guards can return to HQ, move to another site or leave for treatment.

A wave down to less than half its starting strength can stay at a scouted enemy HQ if at least three attackers are already close and they outweigh the visible defenders. Tanks and heavy weapons count for more than a Grunt. A tower can tip the decision toward retreat. A home invasion cancels this exception.

On Normal and higher, the escorting troops use attack-move. They can stop for an enemy in sight without following it into the fog. A grenadier closes the gap if the target is beyond a possible throw. Missile and mortar troops assigned a specific building keep their original fire mission.

On Normal and higher, a passing assault can commit two to four units to a visible enemy depot where their own team observed a delivery in the past minute. A guarded approach can dissuade them. Most of the column keeps moving. The attackers get one detour per wave and return to their main objective when the depot falls, casualties mount or the 20-second window closes. Sarge and mortars stay with the main assault.

Navigation uses [shared distance fields](src/ai.cpp) on separate infantry and vehicle grids. Each grid represents a single walkable surface per horizontal cell. A new map needs reachable HQs, working factory exits and room for loaded trucks to reach and leave each depot. The [yard checks](tools/yard_checks.cpp) cover the four Hill approaches, all 56 Hose and 96 Test Range truck routes, removable pickups and door access.

## Reproducing a battle

After [building the game](docs/TESTING.md), run a repeatable muted match from the game directory.

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/check_mission.py battle 2 123 --csv 40 --map range > build/range.csv
```

The first number is difficulty, from 0 through 4. The second is the seed. This example plays four AI teams for up to 40 simulated minutes. The `radars` and `forward_radars` columns count completed towers and the subset more than 75 m from home. Look for `staffed_posts` and `armed_posts` to check nearby troops and guns, `combined_posts` for both at the same depot and `strikers` for attacks on enemy supplies. Use [the comparison tool](tools/check_commanders.py) for a seed matrix and [controlled starts](tools/commander_checks.cpp) for a specific setback. A simulation cutoff reports an unfinished match. It cannot award victory.

All LAN peers replay the same decisions. The host orders input and sends mission checks every two game seconds. A player joining a computer team takes command after replaying the match. When the last player leaves a surviving team, its commander resumes. The [network checks](tools/check_lan.py) cover shared crews, orders and a mid-match handoff. See [architecture](docs/ARCHITECTURE.md) for timing, pathfinding and design references.
