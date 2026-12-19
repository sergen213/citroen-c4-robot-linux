# Physics, timing and vehicle model

This page explains how the native port moves the car and the robot.
It covers the fixed tick, the fixed-point numbers, the collision queries and the vehicle logic.

Short version:

- The game logic runs at a fixed **32 Hz** native tick. Each tick advances the original clock by **0.5 original ticks**.
- Script numbers use the original **Q10 fixed-point** format (`value × 1024` in a 32-bit integer).
- The car and robot use the **original arcade script logic**, ported by hand from `arac_fizik.wdl` and `robot_fizik.wdl`.
- There is **no** rigid-body physics engine. Jolt Physics is **not** used: no source file or CMake file under `src/` refers to it.

Status: the logic is ported, but trajectory parity with the original game is **not validated** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01).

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

**What is NOT claimed:** the original game did not run at a fixed 32 Hz. Its script sets `fps_max=60` and `fps_min=0` (`C4.wdl:245–313`, [FUNCTION_MAP.md](FUNCTION_MAP.md#recovered-source-function-map)).
The 32 Hz tick is a **native design choice**. It "is not proof of original cadence" ([ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md)).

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

- SDK, libm, scheduler and trajectory parity with the original is unproven.
- Original RNG seed, call order and full cadence are unknown.
- Collision response precision differs from the original (double versus engine floats).

## Tests

- `native-physics-behavior` ([src/physics/PhysicsBehaviorTest.cpp](../src/physics/PhysicsBehaviorTest.cpp)) — query behaviour.
- `c4_vehicle_source_boundary` — car logic on real assets ([src/game/CMakeLists.txt:67](../src/game/CMakeLists.txt)).
- `frame-interpolation` — blending maths and every snap rule ([src/core/frame_interpolation_test.cpp](../src/core/frame_interpolation_test.cpp)).
- `c4_self_test` — 22 gameplay checks on real assets, including `framerate_independence` and `collision_response` (`--self-test`).
- `c4-world-audit` — not a CTest; run it by hand (see above).

Asset-backed tests need `C4_ORIGINAL_ASSET_ROOT`. See [BUILDING.md](../BUILDING.md#tests).
