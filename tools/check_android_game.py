"""Device gate: install the APK, start a 1v1 Skirmish, drive the touch HUD and wait for victory.

The match starts from the saved game-folder grant through LibraryActivity's autostart hook.
Autoplay lets the AI command the player's side too, so the match finishes unattended while the
script injects real taps and drags on the HUD and the world. HUD controls are located from the
native `hud_button` log lines, so the taps hit the real layout at the device's density.
"""
import argparse
import re
import shlex
import subprocess
import time
from pathlib import Path

PACKAGE = "org.battlerealms.skirmish"
ACT = {name: i for i, name in enumerate(
    "None Pause Resume Restart Exit HudUp HudDown LeftHand Twist North Group Zen Idle Army Minimap "
    "AttackMove ForceMove Run Guard Stand Passive Stop Stances Multi Build BuildPick Confirm CancelMode "
    "Ability CallPeasant Summon Gear Center PeasantFilter Selection Portrait".split())}
COMMAND = {"Move": 0, "AttackMove": 1, "Attack": 2, "Gather": 3, "Build": 4, "Stop": 7, "SetStance": 8, "SetRun": 9}


class Device:
    def __init__(self, serial, out):
        self.adb = ["adb", "-s", serial]
        self.out = out
        self.seen = 0

    def run(self, *cmd, check=True):
        return subprocess.run(self.adb + list(cmd), capture_output=True, text=True, encoding="utf-8",
                              errors="replace", check=check).stdout

    def log(self):
        return self.run("logcat", "-d", "-v", "brief", "-s", "BRSkirmish", "SDL", "AndroidRuntime:E", "DEBUG")

    def wait(self, pattern, timeout, fail=r"game_failed|FATAL EXCEPTION"):
        end = time.time() + timeout
        while time.time() < end:
            text = self.log()
            if re.search(fail, text):
                raise SystemExit("App failure:\n" + "\n".join(text.splitlines()[-40:]))
            m = list(re.finditer(pattern, text))
            if m:
                return m[-1], text
            time.sleep(2)
        raise SystemExit(f"Timed out waiting for {pattern}")

    def buttons(self):
        text = self.log()
        block = text.rsplit("hud_layout", 1)[-1]
        found = {}
        for m in re.finditer(r"hud_button act=(\d+) value=(-?\d+) x=(-?\d+) y=(-?\d+) w=(\d+) h=(\d+)", block):
            act, value, x, y, w, h = map(int, m.groups())
            found.setdefault(act, []).append((value, x + w / 2, y + h / 2, w, h))
        return found

    def clear_dialogs(self):
        # A slow emulator can raise "isn't responding" for System UI; answer Wait so taps reach the game.
        for _ in range(3):
            focus = self.run("shell", "dumpsys", "window", "windows", check=False)
            if "Application Not Responding" not in focus and "Application Error" not in focus:
                return
            self.run("shell", "input", "keyevent", "KEYCODE_DPAD_DOWN", check=False)
            self.run("shell", "input", "keyevent", "KEYCODE_ENTER", check=False)
            time.sleep(1)

    def tap(self, x, y):
        self.clear_dialogs()
        self.mark()
        self.run("shell", "input", "tap", str(int(x)), str(int(y)))
        time.sleep(1.2)

    def press(self, act, index=0, hold_ms=0):
        found = self.buttons().get(ACT[act])
        if not found:
            raise SystemExit(f"HUD control {act} is not on screen")
        _, x, y, _, _ = found[min(index, len(found) - 1)]
        if hold_ms:
            self.clear_dialogs()
            self.mark()
            self.run("shell", "input", "swipe", str(int(x)), str(int(y)), str(int(x)), str(int(y)), str(hold_ms))
            time.sleep(1.2)
        else:
            self.tap(x, y)
        return x, y

    def mark(self):
        self.seen = len(self.log())

    def expect(self, pattern, what, timeout=20):
        # Only lines logged after the last mark count; the emulator can lag the injected input.
        end = time.time() + timeout
        while True:
            text = self.log()
            if re.search(pattern, text[self.seen:]):
                print(f"  ok  {what}")
                self.seen = len(text)
                return text
            if time.time() > end:
                raise SystemExit(f"{what}: no '{pattern}' in the native log")
            time.sleep(1)

    def snap_tap(self, x, y, name):
        """Tap and capture at once, so short-lived feedback (order ripples) is on screen."""
        self.clear_dialogs()
        self.mark()
        # Inject and capture on the device so the ~1.4 s ripple is still on screen.
        remote = f"/data/local/tmp/{name}.png"
        self.run("shell", f"input tap {int(x)} {int(y)} && screencap -p {remote}")
        self.run("pull", remote, str(self.out / f"{name}.png"))
        print(f"  screenshot {name}.png")
        time.sleep(1.0)

    def shot(self, name):
        path = self.out / f"{name}.png"
        with open(path, "wb") as f:
            subprocess.run(self.adb + ["exec-out", "screencap", "-p"], stdout=f, check=True)
        print(f"  screenshot {path.name}")


