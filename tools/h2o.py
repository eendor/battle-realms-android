"""Read-only, CRC-checked access to the installed H2O version 7 archives."""
import ctypes
from dataclasses import dataclass
from functools import lru_cache
import os
from pathlib import Path
import struct
import zlib


HEADER = struct.Struct("<IIIIQQ")
RECORD = struct.Struct("<IiIIIIQII")
BLOCK = struct.Struct("<III")
LIMIT = 256 * 1024 * 1024


def exact(stream, size):
    data = stream.read(size)
    if len(data) != size:
        raise ValueError("truncated H2O structure")
    return data


@lru_cache(maxsize=1)
def codec():
    libname = "blast.dll" if os.name == "nt" else "blast.so"
    lib = ctypes.CDLL(str(Path(__file__).resolve().parents[1] / ".cache" / libname))
    lib.expand_member.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_uint]
    lib.expand_member.restype = ctypes.c_int
    return lib


def block(stream, expected=None):
    stored, raw, checksum = BLOCK.unpack(exact(stream, BLOCK.size))
    if expected is not None and (stored, raw, checksum) != expected:
        raise ValueError("inconsistent H2O block header")
    if max(stored, raw) > LIMIT:
        raise ValueError("member exceeds inspection memory limit")
    data = exact(stream, stored)
    if raw != stored:
        output = ctypes.create_string_buffer(raw)
        if not codec().expand_member(data, stored, output, raw):
            raise ValueError("invalid DCL compressed data")
        data = output.raw
    if zlib.crc32(data) != checksum:
        raise ValueError("H2O block checksum mismatch")
    return data


def string_table(data):
    if len(data) < 8:
        raise ValueError("missing string table header")
    count, size = struct.unpack_from("<II", data)
    strings = data[8:].decode("utf-16-le").split("\0")
    if size != len(data) or len(strings) != count + 1 or strings[-1]:
        raise ValueError("invalid H2O string table")
    return strings[:-1]


@dataclass(frozen=True)
class Entry:
    path: str
    wrapped: bool
    offset: int
    size: int
    stored: int
    crc32: int


class Archive:
    def __init__(self, path):
        self.path = Path(path)
        length = self.path.stat().st_size
        with self.path.open("rb") as stream:
            banner = exact(stream, 481)
            if not banner.startswith(b"//****") or banner[-1] != 26:
                raise ValueError("invalid H2O banner")
            version, count, _, _, _, _ = HEADER.unpack(exact(stream, HEADER.size))
            if version != 7 or count > min(1_000_000, length // (2 * RECORD.size)):
                raise ValueError("unsupported H2O version or index size")
            records = exact(stream, count * RECORD.size)
            if records != exact(stream, len(records)):
                raise ValueError("divergent H2O indexes")
            dirs, dirs_copy, names, names_copy = [block(stream) for _ in range(4)]
            if dirs != dirs_copy or names != names_copy:
                raise ValueError("divergent H2O string tables")
            directories = string_table(dirs)
            filenames = string_table(names)
            directory_counts = struct.unpack("<II", exact(stream, 8))
            if directory_counts != (len(directories), len(directories)):
                raise ValueError("invalid H2O directory table")
            exact(stream, 8 * len(directories))
            start = stream.tell()

        self.entries = []
        for flag, directory, name, raw, stored, _, offset, crc, _ in RECORD.iter_unpack(records):
            if flag not in (0, 1) or directory < -1 or directory >= len(directories) or name >= len(filenames):
                raise ValueError("invalid H2O member metadata")
            if offset < start or offset + stored + BLOCK.size * flag > length:
                raise ValueError("H2O member outside archive")
            if not flag and stored != raw:
                raise ValueError("inconsistent uncompressed length")
            prefix = directories[directory] + "/" if directory != -1 else ""
            self.entries.append(Entry((prefix + filenames[name]).replace("\\", "/"), bool(flag), offset, raw, stored, crc))

    def read(self, entry):
        with self.path.open("rb") as stream:
            stream.seek(entry.offset)
            if entry.wrapped:
                # A zero-byte debug text entry occupies just a block header.
                # Its writer left a nonzero compressed count and checksum.
                if entry.size == entry.stored == 0:
                    _, raw, _ = BLOCK.unpack(exact(stream, BLOCK.size))
                    if raw:
                        raise ValueError("nonempty header for empty H2O member")
                    return b""
                return block(stream, (entry.stored, entry.size, entry.crc32))
            if entry.size > LIMIT:
                raise ValueError("member exceeds inspection memory limit")
            data = exact(stream, entry.size)
            if zlib.crc32(data) != entry.crc32:
                raise ValueError(f"member checksum mismatch: {entry.path}")
            return data
