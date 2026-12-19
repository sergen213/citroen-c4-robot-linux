# Animation

This page explains how models animate in the native port and how the car turns into the robot.

Short version:

- Every original model is **vertex-animated**. There are no bones or skeletons.
- An animation is a named run of frames (a **clip**). Code asks for a clip at a **percentage** (0–100).
- The percentage-to-frame maths follows the original engine routine `acknex.dll 0x1003d880`.
- The robot conversion is a set of hand-ported script phases in [src/game/RobotController.cpp](../src/game/RobotController.cpp).

Status: the frame arithmetic is recovered. Full robot gameplay parity is **not validated** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01).

## Model data

Formats are described in [file-formats.md](file-formats.md#mdl7-models).
Data types are in [src/assets/Animation.hpp](../src/assets/Animation.hpp).

- **No bones.** MDL7 files with bones or frame bone transforms are rejected ([Animation.cpp:150](../src/assets/Animation.cpp), `:291`). All 479 original MDL7 files are boneless ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md), "Recovered original asset and script evidence").
- **Frames.** A frame is an absolute sparse pose. Vertices the frame does not list go back to the base pose (`Animation.cpp:242`).
- **Base frame.** MDL7 adds an empty `_base` frame when the first disk frame edits vertices (`Animation.cpp:153–157`). MDL4 frame 0 is the base.
- **Clips.** Consecutive frames whose names share a prefix (trailing digits and spaces removed) form one clip. Example: `donus1`, `donus2`, … form clip `donus` (`Animation.cpp:175–184`).
- **Clip lookup.** A request matches frame names by case-insensitive prefix, using at most 16 characters (`frame_matches`, `Animation.cpp:225–237`).

## Sampling a clip at a percentage

Function: `animation_sample` ([Animation.cpp:318–355](../src/assets/Animation.cpp)).

1. The percentage becomes Q10 (`× 1024`, truncated).
2. If it is ≤ 0, or the clip has one frame, the result is the clip's first frame.
3. Non-cycling clips clamp at 100 %. Cycling clips wrap modulo 100 % (`Animation.cpp:336`).
4. Position = `percentage / 100 × span + first`. The span is `last − first`, plus 1 for cycling clips.
5. The whole part picks the frame. The fraction (in 1/1024 steps) is the blend toward the next frame.
6. A cycling clip that passes its last frame blends back to its first frame.

The result also carries the engine's `FRAME` value: `(frame + 1) × 1024 + fraction` (`Animation.hpp`, `AnimationSample`).

The float steps copy the original x87 sequence, with a float store after each stage (`Animation.cpp:337–342`).
Vertex blending (`pose_vertex`, `Animation.cpp:252–263`) follows `vec_for_vertex` at `0x100501d0`.
Since 0.1.5 each source vertex is posed once per sample and then copied to its split vertices. The arithmetic is unchanged; captures and game state stayed byte-identical (`work/verification/perf-002/PerfVK/report.md`).

**UNKNOWN:** the FPU precision mode the original game ran with. Its Direct3D device flags omit `FPU_PRESERVE` and the incoming control word is unresolved (`Animation.cpp:255–257`).

## Blending between clips

Function: `animation_transition` (`Animation.cpp:357–374`), from `robot_fizik.wdl:854–890`.

1. Take the old pose. If its blend is above 0.5 (raw > 512), use its second frame; otherwise its first.
2. Take the target clip's first frame at the target percentage.
3. Blend weight = `blend_percent × 0.01`, computed in Q10.

This is how the robot fades from a running loop into the fold-up clip.

## Who advances the percentage

