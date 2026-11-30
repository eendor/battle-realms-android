"""Capture a real ARM64 ranged-combat review from the currently installed APK.

This is an additional visual gate, not a replacement for the full skirmish
gate. It only selects/centres the friendly army or follows an attack alert;
autoplay issues all simulation orders. Screenshots, video and logs stay local.
"""
import argparse
import re
import shlex
import subprocess
import time
from pathlib import Path

from check_android_game import ACT, Device, PACKAGE


PROJECTILE = re.compile(
    r"projectile_visual type=(\d+) mesh=(\d) yaw=(-?[\d.]+) pitch=(-?[\d.]+)"
    r" launch=(-?[\d.]+) aim=(-?[\d.]+) screen=([\d.]+),([\d.]+)"
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-s", "--serial", required=True)
    parser.add_argument("--out", type=Path, default=Path("generated/combat-review"))
    parser.add_argument("--map", default="[ZE] Crescent Island.bre")
    parser.add_argument("--speed", type=int, default=6)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    assert d.run("shell", "getprop", "ro.product.cpu.abi").strip() == "arm64-v8a"
    d.run("shell", "am", "force-stop", PACKAGE)
    d.run("logcat", "-c")
    d.run("shell", " ".join(shlex.quote(a) for a in [
        "am", "start", "-n", f"{PACKAGE}/.LibraryActivity", "--ez", "autostart", "true",
        "--es", "map", args.map, "--ez", "autoplay", "true", "--ei", "speed", str(args.speed)]))
    d.wait(r"hud_ready", 600)

    def follow():
        d.require_game_focus()
        # Alert chips expire while the simulation runs. Use one layout snapshot
        # instead of looking up the transient button again inside press().
        buttons = d.buttons()
        if alert := buttons.get(ACT["AttackAlert"]):
            d.tap(alert[0][1], alert[0][2])
        elif army := buttons.get(ACT["Army"]):
            d.tap(army[0][1], army[0][2])
            if d.wait_button("Center", 2):
                center = d.buttons().get(ACT["Center"])
                if center:
                    d.tap(center[0][1], center[0][2])

    remote = "/data/local/tmp/br-combat-review.mp4"
    recorder = None
    shots = 0
    try:
        d.wait(r"match t=(?:2[5-9]\d|[3-9]\d\d) players=", 240)
        follow()
        for _ in range(4):
            d.run("shell", "input", "mouse", "scroll", "1200", "540", "--axis", "VSCROLL,1")
        follow()
        d.require_game_focus()
        recorder = subprocess.Popen(d.adb + ["shell", "screenrecord", "--size", "1920x864",
                                              "--time-limit", "55", remote],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        end = time.monotonic() + 53
        while time.monotonic() < end:
            log = d.log()
            if re.search(r"game_failed|FATAL EXCEPTION", log):
                raise SystemExit("App failure during combat review")
            if "match_over " in log:
                break
            d.require_game_focus()
            follow()
            shots += 1
            d.shot(f"combat-{shots:02d}")
            time.sleep(1)
        stdout, stderr = recorder.communicate(timeout=25)
        if recorder.returncode != 0:
            raise SystemExit(f"screenrecord failed: {(stdout+stderr).decode(errors='replace')}")
        d.run("pull", remote, str(args.out / "combat.mp4"))
        log = d.log()
        if not any(m.group(2) == "1" for m in PROJECTILE.finditer(log)):
            raise SystemExit("No visible 3D projectile telemetry in this combat review")
        print(f"COMBAT CAPTURE PASSED: {shots} screenshots; inspect footage and screenshots")
        for match in PROJECTILE.finditer(log):
            print(match.group(0))
    finally:
        if recorder is not None and recorder.poll() is None:
            recorder.terminate()
            recorder.communicate(timeout=10)
        (args.out / "game.log").write_text(d.log(), encoding="utf-8")
        # Only remove the exact temporary capture created by this gate.
        d.run("shell", "rm", "-f", remote, check=False)


if __name__ == "__main__":
    main()
