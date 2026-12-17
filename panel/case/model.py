"""System Status panel case - parametric model (manifold3d).

Axes: X = width (left/right), Y = height (up), Z = depth (0 = front face, + towards the back).
Writes STL files for printing and preview.json (all parts, for the 3D preview page).
"""
import json, base64
import numpy as np
from manifold3d import Manifold, CrossSection

SEG = 48
def M(): pass

# ---------------- measured / published sizes (mm)
PCB_W, PCB_H, PCB_T = 98.0, 56.4, 1.6        # red screen board
GLASS_T = 3.0                                # LCD 2.5 + tape 0.5 in front of the board (no-touch version)
HOLE_DX, HOLE_DY = 92.0, 49.5               # mounting holes, centre to centre (maker's drawing; your ruler ~90 x 50)
ACT_W, ACT_H = 73.4, 49.0                    # visible picture
ACT_X0 = 8.5                                 # left board edge -> start of picture (from your ruler photo)
ESP_L, ESP_W = 63.5, 28.0                    # YD-ESP32-S3
PAD = 24.0                                   # TTP223 module (square)

# ---------------- case settings
WALL, FACE = 2.4, 2.0
GAP = 0.6                                    # clearance around the screen board
IN_W, IN_H = PCB_W + 2 * GAP, PCB_H + 2 * GAP
OUT_W, OUT_H = IN_W + 2 * WALL, IN_H + 2 * WALL
DEPTH = 44.0                                 # shell, front face to back edge (room for the speaker)
COVER_T = 2.4
R_OUT = 5.0

def box(x0, x1, y0, y1, z0, z1):
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])

def rrect(w, h, r):
    return CrossSection.square([w - 2 * r, h - 2 * r], center=True).offset(r, CrossSection.JoinType.Round if hasattr(CrossSection, 'JoinType') else 2, circular_segments=SEG) if False else \
        CrossSection.hull(CrossSection.batch_hull([CrossSection.circle(r, SEG).translate([sx * (w / 2 - r), sy * (h / 2 - r)]) for sx in (-1, 1) for sy in (-1, 1)]))

def rbox(w, h, r, z0, z1):
    return CrossSection.batch_hull([CrossSection.circle(r, SEG).translate([sx * (w / 2 - r), sy * (h / 2 - r)])
                                    for sx in (-1, 1) for sy in (-1, 1)]).extrude(z1 - z0).translate([0, 0, z0])

# ---------------- shell
outer = rbox(OUT_W, OUT_H, R_OUT, 0, DEPTH)
inner = rbox(IN_W, IN_H, 1.0, FACE, DEPTH + 1)
shell = outer - inner

# screen board position (in case coordinates)
pcb_x0 = -IN_W / 2 + GAP
pcb_y0 = -IN_H / 2 + GAP
z_glass0, z_pcb0 = FACE, FACE + GLASS_T
win_x0 = pcb_x0 + ACT_X0 - 1.5                # 1.5 mm extra all round: a thin black glass edge shows rather than cutting pixels
win_y0 = pcb_y0 + (PCB_H - ACT_H) / 2 - 1.5
win = box(win_x0, win_x0 + ACT_W + 3.0, win_y0, win_y0 + ACT_H + 3.0, -1, FACE + 1)
# soft 45 degree bevel round the window
bevel = Manifold.hull(box(win_x0, win_x0 + ACT_W + 3.0, win_y0, win_y0 + ACT_H + 3.0, FACE - 0.01, FACE + 0.5) +
                      box(win_x0 - 1.6, win_x0 + ACT_W + 4.6, win_y0 - 1.6, win_y0 + ACT_H + 4.6, -0.5, 0.4))
shell = shell - win - bevel

# corner rests: the screen board sits on these, glass through the window
# screw posts at the screen's 4 mounting holes (M3 x 5 mm screws from the back)
hole_x0 = pcb_x0 + (PCB_W - HOLE_DX) / 2
hole_y0 = pcb_y0 + (PCB_H - HOLE_DY) / 2
for hx in (hole_x0, hole_x0 + HOLE_DX):
    for hy in (hole_y0, hole_y0 + HOLE_DY):
        post = Manifold.cylinder(z_pcb0 - FACE + 0.01, 2.8, 2.8, SEG).translate([hx, hy, FACE - 0.01])
        pilot = Manifold.cylinder(4.2, 1.3, 1.3, SEG).translate([hx, hy, z_pcb0 - 4.0])     # 1 mm of face left in front
        shell = shell + post - pilot

