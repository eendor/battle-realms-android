"""Live audit of independent animated menus and local UI cues.

Screenshots and logs are written to the ignored generated directory.
Uses actual touchscreen coordinates from the native layout telemetry.
"""
import argparse
import re
import time
from pathlib import Path

from PIL import Image, ImageChops
from check_android_game import Device, PACKAGE


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("-s", "--serial", required=True)
    cli.add_argument("--out", type=Path, default=Path("generated/menu-polish"))
    args = cli.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    d = Device(args.serial, args.out)
    assert d.run("shell", "getprop", "ro.product.cpu.abi").strip() == "arm64-v8a"
    d.run("shell", "am", "force-stop", PACKAGE)
    d.run("logcat", "-c")
    d.run("shell", "monkey", "-p", PACKAGE, "-c", "android.intent.category.LAUNCHER", "1")

    def capture(screen, number):
        d.wait(rf"menu_layout screen={screen}\b", 120)
        pattern = rf"menu_motion screen={screen} fps=([\d.]+) frames=(\d+)"
        match, _ = d.wait(pattern, 20)
        print(f"{screen}: FPS {match[1]}, frames {match[2]}")
        if float(match[1]) < 55:
            raise SystemExit(f"{screen}: menu below 55 FPS")
        d.shot(f"{number}-{screen}")

    try:
        d.wait(r"menu_sequences glow=[2-9]\d* spark=[2-9]\d* flame=\d+", 120)
        capture("title", "01")
        time.sleep(.8)
        d.shot("01-title-later")
        with Image.open(args.out / "01-title.png") as a, Image.open(args.out / "01-title-later.png") as b:
            difference = ImageChops.difference(a.convert("RGB"), b.convert("RGB"))
            if not difference.getbbox():
                raise SystemExit("Title images did not change across the animation interval")
        for number, screen, button in (
            ("02", "setup", "title.skirmish"),
            ("03", "campaign", "title.campaign"),
            ("04", "lan", "title.lan"),
            ("05", "options", "title.options"),
        ):
            d.tap(*d.menu_hits()[button])
            capture(screen, number)
            d.tap(*d.menu_hits()["setup.back"])
            d.expect(r"menu_layout screen=title", "Return via real Back control")
        log = d.log()
        for cue in ("press", "release", "transition"):
            if not re.search(rf"menu_audio cue={cue} played=\d+ decoded=\d+", log):
                raise SystemExit(f"Missing played/decoded menu {cue} cue")
        print("MENU ANIMATION GATE PASSED")
    finally:
        (args.out / "game.log").write_text(d.log(), encoding="utf-8")


if __name__ == "__main__":
    main()
