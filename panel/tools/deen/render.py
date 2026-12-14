"""Render Ayah/Hadith cards (480x320) from deen_content.json. Text is drawn exactly as stored."""
import json, sys
from PIL import Image, ImageDraw, ImageFont
W, H = 480, 320
import os
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.environ.get('DEEN_DATA', os.path.join(HERE, 'data'))
F = DATA + '/fonts/'
AR_Q, AR_H, UR, EN = F+'KFGQPC-Hafs.otf', F+'Amiri-Regular.ttf', F+'NotoNastaliqUrdu[wght].ttf', F+'Nunito[wght].ttf'
_fc = {}
AR_DIG = str.maketrans('0123456789', '٠١٢٣٤٥٦٧٨٩')
def font(p, s, wght=None):
    k = (p, s, wght)
    if k not in _fc:
        f = ImageFont.truetype(p, s, layout_engine=ImageFont.Layout.RAQM)
        if wght:
            try: f.set_variation_by_axes([wght])
            except Exception: pass
        _fc[k] = f
    return _fc[k]

def wrap(text, f, maxw, rtl):
    kw = dict(direction='rtl') if rtl else {}
    words, lines, cur = text.split(' '), [], []
    for w in words:
        t = ' '.join(cur + [w])
        if cur and f.getlength(t, **kw) > maxw:
            lines.append(' '.join(cur)); cur = [w]
        else: cur.append(w)
    if cur: lines.append(' '.join(cur))
    return lines

def block(text, path, size, maxw, rtl, lh, wght=None):
    f = font(path, size, wght)
    lines = wrap(text, f, maxw, rtl)
    return dict(f=f, lines=lines, h=len(lines)*int(size*lh), size=size, lh=lh, rtl=rtl)

def layout(parts, avail_h, maxw):
    """parts: list of (text, path, start, min, lh, wght). Shrink all together until it fits."""
    scale = 1.0
    while True:
        bl = [block(t, p, max(mn, int(s*scale)), maxw, r, lh, wg) for (t, p, s, mn, r, lh, wg) in parts]
        gap = 8
        tot = sum(b['h'] for b in bl) + gap*(len(bl)-1) + 4
        if tot <= avail_h or scale < 0.3: return bl, tot, tot <= avail_h
        scale -= 0.04

def draw_block(d, b, y, colour):
    step = int(b['size']*b['lh'])
    for ln in b['lines']:
        kw = dict(direction='rtl') if b['rtl'] else {}
        w = b['f'].getlength(ln, **kw)
        d.text(((W - w)/2, y), ln, font=b['f'], fill=colour, **kw)
        y += step
    return y

def card(kind, title, ref, ar, ur, en, note, out):
    if kind == 'ayah':
        bg, band, acc, arc, urc, enc = (10, 36, 32), (18, 60, 52), (212, 175, 55), (255, 255, 255), (220, 235, 225), (170, 200, 185)
        head, arfont = 'AYAH OF THE DAY', AR_Q
    else:
        bg, band, acc, arc, urc, enc = (40, 24, 52), (66, 40, 84), (255, 190, 90), (255, 255, 255), (240, 225, 245), (200, 185, 210)
        head, arfont = 'HADITH FOR KIDS', AR_H
    im = Image.new('RGB', (W, H), bg); d = ImageDraw.Draw(im)
    d.rectangle([0, 0, W, 26], fill=band)
    d.text((10, 5), head, font=font(EN, 13, 800), fill=acc)
    tf = font(EN, 13, 600); tw = tf.getlength(title)
    d.text((W-10-tw, 5), title, font=tf, fill=(235, 235, 235))
    foot = ref + (f'  ·  {note}' if note else '')
    ff = font(EN, 12, 600); fw = ff.getlength(foot)
    d.line([20, H-24, W-20, H-24], fill=band, width=1)
    d.text(((W-fw)/2, H-20), foot, font=ff, fill=acc)
    top, bottom = 32, H-28
    ar = ar.replace(' … ', '\u00a0… ')  # keep the … with the word before it
    parts = [(ar, arfont, 30, 15, True, 1.75 if kind=='ayah' else 1.6, None),
             (ur, UR, 19, 11, True, 2.0, 400),
             (en, EN, 14, 9, False, 1.3, 500)]
    bl, tot, ok = layout(parts, bottom-top, W-30)
    y = top + (bottom-top-tot)//2
    for b, col in zip(bl, (arc, urc, enc)):
        y = draw_block(d, b, y, col) + (12 if b is bl[1] else 8)
    im.save(out, quality=65, optimize=True)
    return ok, [b['size'] for b in bl]

if __name__ == '__main__':
    d = json.load(open(os.path.join(DATA, 'deen_content.json'))); CARDS = os.path.join(DATA, 'cards'); os.makedirs(CARDS, exist_ok=True)
    rep = []
    for i, x in enumerate(d['ayahs'], 1):
        ar = ' '.join(v['ar'] + ' ' + str(v['a']).translate(AR_DIG) for v in x['verses'])
        ur = ' '.join(v['ur'].rstrip('۔ ') + '۔' for v in x['verses']); en = ' • '.join(v['en'] for v in x['verses'])
        ok, sz = card('ayah', x['title'], x['ref'], ar, ur, en, '', f'{CARDS}/ayah_{i:02d}.jpg'); rep.append(('A', i, ok, sz))
    for i, x in enumerate(d['hadith'], 1):
        note = (x['grade'].split(' (')[0]) + (' · part' if x['part'] else '')
        ok, sz = card('hadith', x['topic'], x['ref'], x['ar'], x['ur'], x['en'], note, f'{CARDS}/hadith_{i:02d}.jpg'); rep.append(('H', i, ok, sz))
    for r in rep:
        if not r[2] or min(r[3]) < 12: print(r)
    print('done', len(rep))
