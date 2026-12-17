"""Dimensioned drawing of the panel case (A4 landscape, true 1:1 scale), from model.py's numbers."""
from reportlab.lib.pagesizes import A4, landscape
from reportlab.lib.units import mm
from reportlab.pdfgen import canvas
from reportlab.lib import colors

src = open('/home/claude/case/model.py').read().split('if __name__')[0]
G = {}
exec(src, G)
W, H, D = G['OUT_W'], G['OUT_H'], G['DEPTH']          # 104, 62.4, 44
FOOT = G['FOOT_H']
X = lambda x_pre: x_pre + W / 2        # front view: model x (before mirroring) -> mm from the left edge
Y = lambda y: y + H / 2                # mm from the bottom of the body (feet hang below)

PW, PH = landscape(A4)
INK, DIM, HID = colors.HexColor('#111111'), colors.HexColor('#c2410c'), colors.HexColor('#6b7280')
c = canvas.Canvas('/home/claude/case/panel_case_drawing.pdf', pagesize=landscape(A4))
c.setTitle('System Status panel case - dimensions')

def P(x, y): return x * mm, y * mm
def line(x1, y1, x2, y2, col=INK, w=0.8, dash=None):
    c.setStrokeColor(col); c.setLineWidth(w); c.setDash(*(dash or [])); c.line(*P(x1, y1), *P(x2, y2)); c.setDash()
def rect(x, y, w, h, col=INK, lw=0.8, dash=None, r=0):
    c.setStrokeColor(col); c.setLineWidth(lw); c.setDash(*(dash or []))
    if r: c.roundRect(x * mm, y * mm, w * mm, h * mm, r * mm, stroke=1, fill=0)
    else: c.rect(x * mm, y * mm, w * mm, h * mm, stroke=1, fill=0)
    c.setDash()
def circle(x, y, r, col=INK, lw=0.8, dash=None, fill=False):
    c.setStrokeColor(col); c.setFillColor(col); c.setLineWidth(lw); c.setDash(*(dash or [])); c.circle(x * mm, y * mm, r * mm, stroke=1, fill=1 if fill else 0); c.setDash()
def text(x, y, s, size=7.5, col=INK, anchor='l', bold=False):
    c.setFillColor(col); c.setFont('Helvetica-Bold' if bold else 'Helvetica', size)
    {'l': c.drawString, 'c': c.drawCentredString, 'r': c.drawRightString}[anchor](x * mm, y * mm, s)
def arrow(x, y, dx, dy):
    import math
    a = math.atan2(dy, dx); L = 1.6
    for s in (0.35, -0.35):
        line(x, y, x - L * math.cos(a + s), y - L * math.sin(a + s), DIM, 0.6)
def hdim(x1, x2, y, label, ext_from=None):
    if ext_from is not None:
        for xx in (x1, x2): line(xx, ext_from, xx, y + (1 if y > ext_from else -1), DIM, 0.3)
    line(x1, y, x2, y, DIM, 0.5); arrow(x1, y, -1, 0); arrow(x2, y, 1, 0)
    text((x1 + x2) / 2, y + 0.9, label, 7, DIM, 'c')
def vdim(y1, y2, x, label, ext_from=None):
    if ext_from is not None:
        for yy in (y1, y2): line(ext_from, yy, x + (1 if x > ext_from else -1), yy, DIM, 0.3)
    line(x, y1, x, y2, DIM, 0.5); arrow(x, y1, 0, -1); arrow(x, y2, 0, 1)
    c.saveState(); c.translate((x - 0.9) * mm, (y1 + y2) / 2 * mm); c.rotate(90)
    c.setFillColor(DIM); c.setFont('Helvetica', 7); c.drawCentredString(0, 0, label); c.restoreState()
def title(x, y, s): text(x, y, s, 9, INK, 'l', True)
def frame(page, sub):
    rect(6, 6, PW / mm - 12, PH / mm - 12, HID, 0.4)
    text(10, PH / mm - 13, 'System Status panel case', 13, INK, 'l', True)
    text(10, PH / mm - 18.5, sub, 8, HID)
    text(PW / mm - 10, PH / mm - 13, f'Sheet {page} of 2', 8, HID, 'r')
    text(PW / mm - 10, 9, 'All sizes in mm. Printed at 100% this sheet is 1:1 - the 50 mm bar below should measure 50 mm.', 7, HID, 'r')
    line(237, 16, 287, 16, INK, 1.2); line(237, 15, 237, 17); line(287, 15, 287, 17); text(262, 17.5, '50 mm', 7, INK, 'c')