# touch pads on top: wall thinned to 1.2 mm under each pad, engraved symbol on top
TOP_Y = OUT_H / 2
PAD_Z = 20.0
pad_x = [-32.0, 0.0, 32.0]
for x in pad_x:
    shell = shell - box(x - PAD / 2 - 0.4, x + PAD / 2 + 0.4, TOP_Y - WALL - 1, TOP_Y - 1.2, PAD_Z - PAD / 2 - 0.4, PAD_Z + PAD / 2 + 0.4)

def engrave_top(cs, x, z, depth=0.6):
    # cs drawn in (x, z) plane; cut down from the top surface
    m = cs.extrude(depth + 1).rotate([90, 0, 0])            # extrude along -Y
    return m.translate([x, TOP_Y + 1, z]) if False else m.translate([x, TOP_Y + 1.0, 0]).translate([0, 0, 0])

def top_cut(cs, x, z, depth=0.8):
    m = cs.extrude(depth + 1).rotate([-90, 0, 0])            # (x,y,z)->(x,-z?,y): checked below via bounds
    b = m.bounding_box()
    m = m.translate([x, TOP_Y - depth - b[1], z])
    return m

ring = CrossSection.circle(8, SEG) - CrossSection.circle(7, SEG)
square_icon = CrossSection.square([8, 6], center=True) - CrossSection.square([5.8, 3.8], center=True)
play_icon = CrossSection([[[-3, -4.2], [4.2, 0], [-3, 4.2]]])
plus_icon = CrossSection.square([8, 1.8], center=True) + CrossSection.square([1.8, 8], center=True)
for x, icon in zip(pad_x, [square_icon, play_icon, plus_icon]):
    shell = shell - top_cut(ring, x, PAD_Z) - top_cut(icon, x, PAD_Z)

# front under-glow: a single WS2812 module lies on the floor, LED facing down through a 0.6 mm skin
BOT_Y = -OUT_H / 2
FL_X, FL_Z, FL_M = 0.0, 15.0, 10.4           # module is about 10 mm square
glow_spot = CrossSection.batch_hull([CrossSection.circle(4.5, SEG).translate([0, -3]), CrossSection.circle(4.5, SEG).translate([0, 3])])
shell = shell - glow_spot.extrude(WALL - 0.6 + 0.5).rotate([90, 0, 0]).translate([FL_X, -IN_H / 2 + 0.5, FL_Z]).translate([0, 0, 0]) \
    if False else shell - box(FL_X - 4.5, FL_X + 4.5, BOT_Y + 0.6, -IN_H / 2 + 0.1, FL_Z - 7, FL_Z + 7)
for sx in (-1, 1):
    for sz in (-1, 1):
        cx, cz = FL_X + sx * FL_M / 2, FL_Z + sz * FL_M / 2
        shell = shell + (box(cx - 2, cx + 2, -IN_H / 2 - 0.01, -IN_H / 2 + 2.5, cz - 2, cz + 2) -
                         box(FL_X - FL_M / 2, FL_X + FL_M / 2, -IN_H / 2 - 1, -IN_H / 2 + 3, FL_Z - FL_M / 2, FL_Z + FL_M / 2))
# feet, so the glow can spread across the desk
FOOT_H = 2.5
for fx in (-40.0, 40.0):
    for fz in (7.0, DEPTH - 7.0):
        shell = shell + Manifold.cylinder(FOOT_H + 0.01, 4, 3.5, SEG).rotate([90, 0, 0]).translate([fx, BOT_Y + 0.01, fz])

# ESP32 board: component side faces the back cover, USB-C end against the left wall
ESP_COMP_Z = DEPTH - COVER_T - 3.8          # component face of the board (parts up to 3.2 mm tall)
esp_x0 = -IN_W / 2 + 0.3
esp_y0 = -IN_H / 2 + 1.5
usb_cut = box(-OUT_W / 2 - 1, -IN_W / 2 + 0.5, esp_y0 + ESP_W / 2 - 13, esp_y0 + ESP_W / 2 + 13,
              ESP_COMP_Z - 2.5, DEPTH + 1)          # open to the back edge, so the board slides in with the cover
shell = shell - usb_cut

# side screw holes (M2.5 x 8) into the cover tabs
SCREW_Z = DEPTH - 3.5
TAB_Y = {-1: 12.0, 1: -14.0}                 # right tab sits low, clear of the speaker
for sx in (-1, 1):
    shell = shell - Manifold.cylinder(10, 1.4, 1.4, SEG).rotate([0, 90, 0]).translate([sx * OUT_W / 2 - 5, TAB_Y[sx], SCREW_Z])

