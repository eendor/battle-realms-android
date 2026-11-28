"""Compose labeled contact sheets of installed 3D models from the native model_audit renderer.

    python tools/model_audit.py [--groups dragon-buildings,props-and-trees,...]

Groups: dragon|serpent|lotus|wolf-units, dragon|serpent|lotus|wolf-buildings, props-and-trees.
Sheets are written to the ignored generated/model-audit/<group>.png and render only the
player's own installed files; nothing from them belongs in source control.
"""
import argparse
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

PORT = Path(__file__).resolve().parents[1]
GAME = PORT.parent
EXE = PORT / "build/host" / "model_audit.exe"
TILE = 384
ALL = [f"{c}-{k}" for c in ("dragon", "serpent", "lotus", "wolf") for k in ("units", "buildings")] + ["props-and-trees"]


def font(size):
    for name in ("georgiab.ttf", "georgia.ttf", "DejaVuSerif-Bold.ttf", "arial.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default()


def sheet(group, work, out):
    manifest = [line.split("|") for line in (work / group / "manifest.txt").read_text(encoding="utf-8").splitlines() if line]
    cols = 6 if len(manifest) > 12 else 4
    rows = (len(manifest) + cols - 1) // cols
    label_h, pad, head = 64, 14, 96
    w, h = cols * (TILE + pad) + pad, head + rows * (TILE + label_h + pad) + pad
    img = Image.new("RGB", (w, h), (24, 20, 17))
    draw = ImageDraw.Draw(img)
    title = group.replace("-", " ").title()
    draw.text((pad, 22), f"{title}  -  {len(manifest)} models", font=font(44), fill=(236, 206, 132))
    small, tiny = font(24), font(17)
    for i, (n, label, verts, tris, pieces, height) in enumerate(manifest):
        x = pad + (i % cols) * (TILE + pad)
        y = head + (i // cols) * (TILE + label_h + pad)
        draw.rectangle([x - 1, y - 1, x + TILE, y + TILE + label_h], fill=(44, 38, 32), outline=(150, 118, 64))
        raw = (work / group / f"{n}.rgba").read_bytes()
        tile = Image.frombytes("RGBA", (TILE, TILE), raw)
        img.paste(tile, (x, y), tile)
        draw.text((x + 8, y + TILE + 6), label[:34], font=small, fill=(246, 234, 204))
        info = f"{tris} tris  {float(height):.1f} u tall" + (f"  {pieces} pieces" if int(pieces) else "")
        draw.text((x + 8, y + TILE + 36), info, font=tiny, fill=(190, 170, 130))
    img.save(out / f"{group}.png", optimize=True)
    return len(manifest)


def main():
    cli = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    cli.add_argument("--groups", default=",".join(ALL))
    args = cli.parse_args()
    subprocess.run(["ninja", "model_audit"], cwd=PORT / "build/host", check=True)
    out = PORT / "generated/model-audit"
    work = out / "tiles"
    out.mkdir(parents=True, exist_ok=True)
    for group in [g.strip() for g in args.groups.split(",") if g.strip()]:
        subprocess.run([str(EXE), str(GAME), str(work), group], check=True)
        print(f"{group}.png: {sheet(group, work, out)} models")


if __name__ == "__main__":
    main()