# ================================================================ sheet 1: front part
frame(1, 'Front part (panel_case_front.stl) - PLA, white - print face down, supports only under the 4 feet')

# ---- front view (as seen from the front)
fx, fy = 82, 40
title(fx, fy + H + 24 + D + 10, '')
text(fx, fy - 15, 'FRONT VIEW', 8, INK, 'l', True)
rect(fx, fy, W, H, r=5)
for fxp in (-40, 40):                       # feet
    rect(fx + X(fxp) - 4, fy - FOOT, 8, FOOT, HID, 0.5)
wx0, wy0 = X(G['win_x0']), Y(G['win_y0'])
ww, wh = G['ACT_W'] + 3, G['ACT_H'] + 3
rect(fx + wx0, fy + wy0, ww, wh)
rect(fx + wx0 - 1.6, fy + wy0 - 1.6, ww + 3.2, wh + 3.2, HID, 0.4)
text(fx + wx0 + ww / 2, fy + wy0 + wh / 2, 'screen window (picture)', 7, HID, 'c')
for hx in (G['hole_x0'], G['hole_x0'] + G['HOLE_DX']):
    for hy in (G['hole_y0'], G['hole_y0'] + G['HOLE_DY']):
        circle(fx + X(hx), fy + Y(hy), 2.8, HID, 0.5, [2, 1]); circle(fx + X(hx), fy + Y(hy), 1.3, HID, 0.5, [2, 1])
hdim(fx, fx + W, fy - 8, f'{W:.0f}', fy - FOOT)
vdim(fy, fy + H, fx + W + 8, f'{H:.1f} body', fy)
vdim(fy - FOOT, fy + H, fx + W + 15, f'{H + FOOT:.1f} with feet', fy - FOOT)
hdim(fx, fx + wx0, fy + H + 5, f'{wx0:.1f}', fy + wy0 + wh)
hdim(fx + wx0, fx + wx0 + ww, fy + H + 5, f'window {ww:.1f}', fy + wy0 + wh)
vdim(fy + wy0, fy + wy0 + wh, fx + wx0 + ww + 4, f'{wh:.1f}')
vdim(fy, fy + wy0, fx + wx0 + ww + 4, f'{wy0:.1f}')
h1x, h2x = fx + X(G['hole_x0']), fx + X(G['hole_x0'] + G['HOLE_DX'])
h1y, h2y = fy + Y(G['hole_y0']), fy + Y(G['hole_y0'] + G['HOLE_DY'])
hdim(h1x, h2x, fy + H + 11, f"screen posts {G['HOLE_DX']:.0f} c/c (hidden)", h2y)
vdim(h1y, h2y, fx + 7, f"{G['HOLE_DY']:.1f} c/c")
text(fx, fy - 21, 'Posts: dia 5.6, 3.0 tall from the inside of the front, pilot hole dia 2.6 x 4 deep for M3 x 5 screws.', 6.5, HID)

# ---- top view (looking down, front edge at the bottom)
tx, ty = fx, fy + H + 22
text(tx, ty + D + 3, 'TOP VIEW (front edge at the bottom)', 8, INK, 'l', True)
rect(tx, ty, W, D, r=1)
for i, px in enumerate([-32, 0, 32]):
    cx, cz = tx + X(px), ty + G['PAD_Z']
    circle(cx, cz, 8); circle(cx, cz, 7)
    rect(cx - 12.4, ty + G['PAD_Z'] - 12.4, 24.8, 24.8, HID, 0.4, [2, 1])
    text(cx, cz - 1.2, ['screen', 'play', 'volume'][i], 6.5, INK, 'c')
hdim(tx, tx + X(-32), ty + D + 9, f'{X(-32):.0f}')
hdim(tx + X(-32), tx + X(0), ty + D + 9, '32')
hdim(tx + X(0), tx + X(32), ty + D + 9, '32')
vdim(ty, ty + G['PAD_Z'], tx - 5, f"{G['PAD_Z']:.0f}")
vdim(ty, ty + D, tx - 12, f'{D:.0f} deep', ty)
text(tx + W + 4, ty + 26, 'Engraved rings dia 16, 0.8 deep.', 6.5, HID)
text(tx + W + 4, ty + 22, 'Under each ring the roof is thinned', 6.5, HID)
text(tx + W + 4, ty + 18, 'to 1.2 mm (dashed 24.8 square)', 6.5, HID)
text(tx + W + 4, ty + 14, 'for the touch pad module.', 6.5, HID)

