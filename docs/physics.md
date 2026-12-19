# Physics, timing and vehicle model

This page explains how the native port moves the car and the robot.
It covers the fixed tick, the fixed-point numbers, the collision queries and the vehicle logic.

Short version:

- The game logic runs at a fixed **32 Hz** native tick. Each tick advances the original clock by **0.5 original ticks**.
- Script numbers use the original **Q10 fixed-point** format (`value × 1024` in a 32-bit integer).
- The car and robot use the **original arcade script logic**, ported by hand from `arac_fizik.wdl` and `robot_fizik.wdl`.
- There is **no** rigid-body physics engine. Jolt Physics is **not** used: no source file or CMake file under `src/` refers to it.

Status: the logic is ported. Since 0.1.5, measured handling matches the original game within measurement noise in every scored metric ([Handling compared with the original](#handling-compared-with-the-original-015)). Full trajectory parity over a whole race is still **not validated** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01).

## Time units

The original engine measures time in ticks of **1/16 second** (`time_step`).
Evidence: vendor timing documentation and `DEFINE TIME,TIME_STEP` at `0x1018bdc0` ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md), "Recovered original asset and script evidence").

Original scripts write rates as `6.25 / d * time_step`.
6.25 % per tick × 16 ticks per second = 100 % per second, so this expression advances a value by 100 % every `d` seconds.
Example: the car-to-robot `donus` animation uses `d = 0.7` and later `d = 0.925` ([src/game/RobotController.cpp:123–126](../src/game/RobotController.cpp)).

## The 32 Hz native tick

**What the code does:**

1. `SourceClock` schedules one source tick every `1'000'000'000 / 32` ns ([src/core/source_clock.hpp](../src/core/source_clock.hpp)). Tick *n* is due at start time + *n* × interval.
2. In a window, before drawing a frame, the runtime runs every tick that is due (`while (!quit && source_clock.due(now))`, [src/platform/runtime.cpp:1240–1262](../src/platform/runtime.cpp)).
   With `--headless` there is no clock: ticks run one after another as fast as the CPU allows.
3. Each tick passes `FrameTiming{0.5, …}` to the game ([src/core/game_session.cpp:216](../src/core/game_session.cpp)). The default is also 0.5 ([src/game/GameState.hpp:40](../src/game/GameState.hpp)).
4. The game rejects any other step size: "Native source runtime requires one half-tick per update" ([src/game/GameState.cpp:328](../src/game/GameState.cpp)).

0.5 original ticks × 1/16 s = 1/32 s. So the native tick and the original clock agree.

