"""Inventory every loose file and H2O member. Output metadata goes under generated/."""
from collections import Counter
import json
from pathlib import Path

from h2o import Archive
from media import profile, script_exports

PORT = Path(__file__).resolve().parents[1]
FOLDERS = "Models Textures Terrain Levels Effects Interface Sound Scripts AIProfiles".split()


def inventory(root):
    files = []
    for folder in FOLDERS:
        for path in sorted((root / folder).rglob("*")):
            if not path.is_file():
                continue
            with path.open("rb") as stream:
                header = stream.read(16)
            row = dict(path=path.relative_to(root).as_posix(), size=path.stat().st_size,
                       extension=path.suffix.lower(), header_hex=header.hex())
            if row["extension"] == ".h2o":
                archive = Archive(path)
                members = []
                for entry in archive.entries:
                    data = archive.read(entry)
                    members.append(dict(path=entry.path, size=entry.size, stored=entry.stored,
                                        crc32=f"{entry.crc32:08x}", header_hex=data[:16].hex(),
                                        extension=Path(entry.path).suffix.lower()))
                row["members"] = members
                row["extensions"] = dict(sorted(Counter(m["extension"] for m in members).items()))
            elif folder == "Scripts":
                row["exports"] = script_exports(path.read_bytes())
            elif folder == "AIProfiles":
                row["parameter_count"] = len(profile(path.read_bytes())["parameters"])
            files.append(row)
    return files


if __name__ == "__main__":
    files = inventory(PORT.parent)
    dest = PORT / "generated" / "inventory.json"
    dest.parent.mkdir(exist_ok=True)
    temporary = dest.with_suffix(".tmp")
    temporary.write_text(json.dumps(files, indent=2), encoding="utf-8")
    temporary.replace(dest)
    print(f"{len(files)} loose files; {sum(len(f.get('members', [])) for f in files)} archive members: {dest}")
