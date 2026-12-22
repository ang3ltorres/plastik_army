# Continue here

Work is on feat/sprue-control in plastik_army. Use the sibling simplegl branch feat/physics-debris for Jolt debris and the GLES dissolve shader. Read AGENTS.md and the other docs first. Follow TESTING.md and pass --mute on every test launch.

Run the traffic regression first. Next test queues near obstacles where neither side has enough clearance to yield. Watch for stalls against uncrewed tanks and moving formations. Compare against the three-group attack in tools/sim.cpp. Prioritize a clear empty-tank marker and right-click boarding in command.cpp and mission.cpp. Currently a player must possess nearby infantry and press E to reclaim an empty hull. Test dismount, casualty during approach and reselection after changing drivers. Verify --skirmish and --lan have unchanged seat behavior.

The map is intentionally flat. Avoid adding new terrain complexity until these interaction checks pass. No ROMs, extracted assets or proprietary fonts should enter Git.

When changing soldier meshes, check both sides of fallen limbs during the active and frozen phases with the muted destruction exercise.
