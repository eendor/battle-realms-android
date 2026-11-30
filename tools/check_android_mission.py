"""Physical-device mission gate: real menu taps, objectives, save/resume and unlock.

Uses the app's original Relay Watch operation and its private save slot.
Does not clear app data or the game-folder grant.
"""
import argparse
import re
from pathlib import Path

from check_android_game import ACT, Device, PACKAGE


def main():
    root = Path(__file__).resolve().parents[1]
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("-s", "--serial", required=True)
    cli.add_argument("--apk", type=Path, default=root / "app/build/outputs/apk/debug/BattleRealms-debug.apk")
    cli.add_argument("--out", type=Path, default=root / "generated/generic-pack5-mission")
    args = cli.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    assert d.run("shell", "getprop", "ro.product.cpu.abi").strip() == "arm64-v8a"
    print("install:", d.run("install", "--no-streaming", "-r", str(args.apk)).strip())
    d.run("shell", "am", "force-stop", PACKAGE)
    d.run("logcat", "-c")
    try:
        d.run("shell", "monkey", "-p", PACKAGE, "-c", "android.intent.category.LAUNCHER", "1", check=False)
        d.wait(r"menu_layout screen=title", 120)
        d.tap(*d.menu_hits()["title.campaign"])
        d.expect(r"menu_layout screen=campaign", "Campaign mission selector", 30)
        d.shot("01-mission-menu")
        d.tap(*d.menu_hits()["camp.start"])
        d.wait(r"mission_started id=relay_watch", 600)
        d.wait(r"hud_ready", 120)
        d.wait(r"mission_dialogue speaker=Dispatcher", 30)
        d.wait(r"mission_objective id=hold state=0", 30)
        d.shot("02-mission-objectives")
        d.press("DismissDialogue")
        d.expect(r"mission_dialogue_skipped", "Subtitle skip")
        expanded = d.buttons()[ACT["Objectives"]][0][-1]
        d.press("Objectives")
        d.expect(r"mission_objectives_open value=0", "Collapse objectives")
        assert d.buttons()[ACT["Objectives"]][0][-1] < expanded
        d.shot("03-objectives-collapsed")
        d.press("Objectives")
        d.expect(r"mission_objectives_open value=1", "Expand objectives")
        d.press("Army")
        if d.wait_button("Run", 2):
            d.press("Run")
        d.press("Pause")
        d.press("SaveMission")
        saved, _ = d.wait(r"mission_saved id=relay_watch tick=(\d+) hash=(\d+) commands=(\d+)", 30)
        tick, world_hash, commands = saved.groups()
        assert int(tick) > 0
        d.shot("04-mission-saved")
        print(f"  saved tick={tick} hash={world_hash} commands={commands}")
        d.press("Exit")
        d.expect(r"menu_layout screen=campaign", "Return to mission selector")
        d.shot("05-resume-menu")
        d.tap(*d.menu_hits()["camp.resume"])
        d.expect(rf"mission_restored id=relay_watch tick={tick} hash={world_hash}\b", "Exact saved world restored", 600)
        d.wait(r"mission_objective id=hold state=1", 240)
        d.wait(r"match_over winner=0\b", 30)
        d.wait(r"mission_unlocked id=relay_watch", 30)
        d.shot("06-mission-victory")
        d.press("Exit")
        d.expect(r"menu_layout screen=campaign", "Return after mission victory")
        d.shot("07-next-mission-unlocked")
        print("MISSION DEVICE GATE PASSED")
    finally:
        (args.out / "game.log").write_text(d.log(), encoding="utf-8")


if __name__ == "__main__":
    main()
