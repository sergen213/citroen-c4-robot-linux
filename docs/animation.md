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

Derived from step 3 (arithmetic, not a measurement): about 0.61 s to reach 86.666 %, then about 0.12 s more. Total ≈ 0.73 s, about 24 native ticks.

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

## Inspecting a pose

A frozen 50 % `donus` pose on the real robot body ([README.md](../README.md), "Expanded scene/animation/audio interfaces"):

```bash
./build/citroen-c4-robot --game-dir work/original/app --renderer opengl \
  --mesh 'kaynak_kap.rc4::c4_robot_kaporta.mdl' \
  --texture 'kaynak_atq0.rc4::R_skin_gri_256.dds' \
  --animation donus --percentage 50 --frames 3
```

This shows one pose. It does not run controller timing.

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

- `c4_robot_phase_source_boundary` — robot phases on real assets ([src/game/CMakeLists.txt:64](../src/game/CMakeLists.txt), [RobotPhaseTest.cpp](../src/game/RobotPhaseTest.cpp)).
- `native_animation_behavior` ([tests/test_animation.cpp](../tests/test_animation.cpp), registered in [src/assets/CMakeLists.txt](../src/assets/CMakeLists.txt)) — sampling rules.