**What is NOT claimed:** the original game did not run at a fixed 32 Hz. At startup its script sets `fps_max=60` and `fps_min=0` (`C4.wdl:245–313`, [FUNCTION_MAP.md](FUNCTION_MAP.md#recovered-source-function-map)). The race script then sets `fps_max=32` (`ana_menu.wdl:2955`). Under Wine the original race ran at a measured 33.4 fps, a step of 0.476–0.479 ticks against native's 0.5 (HandlingReference report, `work/verification/handling-001/`).
The 32 Hz tick is a **native design choice**. It "is not proof of original cadence" ([ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md)).

**Tick cost (0.1.5).** One tick takes about 1.1 ms on the headless two-lap route (was about 2.4 ms). The collision queries now reject bodies by their bounding box before testing triangles. The results are bit-identical: the four game-state dictionaries and a two-lap replay match (`work/verification/perf-002/PerfGL/tick/report.md`). The largest remaining cost is vertex animation (`sample_pose`, about 46 % of a tick).

## Frame-rate independence

The game logic does not depend on the render rate:

- Render options (`--frame-limit`, VSync, renderer) only change how often frames are drawn. The source comment states "render FPS never enters" the tick input (`runtime.cpp:1258`).
- Every tick uses the same step (0.5 original ticks), so the same input sequence gives the same game state.
- Tests compare saved game state between OpenGL and Vulkan at two frame caps (30 and 165). The limited state tuples matched ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-10).
- The self-test step `framerate_independence` runs the same input at 30, 60, 90, 120, 144, 165, 240 and 1000 Hz and with random 1–50 ms gaps. The final game state is identical in every case (`work/build-agent-harness/self-test.json`).
- A headless run of 320 ticks gives the same four game-state dictionaries as a windowed OpenGL run (GameplayHarness report).

### Frame interpolation (optional, 0.1.5)

Without it, the screen shows the latest completed tick. Between ticks the picture does not move.

`--frame-interpolation on` (or "Motion smoothing" in Settings) blends each presented frame between the last two ticks ([src/core/frame_interpolation.cpp](../src/core/frame_interpolation.cpp)):

- Positions and scale are blended in a straight line. Rotations take the short way round.
- It works on copies only. The game logic never sees blended values.
- It snaps instead of blending at resets, restarts, camera cuts, intro and menu changes, and when an object appears, disappears or changes model.
- Character and vertex animation still step at 32 Hz.
- `auto` (the default) is off for the Original preset and on for Enhanced, Ultra and Custom.

Measured on hardware Vulkan in a private KWin (RenderInterpolation report): with it on, the camera moved a mean 1.40 units per presented frame inside a tick. With it off, it moved 0.000 inside a tick and 7.62 on average at the tick boundary. Captures and game state with it off, on and default matched the baseline binary byte for byte (software GL, 420 ticks).

Limits of this design:

- The catch-up loop has no maximum. After a long stall, all missed ticks run before the next frame (`runtime.cpp:1240–1262`).
- Attained frame rates, frame pacing and input latency are **unmeasured** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-10).

## Race start order (0.1.5)

The original engine runs its script functions in a first-in, first-out queue each frame (`100143b0`, `10016400`). The car's physics function sits ahead of the race-start function. So on the GO frame the car reads `ghost_yaris_start` and `start_turbo` before the race-start function publishes them (`c4_yaris_start.wdl:284-300`, `arac_fizik.wdl:1277`, `:1293`).

Before 0.1.5 the native countdown and boost ran before the car. The car got the start boost one tick early.
Now `CountdownPickups::race_start()` runs after the car, robot and `update_late`. The car restart also reacts one tick after `ghost_reset_ok` clears, as `arac_fizik_restart` does.

| Speed on the straight test (3 runs) | First Up tick | 0.53 s | 1.03 s | 4.03 s |
|---|---|---|---|---|
| Original | 1.44 / 1.46 / 1.46 | 92.7 / 92.2 / 83.6 | 106.9 / 106.5 / 97.5 | 164.0 / 163.8 / 157.8 |
| Native before | 16.45 / 16.45 / 15.30 | 91.3 / 91.3 / 82.4 | 105.7 / 105.7 / 95.6 | 163.2 / 163.2 / 156.6 |
| Native after | 1.53 / 1.53 / 1.53 | 91.0 / 91.0 / 82.4 | 105.4 / 105.4 / 95.7 | 163.1 / 163.1 / 156.7 |

Native now trails by 1.2–1.9, about one frame of key timing. Evidence: `work/verification/handling-001/startboost/`.
The fix changed the race, so `tests/data/race_two_lap.input` was re-derived with the same follower and the same goals. It now reaches Results at tick 20615 in 10:29.344 ([why the input changed](../work/verification/handling-001/startboost/route-rederive.md)).

## Handling compared with the original (0.1.5)

**Method.** The original game ran in a private Wine sandbox with a fresh prefix, private audio and no network. A small read-only program read the script variables, the key array and the car's position once per engine frame. The native game ran the same key plans, and also replayed the exact keys each original run saw. 3 original runs per test. Tools: `tools/handling_reference/`. Evidence: `work/verification/handling-001/compare/` and `compare-route/`.

**Result: match within measurement noise (CONFIRMED for the scored metrics).**

