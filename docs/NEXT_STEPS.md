# Continue here

Read AGENTS.md and the other docs first. Game branch feat/four-flags uses sibling simplegl on feat/physics-debris. Mute every test. Four Flags runs separately from skirmish and LAN.

Rebuild and run all six short checks in TESTING.md. The new controls check uses actual SDL events and the shop check verifies AI prerequisites and repair exits. Repeat the 12-minute idle and attack runs after balance changes. Add a mixed army strategy to the attack driver. It currently orders infantry exclusively. Compare attacks with a jeep escort, early airfield and Sarge under player control. Check the first vehicle timing and late-game flag stalls.

Playtest selection near the base at full-map zoom. Press V and Y with enough PLASTIK and build on Green's eastern plots near (-126,78) and (-126,99). Right-click separate rally points. Check traffic when opposing forces camp a pad. Consider showing a detailed cancellable queue and adding alternate AI building locations if a site is occupied. Production buildings are permanent, one per category. Exit direction depends on table half. Ground and aircraft crews share a four-vehicle limit.

Keep all source and converted assets private. The local RTS generator is tools/rts_assets.py. The older tools/arsenal.py vehicle output would overwrite newer models. Keep the previous backups. Review licensing before distribution.
