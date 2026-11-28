# Battle Realms for Android (native ARM64 port)

A clean-room, native `arm64-v8a` Android engine that plays Skirmish using the data files from your own copy of **Battle Realms: Zen Edition**. It does not emulate the Windows game: the terrain, models, animation, simulation, AI, audio and HUD are reimplemented in C++20 on OpenGL ES 3 and SDL2.

> **No game content is included.** This repository contains only original code, tools and documentation. You need a legally owned Battle Realms installation, for example from Steam. The APK reads your files at run time, and nothing from them is bundled, converted into the repository, or uploaded. Battle Realms is a trademark of its respective owners; this project is unaffiliated.

## Architecture

| Part | Where | What it does |
| --- | --- | --- |
| Asset readers | `engine/archive.cpp`, `landscape.cpp`, `models.cpp`, `interface.cpp`, `workbook.cpp` | CRC-checked H2O archives, BRE/SAM maps (terrain grid, starts, rice, placed props, preview), TTS tilesets, LMS meshes, LSK skeletons, LWT weights, LMD descriptors (Serpent nested buildings, Wolf multi-piece buildings, unit head/weapon attachments), UVA atlases, TGA, and `Battle Realms.xlsx` as OOXML |
| Rules | `engine/rules.cpp`, `catalog.cpp` | Units, buildings, weapons, battle gear, abilities, training paths, starting towns and armies, team colours, all from the workbook |
| Simulation | `engine/sim.cpp`, `nav.cpp`, `ai.cpp` | Deterministic 20 Hz world: peasants, rice and water, unit alchemy, stamina, Yin/Yang and Zen Masters, combat, fire, fog of war, grid pathfinding, and profile-driven skirmish AI from `AIProfiles/*.ini` |
| Renderer | `engine/renderer.cpp` | GLES 3 terrain array textures, GPU-skinned units, map props, stencil planar shadows, hemisphere and sun lighting, animated water, MSAA |
| App | `app/` (Gradle, SDL2, JNI) | Native title and skirmish setup screens and a touch-first HUD drawn from your `Interface.H2O` art. Also mouse and keyboard, Android audio, and asset access by app folder or Storage Access Framework |
| Tools and tests | `tools/`, `tests/` | Python format inspectors, a workbook exporter, the device gate (`check_android_game.py`), the asset pusher, the model contact-sheet renderer, and native host checks |

File formats and every proven-versus-provisional rule are documented in `docs/`: `LEVELS.md`, `MODELS.md`, `TERRAIN.md`, `SIMULATION.md`, `CONTROLS.md`, `WORKBOOK.md` and `re/`. The milestone log is `docs/PROGRESS.md`.

## Milestones

| Tag | Milestone |
| --- | --- |
| `v0.1-phase1-assets` | Every asset folder and the workbook parse with zero failures; formats documented |
| `v0.2-phase2-viewer` | ARM64 Skirmish map viewer: textured terrain, skinned units, touch camera, SAF asset library |
| `v0.3-skirmish-playable` | Deterministic simulation, combat, fog of war and AI; live 1v1 Skirmish on Android with the touch HUD, audio and a device gate |
| `v0.4-hud-and-units` | HUD and native menus from the original Interface art, map props and shadows, Wolf buildings, unit heads and weapons, melee against buildings, and a gate passed on a physical phone |

Measured on a physical phone (Mali-G76, 2400 × 1080, 4× MSAA): median 60 FPS. An unattended AI-vs-AI match runs to victory with audio and every touch check passing.

## Supply your own game files

The app looks for an unmodified Battle Realms installation folder: the one containing `Levels/`, `Models/`, `Terrain/`, `Textures/`, `Interface/`, `Sound/`, `Effects/`, `AIProfiles/` and `Battle Realms.xlsx`. Either:

1. **Copy it to the app's folder with adb.** This needs no picker. Only missing files are pushed, and it can be rerun:
   ```sh
   python tools/push_assets.py -s <device-serial>
   ```
   Files go to `/sdcard/Android/data/org.battlerealms.skirmish/files/`. The script expects this repository to sit inside the game folder, as `<game>/android_port`.
2. **Or choose the folder on the device.** If the app folder is empty, the launcher asks for the game folder through the Storage Access Framework and remembers the grant.

## Build and install

Requirements:
* Android SDK with NDK and CMake;
* JDK 17;
* Python 3;
* Ninja and a host C++20 compiler (MinGW-w64 or Clang) for the host checks.

```sh
python tools/build_android.py            # fetches SDL2 2.32.10 (checksum-verified) and runs Gradle
adb -s <device-serial> install --no-streaming -r app/build/outputs/apk/debug/BattleRealms-debug.apk
```

The APK targets `arm64-v8a` with minimum SDK 24 and target SDK 35.

### Checks against your installation

```sh
cmake -S engine -B build/host -G Ninja && ninja -C build/host check_models check_skirmish check_rules check_sound check_match model_audit
build/host/check_models <game>                 # every model, prop, Wolf building and HUD record
build/host/check_skirmish <game> --verify-multiplayer
build/host/check_match <game> scenario         # economy, alchemy, gear, Zen Master, victory
build/host/check_match <game> melee            # a Swordsman destroys an enemy building
build/host/check_match <game> crash 12         # invalid coordinates and 12 AI matches
python -m unittest discover -s tests
python tools/check_android_game.py -s <device-serial>   # menus, touch HUD, match to victory, FPS, audio
python tools/model_audit.py                    # contact sheets into the ignored generated/
```

Screenshots, contact sheets and logs go to the ignored `generated/` folder and are never committed.
