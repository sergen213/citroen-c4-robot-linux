# Citroën C4 Robot — native Linux recovery

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/X4J02COYWB)

A C++20 native Linux reconstruction project for a legally owned copy of Citroën C4 Robot, with a separate Qt6 launcher and signed versioned native updates. The target is original gameplay preservation, standalone OpenGL compatibility, and an optional separate Vulkan/RT remaster—not a Wine wrapper.

## What's new in 0.1.6

- **Enhanced packs included.** AI-restored menu and HUD art and world textures now come with the game. Turn each on or off on the launcher's Graphics page. Auto, the default, uses them with the Enhanced and Ultra presets and never with Original, which still draws exactly what 0.1.5 draws. See [Enhanced UI and world texture packs](#enhanced-ui-and-world-texture-packs-016).
- **Updating from 0.1.5 just works.** The in-app update installs 0.1.6 as usual; on its first start the 0.1.6 launcher downloads and checks the packs by itself.

All changes: [CHANGELOG.md](CHANGELOG.md).

## What's new in 0.1.5

- **In-game Settings menu** with 7 tabs, in Turkish and English, plus gamepad support. See [In-game Settings menu](#in-game-settings-menu-015) and [Gamepad](#gamepad-015).
- **Two looks.** Original (Classic) keeps the original image byte for byte. Enhanced and Ultra add optional effects, each with its own switch. See [Graphics presets](#graphics-presets-original-classic-enhanced-ultra-015) and [Enhanced graphics options](#enhanced-graphics-options-015).
- **Much faster.** At 3840×2160 the Original preset averages 691 FPS on OpenGL and 938 FPS on Vulkan (was 196 and 226). See [Performance](#performance-015).
- **Closer to the original.** Race start order, brightness ramp, back-face culling, leaves behind the sky, the original High shader settings and five menu screens now match the original. Handling matches the original game within measurement noise in every metric we could score ([docs/physics.md](docs/physics.md#handling-compared-with-the-original-015)).
- **Ghosts and records.** Offline leaderboard, ghost import/export and the historical server #1 ghost from your own files. See [Ghosts and records](#ghosts-leaderboard-and-the-historical-ghost-015).
- **Test tools.** Headless runs, a 22-step self-test, record/replay and JSON asset tools. See [Headless runs](#headless-runs-self-test-record-and-replay-015).
- **Safe rollback.** Going back to 0.1.4 keeps your settings. See [Settings file and rolling back](#settings-file-and-rolling-back-015).

Full CTest: 45 tests, 0 failed, 2 skipped ([log](work/verification/integration-ctest-005.log)). All changes: [CHANGELOG.md](CHANGELOG.md). Open items: [KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), "0.1.5".

## Earlier verification records

The paragraphs in this section are older verification records. They are kept as written.

**0.1.4 repair (previous release) — native0.1.4 UI restored, authored STQ3 shadows GPU-verified, car blob repaired:** [fidelity ledger](work/verification/original-ui-shadow-fidelity-001.json) records all73 original files matching reference paths/sizes/SHA-256, all13 archives/1913 members listed and all1287 BMP/TGA/DDS payloads decoded. The missing speed/gear root was Digital8 glyph indexing, not lost assets or texture-depth/keying damage. A host reboot wiped tmpfs `/tmp`: earlier `/tmp` evidence/helpers cited in these docs are gone; helpers were recovered byte-exact into `work/verification/tools-v014`, and ledger key `post_reboot_v014_final` roots new evidence at `work/verification/original-ui-shadow-fidelity-v014-final-001`. A hot-plug `SDL_OpenGamepad` failure in `src/platform/runtime.cpp` was fatal (exit1) and is now logged and skipped (uinput pad flapper: before exit1; after84 flaps/14 ignored/320/320 frames/exit0). The car blob `arac_golge` is repaired from source: original MDL UVs are scaled into the NPOT skin domain, and transparent instances draw after opaque and sky, farthest-first. Release binary SHA-256 `03c5fdac86de373cb3488fbd1a49388743e4747f9a856d48e05a219be5aa9df3` passes full Release **28/28 CTest15.90s** (load ~33); warnings remain. Release AMD RADV Ultra moving source640/CGM3 GL+Vulkan at STQ3 and STQ0 all exit0/640/640/Race, Vulkan validation0; STQ3 runs authored mode with0 supplemental raster shadow draws, and STQ3 versus STQ0 changes GL8.37%/Vulkan7.75% of pixels. On that release binary, a real-pointer Original UI flow (private Xvfb/llvmpipe,2560×1440, every2s held press first time) reaches Race HUD `0`/`N`, pause/resume and F1 help, then ends with ICCCM normal close (exit0, reaped,6522 source frames). 0.1.4 packaging comes next and needed refreshed license/source pins after the Oct15 host upgrade changed bundled curl, freetype2, libarchive, python, qt6-base and zstd; no package is claimed. `work/verification/test-signing-v014` is a regenerated TEST-ONLY identity. Production publisher/repository/trusted key (awaiting user input), Original High semantic-NULL/shader/GPU/numeric/pixel and full Goal gates remain open.

**POST-RESULT handoff note — outside the signed0.1.4 documentation snapshot (`frozen-docs.json`):** the0.1.4 package now exists and is verified (ledger `post_reboot_v014_final.package_v014`, output `work/verification/original-ui-shadow-fidelity-v014-001`, AppImage SHA-256 `e75eff8f787fa5aed24e037aa5557145c39de7ea9a5fe835f36f8070d7b2c3ad`). A scratch build was byte-identical for all8 artifacts. The Oct15 host-upgrade refresh added libarchive3.8.10 pins from authenticated sources and qt6-base/zstd provenance; OpenSSL and other unknown license terms remain fatal. Consumer PASS: 3 test-key signatures, frozen docs equal packaged docs, inventories equal, real FUSE-mounted Home Play (stale path replaced, native normal exit0, 150 frames, Menu, effective Ultra STQ3/CGM3), user config unchanged. Packaged GL/Vulkan STQ3/STQ0 hardware matrix all pass (640/640, Race, Vulkan validation0) with framebuffers byte-identical to the release-binary run. TEST-ONLY signing; production publisher repository/key still await user input.

**Authentic UI, not invented HD artwork:** launch pixel width **and height** choose the highest fitting original640×480/800×600/1024×768/1280×1024 tier. Its original fonts/cursor/source positions/canvas remain fixed through resize; only centered fit and pointer mapping change. Digital8 uses raw ASCII0 (`'0'` cell48, `'N'` cell78), not atlas-geometry-derived first32. Tier3 declares xscale1.25/yscale1.334f; source menu/HUD Q10 paths truncate yscale to raw1366, not every float quad. The single authored1024 panel artwork cannot gain fabricated detail. Neutral RPM fill raw3 quantizes to collapsed Frame0; held-Up source400..640 produces visible authentic orange/red arc/glow and speed101/gear3. Offline online-only text/score fields are source state, not permission to invent rankings.

**Shadow authority:** original UV1 DDS `sh_*.rc4` and trace-aligned car/robot blob/decal shadows are not entity-SHADOW sun cascades. Omitted STQ defaults to2 for requested Enhanced and3 for Ultra; both also infer omitted CGM3. Explicit0, Original/Custom and other source selectors remain authoritative. STQ>0 retains authored shadows and bypasses supplemental GL/Vulkan CSM work/casters; active0×0 is distinct from supported/requested High4×2048. Explicit STQ0 retains supplemental native CSM with logarithmic splits/full far coverage, bilinear four-fetch PCF and bounded bias, not recovered Original shadow numerics. Full Original/video/pixel equivalence remains open.

**Canonical MDL UV1 — GPU-verified; car blob repaired:** action-MATERIAL correction identifies15 `SourceShadow_Map` materials/exact nonwhite authored DDS inputs; its strict `mat_multi_avrupa`/`avrupa.MDL` missingUV1 failure exposed a second producer root. Original Acknex explicitly writes MDL UV1=`local_c×` each split vertex's ownUV0; recovered ordinary named MDL4/7/C4 skin gates establish local_c1 for this cohort. Canonical Animation/LegacyModels split-vertex production is implemented, not an invented UV fallback/named-terrain exception; authored bmesh UV1 is unchanged. The post-UV1 probe finds15 visible ShadowMap instances, every uv1==vertices, and15 exact-archive DDS. The car blob `arac_golge` then contributed0 px. Two source-backed causes: Acknex MDL loader `0x10061070` scales UVs into the NPOT skin domain (skin/nextpow2, min8, first skin via `10060e40`) while native sampled the whole padded texture; and `0x100552f0` draws opaque, sky, then transparent sorted farthest-first by squared camera distance (`0x10053480`, D3D_ENTSORT1; transparent test `0x1003d5e0`), while native drew scene order, so later ground overdrew the non-depth-writing blob. After the repair (`render_scene`, GL inspection, Vulkan scene, `source_blob_shadow_draw` regression; independent review's two P2 findings fixed), only-blob-hidden changes18266 px (was0), authentic0, lightmap swaps125831/439454; hardware GL/Vulkan frames show a soft blob under the car.346/3470 instances are transparent and every NPOT-skin model gets the original UV domain. Qualifications: skinless groups unscaled, stable tie order instead of MSVC qsort order, first skin per group for multi-group models; the Vulkan car still lacks the GL environment reflection (pre-existing).

**Historical0.1.3 renderer — bounded performance/distance/lighting/shadow evidence:** [Main receipt](work/verification/native-rendering-fixes-001.json) compares preserved explicit-CGM3 Release and repaired Ultra-base GL at actual2560×1377 (requested2560×1440/windowed/compositor-constrained), source1280/latest512 world samples: median work **57.2012285→17.7077035ms**, p95 **59.129044→18.739579ms**,3.2303× median ratio. Work includes driver waits/excludes swap+limiter: **not FPS, pure CPU/GPU time or scanout**. Main viewed lit world/fence bands/car shadow; four dictionaries equal old explicitCGM3 while8MSAA/SSAO32/PBR/HDR/High4×2048 remain enabled. Vulkan Enhanced-base retains convolved authored IBL9/SSAO/PBR/Low shadows/validation enabled/errors0 with viewed balloons/logos/reflective car/shadow; final moving RT1/source2048 exercises112,042,548 reflection queries/IBL9/errors0, not every effect transition/full RT quality. Three exact signed bundled source640 consumers complete exit0/target reached: GL Ultra inferredCGM3, Vulkan Enhanced inferredCGM3 and GL Original explicitall0, whose framebuffer bytes exactly match before. Release28/28 CTest **PASS16.81s/build+suite23.64s** retains warnings. Six real root-loader cases verify effective profiles/settings, not GPU inspection; strict unknown source inputs remain unwaived. Supplied [video](https://www.youtube.com/watch?v=c0OvTVBcpKw) confirms7s fence bands/130s detached airborne shadow, not known High or exact native parity. These timings/byte comparisons belong to0.1.3, not the changed0.1.4 UI/shadow policy.

**Package snapshot qualification:** [final0.1.3 receipt](work/verification/native-rendering-fixes-package-002.json) binds its fixed pre-result five-document SHA snapshot and native ELF. These later handoff-result edits are explicitly **unsigned/outside that signed snapshot**; no recursive repackaging to include this report. Historical0.1.2 remains immutable. Copied preferences are preserved/stale mount defaults migrated; actual user config/assets unchanged. Local fixture signatures/finite Menu/world consumers do not establish official publication, independent reproduction, clean-machine acceptance or full Goal.

**Historical corrected serial CLI — viewed colored scenes, effective presets restored:** fresh isolated XDG roots/no forced backend flags on AMD RX7900XTX,1280×720/source320. Actual Enhanced and Ultra complete exit0/validation0 with their exact effective preset and fallback0; Main viewed their corrected colored-world PNGs. Earlier black-world/Custom128 results are chronology. Main also viewed all nine immutable baseline PNGs: raster/reflections/shadows/GI/all and Enhanced/Ultra PBR off/on retain colored world/cloudy sky/car/HUD, with PBR car/balloons darker and black-ish compared with non-PBR. This is not perfect enhancement, fidelity, photorealism or IBL benchmarking, and does not supersede the current renderer cycle above. Original/high-source `{2,2,3,3,2,1,1}` advances past `Mtl_silindir` tangent to the strict sourceSkin NULL guard at `Mtl_tabela_8_9`; no full High acceptance or fake texture fallback.

## Documentation

- [Reverse engineering / evidence and provenance](docs/REVERSE_ENGINEERING.md)
- [Engine, installation and update architecture](docs/ENGINE_ARCHITECTURE.md)
- [Original function/address map](docs/FUNCTION_MAP.md)
- [Complete graphics roadmap](docs/GRAPHICS_ROADMAP.md)
- [Known issues and limitations](docs/KNOWN_ISSUES.md)
- [Milestone ledger and complete acceptance scope](docs/PROGRESS.md)
- [Building from source](BUILDING.md)
- [Changelog](CHANGELOG.md)
- [Original file formats](docs/file-formats.md)
- [Physics, timing and vehicle model](docs/physics.md)
- [Animation and the car-to-robot conversion](docs/animation.md)
- [Compatibility and tested environments](docs/compatibility.md)

Confidence labels: **CONFIRMED**, **HIGH CONFIDENCE**, **HYPOTHESIS**, **UNKNOWN**. Implementation, compilation, smoke tests and original behavioral parity are different claims.

## Prerequisites

For source builds: Linux, CMake≥3.24, C++20 compiler, pkg-config, SDL3≥3.2.0, OpenGL development files, Python≥3.11 for tools, Qt6≥6.4 Core/Widgets/OpenGL/Concurrent/Network, Vulkan development files/`glslc` (shaders target Vulkan1.3), OpenSSL, libarchive, libsndfile≥1.0.28 and FFmpeg `libavformat`/`libavcodec`/`libswscale` pkg-config modules. Vulkan/glslc are currently configure dependencies even for OpenGL; no-Vulkan runtime independence is a separate acceptance gate. Preserve an existing CMake generator. Real X11/Wayland contexts/device evidence differs from headless diagnostics.

Installer import uses a **trusted native ELF innoextract**, not Wine or the Windows installer process; original-directory import does not use an extractor. Static inventory additionally uses `file` and `objdump`; Ghidra/Java are analysis dependencies, not runtime game requirements. Install library development packages using your distribution's native package manager; no universal package names are assumed.

Measured workstation: CMake4.4.4, GCC16.2.1, SDL3.4.18, Qt6.12.0, Vulkan loader1.4.363 and RX7900XTX RADV device1.4.354. OpenGL pkg-config `1.2` is package metadata, **not** hardware maximum. Historical no-DISPLAY/WAYLAND_DISPLAY enumeration and LSFG warnings are not presentation proof. The first two metal-override attempts recorded three **foreign LSFG loader errors** under the wrong `*implicit*` environment filter; corrected isolated runs use `~implicit~,*LSFG*,*lsfg*`, not C++ warning suppression. Actual SDL display3 reports refresh164.9600067Hz, VSync off and mailbox present mode; these observations are **not achieved FPS, VRR or input latency**.

## Build and inspect

Run from the repository root. Production uses the authenticated minimal LGPL FFmpeg prefix, not the host's broad GPL codec build. If the completed prefix already exists, reuse its proof; do not repeat successful dependency setup.

Fresh dependency setup (Linux x86-64; gcc/make/nasm/binutils/GPG/Python≥3.11 required on the build host):

```bash
python3 packaging/build_ffmpeg.py \
  --prefix work/tools/ffmpeg-prefix --tools-dir work/tools
```

FFmpeg8.1.3 official [source](https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz), SHA-256 `7138d28c96d9d3e3af4ee3d8cad72741f8ffb40da90c1112235dea3ecd3178a3`, signature/key pins in `packaging/ffmpeg.lock.json`, publisher fingerprint `FCF986EA15E6E293A5644F10B4322F04D67658D8`. Builder authenticates in isolated GPG home, uses controlled generic x86-64 compiler flags, shared/PIC LGPL2.1+ only, no network/programs/GPL/nonfree/version3. WMV3/internal VC1, ASF/file and four avcodec/avformat/avutil/swscale libraries serve the source's silent menu video; original Ogg music is separate. Parent dependency build **succeeded** (bg118/artifact827); this is not native project/video/package/portability proof.

```bash
export C4_FFMPEG_PREFIX="$PWD/work/tools/ffmpeg-prefix"
export PKG_CONFIG_PATH="$C4_FFMPEG_PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release -DC4_VERSION=0.1.0 -DBUILD_TESTING=ON
cmake --build build --parallel 2
# Import user-owned originals below before asset-backed CTest/source checks.
./build/citroen-c4-robot --help
./build/citroen-c4-robot --diagnostics
./build/launcher/c4-launcher
```

Historical earlier parent evidence: Debug CTest7/7, separate packaging safety3/3, ASan+UBSan3/3 native behavior checks, Ghidra self-check, real original static assets on Wayland/AMD and forced X11/software GL, Qt offscreen widgets/config/localization and Vulkan diagnostics. Genuine signed native offline packages installed/updated/rolled back; the installed ELF executed native inspection frames. These are **not** current expanded-game tests, official online releases, full game/renderer parity or interactive GUI installation. [PROGRESS.md](docs/PROGRESS.md) records their scopes separately from subsequent source/native-game/OpenGL/Vulkan/RT work.

**Current C++ verification — inactive-download feature:** five Main builds exit0: GL-only4.72s, Release0.1.0 7.54s, Release0.1.1 7.53s, Debug5.20s and ASan7.03s; the existing ignored-attributes warning at integration134 remains, so this is not warning-clean. Full Debug **28/28 PASS61.48s/wall61.58s**, including updaterSafety28.54s inactive-download/cache-archive-absence/corrupt-candidate/changed-signed-metadata guards; Boundary and Background UI reviews CLEAR. Neither an ASan build nor Debug PASS is a new leak-clean claim. Historical music builds (Debug43.57s/Release0.1.0 31.05s/Release0.1.1 30.31s/GL-only41.60s/ASan43.48s), three Release consumers0.37/3.29/0.21s (total3.99s/wall4.29s) and Debug28/28 PASS60.73s/wall61.18s ([receipt](artifact://3252)) retain their scopes. Wrong `work/build-debug` failed before tests0.03s; older capability-root-fix28/28 PASS72.98s/post-cutover31.35s/GL-only window exit0 and CPU-only ASan25 PASS54.51s remain history, not full leak freedom. Minimal FFmpeg remains `avformat62.12.103`, `avcodec62.28.103`, `swscale9.5.103`, `avutil60.26.103`; build/test durations are not runtime benchmarks. No dependency/FFmpeg/D-Bus prefix rebuild is claimed.

**Earlier bounded native Game OpenGL: PASS at both requested30/165 caps**, wall19.630/19.638s on real Wayland/AMD. Both PPM/diagnostics captures report `requested_source_frames=completed_source_frames=source_frames=320`, `last_source_frame_index=319`, `target_reached=true`, `finite_stop_failure_reason=null` and finished input. Their `.game.source_state` objects are identical by JSON equality within `observed_player_camera_phase_rng_world_queue`, explicitly **not** complete hidden controller/UI/particle/actor-local state. They presented178/627 frames respectively; these are counts and requested caps, not attained-FPS benchmarks. Those runs ended in **COUNTDOWN**, not driving or race completion. Main viewed the actual640×480 derived PNG showing original track start/car/HUD/red countdown. With all seven source choices0, diagnostics report3,470 entities,2,189 sprites (36 WMB+2,153 leaves),0 omissions/unknown flags/unknown Euler and176 UI images. WMV decoded through FFmpeg and the SDL Dummy device reported8 voices; this does not prove audible output or listener behavior. The authored semantic fixture is not a physical Start mouse/fade test, and Original-base is effective **Custom** because of explicit flags—not an effective Original or pixel-parity claim.

**Earlier scripted native OpenGL Game: source1280 PASS/exit0, RACE and car movement observed.** Main's artifacts are `/tmp/c4-expanded-native-verify-dph_0ery/opengl-controller-motion/out.json` and `out.png`. JSON records requested/completed1280, final index1279, `target_reached=true`, no finite-stop failure and phase **RACE**. Raw `t_oyun_zaman=479232` is Q10=468 source-counter units; Main viewed the actual PNG displaying HUD **29.250**. The native car's raw position changed from the prior source320 `[28349726,-33124954,-55064]` to source1280 `[28886336,-20154788,238473]`: actual movement, not a validated full controller/physics trajectory or original comparison. D700/S780/D900/C960 source-key attempts do not prove actual jump/transformation; final `model_robot_ok=0`, `robot_percent=35321`. The941 presentations are not high-FPS/performance proof; no actual1280 wall duration or requested FPS was supplied. SDL Dummy device4 voices is not audible/listener proof. This separate trajectory does not extend the earlier source320 equality receipt or establish GL/Vulkan/original parity.

**Latest physical native UI/controller flow: exit0, no input script.** Main's `/tmp/c4-expanded-native-verify-dph_0ery/physical-ui-full-flow` contains37 screenshots, `final.json` and stdout/stderr with actual SDL key events. Main viewed01–36 **except35**, and now viewed `37-clean-exit.png`, showing the actual empty private Desktop after exit;35's No→main action is recorded but its photo remains unviewed, so not all37 photos have been viewed. At1280×960 on X11/llvmpipe,07 loading controls→08 cinematic fence→09 red car/HUD58.750/lap1/2;10–15 D conversion/autonomous robot motion, full robot, S airborne pose/jump continuation and D return to car;16–19 four C views (far rear/cockpit/low forward/normal rear);20 Up movement/needle;21–28 Escape pause, second Escape staying paused, actual mouse Resume, pause again and Restart No→pause/Yes→reset with HUD00:03.250/lap1/2.29–30 show original F1 help bitmap/Escape dismissal;31–32 confirmed main-menu return/tween;33's Exit click during tween did not trigger,34 stable Exit dialog,35 recorded No,36 Exit dialog again then actual Yes/exit0. Final root `source_frames=58476`, `rendered_frames=54045`, phase Menu, raw mouse mode2048, selected ghost0, audio voices0/errornull. The roughly30-minute reached source-RNG/physics run did not crash; it does not prove exact trajectories/RNG parity, all20 callbacks, ghost-trigger/replay behavior, full two-lap completion, fuel/turbo or high FPS. Dummy audio is not physical-listener proof;53 aliases caused no Unbound failure on reached paths, not all53-path coverage.

**Physical native graphics transaction/recreation/widescreen receipt: old binary, exit0, no input script.** Main viewed photos01–25 under `/tmp/c4-expanded-native-verify-dph_0ery/physical-native-graphics`, running0.1.0/all source compile options0 **before the FX/FBO/identity revisions**. Native Menu→Graphics profile controls were reached; Enhanced Apply failed with `Enhanced texture resolve framebuffer incomplete` and the transaction retained Original. Physical F5 changed menu window IDs2097217→2097222 and world IDs2097227→2097232 while preserving the source session. Display Apply changed1280×960→1920×1080 with **144 selected/applied**; file14's165 label describes a mislabeled attempt, not the actual selected rate, and no achieved FPS is established. Original source Settings/Color/Ghost/Start, world HUD and cloudy sky survived16:9; Up4s/C far-camera and F5 retained visible sky. Return Main→Exit Yes ended executable0 with7122 source frames, final Menu and audio errornull; Main viewed25's empty Desktop. This remains separate chronological evidence from the newer successful Enhanced Apply below.

Here144 is the selected/applied **FPS limit**, not165, a measured display refresh rate or achieved FPS.

**Actual Original ultrawide runtime — bounded software-display PASS:** Main viewed `/tmp/c4-expanded-native-verify-dph_0ery/native-original-ultrawide3440-runtime/out.png`, an actual3440×1440 colored Original world/cloudy sky/car/HUD capture. Native Release v1 executed the normal OpenGL runtime (not a GL-only compile-artifact proof) on private5120×2160 Xvfb with llvmpipe, without host input; executable exit0 and Xvfb shutdown in `finally`. SDL logical and drawable sizes were both3440×1440, limiter **165 requested**, VSync applied0, all seven source options0, source320/index319, sky eligibletrue, omissions0 and audio errornone. This accepts one bounded source ultrawide rendering case, not achieved165FPS, a physical monitor/hardware3440 or VRR trial, original UI/pixel parity, high-source-profile acceptance, an earned race finish or the full Goal.

**Current display receipts36/38/40 — bounded canonical Original/hardware and virtual-ultrawide observations:** Main viewed actual AMD RX7900XTX/Wayland OpenGL4.6 authored world/cloudy sky/car/HUD at framebuffer1920×1080 in36. Executable exit0/12.97s/940 presentations, all0-source320/index319/target reached,3,470 entities/omitted sprites0; requested **Original/effective Original**, all enhancements off/Original filtering, unlike the earlier explicitly overridden Custom race captures. Exactly `source_raw`, `source_vector_raw`, `source_array_raw`, `source_state` equal current validated Vulkan RT7 source320 and actual GL fallback source320 receipts. Cap144 is **requested**, swap interval0/SDL refresh164.9600067Hz—not attained144FPS/VRR/input-to-photon/scientific performance. Main38 exits0/12.84s/1,079 presentations but compositor-clamps requested3440×1440 to **actual2560×1377**; Main viewed its world/HUD, JSON source320/index319/target reached/3,470 entities/omissions0/requested Original/effective Original/cap240 requested/swap0/refresh164.9600067/VRR unknown. Main40 exits0/13.32s/319 presentations, logical/drawable/capture **true3440×1440** with all0-source Original/source320/index319/target reached/3,470 entities/omissions0 and Main-viewed authored world/HUD on **private Xvfb/X11 llvmpipe**, not physical AMD3440. Main asserted all four published source dictionaries for **both38 and40** exactly equal current validated RT7 and hardware1920 GL144 source320. This is limited equality, not full hidden-state/numeric/image parity; no attained240FPS or physical ultrawide/VRR/latency acceptance.

**Latest rebuilt hardware Original57 — bounded viewed source320 PASS, all four numerical dictionaries equal:** actual AMD OpenGL executable exit0/14.91s/797 presentations, all0-source320/index319/target reached,1280×720/3,470 entities/omissions0/requested Original/effective Original; Main viewed authored world/HUD. `source_input` and `source_texture_preparation` match the validated RT receipt. Main's proper published-game numerical comparison of `source_raw`, `source_vector_raw`, `source_array_raw`, `source_state` against actual25 validated Vulkan RT7 source320 is **TRUE for each dictionary**, with no behavior fields stripped or scope enlarged. Whole `game`/`scene` JSON still differs in render/audio/presentation/timing/profile diagnostics; this bounded four-dictionary equality is not whole-game/scene, complete hidden-state, pixel or Original numerical parity. Earlier actual four-dictionary receipts remain unchanged. Presentations/duration/requested cap are not scientific FPS, all-GPU coverage or Original High parity.

**Actual windowless single-clip PipeWire stream — device-stream PASS, not listener proof:** Main's stdout/stderr tool receipt records `SDL_AUDIODRIVER=pipewire --inspect-audio 'work/original/app/kaynak_snd.rc4::menu_buton1.wav' --audio-seconds 2 --audio-loop`, exit0, real PipeWire default **Ryzen HD Analog Stereo**,48000Hz stereo mix and **96256 callback-produced frames**. Decoded source:44100Hz mono,3573 frames/0.08102s, peak0.356262/RMS0.140892; sourceFrequency100, loop1, playing before Stop1/after0. This exclusive inspector does not allow diagnostics JSON; the evidence is stdout/stderr, not an invented JSON report. It establishes one original clip's default-device stream lifecycle, not heard/audible sound, monitor PCM, complete mixing/all53 voices, Original source-frequency timing parity, physical game-audio acceptance or audio-listener synchronization. Earlier Game SDL Dummy voice counts retain their non-listener scope; this separate clip does not turn every game voice into physical-device evidence.

**Latest actual original OGG PipeWire stream — device-stream PASS:** `motor_ses_alev.ogg` decodes44100Hz stereo,59,249 frames/1.34351s, peak0.889913/RMS0.241537. Actual Ryzen HD Analog Stereo output mixes48000Hz stereo and produces96,256 callback frames; playing before Stop1/after0, executable exit0. Together with the earlier WAV receipt above this proves bounded original-clip decoding/device-stream lifecycle, **not listener/heard sound, all-voice mixing, game synchronization or Original audio parity**.

**Current native music source and hardware-free OWN output:** source-owned Sound stop, initial Loading art entry **before** source waits, explicit shared music/`ses_sokak` street-handle stops on Menu, and quit `stopAll` restore source70/75/load100/`GA_MusicOk` boundaries without DSP changes. Main's shown SDL PipeWire client was routed only to a private owned sink/monitor, with no host hardware/microphone/global-default changes. A2s **native Menu output** WAV decodes96,000 float-stereo48kHz frames, peak−2.630120dB/RMS−17.025871dB, NaN/Inf0; not isolated menu-button clip proof; recorder001 still exits1. Entire12m `physical-music-flow.wav` decode exits0/2.61s:34,560,000 frames/channel, float stereo48kHz, RMS−15.601128dB, peak0dB/min−1/max+1 (**observed saturation**, not clipping-free), NaN/Inf/denormal0; recorder002 still exits1. These are owned native-output PCM observations, not successful recorder termination, heard sound, Original PCM/listener gain/interpolation/latency/tolerance parity or all-voice certification. Earlier source20662 audio used DUMMY, not hardware PCM.

**Current shown physical music flow — normal exit observed, UI/PCM scope separate:** Main viewed Menu→Color→NoGhost→Loading→Countdown→Pause→Restart No→Pause→Restart Yes→opaque source4:3 fade→new Countdown→Menu Return Yes→Home13→normal Exit confirmation14 EVET. Owned PID477668 PIDFD exit0.90515668s/native001 supervisor exit0, not killed. Final JSON: game Menu/sourceframes47875; audio requested/device-openTRUE, mode DEVICE/driverpipewire/device`c4-owned-sink`/errorNULL/71,980,032 frames/master100/playingFALSE/active_voices0. Playing observes logical voices, `listener_proof=not_observed`. The12m recording ended about10s **before** Menu Yes, so it cannot establish final Menu/Exit acoustic behavior or old-loop attribution; terminal logical0 voices is not listener proof.

**Ordinary Qt preferences/hour boundary:** first two actual Save/reopen retain nine JSON fields/Main-viewed controls/direct-service normal exit0; older detached desktop child status remains NULL. Hour003 was interrupted after26m23s before deadline, explicit hour=false/normal_exit=false/no08PNG, not retroactively passed. Reopened ordinary Qt004 private Display3 PID314457/service336366 completed the genuine unshortened3605s wait/supervisor exit0, startupOFF/backgroundTRUE/repo and keyEMPTY/no manual Check or UI input during wait. Main viewed `10-after-real-production-hour-reopened.png`: new versus baseline local “Updates are unconfigured” diagnostic, accepting one production background-hour gate only. Validated owned-window ICCCM WM_DELETE_WINDOW normal close yielded pidfd exit in0.142552662s and Qt004 supervisor exit0, not a kill. Precise callback timing/cadence/jitter, every-hour recurrence, signed network/download/notification/auto-install/full Qt/Updater/live publisher remain unproven; actual publisher owner/repository/production trust PEM absent, fixture key never production trust. No008 artifact acceptance.

**Corrected native Enhanced — viewed source320 and physical Apply→Original return PASS within bounds.** Main viewed `/tmp/c4-expanded-native-verify-dph_0ery/opengl-enhanced-complete-mips-source320/out.png`, showing the actual1280×960 world/cloudy sky on llvmpipe; the run exited0 at source320/index319. JSON `.graphics.resolved` reports actual MSAA4, FXAA, SSAO16 samples/radius16/bias0.025, low raster shadows2×1024, PBR, internal HDR, bloom0.08, ACES, anisotropic4 and0 fallbacks. This is resolved/enabled state plus a viewed scene, **not separately measured per-effect image parity, performance or RT acceptance**.

Main viewed every photo03–07 under `/tmp/c4-expanded-native-verify-dph_0ery/physical-native-enhanced-apply`:03 Requested Custom/Base Enhanced/OpenGL→04 **APPLIED** the values above;05 STATUS showed no Apply error, capability reason `none`, MSAA mask13 and anisotropy4. Actual physical input used **no input script**.06 requested Original→07 **APPLIED**, both headers Original, samples1, native filtering, every modern effect off and Reinhard tone mapping. Main also viewed08's Original Exit Yes dialog and09's actual empty Desktop; **the session completed cleanly, executable exit0**. Final diagnostics record Menu,1280×960 windowed, requested/effective Original, samples1, all modern effects off and audio errornull. `source_frames=0` means **Play was never started in this session**, not absence of UI frames or physical-event proof. It is separate from the earlier long-flow58476 and old graphics7122 source-frame receipts. Full profile/persistence/per-effect acceptance remains open.

**Historical normal-input fuel pickup/boost and race011 obstruction — superseded as the current earned-finish blocker.** Main read `work/verification/race-011/receipt.json`: completed6,770 frames/passedfalse, gate0 at3033/checkpoint1 and gate1 at4723/checkpoint2, both lap1; final checkpoint2/lap1, lap2_frame0/finish_frame0. Fuel gained310/consumed10, fuel_boost_verifiedtrue, pickup508/boost577/max starting boost2.3994140625. This attempt had no pose injection/floor-only shortcut/changed physics/fake connector and did not itself finish two laps or prove rendered route011 replay. Race004–012 bounded route failures remain chronology, not a current “no earned two laps” claim or proven topology cause. Main viewed the prior `/tmp/c4-expanded-native-verify-dph_0ery/renderedGLonly-earned-fuel-replay587` PNG: native GL-only source587/index586, RACE/fuel65/turbo1/gate0/audio errornull/9 logical voices; that separate fuel receipt is not Original fuel/turbo/physics parity, listener proof or an FPS benchmark.

**Actual earned normal-input TWO-LAP race — durable OpenGL and Vulkan exit0, both Results images viewed:** finite registered parent jobs bg2/bg3 used the same **15,223-line normal-input route**, with no donor pose/state writes or engine changes. Evidence roots are `/tmp/c4-expanded-native-verify-dph_0ery/earned-normal-two-lap-opengl-durable-source20662` and `/tmp/c4-expanded-native-verify-dph_0ery/earned-normal-two-lap-vulkan-durable-source20662`. Both completed20662 source ticks/index20661 in **Results**, `race_lap=2`, `game_over=1`, `checkpoint=0`, empty record error and all seven source options0. Both requested **Original**, but effective **Custom** reflects the recorded explicit backend/RT-off overrides; Original filtering/all enhancements off remain observed, not canonical Original profile-label acceptance. Main viewed both **YARIS TAMAMLANDI / 10:30.813** PNGs with Replay/Main Menu buttons and genuine authored world. Exact `source_raw`, `source_vector_raw`, `source_array_raw` and `source_state` dictionaries equal **GL == Vulkan == headless normal-navigation discovery final**;3,470 prepared entities=1,317 original+2,153 born, RNGcalls2,383. This limited equality is not unchanged-original numeric/hidden-scheduler/controller/UI/particle/actor-local or pixel parity; visible buttons do not prove callbacks or all physical buttons.

OpenGL AMD RX7900XTX recorded32,573 presentations/wall668.39s; Vulkan RADV NAVI31 recorded31,690/wall671.21s. The60 cap was **requested**, not achieved-FPS/scientific wall-performance proof. **Long Vulkan `validation_enabled=false`:** the callback flag was not forwarded after session loss; a zero error counter is **unobserved validation**, never a validation-enabled/validation-clean long-race claim. Older enabled-validation9/9 and54-case zero-error receipts remain valid only in their earlier pre-cutover scopes; no shader-algorithm change is claimed. The interrupted Bun promise attempt, absent output JSON and non-native-process evidence are not acceptance. Main's gameplay task is DONE14/23 for the earned scripted two-lap milestone, not whole-project completion; High-source shaders, Original bit parity, remaining UI/physical/audio and release gates remain open.

**Decoded WEB003 — navigation-only proof, not replay state.** Main actually read immutable `capture003`: decodedtrue,54,943 bytes/810 records, car507/robot303, authored `n.a.n.o`, ticks3481.546875/nine splits. Pure decode records0 updates/0 actor writes/0 collision queries against6,213 solids/3,521 floor/23 paths. Framing stops after the10-field Sentinel and ignores authentic `capture002` HEX`200a` trailer bytes (space+LF), not an EOF requirement. No donor pose/name/time/gate/fuel state was applied; raw-snapshot actor binding remains UNKNOWN. This narrows navigation/framing evidence only, not changed physics or earned two-lap completion.

**Earlier bounded physical receipt retained separately:** screenshots01–06 from the prior Xvfb/SDL/llvmpipe no-script session show main/settings, volume100→90 after a2.2s hold→100, main return and color-selection entry, with changing WMV frames. Its8-minute watchdog stop is historical, not the outcome of the latest complete UI/controller flow.

**Compiled sky publication; bounded visible GL/Vulkan sky now observed:** Main's unconditional `snapshot.sky = source_frame.sky` in `src/platform/runtime.cpp` (including null reset) is compiled. Main viewed the actual `/tmp/c4-expanded-native-verify-dph_0ery/source-sky-published-opengl/out.png` and `source-sky-published-vulkan/out.png`: original grey cloudy daylight is now visible, with original start car/HUD/geometry preserved. Both all0-source-profile runs exit0, complete exactly320 source ticks/index319 and prepare256×256 `kaynak_mtq0::sky_blue_a+6.tga`; stage/projection/draw-world/frame-eligible gates are alltrue, mask8590352. Their `.game.source_state` tuples are equal only within `observed_player_camera_phase_rng_world_queue`; Vulkan reports validation enabled/0 errors on AMD RX7900XTX. Earlier black/dark-blue photos and the omitted-snapshot/uncompiled publication gap are historical, not the current result. Flag0x10000 is **WIREFRAME, not NOSKY**. This bounded visible-sky receipt does not prove high-MTQ, ultrawide, motion, original pixel/lighting parity or final game completion.

**Current actual Vulkan native Game: source320 PASS/exit0 at both requested30/165 caps**, on real Wayland/AMD RX7900XTX/RADV after fix3B86. Both diagnostics report requested/completed/source_frames320, final index319, `target_reached=true`, no finite-stop failure, `validation_enabled=true` and0 validation errors; each `.game.source_state` equals both earlier GL30/165 captures within `observed_player_camera_phase_rng_world_queue`. This is actual **four-way limited-tuple PASS**, not complete hidden-state/original/pixel/controller/sky parity. Both load2,189 sprites with0 omissions, record3,390 world draws and the parent-reported UI48/2 mesh counts. Presentations100/279 are counts, not attained30/165fps; last GPU timings4,634,320/4,754,720ns are individual GPU samples, not CPU performance or aggregate benchmarks.

**Earlier strict five-mask native Vulkan/RT hardware receipt — PASS/exit0 after the HOST-barrier root fix.** Main's `/tmp/c4-expanded-native-verify-dph_0ery/vulkan-host-stage-closed-rt320` AMD RX7900XTX harness completes all0-source320/index319 for masks0/1/2/4/7, validation0/complete packet/exact requested=enabled mask and equal limited `.game.source_state` tuples. This older viewed receipt is retained separately from the latest nine-case immutable baseline below, not full hidden controller/UI/particle/actor-local state or Original pixels. Runtime capability mask7, cold-scene pipeline initialization and strict complete-opacity guards remain intact.

| Enabled mask | Actual GPU queries | Query frames | BLAS updates | TLAS updates | STANDARD denoise dispatches |
|---|---:|---:|---:|---:|---:|
| 0 — raster | 0 | 0 | 0 | 0 | 0 |
| 1 — reflections | 41,812,156 | 171 | 21,745 | 171 | 171 |
| 2 — shadows | 44,020,919 | 180 | 22,909 | 180 | 180 |
| 4 — GI | 42,797,040 | 175 | 22,270 | 175 | 175 |
| 7 — combined | 125,444,625 | 171 | 21,748 | 171 | 171 |

Raster0 records4,775 presentations and0 AS updates; these counts are **not achieved FPS**. Scene coverage is3,390 instances,317,225 unique source triangles and369,890 instanced triangles, including native sprites and excluding cube sky. Main converted and **actually viewed all five PNGs**: cloudy sky/car/HUD, reflection softening, vehicle/object shadow darkening, GI brightening and combined effects, without a black world. The harness records distinct framebuffer hashes. These are actual enabled GPU effects and bounded STANDARD probe visual differences, not complete feature quality, accepted temporal history, performance or original-pixel parity. HIGH/HQ execution is separately observed in the latest Ultra CLI receipt below; this earlier strict receipt does not establish it.

The HOST source-stage addition is compiled and hardware-verified; the latest whole-root builds above supersede its earlier target-only build qualification. `HOST_WRITE` requires source stage `HOST` even with `ALL_COMMANDS`. Earlier strict reflection FAIL1 VUID02815 and transformed-alpha/road/cold-init blockers remain counterevidence history.

**Latest immutable Release v1 strict nine-case hardware baseline — PASS/exit0:** `tests/test_vulkan_native.py --width 1280 --height 720 --frames 320 --require-validation --check-pbr-presets`, evidence `/tmp/c4-expanded-native-verify-dph_0ery/vulkan-wording-free-modern-source-preset320-r2`. All cases use all0 source selectors, complete320/index319 and3,470-entity packets, all nine validation0. Limited raw draw/source tuples are equal, **not hidden-state or Original pixel/numeric parity**.

| RT mask | Actual queries | Completed RT frames / STANDARD denoise |
|---|---:|---:|
| 0 | 0 | 0 /0 |
| 1 | 105,026,544 | 140 /140 |
| 2 | 111,797,965 | 149 /149 |
| 4 | 105,030,478 | 140 /140 |
| 7 | 299,300,028 | 133 /133 |

PBR preset cases deliberately **force RT0**: Enhanced world59.9% nonblack/49.4% color; Ultra59.8%/48.6%, about126,000 source-bright-world samples. This retained PBR consumer/path/draw/world-pixel threshold PASS is **not fidelity, photorealism, an IBL benchmark or Ultra RT performance acceptance**. Camera1280 previously failed only a description's `Hor+`/`Vert+` wording assertion; Main removed it without relabeling feature/source semantics. Explicit PBR-off preset pins were removed because they correctly yield Custom; substantive PBR tests remain. Main now **viewed all nine1280×720 baseline PNGs**: raster, reflections, shadows, GI, all, Enhanced PBR off/on and Ultra PBR off/on. Every image retains colored world/cloudy sky/car/HUD; PBR paths have darker black-ish car/balloons versus non-PBR. The earlier black-collapse root is corrected, not perfect enhancement or full quality acceptance.

**Latest corrected serial CLI Enhanced/Ultra — bounded execution and viewed colored worlds.** Fresh isolated XDG roots/no forced backend flags, AMD RX7900XTX1280×720, Vulkan source320/index319, target reached/no finite-stop failure, exit0/validation0. Exact effective presets/fallback0 now supersede earlier Custom128/black-world CLI failures; per-effect quality, temporal history and performance remain separate.

| Requested preset | Effective preset / fallback mask | Actual resolved modern settings | Actual RT / denoise |
|---|---|---|---|
| Enhanced | Enhanced /0 | MSAA4, FXAA, SSAO16, low shadows2×1024, PBR, internal HDR, bloom0.08, ACES, anisotropic4 | RT0; denoise off |
| Ultra | Ultra /0 | MSAA8, FXAA, SSAO32, high shadows4×2048, PBR, internal HDR, bloom0.08, ACES, anisotropic8 | RT requested/enabled7; HIGH denoise3 passes |

Main viewed both corrected serial CLI PNGs showing colored world/cloudy sky/car/HUD, and now separately all nine immutable baseline PNGs described above. Earlier `/tmp/c4-expanded-native-verify-dph_0ery/actual-cli-enhanced-native720` and `actual-cli-ultra-native720` black-world/Custom128 captures remain chronology; their Ultra47 query frames/141 HIGH three-pass dispatches prove bounded historical HQ execution, not temporal/reprojection/disocclusion correctness, high-quality pixels, performance or Original parity.

**PBR residual root corrected in the accepted immutable baseline:** earlier three source320 ablations identified the loss: PBR off restored colored road/rails while SSAO/shadows off did not. The correction replaces only selected SUN direct lighting, retaining SUN ambient/emissive/global ambient/non-SUN/authored cube/lightmap/operator/fog residuals and actual selected D3D diffuse/specular/power/FX tangent-SUN inputs. Corrected CLI viewed colors and the nine-case world-pixel guard now provide bounded post-fix evidence, not a claim of full PBR quality or Original lighting/pixel parity.

**Filtering/resource fallback corrected within the bounded baseline:** earlier128=`TextureFilteringUnavailable` came from compressed single-mip derived filtering; denoise fallback is256, not128. Modern-only derived RGBA8 preparation has corrected effective Enhanced/Ultra CLI fallback0 evidence; Original, RT LOD0 and authored mip chains remain unchanged. Removing transient menu reasons is not permission to clear flags without prepared-resource proof. New persistent-cache/upload behavior now has the separate bounded integrated hardware counters below, not inherited baseline or full resource/performance acceptance.

**Separate native Original/high-source CLI — strict guard reached, no completed profile.** High `{ATQ2,MTQ2,STQ3,CGM3,SHQ2,ANO1,Bloom1}` advances past `Mtl_silindir`/`halat.MDL` object8/TEXCOORD2 tangent to `Mtl_tabela_8_9` sourceSkin NULL/TextureRole STRICT guard. Recovered producer `0x10050570→0x1004f280→0x1002ead0→0x1002e7a0` is not D3DXComputeTangents; native request/lifecycle/roles built/source-unit checked ([contract](work/reports/ghidra/model-tangent-contract.json)), not Original `halat` VB/thread-FPU/bit parity or omitted constants/EVENT/full cache provenance. Natural OriginalHigh003 reached the full High tuple/CGM3 after **one observed Mid→High distance click**; `game.log`16016 `-nc`/all requested selectors/First1. Viewed world377.16/599.35 lap timer02:40.808/lap1/2 is not two laps/travel proof; earlier002 unsupported click/black counterevidence stays separate. Helper NormalFX lifetime/named-target binding/target draw/effective unbound sampling remain **UNPROVEN**; completed normalization with unsupported branches below is not native High PASS. Strict NULL/TextureRole guards stay; no fake texture/flat normal/entity fallback. GUI readiness is not High draw acceptance ([source contract](docs/ENGINE_ARCHITECTURE.md)).

**Original lifecycle — Root009 Race/wait observed, strict authentication failed:** [qualified outcome](work/verification/high-root009-main-qualified-outcome.json) records natural entry, full600s and independent genuine wait0; Main viewed actual Race frame324. Canonical DLL/SAME inode999512 failed strict identity: maps device(0,55) versus stat(0,92). Main-owned native corroboration/read-only investigation identifies Linux7.2.9/Btrfs proc-map superblock-device versus getattr-root anonymous-device behavior, not permission to waive the guard or certify Original DLL identity. `resumeRequested=true` is not callback-execution proof. Named Normal/effective NULL/compiled shader/numerical/pixel acceptance remains absent; source High/NULL/TextureRole guards unchanged. Root010/011 failures and later bounded Root13/14 evidence are qualified below; `map_files` remains EPERM/no new capability bridge. Historical Root6 interruption/Root7 independent614.450719s/wait0 retain separate lifecycle scope.

**Original Root010/011 qualification; Root14 full wait completed, shader acceptance open:** [Main's qualified outcomes](work/verification/high-root010-011-main-qualified-outcomes.json) retain Root010 wrong GDB HOME/isolation=false/genuine wait1/0.4516s before Windows/no frame/no600. Root011 supplied request-JSON SHA instead of fresh WHOLE-PNG SHA; unchanged driver rejected step1, observer308.089s `launcher_gui_deadline_stop`, requests[]/**NO Original launch**; genuine wrapper319.49972046s/return0 is not600s. Root012 corrected nine ordered PNG-SHA/request witnesses, not retrospective011 success. Root13 actual600/wrapper607.5130s had a noncanonical WORD assertion; synthetic helper self-check/static selector evidence is not game-sampler proof. Root14 used unchanged source tool/unchanged requested600 argv/GDB x64→32/read-only/no-cache/73 LWPs/HW-only/no target calls or memory/register writes. Start85235.710917556/end85846.991488783 gives **611.280571227s**, observer waitTRUE/return0; GDB quit/supervisor014 exit0 followed the wait, without early interruption. Main viewed Race/HUD at350.91s; only pre250 Ghost195.61s viewed, not pre260/290/300. All19 loaded spans authenticated against canonical DLL prefix5ede/Base0x410000;77 successful raw spans/7,148 bytes. Named/extended/D3D material114471360/236303632/114471632, SpecularTechnique236440308, public selector0 from pass28=0/effect5c=65535. Actual mtSkin1 name/descriptor index3/resource COM0 is verified, **semantic NULL certification FALSE**. Both VS/PS type0x0e remain **UNSUPPORTED evaluator recursion**, with no compiled token storage/active Normal/effective sampler/worker/numeric/pixel certificate. High/NULL/TextureRole guards unchanged; Root15 not run.

**Original normal-FX full normalization completed, binding acceptance still open:** Main's full normalized bg19 exits0 in644.31s, summary `EVIDENCE_WITH_UNSUPPORTED_BRANCHES`,108,289 selected draws. Main verified actual two-pass identity/hash attribution and authentic EOF; Normal named-target NULL join remains UNKNOWN, not proven target binding, draw/lifetime parity, a native NULL-guard waiver or Original High certificate. Earlier normalized1M-event prefix exit3/PARTIAL and synthetic self-check PASS21.38s are historical, not full-game proof. Old timeout-partial82.9GB stateblock/13.6GB draw parser outputs still lack accepted authentic EOF; verification of the new normalization does not retroactively accept them.

**Earlier integrated renderer — bounded Vulkan hardware/runtime/image PASS, full quality/performance open:** Modern/Lifecycle/Performance includes persistent cache/nonblocking uploads, native Vulkan MetalRoughness/convolved IBL, material-aware RT, selected-SUN shadow/history-cut and benchmark source. AMD1280×720/all0-source320 harness **9/9 PASS**, complete3,470 entities/validation0/equal limited raw draw/source tuples, not full hidden-state or Original parity. Raster retains SHA prefix `ab5eea…`, not a full digest. Selected-receiver queries/RT frames: reflections30,178,644/145, shadows106,533,768/142, GI102,777,654/137, combined225,464,259/132. Main viewed all nine PNGs: cloudy sky/colored world/car/HUD, different selected receivers, selected-SUN shadows retaining balloons. PBR remains darker and metal reflections grainy; this probe uses STANDARD. Separate **corrected isolated Vulkan Custom/PBR-on metal overrides** at source320 and1280 exit0/validation0; Main viewed both, with distinct car pixels for sheen and metallic. Earlier first-two attempts' three foreign LSFG loader errors under `*implicit*` remain chronology; correction is environment `~implicit~,*LSFG*,*lsfg*`, not C++ warning suppression.

Earlier reflection diagnostics accepted67,602,610/rejected41,180,477 (ratio0.621444), last741,638/6,481 (ratio0.991337), effective0.79307/configured0.8. Cache loaded/saved134,744 bytes/same pipelineCache;153 cached creates/0 uncached/0 handle mismatches;9 native IBL cubes; composition_upload_waits0;5,861 submitted/completed uploads,65 bounded backpressure/2 readiness waits, frame-copy counter25,939. GPU p50=0.08472ms/p95=12.90832ms includes all4,471 presentations/fast menu, not world FPS. **Actual truncated/wrong-key/bad-checksum cache runs** each complete source320/exit0/validation0: loads malformed/incompatible/malformed respectively, then saves valid in all three; Main viewed one corrupt-cache world PNG. All54 benchmark cases complete (52 Vulkan/2 GL), equal limited source tuples/0 validation errors,26 Vulkan missing-cold/26 loaded-warm; loaded cache is **not driver hit or speedup**. Generic wall times are uneven with concurrent other load; world-scoped scientific metrics remain unknown. Display3 refresh164.9600067Hz/VSync off/mailbox is observed, not FPS/VRR/input latency.

**Actual normal-input moving RT7 Off versus High:** both all0-source1024/index1023 runs complete exit0/validation0 in RACE, history epoch8, moved car crashed against an authored barrier, Driver camera; Main viewed both PNGs and their limited four-dictionary source tuples are equal. High records884,462,059 queries,199,315,410 accepted/173,602,378 rejected history and three-pass denoise; Off896,161,530 queries/0 history/no denoise. High is softer with **ghosting/blur**, not perfect temporal quality, object motion vectors or full reprojection/disocclusion/performance acceptance. `C` at600/900 supports only the observed **final epoch8**, not two independently proven consumed cuts.

Native modern materials remain **approximations, not recovered Original metal/NoApproximation/Original shader numerical parity**: reflectivity minimum0.35; assumed sRGB authored cube/Original transfer UNKNOWN; Vulkan64 Hammersley/8×8 irradiance/π/GGX32→1 six levels/RGBA8±1/255/face-clamped seams/analytic split-sum; RT first global cached environment, not per-hit BRDF/material lookup. **Historical pre-cutover GL Critical-readiness/authored-cube RGB correction is verified within bounds.** Canonical precision fallback/unrecovered Raster defaults formerly disabled all GL PBR despite Critical readiness; old Custom/PBR-on0/2,470,960 incomplete and matte-metal `fe47a6…` prefix remain history, not current readiness blockers. Separation retains diagnostics/UV/alpha/tangent/Texture/SUN; modernReflectivity affects authored-cube RGB residual only/immutable Original alpha/**no GL convolved IBL**. Four source320 GL exit0 processes complete3,470 entities/0 omissions/unknown flags/Euler, equal four limited raw dictionaries—not full hidden state. PBR-on matte424,806/`59d144…`, metal430,260/`ebd1e…`; off0/`fe47a6…`, identical full captures matching pre-fix disabled-PBR; prefixes not full digests. Main viewed all three unique photos: active opt-in response/max metal1/reflectivity1 strong authored-cube chrome/saturated roof, not ideal/convolved IBL. Pre-cutover float-framebuffer consumer passed exact Original color/alpha assertions unchanged after fixture-only27/28 correction; current Debug28/28 and bounded typed fallback receipts are recorded separately, not Original shader numeric/full-quality/High acceptance.

**Historical FLAC/Xau package failures — strict identity and bounded notice evidence retained:** earlier BSD-term2.80s/e2fsprogs/QtConcurrent/patchelf and both **FAIL4.55s FLAC SourceIdentity** attempts are chronology. [Primary FLAC identity receipt](work/reports/flac-source-identity.json) identifies missing authenticated exact binary archive/source inventory (`_binary_members` absent, cached `{}`), not unequal deployed bytes or wrong optimization flavor. Exact CachyOS flac1.5.0-1.2/x86_64_v3 archive and signed database authenticate signer `882DCFE48E2051D48E2562ABF3B607488DB35A47`, archive SHA256 `89942086589495f2f92411e640eb474afc15ac2c3a81c0237dd3e303fe775ed9`; extracted ELF/signed MTREE match deployed SHA prefix `0237d2…` (prefix only). Exact SourceArchive/whole recipe/BUILDINFO and17 FLAC materials restored missing-member evidence without weakening strict identity. Post-FLAC contracts PASS2.55s, Xau FAIL18.54s, bg26 contracts PASS13.70s and bg27 libarchive producer PASS1.92s retain their historical bounds. The latest44/45 LZ4 failure and static source closure are below; none establishes successful new packages, activation/rollback, clean Qt, reproducibility, public source provision, legal approval or publisher certification.

**Latest selected CPU-only ASan+UBSan subset:25 CTest PASS54.51s**, excluding X11/material GL/Qt GUI known leaks; **not a full leak-clean suite**. Earlier25 CPU PASS121.59s ([artifact2355](artifact://2355)) remains history. Historical leak-ON25/27 in145.23s failed material552bytes (256bytes in unresolved-module allocations reached through SDL/GL `pthread_once` and `SDL_CreateWindow` → `tests/test_material_shader.cpp:1691`, plus296bytes through fontconfig `FcInit`/Pango/GLib worker stacks), and launcher256bytes with unresolved-module frames/`pthread_once`/ASan pthread interception/libc worker thread and **no identified application caller** ([full stacks artifact2240](artifact://2240)). Both256-byte module owners remain unresolved; no Qt-cache attribution, third-party-only or all-native-ownership-resolved claim is supported. Separate bg320 **two GUI memory/UB checks leak-OFF PASS4.76s** covers only leak-disabled reached behavior, not leak freedom.

An earlier, separate Wayland Vulkan **world-inspection** run executed8frames/exit0 and emitted PPM/JSON on AMD RX7900XTX/RADV Mesa26.2.4 at320×240 (1226drawcalls,1220instances,329GPUtextures), but its harness **failed32 Vulkan validation errors**. The viewed isometric map is historical geometry evidence, not a game-camera/source-state match; this inspector deliberately omitted36 unknown sprites and1192 incomplete-material draws without executing the source bridge. Later pre-3B86 actual Game requested30/165 runs also failed at `Shared animation changed immutable vertex allocation`, without JSON. Both failure receipts remain chronology; the current post-3B86 bounded Vulkan Game captures above pass with0 validation errors, without retroactively validating the old inspector or establishing full world/gameplay parity.

## Import user-owned original assets

The supplied installer is confirmed Inno Setup data5.1.2, SHA-256:

```text
28aad6600d2eb7c7db2fe9dc7bc391ff28c20b6fed01813cbb41e75aeb009abc
```

A verified local extraction already exists at `work/original/app`; do not overwrite it. To reproduce independently, choose an output directory that **does not exist**, and a new report path. On this workstation the locally acquired native extractor is:

```bash
python3 tools/import_assets.py \
  --installer Citroen-C4-Robot_Win_TR_Installer.exe \
  --output work/original-reimport \
  --innoextract work/tools/innoextract-1.9-linux/bin/amd64/innoextract \
  --report work/reports/extraction-reimport.json
python3 tools/inventory.py \
  --root work/original-reimport \
  --output work/reports/inventory-reimport.json
```

On another machine use an independently trusted distribution/upstream innoextract and pass its path (or omit `--innoextract` to find it on PATH). The local tool is not an original supplied game component. Upstream signature/provenance and its HTTPS-key trust limitation are [documented](docs/REVERSE_ENGINEERING.md).

The installer importer checks PE/Inno identity, tests/lists/extracts the archive natively into private staging, rejects unsafe paths/symlinks/collisions, verifies the exact payload path set and sizes/checksums, and atomically commits only a verified **fresh** root. It never modifies or executes the installer. Existing roots, including empty directories, and existing report files are rejected. On failure retry with a new versioned destination; do not point repair at unrelated user directories.

The installer-imported root contains `app/` and `asset-manifest.json`; installer schema 1 is unchanged:

```text
schema_version: 1
installer_sha256, installer_size, inno_data_version, extractor_sha256
files: [{path, size, sha256}, ...]
```

Parent independently verified all73 payload files/330,464,346 bytes and unchanged original installer hash; `work/reports/import-verification.json` records this. Successful import validates bytes, **not** correctness of every model/animation/level/script decoder. Source install-directory selection is a final user requirement; current supported readers are documented separately from package import.

Raw original-directory import is **implemented; Python backend and bounded shown-Qt import/Repair exercised**, with no source/native-manifest prerequisite; full signed launcher lifecycle remains pending. Select the actual application directory (`work/original/app`) or its wrapper (`work/original`), without preparing managed assets first:

```bash
python3 tools/import_assets.py --directory "$PWD/work/original/app" --output /absolute/new-managed-assets --report /absolute/new-directory-import-report.json
```

Exactly one of `--directory SOURCE` or `--installer PATH` is required. `--output` must be fresh; `--report`, when supplied, must be fresh and outside source/output. Source and output must not overlap. Directory mode forbids `--innoextract`. It copies only the trusted catalog's 73 original payload files/330,464,346 bytes, leaving regular extras/saves and any existing native source manifest untouched and excluded. A bounded nofollow descriptor walk rejects symlinks, hardlinks, special files and path escapes; full source identity snapshots are compared before commit. Copy-time SHA-256 and staged exact-tree/hash validation precede atomic `renameat2(RENAME_NOREPLACE)` publication from a fresh private transaction.

The generated directory manifest has exactly three top-level fields, with exactly `kind` and `path` in `source`; `path` records the absolute lexical selected source (application directory or wrapper), and payload paths remain `app/`-prefixed:

```text
schema_version: 2
source: {kind: "directory", path: "/absolute/selected-source"}
files: [{path, size, sha256}, ...]
```

Directory schema 2 must never synthesize installer SHA-256/size, Inno or extractor provenance. `tools/original-assets.json` is trusted **metadata, not original assets**, with actual records corroborated by independent inventory/extraction/import-verification evidence. The importer loads it relative to its script; installation places it at `share/citroen-c4-robot/tools/original-assets.json`, and Qt embeds the same catalog at `:/assets/original-assets.json` for strict schema-2 validation.

The GUI original-directory selector uses fresh import → hash/tree validation → activation, never activating raw source in place. Actual Qt47 preserves the original73-file/3-directory/330,464,346-byte source through cancellation/import/Repair, strictly validates schema2 and activates a distinct fresh73-file Repair while preserving the prior complete tree. This bounded shown-widget result is **PARTIAL**, not full original-directory Goal/signed-runtime/update acceptance.

After importing the readonly original root, reconfigure the asset-backed test root and exercise tests (commands for the main verifier/user, not checks run by this docs slice):

```bash
cmake -S . -B build -DC4_ORIGINAL_ASSET_ROOT="$PWD/work/original/app"
ctest --test-dir build --output-on-failure
```

## Native runtime and explicit inspection

```bash
./build/citroen-c4-robot --game-dir work/original/app --renderer opengl
```

The expanded source defaults to **native GameRuntime**, actual imported world/source actions/UI/audio—not the old orthographic preview. Gameplay/OpenGL/Vulkan/RT parity is still awaiting integration evidence; default execution is not a completion claim. Add `--inspect` for an explicit non-game scene inspection. World/mesh/texture/animation/audio selectors also opt into inspection; `--input-script PATH` is native-game-only and conflicts with inspection/assets/capability-query selectors.

Current inspection arguments include `--width` (320–7680), `--height` (240–4320), `--fullscreen` / `--windowed`, `--vsync on|off`, `--frame-limit` (0–1000), finite `--frames`, `--capture` to a new PPM path (requires finite frames), and optional original `--mesh` / `--texture` paths relative to the selected game directory. An original asset preview is not level rendering or gameplay recovery.

Inspection controls: F11 fullscreen, V VSync, F5 runtime restart, Escape exit. These are new inspection controls, **not recovered original robot controls**. Runtime settings live in `$XDG_CONFIG_HOME/citroen-c4-robot/runtime.conf`, or `~/.config/citroen-c4-robot/runtime.conf` when the environment override is absent. Launcher configuration is separate.

For a confirmed original robot body and its script-selected grey texture:

```bash
./build/citroen-c4-robot --game-dir work/original/app --renderer opengl \
  --mesh 'kaynak_kap.rc4::c4_robot_kaporta.mdl' \
  --texture 'kaynak_atq0.rc4::R_skin_gri_256.dds'
```

This reads WRS3 members, MDL7 base geometry and DDS DXT1 image data. It does not run the recovered C-Script, morph skins, material shaders, animation or gameplay. Evidence: `work/reports/assets-evidence.json`; original scripts assign the grey robot skin rather than embedding it in the body model.

Headless decoder inspection commands actually exercised by the parent:

```bash
./build/src/assets/asset_inspector mesh \
  'work/original/app/kaynak_kap.rc4::c4_robot_kaporta.mdl'
./build/src/assets/asset_inspector image \
  'work/original/app/kaynak_atq0.rc4::R_skin_gri_256.dds'
./build/src/assets/asset_inspector mesh work/original/app/sh_cks.rc4
```

`work/reports/native-asset-smoke.json` records exit0:3,954 split MDL vertices/3,778 triangles, DDS256×256 RGBA, and20-vertex/12-triangle static bmesh geometry. Full bmesh material/secondary-UV/lightmap/level semantics remain open. The three native applications were identified as Linux x86-64 ELF binaries; this is not ARM64 or clean-machine portability evidence.

### In-game Settings menu (0.1.5)

Click the white **AYARLAR / Settings** button on the original settings screen or the pause screen. The menu has 7 tabs, in Turkish and English:

1. **Display:** window mode (windowed, borderless, exclusive), resolution, refresh rate (exclusive only), VSync, frame limit, motion smoothing.
2. **Graphics:** preset and every quality option. Changing one option turns the preset into Custom.
3. **Effects:** ray-tracing effects, denoising and the 7 original selectors. The original selectors apply on next start.
4. **Audio:** master volume (the same value as the original volume screen), music volume and effects volume.
5. **Controls:** rebind the 8 original keys, Original or WASD layout, restore original keys, gamepad on/off, dead zone, vibration.
6. **Interface:** menu language and Enhanced UI (Auto / Off / On; applies after restart).
7. **Status:** what the renderer actually runs and the last Apply error.

Display, Graphics and Effects need **Apply**. Audio, Controls and Interface change at once. After a display change you have 15 s to keep it; otherwise it goes back.
Settings are saved in `runtime.conf` version 2 ([docs/file-formats.md](docs/file-formats.md#runtimeconf-native-not-original)).

The window modes were checked in a private KWin session: windowed, borderless and exclusive Apply → Keep, the 15 s timeout and B to revert all passed (18 checks, `work/agent-pad/wm2/`). A real monitor was not used ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), "0.1.5").

### Gamepad (0.1.5)

Plug in an Xbox-style pad. Turn it on, set the dead zone and vibration on the Controls tab.

| In a race | Button |
|---|---|
| Accelerate / brake | RT / LT |
| Steer | Left stick or d-pad |
| Jump | A |
| Hand brake | B |
| Camera | X |
| Car ↔ robot | Y |
| Pause / resume | Start |
| Help | Back |

In menus: A selects, B goes back, the d-pad moves, LB/RB switch Settings tabs. Vibration follows the original crash camera shake.

Tested with a virtual Xbox 360 pad on a private display: 21 of 21 checks passed, including rumble on a crash (`work/agent-pad/flow3/`). Run the check yourself with `C4_UINPUT_TESTS=1 python3 tools/gamepad_uinput/pad_flow.py --runtime build/citroen-c4-robot --game-dir work/original/app` (about 7 minutes). No real controller was tested.

### Graphics presets: Original (Classic), Enhanced, Ultra (0.1.5)

Pick a preset with `--quality original|enhanced|ultra` or on the Graphics tab. Changing any single option turns the preset into Custom.

- **Original (Classic)** draws what the original game draws. None of the Enhanced options below are used. Before/after 4K captures of this preset stayed byte-identical through every 0.1.5 change, on OpenGL and Vulkan.
- **Enhanced** adds anti-aliasing, SSAO, PBR materials, internal HDR with bloom and the 0.1.5 options. It runs on OpenGL and Vulkan.
- **Ultra** is Enhanced plus Vulkan ray-traced reflections, shadows and indirect light. It needs a Vulkan GPU with ray queries.
- The original game's own 7 selectors (ATQ, MTQ, STQ, CGM, SHQ, ANO, Bloom) are on the Effects tab. They apply on the next start. Since 0.1.5 the original High settings (SHQ 1/2) load and race too.

| Base setting | Original | Enhanced | Ultra |
|---|---|---|---|
| Anti-aliasing | none | TAA on Vulkan; MSAA 4× + FXAA on OpenGL | TAA (Vulkan) |
| SSAO | off | 16 samples | 32 samples |
| Extra sun shadows | off | low (2 × 1024) | high (4 × 2048) |
| PBR materials, internal HDR, bloom | off | on | on |
| Tone map | — | neutral | neutral |
| Texture filter | original | anisotropic 4× | anisotropic 8× |
| Original texture tiers (ATQ/MTQ) | 0 | 2 | 2 |
| Ray tracing (Vulkan) | off | off | reflections, shadows, indirect light; 8 rays per pixel at 100 % |

### Enhanced graphics options (0.1.5)

Every option is its own switch and its own row in Settings. Original never uses them. A value you set yourself always wins over the preset.
Costs are measured at 3840×2160 on an RX 7900 XTX, Vulkan unless noted, often with other work running on the host. Small costs are within run-to-run noise.

| Setting | CLI flag | Original | Enhanced / Ultra | GPU cost | Evidence |
|---|---|---|---|---|---|
| Sharpening | `--sharpen 0..100` | 0 | 40 | about 0.11 ms | `work/agent-postdisplay/` |
| Depth of field | `--dof on\|off` | off | off | about 0.57 ms | `work/agent-postdisplay/` |
| Wide-screen HUD | `--hud-layout auto\|centered\|edges` | centered | edges | none | — |
| Temporal anti-aliasing (Vulkan) | `--taa on\|off` | off | on | TAA pass 0.34 ms; GPU time per frame 4.0 → 3.2 ms against MSAA+FXAA | `work/agent-postdisplay/perf/` |
| Render scale (Vulkan) | `--render-scale 50..100` | 100 | 100 | saves time: Enhanced GPU time 1.96 ms at 67 %, 1.57 ms at 50 % | `work/agent-postdisplay/fin/` |
| Motion blur (Vulkan) | `--motion-blur on\|off` | off | off | not measured | — |
| Soft particles | `--soft-particles on\|off` | off | on | under 0.1 ms; OpenGL about 0.56 ms | `work/build-agent-EnhancedEffects/` |
| Particle glow | `--particle-glow on\|off` | off | on | too small to measure | `work/build-agent-EnhancedEffects/` |
| Particle smoothing | `--particle-smoothing on\|off` | off | on | too small to measure | `work/build-agent-EnhancedEffects/` |
| Vehicle shadows | `--vehicle-shadows on\|off` | off | on | about 0.07 ms | `work/agent-enhancedlighting/` |
| Soft shadows | `--soft-shadows on\|off` | off | on | about 0.09 ms | `work/agent-enhancedlighting/` |
| Enhanced water | `--enhanced-water on\|off` | off | on | all three together about 0.007 ms | `work/agent-watersky/` |
| Atmosphere | `--atmosphere on\|off` | off | on | (see above) | `work/agent-watersky/` |
| HDR sky | `--hdr-sky on\|off` | off | on | (see above) | `work/agent-watersky/` |
| Fresnel reflections | `--fresnel-reflections on\|off` | off | on (needs PBR) | under 0.1 ms | `work/agent-enh/` |
| Specular anti-aliasing | `--specular-aa on\|off` | off | on (needs PBR) | under 0.1 ms | `work/agent-enh/` |
| Environment reflections | `--environment-reflections on\|off` | off | on (needs PBR) | too small to measure; +9.5 MB video memory, +0.7 s load | `work/agent-enh/` |
| RT resolution (Vulkan) | `--rt-resolution-scale 100\|75\|50` | — | 100 | saves time, see below | `work/verification/perf-002/PerfVK/r3/` |
| RT rays per pixel (Vulkan) | `--rt-ray-budget 1..8` | — | Ultra 8 | saves time, see below | `work/verification/perf-002/PerfVK/r3/` |
| Frame interpolation | `--frame-interpolation auto\|off\|on` | off | on | 0.15 ms per frame + 0.25 ms per tick | `work/build-agent-interp/integ/` |

All of these settings are saved in `runtime.conf` only when you change them. The sections below explain each group.

### Materials: Fresnel, specular anti-aliasing, environment reflections (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --fresnel-reflections on --specular-aa on --environment-reflections on
```

- `--fresnel-reflections on|off`: car paint, glass and mirrors keep the original reflection amount when you look at them straight on. At grazing angles they reflect more sky, like a clear coat. Ray-traced reflections follow the same rule, so the Ultra rear window is see-through again.
- `--specular-aa on|off`: sun highlights get rougher where the surface bumps within one pixel. Bumpy roads and paint stop sparkling.
- `--environment-reflections on|off`: shiny surfaces without their own reflection map add a soft sky reflection at their own roughness. "Shiny" means the original data gives the surface a highlight; surfaces without one, such as the start-grid barriers, stay as authored. OpenGL gets these sky reflections too.

The sky reflection maps behind these options are built at load: sharpest level 128 px or more, 256 samples per pixel for the blur levels, stored as 16-bit float. On OpenGL, car paint, glass and the bridge cables use them with Fresnel, like Vulkan. OpenGL blends the coat in sRGB and Vulkan in linear light, so OpenGL paint looks slightly darker.

All three need PBR. Their rows on the Effects tab ("Materials") are greyed out until PBR is on.

### Frame interpolation (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --frame-interpolation on
```

The game logic runs at 32 ticks per second. With interpolation on, each presented frame blends the camera and moving objects between the last two ticks. It never changes game state.
`auto` (the default) is off for the Original preset and on for Enhanced, Ultra and Custom. `off` shows each tick as it is. The same choice is the "Motion smoothing" row on the Display tab.
Details and measurements: [docs/physics.md](docs/physics.md#frame-interpolation-optional-015).

### Sharpening, depth of field and wide-screen HUD (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --sharpen 60 --dof on --hud-layout edges
```

- `--sharpen 0..100` — contrast-adaptive sharpening after anti-aliasing. Enhanced and Ultra use 40, Original and Custom use 0 (off). Costs about 0.11 ms per frame at 3840×2160 on Vulkan.
- `--dof on|off` — far-field depth of field: your car and the road ahead stay sharp, distant scenery softens. Off by default in every preset. About 0.57 ms at 3840×2160 on Vulkan.
- `--hud-layout auto|centered|edges` — on screens wider than 4:3 the original HUD sits in the middle 4:3 area. `edges` moves the timers to the top corners and the speedometer to the bottom-right corner of the window. `auto` keeps the original placement for the Original preset and uses `edges` otherwise. The world view is always widened (Hor+) without stretching.

All three are rows of the Effects tab ("Post & Display"). Sharpening and depth of field need **Apply**; the HUD layout changes at once. Both filters work on OpenGL and Vulkan.

### Temporal anti-aliasing, render scale and motion blur (Vulkan, 0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --render-scale 67 --motion-blur on
```

- `--taa on|off` — temporal anti-aliasing. Every object (cars, robot limbs, scenery) writes its own motion per pixel, so edges and thin cables stay smooth without smearing moving things. Enhanced and Ultra use it instead of MSAA/FXAA unless you set `--msaa`/`--post-aa` yourself. Original never jitters or writes motion.
- `--render-scale 50..100` — draws the 3D scene at that percentage of the window size and lets TAA rebuild the full image (100 = off). It works together with `--rt-resolution-scale`.
- `--motion-blur on|off` — blurs moving scenery along its motion; your own car stays sharp. Off by default.
- The same motion vectors also feed the ray-tracing denoiser, so moving cars keep their denoised history instead of flickering.
- OpenGL has no motion vectors: these rows are greyed out there with the reason.

Enhanced and Ultra now default to `--tone-map neutral`: every on-screen colour stays exactly as the original sepia grade shows it, and only highlights brighter than the screen can show are rolled off. `reinhard` and `aces` remain as filmic alternatives (they look cooler and greyer than the original).
The frame limiter now keeps an even frame cadence (fixed deadlines, sub-millisecond final wait), which suits variable-refresh displays; it still only limits drawing, never game timing.

### Particle effects (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --soft-particles on --particle-glow on --particle-smoothing on
```

- `--soft-particles on|off`: dust, smoke and spark sprites fade out where they touch the road, walls or the car, instead of cutting a hard line. Costs under 0.1 ms per frame on Vulkan and about 0.5 ms on OpenGL at 3840×2160 (OpenGL copies the depth buffer once per frame).
- `--particle-glow on|off`: the hot centres of sparks and nitro flames burn brighter in internal HDR, so bloom picks them up. Needs internal HDR. The cost is too small to measure.
- `--particle-smoothing on|off`: sprites move smoothly between the 32 Hz game ticks, together with Motion smoothing (Display tab). If Motion smoothing is off, this setting does nothing.

Enhanced and Ultra turn all three on. Original and Custom leave them off. All three work on OpenGL and Vulkan, are rows of the Effects tab ("Particles") and need **Apply**. They only change how the particles are drawn. The game's own particle logic, counts and randomness stay exactly as in the original.

### Vehicle and soft shadows (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --vehicle-shadows on --soft-shadows on
```

- `--vehicle-shadows on|off`: the car and the robot (and the ghost) cast a real sun shadow on the road, the kerbs and on themselves, for example the antenna on the roof. The world keeps its original shadow textures (STQ). One 2048×2048 sun map follows the car, so the shadow stays sharp at any speed. With ray-traced shadows on (Ultra), the ray tracer draws these shadows instead. With `--source-stq 0` the older full-world shadow cascades already include the car.
- `--soft-shadows on|off`: sun shadow edges stay sharp where the object touches the ground and widen with distance, like real sunlight under the game's cloudy sky (PCSS). Applies to the vehicle shadow and to the `--source-stq 0` cascades.

Enhanced and Ultra turn both on. Original and Custom leave them off. Both work on OpenGL and Vulkan, are rows of the Effects tab ("Lighting") and need **Apply**. On OpenGL the vehicle map uses the raster shadow size (1024 for Low, 2048 for High). Measured at 3840×2160 Vulkan Enhanced on an RX 7900 XTX with the host under load: vehicle shadows cost about 0.07 ms per frame (0.03 ms shadow pass), soft shadows about 0.09 ms more. With both off the frame is byte-identical to a build without them, and the Original preset never uses either.

### Ray-tracing resolution and ray budget (Vulkan, 0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality ultra --rt-resolution-scale 75 --rt-ray-budget 4
```

- `--rt-resolution-scale 100|75|50`: traces rays at that percent of the output resolution. Each frame samples a different point of every traced texel, and an edge-aware (joint-bilateral) pass upsamples the result into the denoiser. Default 100.
- `--rt-ray-budget 1..8`: rays per pixel, shared by the enabled effects. Shadows get half, reflections and indirect light a quarter each, and every enabled effect keeps at least one ray. With all three effects on, 3 is the effective minimum. Omitted: 8 in Ultra with all three effects (2 reflection, 4 shadow, 2 indirect), otherwise one ray per effect.

Ultra's defaults (100 %, 8 rays) are unchanged. Both options are rows in the Effects tab under "Ray tracing", need **Apply**, and are written to `runtime.conf` only when set. Measured at 3840×2160 Ultra on an RX 7900 XTX, with the host under load (load average 7–15):

| setting | FPS | RT trace ms |
|---|---|---|
| 100 %, 8 rays (Ultra default) | 13.1 | 50.0 |
| 75 %, 8 rays | 19.1 | 28.4 (+0.48 upsample) |
| 50 %, 8 rays | 27.6 | 13.0 (+0.45 upsample) |
| 100 %, 4 rays | 20.8 | 25.1 |
| 100 %, 2 → 3 rays | 21.6 | 23.9 |

Lower settings look noisier on glossy surfaces such as the car's rear window, with coarser grain at 50 %. Matte surfaces barely change.

### Water, atmosphere and HDR sky (0.1.5)

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --enhanced-water on --atmosphere on --hdr-sky on
```

- `--enhanced-water on|off` — the Bosphorus reflects the sky more at low viewing angles (Fresnel), ripples using its own original wave texture at two scales, and shows a sun glint. Rays that would hit the far shore fade to the water's own colour instead of the sky. With Vulkan RT reflections on (Ultra), the traced reflection replaces the sky estimate.
- `--atmosphere on|off` — distant hills, the city and the far bridge fade slightly toward the sky's own horizon colour (about 9 % at 100,000 units, 16 % at 200,000), thinner higher up. The colour is measured from the original sky texture when the level loads.
- `--hdr-sky on|off` — bright clouds in the original sky become real highlights for bloom and tone mapping. Needs internal HDR.

Enhanced and Ultra turn all three on; Original and Custom leave them off. All three are rows of the Effects tab ("Water & Sky"), need **Apply**, work on OpenGL and Vulkan, and are written to `runtime.conf` only when set. They use only the original textures: no new objects or colours. Together they cost about 0.007 ms of Vulkan raster time at 3840×2160 (1.912 → 1.919 ms, RX 7900 XTX, two interleaved runs each); average FPS did not change beyond run-to-run noise on either backend. Original output is byte-identical with or without this code.

### Enhanced UI and world texture packs (0.1.6)

Two AI-restored packs come with the game:

- **Enhanced UI:** 171 of the 182 menu and HUD images at 4× (GPT Image 2). Fonts and flat images stay original.
- **Enhanced world textures:** 34 car, robot, road, building and sign textures that stay low-resolution even at the original high tier.

Each has its own switch: Auto, Off or On.
- **Where:** the launcher's Graphics page, the in-game Interface tab (UI) and the Effects tab (world textures).
- **Auto (the default):** uses the pack with the Enhanced, Ultra and Custom presets and never with Original. Original keeps the original image byte for byte.
- **When:** changes apply on the next game start.
- **Missing files:** if the pack files are missing, the switch is greyed out and says why.

How the packs are applied:
- An image is replaced only when the SHA-256 of your own original image matches the pack's `manifest.json`. Otherwise the original is kept and a log line says why.
- Only the GPU texture changes: sizes, UVs, alpha, hit boxes and layout stay original.
- Your original game files are never shipped or changed.

Where the packs live:
- **AppImage:** `usr/share/citroen-c4-robot/enhanced/{ui,world}` inside the AppImage.
- **Updater-managed installs:** `<install root>/enhanced/<version>/`. The 0.1.6 launcher downloads them automatically, in the background, after an update from 0.1.5; you can play meanwhile with the original art. "Verify and repair Enhanced packs" on the Updates page checks every file against the signed release and downloads missing or damaged ones.

Custom packs:
- You can still build your own with `tools/ui_pack/` and `tools/world_pack/` (steps in the headers of `ui_pack.py` and `world_pack.py`).
- Choose the folder on the launcher's Game page, or set `ui_pack` / `world_texture_pack` in `runtime.conf`. A custom folder replaces the bundled pack.
- `C4_UI_PACK` and `C4_WORLD_TEXTURE_PACK` replace both.
- A pack folder holds `manifest.json` (world packs add `"kind": "world"`) and the restored images as PNG or TGA.

```bash
./build/citroen-c4-robot --game-dir work/original/app --quality enhanced --ui-pack /path/to/ui --world-texture-pack /path/to/world
./build/citroen-c4-robot --game-dir work/original/app --quality original --ui-pack-mode on   # restored UI with the Original renderer
```

Checked at 3840×2160 on OpenGL and Vulkan (RX 7900 XTX), with Vulkan validation at 0 errors. The bundled PNG packs draw exactly the same frames as the TGA packs they were made from ([report](work/pack-bundling/report.md)).

### High-resolution original textures and the Enhanced world texture pack (0.1.5)

The original game ships its own high-resolution texture tiers. Enhanced and Ultra use them by default (`source_atq 2`, `source_mtq 2`): car and robot paint, buildings and roads load at up to 4× the original release size. Original and Custom keep tier 0. A value you set yourself always wins, including 0. As in the original game, MTQ 2 also doubles the particle budget, so effect randomness changes. Driving does not.

The Enhanced world texture pack (above) adds AI-restored versions of textures that stay low-resolution even at tier 2.
Tier 2 itself costs about 4 % FPS at 4K on OpenGL and Vulkan and raises Vulkan texture uploads from 69.5 MB to 318.7 MB (`work/world-pack/evidence/`, EnhancedTexturePack report).

### Headless runs, self-test, record and replay (0.1.5)

These options are never saved to `runtime.conf`.

**Headless run.** No window, GPU or audio device. It needs something that tells it when to stop:

```bash
./build/citroen-c4-robot --game-dir work/original/app --headless \
  --input-script tests/source_backend_compare.input --source-frames 320
```

320 ticks take about 2 s. The game state matches a windowed run.

**Self-test.** 22 scripted checks on your own game files: loading, menus, countdown, driving, steering, braking, boost, transformation, collisions, checkpoints, a full two-lap race, camera, audio, HUD, restart, saving, ghost playback, frame-rate independence and shutdown.

```bash
./build/citroen-c4-robot --game-dir work/original/app --self-test /tmp/c4-self-test.json
```

- It runs headless with private temporary settings folders, so your own settings and ghost file are not touched.
- It writes a JSON report with measured values for each step. It never overwrites an existing file.
- Exit code 0 means every step passed. It takes about 3 minutes (170 s in the reference run).

**Validation and benchmark.** Each prints one JSON report on stdout (logs go to stderr) and exits 0 only when every measured check passes.

```bash
./build/citroen-c4-robot --game-dir work/original/app --validate-physics    # headless, about 2 minutes
./build/citroen-c4-robot --game-dir work/original/app --validate-animation  # headless, about 8 s
./build/citroen-c4-robot --game-dir work/original/app --validate-renderer --renderer vulkan
./build/citroen-c4-robot --game-dir work/original/app --benchmark --renderer opengl --width 1920 --height 1080
./build/citroen-c4-robot --game-dir work/original/app --soak /tmp/c4-soak.json
```

- `--validate-physics`: the car dropped 400 units lands on the real road with accelerating fall; full throttle into a real wall never passes through it; two identical runs end byte-identical; every body stays finite over the whole two-lap race.
- `--validate-animation`: every clip of every world model gives finite poses that stay inside the clip and move forward with the percentage; the robot's car→robot and robot→car clip order is checked in the running game.
- `--validate-renderer`: opens a normal window on the current display, plays to the race start and checks the backend, backend errors, Khronos validation counts (`C4_VULKAN_VALIDATION=1`) and that the final frame is not a flat colour. Without a display it fails and says so.
- `--benchmark`: plays the standard 640-tick script windowed with vsync off and no frame limit at your resolution, and reports average FPS, median/p95/p99 frame time and 1%/0.1% lows from every presented frame. For preset and backend matrices use `tools/benchmark_native.py`.
- `--soak FILE.json [--soak-restarts N] [--soak-menu-cycles N]`: headless restart soak (default 50 restarts and 20 Menu→Play round trips). It records memory, open files, threads and object/voice counts after every cycle and fails on growth.
- Sanitizer runs: build with `-fsanitize=address,undefined` and run with `ASAN_OPTIONS=detect_leaks=1:fast_unwind_on_malloc=0 LSAN_OPTIONS=suppressions=$PWD/tests/sanitizers/lsan.supp`. The suppression file documents the two Mesa driver leaks it hides.

**Record and replay.**

```bash
./build/citroen-c4-robot --game-dir work/original/app --record /tmp/run.input
./build/citroen-c4-robot --game-dir work/original/app --headless --replay /tmp/run.input
```

- `--record` needs a window. It writes the input for each tick to the file, and the final game state to `/tmp/run.input.state.json`.
- `--replay` exit codes: **0** the final state matches, **1** it differs (the first differing value is printed), **2** the `.state.json` file is missing.
- Menu clicks and menu keys are not recorded, only the game command they trigger (for example Play). The game prints what was dropped.
- A replay starts from your current ghost file. If the recorded session set a new best time, the replay reports a mismatch.

### Asset tools (0.1.5)

Each tool prints JSON to stdout and needs `--game-dir`:

| Option | What it prints |
|---|---|
| `--list-assets` | every archive member and loose file |
| `--validate-assets` | decodes everything; loaded / unsupported / malformed / missing counts and the SHA-256 manifest check; exit 1 on a problem |
| `--inspect-asset PATH` | one file or `archive::member` |
| `--dump-scene` | world entities and models |
| `--dump-materials` | world materials |
| `--dump-skeleton PATH` | a model's structure (original models have 0 bones) |
| `--dump-animations PATH` | a model's animation clips |

```bash
./build/citroen-c4-robot --game-dir work/original/app --validate-assets > validate.json
```

On the reference install: 1988 assets, 1947 loaded, 41 unsupported (no decoder), 0 malformed, 73 of 73 files match the manifest, about 2.8 s ([evidence](work/verification/asset-validate-015/validate-assets.json)).
"Unsupported" means the port has no decoder for that file, for example Windows executables. Details: [docs/file-formats.md](docs/file-formats.md#checking-your-own-files).

### Performance (0.1.5)

Measured at 3840×2160 on a Ryzen 9 9950X3D with an RX 7900 XTX (RADV), vsync off, no frame limit, median of 3 warm runs. Other work was running on the host (load average 4–15), so treat small differences as noise.

| Preset | Renderer | Avg FPS | 1 % low | Evidence |
|---|---|---|---|---|
| Original (Classic) | OpenGL | 691 (was 196) | 172 | [PerfGL report](work/verification/perf-002/PerfGL/report.md) |
| Original (Classic) | Vulkan | 938 (was 226) | 331 | [PerfVK report](work/verification/perf-002/PerfVK/report.md) |
| Enhanced | OpenGL | 271 | 119 | [PerfGL report](work/verification/perf-002/PerfGL/report.md) |
| Enhanced, MSAA + FXAA | Vulkan | 233 (was 122) | 195 | [PerfVK round 2](work/verification/perf-002/PerfVK/r2/report.md) |
| Enhanced, TAA (the new default) | Vulkan | not recorded; GPU time per frame 4.0 → 3.2 ms against MSAA + FXAA | not recorded | `work/agent-postdisplay/perf/` |
| Ultra, RT at 100 % (default) | Vulkan | 13 | 11–12 | [PerfVK round 3](work/verification/perf-002/PerfVK/r3/report.md) |
| Ultra, RT at 75 % | Vulkan | 19 | 17 | [PerfVK round 3](work/verification/perf-002/PerfVK/r3/report.md) |
| Ultra, RT at 50 % | Vulkan | 28 | 25 | [PerfVK round 3](work/verification/perf-002/PerfVK/r3/report.md) |

- The Original preset reaches the 240 FPS target on average with a wide margin. Its 1 % lows are the frames that also run a 32 Hz game tick (about 1.1 ms per tick, [evidence](work/verification/perf-002/PerfGL/tick/report.md)).
- Ultra is limited by ray tracing: 8 rays per pixel at native 4K. Lower `--rt-resolution-scale` or `--rt-ray-budget` for more speed; glossy surfaces then look grainier.
- These runs were made before the last Enhanced options landed. Each new option was measured on its own (see [Enhanced graphics options](#enhanced-graphics-options-015)).
- Measure your own machine with `--benchmark` or `tools/benchmark_native.py`.

### Ghosts, leaderboard and the historical ghost (0.1.5)

The original game kept only one ghost on your PC (`bhlt.rc4`). Its online rankings lived on a server that is gone. 0.1.5 adds an offline record book instead.

- **Leaderboard.** Every finished race is saved: time, date, checkpoint splits, player name, car colour and ghost choice.
- **Kept ghosts.** The ghosts of your 20 newest races and your best race are kept in the original `bhlt.rc4` format.
- **Launcher tab "Ghosts and records".** View the leaderboard. Export a ghost. Import a ghost file: it is checked first and never replaces your active ghost by itself. Pick which kept ghost the in-game "BİLGİSAYARIMDAKİ 1." slot races next; you confirm, and the old file is kept as `bhlt.rc4.bak`.
- **Historical server #1 ghost (opt-in).** "Add historical server #1 ghost…" converts the ghost inside your own `C4.wrs` (`twhlt.rc4`): player `n.a.n.o`, 03:37.597. It was the server's best when the game shipped. The conversion loses nothing. It is an offline copy, not a current ranking, and it is raced only if you pick it.

Ghost files are only ever copied byte for byte. Files are stored in `$XDG_DATA_HOME/citroen-c4-robot/` ([format](docs/file-formats.md#local-leaderboard-and-ghost-library-native-not-original)).
The confirm dialogs were tested by the launcher tests, not clicked through by a person.

### Launcher tabs

| Tab | What it does |
|---|---|
| Home | Play, version and status |
| Installation | import from the installer or a game folder, Repair, Validate assets, first-time setup guide |
| Graphics | renderer, preset and quality options, resolution presets, Enhanced UI and Enhanced world texture switches |
| Updates | signed updates, release notes, rollback, verify and repair Enhanced packs |
| Settings | launcher language (English/Turkish), locations, extra game launch arguments |
| Game | window mode, refresh rate, motion smoothing, game language, HUD layout, gamepad, dead zone, vibration, key layout, custom UI and world texture pack folders |
| Ghosts and records | leaderboard, ghost import/export, the ghost raced next, the historical server ghost |
| Logs | one `game-*.log` per launch (newest 20 kept) and `launcher.log` |

The Game tab reads and writes `runtime.conf` with the game's own code, so the launcher and the game never disagree about a setting.

### Settings file and rolling back (0.1.5)

The game stores its settings in `$XDG_CONFIG_HOME/citroen-c4-robot/runtime.conf` (usually `~/.config/citroen-c4-robot/runtime.conf`).

- 0.1.6 writes version 3, which adds `ui_pack_mode`. 0.1.5 reads it and keeps that key unchanged, so going back and forth between 0.1.5 and 0.1.6 loses nothing. In a version 2 file, `ui_pack_enabled off` stays off and a pack folder set in 0.1.5 stays on.
- 0.1.5 writes version 2. A version 1 file from 0.1.4 loads and is upgraded on the next save. The old file is kept as `runtime.conf.v1.bak`.
- A file written by a newer release still loads. Keys this release does not know are kept and written back unchanged.
- **Rolling back to 0.1.4** with "Rollback native version" in the launcher: your 0.1.5 settings move to `runtime.conf.v2.bak`, and `runtime.conf.v1.bak` comes back (or 0.1.4 starts with its defaults). Nothing is deleted. The 0.1.5 launcher then asks you to restart into the 0.1.4 launcher.
- **Going forward to 0.1.5 again** puts the 0.1.5 settings back.

Tested by `runtime-settings`, `updater-safety` and `launcher-smoke`. Format details: [docs/file-formats.md](docs/file-formats.md#runtimeconf-native-not-original).

### GPU source views and explicit runtime-upload diagnostics (source stage)

`gpu-image`, `gpu-overlay`, `gpu-cubemap` and `gpu-skin` report owned authored/default upload bytes and level ranges, not the CPU RGBA diagnostic or a final original GPU capture. Optional `GpuImageUploadOptions.runtime` adds explicit `GpuImageRuntimeContext{bitmap_flags, minimum_dimension, maximum_dimension, requested_mip_levels, automatic_transparency, palette_is_global}`; minimum defaults to the recovered8, automatic transparency to true and global-palette provenance to false, but **maximum must be positive and supplied by the caller's actual context**, never inferred from a filename or quality preset. General mutable original TEXLIMIT has no universal4096 ceiling. Direct DDS views retain all original bytes, including the header, in `texels`; only a changed derived upload moves that immutable original storage into `authored_dds`, without a second copy. `GpuImage.width/height` and `levels` describe physical native storage; optional runtime metadata keeps source/logical dimensions, nominal ceil-power-of-two dimensions **before caps**, written extent, authored/preserved/generated counts, filter literals and padding/postfilter knownness distinct. Actual loaded sprite dimensions, nominal UI sampling dimensions and capped physical dimensions are not interchangeable.

The landed `cold_gpu_image_context(actual_max_width, actual_max_height, verified_mipmap_support)` helper in `src/assets/GpuImage.cpp` rejects zero maxima and false/unknown mip support. It returns cold base flags0, minimum8, maximum `clamp(min(4096, actual_max_width, actual_max_height), 256, 4096)`, requested mip count0, automatic transparency true and global-palette provenance false. Callers must bind the witness to the actual **created** backend's verified mipmapped-texture support, not a version string or proposed capability. The source cold seed `0x1001` plus `TextureCaps` MIPMAP `0x4000`→engine bit `0x40` bridge is explicitly **[INFERENCE] native compatibility policy**, not an unchanged-original capture. The lower256 clamp can exceed smaller hardware maxima; physical allocation validation remains separate. This cold-only formula does not clamp general mutable TEXLIMIT contexts.

The corresponding inspector commands are `gpu-runtime-image`, `gpu-runtime-overlay`, `gpu-runtime-cubemap` and `gpu-runtime-skin`; all require `--max-dimension`, `--bitmap-flags` and `--requested-mips`. Integers accept decimal or `0x` hexadecimal; optional flags are `--minimum-dimension`, `--texture-depth` and `--alpha-depth` (defaults8/16/32), plus `--automatic-transparency 0|1` (default1). No global-palette CLI option is implemented. `gpu-runtime-skin` selects the first group's first embedded skin, without external/palette fallback. Example syntax below uses caller-supplied values, **not an invented original limit/flag capture**:

```bash
# Set ASSET_PATH, MAX_DIMENSION, BITMAP_FLAGS (e.g. your explicit 0x... word),
# and REQUESTED_MIPS for the diagnostic context being investigated.
./build/src/assets/asset_inspector gpu-runtime-image "$ASSET_PATH" \
  --max-dimension "$MAX_DIMENSION" --bitmap-flags "$BITMAP_FLAGS" \
  --requested-mips "$REQUESTED_MIPS"
```

`src/assets/GpuImageRuntime.cpp` implements NONE1 rectangle copy/NPOT padding, recursive packed-channel POT BOX5 mip generation and wrapped integrated-tent TRIANGLE4 for capped/full-rectangle resizing. Original D3DX9_30 DEFAULT selects recursive BOX5 from each preceding quantized level for POT physical level0; NPOT selects TRIANGLE|DITHER `0x80004`, deriving every lower level from the same fixed initial source with recovered ordered RGBA dither, including alpha. `src/assets/GpuImageBc.cpp/.hpp` implement BC1/2/3 normalized FLOAT4 decode/re-encode, weighted RGB and up-to-eight-iteration alpha endpoint solvers, original index maps and block-local Floyd–Steinberg diffusion. Available matching authored destination blocks seed partial-block writes. These are implemented codec/filter algorithms, not the former strict unported guards or a generic modern mip policy.

`work/reports/runtime-texture-layout.json`, `runtime-texture-filters.json` and `runtime-texture-dither.json` distinguish implemented math from unproved original output identity. Portable derivatives retain `implementation_precision_fallback=true`: original x87 control/spills, actual BC metric runtime state, per-asset HRESULTs and output pixels/blocks remain **unobserved**. Outside the original write rectangle, padding is also unobserved; native zero padding is an explicitly flagged approximation and may affect generated mips. Source DDS authored levels are not proof of final original GPU levels: encoded postfilter attempts ignore the original HRESULT and can partially replace mips.

Runtime `automatic_transparency` separates the engine's manual first-pixel key applied after upload over authored spans from the API's exact fixed opaque-black RGBA key applied before filtering; indexed P8 can use the API key even in automatic mode. Static palette producers `0x1002cf20`/`0x1002cf60` populate alphaFF on a nonnull RGB-triple palette path, not proof of the full actual runtime palette identity. These commands/model flags remain diagnostic context, not original first-use/GPU captures or exercised new checks; expanded parent verification remains pending.

### Expanded scene/animation/audio interfaces (source stage; new checks pending)

Explicit `--world 'kaynak_kap.rc4::bogazici.wmb'` selects **world inspection**, preserving original disk placements/resources, selected morph/import bindings and grouped material batches with new orthographic Z-up framing; this inspection does not execute C-Script/actions or reconstruct race-start/camera/controllers. With no inspection selectors, the source default is instead native GameRuntime as described above, not this frozen world view.

```bash
./build/src/assets/world_inspector \
  'work/original/app/kaynak_kap.rc4::bogazici.wmb' --records-only

# Explicit50% frozen original transformation pose, not controller timing:
./build/citroen-c4-robot --game-dir work/original/app --renderer opengl \
  --mesh 'kaynak_kap.rc4::c4_robot_kaporta.mdl' \
  --texture 'kaynak_atq0.rc4::R_skin_gri_256.dds' \
  --animation donus --percentage 50 --frames 3

# Explicitly nonaudible dummy device / finite decoder-mixer inspection:
SDL_AUDIODRIVER=dummy ./build/citroen-c4-robot \
  --inspect-audio 'work/original/app/kaynak_snd.rc4::motor_ses_alev.ogg' \
  --audio-seconds 1
```

Omitting `--percentage` for `donus` requests its recovered one-shot source clock, not a guessed generic clip rate; other clips need an explicit percentage until their timing is recovered. Sampling and source clock are not complete fixed-point VM/scheduler/state/collision parity. `--audio PATH --frames N` plays an actual finite renderer clip lifecycle; `--audio-loop` is explicit. `--inspect-audio` is windowless/exclusive and accepts duration0.1–60seconds (default1); dummy/PCM evidence is not physical listener/audio-sync proof.

`build/src/physics/c4-physics-query` accepts `WORLD --ground ENTITY`, `WORLD --vertex ENTITY ONE_BASED_VERTEX`, `WORLD --move ENTITY STEPS DX DY DZ`, or `WORLD FROMX FROMY FROMZ TOX TOY TOZ [me ENTITY]`. Choose indices from inspected original records: entity indices zero-based, source vertex indices one-based. Ground/move retain disk pose; only source `aracgovde` hull initialization applies, not race reset/controller simulation.

Independent Vulkan shares scene/image data, not OpenGL draw/device resources; `--renderer vulkan` and independent `--rt-reflections on|off`, `--rt-shadows on|off`, `--rt-gi on|off` now have actual bounded five-mask hardware validation/query/visual evidence above. Full-game effect-quality acceptance remains separate. OpenGL rejects nonzero RT requests. Unsupported effects must report explicit raster fallback/reason, never silently claim ray tracing. `--diagnostics-json` exclusively creates evidence outside the original game tree and records actual window/GPU/source/frame/draw information. Complete original-world/playback/audio/renderer/GUI/artifact acceptance remains pending; bounded RT execution is no longer blanket-unverified.

Observed **Original** source compile defaults are **all0**. The standalone `world_inspector` tool still defaults to all0 and additionally accepts `--source-high` (explicit prior High `{2,2,3,0,2,0,0}`, not observed default) or `--source-options ATQ,MTQ,STQ,CGM,SHQ,ANO,BLOOM` (raw decimal ranges2,2,3,3,2,1,1). Profile options are mutually exclusive/single-use; records-only output reports selected metadata without claiming assets were loaded. This standalone inspector does not infer source selection from modern quality; root-runtime `--world`/`--mesh` instead use the effective profile below.

The **root runtime** accepts seven independent `--source-atq`, `--source-mtq`, `--source-stq`, `--source-cgm`, `--source-shq`, `--source-ano` and `--source-bloom` integer options with those same ranges, not `--source-high`/`--source-options`. At GameSession world load and root-runtime `--world`/`--mesh` inspection load/skin resolution, `effective_source_profile` infers **omitted CGM3 for requested Enhanced/Ultra and omitted STQ2/3 respectively**. CGM3 gives source far280000 versus observed all0/CGM0's55000 and changes actual particle/RNG consumption; STQ>0 selects authored shadow resources and suppresses supplemental native CSM, without enabling SHQ2 or waiving its semantic-NULL guard. Requested Original/Custom and every explicit CGM/STQ, including0, are preserved; ATQ/MTQ/SHQ/ANO/Bloom stay unchanged. Explicit0 persists; omission stays omitted and inference is reevaluated at the next load. Already-prepared worlds retain their loaded profile. A changed effective source choice requires restart, not in-place mutation. `--quality original` resets modern overrides/RT, **not** saved selectors; pass every zero explicitly for observed Original source selection. Compare renderer-only dictionaries only under the same effective source profile.

Modern graphics Apply preserves the currently loaded source world: changing the preset alone applies rendering now and its omitted-CGM/STQ defaults only on the next GameSession. Explicit source-selector changes that would select a different loaded profile are rejected until restart; `source_compile_options` diagnostics report the actual loaded profile, not raw omitted defaults.

The following finite **full-world inspection** recipes use identical static bounds-based framing, not original/native gameplay camera poses. They are current-source command contracts, not exercised current-build results:

```bash
./build/citroen-c4-robot --game-dir work/original/app \
  --world 'kaynak_kap.rc4::bogazici.wmb' --quality original --renderer opengl \
  --source-atq 0 --source-mtq 0 --source-stq 0 --source-cgm 0 \
  --source-shq 0 --source-ano 0 --source-bloom 0 \
  --width 640 --height 480 --windowed --vsync off --frame-limit 0 --frames 4 \
  --capture work/reports/native-material-world-all0-opengl.ppm \
  --diagnostics-json work/reports/native-material-world-all0-opengl.json

./build/citroen-c4-robot --game-dir work/original/app \
  --world 'kaynak_kap.rc4::bogazici.wmb' --quality original --renderer vulkan \
  --source-atq 0 --source-mtq 0 --source-stq 0 --source-cgm 0 \
  --source-shq 0 --source-ano 0 --source-bloom 0 \
  --width 640 --height 480 --windowed --vsync off --frame-limit 0 --frames 4 \
  --capture work/reports/native-material-world-all0-vulkan.ppm \
  --diagnostics-json work/reports/native-material-world-all0-vulkan.json
```

Outputs must be fresh and outside the original tree; PPM/JSON creation is exclusive. A separate SHQ2/STQ2/MTQ2 source probe substitutes `--source-atq 0 --source-mtq 2 --source-stq 2 --source-cgm 0 --source-shq 2 --source-ano 0 --source-bloom 0` and uses distinct output names; this `{0,2,2,0,2,0,0}` is **not** prior High `{2,2,3,0,2,0,0}`. Inspection does not execute water/action timing. Default native gameplay starts in the menu: four presented frames are not four source ticks or automatic world entry, and equal presentation limits do not freeze matching32Hz wall-clock source/camera snapshots across backends. The frozen inspection pair remains distinct from the finite native-game recipe below. These commands save runtime settings if run; they are not read-only observation.

### Matched finite native-game source capture (four-way GL/Vulkan limited-tuple PASS)

`--source-frames N` accepts decimal **1..10000000 completed native32Hz source ticks**, not a presentation count or a final index: `N=320` means completed count320 and last processed index319. It is invocation-only, defaults to0 (no source target), is not saved, and is rejected as a runtime-config key. Repeated valid occurrences use the last value. Native-game-only validation rejects `--inspect`, headless `--diagnostics`, `--graphics-capabilities` and world/mesh/texture/animation/audio inspection selectors regardless of argument order; `--input-script` and `--diagnostics-json` are accepted.

`--frames N` still counts successful presentations. With a source target it is an optional positive safety budget, **not** the target; omitting it leaves its default0 and allows target completion. An insufficient budget fails rather than capturing an earlier state as the target. `--capture` requires finite `--frames` or `--source-frames`. Source updates use the real elapsed-time scheduler and actual native Program/controller/UI paths; on the final source tick the runtime freezes an immutable render packet for successful final presentation, including presentation retries. There is no phase, snapshot, player-position, clock or checkpoint injection.

The checked-in, legally authored [`tests/source_backend_compare.input`](tests/source_backend_compare.input) is exactly:

```text
0 Play 1
0 Up 1
192 C 1
193 C 0
288 Up 0
```

This is a semantic native Program/controller driver, not evidence of physical UI clicks, menu fades or unchanged-original gameplay equality.

From the repository root, the standard Bash loop below expresses four distinct runs: OpenGL Original-base at requested30/165fps and Vulkan Original-base at requested30/165fps. It uses the same assets, absolute fixture path, all seven source zeros,640×480/windowed/VSync-off, and a **fresh isolated `XDG_CONFIG_HOME` for each run**. The fresh temporary output root is outside the original tree; PPM/JSON paths are distinct and created exclusively. These are **verification recipes**: Main's actual GL30/165 and later post-3B86 Vulkan30/165 captures completed source320 and matched the limited observed tuple by JSON equality. Historical pre-fix failures remain recorded above. Full hidden-state/original/pixel parity and measured FPS remain unestablished; `--frame-limit` is a request, not a measurement.

```bash
run_root="$(mktemp -d /tmp/c4-native-source-compare.XXXXXXXX)" || exit 1
fixture="$PWD/tests/source_backend_compare.input"
for backend in opengl vulkan; do
  for fps in 30 165; do
    label="${backend}-original-base-${fps}"
    mkdir "$run_root/$label-config" || exit 1
    XDG_CONFIG_HOME="$run_root/$label-config" ./build/citroen-c4-robot \
      --game-dir "$PWD/work/original/app" --quality original --renderer "$backend" \
      --rt-reflections off --rt-shadows off --rt-gi off \
      --source-atq 0 --source-mtq 0 --source-stq 0 --source-cgm 0 \
      --source-shq 0 --source-ano 0 --source-bloom 0 \
      --width 640 --height 480 --windowed --vsync off --frame-limit "$fps" \
      --source-frames 320 --input-script "$fixture" \
      --capture "$run_root/$label.ppm" \
      --diagnostics-json "$run_root/$label.json" || exit 1
  done
done
```

No `--world` or `--frames` is used: these runs execute native gameplay, not inspection. A deliberately large positive `--frames` may be added as a safety budget, but does not guarantee target completion. Explicit renderer/RT overrides make **both** OpenGL and Vulkan recipes retain requested preset Original while reporting effective **Custom**; “Original-base” describes the selected base/settings, not an effective Original label. The actual root RT options are the three shown above; there is no `--rt-effects` option. Source all0 selectors persist independently of modern quality, which is why every zero is explicit even with `--quality original`.

Optional Vulkan Enhanced-base at requested165fps, in the same shell with the fresh `run_root` and absolute `fixture` above:

```bash
mkdir "$run_root/vulkan-enhanced-base-165-config" || exit 1
XDG_CONFIG_HOME="$run_root/vulkan-enhanced-base-165-config" ./build/citroen-c4-robot \
  --game-dir "$PWD/work/original/app" --quality enhanced --renderer vulkan \
  --rt-reflections off --rt-shadows off --rt-gi off \
  --source-atq 0 --source-mtq 0 --source-stq 0 --source-cgm 0 \
  --source-shq 0 --source-ano 0 --source-bloom 0 \
  --width 640 --height 480 --windowed --vsync off --frame-limit 165 \
  --source-frames 320 --input-script "$fixture" \
  --capture "$run_root/vulkan-enhanced-base-165.ppm" \
  --diagnostics-json "$run_root/vulkan-enhanced-base-165.json"
```

This changes only the modern quality base to Enhanced, not SourceOpts, the fixture or source target; RT remains off and is not required. The explicit overrides again retain requested Enhanced with effective Custom. It is not a measured-performance or verified effect-equivalence claim.

**Parent acceptance requirements for the source320 comparison recipe:** require exit0 and top-level JSON `requested_source_frames=320`, `completed_source_frames=320`, `source_frames=320`, `last_source_frame_index=319`, `target_reached=true`, and `finite_stop_failure_reason=null`; Main's actual GL30/165 and post-3B86 Vulkan30/165 captures satisfied these fields. `target_reached` becomes true **only after successful final presentation**; a completed count alone is insufficient. The index is null when no ticks completed. A source/window quit, insufficient presentation budget or quit before final presentation exits nonzero, omits the claimed target capture and reports respectively `source_quit_before_source_target`, `window_quit_before_source_target`, `present_budget_before_source_target` or `quit_before_final_source_presentation`. Exceptions need not produce diagnostic JSON.

Then compare `.game.source_state`: `schema_version=1`, `coverage="observed_player_camera_phase_rng_world_queue"`, `equivalence_scope="not_complete_hidden_controller_ui_particle_actor_local_state"`, count/index, phase/request/freeze, RNGstate/calls, player/camera-target raw positions/angles, live primary/bloom views, retained draw view (**before UI2**, not interchangeable), all0 profile and ordered world queue. Main observed four-way JSON equality across earlier GL30/165 and Vulkan30/165 source320 captures. Companion `.game.source_raw`, `.game.source_vector_raw`, `.game.source_array_raw` remain; no new hash/digest/canonical serializer claimed. New earned source20662 Results compares all four dictionaries GL==Vulkan==headless normal-navigation final. Neither bounded equality proves full hidden controller/UI/particle/actor-local state, physical UI, pixels or unchanged-original gameplay equality. Historical Debug28/28, fixture27/28 and initial7/7 have distinct pre-cutover scopes, not current RT/all-UI/full-memory-safety/release acceptance.

New quality CLI source: `--quality original|enhanced|ultra|custom`, `--msaa 1|2|4|8`, `--post-aa off|fxaa`, `--ssao on|off`, `--shadows off|low|high`, `--pbr on|off`, `--internal-hdr on|off`, `--bloom on|off`, `--exposure-ev [-10,10]`, `--tone-map reinhard|aces`, `--texture-filter original|trilinear|anisotropic`, `--denoising off|standard|high`. Bundles: Original OpenGL/RT0; Enhanced Vulkan/RT0; Ultra Vulkan/RT7/high denoise. Explicit overrides yield effective Custom, retaining requested base; backend/effect/quality fallback is reported, not falsely Ultra. `--quality` clears old overrides; invocation flags win regardless order.

**Typed native default-availability fallback — actual bounded Main acceptance:** four all0-source320 implicit Enhanced/Ultra cases across GL-only and full builds with a missing Vulkan driver all exit0, target reached/index319. Requested **Vulkan is preserved**, actual backend is **AMD OpenGL4.6**, effective profile **Custom**, with nonempty `backend_fallback_reason`, PBRtrue/nonzero draw counts67,872/41,208/135,744/82,416, MSAA4/8, RT off/denoise off and Vulkan diagnostics NULL. All four limited source dictionaries are exactly equal across cases. Main viewed the unique Enhanced/full-build/missing-driver and Ultra/GL-only PNGs: actual world/car/authored sky/HUD. This proves exercised default availability fallback, not whole CPU/hardware/driver/GUI capability coverage, effect quality or current physical GUI activation. Explicit `--renderer vulkan` remains an intentional hard rejection when unavailable, never silent fallback. Only defined availability failures may fallback; source-model guards, ordinary unexpected/source errors, Vulkan validation/unknown failures/host OOM and zero-Texture invariant remain failures.

`source_raw`, `source_vector_raw`, `source_array_raw` and `source_state` define that limited equality; SourceAlpha and reference files are unchanged.

**Actual missing/malformed-SPIR-V consumer guards — exercised, no availability fallback:** corrected owned-validation-prefix jobs22/23 both exit1 in1.61s with working Vulkan and requested/included KHR validation. Implicit Enhanced with missing `raster.frag.spv` fails `Cannot load Vulkan shader` at its deployed shader path; the55-byte malformed fragment fails `Invalid SPIR-V shader`. Neither falls back to GL: ordinary shader/resource errors stay fatal. Earlier0.58/0.59s attempts with Main's wrong reconstructed `VK_LAYER_PATH` failed before shader consumption; retain them as strict-validation counterevidence, not shader-guard proof. Job24 exits1 before initialization on `--rt-denoising: unknown option`, not positive Vulkan proof. SDL dummy/both backends unsupported exit1 at `SDL_CreateWindow` in0.61s remains no fake successful fallback.

**Current positive Vulkan smoke — bounded Main acceptance:** corrected existing CLI `--denoising high` job25 exits0 in20.13s with263 presented frames, all0-source320/index319/target reached on AMD RX7900XTX/RADV, world3,470/omitted sprites0. `validation_enabled=true`,0 validation errors; unused-fragment-output warnings remain, so this is **not warning-clean**. Requested/enabled RT7 executes55 ray-query frames; HIGH uses3 passes/165 denoise dispatches. Requested base Enhanced resolves effective Custom because of explicit RT7/High overrides, fallback0. Main actually viewed the1280×720 colored full-world/HUD PNG and inspected published JSON keys: asserted `source_raw`/`source_vector_raw`/`source_array_raw`/`source_state` comparison **PASS**, all four exactly equal to the actual GL fallback source320 receipt. This limited equality does not validate the source20662 long race (validation disabled), High-source Original shaders, numeric/image-perfect/whole-hidden-state parity or performance.

**Current private GUI003 — actual implicit Enhanced Apply/F5, forced failure rollback and persisted restart accepted within bounds:** first finite30000 session exits0 before Apply; its screenshots are selection only. GUI002 capture without a finite CLI limit is rejected before target. Main viewed `03-enhanced-applied.png`: requested/base Enhanced, requested Vulkan; **APPLIED Custom/backend OpenGL**, anisotropy/MSAA4/FXAA/SSAO/low shadows/PBR/internal HDR/bloom/ACES on, no Apply-error footer. Actual005 F5 recreated native SDL window2097205→2097218 in Menu, retaining base Enhanced/applied Custom/GL, RT supported0/active0, denoise Off/aniso4/MSAA mask13/PBR on. Actual011 footer plus Main-viewed `012-actual-error-status.png` now establish forced Vulkan Apply failure: `SDL_CreateWindow: Installed Vulkan doesn't implement the VK_KHR_surface extension.` The transaction retains that applied GL state and old screen. **007 remains unchanged QUALITY/draft Custom/applied Custom GL/footer no error; anticipated007 error/rollback claims remain permanently retracted**, not renamed to012. After failed Apply and after Quit, actual175-byte `runtime.conf` retains renderer Vulkan/profile Enhanced/RT0/640×480/VSync off/cap60, with no backend override or SSA override; the failed manual Custom draft is not persisted. Main viewed015 Turkish **EMIN MISINIZ / EVET / HAYIR**, clicked EVET through normal UI Quit, observed native exit0 and actually viewed016 closed/black. Final JSON:42,694 source ticks/75,364 presentations, actual GL/requested Vulkan/base Enhanced/effective Custom/MSAA4/PBR/RT0/denoise Off/history epoch1 in Menu. Restart37 uses the same private XDG with **no renderer/quality CLI override**, exit0/4.21s/113 presentations/source64/index63/target reached; Main viewed its PNG. It consumes persisted implicit Enhanced/requested Vulkan, reports actual GL/effective Custom and honest fallback reason, MSAA4/PBR/HDR/bloom/no RT/denoise. This accepts one private-Xvfb/llvmpipe640×480 Menu transaction/persistence/restart, not host physical AMD F5, gameplay preservation/reset invariants, other profiles/hardware or per-effect quality.

Restart37's viewed image is early **Intro/logo/Menu bitmap**, with dynamic WMV preview **black/line at source64**. It proves actual startup/pipeline consumption of the persisted implicit request, not an authored-world or effect-quality rendering result.

```bash
# Real context/pipeline/resource capability probe; no original assets required:
./build/citroen-c4-robot --graphics-capabilities
```

Capability query conflicts with asset/audio/scenario/finite-frame/capture/diagnostic modes; ordinary `--diagnostics` cannot swallow input-script/capability requests. Vulkan MetalRoughness/convolved IBL retains bounded historical receipts, not complete quality/Original parity. GL Critical-readiness/cube-RGB correction has earlier source320 active PBR/hash/photo and **pre-cutover** float-framebuffer consumer PASS; historical original-material27/28 failure was a settings fixture misrequest, corrected without relaxing exact Original/PBR-off RGBA assertions or changing the production material root. Current Debug28/28 and four typed default-fallback cases add bounded post-cutover proof, not full root-quality/Original acceptance. Parity diagnostics/Original alpha/UV/tangent/Texture/SUN retained/no GL convolved IBL. RGBA16F→SDR not displayHDR10; FXAA not TAA. Compilation not performance/Original parity.

Native game scenario rows are `frame key value`, ordered nondecreasing; held keys Up/Down/Left/Right/D/S/Space/C/Esc/F1/MouseRight use0|1, finite `mouse_force_x` pulse and explicit Play/Resume/Restart/Menu/Help/CloseHelp/Quit/SelectLocal/SelectWeb actions use source contract. Bounded4MiB/100,000 rows/256bytes, frame≤10million, last inclusive/same-frame last wins. Source native UI uses original bitmap art/fonts and silent WMV3, not host-font fallback/fake leaderboard. Local ghost choice and Start work even without a record; replay then legitimately remains absent. Original Scores remains an external HTTP-DLL/PHP prerequisite, no unsolicited network or fabricated scores.

Launcher diagnostics and isolated offscreen UI smoke:

```bash
./build/launcher/c4-launcher --diagnostics
QT_QPA_PLATFORM=offscreen ./build/launcher/c4-launcher --smoke /absolute/new-launcher.png
```

### Extended GUI installation/update integration (bounded import/native proof; full lifecycle pending)

`launcher/src/integration.cpp` drives actual shown Qt widgets under a real display; private Xvfb is supported, not a live-host screenshot claim:

```bash
C4_IMPORTER_PATH="$PWD/tools/import_assets.py" \
PATH="$PWD/work/tools/innoextract-1.9-linux/bin/amd64:$PATH" \
xvfb-run -a ./build/launcher/c4-launcher \
  --integration /tmp/c4-launcher-integration-new-run \
  --installer /absolute/Citroen-C4-Robot_Win_TR_Installer.exe
```

The original-directory variant selects a raw application directory and is mutually exclusive with `--installer`; it requires no extractor:

```bash
C4_IMPORTER_PATH="$PWD/tools/import_assets.py" \
xvfb-run -a ./build/launcher/c4-launcher \
  --integration /tmp/c4-launcher-integration-new-directory-run \
  --directory /absolute/raw/app
```

The guarded direct temporary child must not exist. The scenario isolates HOME and XDG config/data/cache and retains `report.json`, state PNGs and finite native-child evidence. Signed update/history/rollback/launcher-restart branches require **all three** additional options: `--first-release /absolute/signed-release`, `--second-release /absolute/newer-signed-release`, `--trusted-key /absolute/independently-trusted-public.pem`. Missing release inputs are explicitly unexercised, not passing. Actual Main46 installer and Main47 directory runs both exit0 (54.93s/15.27s) with **PARTIAL**, `full_scenario_complete=false`, `import_native_complete=true`, `updates_requested=false`, `updates_exercised=false`; these are shown-widget/private-Xvfb proofs, not merely offscreen smoke.

Evidence roots: `/tmp/c4-launcher-integration-installer-prepackages-001` and `/tmp/c4-launcher-integration-directory-prepackages-001`. Both actually cancel initial import before activation, import73 files, cancel Repair without changing the active manifest, then validate/activate a distinct fresh Repair while preserving the prior complete tree and settings. Installer SHA256 `28aad6600d2eb7c7db2fe9dc7bc391ff28c20b6fed01813cbb41e75aeb009abc`/261,116,461 bytes remains unchanged; directory source73 files/3 directories/330,464,346 bytes remains unchanged with full strict schema2 validation and truthful directory provenance. Isolated XDG shortcut **file creation**, not physical desktop/menu activation, is observed. Native children complete3 startup presentations,150 Original and150 Custom/FXAA presentations at640×480/requested75 with all0 source selectors and preserved configuration. Main viewed both07 Repair widgets, installer08 Custom/FXAA widget and native Intro/logo/stylized black-line WMV previews—not interactive MainMenu, authored-world/effect quality or parity. Directory audio is ALSA host-down/offline48kHz mixing, not device/PipeWire/listener proof. Full signed install/update/tamper/rollback/reinstall/versioned launcher restart/publication is unexercised.

Separate desktop002 actually dispatched the canonical desktop ID through `gtk-launch` to shown Release Qt (Home/assets/native version Main-viewed), unlike46/47's shortcut-file-only proof. Historical `xdotool windowquit` exit0/12s PIDFD exitFALSE remains counterevidence: `_NET_CLOSE_WINDOW` required an EWMH window manager, and root `_NET_SUPPORTED`/`_NET_SUPPORTING_WM_CHECK` were absent. The corrected direct ICCCM `WM_PROTOCOLS`/`WM_DELETE_WINDOW` request to the owned Qt client2097159 was submitted and PIDFD exitTRUE in0.03001656799s: normal Qt CloseEvent, not Destroy/Kill. Detached Qt exit status is **NULL/unobserved**, not exit0; the private D-Bus/shell parent's later exit0 is separate. Canonical desktop-ID lookup/shown Home/normal protocol shutdown is accepted within this bounded scope; Main's Import/Repair/XDG/Desktop tasks are DONE17/23 overall, not full Goal, system menus/search, AppImage, all preferences or full Qt scenario acceptance.

**Ordinary signed010 Home Play — real package limitation resolved, detached status qualified:** historical signed009 AppImage70/directory71/clean70/71 restart JSON echo+Qt-child exit0 missed actual **Select Native ELF/no game**; that counterevidence remains. Canonical immutable DIRECT `versions/<version>/bin/citroen-c4-robot` resolution now serves Play and native probing without PATH/ELF guard waiver. All four actual signed010 integrations restore saved widgets/Home Play and run the canonical0.1.1 native finite150 child with `NORMAL_EXIT=true`/`EXIT_CODE=0`, PPM/JSON, not old echo-only restart. Separately ordinary signed010 Qt1354863 **without integration arguments/flags** launched detached native1359679/exact immutable0.1.1/window10485813/640×480. Main viewed `physical-updated-play-002.png` **Turkish MainMenu**, then CIKIS confirmation/EVET at264286 held0.15s; prospective PIDFD observed lifetime end0.6497658690059325s. Detached-native exit status is **UNAVAILABLE**, never native0; owned ordinary Qt WM_DELETE/Popen wait0 is separate. Reopened ordinary Qt1381246/no args was freshly viewed in `physical-updated-restarted-home-005.png` at Home/active1.1/saved assets, then exact owned PID/window WM_DELETE/Popen wait0; **no second Native Play after reopen is claimed**. Ordinary Play and restart qualified receipts are `ordinary-signed010-play-main-qualified-001.json` and `ordinary-signed010-restart-main-qualified-002.json` in Main's current output root. The four finite native images are Sponsor/INTRO, not interactive MainMenu/race despite game.phase menu; ordinary viewed MainMenu is a separate proof.

**Clean signed010 installed Vulkan150 — actual exit0, warnings/cache scope retained:** bg69 exits0/9.02s/150 presentations, explicit Vulkan/requested Original/effective Custom/all source ATQ/MTQ/STQ/CGM/SHQ/ANO/Bloom0/no modern quality/RT requested+enabled0/queries0. Main viewed native PNG **Sponsor/INTRO**, not race/interactive menu. Last frame total draws27=UI24+fullscreen-post3; geometry/material/shadow/particle0/HUD UI-subset0. Historical signed009 GL150 exit0/6.82s/unviewed PNG and Vulkan150 exit1/9.06s/UI>total/two EMPTY cache reasons remain chronology; actual010 resolves terminal accounting while retaining the total guard. Cache missing→malformed reported20/saved0 produces **two explicit warnings**, with only `mesa_shader_cache` in fresh cache directory/no native `.vkcache`; Mesa26.2.4/LLVM23.1.1 and eight WMV3 extradata warnings retained. `validation_enabled=false` is never validation-clean. Strict32-byte header/deviceUUID parsing/reported-size diagnostics remain fail-closed, without unreported32-byte reads, malformed acceptance or driver special case. Loader-free fixture exit0/0.43s covers20/32 bad-header/valid-header persistence only, not actual valid driver-cache writing. [Main qualified outcome](/mnt/4TBNVMEXT4/c4-clean-installer-signed010-001/finite-installed-v011-vulkan/main-qualified-outcome.json) proves this bounded010 run; path spelling `v011` is not signed011 producer evidence. No warning-clean/cache persistence/parity/broad race claim.

**Separate ordinary native Qt preferences — bounded Save/reopen proof:** on private DISPLAY4 at1050×879, Main viewed three Settings “Saved” screenshots and reopen UI04. A test repository/public PEM and Experimental channel, notificationsFALSE/automatic updatesTRUE/startup checkFALSE/background downloadFALSE were saved; all nine actual Saved User Prefs JSON fields equal after ordinary reopen. The test repository/key is **nonproduction**. The first directly owned Qt service4124249 closed normally with actual service exit0; reopened service74393 likewise exited0 (0.13017s shutdown). These two actual service exits are separate from desktop002's detached PID3880335 NULL/unobserved exit status and do not erase its failed WM-less EWMH attempt. Only these two preference sessions exercised no startup/background network timer or Updater; this is Save/reopen/control-state proof, not check/install/signature/prerelease selection/update/live hosting/full scenario acceptance. Actual publisher owner/repository/production trust PEM remain blocked.

**Historical46/47 GL capability publication BUG — RESOLVED within actual query54/shown-Qt55 scope:** llvmpipe probes formerly reported PBRfalse/shadows0/trilinearfalse/aniso1 while same-device native children reported PBRtrue/shadows4×2048/trilineartrue/aniso16, wrongly disabling Qt PBR/shadows. Publication preceded `InspectionScene` material/shadow/filter scratch preparation; the shared empty-scene fix reuses existing probes without assets/GameSession/persistence/Vulkan semantics/source-guard changes. Latest five-build/Debug28/28 PASS72.98s receipt is above; ignored-attribute/missing-initializer warnings remain. Asset-free54 query exit0/1.38s/private Xvfb/llvmpipe LLVM23.1.1 reports prepared PBRtrue/cascade4×2048/trilineartrue/aniso16 without creating `runtime.conf`; Original resolved effects stay off/filterOriginal/MSAA1/RT0, effective Custom from explicit renderer override, not canonical Original-label proof. Actual55 `/tmp/c4-launcher-integration-capability-parity-001/report.json` **exit0/25.75s, all exercised checks PASS**: real device/five capability fields match actual3-frame startup and150 Original+150 Custom children; initial query creates no native settings and reprobe preserves settings byte-for-byte. Main viewed07 Repair validated and08 Quality Custom override: raster shadows/PBR now enabled, Base Original+FXAA. Native Custom PNG shows authored INTRO/line WMV, **not interactive MainMenu/world/effect-quality acceptance**. Report remains **PARTIAL**, `full_scenario_complete=false`, `import_native_complete=true`, `updates_requested=false`, `updates_exercised=false`. Support is not enabled dispatch/quality/all-GPU proof; genuine Vulkan feature unavailability and strict High guards remain unchanged.

Those environment variables are the explicit **source-build** opt-in and previously authenticated local extractor directory. A deployed bundle instead resolves its own importer/Python/extractor first; do not substitute an untrusted executable. Directory reports retain `source_kind=directory`, `source_directory`, `scenario=original-installation-directory` and `original_source_inventory`, never invented installer provenance. The private shown-widget scenario is distinct from host-desktop automation.

The Settings offline-release directory uses the same production signature/activation verifier, not an alternate trust path. “Restart activated launcher” invokes `--verify-current` before launching its immutable version path. Desktop shortcuts use `$XDG_DATA_HOME/applications`. Newly bundled interpreter/extractor preference and AppImage/runtime distribution remain separately documented only once their final provenance/artifacts are verified.

The separate `--smoke` path exercises shown **offscreen** widgets, tabs, English/Turkish strings, temporary-XDG save/reload and a synthetic validator fixture; it is not installation or live-host screenshot proof. The new `--integration` uses the actual installer or raw original directory and native signed packages, with corrupted package copies only as negative checks. Launcher settings use atomic Qt `AppConfigLocation` (`CitroenC4Robot/c4-launcher/launcher.json`); runtime config is separate. Import/Repair creates fresh UUID asset roots and preserves the prior validated root on failure. Empty repository/key fails closed; host-compatible native ELF selection prefers signed updater `current/bin` when configured.

**Launcher additions (0.1.5):** the launcher can run **Validate assets** on the selected game folder and shows the real exit code and counts. Each game launch writes `game-*.log` to `$XDG_STATE_HOME/citroen-c4-robot/logs` (or `~/.local/state/citroen-c4-robot/logs`); the newest 20 are kept and shown on the **Logs** tab. You can also add extra launch arguments, and the launcher detects an existing installation and offers a first-time setup guide and resolution presets. `launcher-smoke` and `launcher-validate-original` passed in the 45-test run ([log](work/verification/integration-ctest-005.log)). All launcher tabs are listed in [Launcher tabs](#launcher-tabs). The integration scenario above was not re-run after the `runtime.conf` version 2 change.

### Recovered source-logic diagnostics

Two small source-backed native reducers are exposed through the separate asset inspector, not through playable game simulation:

```bash
./build/src/assets/asset_inspector steering-percent 75
./build/src/assets/asset_inspector checkpoint-trace /absolute/trace.txt
```

`steering-percent` accepts a finite value in[-100,100] and returns signed/quantized transition percentages. Each trace line must contain exactly `eligible side_sum elapsed_ticks`: eligible0|1, integer side sum[-4,4], finite nonnegative ticks. Example valid line: `1 0 16`. Blank lines/comments/trailing fields are errors; the entire file parses before any stdout. JSON-lines checkpoint/finish events contain checkpoint/lap/ticks, followed by final gate/side/nine optional split stamps. Valid records after finish are ignored by the reducer, matching its source caller; malformed trailing input is still rejected during preparse.

These diagnostics recover an animation-percent quantizer and checkpoint-state reducer from original source, **not** world geometry, checkpoint collision eligibility, engine clock/coroutine scheduling, motion/animation integration or a playable race.

## Analysis reproduction

```bash
python3 tools/ghidra/analyze.py work/original/app/C4.exe
python3 tools/ghidra/analyze.py work/original/app/C4.exe --select 00401000
```

The persistent project is `work/ghidra/CitroenC4Robot.gpr`; hash-scoped export directories under `work/reports/ghidra/` retain exact invocations, functions, calls, imports/exports, strings/xrefs, symbols and data/memory evidence. Ghidra pseudocode is not production source. The actual engine host is `C4.exe`; the UPX-packed `C4_Robot.exe` is an original MMBuilder GUI launcher, not recovered robot gameplay.

Local recovered resource/script evidence under `work/reports/resources/` and unpacked analysis copies are original-derived inputs; they are excluded from redistributable packages. Any original-observation commands must use the documented isolated analysis process; Wine never becomes a native runtime dependency.

Original isolated references confirm Turkish MMBuilder launcher, distinct Acknex game menu, New Game silver-grey/ghost selection and **actual offline3D race startup** (`work/reference/original-offline-race/`). Early effect parsing was resolved lawfully by preferring unchanged user-provided bundled `d3dx9_30.dll` inside Wine analysis; COM/RpcSs warnings were not a sole blocker. Network/unrelated host data stayed excluded; no downloaded Windows DLL or native Wine dependency. Displayed controls/start-grid/HUD are observed, not transformation or beginning-to-end/native parity proof.

For a legally owned copy, the analysis-only observer uses bwrap plus a disposable private Xvfb/Wine prefix, not the host desktop/network; each output must be new. Current reproduction starts only unchanged `C4_Robot.exe` and lets its own GUI launch the natural game child: no caller-supplied Windows arguments or direct `C4.exe` launch. Retained earlier direct-host/SDK/private-probe reports are historical, not current observer recipes.

```bash
python3 tools/observe_original.py --original work/original/app \
  --entry C4_Robot.exe --duration 30 --output work/reference/new-launcher
```

The observer records invocation/isolation/exit/log/image evidence and refuses an existing output. It runs the extracted original application for reference only, never the installer, and does not bypass licensing or score-upload authentication.

Reproducible offline driving observation through the unchanged original launcher (new output required):

```bash
python3 tools/observe_original.py --output work/reference/reproduced-driving \
  --entry C4_Robot.exe --launcher-action offline-start --bundled-d3dx \
  --game-action race --driving-inputs --duration 110
```

The historical110s `work/reference/observation-report.json` records Up held3s causing movement/displayed speed0→58/gear2; sparse Left/Down samples did not isolate their effects, and five-second captures/dispatch timing are not FPS. Later genuine300s/421-image `controller-observation-report.json` covers D transformation/autonomous robot stride, S airborne jump, reverse D, four C views, Up79/gear2, actual pause/mouse Resume/Restart and F1 help/Escape dismissal. Separate held-key `keyboard-callback-observation-report.json` supports press-edge guarded Esc/F1, not all internal repeat paths. Successful fueled turbo, complete race, engine trajectories and native parity remain unproven; read-only originals remained unchanged.

Recorded later controller recipe (use a fresh output, and inspect real frames for countdown/race/pause readiness; scheduled dispatch is not proof):

```bash
python3 tools/observe_original.py --output work/reference/NEW-CONTROLLER-RUN \
  --entry C4_Robot.exe --launcher-action offline-start --bundled-d3dx \
  --game-action race --game-input-offset 60 \
  --input-plan work/reference/original-controller-ui-plan.json \
  --capture-interval 0.5 --duration 300
```

Passive CPU readers are optional analysis tools, paired `--passive-reader`/`--passive-plan` inputs on the same natural launcher path; no writes/injection/custom engine host. Any unsupported read/error/timeout stops the original immediately, with no retry or attribution fabricated from a generic object. Existing asynchronous natural VIEW samples are evidence of their sampled fields, not an atomic frame/geometry or FP-control-word oracle.

Canonical original-reference index: `work/reference/original-observation-index.json` links startup, genuine controls/held-key trials, actual D3D9/Wine-OpenGL backend/device/sampler evidence and bounded passive CPU observations with limits/reproduction. Original reference rendering used Mesa llvmpipe; the game's API is D3D9, not a Vulkan/native-port or hardware-performance witness. Dispatcher eligibility does not prove an unobserved floor/collision kernel executed.

The completed natural boxed-HUD follow-up is linked by the index's `passive_boxed_hud_memory_reference` and [decoded receipt](work/reference/original-alias-memory-observation/decoded-alias-receipt.json): 6/6 bounded queries read 1,973 actual RPM bytes in 0.116s. One actual pointer read resolves the boxed `ibre_onscreen` alias to ENTITY `0x039b0134`, source XYZ `(876,-401,-251)`, unit scales/roll50°, and `cam_ibre` VIEW `0x03787298`; the named source IMAGE is `HIZPANEL_IBRE2.TGA`, logical156×25/nominal pre-cap256×32, requestedMip4/late flags `0x08064100`. Late post-upload metadata and sampled M4096/min8/TEXLIMIT4096/`mip_sprites`2 are not constructor inputs or measured GPU state. Physical GPU extent/mip count/format/pixels, atomic state/effective calibration and native parity remain unobserved. This separate capture root/reader PE/plan preserves old32/33, generic32×128 and historical readers. Its 259 PNGs span185.097s inner/216.85s outer; the owner viewed loading/menu/start grid/live HUD (12.697s, speed0, lap1/2), not FPS or native checks.

## Signed native updates

Official releases are published at [github.com/sergen213/citroen-c4-robot-linux](https://github.com/sergen213/citroen-c4-robot-linux/releases); set `repository` to `sergen213/citroen-c4-robot-linux`. Release manifests and artifacts are signed with the Ed25519 key in [`packaging/release-public-ed25519.pem`](packaging/release-public-ed25519.pem) (SPKI DER SHA-256 `fe2332d095a8d740de21427deaae58a1d77e1afc55617ac681bb7df39fea853b`). Compare that fingerprint against an independent copy before pinning the PEM; never auto-import a key from a downloaded release. An extractor's GPG key is unrelated to native update signing. Never place a private signing key or privileged credentials in launcher/user configuration.

Updater configuration uses these exact fields:

| Field | Required value |
|---|---|
| `repository` | Actual `owner/repository`, not an invented default |
| `trusted_key` | Absolute path to independently pinned Ed25519 public PEM |
| `install_root` | Absolute private updater-managed root |
| `channel` | `stable` or `experimental` |

The managed update root must be owned by the user with 0700 permissions and real nonsymlink directories. The updater creates new roots privately and refuses unsafe existing ones. Both updater configuration and the pinned `trusted_key` must remain **outside** `install_root`, including canonical/symlink resolutions: a release must never be able to replace its own trust anchor.

```bash
./build/updater/c4-updater --config /absolute/updater.json --check
./build/updater/c4-updater --config /absolute/updater.json --install
./build/updater/c4-updater --config /absolute/updater.json --rollback
./build/updater/c4-updater --config /absolute/updater.json --verify-current
```


`--verify-current` revalidates the active signed manifest and exact installed directory/file inventory, modes and hashes without network before versioned launcher restart; it requires an active version and cannot use `--release-dir`. Source implementation exists; the extended GUI self-restart acceptance result is pending.
`--release-dir /absolute/signed-release` selects an explicit offline release directory for the same authenticated package path; it is not a fake GitHub endpoint. Check returns release/version/notes/installed-version/update-availability JSON. Install and rollback report the activated version/path.

**Implemented inactive downloads:** CLI `--download` authenticates and verifies a candidate into an inactive cache; the separate background-download checkbox is independent of background update checking and automatic installation. Actual byte progress is displayed. Verified cache reuse leaves `current`, installed versions and activation history unchanged; downloading does not imply activation or enable auto-install.

**Shown private HTTPS Root012 — bounded policy and download evidence:** real native012 `--check` selects stable1.0/update_availableFALSE (exit0/0.221789s), Experimental1.1/TRUE (exit0/0.117666s), using the explicit API `prerelease=true` independently of a SemVer suffix; authentic owned-fixture notes body/links are not real publisher releases ([native checks](/mnt/4TBNVMEXT4/c4-owned-gh-tls-feature012-001/main-real-signed-channel005-native-checks.json)). Main viewed actual available notification15, auto-install precedence16 with background-download/auto-install/notify allTRUE (cached1.1 installed, one history entry), and no-newer17 at1.1 (update_availableFALSE/no dialog/no extra activation). Ordinary packaged Qt003, without integration/smoke, reopened stored Turkish Home19; manual Experimental Download→Ready21 actually fetched signed1.1 **65,732,145 bytes**. Before/after current remains1.0/no previous, inactive candidate changes absent→present, and the **same one prior `--install`1.1 history entry**, native paths/settings/Turkish language/channel/background-downloadFALSE/auto-installFALSE/notifyTRUE remain unchanged ([manual receipt](/mnt/4TBNVMEXT4/c4-owned-gh-tls-feature012-001/main-packaged-turkish-manual-inactive-download.json)). Neither production updater nor signed bytes were modified. These isolated networkNONE fixtures use real HTTPS/QNetwork verification with an owned private CA/allowed hosts, auxiliary **host Python TLS server and owned X/bus**: not clean-OS/runtime-closure, production CA or live publisher proof; frozen prefixes/image were not rebuilt.

Earlier concurrency evidence remains bounded: Main viewed byte progress, Home Play during transfer/native Intro Sponsors, then Turkish Main Menu and inactive `downloadReady` candidate1.1/current1.0/history[] unchanged in that earlier fresh root. Late07 Cancel occurred **after completion** and remains FALSE/UNPROVEN. The separate fresh native-cancel root captured actual mid-transfer **1,966,080/65,694,744 bytes** in12; Cancel→13 showed `Cancellation requested...activation suppressed`/`Updater cancelled`, preserving current/only installed1.0, no previous/candidate/staging, history[]/paths/assets. This proves that local private-TLS mid-transfer cancellation, not late07. Native keyboard EVET lifetime ended0.721395s by PIDFD, but detached native exit status is **UNAVAILABLE**, not normal exit0; ordinary owned Qt002 normal service exit0 is separate from its0.079932s ICCCM/PIDFD close. Full preference/timer recurrence/all-prerelease variants, listener/hardware and live publisher acceptance remain unproved; the genuine unshortened3605s ordinary unconfigured-hour result above is unchanged.

A raw64-byte detached `manifest.sig` authenticates exact `manifest.json` bytes **before parsing**; package SHA-256 and every listed extracted regular file are verified. Private version directories plus atomic `current` activation preserve older versions and never update a running executable in place. The updater executes no package scripts and keeps copyrighted assets/settings outside native releases. An unauthenticated checksum beside an artifact is insufficient. Live release/download/self-update acceptance remains blocked until the real service/key and end-to-end evidence exist.

## Native packaging and release checks

Maintainers supply an Ed25519 key securely; a generated local key exercises packaging only, not publisher identity. Private keys must remain outside release payloads and user configuration.

```bash
# Local development signing identity, outside the source/release payload:
openssl genpkey -algorithm ED25519 -out /absolute/private-ed25519.pem
openssl pkey -in /absolute/private-ed25519.pem -pubout -out /absolute/public-ed25519.pem

# Build version must match package version; dist must not already exist:
export C4_FFMPEG_PREFIX="$PWD/work/tools/ffmpeg-prefix"
export C4_RUNTIME_LIBRARY_PATH="$C4_FFMPEG_PREFIX/lib"
SOURCE_DATE_EPOCH=0 python3 packaging/package_native.py \
  --build-dir build --output dist --version 0.1.0 \
  --signing-key /absolute/private-ed25519.pem --tools-dir work/tools
```

**Latest signed012 — first/reproduction pair and fixture signatures:** actual first and independent reproduction producers for **both0.1.0 and0.1.1 exit0**; fixed epoch1700000000 comparison records **all16 `cmp_returncode=0`** ([reproduction receipt](work/verification/final-signed-packages-012-main-reproduction.json)). Six public Ed25519 checks across both manifests/AppImages/corresponding-source archives return0/`Signature Verified Successfully` ([signature receipt](work/verification/final-signed-packages-012-main-public-signatures.json)). Prefixes were not rebuilt; `production_publisher_trust=false`/`fixture_only=true`. Earlier010 pair/reproduction/eight identical outputs/six fixture signatures and011 source verification remain historical evidence, not pending012 work. Byte equality and fixture signatures do not certify a compiler/OS-image/all-source rebuild, legal compliance/production source offer, universal portability, ARM64/live publication, RT or Original acceptance; actual publisher repository and independently authenticated production PEM remain **BLOCKED**.

Build-time tool acquisition is digest-pinned in `packaging/appimage/tools.lock.json`: official appimagetool continuous asset610035789 (commit `854e19e951900cf141245b384d45735942521abe`), type2-runtime continuous asset596078161 (commit `8f39b89e2ac31e1640b3d3f7e9a5108e6ce805fa`), NixOS patchelf release asset603279781 and innoextract1.9. A continuous asset is not an invented numbered release. Full SHA-256 pins are in the lock, no root. Maintainer dependencies include `file`, `desktop-file-validate`, `readelf`, `ldd`, `ldconfig` and distro-managed Python3.11–3.14/license files; these are not end-user development requirements. Bundle notices/provenance use `share/licenses/citroen-c4-robot/<package>/LICENSE.txt`; static runtime component version/relink obligations require explicit evidence, not guessed Alpine dependency versions. GPU drivers/GL/EGL/udev/glibc stay host dependencies; the Vulkan loader follows the explicit lazy-loading/full-bundle rule below, not a universal host requirement. `runtime-manifest.json` reports `glibc_max` (maximum required GLIBC symbol, therefore build-specific minimum host glibc), exact excluded SONAME requirements and missing optional SDL backends. No numeric host baseline is guessed before a generated manifest exists.

**Dependency source boundary — exact012/011 archive identity, distinct static cache:** latest012 corresponding-source SHA256 `8c6504536c968a32da2f8780c4d3dbdcfb779f264c0f15f51ccbab0420844046` and runtimeManifest SHA256 `f19ad3fa46be04b1d72e7713bc5d19abb8c8a297319ab31401706f0c9444a926` **exactly match prior011's fully verified19 deployed packages/264 material entries/243 unique regular files/150,153,094 bytes** ([correspondence receipt](work/verification/final-signed-packages-012-main-four-consumers.json)). Byte-identical archive identity carries that evidence; **no fresh012 243-member rerun or dependency-source rebuild is claimed**. Distinct [static authenticated cache](work/tools/dependency-sources/runtime-closure-ready.json) remains **21 COMPLETE records/284 material entries/266 unique paths (18 repeats)**, provenance SHA256 `e804a7d979e4fe458530b2e0fd989fee815fc1076aa04847755a909f809c5bde`; binary/source-required/runtime-NEEDED gaps0, legacy nondeployed Cachy D-Bus1.16.2-1.1 unresolved1/owned alternative used. Identity/hash/recipe/patch/origin/coverage/copyleft guards remain fail-closed; native-only inventory excludes nondeployed AppImage runtime/reference inputs. Exact LZ4/Graphite/Qt/source notice boundaries unchanged; cache counts are not deployed counts, fixture publication is not a production source offer/legal/full rebuild/relink certificate.

**Historical signed0.1.0/0.1.1 producers71/72 (005) — both exit1/FAIL21.98s after AUTH21, no artifacts/reproducibility:** `not a bounded regular file: /usr/lib/python3.14/compression/__init__.py` followed successful passage through the XZ signed-notice gate. A legitimate zero-byte regular Python initializer hit the default positive-size guard, not missing module/owner/archive or failed authentication. `_regular(..., *, allow_empty=False)` remains strict by default; only the existing deterministic stdlib ZIP writer's ordinary bounded `.py` source check opts into `allow_empty=True`, retaining regular-file type/per-file4MiB bounds, owner/exact `/usr/lib/python3.N` root/source-relative names, exclusions and hidden/symlink-directory pruning. No filename/package special case or dummy content; symlink files, directories, unowned/outside/missing/oversized/excluded inputs still fail. All ELF/generic-copy/key/signature/archive/source-proof/manifest/notice/generated-ZIP finish guards remain positive-size; the completed ZIP stays nonempty/0644. Five selected legitimate empty initializers (`compression/__init__.py`, `compression/_common/__init__.py`, `email/mime/__init__.py`, `pydoc_data/__init__.py`, `urllib/__init__.py`) match Python3.14.7-2/x86_64_v3 ownership, already-cached signed archive and MTREE regular-file/0644/size0/empty SHA. No new acquisition/source inventory or host change. Earlier59/60 FAIL19.37s/19.36s at `distro notice path escape: /usr/share/doc/xz/COPYING` remains chronology: generic authenticated notice collection admits license/doc/exact Python notice roots only with signed link/parent-hop spelling/mode and bounded same-package final member/raw mode/size/hash, not root authority or unrestricted realpath. Directory aliases require exact canonical owner/version and signed directory/member entries; traversal/outside/staging/unsigned hops remain fatal. Genuine XZ5.8.3-1's signed link reaches its own3119-byte/0644 doc COPYING without a special case. Full original notices/headers/raw modes/pins/provenance remain checked; static109 candidates/63 notice owners are a conservative superset, not deployed inventory. Earlier44/45 LZ4 FAIL22.06s and41/42 libidn2 GPL2 FAIL17.98s remain historical; exact source identity, typed copyleft package AND/library or-later OR grants and unknown/custom/OpenSSL rejection are unchanged. Actual006 cleared the XZ and five empty-initializer stages before failing at libasyncns below. See [canonical notice and stdlib boundary](docs/ENGINE_ARCHITECTURE.md#bounded-authenticated-notice-closure).

**Historical signed008 — both FAIL43.13s; shared attached-operand correction retained:** `intro-targets.json[1].target_sources[0].parameters[0]` contained `-I<declared-build>/dbus/libdbus-1.so.3.38.3.p`, under exact `provenance_roots.build`. `_replace_paths` excluded preceding I/L while `_reject_absolute` correctly failed. Literal attached-`-I`/`-L` conversion reuses declared-root canonicalization/longest-root-first; no unknown-path whitelist, JSON skip/drop/reserialization or raw-byte/digest/authentication relaxation. Historical007 `/run]` and genuine `/usr/lib[private-build-root]` false acceptance retain chronology; key/leaf/bracket/colon/traversal/sibling/PATH negatives and exact libasyncns/signed-notice/empty-stdlib guards stay. Later009 success above does not erase these failures or certify010.

Exact verified standard admissions are `MIT-open-group`, `NAIST-2003`, `SMLNJ` and `BSD-3-Clause WITH PCRE2-exception`, retaining original identifiers/full-notice obligations; unknown/lookalike terms or incompatible exceptions stay fatal. Version/package/component/whole-notice/material-bound routes include ICU78.3-1.1's three `libicu{data,uc,i18n}.so.78.3` libraries (full NOTICE; `Unicode-3.0 AND BSD-2-Clause AND BSD-3-Clause AND NAIST-2003`), Xext1.3.7-1.1/`libXext.so.6.4.0` (full COPYING; private `LicenseRef-libXext-1.3.7`, **not MIT**), Kerberos1.22.2-1.1's four selected libraries (authentic NOTICE plus complete `k5-queue.h`, `copyright.h`, GSSAPI LICENSE; private `LicenseRef-Kerberos-1.22.2-LibraryNotices`) and libarchive3.8.9-1.1/`libarchive.so.13.8.9` (recipe/signed-package/MTREE/ELF-bound; private `LicenseRef-libarchive-3.8.9-LibraryNotices-CC0`), plus the exact libasyncns cached-source grant above. Libarchive's authentic corpus is READY/frozen:173 manifest-concordant library source/header files/192 complete verbatim legal comments/285,508 bytes; full COPYING and CC0 legalcode remain mandatory. Conditional-platform coverage is conservative, **not every file compiled**; CC0 is elected only for four BLAKE2 files, not a blanket notice override. Raw custom/opaque/OpenSSL remain globally fatal; no global `LicenseRef` aliases. Canonical pins/receipts/producer contract: [engine architecture](docs/ENGINE_ARCHITECTURE.md) and [source companion](packaging/appimage/runtime-SOURCE-README.txt).

**Historical Main four-script contracts — PASS/1.31s wall:** source-bundle creation, runtime paths with `--dbus-prefix`, packaging safety and AppImage contracts PASS; safety4 PASS0.205s. Actual Meson attached-operand negatives retain original-JSON literal-boundary, exact libasyncns/authenticated-notice/empty-initializer production-ZIP guards. Earlier11.86s/2.56s/2.84s retain contract scope. Actual010 pair/reproduction/four strong integrations/ordinary signed Play/clean Vulkan150 are separately observed above; future011 producer/reproduction remains pending. Full Qt/Original/production acceptance remains open; documentation cannot waive High named-target NULL/byte/numeric guards.

Frozen `packaging/runtime_bundle.py` binding resolves raw `BSD` **only** with the exact package name, numeric-versioned component basename and whole installed notice SHA-256:

| Package | Component basename | Whole installed notice SHA-256 | Effective canonical SPDX expression |
|---|---|---|---|
| `libogg` | `libogg.so.NUMERIC` | `d2ab5758336489da61c12cc5bb757da5339c4ae9001f9bb0562b4370249af814` | `BSD-3-Clause` |
| `bzip2` | `libbz2.so.NUMERIC` | `c6dbbf828498be844a89eaa3b84adbab3199e342eb5cb2ed2f0d4ba7ec0f38a3` | `bzip2-1.0.6` |

`NUMERIC` denotes the producer's numeric dotted SONAME suffix, not an unversioned/literal basename. Observed software libogg1.3.6-1.1/bzip2 1.0.8-6.1 is distinct from **license ID `bzip2-1.0.6`**; no exact software-version predicate is imposed here. Generic BSD/absent/mutated/hash-wrong notices/cross-package/unversioned components remain fatal; no guessed copyleft exemption or unnecessary permissive full-source copy. Raw BSD/full notices/source SHA/primary origins remain unchanged. Aggregate copied bytes/`provenance.license_notices` and fresh `component_license_evidence.notices`/`primary_notice{source,sha256,origin,license_expression}` retain provenance. Primary [Xiph v1.3.6 COPYING](https://gitlab.xiph.org/xiph/ogg/-/raw/v1.3.6/COPYING) and [bzip2 1.0.8 LICENSE](https://sourceware.org/git/?p=bzip2.git;a=blob_plain;f=LICENSE;hb=bzip2-1.0.8) text matched modulo outer whitespace; installed hashes are **not upstream HTTP whole-byte or signed-acquisition proof**. SourceClosure/BSD-binding contracts now PASS within the post-FLAC four-contract **2.55s** receipt; this does not convert prior failed packages into success or certify legality.

**Controlled D-Bus producer — actual owned build and ABI/runtime guard PASS:** `packaging/build_dbus.py`/`packaging/dbus.lock.json` produced genuine project-owned D-Bus1.16.2 under `work/tools/dbus-prefix`, built once48/48 from complete official PGP-authenticated source and a known primary recipe. Reuse this completed prefix, not a pending/unbuilt setup. Explicit `C4_DBUS_PREFIX` selects only `libdbus-1.so.3` (real3.38.3); absent it, Ubuntu/default authenticated distro resolution is unchanged. Guards check241 versioned public `LIBDBUS_1_3` symbols, libc-only `DT_NEEDED`, system `/run/dbus/system_bus_socket` and configured ENV/XDG/autolaunch/host `/usr/bin/dbus-launch` policy. ABI/runtime guard PASS is **not all default-bus functional flows or actual clean-Qt/package execution**. No new service/host mutation/generic override/trust bypass. Recorded producer command (already executed; do not repeat successful setup):

```bash
python3 packaging/build_dbus.py --prefix work/tools/dbus-prefix --tools-dir work/tools --jobs 4
```

The signed companion's owned `dbus/` section includes byte-exact source archive/authentication/configuration/lock/recipe/`dbus-source.json` and hash-locked helpers; standalone instructions use `PYTHONPATH=helpers` ([runtime-SOURCE-README.txt](packaging/appimage/runtime-SOURCE-README.txt)). Latest recipe9/safety4/source-bundle/AppImage/ABI-runtime contracts PASS1.09s after macro-Boolean/PATH-normalization/trusted-Qt-consumer-alias fixes. Authentic Arch PKGBUILD proves signer authority, **not recovered Cachy recipe**: exact Cachy1.16.2-1.1 BUILDINFO still requires missing PKGBUILD SHA-256 `74e4793799261bedf67b0cbd152ed51307b1be5153180b135f75b0f0c6b0b500`; same-version Arch/Cachy transforms mismatch, logs404/search401 remain `unresolved[]`. Fail closed for that unmatched binary; the independently built owned alternative is legitimate, not original recipe recovery. No actual successful AppImage/native tar/clean-Qt/reproducibility smoke or complete published all-source/legal offer is claimed. External live release remains blocked on supplied real owner/repository, independently trusted public key and production host key.

**User-owned library replacement contract, not a tested replacement:** after authenticating/extracting the native tar or AppImage, a user may keep a separate copy **outside updater-managed `versions/`**, replace an interface-compatible shared library in its `lib/`, and directly run `bin/c4-launcher` or `AppRun` using relative RPATH. No publisher signing key is required for that separate user-owned copy. The official signed inventory is unchanged; managed-file verification still rejects modified managed files, with no bypass. No actual library replacement/relink run is claimed, and this route does not itself supply corresponding source or certify licensing.

Only after obtaining an independently trusted public signing key, authenticate the whole AppImage before execution:

```bash
openssl pkeyutl -verify -rawin -pubin \
  -inkey /absolute/trusted-public-ed25519.pem \
  -in dist/Citroen-C4-Robot-0.1.0-x86_64.AppImage \
  -sigfile dist/Citroen-C4-Robot-0.1.0-x86_64.AppImage.sig

# FUSE-free paths for the authenticated artifact:
./dist/Citroen-C4-Robot-0.1.0-x86_64.AppImage --appimage-extract-and-run
./dist/Citroen-C4-Robot-0.1.0-x86_64.AppImage --appimage-extract
./squashfs-root/AppRun
```

Actual012 artifact/integration outcomes are bounded above. The finite shared `packaging/runtime_policy.json` authenticates exact allowed inventory/modes. Bundle helper Python is preferred with `-I`; deployed paths take precedence. Source-tree launcher import needs explicit `C4_IMPORTER_PATH="$PWD/tools/import_assets.py"` with system Python/innoextract, not an embedded absolute checkout fallback. Immutable AppImage mount and persistent signed native-version lifetimes differ; managed game/updater/restart environment is rebased without stale AppImage/Qt/Python/LD_LIBRARY_PATH state. Originals/settings remain separate from updates.

End-user prerequisites are OS/runtime services, not compiler tools: actual generated glibc/ELF-loader and CPU floor, graphics drivers/ICDs/vendor JSON, display/fonts/fontconfig, CA certificates for HTTPS and chosen audio service/device. Actual012 runtime-bundled tar/AppImage and bounded clean-OS integrations below do not prove universal portability. Native game/Qt must have no hard `DT_NEEDED` Vulkan dependency; independently built GL-only no-libvulkan receipt retains scope, not every no-loader environment. Producer/updater/runtime-loader gates require all six authored SPIR-V slots or zero; full six-slot bundles carry permitted lazily loaded Vulkan-loader closure, not host GPU drivers/ICDs. FUSE is optional with extraction paths. Signed corresponding-source/notice checks alone do not certify legal compliance, source offer or complete rebuild.

Local Python's measured ELF GNU property declares at least **x86-64-v3 needed**; an `x86_64` filename is not universal CPU compatibility. Runtime closure records per-ELF `gnu_x86_isa_needed` and aggregate `gnu_x86_isa_needed_max`; absent properties are uncertainty, not proof of baseline-only instructions. “ISA used” (e.g. dispatch code) must not be confused with “ISA needed.” Use the generated artifact's actual CPU/glibc/dependency manifest; the Ubuntu CI baseline is not inferred from this workstation.

**All four stronger signed012 consumers — PASS, actual inactive cache and finite Home Play:** host/clean AppImage installer pass **all74 exercised checks** in60.90/62.95s; host/clean installed-tar Qt DIRECTORY pass **all75 exercised checks** in24.04/25.19s ([four-consumer receipt](work/verification/final-signed-packages-012-main-four-consumers.json)). Real `--download` prepares inactive1.1 while preserving activation/history/settings/paths/assets; subsequent cached install has **no native package archive**, real source/active asset hashes preserved and native settings byte-identical. All four restored saved widgets/Home Play launch actual immutable `versions/0.1.1/bin/citroen-c4-robot`, complete **150 presentations/source67, normal_exitTRUE/exit_code0**, and retain PPM/JSON. Main viewed native **INTRO/SPONSORS, not Menu/Race**, regardless of diagnostic menu state; dummy/device audio data is not listener/hardware proof. Signed1.0→tampered1.1 rejection/preservation→1.1→rollback1.0→reinstall1.1/history/settings/assets remain exercised. Clean consumers reuse frozen real-account image `50e2613b4dc493958422960e19bebd2240f7b2fc9ed0ad5d9f7991c2dd37725c`, networkNONE/read-only/capsALL dropped/no-new-privileges/user1000/private D-Bus+Xvfb/PID+IPC/tmpfs/shm256; actual releases/installer/public fixture key RO/private OUT RW, no host usr/lib/etc/run/home/build/prefix/display/audio/GPU/socket mounts. Neither OS image nor prefixes were rebuilt. Earlier01072/73-check consumers remain history. Shared-kernel OCI is not fresh bare-metal/Ubuntu24/general portability/hardware RT/Original proof; the separate auxiliary-host private-TLS fixture above is not this clean closure.

Safety checks available for parent/developer verification:

```bash
python3 -m unittest discover -s tests -p test_import_assets.py
python3 packaging/tests/safety.py
python3 updater/tests/safety.py --updater build/updater/c4-updater
```

The new X11 regression is registered only when CMake discovers **both Xvfb and xvfb-run**; it is omitted otherwise, not counted as passing/skipped:

```bash
python3 tests/test_native_window.py \
  --runtime ./build/citroen-c4-robot \
  --xvfb-run "$(command -v xvfb-run)"
ctest --test-dir build -R '^native-x11-window$' --output-on-failure
```

It forces `SDL_VIDEODRIVER=x11` and software GL, uses temporary game/config/cwd and checks actual three-frame P6 output640×480 with921,600 RGB bytes. It does not use original assets or establish hardware/VRR/input/fullscreen/pixel-parity behavior; this wrapper isolates config/game data, **not** the full inherited environment/network. Unsupported swap-interval requests warn/continue rather than aborting the inspection runtime; this never means unsupported VSync was successfully changed. Parent final X11 execution is recorded separately in PROGRESS.

Recorded package evidence: `work/reports/signed-release-smoke.json` uses temporary Ed25519 keys and genuine native ELF packages with offline test versions0.1.0/0.1.1, then activation/update/rollback to0.1.0. It proves that narrower authenticated local path, not live GitHub service, public signing identity, full GUI self-update or clean-machine portability. Native reducer traces are in `work/reports/game-logic-smoke.json`; no world/scheduler/gameplay integration is inferred.

They complement, not replace, native GUI/runtime/rendering/original-behavior and sanitizer tests. Never include `work/original`, unpacked PEs, extracted scripts, original decompilations or copyrighted media in releases. Normal installation/update should not need root; use XDG user directories and a selectable user-owned root.

## Remaining work and legal boundary

Full original lifecycle/game states/timing, robot animation/transformation/movement, physics/collision/camera, world triggers/objectives/progression, audio/saves/menu behavior must be recovered and validated before calling this a port. OpenGL compatibility, Vulkan raster/PBR, RT reflections/shadows/GI, modern display/quality profiles, Turkish/English GUI, hardware-based recommendations, rollback/self-update and packaged one-click installation remain tracked with their full acceptance criteria.

No license grant for original game assets or Acknex middleware is inferred. Users supply legally owned data; do not redistribute it, blindly translate pseudocode, bypass copy protection or infer Turkish in-game text from the installer filename. Open-source dependency licensing and engine interface reuse require review before a public release.

## License

Source-available, all rights reserved: see [LICENSE](LICENSE) and [CONTRIBUTING.md](CONTRIBUTING.md). The license covers only this project's code; original game data, media and Acknex middleware belong to their owners and are never included.
