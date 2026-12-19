# Original file formats

This page lists the original Citroën C4 Robot file formats that the native port reads.
For each format it states what is **CONFIRMED** (implemented and checked against the shipped files) and what is still **HYPOTHESIS** or **UNKNOWN**.

Labels follow [ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md#scope-and-evidence-policy).
"Implemented" does not mean "behaves exactly like the original". See [KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-02 and I-03.

All readers throw `std::runtime_error` on malformed input. They never fall back to substitute data ([Assets.hpp](../src/assets/Assets.hpp), comment above `load_image`).

## Shipped files at a glance

The imported game directory (`work/original/app`, 73 files per [KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-03) contains:

| File or pattern | Format | Read by the port |
|---|---|---|
| `C4.wrs`, `kaynak_*.rc4`, `rca0.rc4`, `rca1.rc4` | WRS3 archive | Yes |
| `sh_*.rc4` | WRS3 archive or loose `bmesh` file (checked by signature) | Yes |
| `bogazici.wmb` (inside `kaynak_kap.rc4`) | WMB7 world | Yes |
| `*.mdl` (inside archives) | MDL7 or MDL4 model | Yes |
| `*.dds`, `*.tga`, `*.bmp` (inside archives) | Images | Yes |
| `menu_ses/*.wav`, `menu_ses/*.ogg`, archive sounds | Audio | Yes |
| `video.wmv` | WMV3 video in ASF | Yes (video stream only) |
| `acknex.WDF`, `PALETTE.RAW`, `*.exe`, `*.dll` | Engine files | No |

## WRS3 archives (`.wrs`, `.rc4`)

Reader: [src/assets/Resources.cpp](../src/assets/Resources.cpp).
The reader was written from observed bytes and a published format description (comment at `Resources.cpp:14`).

**CONFIRMED layout:**

1. A 4-byte signature `WRS3` (`Resources.cpp:69`).
2. A list of 40-byte entry headers, each followed by its packed data.
   - Bytes 0–31: member name. Each byte is XOR `0xB5`; the name ends at the first zero byte (`Resources.cpp:92`).
   - Bytes 32–35: packed size, big-endian (`Resources.cpp:97`).
   - Bytes 36–39: unpacked size, big-endian (`Resources.cpp:98`).
3. The original files end exactly at end-of-file. An all-zero header at end-of-file is also accepted (`Resources.cpp:83`).

**CONFIRMED compression:** LZSS with a 4096-byte ring buffer filled with spaces, start cursor 4078 (`0xFEE`), flag bits read least-significant first, 12-bit back-reference offset and 4-bit length + 3 (`Resources.cpp:127–169`).
The matching original routine is `acknex.dll 0x1001c4e0` ([FUNCTION_MAP.md](FUNCTION_MAP.md#confirmed-resource-reader-address-evidence)).

**Native limits (not original):** members over 256 MiB, unsafe names, duplicate names and trailing compressed bytes are rejected (`Resources.cpp:18`, `scan`, `decode`).

**Addressing:** native code names a member as `archive-path::member-name`, for example `kaynak_kap.rc4::c4_robot_kaporta.mdl` (`Assets.hpp`, `read_resource`).

**Lookup order:** `resource_catalog` in [src/assets/World.cpp](../src/assets/World.cpp) mounts archives in this order, first match wins:
`C4.wrs` → `kaynak_snd` → `kaynak_bit` → `kaynak_kap` → selected `kaynak_atq*` → selected `kaynak_stq*` → selected `kaynak_mtq*` → selected `rca0`/`rca1` → the explicit owner archive.
Loose files in the game directory win over archive members.
The `atq`/`stq`/`mtq`/`rca` digit is chosen by the source quality selectors (`selected_quality_archive`).

**UNKNOWN:** whether the original engine applies the same lookup order in every code path. [FUNCTION_MAP.md](FUNCTION_MAP.md) calls `read_resource` "not complete engine search/cache/filesystem interface".

## `C4.wrs`

`C4.wrs` is a WRS3 archive. It is mounted first as the "engine host bundle" (`World.cpp`, `source_archive_rank`).
The native game resolves bootstrap resources and sounds through the catalog built around it ([src/game/Bootstrap.cpp:217](../src/game/Bootstrap.cpp), [src/game/GameState.cpp:172](../src/game/GameState.cpp)). The real-asset runtime test finds `bogazici.wmb` the same way ([src/game/GameRuntimeTest.cpp:91](../src/game/GameRuntimeTest.cpp)).

**UNKNOWN:** a full member-by-member description of `C4.wrs` is not documented. Use `--list-assets` on your own copy when it is available.

## WMB7 world (`bogazici.wmb`)

Reader: `parse_world` in [src/assets/World.cpp:376–495](../src/assets/World.cpp).

**CONFIRMED:**

- Signature `WMB7` (`World.cpp:378`).
- 19 section descriptors of (offset, length), little-endian, starting at byte 4. The first section must start at byte 156. The later 20-list dialect is rejected (`World.cpp:380–398`).
- The race world has **no** BSP blocks, embedded textures or lightmaps. The reader rejects any non-empty geometry or material section (`World.cpp:399–404`).
- Section 0, if present, is 784 bytes; a 768-byte RGB palette starts at byte 16 (`World.cpp:407`).
- Section 15 is the object list: a count, then one offset per object (`World.cpp:411–429`).
- Object type 5 is the level INFO record (60 bytes): sun azimuth/elevation, info flags (+24), compiler version (+28), gamma, lightmap size code, sun, ambient and four fog colours (`World.cpp:431–445`).
- Object type 7 is a 372-byte entity: position, angles, scale, name, resource, action, 20 skills, flags, ambient, albedo, path, attached entity, material and two strings (`World.cpp:456–469`).
- Object type 3 is a 136-byte older entity record with 8 skills. Albedo is set to 50, as the original decoder does (`World.cpp:470–485`).
- The original INFO record has flags DWORD `0x26` and compiler version 7.010000228881836 ([ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md), paragraph citing `work/reports/world-info-plus24-evidence.json`).

**CONFIRMED consequence:** the empty lists leave the original world collision root empty (`World.cpp:490–493`). Native collision therefore uses entity model triangles only ([physics.md](physics.md#collision-and-queries)). This does **not** prove that the original has no other collision source.

**UNKNOWN:** meanings of unnamed INFO bytes and of skills/flags beyond the bits the game code uses.

## MDL7 models

Reader: `decode_model` in [src/assets/Animation.cpp:279–315](../src/assets/Animation.cpp).
Record offsets come from Assimp's `MDLFileData.h` declarations, checked against all original models (`Animation.cpp:23–25`).

**CONFIRMED:**

- Signature `MDL7`, 48-byte header. The ten record-size fields must equal `36, 28, 16, 68, 8, 16, 26, 26, 68, 24` (`Animation.cpp:286–290`).
- Bone count must be 0. All original MDL7 files are boneless ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md), "Recovered original asset and script evidence": 508 models, 479 MDL7, 29 MDL4).
- Each group keeps vertices, float normals, normalized UVs, skins, per-triangle material indices and frames.
- A triangle with no skin uses material `0xFFFFFFFF`, not 0 (`Animation.cpp:201`).
- Frames store sparse vertex replacements (26-byte records). Frame bone transforms must be 0 (`Animation.cpp:150`).
- If the first disk frame edits vertices, the engine adds an empty `_base` frame in front. If it is empty, it is the base (`Animation.cpp:153–157`, original `acknex.dll 0x10061070`).
- Clips are runs of frames whose names share a prefix after removing trailing digits and spaces (`Animation.cpp:175–184`).
- Optional entity and editor metadata blocks are kept as raw bytes.

**UV1 rule (CONFIRMED):** ordinary named MDL resources keep RESOURCE bit `0x80` clear. The second texture coordinate (TEXCOORD1) is therefore each split vertex's own UV0 (`Animation.cpp:190–191`, original `acknex.dll 0x1004f280`).
A GPU probe confirmed that authored shadow maps on the world are sampled through this UV1 ([PROGRESS.md](PROGRESS.md), "Authored-shadow GPU probe after UV1").

**UV domain (CONFIRMED):** the decoder keeps the stored UVs unchanged. At render time, the original loader multiplies every UV by `skin size / padded size`, where the padded size is the next power of two (at least 8). The port does the same in `source_uv_domain` ([src/core/render_scene.cpp:211–230](../src/core/render_scene.cpp), original `acknex.dll 0x10061070`).
Example: a 265×550 skin pads to 512×1024 ([PROGRESS.md](PROGRESS.md), "Car blob `arac_golge`").

**UNKNOWN:** whether skinless groups should be scaled. They stay unscaled; no consumer proof exists yet (code comment at `render_scene.cpp:215`).

**Skins:** formats 0 (8-bit indexed, needs a 768-byte palette), 2–5 (16/24/32-bit) and 6 (embedded DDS) decode. Format 7 (external texture) must be resolved by the caller (`Images.cpp:594–640`).

## MDL4 models

Reader: [src/assets/LegacyModels.cpp](../src/assets/LegacyModels.cpp).
Format facts come from Conitec's MDL3/4 documentation (`LegacyModels.cpp:50–56`).

**CONFIRMED** for every original MDL4 member:

- 84-byte header with scale and translation; model flags must be 0 (`LegacyModels.cpp:241`).
- Exactly one RGB565 skin (`LegacyModels.cpp:254–256`).
- UVs are signed 16-bit pixel positions, divided by the skin size. Negative and wrapped UVs are kept (`LegacyModels.cpp:328–330`).
- Each frame: a 16-byte packed bound (ignored), a 16-byte name, then 8 bytes per vertex: three 16-bit packed coordinates and a normal-table index (`LegacyModels.cpp:284–297`, `vertex`).
- The 162-entry normal table was corrected against `acknex.dll` at VA `0x101f2ca8` (`LegacyModels.cpp:53–55`).
- Frame 0 is the base pose. Same clip rule as MDL7. Same UV1 rule (`LegacyModels.cpp:309–310`).

**HYPOTHESIS/UNKNOWN:** other MDL4 dialects are rejected, not guessed. New regression tests against original output are still pending ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)).

## `bmesh` meshes (loose `sh_*.rc4`)

Reader: `load_bmesh` in [src/assets/Meshes.cpp:87–132](../src/assets/Meshes.cpp), selected by a `bmesh` prefix (`Meshes.cpp:199`).

**CONFIRMED:** recovered from the original importer in `c4_3.dll` (`0x10001440`/`0x10001200`). Vertex format FVF `0x200312`: position, normal and three texture sets (the third is float4), 56 bytes per vertex; 16-bit triangle indices; one attribute per triangle that must be 0.
`sh_cks.rc4` decodes to 20 vertices and 12 triangles ([PROGRESS.md](PROGRESS.md)).

**UNKNOWN:** full material, secondary UV and lightmap meaning ([README.md](../README.md), "Native runtime and explicit inspection").

## Images (DDS, TGA, BMP, PCX)

Reader: [src/assets/Images.cpp](../src/assets/Images.cpp). Output is top-left RGBA with straight alpha.

| Format | CONFIRMED support | Rejected |
|---|---|---|
| DDS | Single 2D surface; DXT1, DXT3, DXT5; uncompressed 16/24/32-bit RGB(A); stored mip levels (`Images.cpp:200–260`) | Cubemap/volume surfaces, other FourCCs |
| TGA | Types 2 and 10 (RLE), 24/32-bit (`Images.cpp:76–136`) | Colour-mapped and other types |
| BMP | 8-bit palette, 16/24/32-bit; compression 0 (none) or 3 (bit fields, 16/32-bit only) (`Images.cpp:365–410`) | RLE compression |
| PCX | Not implemented | — |

PCX is not needed: no original model uses it ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)).
Cubemaps are built from a six-face horizontal strip without resampling (`Assets.hpp`, `load_cubemap`).

## Audio (WAV, Ogg Vorbis)

Reader: `load_clip` in [src/audio/Audio.cpp:62–84](../src/audio/Audio.cpp), using libsndfile.

**CONFIRMED accepted input:** WAV/WAVEX and Ogg Vorbis, mono or stereo, 1–384 kHz. Everything is decoded to 32-bit float and mixed by SDL3 (`Audio.cpp:173–182`).

## WMV video (`video.wmv`)

Reader: [src/game/ui/MenuVideo.cpp](../src/game/ui/MenuVideo.cpp), using FFmpeg `libavformat`/`libavcodec`/`libswscale`.
Release builds use a minimal LGPL-only WMV3/ASF FFmpeg build (`packaging/build_ffmpeg.py`, `packaging/ffmpeg.lock.json`).
Only the best video stream is decoded (`MenuVideo.cpp:63`).

## WDL / C-Script scripts and `.fx` effects

The original game logic is Acknex C-Script (`.wdl`). The native port does **not** run these scripts.
Their logic was ported by hand to C++. [FUNCTION_MAP.md](FUNCTION_MAP.md#recovered-source-function-map) maps each source function and line range to native code.
The Ghidra inventory lists 554 declarations and 546 definitions across 17 WDL files ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)).

