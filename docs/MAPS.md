# Conquest battlefields

**M** opens the map picker in Singleplayer or Create LAN Game. Choose a card with the mouse or use the arrows and Enter. A field has one army row for every start. The eight network seats are independent of those rows, so several people can play on a single army. Every active army has its own HQ, economy, sight, unit cap and orders.

| Battlefield | Army rows | Offline source | Deposits | Total PLASTIK | Total energy |
| --- | ---: | --- | ---: | ---: | ---: |
| That Sinkin' Feeling | 2 | 2bench | 6 | 22,300 | 7,600 |
| Dumdum Frenzy! | 2 | 2dumdums | 101 | 29,500 | 13,100 |
| Figure Eight | 2 | 2eight | 20 | 41,000 | 17,200 |
| King of the Hill | 4 | 4koth | 20 | 54,600 | 19,200 |
| A Hose Too Far | 4 | 4hose | 14 | 46,600 | 37,200 |
| Ramp Romp | 4 | 4crazed | 17 | 56,600 | 31,200 |
| Sandbox | 4 | 4sandbox | 24 | 55,300 | 29,200 |
| Cheeseburger Hill | 6 | 6sixway | 35 | 62,400 | 34,800 |
| Doubles | 8 | 8ally | 34 | 89,200 | 46,400 |
| Take the 8-Train | 8 | 8train | 47 | 97,200 | 49,900 |

Totals include opening banks, units and buildings at default settings with every army enabled. The four garden gnomes on King of the Hill are scenery in the original resource layout. The game counts only harvestable deposits in this table.

## Conversion decisions

The ten multiplayer fields come from the supplied PC game data in `missions/mp`. Story, tutorial and Great Battles missions are excluded. The original titles identify the locations. All fields play Conquest. The source mission scripts, starting armies and special victory triggers do not run.

* Each field has a single static GLB. The game instantiates deposits from its separate text layout and shared models. Each preview comes from terrain and start metadata, so the briefing can run before loading a world.
* Terrain heights, ramps and pads accommodate the scale of the ground units. The kitchen counter has narrower playable bounds and a protected sink. Infantry can ford the creek on Hose. Scenery without gameplay collision includes foliage and flat decorations.
* King of the Hill stores the drivable white planter lip and the drop in its terrain mesh. The soil reaches the outer edge at 52 m. The skirt follows the foot of the slope. The offline exporter applies this correction when rebuilding the GLB. No map name or rim coordinates enter vehicle movement.
* Dumdum Frenzy! used a scripted starting bank of 999,999 and no gatherable resources. For a playable Conquest economy it uses 2,000 PLASTIK and 800 energy per army. Neutral crate stacks give 400 PLASTIK, fuel drums give 300 energy and fuel cans give 200 energy.
* The model railway stays stationary. Crews can pass between the piers underneath the deck. The railway itself blocks shots and reserves building space.

## Rebuild from local sources

Normal builds use the reviewed LFS models and maps. Only the offline conversion needs the user's extracted PC game data. Keep the raw pack out of version control. From the repository root, use a separate staging directory.

```sh
python3 tools/yard.py assets/ripp/army_men_rts build/map-export --map train
```

Omit `--map train` to rebuild all ten fields. Compare each GLB, the resource list and shared models with the corresponding files in `assets/maps` and `assets/models` before replacing runtime assets. The Python catalog in `tools/battlefields.py` is shared by the baker, previews, CMake and the runtime lobby. Keep IDs stable for saved matches.
