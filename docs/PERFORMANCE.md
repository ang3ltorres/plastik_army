# Plastik Army performance

Earlier measurements use the same backyard map with the previous objective. Compare like-for-like scenarios when measuring Conquest.

Measured on 23 December 2026, local time. The largest simulation spike was the Jolt solve after simultaneous casualties. On the rendering side a vehicle-heavy army cost the most in the fixed 1080p views. Repeated meshes, HUD state changes and overlapping explosion effects all contributed. Close cameras spent time on distant terrain and on preparing actors that were outside the view.

## Android emulator · 29 December 2026

An Android 17 x86_64 emulator used KVM and host graphics (Radeon RX 5500 XT) at 1120×640. The [muted benchmark](TESTING.md#android-benchmarks) runs without presentation or a frame cap. Use these numbers to compare CPU work and draw counts on the same setup. The emulator did not expose a usable GPU timer. Phone frame rate, battery use and thermal limits remain unmeasured.

### Mission setup and simulation

The median of three launches with assets already prepared fell from 829 ms to 326 ms on Hill with four armies, and from 1,331 ms to 375 ms on Doubles with eight. Reserve bodies used to overlap while Jolt registered the next soldier. Parking each one immediately cut setup to 366 and 413 ms, respectively. Sharing identical textures during world construction gave the remaining reduction. Hill avoided 75 uploads, or 5.50 MiB of decoded base-level pixels. Doubles avoided 81 uploads, or 5.87 MiB. These byte counts exclude mipmaps, driver overhead and the temporary lookup table.

Cold extraction of A Hose Too Far now uses a 64 KiB buffer. Across five paired stages in fresh benchmark processes per build, the median increase in peak RSS between the briefing and the end of unpacking was 16.46 → 3.56 MiB. Median extraction time was 79.7 → 78.0 ms. The full scene still peaked near 202 MiB. The cache is checked before allocating the buffer, so subsequent deployments skip copying intact files.

Mean wall time per tick for seed 123 in milliseconds, from the baseline at game `e80a116` and simplegl `4613978` through game `1b756f6` and simplegl `f2a49aa`. The harness adds checksum reporting. Use its default counts for each workload.

| Scene | Ticks | Before | After |
| --- | ---: | ---: | ---: |
| Full stationary armies | 1,200 | 1.190 | 0.216 |
| Repeated group orders | 1,200 | 2.014 | 1.555 |
| Redirect every 15 ticks | 1,200 | 2.099 | 1.662 |
| Vehicles | 1,200 | 1.000 | 0.967 |
| Combat | 250 | 2.629 | 2.092 |
| Paired melee | 1,200 | 1.068 | 0.335 |
| Four bot battle | 22,000 | 0.281 | 0.244 |

The nine individual simulation checksums matched their original values on each platform. Compare each build to the same platform. In an independent 22,000-tick battle the first difference between Linux and the emulator came from the resting place of a piece of debris, one centimetre apart. LAN distributes the host's landing records. Supplying the same records to both runs produced the same final checksum.

### Rendering

The table measures mean draw-thread CPU time in milliseconds through simplegl `3d5bcd2`. The first three runs freeze the world. The last two run a simulation tick and move the camera each frame. The wall test reveals its entire path and draws 219,480 triangles both times. Use the updated harness for both sides of a comparison, since the original preview fixture could be hidden by fog.

| Scene | Frames | Draw calls before → after | CPU before → after |
| --- | ---: | ---: | ---: |
| 72-section blueprint | 180 | 385 → 129 | 21.021 → 2.734 |
| Construction tools | 260 | 158 → 122 | 5.416 → 1.979 |
| Production menu | 260 | 160 → 123 | 4.669 → 1.446 |
| Fleet, orbit | 240 | 423.5 → 411.5 | 6.606 → 4.926 |
| Combat, orbit | 240 | 184.9 → 167.0 | 3.427 → 2.576 |

On Linux a separate count of GL calls in a frozen fleet frame showed 87 → 26 program binds, 792 → 355 scalar and small-vector uniform updates and 23,469 → 19,563 pose vectors. Ten matched pre/post frames per platform were pixel-identical after packing transforms and retaining lighting state. Alternating four runs per build on the desktop GPU put the fleet at 0.754 → 0.733 ms and first person at 0.133 → 0.135 ms. Treat these as small differences. The larger gains come from submitting less work to the driver.

### Moving battles and visibility

Across three 240-frame `play fleet --orbit` runs per build, the median of mean draw-thread times dropped from 5.09 ms to 3.64 ms. Grouping all pieces of each medic, collection and construction beam cut the average number of submissions from 411.5 to 276.1. Grouping broken wheels, turrets and structures reduced that to 197.5. Drawing solid projectiles together before smoke reduced it to 185.1. All runs averaged 324,401 triangles per frame and ended at checksum `cd7d9470`. Eight Android and desktop comparison frames matched exactly. This comparison ends at `eb5b3a4`, before spatial sorting.

For terrain and scenery, keeping every small material in grid tiles caused extra submissions on Doubles. Restricting spatial sorting to batches above 8,192 triangles retained its existing counts. Each large opaque material uses a stable sort into a 16 × 16 grid. Adjacent small tiles share a bounding box. A single 210-frame Hill orbit on the emulator gave the following results.

| Frozen scene | Calls before → after | Triangles before → after |
| --- | ---: | ---: |
| Base | 111.8 → 87.6 | 70,439 → 60,941 |
| First person | 92 → 59 | 44,722 → 31,796 |
| Close | 101 → 73 | 40,123 → 29,943 |
| Truck | 100 → 76 | 52,517 → 40,511 |

These are workload reductions. First-person CPU time was essentially unchanged (1.02 → 1.04 ms). On Test Range, the same first-person view gained four calls while dropping from 8,256 to 3,258 triangles. First deployment also pays for sorting. Paired screenshots matched across 13 views on each platform and 99 additional Linux captures covering all 11 maps, three seeds and three cameras.

Visibility uses the same four-word interval for consecutive rows of a sight circle with equal half-width. It also writes the center row once. A 401 × 401 grid with 128 sources at 65 m and ten moving per update took 25.89 → 18.32 µs per team on the x86_64 emulator. `Vision::Resolve` went from 6.12% to 3.97% of CPU samples during repeated group redirects. A temporary differential test compared 257,752 updates under ASan and UBSan, including corners, word boundaries, 22 grid sizes and radii 0 through 100. The bitmaps, revisions and draw bounds all matched.

### Live Android sessions

The [live profiler](TESTING.md#live-android-frame-timing) reads actual presentation
timestamps and the SDL game thread's CPU ticks. Both emulators ran at 1120 × 640
with host graphics and muted sound. The Android 17 device ran native x86_64.
The Android 16 device ran the ARM64 build through translation on x86_64.
The two architectures had different roles and cameras, so compare a device
against the same role in another run.

| Match and role | Sample | FPS | SDL CPU ms/frame | p99 frame interval |
| --- | ---: | ---: | ---: | ---: |
| Test Range, x86_64 commander and host | 100.53 s | 60.0 | 2.30 | 16.97 ms |
| Test Range, ARM64 soldier | 100.34 s | 60.0 | 3.26 | 17.13 ms |
| Doubles, ARM64 host | 150.32 s | 59.97 | 8.68 | 17.1 ms |
| Doubles, x86_64 guest | 150.95 s | 60.00 | 3.49 | 17.2 ms |

Test Range used the final signed build. Both players joined Green, trained a
bulldozer, transferred possession of Sarge and used the rifle, pistol and
bulldozer. The two-seat match had three AI opponents. The Doubles run used
the same native gameplay code before the tablet sizing fix. It resumed at
2:13 with a Linux guest, live production queues and eight armies. The
Android host became a spectator after its HQ fell. A separate 180-second
sample that included a stationary results screen was excluded from the
gameplay averages. The idle check recorded zero game-thread ticks over two
seconds on the results screen, main menu and solo pause panel.

## Worker routing · 28 December 2026

`workers` sends 64 bulldozers to a changing formation on the opposite side of the map. The destination changes every 30 ticks. On Test Range the fixture also builds a 408 m sandbag barrier with both ends open. The worker decisions are staggered over six ticks. Each of the 60 orders in a 1,800-tick run forces the formation to reconsider the route.

```sh
export PLASTIK_BUILD_DIR="$PWD/build/release" SDL_VIDEO_DRIVER=x11 LP_NUM_THREADS=1
taskset -c 8 xvfb-run -a python3 tools/benchmark.py sim workers --map range -n 1800 --width 1280 --height 800
```

On this machine the average tick took 0.349 ms and the 99th percentile was 1.590 ms. Both figures are medians of five GCC Release runs with seed 123. The single slowest tick took 1.956 ms. All 9,000 ticks stayed under 16.67 ms. The same fixture on Hill and Hose uses the map's own obstacles. CPU 8 is a local choice. Select a free logical CPU when repeating the comparison.

The follow-up for the toy robot and wall used five alternating pairs on CPU 8. The median of the five mean tick times was 0.351 ms before and 0.347 ms after the worker fix. The corresponding 99th percentiles were 1.563 and 1.564 ms. These differences are too small to claim a speedup. No tick exceeded the frame budget.

A separate stress run extended the barrier across all 800 m, sealing the destination. The slowest of 1,800 ticks took 3.183 ms. Once a search fails, a worker waits for a change to the road grid or its order. Only the 408 m case is part of the Test Range benchmark. These are simulation timings under Xvfb. They exclude drawing, audio and presentation.

## Infantry melee · 28 December 2026

Use a Release build with the local animated infantry. The `melee` workload places 496 soldiers in 248 pairs on Test Range. The other 16 slots are the starting units. The benchmark alone restores health after contact so a long run keeps measuring strikes. The camera sees the active poses. The 1,800-tick simulation made 14,880 contacts and the 240-frame run made 1,984.

```sh
export PLASTIK_BUILD_DIR="$PWD/build/release" SDL_VIDEO_DRIVER=x11
python3 tools/benchmark.py sim melee --map range -n 1800
python3 tools/benchmark.py play melee --map range -n 240
```

The table compares the animation path at `775d8b1` with the skipped pose sampling at `63b8a49` using the same fixture. Both ran on the i5-10400F and RX 5500 XT in 1080p. Each value is the median of three runs. Tick wall time includes simulation work and the time waiting for Jolt. Draw CPU measures the thread submitting the scene.

| Build | Average tick | Average draw CPU | Draw CPU p95 | Triangles per frame |
| --- | ---: | ---: | ---: | ---: |
| Original two-strike blend | 1.191 ms | 1.399 ms | 1.821 ms | 300,856 |
| Skip fully covered poses | 1.184 ms | 0.691 ms | 0.792 ms | 300,856 |

During a full standing strike, the clip supplies the entire skeleton. Skipping the unused pose removes about 0.71 ms of CPU work in this dense scene. Moving attacks still blend the upper body with the stride. The benefit depends on how many visible soldiers are swinging. This experiment makes no prediction about whole-game frame rate.

## Reference run

The [paired measurements](performance-linux.csv) compare the original game `4ed89d8` with simplegl `986ddd6` against game `9d8b78b` with simplegl `3316d7d`. The same benchmark driver ran on both builds. See [testing instructions](TESTING.md#cpu-and-gpu-stress-tests) for commands.

- Linux, GCC 15.2, Intel Core i5-10400F, Radeon RX 5500 XT, Mesa radeonsi, X11, OpenGL ES. Game seed 123, Release, 1920 × 1080 unless indicated.
- Each comparison used three runs of each build, alternating which went first. Rows report the median of the three run statistics. The CSV includes sample counts, window size and camera motion. Calls and triangles are frame averages within a run.
- A hidden SDL window runs the actual mission, Jolt physics and renderer with audio disabled. The driver bypasses presentation, frame pacing and user input. It warms the renderer for 24 frames and drains the GPU before sampling. Loading time and initial shader compilation are outside the measurements.
- Tick time uses the monotonic clock and includes waiting for physics workers. Draw CPU measures just the submitting thread. Mean process CPU counts all threads including driver and physics workers. GPU time uses two GLES timestamps per frame, read after the final finish. Unsupported or disjoint GPU timers give no GPU reading.
- Other desktop applications used the GPU throughout. The elapsed GPU interval can include contention, queue starvation and CPU submission gaps. For example, the optimized 1080p fleet run had a 0.470 ms median and a 7.285 ms p95. Treat timings as machine-specific, compare repeated runs and keep CPU and GPU columns separate. They overlap. These measurements do not predict presented FPS.

## How we located the hot spots

Linux performance counters were restricted. A temporary sampler inside the original executable recorded the instruction pointer on a 1 ms CPU timer. The following examples are approximate shares of samples in one function. Inlining spreads the cost of a subsystem across several symbols.

| Original workload | Samples | Sampled code | Share |
| --- | ---: | --- | ---: |
| Mass losses | 2,163 | Jolt angular velocity constraint solve | 14.9% |
| Crossfire | 1,646 | Same constraint solve | 11.2% |
| Formation orders | 6,324 | Character pair filtering | 8.9% |
| Autonomous match | 9,213 | Generating navigation distance fields | 8.5% |
| Full rosters | 3,877 | Character pair filtering | 7.7% |

On the graphics side, elapsed timestamps bracket the entire draw. The stress scenes, triangle counts, resolution changes and tests that changed one rendering path at a time helped separate geometry, submission and pixel costs. No per-shader hardware counters were collected.

## Rendering

Each cell shows the original and optimized median time in milliseconds, or the corresponding draw counts. The simulation stays fixed so both builds display the same scene.

| Scene | Draw CPU | GPU elapsed | Draws per frame |
| --- | ---: | ---: | ---: |
| Vehicle fleet | 1.975 → 0.818 | 1.936 → 0.470 | 2,324 → 502 |
| 64 explosions | 1.120 → 0.573 | 1.025 → 0.332 | 2,008 → 405 |
| Full rosters | 0.818 → 0.627 | 0.457 → 0.416 | 963 → 556 |
| Crossfire | 1.212 → 0.769 | 0.581 → 0.429 | 1,563 → 577 |
| Fortifications | 1.391 → 0.519 | 0.440 → 0.397 | 858 → 262 |
| Close fortifications | 1.059 → 0.208 | 0.279 → 0.199 | 142 → 104 |
| First person | 0.133 → 0.116 | 0.232 → 0.175 | 124 → 165 |
| Close terrain | 0.158 → 0.121 | 0.244 → 0.171 | 98 → 120 |
| Autonomous battle | 0.819 → 0.539 | 0.821 → 0.381 | 744 → 447 |
| Opening base | 0.194 → 0.159 | 0.273 → 0.249 | 206 → 183 |

The close terrain camera submits 33,274 triangles, down from 140,098. First person submits 81,633, down from 163,313. In both cases additional small draws pay for themselves by skipping unseen geometry. Grouping terrain in its original index order also preserves overlapping cutouts. A spatial reorder tested during development changed coplanar pixels.

### Resolution and overdraw

At 3840 × 2160, median GPU time fell from 2.542 to 1.088 ms for the fleet and from 1.748 to 1.139 ms for explosions. On first-person views the result was 0.687 to 0.634 ms. The optimized fleet at 1280 × 720 took 0.397 ms. The camera, geometry and draw counts were the same across resolutions.

In a separate experiment the unlit shader change alone brought the 4K explosion case from 1.259 to 1.133 ms. First person and the fleet stayed within 0.01 ms of their previous values. Large overlapping effects remain a good place to investigate pixel cost on slower GPUs.

## Simulation

The 60 Hz simulation has 16.67 ms to complete each step. The p95 column gives the time by which 95% of the sampled steps had finished. The last column counts time spent across CPU threads, including workers. All timings are milliseconds.

| Workload | Median tick | p95 tick | Mean process CPU |
| --- | ---: | ---: | ---: |
| 256 simultaneous losses | 4.239 → 1.652 | 17.222 → 5.486 | 7.146 → 7.303 |
| Two firefights | 6.047 → 2.632 | 7.929 → 3.560 | 5.860 → 5.457 |
| Four formation orders | 1.996 → 1.432 | 2.436 → 1.833 | 1.997 → 1.454 |
| Full rosters | 1.286 → 0.891 | 1.564 → 1.130 | 1.299 → 0.899 |
| Autonomous battle | 0.280 → 0.243 | 0.813 → 0.585 | 0.331 → 0.273 |
| Vehicle fleet | 0.536 → 0.301 | 0.846 → 0.543 | 0.556 → 0.331 |

In the mass casualty case workers cut p95 latency by 68% while consuming about 2% more total CPU. The initial body creation, joint solve and later settling all fall inside the measurement. Formation orders reduced both latency and total CPU work.

With the camera orbiting and one live step per frame, the mean wall time per frame fell from 5.541 to 1.953 ms for the fleet, 7.952 to 4.432 ms for crossfire and 3.517 to 2.786 ms for formation orders. These runs include the final wait for the GPU.

## Default Debug build

The Debug formation test used 600 ticks. Its median fell from 10.386 to 1.974 ms, and p95 fell from 11.326 to 2.453 ms. Median fleet draw CPU fell from 8.871 to 1.904 ms. The 295-tick loss test fell from 21.217 to 6.342 ms at p95.

## What changed

- Jolt can use up to three more workers for heavy debris. Small updates stay serial. Testing four controller bounds together reduces work for large formations. The number of bodies, joint constraints, solver steps and five-second debris lifetime are unchanged.
- Teams reuse enemy aim points during each turn through the roster. Each navigation grid reuses a 40,401-byte mask for cache misses. Two grids add roughly 79 KiB of scratch space. Straight paths count crossings per axis and still test both flanks at a corner.
- On the fortified map, five alternating trials of 1,200 destinations and 199,999 segments per grid gave infantry flood times of 136.65 → 116.03 µs and vehicle times of 67.68 → 59.56 µs. Segment checks fell from 219.9 to 132.5 ns for infantry and from 146.7 to 100.0 ns for vehicles. Both path checksums matched.
- The renderer combines adjacent visible material ranges, instances repeated models, packs rigid skin joints into normal padding and omits unused weight streams. It batches adjacent HUD fills and sprites. Offscreen tests precede pose sampling and detailed building picking.
- Smoke stays in back-to-front order. Additive sparks share draws across explosions. The unlit shader skips fog and dissolve work. The instanced lighting shader skips dissolve work. Single lit draws still handle dissolving wrecks.
- GCC uses `-O2` on hot game sources and the simplegl runtime in Release. Large third-party libraries keep the size profile. The local Release executable grew from 3,501,024 to 3,676,024 bytes, an increase of 5.0%. Debug keeps checks and symbols with `-Og` on hot paths.

## Workloads

`sim` advances fixed 60 Hz ticks as fast as possible. `draw` freezes the simulation after 10 ticks, 55 for combat or 13,500 for battle. `play` runs one tick per draw. Before the 27 December population increase, full armies had 64 slots and the orders benchmark sent one formation per team. Compare past timings only with the matching workload. The optional `--orbit` rotates the strategic camera once during measurement. `startup` measures first-use and repeat draws without warmup.

| Scene name | Workload |
| --- | --- |
| `base`, `close`, `fp` | Opening army viewed from strategic, close and infantry cameras |
| `full`, `zoom` | Four 128-slot armies, viewed from afar or near the ground |
| `orders`, `redirect` | Eight formations of 64 or 63 fighters receive new movement orders every 180 or 15 ticks respectively. The first local squad stays selected |
| `combat` | Two opposing pairs of armies deployed within fighting distance |
| `fleet` | 496 extra vehicles split among jeeps, tanks, half-tracks and medics |
| `walls`, `fort` | 670 structures including walls, wide and close cameras |
| `blueprint` | A long diagonal ghost wall and placement grid in the fortified yard |
| `bursts` | 64 synchronized building explosions |
| `loss` | Four full armies eliminated at once, sampled for the first 295 ticks |
| `battle` | Four autonomous Very hard commanders with normal starting armies |

## Correctness checks

- All 77 Release mission cases, 20 targeted Debug cases and all five simplegl tests passed. Both eight-peer loopback exercises completed. The 25 full AI matches across five difficulties matched the previous per-team CSV and conserved 12,720 PLASTIK.
- The previous and current builds produced identical mission checksums for 48,050 ticks across battle, orders, fleet, combat and mass casualties. A separate check of physical debris transforms across 295 ticks matched in three worker-pool runs.
- Of 31 fixed and rotated 1080p camera comparisons, 29 matched byte for byte. One zoom view and one first-person angle had a one-level channel difference on 1 and 17 pixels respectively. In seven additional explosion frames the largest change was three levels from additive blending order. The shader specialization introduced no further differences in those seven frames.

## Follow-up stress tests

The [26 additional comparisons](performance-followup-linux.csv) start at game `de26023` and simplegl `3316d7d`. The optimized game runtime is `a037268` with simplegl `e422cb9`. Later benchmark changes add the new workloads. Each figure is the median of three alternating trials per version on the machine above. Desktop load declined during the session, so compare each pair within this table. The speed selector was added after these measurements. No game speed multiplier was active.

| Release workload at 1080p | Measurement in ms | Before | After |
| --- | --- | ---: | ---: |
| Full infantry rosters | Median tick | 0.660 | 0.555 |
| Four formation orders | Median tick | 1.053 | 0.916 |
| Reversals every 15 ticks | p95 tick | 1.542 | 1.018 |
| Two firefights | Median tick | 1.910 | 1.701 |
| Long wall preview | Median draw CPU | 0.756 | 0.660 |
| 64 explosions | Median GPU elapsed | 0.459 | 0.295 |
| Vehicle fleet | Median GPU elapsed | 0.465 | 0.376 |
| Full infantry rosters | Median GPU elapsed | 0.393 | 0.325 |

The full-roster CPU profile put about 28% of samples in three Jolt terrain and triangle contact routines. Seven frequently used Jolt files now use GCC speed optimization in Release. The rest retain the size settings. Together the follow-up changes grew the local Release executable from 3,676,024 to 3,737,984 bytes before the speed controls. Restricting the casualty test process to four cores gave mean ticks of 2.85–2.98 ms with workers and 8.18–9.35 ms serially. With one core both took about 8.4 ms.

The renderer caps its lit instance scratch allocation at 32 KiB, adapting to the device uniform limit. Full armies went from 556 to 223 calls. Fleet calls fell from 502 to 250 and synchronized blasts from 405 to 189, with the same triangle counts. A forced 256-vector limit restored the small batches. We also reused driver palettes, turret transforms and adjacent grid intersections. The reduction in calls mostly helped GPU elapsed time and total process CPU. Draw-thread time alone was nearly unchanged on several scenes.

The first-person GPU median stayed at 0.155 ms. At 4K the fleet and explosions remained near 1.0 and 1.1 ms respectively. Some tail times increased, including the 1080p explosion GPU p95 from 0.677 to 1.267 ms. The fixed wall view improved its GPU median but mean wall time rose from 0.417 to 0.488 ms. Recheck on an idle desktop. These are hidden frames without presentation or a frame cap.

First-use tests separated loading from rendering. In five launches per condition the original briefing took roughly 19–21 ms with the Mesa cache and 34–51 ms with shader caching disabled. The `startup` mode now exposes these stalls. Four extra seeds of 1,500 rapid-order ticks each stayed within 16.67 ms.

Skipping apparently stationary vehicle updates changed the AI replay at tick 8,576. Removing that experiment restored all 48,050 checksums. All 31 fixed and orbit views and 16 additional UI and vehicle captures matched exactly. Seven separate explosion comparisons differed by at most three 8-bit channel levels from additive blending order.

## Animated models, 24 December 2026

Three alternating runs at 1920 × 1080 on the RX 5500 XT, seed 123, 240 hidden frames each. Median draw CPU and GPU times in milliseconds compare the pre-animation game with the updated models. These timings exclude presentation.

| Scene | Draw CPU before / after | GPU before / after | Calls before / after |
| --- | --- | --- | --- |
| Close | 0.085 / 0.076 | 0.167 / 0.166 | 138.7 / 136.7 |
| Fort | 0.211 / 0.181 | 0.197 / 0.199 | 113.7 / 113.9 |
| Fleet | 0.542 / 0.500 | 0.457 / 0.419 | 251.1 / 224.1 |

Adding firing poses to 240 extra moving infantry changed the GPU median from 0.621 to 0.662 ms over three runs of 480 frames each. Both averaged 362.9 calls. Close-view GPU p95 rose from 0.199 to 0.240 ms.

Reading bind data once reduced median CPU import time for nine untextured rigs from 25.067 to 21.487 ms in three pairs of 32 loads. All 135,293 animation matrices matched byte for byte.

## Conquest on 24 December 2026

Release game `2c716f6` and simplegl `5225658` on the same i5-10400F and Radeon RX 5500 XT. Used GCC 15.2, X11, the GLES hardware driver and seed 123. Three runs on an otherwise idle GPU. Each value below is the median of the three run statistics in milliseconds. The muted harness hides the window and excludes presentation. These numbers do not predict FPS under vertical sync.

### Commander workload

With four Very Hard commanders and no drawing, each of three 22,000-tick runs stayed within the 16.67 ms simulation budget. The median tick took 0.168 ms, p95 took 0.412 ms and p99 took 0.799 ms. The slowest individual tick across all runs took 5.463 ms. Each run included the first outposts and attacks. Long sieges and the final cleanup can have different costs.

### Camera orbit

| Workload | Frames per run | Tick median | Draw CPU median | GPU median | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Battle at tick 13,500 | 360 | frozen | 0.373 | 0.542 | 0.942 |
| Fleet | 360 | frozen | 0.493 | 0.392 | 1.058 |
| Fort | 360 | frozen | 0.176 | 0.200 | 0.295 |
| Walls | 360 | frozen | 0.407 | 0.337 | 1.099 |
| Walls, 3840 × 2160 | 240 | frozen | 0.433 | 0.962 | 1.004 |
| Fleet, one tick per frame | 360 | 0.353 | 0.530 | 0.703 | 2.043 |
| Combat, one tick per frame | 240 | 1.714 | 0.511 | 1.142 | 6.735 |

The camera made one full turn per run at 1920 × 1080 except for the 4K wall test. The live combat scene remains the most expensive of these workloads. Use it to investigate effect overdraw before trading away unit animation detail. Compare runs of the same scene, seed and frame count since the play workloads change every frame.

```sh
export PLASTIK_BUILD_DIR="$PWD/build/construction-checks/release"
export SDL_VIDEO_DRIVER=x11 SDL_AUDIO_DRIVER=dummy
python3 tools/benchmark.py sim battle -n 22000
python3 tools/benchmark.py draw battle fleet fort walls --orbit -n 360
python3 tools/benchmark.py draw walls --width 3840 --height 2160 --orbit -n 240
python3 tools/benchmark.py play fleet --orbit -n 360
python3 tools/benchmark.py play combat --orbit -n 240
```

## Autonomous fire and response, 26 December 2026

Measured the Release game at `349ad19` with simplegl `48c98e3`, GCC, muted Xvfb and seed 123. These are simulation times without drawing. They do not predict the frame rate on hardware.

| Map | Workload | Ticks | Mean ms | P95 ms | Max ms |
| --- | --- | ---: | ---: | ---: | ---: |
| Hill | Combat | 250 | 1.440 | 1.770 | 1.828 |
| Hill | Full armies | 1,200 | 0.567 | 0.576 | 0.918 |
| Hill | Battle | 22,000 | 0.241 | 0.523 | 6.349 |
| Hose | Combat | 250 | 2.044 | 2.322 | 2.512 |
| Hose | Full armies | 1,200 | 0.596 | 0.672 | 0.961 |
| Hose | Battle | 22,000 | 0.217 | 0.511 | 8.960 |

Repeat with `python3 tools/benchmark.py sim combat full battle --map hill` and `--map hose` using the [muted instructions](TESTING.md#cpu-and-gpu-stress-tests).

A separate local stress exercise sent 1,024 simultaneous rounds over 256 roster slots for 270 ticks. Median CPU time per projectile update fell from 3.959 ms to 1.065 ms for the whole volley after caching unit poses per tick. For 12 blocked approaches the average of median response times fell from 2.732 ms to 0.301 ms with cold route caches and from 0.513 ms to 0.301 ms with warm caches. The new bounded searches left the shared route cache intact. These synthetic workloads isolate costs that are much smaller in a normal game.

## Test Range with 128 slots per team on 27 December 2026

GCC 15.2 Release game `9211189` with simplegl `48c98e3`, Intel Core i5-10400F. Each row uses three independent muted `sim` runs with seeds 123, 333 and 731. The middle columns give the median of each run's respective percentile. The last column is the largest single tick across the three runs. All times are milliseconds of elapsed simulation time. Rendering and presentation were disabled.

| Scene | Ticks per seed | Median | P95 | Highest tick |
| --- | ---: | ---: | ---: | ---: |
| Opening | 1,200 | 0.046 | 0.061 | 0.221 |
| 512 populated slots | 1,200 | 1.838 | 2.287 | 3.641 |
| Eight formations ordered every 180 ticks | 1,200 | 3.069 | 3.733 | 9.641 |
| Eight formations redirected every 15 ticks | 1,200 | 3.046 | 3.752 | 8.076 |
| Vehicle fleet | 1,200 | 0.690 | 0.942 | 5.088 |
| Close combat | 250 | 3.572 | 5.456 | 9.046 |
| Four armies lost simultaneously | 295 | 3.844 | 12.273 | 26.002 |

The simultaneous casualty case exceeded the 16.67 ms fixed-tick budget. In three repeat runs only tick one exceeded budget, at 26.086, 24.498 and 24.289 ms. Preserve the initial ragdoll impulse, ten seconds of physics and exact salvage when investigating that spike. The earlier 256-slot timings use different workloads.

To repeat the first five rows, select your Release build with `PLASTIK_BUILD_DIR` and run the following command for each seed.

```sh
SDL_VIDEO_DRIVER=x11 xvfb-run -a python3 tools/benchmark.py sim base full orders redirect fleet --map range --seed 123 -n 1200
```

## Team vision and hidden geometry on 27 December 2026

Paired the pre-fog game `2f5880e` and simplegl `48c98e3` with game `029693e` and simplegl `711f76e`. GCC Release, i5-10400F, Radeon RX 5500 XT, Mesa, OpenGL ES, 1920 × 1080, muted. Each row uses seeds 123, 333 and 731, alternating which build ran first. The draw workload fills four teams to 128 slots and settles the mission for ten ticks. It warms the renderer for 24 frames and draws 360 frozen frames. The table shows the median of the three runs' median timings in milliseconds, and the median of their average frame counts.

| Workload | Build | Draw CPU | GPU elapsed | Draw calls | Triangles |
| --- | --- | ---: | ---: | ---: | ---: |
| Hill overview | Before | 0.559 | 0.432 | 241 | 387,943 |
| Hill overview | Team sight | 0.262 | 0.215 | 155 | 125,009 |
| Hose orbit | Before | 0.562 | 0.442 | 217.9 | 387,293 |
| Hose orbit | Team sight | 0.229 | 0.192 | 122.5 | 113,966 |

The Hill case submitted 68% fewer triangles. These cameras include large unseen areas. Crowded skirmishes inside friendly sight save less. In the measured build, the terrain cutoff lost effectiveness as teams explored. The current renderer recomputes those bounds from active sight alone. In observer mode no mask or vision cutoff is used. Rejecting a chunk can split a run of the same material, so reducing triangles can increase draw calls compared with masking alone. In a separate 180-frame Hill run the extra terrain test reduced 205,159 triangles to 125,009 while changing 127 draws to 155. GPU median fell from 0.272 to 0.230 ms. Use GPU timers for frozen draws. During active play, timestamps can include CPU gaps between frames.

The 1,000-tick Hill formation-order workload, measured separately without drawing, went from 2.295 to 2.328 ms per median tick across the same seeds. In an isolated CPU exercise, rebuilding four teams of 128 moving sight circles took 104 µs on Hill and 135 µs on Test Range. Repeating unchanged sources cost about 4 µs. The moving case including one local mask update took 108 and 220 µs respectively under Xvfb. Those figures isolate the vision work and exclude rendering, target selection and physics.

Set `PLASTIK_BUILD_DIR` to the Release build. Repeat for the other two seeds on a hardware display.

```sh
python3 tools/benchmark.py draw full --map hill --seed 123 -n 360
python3 tools/benchmark.py draw full --map hose --orbit --seed 123 -n 360
python3 tools/benchmark.py sim orders --map hill --seed 123 -n 1000
```

## Idle solo menus on 28 December 2026

Run a muted Release game at 1280 × 720 on Test Range. Pause after 60 ticks. In a hidden SDL window, queue a keyboard event followed by Quit after 2.8 seconds. Measure process CPU time over elapsed time for three successive waits. The paused mission must remain on tick 60. One fully occupied CPU core is 100%.

| Solo pause | Run 1 | Run 2 | Run 3 |
| --- | ---: | ---: | ---: |
| Drawing every frame | 3.116% | 3.131% | 2.875% |
| Waiting for an SDL event | 0.036% | 0.029% | 0.029% |

These values cover the idle game process on the local RX 5500 XT. Moving the pointer or adjusting a slider still requests a frame. For a second check under Xvfb and three llvmpipe threads, the five-second pause dropped from 233.8% to less than one measured process clock tick. LAN keeps pumping network traffic and simulation during its menu.

## Formation spacing on 28 December 2026

On open Test Range, an order from a group of 32 tanks and 32 jeeps put the farthest member 221 m from the click. The group's destination averaged 115 m off target. The new ranks brought these figures to 71 m and 0.3 m. Within 40 seconds 64 vehicles had arrived, up from 56. For 64 infantry, the maximum distance fell from 44 to 17 m. The `armoredcolumn` check exercises the full march.

A separate local probe generated 1,000 orders across each map at each of 0, 16, 32 and 64 tanks, filling the rest of the 64 slots with infantry. A small bounded search left overlapping destinations on 338 out of 1,000 full-tank clicks on Hose. A wider search fixed that but took 147 µs at the median and 758 µs at p99. Reserving footprints in temporary grid memory avoided all overlaps in 12,000 clicks. With GCC -O2 for the formation file, the all-tank Hose case took 72 µs at the median and 406 µs at p99. These are order planning times, excluding the following simulation ticks. A blocked ford can still spread a large formation further than open ground.

## Fire team movement on 28 December 2026

A double rank of eight firing tanks can block the following 56 infantry. In a local Test Range stress scene, a barracks and a moving target each had extra HP to keep them alive for a 23 s measurement. Count each soldier once on firing. Results depend on the layout.

| Change | Barracks | Moving target |
| --- | ---: | ---: |
| Centered ranks alone | 21 | 35 |
| Close in from a short slot | 33 | 38 |
| Also skirt stationary vehicles | 47 | 53 |
| Also step past allied infantry | 51 | 53 |

Compressing ranks to fit inside an assumed weapon radius hurt the approach against a stationary soldier, dropping from 39 to 34. Dropped that change. The sidestep uses a collision query only after a stall.

With these changes, three paired GCC Release runs of 900 ticks against the start of the shift, seed 100, gave these medians across runs in milliseconds. Each side fields two full or nearly full squads. This comparison includes all new simulation features since the start of the shift. It does not isolate steering cost.

| Command load | Median before / after | p99 before / after |
| --- | ---: | ---: |
| Hill every 180 ticks | 2.344 / 2.050 | 2.735 / 2.515 |
| Hose every 180 ticks | 2.155 / 1.964 | 2.749 / 2.268 |
| Range every 15 ticks | 2.040 / 1.856 | 2.351 / 3.053 |

The most frequent redirects made the slow end more expensive. The median worst tick on Range rose from 5.2 to 6.3 ms. Both remain under a 16.67 ms simulation tick on this machine.

## Field command stress tests on 28 December 2026

Compared the pre-shift executable with the game at `ffa0ee4`. The later Boot camp suggestions only draw when the player opts in. Both builds used the same local media and simplegl, GCC Release, the same 60 Hz step and seed 100. Each pair ran three times on the i5-10400F with the RX 5500 XT. The older build ran first in each pair. Each reported value is the median of the corresponding run statistic, in milliseconds.

| Four full rosters, 900 ticks per run | Tick median before / after | Tick p99 before / after | Worst tick before / after |
| --- | ---: | ---: | ---: |
| Hill, orders every 180 ticks | 2.345 / 2.058 | 2.661 / 2.352 | 3.199 / 2.608 |
| Hose, orders every 180 ticks | 2.153 / 1.975 | 3.569 / 2.455 | 3.773 / 2.715 |
| Range, redirects every 15 ticks | 2.043 / 1.867 | 2.621 / 2.799 | 5.426 / 6.384 |

Typical simulation time improved on all three maps. Repeatedly reversing formations on Range still has a higher p99. The new build recorded zero simulation ticks above 16.67 ms across these 8,100 samples. A display frame also needs rendering, input and presentation.

| Active play, 300 frames per run | Mean wall before / after | Median draw CPU before / after | Triangles per frame after |
| --- | ---: | ---: | ---: |
| Hill, firefight | 3.226 / 3.260 | 0.505 / 0.519 | 221,481 |
| Range, 248 melee pairs | 1.919 / 1.921 | 0.682 / 0.699 | 300,856 |

The muted hardware runs used a hidden 1280 × 720 GLES window with a fixed camera. The wall column includes simulation, draw submission and a final GPU drain. Presentation and pacing are bypassed. The few hundredths of a millisecond here are too small to establish a rendering trend. An additional order test looked at the blacked-out center of Range and submitted zero world triangles. Use that case for simulation and HUD checks only.