Effect file names such as `Normal_Optim.fx` select native shaders by name ([src/rendering/Material.cpp:42](../src/rendering/Material.cpp)). The HLSL inside them is not compiled.

**UNKNOWN:** script VM addresses and full scheduler semantics ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)).

## Ghost file (`bhlt.rc4`)

Codec: [src/game/Ghost.cpp](../src/game/Ghost.cpp), API in [src/game/Ghost.hpp](../src/game/Ghost.hpp).
Despite the `.rc4` name, this is **not** a WRS3 archive. It is an obfuscated text file.

**CONFIRMED (from the recovered `ghost_car.wdl` codec):**

- Tokens end with `~`. Encoded bytes are 36–125. Shifted values wrap by 90 (`Ghost.cpp:48–51`).
- Three padding tokens, one key character, then the encoded player name (at most 128 bytes) (`Ghost.cpp:127–145`).
- Numbers are written as decimal text (as `str_for_num` does), then shifted by a key-, name- and position-dependent offset (`Ghost.cpp:52–83`).
- First number is the signature 64871. Then total time, 9 checkpoint times, and records of 10 numbers: time, position (3), angles (3), action (0–11), frame (0–100), mode (0–1) (`Ghost.cpp:148–163`).
- A record with time −666 ends the file (`Ghost.hpp:21`).
- The original loader accepts at most 4,998 real records plus the end record (`Ghost.hpp:17–20`).

