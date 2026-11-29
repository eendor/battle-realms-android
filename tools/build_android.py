"""Build the Android APK with Gradle. Reuse a verified local SDL2 source distribution."""
from pathlib import Path
import argparse
import hashlib
import math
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
LOCAL_ICON_RES = PORT / "app" / "build" / "generated-res"


def stage_local_icon(source: Path, resources: Path = LOCAL_ICON_RES):
    """Stage original or authorized local artwork only for an opt-in APK."""
    if source.suffix.lower() not in {".jpg", ".jpeg", ".png", ".ico"}:
        raise ValueError("Local launcher artwork must be a JPEG, PNG or ICO file")
    try:
        from PIL import Image, ImageChops, ImageDraw, ImageOps
    except ImportError as e:
        raise RuntimeError("Pillow is required for --icon-file (python -m pip install Pillow)") from e
    with Image.open(source) as image:
        if image.format not in {"JPEG", "PNG", "ICO"}:
            raise ValueError("The local icon file does not contain JPEG, PNG or ICO artwork")
        is_jpeg = image.format == "JPEG"
        rgba = ImageOps.exif_transpose(image).convert("RGBA")
        image = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
        image.alpha_composite(rgba)
    # Find non-black artwork, ignoring very dark JPEG compression artifacts.
    # Crop only the surrounding border, retaining all pixels inside the bounds.
    red, green, blue = image.convert("RGB").split()
    brightness = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    threshold = 12 if is_jpeg else 0
    bounds = brightness.point(lambda value: 255 if value > threshold else 0).getbbox()
    if bounds is None:
        raise ValueError("The local icon contains no non-black artwork")
    image = image.crop(bounds)
    # Fit within the centered 66% zone; additionally respect Android's
    # 66dp circular safe area inside the 108dp layer (432px at xxxhdpi).
    foreground = Image.new("RGBA", (432, 432))
    scale = min(432 * .66 / max(image.size), 264 / math.hypot(*image.size))
    safe = image.resize(tuple(max(1, int(d * scale)) for d in image.size), Image.Resampling.LANCZOS)
    foreground.alpha_composite(safe, ((432 - safe.width) // 2, (432 - safe.height) // 2))
    drawable = resources / "drawable-xxxhdpi"
    drawable.mkdir(parents=True, exist_ok=True)
    foreground.save(drawable / "ic_launcher_foreground.png")
    adaptive = resources / "mipmap-anydpi-v26"
    adaptive.mkdir(parents=True, exist_ok=True)
    xml = ('<?xml version="1.0" encoding="utf-8"?>\n'
           '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
           '    <background android:drawable="@color/ic_launcher_background"/>\n'
           '    <foreground android:drawable="@drawable/ic_launcher_foreground"/>\n'
           '</adaptive-icon>\n')
    for name in ("ic_launcher.xml", "ic_launcher_round.xml"):
        (adaptive / name).write_text(xml, encoding="utf-8")
    values = resources / "values"
    values.mkdir(parents=True, exist_ok=True)
    (values / "launcher_colors.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        '<resources><color name="ic_launcher_background">#000000</color></resources>\n',
        encoding="utf-8")
    image = ImageOps.contain(image, (192, 192), Image.Resampling.LANCZOS)
    icon = Image.new("RGBA", (192, 192), (0, 0, 0, 255))
    icon.alpha_composite(image, ((192 - image.width) // 2, (192 - image.height) // 2))
    output = resources / "mipmap-xxxhdpi"
    output.mkdir(parents=True, exist_ok=True)
    icon.save(output / "ic_launcher.png")
    # Antialias the round presentation without changing the source file.
    circle = Image.new("L", (768, 768))
    ImageDraw.Draw(circle).ellipse((0, 0, 767, 767), fill=255)
    round_icon = icon.copy()
    round_icon.putalpha(ImageChops.multiply(icon.getchannel("A"),
                                           circle.resize(icon.size, Image.Resampling.LANCZOS)))
    round_icon.save(output / "ic_launcher_round.png")
    # Clean only the old staging filenames, not any user-supplied source.
    for name in ("ic_launcher_local.png", "ic_launcher_local_round.png"):
        stale = output / name
        if stale.resolve() != source.resolve():
            stale.unlink(missing_ok=True)
    return resources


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
    icons = cli.add_mutually_exclusive_group()
    icons.add_argument("--icon-file", type=Path,
                       help="use a local JPEG, PNG or ICO launcher image instead of the default vector")
    icons.add_argument("--local-icon", nargs="?", type=Path, const=PORT / "local-icon.png",
                     help="opt in to original/authorized local JPEG, PNG or ICO artwork (default: local-icon.png or local-icon.ico)")
    args = cli.parse_args()
    source = args.icon_file if args.icon_file is not None else args.local_icon
    if source is not None:
        if args.icon_file is None and source == PORT / "local-icon.png" and not source.is_file():
            source = PORT / "local-icon.ico"
        if not source.is_file():
            cli.error("--icon-file requires a local JPEG, PNG or ICO image you are authorized to use")
        print(f"Local launcher resources: {stage_local_icon(source)}")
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
    if source is not None:
        cmd.append("-PlocalLauncherIcon=true")
    if args.offline:
        cmd.append("--offline")
    subprocess.run(cmd, cwd=app, check=True)
    if apk.is_file():
        print(f"APK ready: {apk} ({apk.stat().st_size / 2**20:.2f} MiB)")