# ---------------- back cover (sits inside the back opening, flush)
CL = 0.5                                     # clearance per side: 0.2 mm was too tight for a real print
cov = rbox(IN_W - 2 * CL, IN_H - 2 * CL, 1.0, DEPTH - COVER_T, DEPTH)
# tabs along the left/right walls, with pilot holes for the side screws
for sx in (-1, 1):
    tx = sx * (IN_W / 2 - CL) - (6 if sx > 0 else 0)
    tab = box(tx, tx + 6, TAB_Y[sx] - 6, TAB_Y[sx] + 6, DEPTH - 8, DEPTH - COVER_T + 0.01)
    hole = Manifold.cylinder(14, 1.05, 1.05, SEG).rotate([0, 90, 0]).translate([sx * (IN_W / 2) - 7, TAB_Y[sx], SCREW_Z])
    cov = cov + tab - hole
# arrow engraved on the inside face, pointing to the top (pads side): the tabs are at different
# heights, so the cover only fits one way round
from manifold3d import CrossSection
arrow = CrossSection([[(-1.5, 0), (1.5, 0), (1.5, 6), (4, 6), (0, 11), (-4, 6), (-1.5, 6)]])
cov = cov - arrow.extrude(0.6).translate([-10.0, 9.0, DEPTH - COVER_T - 0.1])
# slot block that holds the far (antenna) end of the ESP32 board
slot_x = esp_x0 + ESP_L - 0.5
blk = box(slot_x - 2, slot_x + 4, esp_y0 + 3, esp_y0 + ESP_W - 3, ESP_COMP_Z - 2.5, DEPTH - COVER_T + 0.01)
blk = blk - box(slot_x - 3, slot_x + 0.8, esp_y0, esp_y0 + ESP_W, ESP_COMP_Z - 1.6 - 0.15, ESP_COMP_Z + 0.15)
blk = blk - box(slot_x - 3, slot_x + 0.6, esp_y0, esp_y0 + ESP_W, ESP_COMP_Z, DEPTH)          # room for the module
cov = cov + blk
# RGB LED window: thin skin glows when printed in white / light colour
led_x, led_y = esp_x0 + 20.0, esp_y0 + ESP_W / 2
led_win = CrossSection.batch_hull([CrossSection.circle(4.0, SEG).translate([0, -3.5]), CrossSection.circle(4.0, SEG).translate([0, 3.5])])
cov = cov - led_win.extrude(2.0).translate([led_x, led_y, DEPTH - COVER_T - 0.5])   # 0.6 mm skin left; LED sits 10-17 mm from the board edge
# speaker (28 mm round, thin) behind a grille, and a pocket for the DFPlayer Mini
SPK_X, SPK_Y, SPK_D = 33.5, 13.0, 28.0
for i in range(-3, 4):
    for j in range(-3, 4):
        if i * i + j * j <= 10:
            cov = cov - Manifold.cylinder(COVER_T + 2, 0.9, 0.9, 16).translate([SPK_X + i * 3.4, SPK_Y + j * 3.4, DEPTH - COVER_T - 1])
ring = Manifold.cylinder(3.0, SPK_D / 2 + 1.5, SPK_D / 2 + 1.5, SEG) - Manifold.cylinder(3.2, SPK_D / 2 + 0.3, SPK_D / 2 + 0.3, SEG).translate([0, 0, -0.1])
cov = cov + ring.translate([SPK_X, SPK_Y, DEPTH - COVER_T - 3.0 + 0.01])
DF_X, DF_Y, DF = 31.0, -14.5, 20.8          # DFPlayer Mini is 20.5 mm square
for sx in (-1, 1):
    for sy in (-1, 1):
        cx, cy = DF_X + sx * DF / 2, DF_Y + sy * DF / 2
        corner = box(cx - 3, cx + 3, cy - 3, cy + 3, DEPTH - COVER_T - 3.0, DEPTH - COVER_T + 0.01) - \
                 box(DF_X - DF / 2, DF_X + DF / 2, DF_Y - DF / 2, DF_Y + DF / 2, DEPTH - 20, DEPTH)
        cov = cov + corner
# vents
for k in range(6):
    cov = cov - box(-20 + k * 6, -17 + k * 6, -24, -14, DEPTH - COVER_T - 1, DEPTH + 1)