# ---- left side view (USB side), front at the right
sx, sy = 18, fy
text(sx, sy - 15, 'LEFT SIDE (USB)', 8, INK, 'l', True)
rect(sx, sy, D, H, r=1)
ub = G['usb_cut'].bounding_box()
uz0, uz1 = ub[2], min(ub[5], D)
SX = lambda z: sx + D - z               # front face on the right, next to the front view
rect(SX(uz1), sy + Y(ub[1]), uz1 - uz0, ub[4] - ub[1])
text(SX((uz0 + uz1) / 2), sy + Y((ub[1] + ub[4]) / 2) - 1, 'USB', 6.5, INK, 'c')
circle(SX(G['SCREW_Z']), sy + Y(G['TAB_Y'][-1]), 1.4)
hdim(sx, sx + D, sy - 8, f'{D:.0f}', sy)
hdim(SX(uz1), SX(uz0), sy + Y(ub[4]) + 3, f'{uz1 - uz0:.1f} (open to back)')
vdim(sy + Y(ub[1]), sy + Y(ub[4]), SX(uz0) + 4, f'{ub[4] - ub[1]:.0f}')
vdim(sy, sy + Y(ub[1]), SX(uz0) + 4, f'{Y(ub[1]):.1f}')
vdim(sy, sy + Y(G['TAB_Y'][-1]), sx - 4, f"{Y(G['TAB_Y'][-1]):.1f}")
text(sx, sy - 21, f"Screw hole dia 2.8, {D - G['SCREW_Z']:.1f} from the back edge.", 6.5, HID)
text(sx, sy - 25, f"Right side: same hole, {Y(G['TAB_Y'][1]):.1f} from the bottom.", 6.5, HID)

# ---- notes
nx, ny = 212, 70
text(nx, ny + 28, 'PRINT SETTINGS', 8, INK, 'l', True)
for i, s in enumerate(['FDM, PLA, white or light colour', '25% infill, 0.2 mm layers', 'Front part: face down, as the file is',
                       'Supports: only under the 4 feet', 'Volume about 34 cm3 (front) + 15 cm3 (back)']):
    text(nx, ny + 22 - i * 4.5, '- ' + s, 7)
c.showPage()

# ================================================================ sheet 2: bottom + back cover
frame(2, 'Bottom of the front part, and back cover (panel_case_back.stl) - print the cover outside face down')

# ---- bottom view (seen from below, front edge at the top, left/right as in the front view)
bx, by = 20, 128
text(bx, by + D + 4, 'BOTTOM OF FRONT PART (seen from below, front edge at the top)', 8, INK, 'l', True)
rect(bx, by, W, D, r=1)
BZ = lambda z: by + D - z
for fxp in (-40, 40):
    for fz in (7, D - 7):
        circle(bx + X(fxp), BZ(fz), 4)
gx0, gz0 = bx + X(G['FL_X'] - 4.5), BZ(G['FL_Z'] + 7)
rect(gx0, gz0, 9, 14, HID, 0.5, [2, 1])
text(bx + X(0), BZ(G['FL_Z']) - 1, 'LED', 6.5, HID, 'c')
hdim(bx, bx + X(-40), by - 6, f'{X(-40):.0f}', by)
hdim(bx + X(-40), bx + X(40), by - 6, '80 feet c/c', by)
vdim(BZ(7), BZ(D - 7), bx + W + 5, f'{D - 14:.0f} c/c', bx + W)
vdim(BZ(7), by + D, bx + W + 12, '7')
text(bx + W + 18, by + 8, 'Feet dia 8 (4 at top), 2.5 tall.', 6.5, HID)
text(bx + W + 18, by + 4, 'LED spot 9 x 14 (dashed): floor left 0.6 thick.', 6.5, HID)
vdim(BZ(G['FL_Z'] + 7), by + D, bx + X(0) + 8, f"{G['FL_Z'] - 7:.0f}")

