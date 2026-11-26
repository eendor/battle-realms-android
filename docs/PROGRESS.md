# Native Android port progress

## Resumption audit, 2026-11-26

Phase 1 already had read-only H2O, SAM/BRE, TTS, WBR, LMS, LSK, LWT, UI, WAV, AI profile, script export and XLSX inspection code. The installation inventory contains 121 loose files and 39,145 H2O members. The workbook export contains 201 sheets. IDA Pro 9.5 completed x86 autoanalysis of both desktop executables. Databases and assembly listings remain local in docs/re. The app and engine directories were empty.

The cached NDK r28c Windows archive measures 748,118,221 bytes and has SHA-1 086bba43ff2f5eb0e387b15c8278bb4e0d89ba1d. The extracted compiler is available. Android SDK 35 and Build Tools 35.0.0 are installed. ADB listed zero devices at this audit.

Skirmish takes priority. The current gate checks multiplayer terrain, character meshes, skeletons, skin weights, all AI profiles, one or more resources in each other folder and the balance workbook. Campaign mission execution is deferred. No gameplay or FPS gate has been signed off.

## Phase 1 verification

On 2026-11-26 the full unittest discovery run passed 18 tests (47.153 s). It covers each of the nine folders, all 97 multiplayer map terrain sections, the active tile references on Crescent Island, three Dragon mesh/skin/idle/walk joins, two building meshes, AI profile parameters, script export metadata, UI, sound and deterministic workbook conversion. CMake/Ninja and NDK r28c linked libbr_dcl.so at API 24; llvm-readelf confirmed ELF64 AArch64. The asset-discovery verification gate passed. Open field semantics are listed in the individual format notes.

Phase 2 uses Option B, C++20, SDL2, Android NDK and OpenGL ES 3. The first viewer will open a multiplayer map through a SAF tree and resolve its terrain and character resources on-device.