def count(text, pattern):
    return len(re.findall(pattern, text))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("-s", "--serial", default="emulator-5554")
    cli.add_argument("--apk", type=Path, default=Path(__file__).resolve().parents[1] / "app/build/outputs/apk/debug/BattleRealms-debug.apk")
    cli.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[1] / "generated/hud-v2")
    cli.add_argument("--map", default="[ZE] Crescent Island.bre")
    cli.add_argument("--speed", type=int, default=6, help="simulation ticks per real tick during the unattended match")
    cli.add_argument("--match-only", action="store_true", help="skip the touch phase")
    cli.add_argument("--timeout", type=int, default=2400, help="seconds to wait for the match to finish")
    args = cli.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    abi = d.run("shell", "getprop", "ro.product.cpu.abi").strip()
    boot = d.run("shell", "getprop", "sys.boot_completed").strip()
    if abi != "arm64-v8a" or boot != "1":
        raise SystemExit(f"Device not ready: abi={abi!r} boot_completed={boot!r}")
    print("install:", d.run("install", "--no-streaming", "-r", str(args.apk)).strip().splitlines()[-1])
    def launch(autoplay, speed):
        d.run("shell", "am", "force-stop", PACKAGE)
        d.run("logcat", "-c")
        d.seen = 0
        # One quoted remote command: the device shell would split a map name containing spaces.
        d.run("shell", " ".join(shlex.quote(a) for a in [
            "am", "start", "-n", f"{PACKAGE}/.LibraryActivity", "--ez", "autostart", "true",
            "--es", "map", args.map, "--ez", "autoplay", "true" if autoplay else "false", "--ei", "speed", str(speed)]))

    def touch_phase(d, launch):
        launch(False, 1)
        m, text = d.wait(r"match_loaded seconds=([\d.]+) models=(\d+) units=(\d+)", 600)
        print(f"match loaded on ARM64 in {m.group(1)} s with {m.group(2)} models")
        d.wait(r"hud_ready buttons=(\d+)", 120)
        time.sleep(4)
        d.clear_dialogs()
        d.shot("01-hud")
        # Touch HUD and world commands
        print("touch controls:")
        d.press("Army"); d.expect(rf"hud_tap act={ACT['Army']} ", "All Army finder")
        size = d.run("shell", "wm", "size").split()[-1]
        width, height = map(int, size.split("x"))
        width, height = max(width, height), min(width, height)
        # One-finger drag on open ground draws the marquee directly (no Box mode).
        d.clear_dialogs()
        d.mark()
        d.run("shell", "input", "swipe", str(int(width * .2)), str(int(height * .18)), str(int(width * .75)), str(int(height * .62)), "600")
        time.sleep(1.5)
        d.shot("02-box-select")
        text = d.expect(r"selection count=[1-9]", "One-finger drag marquee picked units")
        if ACT["Portrait"] in d.buttons():
            d.press("Portrait", 0); d.expect(r"selection count=1", "Portrait grid tap focused one unit")
            d.shot("03-unit-card")
        d.snap_tap(width * .58, height * .42, "04-order-ripple")
        d.expect(rf"command type=({COMMAND['Move']}|{COMMAND['Gather']}|{COMMAND['Attack']}) ", "Smart context tap issued a command")
        d.press("Stop"); d.expect(rf"command type={COMMAND['Stop']} ", "Stop")
        d.press("Run"); d.expect(rf"command type={COMMAND['SetRun']} ", "Run toggle")
        d.press("Stances"); d.expect(rf"hud_tap act={ACT['Stances']} ", "Stance drawer opened")
        d.shot("05-stance-drawer")
        d.press("Guard"); d.expect(rf"command type={COMMAND['SetStance']} ", "Guard stance")
        d.press("Stances")
        d.press("AttackMove"); d.snap_tap(width * .45, height * .5, "06-attack-move")
        d.expect(rf"command type={COMMAND['AttackMove']} ", "Attack-Move")
        d.press("Group", 0, hold_ms=800); d.expect(rf"hud_tap act={ACT['Group']} value=0 double=0 long=1", "Control group 1 assigned by long-press")
        d.press("Group", 0); d.expect(rf"hud_tap act={ACT['Group']} value=0 ", "Control group 1 chip responds to a tap")
        d.press("Idle"); d.expect(rf"hud_tap act={ACT['Idle']} ", "Idle Peasant finder")
        if ACT["Build"] not in d.buttons():
            # Reselect the starting peasants: marquee the village, then take the Peasants filter chip if shown.
            d.clear_dialogs()
            d.run("shell", "input", "swipe", str(int(width * .2)), str(int(height * .18)), str(int(width * .75)), str(int(height * .62)), "600")
            time.sleep(1.5)
            if ACT["PeasantFilter"] in d.buttons():
                d.press("PeasantFilter")
        if ACT["Build"] in d.buttons():
            d.press("Build")
            d.shot("07-build-tray")
            picks = d.buttons().get(ACT["BuildPick"], [])
            if picks:
                d.press("BuildPick", 0)
                d.shot("08-placement-ghost")
                d.expect(rf"hud_tap act={ACT['BuildPick']} ", "Build tray opened placement ghost")
                d.press("CancelMode")
        mm = d.buttons()[ACT["Minimap"]][0]
        d.tap(mm[1] + mm[3] * .3, mm[2] - mm[4] * .3)
        d.shot("09-minimap-jump")
        d.press("Pause")
        d.shot("10-paused")
        d.press("Resume"); d.expect(rf"hud_tap act={ACT['Resume']} ", "Pause and resume")

    # Phase 1: the player's side waits for touch commands while the AI opponent plays.
    if not args.match_only:
        touch_phase(d, launch)
    # Phase 2: a fresh match with the AI commanding both sides, played to the end.
    print("unattended 1v1 until victory:")
    launch(True, args.speed)
    d.wait(r"hud_ready", 600)
    end = time.time() + args.timeout
    last = ""
    while time.time() < end:
        text = d.log()
        if re.search(r"game_failed|FATAL EXCEPTION", text):
            raise SystemExit("App failure during the match:\n" + "\n".join(text.splitlines()[-40:]))
        progress = re.findall(r"match t=(\d+) pop=(\d+),(\d+) .* kills=(\d+),(\d+)", text)
        if progress and progress[-1] != last:
            last = progress[-1]
            t, p0, p1, k0, k1 = last
            print(f"  sim {int(t) // 60:3d} min  pop {p0} vs {p1}  kills {k0} vs {k1}")
            if int(t) % 300 == 0:
                d.shot(f"11-match-{int(t) // 60:02d}min")
        over = re.search(r"match_over winner=(-?\d+) clan=(-?\d+) seconds=(\d+) kills=(\d+),(\d+) sounds_played=(\d+) sounds_decoded=(\d+) audio_device=(\d)", text)
        if over:
            break
        time.sleep(10)
    else:
        raise SystemExit("The 1v1 did not finish in time")
    time.sleep(3)
    d.shot("12-victory-overlay")
    winner, clan, seconds, k0, k1, played, decoded, device = map(int, over.groups())
    frames = [tuple(map(float, f)) for f in re.findall(r"frames=\d+ seconds=[\d.]+ fps=([\d.]+) p95_ms=([\d.]+)", text)]
    (args.out / "game.log").write_text(text, encoding="utf-8")
    print(f"match over: winner player {winner} (clan {clan}) after {seconds / 60:.1f} sim minutes, kills {k0}/{k1}")
    print(f"audio: {decoded} clips decoded from Sound/*.H2O, {played} played, output device {'open' if device else 'unavailable'}")
    if frames:
        fps = [f for f, _ in frames]
        print(f"frame windows: {len(frames)}, median {sorted(fps)[len(fps) // 2]:.1f} FPS, min {min(fps):.1f} FPS")
    if winner < 0 or decoded == 0:
        raise SystemExit("Gate failed: no winner or no sound decoded")
    print("DEVICE GATE PASSED")


if __name__ == "__main__":
    main()
