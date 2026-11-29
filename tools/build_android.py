"""Build the Android APK with Gradle. Reuse a verified local SDL2 source distribution."""
from pathlib import Path
import argparse
import hashlib
import os
import shutil
import subprocess
import tarfile
import urllib.request

PORT = Path(__file__).resolve().parents[1]
GAME = PORT.parent
STAGED = PORT / "build" / "bundled-assets" / "game"
BUNDLE_ITEMS = [
    "Interface",
    "Sound",
    "Terrain",
    "Models",
    "Textures",
    "Levels",
    "Effects",
    "AIProfiles",
    "Scripts",
    "Battle Realms.xlsx",
    "Battle_Realms.ini",
]
RELEASE = "SDL2-2.32.10"
SHA256 = "5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"


def prepare_sdl():
    cache = PORT / ".cache"
    cache.mkdir(exist_ok=True)
    package = cache / (RELEASE + ".tar.gz")
    if not package.exists():
        url = "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/" + package.name
        pending = package.with_suffix(".part")
        urllib.request.urlretrieve(url, pending)
        if hashlib.sha256(pending.read_bytes()).hexdigest() != SHA256:
            raise ValueError("Downloaded SDL2 source checksum mismatch")
        pending.replace(package)
    if hashlib.sha256(package.read_bytes()).hexdigest() != SHA256:
        raise ValueError("Cached SDL2 source checksum mismatch")
    if not (cache / RELEASE / "android-project/app/src/main/java/org/libsdl/app/SDLActivity.java").is_file():
        with tarfile.open(package, "r:gz") as source:
            source.extractall(cache, filter="data")


def stage_game_files(game_root: Path):
    """Copy the complete Battle Realms game data into the ignored build/bundled-assets/game/ staging folder."""
    STAGED.mkdir(parents=True, exist_ok=True)
    expected = set()
    copied = 0
    total_bytes = 0
    for item in BUNDLE_ITEMS:
        src = game_root / item
        if not src.exists():
            raise FileNotFoundError(f"Missing Battle Realms game asset: {src}")
        files = [src] if src.is_file() else sorted(p for p in src.rglob("*") if p.is_file())
        for p in files:
            rel = p.relative_to(game_root)
            expected.add(rel)
            dst = STAGED / rel
            size = p.stat().st_size
            total_bytes += size
            if dst.is_file() and dst.stat().st_size == size:
                continue
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, dst)
            copied += 1
    # Remove any stale staged files not in the current game asset set.
    for existing in list(STAGED.rglob("*")):
        if existing.is_file() and existing.relative_to(STAGED) not in expected:
            existing.unlink()
    print(f"Staged {len(expected)} game files ({total_bytes / 2**20:.2f} MiB), copied {copied} updated files -> {STAGED}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--offline", action="store_true", help="use the existing Gradle dependency cache")
    cli.add_argument("--bundle", action="store_true",
                     help="bundle the complete Battle Realms game files uncompressed inside the APK")
    cli.add_argument("--game-dir", type=Path, default=GAME,
                     help="path to the Battle Realms installation directory (default: parent of android_port)")
    args = cli.parse_args()
    prepare_sdl()
    if args.bundle:
        stage_game_files(args.game_dir.resolve())
    app = PORT / "app"
    apk = app / "build/outputs/apk/debug/BattleRealms-debug.apk"
    if apk.is_file():
        # AGP's incremental zip updater can retain gigabytes of orphaned asset
        # bytes when switching from a local bundled build to an asset-free APK.
        # Repack from an empty output to guarantee that removed archives are gone.
        apk.unlink()
    wrapper = app / ("gradlew.bat" if os.name == "nt" else "gradlew")
    cmd = [str(wrapper), "assembleDebug", "--console=plain"]
    if args.bundle:
        cmd.append("-PbundleGameFiles=true")
    if args.offline:
        cmd.append("--offline")
    subprocess.run(cmd, cwd=app, check=True)
    if apk.is_file():
        print(f"APK ready: {apk} ({apk.stat().st_size / 2**20:.2f} MiB)")