# ---- back cover, seen from outside (from behind the case)
cx0, cy0 = 20, 44
CW, CH = G['IN_W'] - 2 * G['CL'], G['IN_H'] - 2 * G['CL']
CX = lambda x_pre: cx0 + CW / 2 - x_pre        # from behind, left and right swap
CY = lambda y: cy0 + y + CH / 2
text(cx0, cy0 + CH + 11, 'BACK COVER (seen from outside, behind the case)', 8, INK, 'l', True)
rect(cx0, cy0, CW, CH, r=1.0)
for i in range(-3, 4):
    for j in range(-3, 4):
        if i * i + j * j <= 10:
            circle(CX(G['SPK_X'] + i * 3.4), CY(G['SPK_Y'] + j * 3.4), 0.9)
circle(CX(G['SPK_X']), CY(G['SPK_Y']), 15.5, HID, 0.4, [2, 1])
for k in range(6):
    rect(CX(-17 + k * 6), CY(-24), 3, 10)
rect(CX(G['DF_X']) - 10.4, CY(G['DF_Y']) - 10.4, 20.8, 20.8, HID, 0.5, [2, 1])
text(CX(G['DF_X']), CY(G['DF_Y']) - 1, 'DFPlayer', 6.5, HID, 'c')
rect(CX(G['led_x']) - 4, CY(G['led_y']) - 7.5, 8, 15, HID, 0.5, [2, 1])
text(CX(G['led_x']), CY(G['led_y']) + 9, 'LED glow', 6.5, HID, 'c')
for sx_ in (-1, 1):
    tx0 = sx_ * (G['IN_W'] / 2 - 0.2) - (6 if sx_ > 0 else 0)
    rect(CX(tx0 + 6), CY(G['TAB_Y'][sx_] - 6), 6, 12, HID, 0.5, [2, 1])
slx = G['slot_x']
rect(CX(slx + 4), CY(G['esp_y0'] + 3), 6, G['ESP_W'] - 6, HID, 0.5, [2, 1])
text(CX(slx + 1), CY(G['esp_y0'] + G['ESP_W'] / 2) - 1, 'ESP', 6, HID, 'c')
hdim(cx0, cx0 + CW, cy0 - 7, f'{CW:.1f}', cy0)
vdim(cy0, cy0 + CH, cx0 - 6, f'{CH:.1f}', cx0)
hdim(cx0, CX(G['SPK_X']), cy0 + CH + 5, f"grille centre {CX(G['SPK_X']) - cx0:.1f}", cy0 + CH)
vdim(CY(G['SPK_Y']), cy0 + CH, CX(G['SPK_X']) + 19, f"{cy0 + CH - CY(G['SPK_Y']):.1f}")
hdim(cx0, CX(G['led_x']), cy0 - 13, f"LED centre {CX(G['led_x']) - cx0:.1f}")
text(cx0, cy0 - 19, 'Dashed = inside features: tabs (screw pilot dia 2.1), DFPlayer pocket, ESP32 slot block, LED spot (0.6 skin), speaker ring dia 31.',
     6.5, HID)
text(cx0, cy0 - 23, f"Cover plate 2.4 thick; tabs and blocks rise to {G['DEPTH'] - (G['ESP_COMP_Z'] - 2.5):.1f} total. Grille holes dia 1.8 on a 3.4 grid. Vents 3 x 10.", 6.5, HID)

# ---- notes and parts
nx, ny = 170, 92
text(nx, ny + 10, 'PARTS AND SCREWS', 8, INK, 'l', True)
rows = ['Front part + back cover: PLA, white, 25% infill',
        '4 x M3 x 5 mm screws: screen to posts',
        '2 x M2.5 x 8 mm screws: cover, through the sides',
        'Screen 3.5" ILI9488 board 98 x 56.3 (holes 92 x 49.5)',
        'ESP32-S3 board 63.5 x 28, USB-C to the left side',
        'Speaker 28 mm round, max 9 mm deep',
        'DFPlayer Mini 20.5 square; WS2812 module up to 10 square',
        'Touch pads TTP223, 24 x 24, glued under the top']
for i, s in enumerate(rows):
    text(nx, ny + 4 - i * 4.5, '- ' + s, 7)
text(nx, ny - 36, 'FIRST PRINT IS A TEST FIT', 8, INK, 'l', True)
text(nx, ny - 41, 'If anything is tight, note which part and by how much.', 7)
c.save()
print('ok')
