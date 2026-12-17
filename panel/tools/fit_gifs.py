"""Make the GIFs in status_panel/data fit the panel: at most 480x320 (or smaller with -small),
same speed. The originals are kept in panel/gifs_original. Then upload the data folder with
the LittleFS upload tool.

    python panel/tools/fit_gifs.py           fit to the screen (480 x 320)
    python panel/tools/fit_gifs.py -small    half size (240 x 160): plays much smoother
"""
import os, shutil, sys
from PIL import Image, ImageSequence

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "status_panel", "data")
KEEP = os.path.join(HERE, "..", "gifs_original")
ROOM = 900 * 1024          # the storage area is 1 MB; leave some for the file system itself

def fit(path, max_w, max_h):
    im = Image.open(path)
    w, h = im.size
    k = min(max_w / w, max_h / h, 1.0)
    if k >= 1.0:
        return False
    size = (max(1, round(w * k)), max(1, round(h * k)))
    frames, durs = [], []
    for f in ImageSequence.Iterator(im):
        frames.append(f.convert("RGB").resize(size, Image.LANCZOS))
        durs.append(f.info.get("duration", 50))
    os.makedirs(KEEP, exist_ok=True)
    keep = os.path.join(KEEP, os.path.basename(path))
    if not os.path.exists(keep):
        shutil.copy2(path, keep)
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=durs, loop=0, optimize=True)
    return True

def main():
    small = "-small" in sys.argv
    max_w, max_h = (240, 160) if small else (480, 320)
    if not os.path.isdir(DATA):
        print("No folder", os.path.normpath(DATA)); return
    names = sorted(n for n in os.listdir(DATA) if n.lower().endswith(".gif"))
    if not names:
        print("No GIFs in", os.path.normpath(DATA)); return
    total = 0
    for n in names:
        p = os.path.join(DATA, n)
        changed = fit(p, max_w, max_h)
        im = Image.open(p)
        size = os.path.getsize(p); total += size
        print(f"{n}: {im.size[0]} x {im.size[1]}, {getattr(im, 'n_frames', 1)} frames, {size // 1024} KB" + ("  (resized)" if changed else ""))
    print(f"Total {total // 1024} KB of about {ROOM // 1024} KB.")
    if total > ROOM:
        print("Too big for the board: remove a GIF, or run again with -small.")
    if len(names) > 8:
        print("The panel plays the first 8 GIFs only.")

if __name__ == "__main__":
    main()
