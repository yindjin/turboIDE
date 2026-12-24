#!/usr/bin/env python3
"""Buat ulang semua ikon aplikasi dari logo/turboIDE-icon.png (perlu Pillow & NumPy):

    python3 logo/buat-ikon.py

Hasilnya: turboide.ico (Windows), turboIDE.icns (macOS), dan PNG per ukuran (Linux) di resources/.
Latar logo yang tembus pandang tidak merata diganti ubin navy bersudut bulat. Ikon 32 px ke bawah
memakai badan turbo saja: garis kecepatannya hanya menjadi noda di ukuran itu.
"""
import struct
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
NAVY = (1, 0, 41)                          # warna latar logo
TOP, BOTTOM = (16, 14, 58), (1, 0, 30)     # gradasi ubin
SMALL = 32                                 # sampai ukuran ini: badan turbo saja
# Tepi kiri rumah turbo (koordinat logo): semua di sebelah kirinya adalah garis kecepatan.
HOUSING = [(362, 850), (372, 770), (392, 700), (425, 635), (462, 585), (520, 520), (600, 470), (700, 430), (900, 360),
           (1600, 300), (1600, 1200), (700, 1200), (560, 1150), (480, 1100), (420, 1030), (385, 960), (366, 900)]


def artwork():
    """Gambar turbo tanpa latar: (lengkap, badan saja)."""
    logo = Image.open(ROOT / "logo/turboIDE-icon.png").convert("RGBA")
    flat = Image.new("RGBA", logo.size, NAVY + (255,))
    flat.alpha_composite(logo)
    # Latar = piksel mirip navy yang tersambung ke tepi gambar (bagian gelap di dalam turbo tidak ikut).
    near = np.abs(np.asarray(flat.convert("RGB")).astype(int) - NAVY).max(axis=2) <= 22
    fill = Image.new("L", (logo.width + 2, logo.height + 2), 255)
    fill.paste(Image.fromarray(np.uint8(near) * 255), (1, 1))
    ImageDraw.floodfill(fill, (0, 0), 128)
    alpha = Image.fromarray(np.uint8(np.asarray(fill)[1:-1, 1:-1] != 128) * 255)
    body = Image.new("L", logo.size, 0)
    ImageDraw.Draw(body).polygon(HOUSING, fill=255)
    body = Image.fromarray(np.minimum(np.asarray(alpha), np.asarray(body)))
    out = []
    for mask in (alpha, body):
        art = flat.copy()
        art.putalpha(mask.filter(ImageFilter.GaussianBlur(0.8)))
        out.append(art.crop(mask.getbbox()))
    return out


def icon(art, size, tile=1.0, radius=0.215, width=0.87, shadow=False):
    """Ikon `size` px: ubin selebar `tile` kanvas, gambar selebar `width` ubin."""
    n = max(1024, size)
    t = round(n * tile)
    o = (n - t) // 2
    big = Image.new("L", (n * 4, n * 4), 0)
    ImageDraw.Draw(big).rounded_rectangle([o * 4, o * 4, (o + t) * 4 - 1, (o + t) * 4 - 1], t * radius * 4, fill=255)
    shape = big.resize((n, n), Image.LANCZOS)
    ramp = np.clip((np.arange(n) - o) / t, 0, 1)[:, None, None]
    im = Image.fromarray(np.uint8(np.round((1 - ramp) * TOP + ramp * BOTTOM)).repeat(n, axis=1)).convert("RGBA")
    k = width * t / art.width
    pic = art.convert("RGBa").resize((round(art.width * k), round(art.height * k)), Image.LANCZOS).convert("RGBA")
    im.alpha_composite(pic, ((n - pic.width) // 2, (n - pic.height) // 2))
    im.putalpha(shape)
    if shadow:  # bayangan ikon macOS 11-15; macOS 26 membingkai ulang sendiri
        base = Image.new("RGBA", (n, n))
        base.putalpha(shape.point(lambda a: a // 2))
        base = base.filter(ImageFilter.GaussianBlur(n * 14 / 1024))
        canvas = Image.new("RGBA", (n, n))
        canvas.alpha_composite(base, (0, n * 12 // 1024))
        canvas.alpha_composite(im)
        im = canvas
    im = im.convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")
    return im.filter(ImageFilter.UnsharpMask(0.6, 60, 0)) if size <= 48 else im


def ico(images):
    """Isi .ico dengan susunan lazim Windows: BMP 32-bit, dan PNG hanya untuk 256 px."""
    blobs = []
    for im in images:
        w, h = im.size
        if w < 256:
            pixels = im.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
            mask = bytes((w + 31) // 32 * 4 * h)  # kosong: transparansi memakai alpha
            head = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(pixels) + len(mask), 0, 0, 0, 0)
            blobs.append(head + pixels + mask)
        else:
            png = BytesIO()
            im.save(png, "PNG", optimize=True)
            blobs.append(png.getvalue())
    out = struct.pack("<HHH", 0, 1, len(images))
    offset = len(out) + 16 * len(images)
    for im, blob in zip(images, blobs):
        out += struct.pack("<BBBBHHII", im.width % 256, im.height % 256, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    return out + b"".join(blobs)


def main():
    full, body = artwork()

    def app_icon(size):
        return icon(body, size, width=0.9) if size <= SMALL else icon(full, size)

    for size in (16, 24, 32, 48, 64, 128, 256, 512):
        path = ROOT / f"resources/linux/icons/hicolor/{size}x{size}/apps/turboide.png"
        path.parent.mkdir(parents=True, exist_ok=True)
        app_icon(size).save(path, optimize=True)

    sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)
    (ROOT / "resources/windows/turboide.ico").write_bytes(ico([app_icon(s) for s in sizes]))

    def mac_icon(size):  # kisi ikon Apple: ubin 824 dari 1024
        small = size <= SMALL
        return icon(body if small else full, size, tile=824 / 1024, radius=0.225, width=0.9 if small else 0.87, shadow=True)

    mac_icon(1024).save(ROOT / "resources/macos/turboIDE.icns",
                        append_images=[mac_icon(s) for s in (16, 32, 64, 128, 256, 512)])


if __name__ == "__main__":
    main()
