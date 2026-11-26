"""Inspect installed AI profiles, Windows script module exports, TGA and WAV members."""
import configparser
from pathlib import Path
import struct


def profile(data):
    ini = configparser.ConfigParser(interpolation=None)
    ini.optionxform = str
    ini.read_string(data.decode("utf-8-sig"))
    settings = dict(ini["AIPlayerSettings"])
    return {"name": settings.pop("Name"), "parameters": {k: int(v) for k, v in settings.items()}}


def script_exports(data):
    if data[:2] != b"MZ":
        raise ValueError("missing DOS header")
    pe, = struct.unpack_from("<I", data, 60)
    if data[pe:pe+4] != b"PE\0\0":
        raise ValueError("missing PE signature")
    machine, count, _, _, _, opt_size, flags = struct.unpack_from("<HHIIIHH", data, pe + 4)
    opt = pe + 24
    if machine != 0x14c or not flags & 0x2000 or struct.unpack_from("<H", data, opt)[0] != 0x10b:
        raise ValueError("expected i386 PE32 DLL")
    sections = []
    for i in range(count):
        base = opt + opt_size + i * 40
        _, rva, size, offset = struct.unpack_from("<IIII", data, base + 8)
        if offset + size > len(data):
            raise ValueError("section exceeds file bounds")
        sections.append((rva, size, offset))

    def locate(rva, n):
        for address, size, offset in sections:
            delta = rva - address
            if 0 <= delta <= size - n:
                return offset + delta
        raise ValueError("unmapped script export")

    table_rva, = struct.unpack_from("<I", data, opt + 96)
    table = locate(table_rva, 40)
    n, names_rva = struct.unpack_from("<I4xI", data, table + 24)
    names = locate(names_rva, n * 4)
    exports = []
    for index in range(n):
        address, = struct.unpack_from("<I", data, names + index * 4)
        start = locate(address, 1)
        end = data.index(0, start, start + 2048)
        locate(address, end - start + 1)
        exports.append(data[start:end].decode("ascii"))
    return exports


def wave_info(data):
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("expected RIFF WAVE")
    end = 8 + struct.unpack_from("<I", data, 4)[0]
    if end > len(data):
        raise ValueError("short RIFF file")
    pos = 12
    info = {}
    while pos < end:
        tag, length = struct.unpack_from("<4sI", data, pos)
        pos += 8
        if pos + length > end:
            raise ValueError("truncated WAV chunk")
        if tag == b"fmt ":
            if length < 16:
                raise ValueError("truncated WAV format")
            codec, channels, rate, _, align, bits = struct.unpack_from("<HHIIHH", data, pos)
            info.update(codec=codec, channels=channels, hz=rate, block_align=align, bits=bits)
        elif tag == b"data":
            info["payload_bytes"] = length
        pos += length + (length % 2)
    if not info.get("hz") or "payload_bytes" not in info:
        raise ValueError("incomplete WAV")
    return info


def tga_info(data):
    id_len, cmap, kind, _, cmap_len, cmap_bits, _, _, w, h, bits, descriptor = struct.unpack_from("<BBBHHBHHHHBB", data)
    pos = 18 + id_len + cmap_len * ((cmap_bits + 7) // 8)
    if not w or not h or not bits or pos > len(data):
        raise ValueError("invalid TGA header")
    if kind in (1, 2, 3) and pos + w*h*((bits+7)//8) > len(data):
        raise ValueError("short TGA pixels")
    return dict(width=w, height=h, pixel_depth=bits, kind=kind, descriptor=descriptor, color_map=cmap)
