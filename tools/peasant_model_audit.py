"""List peasant clip and attachment metadata from the local archive, read-only."""
import argparse
import re
import struct
from pathlib import Path

from h2o import Archive
from models import parse_skeleton


def strings(data):
    found = set()
    for offset in (0, 1):
        for match in re.finditer(rb"(?:[\x20-\x7e]\x00){4,}", data[offset:]):
            found.add(match.group().decode("utf-16le"))
    return sorted(found)


def attachments(data):
    for match in re.finditer(rb"\x67\x00\x00\x00\x00", data):
        off = match.start()
        if off + 9 > len(data):
            continue
        count, = struct.unpack_from("<I", data, off + 5)
        end = off + 9 + count * 2
        if not 5 <= count <= 300 or end + 44 > len(data):
            continue
        path = data[off+9:end].decode("utf-16le", errors="replace").rstrip("\0")
        if not path.lower().endswith(".lmd"):
            continue
        fields = struct.unpack_from("<11i", data, end)
        yield path, fields[2], fields[8]


def audit(path):
    archive = Archive(path)
    by_path = {entry.path.lower(): entry for entry in archive.entries}
    for clan in "dslw":
        skeleton = next(entry for key, entry in by_path.items() if key.endswith(f"/{clan}_peasant.lsk"))
        descriptor = next(entry for key, entry in by_path.items() if key.endswith(f"/{clan}_peasant.lmd"))
        print(f"\n{skeleton.path}")
        for clip in parse_skeleton(archive.read(skeleton)).clips:
            print(f"  {clip.name}: {clip.duration:.3f}s")
        print(descriptor.path)
        for name, bone, visible in attachments(archive.read(descriptor)):
            nested = by_path.get(name.lower().replace("\\", "/"))
            meshes = [s for s in strings(archive.read(nested)) if s.lower().endswith(".lms")] if nested else []
            print(f"  {name} parent={bone} initially_visible={visible} meshes={', '.join(meshes)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", nargs="?", type=Path,
                        default=Path(__file__).resolve().parents[2] / "Models/Models.H2O")
    audit(parser.parse_args().archive)
