# Next session

The active projects are `plastik_army` on `feat/hill-salvage` and the adjacent `simplegl` on `feat/terrain-and-salvage`. Check both trees and recent commits before editing. Keep the local `assets/` directory and matching branches together. All art and audio remain private. [Testing](TESTING.md) lists the required media, commands and caveats.

1. Build the game with GCC and Unix Makefiles. Run `./build/plastik_army --mute`. Press Enter on Normal. Check the truck's first delivery, queue a dozer, place barracks and a wall, then train a squad and try an escort order. Confirm F11 and returning from possession.
2. Take a human push up the ramp after five minutes. Compare the first claim and the second attempt if you lose it. Keep money for a new truck and another 75 for the hill. Check whether a first-time player can identify the unloading bay, navigate to the active attack and see the difference between the home and hill HQ.
3. Expand AI sampling with `python3 tools/check_mission.py battle 2 123` under Xvfb. Repeat for seeds 333, 731, 2468 and 1979 and difficulty 0 through 4. Compare delivery counts, surviving armies and full holds with the log. Keep planning and combat randomness independent of audio and rendering.
4. Focus on two unresolved cases. A truck-less team below the replacement price must survive on existing units. Decide whether a player should be able to sell a building or trade a unit for a truck without introducing a second source of plastik. Groups of vehicles use simplified kinematic steering and can still bunch at a ramp. Record poses before changing avoidance.
5. Run `tools/check_mission.py all` and both eight-client LAN exercises after changing gameplay. Check every peer, especially after demolishing a crewed vehicle. The local runs cover one machine. Real network latency, physical GPU throughput, audible mixing, human difficulty and gamepad or mobile behavior need separate validation.

Do not restore the earlier flag mission, passive income or unbounded frozen wrecks. Do not use the private prototype assets in a public build.
