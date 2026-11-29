# Native Android port progress

## Current gate

### Gameplay engine Pack 1 (2026-11-29)

Implemented and verified the generic combat and order mechanics: a repeating two-waypoint Patrol (including combat interruption and resumption), independent guard posts/leashing, stationary Stand Ground reactions, directional damage and defender facing, weapon-radius splash with per-target falloff and nav-safe knockback/stagger, and construction/damage/collapse/ruins states with adjacent fire propagation. The HUD now uses the existing Patrol art only for its actual command and shows selected route endpoints; the Force control remains a separate text control. The renderer draws collapse/ruins procedurally and uses the loaded damaged texture where available; original authored model-state animation is not decoded by this change.

* Baseline `c189e4d`: new combat assertions failed before implementation (side/rear damage, facing, splash, displacement, patrol, guard return and fire spread). The expanded `check_features` suite subsequently passed, including patrol combat/resumption and lifecycle expiry. All required host gates passed: `check_models` reported **0 model warnings**, `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 matches reached victory), and `check_features`. Python discovery passed 18/18 tests in 50.364 s.
* Signed asset-free ARM64 APK: `app/build/outputs/apk/debug/BattleRealms-debug.apk`, 4,104,575 bytes, SHA-256 `f9b30da17c49502c098643de238f56c896ae25100b5c1c262be2e2efbb0b5ce0`; APK Signature Scheme v2 verified, only `arm64-v8a` native libraries, zero APK asset entries. The build script recreates the APK output to prevent orphaned bytes from earlier bundled builds.
* Physical ARM64 phone `SS7TX4VWVCZ9ZLVW`: the final asset-free installation passed the native menu audit, all HUD interactions (including the Patrol waypoint and long-press control group), and the unattended match at 12x simulation speed. Victory after 10.2 simulated minutes, kills 32/6, 53 audio clips decoded and 1,175 played, output device open, 12 frame windows at median 60.1 FPS (minimum 41.4 FPS). The phone reported cutout insets `93,0,0,0` in its 2400×1080 landscape viewport. This final audit exercised 100% HUD scale through Setup, and the six requested screenshots plus Setup and victory were inspected. Evidence is in ignored `generated/pack1-phone-edge100/`, `generated/pack1-phone-edge100-audit/`, and `generated/pack1-layout-audit-100.jpg`. The gate uses timestamped log markers to tolerate rolling log buffers; the previous byte-offset monitor missed a control-group event that succeeded on direct retest. Game data remains external to the APK; the original installation was read-only. Audible quality was not manually assessed.
* Remaining: generic abilities, persistent corpses and companions, renewable economy and expanded cavalry/AI, mission triggers and persistence (Packs 2–5). Their baseline code and tests are not credited as completion.

The immersive landscape HUD reserves the physical display cutout only, plus viewport-relative edge padding (about 12 px top, 16 px bottom, 14 px on either side at 2400×1080). It does not reserve hidden status/navigation bars or system gesture margins. At the default 100% HUD setting the unit size is 25% larger than the initial 80% audit on this phone. Layout reserves explicit space for command captions, costs, selection headers and portrait rows; panel borders stay inside their assigned rectangles. The device gate uses the real Setup scale control, checks the actual rendered touch rectangles against the cutout and other controls (except portraits intentionally contained by their card), and captures screenshots at each audited state. All host gates were repeated after the gameplay and initial layout corrections and passed, including 18/18 Python tests.

### Prior foundation gate

All six phases have a passing automated gate on an API 27 ARM64 emulator at 960 × 540. The signed `arm64-v8a` debug APK runs a complete 1v1 Skirmish on the device using the touch HUD, live simulation, Fog of War and audio decoded from the player's own Sound archives. These items are still open:
* A physical-handset performance run.
* An audible audio check: the emulator ran with `-no-audio`, so SDL opened a silent output device.
* The provisional rules listed in docs/SIMULATION.md.
* Campaign missions.

## Resumption audit, 2026-11-26

Phase 1 already had read-only H2O, SAM/BRE, TTS, WBR, LMS, LSK, LWT, UI, WAV, AI profile, script export and XLSX inspection code. The installation inventory contains 121 loose files and 39,145 H2O members. The workbook export contains 201 sheets. IDA Pro 9.5 completed x86 autoanalysis of both desktop executables. Databases and assembly listings remain local in docs/re. The app and engine directories were empty.

The cached NDK r28c Windows archive measures 748,118,221 bytes and has SHA-1 086bba43ff2f5eb0e387b15c8278bb4e0d89ba1d. The extracted compiler is available. Android SDK 35 and Build Tools 35.0.0 are installed. ADB listed zero devices at this audit.

Skirmish takes priority. The current gate checks multiplayer terrain, character meshes, skeletons, skin weights, all AI profiles, one or more resources in each other folder and the balance workbook. Campaign mission execution is deferred. No gameplay or FPS gate has been signed off.

## Phase 1 verification

On 2026-11-26 the full unittest discovery run passed 18 tests (47.153 s). It covers each of the nine folders, all 97 multiplayer map terrain sections, the active tile references on Crescent Island, three Dragon mesh/skin/idle/walk joins, two building meshes, AI profile parameters, script export metadata, UI, sound and deterministic workbook conversion. CMake/Ninja and NDK r28c linked libbr_dcl.so at API 24; llvm-readelf confirmed ELF64 AArch64. The asset-discovery verification gate passed. Open field semantics are listed in the individual format notes.

Phase 2 uses Option B, C++20, SDL2, Android NDK and OpenGL ES 3. The first viewer will open a multiplayer map through a SAF tree and resolve its terrain and character resources on-device.

## Phase 2 build and host verification

The Gradle debug APK is at app/build/outputs/apk/debug/BattleRealms-debug.apk. The build completed with r28c and SDL 2.32.10. Build Tools 35 apksigner verified its v2 signature. aapt reported minimum SDK 24, target SDK 35 and GLES 3.0. Both libmain.so and libSDL2.so are ELF64 machine 183, and the APK has no imported game data.

The launcher lists maps from a user-selected SAF tree. The C++ loader checked Crescent Island at 65 by 65, resolved its terrain texture layers, and decoded five textured model assets. The host check inspected 512 Peasant triangles, 455 Archer triangles, 554 Chemist triangles, 391 Dojo triangles and 332 Peasant Hut triangles. Idle and walk sampling produced finite, changing vertex positions for all three units. The three units and two buildings are viewer examples placed on dry ground; original map object spawning is pending.

Device gate remains open. On this AMD Windows host an API 25 ARM64 guest reached ADB, then Android runtime services restarted before it could run the viewer. The initial API 27 emulator configuration failed during virtual audio device initialization. Evidence for device rendering, touch and sustained frame rate is still required before Phase 3.

## Phase 2 device verification, 2026-11-27

The 18 Phase 1 tests passed again in 81.501 seconds. The rebuilt host reader checked all 435 team starts in 97 maps against their interpolated elevations. The viewer now opens at an authored start. Crescent Island's native load resolved 109 texture layers and all five models with three working idle/walk rigs.

The NDK zip matched the recorded SHA-1 on a fresh read. The debug APK at this checkpoint has SHA-256 `23619d029c1114f1ee17aff226f13cba174e806aaed56d3e91e35ba38400f27f` and passed APK Signature Scheme v2 verification. An API 27 ARM64 test device accepted an earlier debug build. Emulator 34.2.16 with the virt machine and host GPU now reports an ARM64 guest and OpenGL ES version 196609. The device test launches from the saved SAF grant, selects a Peasant, injects two-finger gestures and captures the resulting frames. The run and frame-time check are pending.

### Passed on ARM64

The debug APK with SHA-256 `1cfff6190fbc39f510421763542407e36e9962a675ca52ddd3e9c26d6f863fe0` displayed Crescent Island from the external SAF tree on the API 27 ARM64 emulator. The 65 × 65 map used 109 terrain layers and five real models. The test selected the Dragon Peasant, detected animated units with a stationary camera, panned to world (42.650, 98.924) and pinched from a camera extent of 10.000 to 6.061. The four complete five-second windows after the gestures measured 50.5, 51.1, 51.1 and 50.6 FPS, with 95th-percentile frame times of 31.9, 33.1, 33.2 and 32.4 ms. The renderer reported GLES 3.1 on the host Radeon RX 580 through Android Emulator's GLES translator. Run ID `71923b1050f047b0b71974cd50f23dfc` and the four screenshots are in the local ignored `generated/device-gpu/` directory.

The first device run exposed a texture-array mipmap error in the emulator driver. The reader now builds and uploads separate mip levels. Visual inspection also revealed that each terrain texture covers four heightmap cells. The renderer uses that footprint, a ground-conforming selection ring, normalized clip key times and GPU skinning. The C++ checks cover every multiplayer map's UV footprints and both halves of idle animation.


## Phases 3 and 4: Skirmish simulation, 2026-11-28

`engine/sim.cpp`, `nav.cpp`, `catalog.cpp` and `ai.cpp` implement a fixed 20 Hz deterministic simulation driven by Battle Realms.xlsx. Walk and run speeds come from the root motion in the LSK skeletons, unit radii and building footprints from the meshes, and terrain composition from the TTS tilesets. docs/SIMULATION.md lists each source and the provisional rules.

`check_match <game> scenario` passed in 1.8 s. It covers peasant spawning, rice and water deposits, Dojo and Target Range construction, a Spearman (tier 1) and a Dragon Warrior (tier 2), stamina drain and recovery, ×1.25 / ×0.75 high-ground multipliers, Fire Arrows bought and fired, Otomo summoned, and victory. `check_match <game> match` passed headless AI-vs-AI 1v1s with no softlock, bounded entities and a winner in every case:
* ten clan and seed combinations on Crescent Island;
* seven other two-player maps, the longest being Ambush at 24 minutes.

Bugs fixed during the sweep:
* unit and building type IDs colliding in AI candidate searches;
* a travel livelock on unreachable rice;
* separation crowding at shorelines;
* string pulling that grazed blocked corners (replaced with an exact cell traversal).

## Phases 5 and 6: native game, touch HUD and audio, 2026-11-28

`app/src/main/cpp/game.cpp` runs the match live. The simulation steps at 20 Hz with interpolated rendering at the display rate. Units are skinned on the GPU with idle, walk, run, attack, harvest, build and death clips. The view also shows team rings, health and stamina bars, projectiles, the GPU Fog-of-War texture, rice plants, a placement ghost, corpses and startled birds. The HUD is drawn natively with a glyph atlas rasterized by Android's own font engine.

The HUD implements every control in AGENTS.md Section 5, documented in docs/CONTROLS.md. The setup screen (LibraryActivity) chooses the map, both clans, the opponent AI profile, HUD scale, left-handed layout and twist rotation. Pause, restart and the victory/defeat overlay are native. Audio uses SDL's Android backend and SDL's Microsoft ADPCM WAV decoder. `engine/sound.cpp` resolves music from Data_Music, unit voice replies from Data_UnitSpeechFXEvents, weapon impacts from Data_WeaponSFX and clan effects and speech from Data_ClanSFX. `check_sound` confirmed voices for 57 of 58 clan units and 74 archive members.

### Device gate

`python tools/check_android_game.py --serial emulator-5554` passed. Emulator 34.2.16 used AVD br-virt27 with `-gpu host -feature GLESDynamicVersion -qemu -machine virt -port 5554`. Without the feature flag the guest is capped at GLES 2. The renderer reported OpenGL ES 3.1 through the emulator translator on a Radeon RX 580.

* The APK has SHA-256 `78e8b69909c84ba9c968ff681c3b7a3675de5090c066104f7c12a6602dec8bd9`. It passes APK Signature Scheme v2 with minimum SDK 24, target 35 and native code `arm64-v8a`. `libmain.so` is ELF64 AArch64. It was installed with `adb install --no-streaming -r` after `sys.boot_completed=1`.
* The match loaded from the saved SAF grant in 8.4–9.4 s with 69 models.
* **Touch phase (human side idle):**
  * the All Army finder and the Box toggle;
  * marquee selection of five peasants, then a smart context tap that issued a Move;
  * Stop, Run, Guard, then Attack-Move with a ground tap;
  * control group 1 assigned by long-press and then tapped;
  * the Build tray opening a placement ghost;
  * a minimap jump, the Idle Peasant finder, and Pause/Resume.
* Each touch check matched the native `hud_tap`, `selection` or `command` log line produced after the injected input.
* **Match phase (AI on both sides, 6× simulation speed):** Dragon (Kenji) beat Serpent (Shinja) at 14.4 simulated minutes, 46 kills to 8.
* **Audio:** 60 clips were decoded and 1,798 voices played on SDL's silent device.
* **Frame rate:** 31 five-second windows had a median of 43.8 FPS, a minimum of 24.4 (during 6× simulation) and a maximum of 52.0.
* The screenshots and the native log are in the ignored `generated/final-skirmish/` directory.

Host checks rerun on this build:
* 18 Phase 1 Python tests;
* `check_skirmish` and its 97-map verification;
* `check_rules`;
* `check_sound`;
* the `check_match` scenario and match.

Next steps:
* A physical-handset run for the 60 FPS target and an audible audio check.
* Trace the rice plant yield field (`+0x90`) and the other provisional rules.
* Lotus and Wolf gear acquired through non-building rules, and magic objects.
* Watchtowers, horses and stables.

## HUD v2: original Battle Realms art, natural touch and asset fixes, 2026-11-28

The HUD now draws from the player's own `Interface/Interface.H2O` at run time. `app/src/main/cpp/skin.cpp` resolves the game's UVA records by name, and `engine/interface.cpp` parses them. Nothing is bundled. Each clan gets its own console art: resource slots from the left console backing, the minimap inside the right backing's map frame, the selected-unit card on the middle backing under its roof, original order and building buttons, painted unit portraits, the clan crest, digit tiles for the control groups, and the in-game menu button plates for the pause and victory overlays. docs/CONTROLS.md lists every record used.

Touch changes:
* a one-finger drag on the world is always a marquee; the Box toggle and the 150 ms hold are gone;
* two fingers pan, pinch and twist;
* the bottom-right grid changes with the selection;
* stances, Force-Move and the hold-to-add pill moved to a collapsible Orders drawer;
* the card's portrait grid focuses one unit on tap, or keeps one type on double-tap;
* every order shows expanding green or red ground rings, a dropping console arrow and a minimap flash.

Asset fixes:
* The five Serpent buildings now load. Their descriptors nest a `*_Building.lmd` naming differently spelled meshes, and two materials name renamed textures.
* Rice uses the game's own crop sprite, `Textures/World/Rice.UVA`, on crossed alpha-tested quads instead of flat discs.
* Rice-field buildings, which have no mesh in the game, no longer warn.

docs/MODELS.md has the evidence for each fix.

### Checks

* New `check_models`:
  * no Dragon, Lotus or Serpent model warnings;
  * the five Serpent buildings are textured;
  * the 512 × 512 rice sprite builds;
  * 58 portraits, 100 building icons and 131 gear buttons resolve.
* Reran after the changes: `check_skirmish --verify-multiplayer` (97 maps), `check_rules`, `check_sound`, the `check_match` scenario, 20 headless Dragon-vs-Serpent seeds, and the 18 Python tests.
* `tools/check_android_game.py` on emulator-5554 (API 27 ARM64, virt machine, host GPU) wrote to the ignored `generated/hud-v2/`:
  * Every touch check passed: Army finder, one-finger marquee, portrait-grid focus, smart context tap, Stop, Run, Orders drawer and Guard, Attack-Move, control group long-press and tap, Idle finder, Build tray, minimap jump, and pause/resume.
  * The unattended match ended with Serpent beating Dragon after 25.8 simulated minutes; 68 clips were decoded and 3,031 played.
  * Median frame rate was 32.9 FPS, minimum 13.0, during the 6× simulation.
* The placement-ghost step was skipped because the tray's buttons weren't in the logged layout when it ran.
* The order-ripple screenshot didn't catch the ripple.

### Open: intermittent native crash in unattended matches

Two of four unattended emulator matches stopped at about 6 simulated minutes with `game_failed reason=vector`, an uncaught libc++ `std::vector` exception. Both happened just after the first Yin/Yang points were awarded. The other two ran to victory (12.0 and 25.8 minutes). Twenty headless seeds with the same setup never crash, so the fault is probably on the app side, not in the simulation.

`Map::at` now throws a descriptive range error, and each frame stage (ai, sim_step, events, layout, draw_world, draw_hud) prefixes any exception with its name. The next failure will say where it happened. Whether the crash predates this HUD work is unknown.

Next steps:
* Reproduce the crash with the stage tags and fix it.
* Assemble the multi-piece Wolf buildings.
* Make the placement-ghost and ripple screenshots deterministic.
* Run on a physical handset.

## Graphics, Wolf buildings, native menus and a physical-phone gate, 2026-11-28

### Bugs fixed
* **`game_failed reason=vector`.** Before f33d719, `Map::at` was `tiles.at(...)`. libc++'s `vector::at` throws `out_of_range("vector")`, the exact crash text, for any negative or past-the-end cell. In C++, converting a NaN or infinite coordinate to `int` is undefined. The app also consumes the world RNG on visible deaths (the death-voice roll), so its matches follow trajectories the headless seeds never reach, and the first kill is also the moment the first Yin/Yang points are awarded. The fix has three parts:
  * Every world-to-cell lookup goes through NaN-safe `tileOf` / `Grid::cellOf`, and `Map::floor` ignores non-finite input.
  * `World::sanitize` runs each tick. It clamps units pushed off the map by separation and repairs non-finite positions onto the nearest open cell, counting each repair in `World::repairs()`.
  * Regression test `check_match <game> crash 12`:
    * NaN, infinite, negative and past-edge probes against every lookup;
    * a forced NaN and an off-map unit, both repaired on the next tick;
    * 12 AI-vs-AI seeds across all four clans that replay the app's RNG consumption. Every seed passed its first Yin/Yang award (196–445 s); 11 reached victory, with 0 repairs needed.

  The original crash was never reproduced. Two new emulator matches and the 12 seeds ran clean, so this is hardening against the most likely cause, proven by the regression test rather than a captured repro.
* **Dojo card crash.** `drawCard` looked up the trainee's entity id (`Entity::training`) as a unit type. Selecting a dojo mid-training threw `map::at` or named the wrong unit. The new Dojo panel resolves the trainee's recipe instead.
* **Wolf buildings** now render their real meshes. docs/MODELS.md describes the assembly; `check_models` requires all of them to assemble.

### 3D fidelity
* Map props (trees, rocks, ruins) are decoded from 56-byte object records: 8,183 placements on 97 maps. They resolve to meshes through `Data_StaticObjects` / `Data_Objects`; all 147 placed kinds resolve. See docs/LEVELS.md.
* Planar directional shadows are drawn under units, buildings and props, using a stencil so overlapping shadows never double-darken.
* Lighting: a warm sun plus hemisphere ambient. A rim light in the player's color comes from the workbook's `Data_TeamColors` (blue for the player, red for the opponent). The workbook proves the colors; texture alpha has no team-color mask, so where the color is applied is a port choice. Distance haze is lighter and model saturation slightly raised.
* Water: scrolling ripples, a sun glint, a depth tint and shoreline foam. Each vertex carries its water depth so the shoreline fades in alpha.
* Filtering:
  * 4× MSAA, with a fallback when the device refuses it;
  * anisotropic filtering where the extension exists;
  * terrain layers box-filtered to 256 px, replacing nearest-sampled 128 px layers.

### HUD and menus
docs/CONTROLS.md covers:
* the native title, skirmish setup, loading, pause, victory/defeat, Dojo and build tray screens, all drawn from Interface.H2O `Uvas/Menu` records;
* half-size control-group chips;
* the minimap frame crop fix and the solid viewport outline.

The launcher reads game files from the app's own external folder, so a device can be prepared with `tools/push_assets.py -s <serial>`, which pushes only missing files and fixes folder permissions.

### Model audit
`tools/model_audit.py` composes labeled contact sheets in the ignored `generated/model-audit/`. The CPU rasterizer is `tests/native_model_audit.cpp`; it uses the in-game camera pitch and the same lighting. Rendered this session:
* `dragon-buildings.png` (14 models), `serpent-buildings.png` (34), `lotus-buildings.png` (13) and `wolf-buildings.png` (13, all assembled);
* `props-and-trees.png` (94).

The unit and Zen Master sheets were not generated in this session. Run them locally with `python tools/model_audit.py --groups dragon-units,serpent-units,lotus-units,wolf-units`.

### Checks
Host, rerun on the final code:
* `check_models`: 0 warnings, Wolf assembly and props required;
* `check_skirmish --verify-multiplayer` (97 maps), `check_rules`, `check_sound`;
* `check_match scenario` and `check_match crash 12`;
* 18 Python tests.

**Physical phone.** Xiaomi M2101K7BG, Android API 36, Mali-G76, OpenGL ES 3.2, 2400 × 1080 at 440 dpi, 4× MSAA plus stencil:
* The APK, rebuilt for arm64-v8a, was installed with `adb install`. 2.4 GB of assets were pushed to the app folder.
* `tools/check_android_game.py -s <phone> --audit-only` walked the normal launcher: title → setup → Begin Battle → HUD. It also covered the Idle-finder close-up with wheel zoom, the build tray, sending a peasant into the Dragon Dojo and selecting the Dojo with its training panel, and pause and resume. It wrote `generated/visual-audit/01`–`07`.
* `tools/check_android_game.py -s <phone> --skip-audit --speed 8` passed every touch check: Army finder, one-finger marquee, portrait focus, smart tap, Stop, Run, the Orders drawer and Guard, Attack-Move, control group long-press and tap, Idle finder, build tray and placement ghost, minimap jump, and pause and resume.
* The unattended match ended with Serpent beating Dragon at 19.7 simulated minutes, kills 19 / 50. Audio decoded 58 clips and played 2,444 on an open output device. Over 30 frame windows the median was 60.4 FPS and the minimum 54.2, with 8× simulation.
* The match loaded in 1.4–2.4 s.
* `08-victory-screen.png` shows the Defeat variant, because the player side lost. The Victory variant (winner star) was not captured.

Next steps:
* Capture the Victory variant.
* Show the Dojo recipe row in tighter cards.
* Use `ShadowShape` / `ShadowLength` for prop shadows.
* Effect emitters (fireflies, butterflies).
* Wolf construction and ruins attachment states.

## Unit heads and weapons, animation timing, melee against buildings, 2026-11-28

### Fixes
* **Missing heads, hands and weapons.** Unit bodies leave out the head, forearms, hands and calves, and every hat, weapon and carried item is a rigid attachment. `ModelLibrary::attach` now decodes the descriptor's attachment records: parent bone, own-skeleton flag, pivot bone, initial-attachment flag. It places each piece with the LSK bind pose and skins it to its parent bone; docs/MODELS.md has the details.
  * Peasants show the bucket only while fetching water and the rice pack only while carrying rice. Their sickle moves to the belt while the rice pack is in hand.
  * `W_Hurler` falls back to its matching `_LP` mesh/weight pair, so it is skinned with head and weapon.
  * `check_models`: 0 warnings.
  * Contact sheets for every unit and Zen Master in all four clans (Dragon 19, Serpent 21, Lotus 21, Wolf 18) are in the ignored `generated/model-audit/`. Each shows its head and its weapons or items.
* **Animation timing.** Clip durations are real seconds (frames at 30 fps, keys normalised 0–1), so per-clip playback was already right. Three fixes:
  * The animation clock now advances with the simulation speed. At 6–8× it ran at 1×, so units glided while barely moving their legs.
  * Walk and run clips are scaled by the terrain speed factor, so feet follow the ground.
  * Long attack clips are fitted into the sim's 0.9 s swing window instead of being cut halfway: the Spearman's swing is 1.93 s.

  `Battle_Realms_F.exe` has a user `GameSpeed` setting (a 0–10 value, also sent to multiplayer games as `sgamespeed`). Its mapping to the tick rate is not decoded, so no faster default is assumed. The `*TimeScaleMultiplier` strings belong to Battle Gear abilities (Data_Abilities), not to a global rate.
* **Unit scale.** The workbook has no model scale, so models stay 1:1, the PC proportion (peasant 2.0–2.3 u, Peasant Hut 5.0 u, Dojo 5.5 u). Phones now start the camera closer: about 4.2 u of half-height per inch of screen height, clamped to 9–15 u.
* **Build tray.** The unit card and portrait grid are hidden while the tray is open, so no building button is covered.
* **Melee units never hit buildings.** Units stopped short of the approach point while range was measured to the footprint edge, so 0.5 u swords never swung. The new rule is in docs/SIMULATION.md. `check_match <game> melee` passes (a Swordsman destroys a 650 hp hut in 165 s), and the same test fails on the old rule.

### Checks
Host, all passing:
* `check_models` and `check_skirmish --verify-multiplayer`;
* `check_rules` and `check_sound`;
* `check_match` scenario, melee, `crash 12`, and a full 1v1 (Dragon won at 21.4 min);
* 18 Python tests.

Phone (`SS7TX4VWVCZ9ZLVW`):
* The arm64-v8a APK built and installed. At first the USB link kept dropping (adb `waiting for device`, truncated `screencap` streams). Once it held, `check_android_game.py --audit-only` passed end to end.
* The match loaded from the native menus in 1.96 s at 60 FPS.
* The run captured fresh `generated/visual-audit/03-ingame-hud.png` (closer default camera, peasants with heads and hats), `04-unit-closeup.png` (hats and sickles in hand) and `05-build-tray.png` (tray unobstructed, unit card hidden).
* It also recaptured 01, 02, 06 and 07.

## Complete port: PC-accurate models/shaders, full HUD & menus, 2–8P Skirmish, Campaigns, LAN & bundled APK, 2026-11-28

### In-APK complete game bundling
* `GameFolder.java`, `LibraryActivity.java`, `MapActivity.java`, and `app/src/main/cpp/platform.hpp` support `BUNDLED` assets under `assets/game/` via `AssetManager.openFd` + `funopen64`/`pread64` zero-copy sub-file streaming (`fileFromRange`), with no folder picker or disk extraction required on launch.
* `app/build.gradle` (`noCompress` for `.h2o/.H2O/.xlsx/.tts/.ini/.wbr/.dll`, `-PbundleGameFiles=true`), `app/gradle.properties` (`-Xmx4096m`), and `tools/build_android.py --bundle` stage all 123 Battle Realms game files (`2,500.35 MiB`) uncompressed into the gitignored `build/bundled-assets/game/` directory and package them into `BattleRealms-debug.apk`.

### PC-accurate 3D models, attachments & team-color mask rendering
Verified against `Battle_Realms_F.exe` (`game.asm`):
* `engine/models.cpp`:
  * Fixed attachment placement to use `rig.bind[rec->parent]` (fixes Master Warlock, Hurler, Garrin, Powder Keg Cannoneer, Monk).
  * Decoded the LMD `bs1` LOD visibility bitset after `f[0..10]` and filtered attachments by active LOD bit (`1u` for `_HP`, `2u` for base), removing duplicate heads/limbs on `_HP` units (Chemist, Geisha, Longtooth, Necromancer, etc.).
  * Removed the heuristic `bindSpace` centroid override (fixes Longtooth spike and Serpent Cannoneer back banner).
  * Parented secondary root bones (`parent < 0 && i > 0`) to bone `0` (matching `sub_644333`) and hid idle-disabled combat attachments (`_rocket_hand`, `s_raider_torch`, `w_ballistaman_bolt`).
  * Added full-path `byPath_` lookup before basename fallback, mounted/special animation clips (`MntIdle`, `MntWalk`, `MntRun`, `MntMelee`, `MntMissile`, `Special`), team-color mask loading (`loadMask`), and `*_Damaged.tga` building textures.
* `engine/catalog.cpp` & `engine/renderer.cpp`:
  * Loaded `Models.H2O/TEXTURE/MASK_TEXTURES/*.tga` (`MaskTextureName_HighLOD`/`MaskTextureName`, `TeamTextureMaskNormal`/`TeamTextureMaskDamaged`) and implemented the PC multitexture mask modulation (`sub_679605`) on texture unit 3 instead of a uniform rim-light wash.
  * Fixed the inverted `view` vector sign (`-basis.zw * 0.76837491`), upgraded to 3-point lighting, and enabled damaged building texture/mask swapping at ≤50% HP.

### Complete gameplay mechanics (2–8P Skirmish, Horses, Towers, Battle Gear, Techniques & Magic)
* `engine/landscape.cpp` & `engine/scene.hpp`: Added `Map::maxPlayers`, `Map::Waypoint`, and `Map::findSpawns` parsing 40-byte `STATIC_OBJECT_SPAWNPOINT` records (recovers 13 spawns / 6 wild horses on Crescent Island and 316 horse herds across 97 maps).
* `engine/rules.cpp`, `engine/catalog.cpp`, `engine/sim.cpp`, `engine/ai.cpp`:
  * Full 2–8 player `MatchSetup::slots` with team alliances, 8 `Data_TeamColors`, Fog of War toggle, team victory detection, multi-player/ally-aware AI, and deterministic `World::stateHash()`.
  * Fixed all 10 Serpent Metal Shop battle gears (`SERPENT_METAL_WORKS` → `BUILDING_S_METALSHOP`), Lotus Brothers/Eat Peasant (`BUILDING_L_BROTHERSCRYPT`), Lotus ThirdTrain (`BUILDING_L_TRAININGYARD`), Wolf Druidess Blessing (`BUILDING_W_CAIRN`), and all 21 Keep Zen Masters' `DefaultBattleGear` + multi-ability `Entity::gearAbilities` + `SelectAbility`.
  * Loaded 72 `Data_Techniques` (`AssociatedBuilding`, `Cost`, `Time`, `Portrait`) with `BuyTechnique`.
  * Implemented wild horse spawning/fleeing, `TameHorse`, `MountHorse`, `Dismount`, Stables `storedHorses`, Watchtower `Garrison`/`Ungarrison`/`TowerPower` (+5 elevation/range, `FallDamage` on destruction), Town Square WotW `UpgradeBuilding`, building docking (Dragon Monument, Warlock Tower → Master Warlock, Necromancer Throne → Necromancer), `Demolish`, auto-healing Healers, timed `StatusEffect`s (`CreateMagicAtTarget`), and persistent `MagicZone`s (`MagicObject`).

### Campaigns & LAN Multiplayer
* `engine/campaign.hpp/.cpp`: Loads `Levels/Levels_Single.H2O`, `.lte` objectives/subtitles, and spoken dialogue cues (`Sound/Dialogue/*.H2O` via `Audio::dialogue()`) for **Kenji's Journey (Dragon — 12 chapters)**, **Kenji's Journey (Serpent — 8 chapters)** with Ch. 1A alignment choice, **Winter of the Wolf (11 chapters)**, and **Tutorials (4 chapters)**.
* `engine/net.hpp/.cpp`: Local-network multiplayer with UDP broadcast discovery (port `27960`), direct IP join, TCP 2–8 player lobby sync (port `27961`), and deterministic lockstep simulation (`kLockstepInterval = 3` turns + `stateHash` desync detection). Added `INTERNET`, `ACCESS_NETWORK_STATE`, `ACCESS_WIFI_STATE`, and `CHANGE_WIFI_MULTICAST_STATE` to `AndroidManifest.xml`.

### HUD, icon & menu overhaul
* `app/src/main/cpp/menu.cpp`, `chrome.cpp`, `game.cpp`:
  * Complete native Main Menu: **Campaign**, **Skirmish** (2–8P slots, Clan/Team/Town/Fog), **LAN Multiplayer** (discovery + direct IP keypad + Lobby), **Options**, **Quit**.
  * Fixed `buildable()` (restored all 4 WotW buildings; filtered out Rice Fields and 10 Serpent Reserved dummy entries), replaced transparent `Console_Progress_Bar_Empty` with `Console_Meter_Large`/`Console_Meter_Full` + `Console_Progress_Bar_Cover`, matched clan Silver icons for Lotus/Wolf, replaced Run's Haste icon with `Serpent_Button_Hobnailed_Boots`, fixed Yin/Yang socket alignment and square crest bezel, framed the bottom-right command cluster in clan console art, fixed Dojo recipe overflow, and added Build tray names/prereq messages plus Dismount, Ungarrison, TowerPower, Upgrade, Techniques, Demolish, Campaign objectives/dialogue/alignment UI, mounted horse rendering, building fire/smoke FX, and magic zone visuals.

### Verification
* Host checks (all passing):
  * `check_models`: 0 warnings, 8,183 props / 147 kinds, 58 portraits, 100 building icons, 131 gear buttons, all Wolf buildings assembled.
  * `check_rules` (155 units, 111 buildings, 58 training paths, 34 production slots, 132 battle gear entries) & `check_sound` (57/58 clan units voiced, 74 sound members).
  * `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 seeds to victory, 0 repairs).
  * `check_skirmish --verify-multiplayer` (97 maps, 435 authored starts, 15,736 rice placements).
  * `check_features`: `serpent_metalshop=10`, `heroes_with_gear=21`, `techniques=72`, 4P multiplayer (`wild_horses=6`, `spawns=13`), determinism, campaigns (`4` campaigns, `51` `.lte` goals), and TCP LAN loopback lockstep (`slot=1 synced=1`).
  * `model_audit.py --groups dragon-units,lotus-units,serpent-units,wolf-units`: all 79 units rendered cleanly and visually inspected in `generated/model-audit/`.
  * 18 Phase 1 Python unit tests (`Ran 18 tests in 6.026s — OK`).
* Android ARM64 bundled APK (`app/build/outputs/apk/debug/BattleRealms-debug.apk`):
  * Built cleanly with NDK r28c (`arm64-v8a`), size `2,505.77 MiB`.
  * `apksigner verify --verbose`: passed APK Signature Scheme v2.
  * Verified `123` `assets/game/*` entries (`2,500.35 MiB`), `0` compressed (`ZIP_STORED`), and ELF64 AArch64 (`machine=183`) for both `libmain.so` and `libSDL2.so`.
  * No physical Android device was connected via ADB at build completion (`adb devices` empty); ready to install directly onto an ARM64 Android phone/tablet with `adb install BattleRealms-debug.apk`.
