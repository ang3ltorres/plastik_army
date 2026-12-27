# Working on Plastik Army

Before editing, read `docs/GAME_DESIGN.md`, `docs/ROADMAP.md`, `docs/DEVELOPMENT_LOG.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md` and `docs/NEXT_STEPS.md`. Check the branch, status and recent history here and in `../simplegl`. Preserve existing user changes. Read the latest dated log entries first. Conquest is the only active ruleset. King of the Hill and A Hose Too Far are map names. Preserve the single original HQ per team. Keep each static map in one GLB. Store harvestable models separately and use the resource layout for each map.

- Use GCC, C++20 and CMake Unix Makefiles. Keep the dependency graph under simplegl. Avoid Clang, Ninja, IDE presets and extra game test targets.
- Gameplay rules, command authority, resource accounting and models belong here. Keep simplegl generic. Use readable names, public members without trailing underscores, and short comments explaining constraints. Measure hot path changes. Keep factory eligibility and paid order validation consistent across the HUD, AI and LAN. Test economic changes with a full recount of 12,720 plastik on Hill or Hose and 22,800 on Test Range.
- Keep the 60 Hz mission deterministic across LAN peers. Update the network protocol when command interpretation changes. Run the appropriate simulation cases, all five LAN exercises for networking changes and a rendered check for visual changes.
- Always run the game with `--mute` when testing. The simulation and LAN harnesses use muted games. The audio check mixes into memory.
- All source and converted third-party media, ROMs, extracted audio, captures and binaries stay local and outside Git. Do not publish them. Keep the conversion procedures and provenance in the testing guide.
- Use the private `main` branch of simplegl for matching source checkouts. Keep the original local fixture branches local. Use `PLASTIK_ASSET_DIR` when several game checkouts share the private media.
- Commit verified milestones separately in the affected repositories. Update the development log, relevant guides and precise next steps before handing off.