The random padding is obfuscation, not security (`Ghost.cpp:179`).

**Native storage:** `$XDG_DATA_HOME/citroen-c4-robot/bhlt.rc4`, or `~/.local/share/citroen-c4-robot/bhlt.rc4` (`Ghost.cpp:241–249`). Writes use fsync and atomic rename.
Longer native recordings go to a separate `native-recording.rc4` (`Ghost.cpp:305`).

**UNKNOWN:** no ghost file saved by the original game was available. Codec tests use authored fixtures ([PROGRESS.md](PROGRESS.md)).

## `runtime.conf` (native, not original)

Reader/writer: [src/core/settings.cpp](../src/core/settings.cpp).
Path: `$XDG_CONFIG_HOME/citroen-c4-robot/runtime.conf`, else `~/.config/citroen-c4-robot/runtime.conf` (`settings.cpp:293–302`).

Format: one `key value` pair per line. `game_dir`, `renderer` and `material_override` values are quoted strings (`settings.cpp:370–399`).
The first line is `version 1`. 29 keys are allowed; unknown or duplicate keys are errors (`settings.cpp:316–333`).
Writes use a temporary file, fsync and rename (`settings.cpp:422–426`).

Validation and developer options (for example `--headless`, `--record`, `--source-frames`) are never saved (`settings.cpp:660`, `:691`).
The Qt launcher keeps its own separate JSON settings ([README.md](../README.md), "Native runtime and explicit inspection").