| Metric | Original (mean) | Native |
|---|---|---|
| Speed 1 s / 4 s after Up | 45.07 / 123.69 | 45.09 / 123.74 |
| Brake to stop: time / distance | 1.32 s / 918 | 1.31 s / 927 |
| Reverse: time to full / top speed | 2.49 s / 1177 per s | 2.48 s / 1177 per s |
| Coast slowdown | −23.015 per s | −23.031 per s |
| Steering 0→100 % / turn rate at full lock | 0.621 s / 65.7° per s | +0.001 s / +0.17° per s (replay) |
| Turn radius at full lock | 531 | −1 (replay) |
| First wall hit: speed kept / heading change | 0.742 / 17.94° | 0.740 / 17.98° |
| Robot: speed at 1.4 s / braking | 152.6 / −72.45 per s | 152.0 / −72.48 per s |
| Turbo pickup gains (6 pickups) | +50 +75 +50 +25 +25 | identical |
| Nitro acceleration 120–200 / 200–280 | 81.0 / 57.1 per s | 81.5 / 56.9 per s |
| Nitro fuel use | −40.0 per s | −40.0 per s |
| Valley jump: takeoff speed / airtime | 321.3 / 0.71–0.72 s | 320.5 / 0.75 s |
| Full throttle 200→250 / 250→300 / 300→320 | 3.53 / 4.97 / 2.02 s | 3.53 / 4.94 / 2.07 s |

Scores: straight 35/35, robot 13/13, boost and wall 19/19, steering replay 46/50. The 4 steering misses sit just past the one-native-frame input limit.

