"""Copy the player's own Battle Realms install to the app's external files folder on a device.

The app reads Android/data/org.battlerealms.skirmish/files/ directly (no folder picker), so a
developer device can be prepared with adb. Only files that are missing on the device, or whose
size differs, are pushed; rerunning is cheap. Nothing is copied into the APK or source control.
"""
import argparse
import subprocess
from pathlib import Path

GAME = Path(__file__).resolve().parents[2]
REMOTE = "/sdcard/Android/data/org.battlerealms.skirmish/files"
ITEMS = ["Interface", "Sound", "Terrain", "Models", "Textures", "Levels", "Effects", "AIProfiles", "Battle Realms.xlsx"]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("-s", "--serial", required=True)
    args = cli.parse_args()
    adb = ["adb", "-s", args.serial]
    subprocess.run(adb + ["shell", f"mkdir -p {REMOTE}"], check=True)
    listing = subprocess.run(adb + ["shell", f"cd {REMOTE} && find . -type f -exec stat -c '%s|%n' {{}} +"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    remote = {}
    for line in listing.splitlines():
        size, _, name = line.strip().partition("|")
        if size.isdigit():
            remote[name.removeprefix("./")] = int(size)
    local = []
    for item in ITEMS:
        path = GAME / item
        files = [path] if path.is_file() else sorted(p for p in path.rglob("*") if p.is_file())
        local += files
    missing = [p for p in local if remote.get(p.relative_to(GAME).as_posix()) != p.stat().st_size]
    total = sum(p.stat().st_size for p in missing)
    print(f"{len(local)} files in the install, {len(missing)} missing or different on the device ({total / 2**20:.0f} MiB)")
    for i, p in enumerate(missing, 1):
        rel = p.relative_to(GAME).as_posix()
        parent = rel.rsplit("/", 1)[0] if "/" in rel else ""
        if parent:
            subprocess.run(adb + ["shell", f"mkdir -p '{REMOTE}/{parent}'"], check=True)
        subprocess.run(adb + ["push", str(p), f"{REMOTE}/{rel}"], check=True, capture_output=True)
        if i % 25 == 0 or i == len(missing):
            print(f"  pushed {i}/{len(missing)}")
    # adb creates folders as root:ext_data_rw 2770, which the app's own user cannot traverse
    # when Android/data bypasses FUSE; the files themselves are already world-readable.
    subprocess.run(adb + ["shell", f"find {REMOTE} -type d -exec chmod 777 {{}} +"], check=True)
    print("assets ready")


if __name__ == "__main__":
    main()
