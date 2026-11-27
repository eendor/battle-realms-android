# Native Android port progress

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

