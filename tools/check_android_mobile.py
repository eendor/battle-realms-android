"""Physical-device Pack 6 checkpoint, settings, rally, group and streamed audio gate."""
import argparse
import re
import time
from pathlib import Path

from check_android_game import ACT, Device, PACKAGE


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-s", "--serial", required=True)
    parser.add_argument("--apk", type=Path, default=root / "app/build/outputs/apk/debug/BattleRealms-debug.apk")
    parser.add_argument("--out", type=Path, default=root / "generated/pack6-mobile")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    assert d.run("shell", "getprop", "ro.product.cpu.abi").strip() == "arm64-v8a"
    print("install:", d.run("install", "--no-streaming", "-r", str(args.apk)).strip())
    d.run("shell", "am", "force-stop", PACKAGE)
    d.run("logcat", "-c")
    try:
        d.run("shell", "am", "start", "-n", f"{PACKAGE}/.LibraryActivity", "--ez", "autostart", "true")
        d.wait(r"hud_ready", 600)
        d.wait(r"audio_streamed kind=music", 30)
        assert len(d.buttons()[ACT["Group"]]) == 4
        d.press("Idle")
        d.press("Group", 0, hold_ms=800)
        d.expect(rf"hud_tap act={ACT['Group']} value=0 double=0 long=1", "Assign group 1")
        d.press("Group", 0)
        d.expect(r"selection count=[1-9]", "Recall group 1")
        d.press("Group", 3)
        d.expect(r"selection count=0", "Empty group clears selection")
        # A completing production building may be on the starting camera.
        block = d.log().rsplit("hud_layout", 1)[-1]
        candidates = re.findall(r"hud_building id=(\d+) type=\d+ trains=\d x=(\d+) y=(\d+) name=([^\n]+)", block)
        for candidate in candidates:
            for dy in (0, 35, 65, -35):
                d.tap(float(candidate[1]), float(candidate[2])+dy)
                if d.wait_button("Rally", 2):
                    break
            if d.wait_button("Rally", 1):
                break
        else:
            raise SystemExit("Could not select visible production building for rally")
        d.press("Rally")
        d.press("Minimap")
        d.expect(r"command type=28 ", "Rally command via minimap")
        d.shot("01-rally")
        d.press("Pause")
        d.press("SaveMission")
        saved, _ = d.wait(r"skirmish_saved tick=(\d+) hash=(\d+) commands=(\d+)", 30)
        d.press("LoadSkirmish")
        d.expect(rf"skirmish_restored tick={saved[1]} hash={saved[2]}\b", "Skirmish exact-hash reload")
        d.press("Pause")
        d.press("Settings")
        d.shot("02-settings")
        sliders = sorted(d.buttons()[ACT["Slider"]])
        assert len(sliders) == 6
        _, x,y,w,_ = sliders[0]
        d.tap(x+w*.2,y)
        d.press("Fps")
        d.press("TestDialogue")
        d.expect(r"audio_streamed kind=dialogue", "Archive-linked spoken dialogue stream")
        health, _ = d.wait(r"audio_health music_samples=(\d+) dialogue_samples=([1-9]\d*) underruns=(\d+) errors=(\d+)", 30)
        assert int(health[1]) > 0 and int(health[3]) == int(health[4]) == 0, health.group(0)
        print(" ",health.group(0))
        d.press("SettingsBack")
        d.press("Resume")
        d.mark()
        d.run("shell", "input", "keyevent", "KEYCODE_HOME")
        d.expect(r"suspend_checkpoint tick=\d+", "Automatic background checkpoint", 30)
        d.shot("03-background")
        d.run("shell", "monkey", "-p", PACKAGE, "-c", "android.intent.category.LAUNCHER", "1", check=False)
        d.expect(r"foreground_resume tick=\d+ viewport=\d+x\d+", "Foreground recovery", 40)
        time.sleep(8)
        d.shot("04-resumed")
        health, _ = d.wait(r"audio_health music_samples=(\d+) dialogue_samples=([1-9]\d*) underruns=(\d+) errors=(\d+)", 20)
        assert int(health[3]) == int(health[4]) == 0, health.group(0)
        # Restore defaults altered by the gate, before other gameplay tests.
        d.press("Pause")
        d.press("Settings")
        sliders = sorted(d.buttons()[ACT["Slider"]])
        _, x,y,w,_ = sliders[0]
        d.tap(x+w*.45,y)
        d.press("Fps")
        d.press("SettingsBack")
        d.press("Resume")
        print("MOBILE AND STREAMING DEVICE GATE PASSED")
    finally:
        (args.out / "game.log").write_text(d.log(), encoding="utf-8")


if __name__ == "__main__":
    main()