Models do not play by themselves. Game code advances a percentage every tick, then samples.
Scripts write the rate as `6.25 / d × time_step`: 100 % every `d` seconds ([physics.md](physics.md#time-units)).

Examples from the code:

| What | Rate | Code |
|---|---|---|
| World actors | `6.25 / speed` | [src/game/WorldActors.cpp:180](../src/game/WorldActors.cpp) |
| Pickups | `6.25 / 1` | [src/game/RaceLifecycle.cpp:268](../src/game/RaceLifecycle.cpp) |
| Robot `donus` | `6.25 / 0.7`, then `6.25 / 0.925` | `RobotController.cpp:126` |

Each entity's current pose is kept in `VisualState` (`frame`, `next_frame`, `sample`) in [src/game/GameState.hpp](../src/game/GameState.hpp).

Optional frame interpolation (0.1.5) blends object positions and the camera between ticks, but not animation frames. Poses still change at 32 Hz ([physics.md](physics.md#frame-interpolation-optional-015)).

## Robot conversion

Code: [src/game/RobotController.cpp](../src/game/RobotController.cpp), phases in [RobotController.hpp:9–12](../src/game/RobotController.hpp).
Script sources: `robot_fizik_fx`, `robot_kosma_fx` and `robot_geridonus_fx` ([FUNCTION_MAP.md](FUNCTION_MAP.md#recovered-source-function-map)).

The player presses **D** during a race to convert. **S** jumps as the robot. **D** again turns the robot back into the car (FUNCTION_MAP rows for `arac_fizik_fx` and `robot_kosma_fx`).

### Car → robot (`conversion` phase)

`RobotController::initialize` and `update` (`RobotController.cpp:90–127`):

1. Play sound `robot_donus_wav`. Start a shadow cross-fade from car to robot.
2. Each tick, keep moving the body, then pose clip `donus` at percentage `i`.
3. Advance `i` by `6.25 / 0.7 × t` while `i < 86.666`, then by `6.25 / 0.925 × t`.
4. When `i > 100`: play `robot_zipla_dus_wav` and enter the `running` phase.

Derived from step 3 (arithmetic): about 0.61 s to reach 86.666 %, then about 0.12 s more. Total ≈ 0.73 s, about 24 native ticks.
Measured since 0.1.5: conversion took exactly 24 ticks in every tested condition ([Transformation test matrix](#transformation-test-matrix-015)).

The shadow cross-fade runs at `6.25 / 0.7` (`RobotController.cpp:83–89`, `:106–118`).

### Robot movement phases

| Phase | Purpose |
|---|---|
| `running`, `slide`, `coast`, `brake`, `idle` | Ground locomotion, footsteps, dust |
| `free_jump` | S jump (clip `bosa_zipla`) |
| `rail_entry` … `rail_exit` | Path-following moves |
| `hang_entry` … `hang_exit` | Hanging moves (clip `tutma_loop`) |

Rail and hang phases use the 23 original MDL4 path resources ([PROGRESS.md](PROGRESS.md), "Subsequent extension source stage").

### Robot → car (`reverse_*` phases)

`RobotController::reverse` (`RobotController.cpp:132–162`):

1. `reverse_blend` — blend the current loop (`bekle_loop`, `fren_loop`, `yavas_sol` or `yavas_sag`) into `arac_ol` at 16.7 %, over 0.1 s. Speed limit falls toward 280.
2. `reverse_fold` — play `arac_ol` up to 100 %. The rate grows with car speed.
3. `reverse_donus` — play `donus` **backwards** from 60 % down to 6.666 %. Then hide robot parts and show car parts.
4. `reverse_inis` — car parts play clip `inis` up to 27.273 %. Then hand control back to the car (`phase_request = car`).

The car then finishes with a settling animation from frame 27.273 ([src/game/VehicleController.hpp](../src/game/VehicleController.hpp), `start_settling`).

Some phases deliberately keep original quirks, for example advancing a path twice per loop (`RobotController.cpp:284`).

## Race camera (0.1.5)

Code: [src/game/RaceCamera.cpp](../src/game/RaceCamera.cpp). Script source: `camera_ingame_fx` (`arac_fizik.wdl:2155-3008`).

**The native camera equals the original camera script on every race tick (CONFIRMED).** `c4_audio_event_source_boundary` ([tests/test_audio_events.cpp](../tests/test_audio_events.cpp)) contains an independent copy of the chase-camera script. It is stepped from each tick's recorded inputs and compared with the native camera.

- All 21229 race ticks of the two-lap route match exactly: position, angles and field of view. The camera stays frozen on paused ticks.
- Before the race-start order fix, 481 ticks were off by up to 1.97 units. The copy now reads the previous tick's GO flag and `start_turbo`, as the original order does ([physics.md](physics.md#race-start-order-015)).
- The original camera has no collision trace, and neither does the native one.

**Formulas (from the script):**

- Field-of-view target: `60 + robot_arc + max(speed − 100, 0) / 15.625 × (0.5 + 0.5 × cam_path_ivme)`, smoothed by 0.1.
- Distance: `232.96 + robot_dist + turbo × 8 + squash term`. The squash term runs from −11.4 to +47.6 and depends on how speed changed recently, so it depends on throttle history.
- The robot camera adds up to +220 distance, tilts up to 50.68°, raises the look point to 123.47 and adds 10° of field of view.

**Measured over 4 race starts (AudioCameraSync report):**

| Situation | Field of view | Original target | Horizontal distance | Height |
|---|---|---|---|---|
| Car, speed 0–49 | 60.27 | 60.00 | 227.3 | 48.8 |
| Car, speed 100–149 | 61.43 | 61.43 | 272.5 | 58.5 |
| Robot, settled | 71.32 | 71.35 | 300.5 | 181.4 |

The car rows are averages, so field of view and distance lag their targets while they smooth in.

**Against original frames.** Native and original frames taken at the same moment match in scale within 0.06 %, so projection, aspect and camera distance match (`work/camframe/report.json`). Native frames sit about 0.4 px up-left; this fits Direct3D 9's half-pixel rule [INFERENCE] and was left alone.
At speed on the route the native camera was about 280 units behind the car, against about 233 inferred for the original from the car's size on screen. [INFERENCE] The native script held Up, while the original's reference driver pulsed the throttle, which changes the squash term. A fair comparison needs the same inputs on both sides (SkyBrightness report, `work/agent-sky/`).

## Transformation test matrix (0.1.5)

Test: `c4_transform_matrix_source_boundary` ([tests/test_transform_matrix.cpp](../tests/test_transform_matrix.cpp)), about 25 s on real assets.
One condition uses a recorded route (`tests/data/transform_turbo_route.input`, frames 345–578 of the two-lap route) to reach a real pickup and fire a real turbo.

**Result: no native defects (CONFIRMED within the tested conditions).** Every odd value traced back to the original `robot_fizik.wdl` / `arac_fizik.wdl` logic. Where the original is odd, the test now checks for the original behaviour.

**Conditions tested.** D pressed while stationary, accelerating, braking, turning, boosting, reversing, near an obstacle and airborne. Robot jump and rail with and without D. D back from slide, coast, brake and idle. D pressed every 1, 2 and 3 ticks for 480 ticks.

**What always holds:**

- Conversion takes 24 ticks.
- Pose and camera values stay finite. Tilt and roll stay within 2.1°.
- Only `aracgovde` collides; every other player part is passable.
- Exactly one model (car or robot) is visible, with all its parts.
- No mesh vertex is ever more than about 353 units from the body.
- Every phase change follows the original coroutine graph.

**D is ignored when the original ignores it:**

- during conversion and during the reverse (the reverse always ends in car mode);
- during free jumps and rails (same tick count and phases with and without D);
- on the car's first tick back, so the soonest re-conversion is the next tick.
- D during an entry blend is held until the blend ends, 6–9 ticks later.

### Original quirks kept on purpose

These look like bugs, but the original does the same. Each has its source line.

1. **Two moves on a handoff tick.** On D back, S jump, and robot coast/brake/slide changes, the body moves about twice as far for one tick. The robot routine moves, then the routine it hands off to moves again before its first `wait(1)` (`robot_fizik.wdl:3953-4030`, `2681-2747`, `1079-1084`). The test allows at most 2.2×.
2. **Reversing car.** Conversion keeps the negative speed, then clamps it to 0 (`robot_fizik.wdl:4081`). This gives a one-tick velocity change of 11.35.
3. **Car pose pop when settling starts.** `robot_geridonus_fx` runs one settling step, then `arac_fizik_fx()` re-poses the car at `inis` 100 (`arac_fizik.wdl:1104-1113`). The settle loop (`381-401`) resumes on the next tick, so the car pose jumps 8.2–8.9 frames for one tick.
4. **Pose snaps with no blend.** Running → fold (D entry 0 has no blend loop, `robot_fizik.wdl:947-1060`), running → jump, and fold → `donus` (`loc_i=60-(loc_i-100)/2.5`). Vertices move up to 106 units in one tick here, against up to 55 inside a phase.
5. **Rail exit teleport.** The hidden body jumps 1014 units to the ground point at `rail_ground` → `rail_exit` (`try_ground`). The visible robot stays smooth because it rides the camera target.
6. **No camera collision.** `camera_ingame_fx` (`arac_fizik.wdl:2155-3008`) has no `c_trace`. On a rail, the line from target to camera passes through level geometry for 37 ticks. The test reports this; it does not fail on it.
7. **The robot jump is animation only.** In a free jump the body stays on the ground (clearance 1.0).
8. **Holding D keeps toggling** car → robot → car (`arac_fizik.wdl:1140,1191` plus the D check in `robot_kosma_fx`).

**Not covered:** hang paths. No hang path is near any route the test drives; rail paths were tested instead. The airborne case lifts the car 120 units by hand, then real gravity takes over.

## Inspecting a pose

A frozen 50 % `donus` pose on the real robot body ([README.md](../README.md), "Expanded scene/animation/audio interfaces"):

```bash
./build/citroen-c4-robot --game-dir work/original/app --renderer opengl \
  --mesh 'kaynak_kap.rc4::c4_robot_kaporta.mdl' \
  --texture 'kaynak_atq0.rc4::R_skin_gri_256.dds' \
  --animation donus --percentage 50 --frames 3
```

This shows one pose. It does not run controller timing.

To list a model's clips and frames as JSON, without a window:

```bash
./build/citroen-c4-robot --game-dir work/original/app \
  --dump-animations 'kaynak_kap.rc4::c4_robot_kaporta.mdl'
```

`--dump-skeleton` on the same model reports 0 bones, because every original model is vertex-animated. It lists the groups and frames that exist.

## Recovered versus unknown

**Recovered (CONFIRMED in code and docs):**

- Percentage, cycle and frame encoding from `0x1003d880` and truncation helper `0x101556a0` ([FUNCTION_MAP.md](FUNCTION_MAP.md), `animation-arithmetic.json` row).
- Cross-clip blend rounding (`robot_fizik.wdl:854–890`).
- The two `donus` rates around 86.666 (`robot_fizik.wdl:4048–4083`).
- Runtime base-frame registration for all 479 MDL7 files ([FUNCTION_MAP.md](FUNCTION_MAP.md)).
- D conversion, S jump and D return were observed in the native game ([FUNCTION_MAP.md](FUNCTION_MAP.md), "Remaining native-equivalence mappings").

**Not recovered or not validated:**

- Frame arithmetic "is not complete entity scheduling/controller/bones/gameplay parity" ([FUNCTION_MAP.md](FUNCTION_MAP.md)).
- MDL4 decoding still needs regression checks against original output ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)).
- Robot behaviour needs comparison with original captures before acceptance ([PROGRESS.md](PROGRESS.md)).
- Original FPU precision mode (see above).

## Tests

- `c4_robot_phase_source_boundary` — robot phases on real assets ([src/game/CMakeLists.txt:69](../src/game/CMakeLists.txt), [RobotPhaseTest.cpp](../src/game/RobotPhaseTest.cpp)).
- `c4_transform_matrix_source_boundary` — car ↔ robot conversion in many driving states ([src/game/CMakeLists.txt:72](../src/game/CMakeLists.txt), [tests/test_transform_matrix.cpp](../tests/test_transform_matrix.cpp)).
- `c4_self_test` — includes the `transformation`, `robot_movement` and `return_to_vehicle` steps (`--self-test`).
- `c4_audio_event_source_boundary` — includes the race camera compared with the original camera script ([tests/test_audio_events.cpp](../tests/test_audio_events.cpp)).
- `c4_validate_animation` — every clip of every world model gives finite poses inside the clip; car → robot → car clip order in the running game (`--validate-animation`).
- `native_animation_behavior` ([tests/test_animation.cpp](../tests/test_animation.cpp), registered in [src/assets/CMakeLists.txt](../src/assets/CMakeLists.txt)) — sampling rules.
