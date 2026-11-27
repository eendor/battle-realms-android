# Run the Skirmish viewer

From the game directory, run the following with Python 3.12+, JDK 17 or 21, Android SDK Platform 35, Build Tools 35 and CMake on PATH.

    python android_port/tools/build_codec.py
    python -m unittest discover -s android_port/tests -v
    python android_port/tools/build_android.py

The Android build uses the verified SDL 2.32.10 source distribution in android_port/.cache. Gradle uses the extracted android_port/.cache/android-ndk-r28c when present, or Android SDK's NDK version 28.2.13676358. Set ANDROID_HOME or the ignored app/local.properties sdk.dir to the local SDK. A CMake installation outside the SDK can be supplied through cmake.dir in that same file. On this workstation the existing Gradle/Android dependency cache also supports the --offline build option.

Install app/build/outputs/apk/debug/BattleRealms-debug.apk on an ARM64 Android device. Copy the original Levels/Levels_Multi.H2O, Models/Models.H2O and Terrain/*_Medium.H2O into the matching subfolders of one folder on local device storage. Select that parent folder with **Choose game folder**, choose a multiplayer map and tap **Open map**. Android retains the read grant for the next launch. The viewer reads the named archives by seeking the provider's descriptors. For a pipe-only provider it stages a temporary seekable copy in private cache for the duration of the read.

The viewer places three Dragon units, a Dojo and a Peasant Hut around the map's first authored team start. These five models form a viewer scene. Use two fingers to drag or pinch and tap a unit or building to select it. Android Back returns to the multiplayer map list. The Chemist previews a walk clip. The Archer and Peasant preview idle clips. The app logs the map, GLES device, camera, selection, average FPS and 95th-percentile frame time to the BRSkirmish logcat tag.

For a host check of the exact asset reader and skinning code used in the APK, configure and build android_port/engine with CMake, then run check_skirmish with the path to the game folder and optionally an archive map name. Pass `--verify-multiplayer` after the game folder to check every player start against the terrain.

## Reproduce the Android device check

Choose the on-device game folder once using the library screen. Keep the selection on Crescent Island. From `android_port/app` build and install the app and instrumentation APKs on the same ARM64 device.

    ./gradlew assembleDebug assembleDebugAndroidTest
    adb install -r build/outputs/apk/debug/BattleRealms-debug.apk
    adb install -r build/outputs/apk/androidTest/debug/BattleRealms-debug-androidTest.apk
    python ../tools/check_android_viewer.py --output ../generated/device-check

On Windows use `gradlew.bat`. With multiple devices, pass `-s SERIAL` to both adb and the Python check. The test injects Android touch events into the SDL surface, checks the selected unit's name, compares screenshots across the pan and pinch, and times consecutive five-second windows after the gestures. Screenshots of imported game data belong in the ignored generated directory.