# ---------------- stand-ins for the parts (preview only)
screen_pcb = box(pcb_x0, pcb_x0 + PCB_W, pcb_y0, pcb_y0 + PCB_H, z_pcb0, z_pcb0 + PCB_T)
glass = box(pcb_x0 + 6.54, pcb_x0 + 6.54 + 84.96, pcb_y0 + (PCB_H - 55.5) / 2, pcb_y0 + (PCB_H + 55.5) / 2, z_glass0, z_pcb0)
picture = box(pcb_x0 + ACT_X0, pcb_x0 + ACT_X0 + ACT_W, pcb_y0 + (PCB_H - ACT_H) / 2, pcb_y0 + (PCB_H + ACT_H) / 2, z_glass0 - 0.05, z_glass0 + 0.2)
esp = box(esp_x0, esp_x0 + ESP_L, esp_y0, esp_y0 + ESP_W, ESP_COMP_Z - 1.6, ESP_COMP_Z)
esp_mod = box(esp_x0 + ESP_L - 25.5, esp_x0 + ESP_L - 0.5, esp_y0 + 5, esp_y0 + 23, ESP_COMP_Z, ESP_COMP_Z + 3.1)
usbc = box(esp_x0 - 0.8, esp_x0 + 7, esp_y0 + 3, esp_y0 + 12, ESP_COMP_Z, ESP_COMP_Z + 3.2) + \
       box(esp_x0 - 0.8, esp_x0 + 7, esp_y0 + 16, esp_y0 + 25, ESP_COMP_Z, ESP_COMP_Z + 3.2)
speaker = Manifold.cylinder(5.0, SPK_D / 2, SPK_D / 2, SEG).translate([SPK_X, SPK_Y, DEPTH - COVER_T - 5.0]) + \
          Manifold.cylinder(4.0, 7, 7, SEG).translate([SPK_X, SPK_Y, DEPTH - COVER_T - 9.0])
dfp = box(DF_X - 10.25, DF_X + 10.25, DF_Y - 10.25, DF_Y + 10.25, DEPTH - COVER_T - 1.6 - 0.5, DEPTH - COVER_T - 0.5) + \
      box(DF_X - 6, DF_X + 6, DF_Y - 4, DF_Y + 6, DEPTH - COVER_T - 6.5, DEPTH - COVER_T - 2.1)
front_led = box(FL_X - 5, FL_X + 5, -IN_H / 2 + 1.6, -IN_H / 2 + 3.2, FL_Z - 5, FL_Z + 5) + \
            box(FL_X - 2.5, FL_X + 2.5, -IN_H / 2, -IN_H / 2 + 1.6, FL_Z - 2.5, FL_Z + 2.5)
led = box(led_x - 2.5, led_x + 2.5, led_y - 2.5, led_y + 2.5, ESP_COMP_Z, ESP_COMP_Z + 1.6)
pads = None
for x in pad_x:
    p = box(x - PAD / 2, x + PAD / 2, TOP_Y - 1.2 - 1.6, TOP_Y - 1.2, PAD_Z - PAD / 2, PAD_Z + PAD / 2)
    pads = p if pads is None else pads + p

def mesh(man):
    mm = man.to_mesh()
    return np.asarray(mm.vert_properties)[:, :3].astype(np.float32), np.asarray(mm.tri_verts).astype(np.uint32)

def stl(man, path):
    import trimesh
    v, f = mesh(man)
    t = trimesh.Trimesh(v, f)
    t.export(path)
    return t

def stats(name, man):
    b = man.bounding_box()
    print(f"{name:12} {b[3]-b[0]:6.1f} x {b[4]-b[1]:6.1f} x {b[5]-b[2]:6.1f} mm  volume {man.volume()/1000:6.1f} cm3  genus {man.genus()}")

if __name__ == "__main__":
    # Seen from the front, +X is the viewer's LEFT in these axes; mirror so the picture sits left of the
    # pin header (as on the real screen), pads read 1-2-3 left to right and the USB opening is on the left.
    MX = lambda man: man.mirror([1, 0, 0])
    shell, cov = MX(shell), MX(cov)
    stats("shell", shell); stats("cover", cov)
    stl(shell, "panel_case_front.stl")                                   # print face-down
    stl(cov.rotate([180, 0, 0]).translate([0, 0, DEPTH]), "panel_case_back.stl")   # print outside-face down (turned over, NOT mirrored)
    parts = {"shell": shell, "cover": cov, "pcb": MX(screen_pcb), "glass": MX(glass),
             "esp": MX(esp + esp_mod), "usbc": MX(usbc), "led": MX(led), "pads": MX(pads),
             "spk": MX(speaker), "dfp": MX(dfp), "fled": MX(front_led)}
    out = {}
    for k, man in parts.items():
        v, f = mesh(man)
        out[k] = {"v": base64.b64encode(v.tobytes()).decode(), "f": base64.b64encode(f.tobytes()).decode()}
    pic_x0 = pcb_x0 + ACT_X0
    out["dims"] = {"w": OUT_W, "h": OUT_H, "d": DEPTH, "face": FACE, "foot": FOOT_H, "fl": [-FL_X, FL_Z],
                   "pic": [-(pic_x0 + ACT_W), pcb_y0 + (PCB_H - ACT_H) / 2, ACT_W, ACT_H]}
    json.dump(out, open("preview.json", "w"))
    g = (shell.volume() + cov.volume()) / 1000 * 1.24
    print(f"PLA if solid: {g:.0f} g")
