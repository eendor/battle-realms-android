# Battle Realms for Android (native ARM64 port)

[![Pre-release](https://img.shields.io/github/v/release/eendor/battle-realms-android?include_prereleases&sort=date&label=pre-release&color=orange)](https://github.com/eendor/battle-realms-android/releases/tag/v0.5-prerelease)
[![Platform](https://img.shields.io/badge/Android-ARM64%20(API%2024%2B)-3DDC84?logo=android&logoColor=white)](https://github.com/eendor/battle-realms-android/releases/tag/v0.5-prerelease)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](#architecture)
[![OpenGL ES 3](https://img.shields.io/badge/OpenGL%20ES-3.0%2B-5586A4?logo=opengl&logoColor=white)](#architecture)
[![SDL2](https://img.shields.io/badge/SDL2-2.32.10-17365D)](#build-and-install)
[![Modes](https://img.shields.io/badge/Modes-Campaign%20%7C%202--8P%20Skirmish%20%7C%20LAN-8B0000)](#milestones)
[![Download APK](https://img.shields.io/badge/Download-Pre--release%20APK%20(GDrive)-4285F4?logo=googledrive&logoColor=white)](https://drive.google.com/file/d/1zNhE2sGRxV9BQk9jhnwuqktvf2GaNK7x/view?usp=sharing)
[![Game Files](https://img.shields.io/badge/Download-Game%20Files%20ZIP%20(GDrive)-34A853?logo=googledrive&logoColor=white)](https://drive.google.com/file/d/1h8JFm51IHtbqGuicU9IwBGejsFtgOPKz/view?usp=sharing)

A clean-room, native `arm64-v8a` Android engine for **Battle Realms: Zen Edition** supporting **2–8 player Skirmish**, **Campaign Stories** (Kenji's Journey — Dragon & Serpent paths, Winter of the Wolf, Tutorials), and **LAN Multiplayer**. It does not emulate the Windows game: terrain, models, animation, simulation, AI, networking, audio, and the touch HUD are reimplemented in C++20 on OpenGL ES 3 and SDL2.

## Pre-release Build (Testing & Feedback)

Looking to test the latest `v0.5-prerelease` build on an ARM64 Android phone or tablet?
- **Download APK (Google Drive):** [BattleRealms-debug.apk (`v0.5-prerelease`)](https://drive.google.com/file/d/1zNhE2sGRxV9BQk9jhnwuqktvf2GaNK7x/view?usp=sharing)
- **Download Game Files (Google Drive):** [BattleRealms-Android-GameFiles.zip](https://drive.google.com/file/d/1h8JFm51IHtbqGuicU9IwBGejsFtgOPKz/view?usp=sharing) *(for lean/source builds or manual folder setup)*
- **Releases:** See [GitHub Releases](https://github.com/eendor/battle-realms-android/releases) for full pre-release notes and feedback checklist.

*(Requires Android 7.0 / API 24+ on `arm64-v8a` with OpenGL ES 3.0+.)*

## Screenshots

*Captured on an ARM64 Android phone (2400 × 1080, 4× MSAA, ~60 FPS) and from the `v0.5` PC-accurate 3D unit renderer:*

| Gameplay & Touch HUD | Unit Selection & Command Card |
| :---: | :---: |
| ![Gameplay HUD](docs/screenshots/gameplay-hud.jpg) | ![Unit Selection](docs/screenshots/unit-selection.jpg) |

| Build Tray & Rice Crops | Dojo Unit Alchemy Training |
| :---: | :---: |
| ![Build Tray](docs/screenshots/build-tray.jpg) | ![Dojo Training](docs/screenshots/dojo-training.jpg) |

| `v0.5` Dragon Clan 3D Units (19 models) | `v0.5` Wolf Clan 3D Units (18 models) |
| :---: | :---: |
| ![Dragon Units](docs/screenshots/dragon-units.jpg) | ![Wolf Units](docs/screenshots/wolf-units.jpg) |

## Architecture

| Part | Where | What it does |
| --- | --- | --- |
| Asset readers | `engine/archive.cpp`, `landscape.cpp`, `models.cpp`, `interface.cpp`, `workbook.cpp` | CRC-checked H2O archives, BRE/SAM maps (terrain grid, 2–8 player starts, rice, placed props, wild horse spawns, preview), TTS tilesets, LMS meshes, LSK skeletons, LWT weights, LMD descriptors (LOD visibility bitsets, Serpent nested buildings, Wolf multi-piece buildings, unit head/weapon attachments, team-color masks, damaged building textures), UVA atlases, TGA, and `Battle Realms.xlsx` as OOXML |
| Rules | `engine/rules.cpp`, `catalog.cpp` | Units, buildings, weapons, battle gear (including Serpent Metal Shop, Lotus Crypt/Brothers, Wolf Cairn, all 21 Keep Zen Masters), 72 techniques, spells, magic objects, training paths, starting towns and armies, 8 team colours, all from the workbook |
| Simulation | `engine/sim.cpp`, `nav.cpp`, `ai.cpp` | Deterministic 20 Hz world (`stateHash()` verified): 2–8 players & teams, peasants, rice/water, wild horses/stables/mounted cavalry, watchtower garrisoning & Tower Power, Town Square WotW upgrades, unit alchemy, stamina, Yin/Yang & Zen Masters, healers, status effects, magic zones, combat, fire, fog of war, grid pathfinding, and team-aware skirmish AI from `AIProfiles/*.ini` |
| Campaigns | `engine/campaign.cpp`, `campaign.hpp` | `Levels/Levels_Single.H2O` loader, `.lte` goals & subtitles, voiced `Sound/Dialogue/*.H2O` cues, hero survival checks, and Ch. 1A Dragon/Serpent path selection for Kenji's Journey (Dragon & Serpent), Winter of the Wolf, and Tutorials |
| LAN Multiplayer | `engine/net.cpp`, `net.hpp` | Local Wi-Fi / hotspot multiplayer: UDP broadcast discovery (port `27960`), direct IP join, TCP 2–8 player lobby sync (port `27961`), and deterministic lockstep turns with hash desync checks |
| Renderer | `engine/renderer.cpp` | GLES 3 terrain array textures, GPU-skinned units with PC `MASK_TEXTURES` multitexture team coloring, damaged building states, map props, stencil planar shadows, 3-point lighting, fire/smoke & magic zone FX, animated water, MSAA |
| App | `app/` (Gradle, SDL2, JNI) | Native Main Menu (Campaign, 2–8P Skirmish, LAN Lobby, Options), touch-first Battle Realms HUD drawn from `Interface.H2O`, mouse/keyboard support, Android audio + dialogue, and zero-copy asset access via in-APK bundled assets, app folder, or Storage Access Framework |
| Tools and tests | `tools/`, `tests/` | Python format inspectors, workbook exporter, device gate (`check_android_game.py`), asset pusher, model contact-sheet renderer, and native host checks (`check_models`, `check_skirmish`, `check_rules`, `check_sound`, `check_match`, `check_features`) |

File formats and proven-versus-provisional rules are documented in `docs/`: `LEVELS.md`, `MODELS.md`, `TERRAIN.md`, `SIMULATION.md`, `CONTROLS.md`, `WORKBOOK.md` and `re/`. The milestone log is `docs/PROGRESS.md`.

## Milestones

| Tag | Milestone |
| --- | --- |
| `v0.1-phase1-assets` | Every asset folder and the workbook parse with zero failures; formats documented |
| `v0.2-phase2-viewer` | ARM64 Skirmish map viewer: textured terrain, skinned units, touch camera, SAF asset library |
| `v0.3-skirmish-playable` | Deterministic simulation, combat, fog of war and AI; live 1v1 Skirmish on Android with the touch HUD, audio and a device gate |
| `v0.4-hud-and-units` | HUD and native menus from the original Interface art, map props and shadows, Wolf buildings, unit heads and weapons, melee against buildings, and a gate passed on a physical phone |
| `v0.5-prerelease` | PC-accurate 3D unit rigs, LOD attachments & team-color mask shaders; overhauled HUD, icons & menus; 2–8P Skirmish & teams; wild horses, stables, watchtowers, full Battle Gear, techniques, healers & magic zones; Campaigns (Kenji Dragon/Serpent, Winter of the Wolf, Tutorials); LAN Multiplayer; zero-copy `--bundle` APK packaging |

Measured on a physical phone (Mali-G76, 2400 × 1080, 4× MSAA): median 60 FPS.

## Supply your own game files

The app looks for an unmodified Battle Realms installation folder containing `Levels/`, `Models/`, `Terrain/`, `Textures/`, `Interface/`, `Sound/`, `Effects/`, `AIProfiles/`, and `Battle Realms.xlsx`. Three ways to provide them:

1. **Copy to the app's folder with adb** (no picker needed; only missing files are pushed):
   ```sh
   python tools/push_assets.py -s <device-serial>
   ```
   Files go to `/sdcard/Android/data/org.battlerealms.skirmish/files/`.
2. **Choose the folder on the device.** If neither local nor bundled assets are present, the launcher opens Android's Storage Access Framework picker and remembers the grant.
3. **Optional local self-contained APK build (`--bundle`).** Stages your local installation uncompressed inside `build/bundled-assets/game/` (gitignored) and packages it into the APK for zero-copy streaming with no external folder setup.

## Build and install

Requirements:
* Android SDK with NDK and CMake;
* JDK 17;
* Python 3;
* Ninja and a host C++20 compiler (MinGW-w64 or Clang) for the host checks.

```sh
python tools/build_android.py              # lean source-only APK (fetches checksum-verified SDL2 2.32.10)
python tools/build_android.py --icon-file "C:/path/to/my-icon.jpg" # local JPEG, PNG or ICO (requires Pillow)
python tools/build_android.py --bundle     # optional local APK with your game files bundled uncompressed
adb -s <device-serial> install --no-streaming -r app/build/outputs/apk/debug/BattleRealms-debug.apk
```

The APK targets `arm64-v8a` with minimum SDK 24 and target SDK 35.

The checked-in original vector launcher is the default. For a personal build,
`--icon-file` generates adaptive and legacy icons under the ignored
`app/build/generated-res/` directory. Non-black artwork is fitted to the centered
adaptive safe zone on solid black, preserving its proportions; the supplied image is not modified.
Omit the flag to restore the vector launcher, even if generated files remain.

### Checks against your installation

```sh
cmake -S engine -B build/host -G Ninja && ninja -C build/host check_models check_skirmish check_rules check_sound check_match check_features model_audit
build/host/check_models <game>                 # every model, prop, Wolf building and HUD record (0 warnings)
build/host/check_skirmish <game> --verify-multiplayer
build/host/check_match <game> scenario         # economy, alchemy, gear, Zen Master, victory
build/host/check_match <game> melee            # a Swordsman destroys an enemy building
build/host/check_match <game> crash 12         # invalid coordinates and 12 AI matches
build/host/check_features <game>               # 4P multiplayer, horses, gear, 72 techniques, campaigns, TCP LAN lockstep
python -m unittest discover -s tests
python tools/check_android_game.py -s <device-serial>   # menus, touch HUD, match to victory, FPS, audio
python tools/model_audit.py                    # contact sheets into the ignored generated/
```

Screenshots, contact sheets, build caches, bundled assets, and logs go to gitignored directories (`generated/`, `build/`, `.cache/`) and are never committed.
