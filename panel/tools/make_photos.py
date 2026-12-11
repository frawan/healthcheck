"""Turn the pictures in panel/photos/ into panel/status_panel/photos.h for the panel.

Each picture is resized to the screen (480 x 320) and saved as a JPG inside photos.h,
so the board can show it on plain USB power, without the laptop.

  Normal:            the picture is cropped to fill the screen (sides or top/bottom are cut).
  Name ends in -fit: the whole picture is shown, with a blurred copy behind it to fill
                     the gaps. Use it for slides, text or very wide panoramas.
                     Example: "2-garden-fit.png"

Pictures are shown in name order, so start the names with 1-, 2-, 3- ...

Run from the healthcheck folder:   py panel\\tools\\make_photos.py
Needs Pillow once:                 py -m pip install pillow

panel/photos/ and photos.h are ignored by git, so your pictures never go to GitHub.
"""
from pathlib import Path
from io import BytesIO
import sys

try:
    from PIL import Image, ImageFilter, ImageEnhance, ImageOps, ImageStat
except ImportError:
    sys.exit("Pillow is not installed. Run:  py -m pip install pillow")

W, H = 480, 320
QUALITY = 82
ROOM = 1_800_000          # bytes left for pictures with "Huge APP (3MB No OTA)"
EXTS = {".jpg", ".jpeg", ".png", ".webp", ".bmp"}

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "photos"
OUT = ROOT / "status_panel" / "photos.h"


def cover(img, w, h):
    """Scale so the picture fills w x h, then cut the centre."""
    return ImageOps.fit(img, (w, h), Image.LANCZOS, centering=(0.5, 0.5))


def fit_with_backdrop(img, w, h):
    """Whole picture in the middle, blurred and darkened copy behind it.
    Plain backgrounds (slides, drawings) get their own edge colour instead."""
    wide = img.width / img.height > w / h
    edges = [img.crop((0, 0, img.width, 6)), img.crop((0, img.height - 6, img.width, img.height))] if wide \
        else [img.crop((0, 0, 6, img.height)), img.crop((img.width - 6, 0, img.width, img.height))]
    if all(max(ImageStat.Stat(e).stddev) < 12 for e in edges):
        edge = edges[0].resize((1, 1), Image.BOX).getpixel((0, 0))
        back = Image.new("RGB", (w, h), edge)
        front = img.copy()
        front.thumbnail((w, h), Image.LANCZOS)
        back.paste(front, ((w - front.width) // 2, (h - front.height) // 2))
        return back
    back = cover(img, w // 4, h // 4).filter(ImageFilter.GaussianBlur(4)).resize((w, h), Image.BILINEAR)
    back = ImageEnhance.Brightness(back).enhance(0.55)
    front = img.copy()
    front.thumbnail((w, h), Image.LANCZOS)
    back.paste(front, ((w - front.width) // 2, (h - front.height) // 2))
    return back


def convert(path):
    img = ImageOps.exif_transpose(Image.open(path)).convert("RGB")
    out = fit_with_backdrop(img, W, H) if path.stem.lower().endswith("-fit") else cover(img, W, H)
    buf = BytesIO()
    # Baseline JPG (not progressive): the board's decoder only reads baseline.
    out.save(buf, "JPEG", quality=QUALITY, optimize=True, progressive=False, subsampling="4:2:0")
    return buf.getvalue()


def main():
    SRC.mkdir(exist_ok=True)
    files = sorted(p for p in SRC.iterdir() if p.suffix.lower() in EXTS)
    if not files:
        sys.exit(f"No pictures found. Put JPG or PNG files in {SRC} and run again.")

    lines = ["// Made by panel/tools/make_photos.py - do not edit. Ignored by git.",
             "#pragma once", "#include <stdint.h>", ""]
    total = 0
    for i, p in enumerate(files):
        data = convert(p)
        total += len(data)
        print(f"  {i + 1:2}. {p.name:40} {len(data) // 1024:4} KB")
        lines.append(f"// {p.name}")
        lines.append(f"static const uint8_t photo_{i}[] = {{")
        for k in range(0, len(data), 24):
            lines.append("  " + ",".join(f"0x{b:02x}" for b in data[k:k + 24]) + ",")
        lines.append("};")
        lines.append("")

    lines.append("struct Photo { const uint8_t* data; uint32_t len; };")
    lines.append("static const Photo PHOTOS[] = {")
    lines += [f"  {{photo_{i}, sizeof(photo_{i})}}," for i in range(len(files))]
    lines.append("};")
    lines.append(f"#define PHOTO_COUNT {len(files)}")
    OUT.write_text("\n".join(lines) + "\n", encoding="ascii")

    print(f"\n{len(files)} pictures, {total // 1024} KB in total -> {OUT}")
    if total > ROOM:
        print(f"WARNING: more than about {ROOM // 1024} KB will not fit. Remove some pictures.")
    print("Arduino IDE: Tools > Partition Scheme > Huge APP (3MB No OTA/1MB SPIFFS), then Upload.")


if __name__ == "__main__":
    main()
