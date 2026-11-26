"""Read the installed Liquid localization, font, atlas and cursor resources."""

import struct


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def take(self, size):
        end = self.pos + size
        if end > len(self.data):
            raise ValueError(f"truncated resource at byte {self.pos}")
        result = self.data[self.pos:end]
        self.pos = end
        return result

    def fields(self, fmt):
        layout = struct.Struct("<" + fmt)
        return layout.unpack(self.take(layout.size))

    def count(self):
        return self.fields("I")[0]

    def string(self):
        tag, length = self.fields("BI")
        if tag != 0:
            raise ValueError(f"unknown string tag {tag} at byte {self.pos - 5}")
        if length == 0:
            return ""
        raw = self.take(length * 2)
        if raw[-2:] != b"\0\0":
            raise ValueError("unterminated Liquid wide string")
        return raw[:-2].decode("utf-16-le")

    def version(self, *versions):
        version = self.count()
        if version not in versions:
            raise ValueError(f"unsupported resource version {version}")
        return version

    def finish(self):
        if self.pos != len(self.data):
            raise ValueError(f"unexpected trailing data at {self.pos}")


def read_localization(data):
    r = Reader(data)
    r.version(1)
    messages = {}
    for _ in range(r.count()):
        key = r.count()
        if key in messages:
            raise ValueError(f"duplicate localization key {key}")
        messages[key] = r.string()
    r.finish()
    return messages


def read_uva(data):
    r = Reader(data)
    version = r.version(1, 2, 3)
    frames, columns = r.fields("II")
    # These 16 bytes include non-zero version-dependent values.
    settings = r.take(16)
    interval, u, v, width, height, mode = r.fields("5fI")
    texture = r.string() if version >= 2 else None
    tail = r.count() if version >= 3 else None
    r.finish()
    return {"version": version, "frames": frames, "columns": columns, "settings": settings.hex(),
            "interval": interval, "uv": (u, v, width, height), "mode": mode,
            "texture": texture, "tail": tail}


def read_cursor(data):
    r = Reader(data)
    r.version(1)
    parameters = r.fields("4f")
    atlas = r.string()
    r.finish()
    return {"parameters": parameters, "atlas": atlas}


def read_font(data):
    r = Reader(data)
    r.version(1)
    metrics = r.fields("2f")
    sizes = {}
    for _ in range(r.count()):
        size, height, page_count = r.fields("IfI")
        pages = [r.string() for _ in range(page_count)]
        glyphs = {}
        for _ in range(r.count()):
            page, code, width, uv_width, u, v = r.fields("HH4f")
            if page >= page_count or code in glyphs:
                raise ValueError(f"invalid glyph in font size {size}")
            glyphs[code] = {"page": page, "width": width, "uv_width": uv_width, "u": u, "v": v}
        if size in sizes:
            raise ValueError(f"duplicate font size {size}")
        sizes[size] = {"uv_height": height, "pages": pages, "glyphs": glyphs}
    r.finish()
    return {"metrics": metrics, "sizes": sizes}


def read_keys(data):
    r = Reader(data)
    entries = [r.fields("III") for _ in range(r.count())]
    r.finish()
    return entries
