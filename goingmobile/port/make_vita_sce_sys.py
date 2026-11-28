#!/usr/bin/env python3
"""Generate the PS Vita bubble art for this port.

The Vita's package installer rejects any LiveArea PNG that is not an 8-bit
indexed image (IHDR bit depth 8, colour type 3) with error 0x8010113D, so the
PNGs are written by hand here instead of letting Pillow pick the format.

Usage: python make_vita_sce_sys.py [source-image]
"""
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
OUT = HERE / "src_vita" / "sce_sys"


def chunk(tag: bytes, data: bytes) -> bytes:
    return (struct.pack(">I", len(data)) + tag + data +
            struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))


def write_indexed_png(path: Path, img: Image.Image) -> None:
    """Write an 8-bit palette PNG with no alpha trickery."""
    img = img.convert("RGB")
    q = img.quantize(colors=256, method=Image.MEDIANCUT, dither=Image.NONE)
    palette = q.getpalette()[:768]
    palette += [0] * (768 - len(palette))
    w, h = q.size
    idx = q.tobytes()  # one byte per pixel: 8-bit palette indices
    raw = bytearray()
    for y in range(h):
        raw.append(0)  # filter type 0 for every scanline
        raw += idx[y * w:(y + 1) * w]
    out = b"\x89PNG\r\n\x1a\n"
    out += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
    out += chunk(b"PLTE", bytes(palette))
    out += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    out += chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)


def main() -> None:
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "src" / "launcher" / "assets" / "banner.png"
    art = Image.open(src).convert("RGB")

    # Bubble icon: square crop of the banner, nearest keeps the art crisp.
    w, h = art.size
    side = min(w, h)
    icon = art.crop(((w - side) // 2, (h - side) // 2, (w + side) // 2, (h + side) // 2))
    write_indexed_png(OUT / "icon0.png", icon.resize((128, 128), Image.NEAREST))

    # LiveArea backdrop: 960x544.
    write_indexed_png(OUT / "pic0.png", art.resize((960, 544), Image.LANCZOS))

    for name in ("icon0.png", "pic0.png"):
        data = (OUT / name).read_bytes()
        depth, ctype = data[24], data[25]
        print(f"{name}: {struct.unpack('>II', data[16:24])}, depth={depth}, colour_type={ctype}")


if __name__ == "__main__":
    main()
