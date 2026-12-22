# Continue here

Work is on feat/sprue-control in plastik_army. simplegl is unchanged. Read AGENTS.md and the other docs first. Follow TESTING.md and pass --mute on every test launch.

First try a human session. Watch how often Green runs out of rounds or stalls against the friendly tank. Compare against the three-group attack in tools/sim.cpp. Prioritize a clear empty-tank marker and right-click boarding in command.cpp and mission.cpp. Currently a player must possess nearby infantry and press E to reclaim an empty hull. Test dismount, casualty during approach and reselection after changing drivers. Verify --skirmish and --lan have unchanged seat behavior.

The map is intentionally flat. Avoid adding new terrain complexity until these interaction checks pass. No ROMs, extracted assets or proprietary fonts should enter Git.
