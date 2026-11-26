"""Decode static LMS draw geometry, LSK skeleton animation and LWT skin weights."""
from dataclasses import dataclass
from math import isfinite
import struct


class Reader:
    def __init__(self, data):
        self.data = memoryview(data)
        self.pos = 0

    def take(self, size):
        if size > len(self.data) - self.pos:
            raise ValueError(f"truncated model member at byte {self.pos}")
        start = self.pos
        self.pos += size
        return self.data[start:self.pos]

    def record(self, fields):
        fmt = struct.Struct("<" + fields)
        return fmt.unpack(self.take(fmt.size))

    def array(self, fields, count):
        fmt = struct.Struct("<" + fields)
        return list(fmt.iter_unpack(self.take(fmt.size * count)))

    def string(self):
        flag, = self.record("B")
        if flag == 1:
            return ""
        if flag != 0:
            raise ValueError("invalid string tag")
        count, = self.record("I")
        data = self.take(count * 2).tobytes().decode("utf-16-le")
        if not data.endswith("\0") or "\0" in data[:-1]:
            raise ValueError("unterminated or embedded NUL in model string")
        return data[:-1]

    def version(self, expected):
        if self.record("I")[0] != expected:
            raise ValueError(f"expected model member version {expected}")

    def finish(self):
        if self.pos != len(self.data):
            raise ValueError(f"unparsed member tail at byte {self.pos}")


@dataclass
class Mesh:
    source: str
    material: str
    positions: list
    normals: list
    colors: list
    uv: list
    vertex_indices: list
    triangles: list
    tail_offset: int


def indices(reader, count, limit):
    result = [i for (i,) in reader.array("I", count)]
    if any(i >= limit for i in result):
        raise ValueError("LMS attribute index exceeds its pool")
    return result


def parse_mesh(data):
    r = Reader(data)
    r.version(1)
    source, material = r.string(), r.string()
    _, faces, vertices, p, n, c, uv, *_ = r.record("11I")
    positions = r.array("3f", p)
    normals = r.array("3f", n)
    colors = r.array("4fI", c)
    coords = r.array("2f", uv)
    triangles = r.array("3H", faces)
    if any(i >= vertices for tri in triangles for i in tri):
        raise ValueError("triangle references a missing draw vertex")
    attributes = [indices(r, vertices, count) for count in (p, n, c, uv)]
    return Mesh(source, material, positions, normals, colors, coords,
                list(zip(*attributes)), triangles, r.pos)


@dataclass
class Track:
    times: list
    translations: list
    rotations: list


@dataclass
class Bone:
    name: str
    flags: int
    parent: int
    children_count: int
    children_start: int


@dataclass
class Skeleton:
    children: list
    local_offsets: list
    global_offsets: list
    rotations: list
    bones: list
    clips: list


@dataclass
class Clip:
    name: str
    duration: float
    tracks: list


def parse_skeleton(data):
    r = Reader(data)
    r.version(101)
    count, child_count, clip_count, _ = r.record("4I")
    children = indices(r, child_count, count)
    local = r.array("3f", count)
    world = r.array("3f", count)
    quat = r.array("4f", count)
    bones = [Bone(r.string(), *r.record("IiII")) for _ in range(count)]
    if any(b.parent < -1 or b.parent >= count for b in bones):
        raise ValueError("invalid bone parent")
    clips = []
    for _ in range(clip_count):
        name = r.string()
        duration, = r.record("f")
        if not isfinite(duration) or duration < 0:
            raise ValueError("invalid animation duration")
        tracks = []
        for _ in bones:
            keys, translation, rotation = r.record("3I")
            if translation > 1 or rotation > 1:
                raise ValueError("invalid animation channel flags")
            times = [t for (t,) in r.array("f", keys)]
            if not all(isfinite(t) for t in times) or times != sorted(times):
                raise ValueError("invalid key times")
            xyz = r.array("3f", keys) if translation else []
            q = r.array("4f", keys) if rotation else []
            tracks.append(Track(times, xyz, q))
        clips.append(Clip(name, duration, tracks))
    r.finish()
    return Skeleton(children, local, world, quat, bones, clips)


@dataclass
class Weights:
    spans: list
    influences: list
    offsets: list


def parse_weights(data):
    r = Reader(data)
    r.version(1)
    vertices, influence_count, bone_count = r.record("3I")
    spans = r.array("II", vertices)
    influences = r.array("If", influence_count)
    offsets = r.array("3f", bone_count)
    r.finish()
    if any(start + count > influence_count for start, count in spans):
        raise ValueError("invalid skin influence range")
    if any(index >= bone_count or not isfinite(w) for index, w in influences):
        raise ValueError("invalid skin influence")
    return Weights(spans, influences, offsets)
