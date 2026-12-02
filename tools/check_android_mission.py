"""Mission device gates: menu taps, objectives, save/resume and unlock or context recovery.

Uses the app's original Relay Watch operation and its private save slot.
Does not clear app data or the game-folder grant.
"""
import argparse
import re
from pathlib import Path

from check_android_game import ACT, Device, PACKAGE


def chapter_recovery(d):
    """Use the x86_64 build configured with -DBR_VERIFY_CONTEXT_LOSS=ON."""
    d.tap(*d.menu_hits()["camp.tab.Dragon"])
    d.shot("01-dragon-chapters")
    d.tap(*d.menu_hits()["camp.start"])
    d.wait(r"mission_started id=dragon_1a\b", 600)
    d.wait(r"hud_ready", 180)
    d.wait(r"audio_streamed kind=dialogue member=eng/kenji_0460\.wav", 60)
    d.shot("02-chapter-before-loss")
    health = r"audio_health music_samples=(\d+) dialogue_samples=(\d+) underruns=(\d+) errors=(\d+)"
    before, _ = d.wait(health, 60)
    assert int(before[1]) > 0 and int(before[2]) > 0 and int(before[4]) == 0
    pid = d.run("shell", "pidof", PACKAGE).strip()
    d.run("shell", "input", "keyevent", "KEYCODE_HOME")
    paused, _ = d.wait(r"suspend_checkpoint tick=(\d+)", 60)
    d.wait(r"egl_context_destruction_requested", 30)
    d.wait(r"surfaceDestroyed\(\)", 30)
    d.run("shell", "am", "start", "-a", "android.intent.action.MAIN", "-c", "android.intent.category.LAUNCHER",
          "-f", "0x10200000", "-n", PACKAGE + "/.LibraryActivity")
    recovered, log = d.wait(r"gles_resources_recovered reset=1 textures=1 meshes=([1-9]\d*) hud=1 tick=(\d+)", 180)
    assert int(recovered[2]) == int(paused[1])
    assert pid and d.run("shell", "pidof", PACKAGE).strip() == pid
    lifecycle = log.rsplit("egl_context_destruction_requested", 1)[-1]
    assert "surfaceCreated()" in lifecycle and "SDL_RENDER_DEVICE_RESET" in lifecycle
    d.expect(health, "Audio callback after surface recreation", 60)
    # Require a post-recovery sample, not a pre-pause log entry.
    d.mark()
    log = d.expect(health, "Music continued after reset", 60)
    after = list(re.finditer(health, log))[-1]
    assert int(after[1]) > int(before[1]) and int(after[2]) >= int(before[2])
    assert after[3] == before[3] and int(after[4]) == 0, f"Audio starvation across rebuild: {before.groups()} -> {after.groups()}"
    d.shot("03-chapter-after-loss")
    d.press("ChooseDragon")
    d.wait(r"mission_objective id=choice state=1", 30)
    d.press("Pause")
    d.press("SaveMission")
    saved, _ = d.wait(r"mission_saved id=dragon_1a tick=(\d+) hash=(\d+) commands=([1-9]\d*)", 30)
    assert int(saved[1]) > int(recovered[2])
    d.shot("04-chapter-saved")
    d.press("Exit")
    d.expect(r"menu_layout screen=campaign", "Return to campaign", 90)
    d.tap(*d.menu_hits()["camp.resume"])
    d.wait(rf"mission_restored id=dragon_1a tick={saved[1]} hash={saved[2]}\b", 600)
    d.expect(r"hud_ready", "Restored chapter HUD", 180)
    d.shot("05-chapter-restored")
    print(f"CHAPTER RECOVERY PASSED: meshes={recovered[1]} reset_tick={recovered[2]} "
          f"music_samples={before[1]}->{after[1]} dialogue_samples={after[2]} saved={saved.groups()}")


def main():
    root = Path(__file__).resolve().parents[1]
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("-s", "--serial", required=True)
    cli.add_argument("--apk", type=Path, default=root / "app/build/outputs/apk/debug/BattleRealms-debug.apk")
    cli.add_argument("--out", type=Path, default=root / "generated/generic-pack5-mission")
    cli.add_argument("--chapter-recovery", action="store_true",
                     help="Verify a real campaign and forced EGL loss on emulator-5554 / RTS_35_local")
    args = cli.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    if args.chapter_recovery:
        if args.serial != "emulator-5554" or d.run("emu", "avd", "name").splitlines()[0].strip() != "RTS_35_local":
            cli.error("The chapter recovery gate requires emulator-5554 running RTS_35_local")
    abi = "x86_64" if args.chapter_recovery else "arm64-v8a"
    assert d.run("shell", "getprop", "ro.product.cpu.abi").strip() == abi
    print("install:", d.run("install", "--no-streaming", "-r", str(args.apk)).strip())
    d.run("shell", "am", "force-stop", PACKAGE)
    d.run("logcat", "-c")
    try:
        d.run("shell", "monkey", "-p", PACKAGE, "-c", "android.intent.category.LAUNCHER", "1", check=False)
        d.wait(r"menu_layout screen=title", 120)
        d.tap(*d.menu_hits()["title.campaign"])
        d.expect(r"menu_layout screen=campaign", "Campaign mission selector", 30)
        if args.chapter_recovery:
            chapter_recovery(d)
            return
        d.tap(*d.menu_hits()["camp.tab.Operations"])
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
