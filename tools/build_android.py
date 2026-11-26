"""Build the viewer with Gradle. Reuse a verified local SDL2 source distribution."""
from pathlib import Path
import argparse
import hashlib
import os
import subprocess
import tarfile
import urllib.request

PORT = Path(__file__).resolve().parents[1]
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


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--offline", action="store_true", help="use the existing Gradle dependency cache")
    args = cli.parse_args()
    prepare_sdl()
    app = PORT / "app"
    wrapper = app / ("gradlew.bat" if os.name == "nt" else "gradlew")
    cmd = [str(wrapper), "assembleDebug", "--console=plain"]
    if args.offline:
        cmd.append("--offline")
    subprocess.run(cmd, cwd=app, check=True)