**Not measured natively:** the 350 top speed without nitro (the native follower left the line before the straight ended; the cap is the same value in both versions' code) and handbrake drift (the original runs ended differently each time).

**Audio and grip.** Without an audio device the original latches its skid flag and loses grip, because `snd_playing()` always returns 0 (`ingame_panels.wdl:650-654`). The comparison used a private PipeWire sink. [INFERENCE] Native skid logic also depends on sound state; since 0.1.5 that state follows game ticks in windowed and headless runs, so it should no longer depend on the audio device. A run with audio fully disabled was not tested.

## Q10 fixed-point numbers (`Var`)

Code: [src/physics/FixedPoint.hpp](../src/physics/FixedPoint.hpp).
This mirrors the original `_var(float)` / `floatv(var)` ABI observed in the 7.07.6 engine DLL (`FixedPoint.hpp:11–13`).

| Operation | Native rule | Code |
|---|---|---|
| float → Var | `value × 1024`, truncated toward zero; out-of-range throws | `FixedPoint.hpp:16–22` |
| Var → float | `raw / 1024` | `FixedPoint.hpp:23` |
| `+`, `−` | 32-bit wrap-around | `FixedPoint.hpp:37–42` |
| `×` | 64-bit product `>> 10`; adds 1023 only when the high word is exactly −1 (original opcode 8) | `FixedPoint.hpp:43–49` |
| `÷` | `(a × 1024) / b`; division by zero or overflow throws | `FixedPoint.hpp:50–56` |
| `scaled` | `vec_scale` rounding: bit 9 rounds up | `FixedPoint.hpp:59–63` |

Number-to-text conversion (`str_for_num`) and back also follow the original CRT path ([src/game/SourceTime.hpp](../src/game/SourceTime.hpp)).
The build disables floating-point contraction (`-ffp-contract=off`, [CMakeLists.txt](../CMakeLists.txt)) so float steps are not fused.

These primitives "do not establish cooperative scheduler parity" (`FixedPoint.hpp:13`).

## Collision and queries

Code: [src/physics/PhysicsWorld.hpp](../src/physics/PhysicsWorld.hpp), [src/physics/PhysicsWorld.cpp](../src/physics/PhysicsWorld.cpp), [src/physics/Geometry.hpp](../src/physics/Geometry.hpp).

**Bodies.** Every WMB entity becomes a body with position, angles, scale, flags and a hull ([PhysicsWorld.cpp:119–160](../src/physics/PhysicsWorld.cpp)).
The world file has no BSP geometry, so all collision shapes come from entity models ([file-formats.md](file-formats.md#wmb7-world-bogazicwmb)).

**Shapes.** Each model's collision triangles come from its base pose (or its `bmesh` mesh). The hull is the model bounds times the entity scale.
Large models use the "fat" hull, mid-size models the "narrow" hull (`PhysicsWorld.cpp:150–160`). Defaults: narrow `±16`, fat `x/y ±32, z −16..32` (`PhysicsWorld.hpp:66–67`).

**Queries.**

| Call | Original routine | What it does |
|---|---|---|
| `trace(from, to, mode)` | `c_trace` ([FUNCTION_MAP.md](FUNCTION_MAP.md)) | Sweeps a point or hull against triangles; returns hit, distance, normal |
| `move(entity, rel, abs, mode)` | `c_move`; OBB mover `0x1007a020` | Moves a body; on a hit it retries up to 4 times (`PhysicsWorld.cpp:294–295`) |
| `rotate(entity, angle, mode)` | rotation `0x1007a580` (code comment) | Turns a body; tries two outward and two contact-normal pushes (`PhysicsWorld.cpp:350–351`) |
| `vec_for_vertex(entity, n)` | `vec_for_vertex` `0x100501d0` ([Animation.cpp:252](../src/assets/Animation.cpp)) | World position of a one-based model vertex |

Sweeps map triangles into a unit-sphere space for oriented ellipsoid hulls (`Geometry.hpp:27–29`).
`Mode` flags follow the original `IGNORE_*`, `USE_BOX`, `GLIDE` and `USE_POLYGON` modes. Native bit values are not the engine's values (`PhysicsWorld.hpp:13`).
Collision events go to a synchronous `on_entity` callback (`PhysicsWorld.hpp:59–61`).

**Precision.** Query maths uses `double`. Results are snapped back to the Q10 grid (`fixed_vector`, `PhysicsWorld.cpp:19–24`).
This is **not** bit parity with the original: "Double contact arithmetic is not bit parity" (`PhysicsWorld.cpp:351`).

Inspect queries on real data with `build/src/physics/c4-physics-query` ([README.md](../README.md), "Native runtime and explicit inspection").

## Vehicle model (car)

Code: [src/game/VehicleController.cpp](../src/game/VehicleController.cpp), [src/game/SourceMotion.cpp](../src/game/SourceMotion.cpp).
Source mapping: [FUNCTION_MAP.md](FUNCTION_MAP.md#recovered-source-function-map) rows for `arac_fizik_fx`, `c4_collusion_fx` and `c4_yercekimi_fx`.

The car is the original **arcade script logic**, not a simulated vehicle:

- **Input and driving** (`arac_fizik.wdl:1001–2008`): steering ramps, acceleration, gears, turbo, handbrake and slip. Movement goes through `PhysicsWorld::move`.
- **Gravity and ground** (`c4_yercekimi_fx`, `arac_fizik.wdl:889–997`): a downward box trace 1000 units long (`SourceMotion.cpp:178`), contact correction and airtime.
- **Ground tilt**: heights under four body vertices — front-left 4, front-right 3, rear-left 2, rear-right 1 (`SourceMotion.cpp:274–277`).
- **Collision response** (`c4_collusion_fx`, `arac_fizik.wdl:553–688`): position nudge, speed loss, rotation, camera shake and impact sound.
- **Car animation** (`arac_fizik.wdl:363–495`): wheel spin, steering and settling frames.

All state uses `Var`. The code keeps the original operation order where it changes rounding (`VehicleController.cpp:140`, `:179`, `SourceMotion.cpp:99`).

Units are original source units. Gravity and trace lengths are **not** metres or m/s² ([FUNCTION_MAP.md](FUNCTION_MAP.md)).

## World collision audit (0.1.5)

Tool: `c4-world-audit` ([tools/world_audit/WorldAudit.cpp](../tools/world_audit/WorldAudit.cpp), summary script `tools/world_audit/report.py`).
Evidence: [work/verification/world-audit-001/](../work/verification/world-audit-001/) (`summary.json`, `report.json`, `gates.tsv`, `walls.tsv`, `ghost-floor-parity.tsv`, `ghost-segment-sweeps.tsv`).

**What it does.** It builds the world the way the race does at load. Then it probes it the way the car does:

- floor: the gravity box trace (`arac_fizik.wdl:904`), which ignores FLAG2 entities;
- walls: the car hull swept like `c_move` (`arac_fizik.wdl:1513`), which does not ignore FLAG2;
- wheels: point traces;
- render: point rays against every visible model.

It samples the native two-lap route every 40 units (15,940 samples), walks sideways ±600 units at each sample, and compares all 810 records of the decoded original ghost.

**Result: no native collision defects (CONFIRMED within the sampled route).**

| Check | Result |
|---|---|
| Floor holes on the route | 0 |
| Sudden height steps | 0 (largest 10.8 units over 41, on a slope) |
| Visible floor with no collision | 0 |
| Original ghost records on the native floor | 791 of 810; the other 19 are real airtime (5 valley jump, 14 robot jumps in the tube) |
| Original ghost moves blocked by native walls | 6 of 492; in every case the original car was touching the wall there, within 0.43 units |
| Checkpoint gates | all 5 gates cover their whole corridor; no lane gets around a gate |

**Invisible walls are original data.** Every invisible wall hit is the same object, `sinir_line.MDL`. Its WMB flags are `0x4000102` (polygon, invisible, FLAG2). The car's move call does not ignore FLAG2 entities, but the gravity trace does. So the car hits these boundaries and drives over nothing. This matches the original script logic; it is not a native defect.
They were found at 2 forward spots (start chute 27706, −32801; main road 27286, −18526) and at 65 side samples in 23 places (tube, main road, expressway, tunnel, sand road).

**Three turbo pickups are buried in the original data.** Pickups 777, 1136 and 1255 sit 45–284 units under the road. At load, pickups snap down onto the road with a downward trace (`c4_effects.wdl:652-658`). For these three the trace starts below the road and misses, so they stay buried. The other 34 of 37 snap onto the road. [INFERENCE: they are probably out of reach in the original game too; not checked in the original.]

**Spawn.** The only reset point (27685.279, −32348.588, −53.770) rests 1.0 unit above the start floor with no overlap (`arac_fizik.wdl:2025`).

## Robot

The robot shares `SourceMotion` for collision and gravity. Its phases are described in [animation.md](animation.md#robot-conversion).

## What is still open

From [FUNCTION_MAP.md](FUNCTION_MAP.md) and [KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01:

- SDK, libm and full-race trajectory parity with the original is unproven. Short-run handling matches (see above).
- Only the race-start part of the original scheduler order was checked (see [Race start order](#race-start-order-015)).
- Original RNG seed, call order and full cadence are unknown.
- Collision response precision differs from the original (double versus engine floats).

## Tests

- `native-physics-behavior` ([src/physics/PhysicsBehaviorTest.cpp](../src/physics/PhysicsBehaviorTest.cpp)) — query behaviour.
- `c4_vehicle_source_boundary` — car logic on real assets ([src/game/CMakeLists.txt:67](../src/game/CMakeLists.txt)).
- `frame-interpolation` — blending maths and every snap rule ([src/core/frame_interpolation_test.cpp](../src/core/frame_interpolation_test.cpp)).
- `c4_self_test` — 22 gameplay checks on real assets, including `framerate_independence` and `collision_response` (`--self-test`).
- `c4_validate_physics` — gravity, a wall hit, determinism and finite bodies over the two-lap race (`--validate-physics`).
- `tools/handling_reference/compare.py` — original-vs-native handling tables; not a CTest, because it needs the original game under Wine.
- `c4-world-audit` — not a CTest; run it by hand (see above).

Asset-backed tests need `C4_ORIGINAL_ASSET_ROOT`. See [BUILDING.md](../BUILDING.md#tests).
