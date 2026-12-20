# Original file formats

This page lists the original Citroën C4 Robot file formats that the native port reads.
For each format it states what is **CONFIRMED** (implemented and checked against the shipped files) and what is still **HYPOTHESIS** or **UNKNOWN**.

Labels follow [ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md#scope-and-evidence-policy).
"Implemented" does not mean "behaves exactly like the original". See [KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-02 and I-03.

All readers throw `std::runtime_error` on malformed input. They never fall back to substitute data ([Assets.hpp](../src/assets/Assets.hpp), comment above `load_image`).

## Checking your own files

The game binary can list and check every original file. Each tool prints JSON ([src/core/asset_tools.cpp](../src/core/asset_tools.cpp)):

```bash
./build/citroen-c4-robot --game-dir work/original/app --validate-assets
./build/citroen-c4-robot --game-dir work/original/app --inspect-asset 'C4.wrs::bos.wmb'
```

On the imported 0.1.5 test install, `--validate-assets` reports ([evidence](../work/verification/asset-validate-015/validate-assets.json)):

- 1988 assets: 14 WRS3 archives with 1915 members, plus 73 loose files.
- 1947 loaded, 41 unsupported, 0 malformed, 0 missing.
- 73 of 73 files match the SHA-256 manifest `tools/original-assets.json`.

"Unsupported" means the port has no decoder for that file. It does not mean the file is damaged. Damaged or cut files count as malformed.

## Shipped files at a glance

The imported game directory (`work/original/app`, 73 files per [KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-03) contains:

| File or pattern | Format | Read by the port |
|---|---|---|
| `C4.wrs`, `kaynak_*.rc4`, `rca0.rc4`, `rca1.rc4` | WRS3 archive | Yes |
| `dsw/com_info.wrs` | WRS3 archive, 2 members (`com_info.wdl`, `com_output.txt`) | Listed and decoded by the asset tools only |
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

**Two members worth knowing:**

- `bos.wmb` is the original menu level. See [Menu level `bos.wmb`](#menu-level-boswmb-block-level).
- `twhlt.rc4` (54,943 bytes) is the online server's best ghost as it was when the game shipped, in the **web** ghost format (`game_start.wdl:166–331`). `twhlt.rc4` is the name the game gave a ghost downloaded from the server (`game_start.wdl:564–565`). Offline the original never opens it. See [Web ghost file](#web-ghost-file-whltrc4-twhltrc4).

**UNKNOWN:** a full member-by-member description of `C4.wrs` is not documented. Run `--list-assets` on your own copy to see every member.

## WMB7 world (`bogazici.wmb`)

Reader: `parse_world` in [src/assets/World.cpp:427–515](../src/assets/World.cpp). Header checks are shared with the block-level reader (`read_sections`, `World.cpp:380–405`).

**CONFIRMED:**

- Signature `WMB7` (`World.cpp:382–383`).
- 19 section descriptors of (offset, length), little-endian, starting at byte 4. The first section must start at byte 156. The later 20-list dialect is rejected (`World.cpp:385–404`).
- The race world has **no** BSP blocks, embedded textures or lightmaps. `parse_world` rejects any non-empty geometry or material section (`World.cpp:430–435`).
- Section 0, if present, is 784 bytes; a 768-byte RGB palette starts at byte 16 (`World.cpp:406–412`).
- Section 15 is the object list: a count, then one offset per object (`World.cpp:438–450`).
- Object type 5 is the level INFO record (60 bytes): sun azimuth/elevation, info flags (+24), compiler version (+28), gamma, lightmap size code, sun, ambient and four fog colours (`read_level_info`, `World.cpp:414–425`).
- Object type 7 is a 372-byte entity: position, angles, scale, name, resource, action, 20 skills, flags, ambient, albedo, path, attached entity, material and two strings (`World.cpp:467–488`).
- Object type 3 is a 136-byte older entity record with 8 skills. Albedo is set to 50, as the original decoder does (`World.cpp:489–500`).
- The original INFO record has flags DWORD `0x26` and compiler version 7.010000228881836 ([ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md), paragraph citing `work/reports/world-info-plus24-evidence.json`).

**CONFIRMED consequence:** the empty lists leave the original world collision root empty for worlds of this kind (`World.cpp:508–513`). Native collision therefore uses entity model triangles only ([physics.md](physics.md#collision-and-queries)). This does **not** prove that the original has no other collision source. It also does not apply to block levels such as `bos.wmb`, which has a non-empty list 11.

**UNKNOWN:** meanings of unnamed INFO bytes and of skills/flags beyond the bits the game code uses.

## Menu level `bos.wmb` (block level)

Reader: `inspect_block_level` in [src/assets/World.cpp](../src/assets/World.cpp) (from line 517). It only checks the file. Nothing draws it.

**What the original does with it (CONFIRMED):**

- `C4.wdl:8` sets `levelname_menu = <bos.wmb>`.
- `C4.wdl:307` loads it once at startup, then `game_main_start` opens full-screen menu panels.
- The race is the only other level load (`ana_menu.wdl:3278`).
- The menu covers the level completely. In the original Wine capture (`work/reference/original-menu-activation/frame-042.46.png`) the uncovered window columns are black. The native menu is black there too.

**Contents (CONFIRMED, `--inspect-asset`):** one solid 64-unit cube with texture `#default` (128×128) and no entities.
18 planes, 26 vertices, 24 faces, 49 edges, 96 face edges, 6 nodes, 7 leafs, 24 leaf faces, 18 hull nodes, 4 texinfo, 1 model, 6 visibility bytes. Bounds ±32. INFO flags 35 (`0x23`). Palette present. No lightmaps.

**List layout (CONFIRMED from the original loaders behind `acknex.dll 0x10060440`, WMB version 3 and up):**

| List | Contents | Loader | Record size (bytes) |
|---|---|---|---|
| 1 | planes | `1005e420` | 20 |
| 2 | textures | `1005be20` | count + offsets; 40-byte header, pixels at +0x28 |
| 3 | vertices | `1005d130` | 12 |
| 4 | visibility bytes | `1005d0e0` | raw |
| 5 | nodes | `1005dbb0` | 40 |
| 6 | texinfo | `1005d330` | 64 |
| 7 | faces | `1005d900` | 24 |
| 9 | hull nodes | `1005e0e0` | 16 |
| 10 | leafs | `1005de40` | 36 |
| 11 | leaf faces | `1005e290` | 4 |
| 12 | edges | `1005d690` | 8 |
| 13 | face edges (signed) | `1005e3a0`, read by `1005d4d0` | 4 |
| 14 | models | `1005d220` | 160 |

The reader checks every record size and every cross-reference these loaders prove (edge → vertex, face → texinfo/plane/edge range, leaf → face list, and so on).
It refuses lists 8, 16, 17 and 18 and entity objects, because there is no evidence for their layout.

`parse_world` still refuses `bos.wmb` on purpose ("unsupported nonempty geometry/material section"). The asset tools fall back to `inspect_block_level` and report the file as loaded, with kind `world (block level, not drawn by original)`.
Race state and native menu pixels did not change with this reader (MenuLevelBos report; proof in `work/build-agent-bos/_proof/`).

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

**Normals (HYPOTHESIS, since 0.1.5):** stored MDL7 normals point inward (for example 878 of 905 balloon vertices). The port negates them at load, like MDL4. The engine code that converts MDL7 normals was not found; the evidence is measured brightness against original frames (SkyBrightness report, `work/agent-sky/`).

**Empty skins (CONFIRMED, since 0.1.5):** for pixel-shader effects, a material skin that is not assigned samples as black with alpha 1, as an empty Direct3D 9 slot does. Skinless triangles use model skin 0 for effects (`acknex.dll 0x100480b0`, `0x1004eb30`). Unknown missing skins still stop the game.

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

**Normals (CONFIRMED, since 0.1.5):** the stored table entries point inward. The port negates them at load, as the engine's terrain code does with the same table (`acknex.dll 0x1005e97f`–`0x1005e9bc`).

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
| PNG | Not implemented (only the 12 help-file images use it) | — |

PCX is not needed: no original model uses it ([REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)). The only PCX file is `palette.pcx`; the asset tools list it as unsupported.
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

`C4.wrs::twhlt.rc4` is a different file. It is not in this ghost format (see [`C4.wrs`](#c4wrs)).

**Unreadable `bhlt.rc4`:** the game reports it and never overwrites it, even after a faster finish. The race still goes into the leaderboard and ghost library below.

**Not idempotent:** printing a value with the engine's `str_for_num` (`%.3f`) and reading it back (`atof`, Q10 truncation) can drop one raw unit, e.g. 81903 → "79.983" → 81902. The original only ever writes a fresh recording once. The port therefore copies ghost files byte-for-byte and never re-encodes them.

## Web ghost file (`whlt.rc4`, `twhlt.rc4`)

Decoder: `parse_web_ghost` in [src/game/Ghost.cpp](../src/game/Ghost.cpp). This is the format the online server sent (`game_start.wdl:166–331`) and received (`game_over.wdl:331–600`).

**CONFIRMED (recovered WDL):**

- Same token layout as `bhlt.rc4`, but two filler tokens, not three, before the key. Encoded bytes are 44–125 and wrap by 82. Each character steps by 6, not 7.
- Name offset: `key + 17·(i+1) + 13 + (key·681) mod 129`. Number offset: `key + 6·(i+1) + 341 + name·17 + (key·87) mod 43 + (name·61) mod 156 + (n·7) mod 53`.
- Signature 37854, then time, 9 checkpoint times and the same 10-field records as `bhlt.rc4`. `ghost_car.wdl:392–426` copies web and local records into the same playback array, so the fields mean the same.
- The loader stops at the −666 record; nothing after it is read.

**Shipped `C4.wrs::twhlt.rc4` (measured on the original files):** name `n.a.n.o`, time 3,565,104 raw (3481.546875 ticks, 03:37.597), 810 records (507 car, 303 robot), key `C` (67). The end record repeats the last record except its time. After it come two bytes, `20 0a` (space, line feed); they are kept raw and not used. The filler tokens are kept raw too.

**Conversion to `bhlt.rc4`:** `local_ghost_from_web` re-encodes the file's own decimal texts with the local alphabet. Every decoded value parses back identical (name, time, splits, all 8,100 record fields; the end record's texts are carried unchanged). Only the filler, the key and the two trailing bytes differ; the original loader ignores all three. Re-printing the values with `str_for_num` instead would lose raw units (see above), so that is not done.

The launcher's "Add historical server #1 ghost" stores this conversion as `ghosts/shipped-server-1.rc4`. It is an offline copy, not a ranking. It is raced only if you choose "Race this ghost next"; the in-game server button stays blank.

## Local leaderboard and ghost library (native, not original)

Code: [src/game/Leaderboard.cpp](../src/game/Leaderboard.cpp), API in [src/game/Leaderboard.hpp](../src/game/Leaderboard.hpp).
The original kept only `bhlt.rc4` on the PC; rankings lived on the online server (`http://77.92.136.178/oyun_sunucu/c4_sfx_*.php`, `ana_menu.wdl:202`, `game_over.wdl:607–801`), which is gone. These files are native additions in `$XDG_DATA_HOME/citroen-c4-robot/`. They are written only when ghost saving is on (not in `--headless`, `--replay` or validation runs). All writes use fsync and atomic rename.

`leaderboard.txt`, one line per finished race:

```
C4ROBOT-LEADERBOARD<TAB>1
id  unix_seconds  time_q10  split1_q10,…,split9_q10  colour  ghost_mode  ghost_file|-  player  fnv1a32
```

- Fields are tab-separated. Times are raw Q10 game ticks (1/16 s × 1024), exactly as the game measured them.
- `colour` is `c4_texture_rengi` 0–9. `ghost_mode` is `hedef_ghost_car`: 0 no ghost, 1 local, 2 server.
- `player` follows the native identity rule (bytes 36–125, at most 128).
- The last field is the FNV-1a checksum of the line before it, in hex.
- Ids must increase. Any bad line, a missing final newline or another version makes the whole file "corrupted". It is then reported and left unchanged, and new races are not added until it is fixed.
- At most 10,000 races are kept; past that, the oldest race goes first, but never the best.

`ghosts/race-<id>.rc4`: the ghost of a race, in the original `bhlt.rc4` format. The 20 newest races and the best race keep their ghost; older ones are deleted and their `ghost_file` becomes `-`. Races over 4,998 samples are ranked without a library ghost.

`ghosts/import-<n>.rc4`: imported ghost files, stored byte-for-byte after validation (at most 50).

`bhlt.rc4.bak`: the previous `bhlt.rc4`, written when the launcher makes another ghost active.

Import, export and activation accept only files the original loader accepts. Files are copied byte-for-byte; an export is read back and must match exactly.

`ghosts/shipped-server-1.rc4`: the historical server #1 ghost, converted from your own `C4.wrs::twhlt.rc4` (see [Web ghost file](#web-ghost-file-whltrc4-twhltrc4)).

## `runtime.conf` (native, not original)

Reader/writer: [src/core/settings.cpp](../src/core/settings.cpp).
Path: `$XDG_CONFIG_HOME/citroen-c4-robot/runtime.conf`, else `~/.config/citroen-c4-robot/runtime.conf` (`config_path`, [src/core/runtime_conf.cpp](../src/core/runtime_conf.cpp)).

**Format.** One `key value` pair per line. The first line is the version; 0.1.5 writes `version 2`, 0.1.6 writes `version 3`. Folder and name values (`game_dir`, `renderer`, `ui_pack`, `world_texture_pack`, `material_override`) are quoted strings. `material_override` may repeat; every other key may appear once.

**Keys.**

| Group | Keys | Since |
|---|---|---|
| Display and renderer | `game_dir`, `renderer`, `width`, `height`, `fullscreen`, `vsync`, `frame_limit`, `rt_effects`, `backend_override` | version 1 |
| Graphics preset and base options | `quality`, `msaa`, `post_aa`, `ssao`, `shadows`, `pbr`, `internal_hdr`, `bloom`, `exposure_ev`, `tone_map` (`reinhard`, `aces`, `neutral`), `texture_filter`, `denoising` | version 1 |
| Original selectors | `source_atq`, `source_mtq`, `source_stq`, `source_cgm`, `source_shq`, `source_ano`, `source_bloom` | version 1 |
| Display, audio, language | `fullscreen_mode`, `refresh_rate`, `language`, `music_volume`, `effects_volume`, `frame_interpolation` | version 2 |
| Controls | `gamepad`, `gamepad_deadzone` (5–90), `vibration`, `bind_accelerate`, `bind_brake`, `bind_left`, `bind_right`, `bind_transform`, `bind_jump`, `bind_handbrake`, `bind_camera` | version 2 |
| Packs | `ui_pack`, `ui_pack_enabled`, `world_texture_pack`, `world_texture_pack_enabled` (`auto`, `off`, `on`) | version 2 |
| Packs | `ui_pack_mode` (`auto`, `off`, `on`) | version 3 |
| Enhanced options | `sharpen` (0–100), `dof`, `hud_layout` (`auto`, `centered`, `edges`), `taa`, `render_scale` (50–100), `motion_blur`, `soft_particles`, `particle_glow`, `particle_smoothing`, `vehicle_shadows`, `soft_shadows`, `enhanced_water`, `atmosphere`, `hdr_sky`, `fresnel_reflections`, `specular_aa`, `environment_reflections`, `rt_resolution_scale` (50, 75, 100), `rt_ray_budget` (1–8) | version 2 |

The full list is the `keys` table in `load_settings` ([src/core/settings.cpp](../src/core/settings.cpp)). Each Enhanced key has a command-line flag with the same name and dashes, for example `render_scale` ↔ `--render-scale`; the launcher test fails if one does not. Keys added in version 2 are written only when they differ from the default.

**Version rules (since 0.1.5).**

- A release that adds keys raises the version. Existing keys never change name, meaning or allowed values.
- A version 1 file loads and is upgraded on the next save. A version 1 file that contains a version 2 key is rejected, and so is a version 2 file that contains `ui_pack_mode`.
- A file with a higher version than the reader knows still loads. Its unknown keys are ignored and kept: each one stays exactly as written, from the key to the end of its line, and the next save writes it back with the higher version.
- Everything else stays an error, also in a higher-version file: bad values or duplicates of known keys, duplicate or valueless unknown keys, and unknown keys in a file of the reader's own or an older version.
- 0.1.4 and older read only version 1. When a newer release first saves over an older-version file, it keeps that file as `runtime.conf.v<version>.bak` (for example `runtime.conf.v1.bak`).
- Rolling back to 0.1.4 with `c4-updater` moves a version 2 file to `runtime.conf.v2.bak` and puts `runtime.conf.v1.bak` back. Without that backup, 0.1.4 starts with its defaults. Nothing is deleted.
- Switching back to 0.1.5 or newer (with `c4-updater`, or when its launcher starts) puts the newest `runtime.conf.v<N>.bak` back over a version 1 file. The version 1 file moves to `runtime.conf.v1.bak`.
- Limit: if 0.1.4's own updater reinstalls 0.1.5 and the 0.1.5 game saves before any 0.1.5 launcher has started, the version 2 backup is not brought back. It stays on disk.

Writes use a temporary file, fsync and rename.

**UI pack keys.**
- `ui_pack_mode` decides whether the Enhanced UI pack is used. `auto` means every preset except Original.
- `ui_pack` holds a custom pack folder. Empty selects the pack bundled with the release, if any.
- The `C4_UI_PACK` environment variable overrides both (`selected_ui_pack` in `settings.cpp`).
- `ui_pack_enabled` keeps its version 2 meaning for 0.1.5. 0.1.6 writes `ui_pack_enabled off` together with `ui_pack_mode off`.
- A file without `ui_pack_mode` (version 2, or a version 3 file saved by 0.1.5) reads as follows: `ui_pack_enabled off` → `off`; otherwise a set `ui_pack` → `on`; otherwise `auto`. `ui_pack_mode` is written whenever it is not `auto` or `ui_pack` is set.

**World texture pack keys.**
- `world_texture_pack` holds a custom folder with `manifest.json` in the UI pack format plus `"kind": "world"`.
- Each entry's `name` is the install-independent texture name: archive file name, `::member`, and any `#group=…#skin=…` suffix.
- `original_sha256` hashes the loaded upload texels.
- `restored` is a 32-bit TGA or PNG at `scale`× the upload size.
- `world_texture_pack_enabled auto` uses it for every preset except Original.
- `C4_WORLD_TEXTURE_PACK` replaces the folder only (`selected_world_texture_pack`).

**Bundled packs** (`bundled_pack_directory` in `settings.cpp`). An empty pack folder selects, for kind `ui` or `world`:
- `PREFIX/share/citroen-c4-robot/enhanced/<kind>` beside the game's `PREFIX/bin` (AppImage and installed prefixes);
- otherwise `ROOT/enhanced/<version>/<kind>` for an updater-managed `ROOT/versions/<version>/bin`.

The folder counts only when it contains `manifest.json`. Release packs store PNG images; the release build checks every pixel against the TGA it was made from.

Unset `source_atq`/`source_mtq` select tier 2 for Enhanced/Ultra and 0 otherwise. A saved value, including 0, is explicit and always wins.

Validation and developer options (for example `--headless`, `--self-test`, `--record`, `--replay`, `--source-frames` and the asset tools) are never saved (`--help`, "Validation and developer tools").
The Qt launcher keeps its own separate JSON settings ([README.md](../README.md), "Native runtime and explicit inspection").
