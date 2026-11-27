"""Read installed TTS, WBR and the terrain section of SAM/BRE maps."""
from dataclasses import dataclass
import io
import math
import struct

from h2o import block, exact, string_table


def values(stream, fmt):
    spec = struct.Struct("<" + fmt)
    return spec.unpack(exact(stream, spec.size))


def uint(stream):
    return values(stream, "I")[0]


def wide(stream):
    marker, count = values(stream, "BI")
    if marker != 0 or count > 1_048_576:
        raise ValueError("invalid wide string prefix")
    if count == 0:
        return ""
    value = exact(stream, count * 2).decode("utf-16-le")
    if value[-1] != "\0" or "\0" in value[:-1]:
        raise ValueError("invalid wide string terminator")
    return value[:-1]


def parse_tileset(data):
    stream = io.BytesIO(data)
    version, index = values(stream, "II")
    if version != 4:
        raise ValueError("unsupported TTS version")
    name = wide(stream)
    materials = []
    for _ in range(uint(stream)):
        label = wide(stream)
        code = exact(stream, 1).decode("ascii")
        composition = wide(stream)
        kind, color = values(stream, "II")
        materials.append(dict(label=label, code=code, composition=composition, kind=kind, color=color))
    groups = [wide(stream) for _ in range(uint(stream))]
    if stream.read(1):
        raise ValueError("trailing TTS data")
    return dict(name=name, index=index, materials=materials, groups=groups)


def parse_brushes(data):
    stream = io.BytesIO(data)
    brushes = []
    for _ in range(uint(stream)):
        index, width, height, param1, toggle, param2, param3, param4 = values(stream, "IIIfIffI")
        brushes.append(dict(index=index, width=width, height=height, label=wide(stream),
                            parameters=(param1, toggle, param2, param3, param4)))
    if stream.read(1):
        raise ValueError("trailing WBR data")
    return brushes


CELL = struct.Struct("<fIBBiIBBB")


@dataclass
class Landscape:
    version: float
    name: str
    description: str
    players: int
    preview: bytes
    textures: list[str]
    tileset: str
    planes: dict[int, float]
    width: int
    height: int
    cells: bytes
    object_names: list[str]
    player_records: list[tuple]
    remaining_offset: int

    def cell(self, x, y):
        if not (0 <= x < self.width and 0 <= y < self.height):
            raise IndexError("outside terrain grid")
        return CELL.unpack_from(self.cells, (y * self.width + x) * CELL.size)

    def team_starts(self, data):
        """Locate a uniquely identifiable start table beyond the mapped object prefix."""
        if not 1 <= self.players <= 16:
            return []
        header = struct.pack("<II", 1, self.players)
        record = struct.Struct("<3fII")
        matches = []
        cursor = self.remaining_offset
        while (cursor := data.find(header, cursor)) != -1:
            start = cursor + len(header)
            cursor += 1
            end = start + self.players * record.size
            if end > len(data):
                continue
            rows = list(record.iter_unpack(data[start:end]))
            if len({r[4] for r in rows}) != self.players:
                continue
            if all(index < len(self.object_names)
                   and self.object_names[index].casefold() == f"team_start_point_{slot}"
                   and 0 <= x <= 2 * (self.width-1) and 0 <= y <= 2 * (self.height-1)
                   and math.isfinite(z) for x, y, z, index, slot in rows):
                matches.append(rows)
        return matches[0] if len(matches) == 1 else []


def parse_level(data):
    stream = io.BytesIO(data)
    version_bits = exact(stream, 4)
    if version_bits not in (struct.pack("<f", .68), struct.pack("<f", .70)):
        raise ValueError("unsupported level version")
    version = round(struct.unpack("<f", version_bits)[0], 2)
    name, description = wide(stream), wide(stream)
    _, _, players, _, _, has_preview, reserved = values(stream, "6IH")
    if (has_preview, reserved) != (1, 0):
        raise ValueError("unsupported preview layout")
    preview = exact(stream, 128 * 128 * 2)
    table_tag, table_bytes = values(stream, "II")
    if table_tag != 1 or table_bytes > len(data):
        raise ValueError("invalid texture table prefix")
    textures = string_table(exact(stream, table_bytes))
    if uint(stream) != 1:
        raise ValueError("unsupported tileset section")
    tileset = wide(stream)
    if uint(stream) != 2:
        raise ValueError("unsupported lighting section")
    values(stream, "9f3I")
    has_planes = uint(stream)
    if has_planes not in (0, 1):
        raise ValueError("invalid plane section")
    planes = dict(values(stream, "If") for _ in range(uint(stream))) if has_planes else {}
    exact(stream, 44 if version == .70 else 40)
    width, height, _ = values(stream, "3I")
    if min(width, height) < 1 or width * height > 4_000_000:
        raise ValueError("invalid terrain grid dimensions")
    block_start = stream.tell()
    _, raw_size, _ = values(stream, "III")
    if raw_size != width * height * CELL.size:
        raise ValueError("terrain grid dimensions and length disagree")
    stream.seek(block_start)
    cells = block(stream)
    for elevation, _, _, _, texture_id, _, _, _, _ in CELL.iter_unpack(cells):
        if not math.isfinite(elevation) or not -1 <= texture_id < len(textures):
            raise ValueError("invalid terrain sample")
    exact(stream, 28 if version == .70 else 24)
    name_bytes = uint(stream)
    if name_bytes > len(data):
        raise ValueError("invalid object name table size")
    object_names = string_table(exact(stream, name_bytes))
    if uint(stream) != 1:
        raise ValueError("unsupported player section")
    player_records = [values(stream, "18I") for _ in range(uint(stream))]
    return Landscape(version, name, description, players, preview, textures, tileset,
                     planes, width, height, cells, object_names, player_records, stream.tell())
