# -*- coding: utf-8 -*-
# Copyright 2026 Jason H (JasonHEngineering). SPDX-License-Identifier: Apache-2.0
"""
Case A2 for the meshstatic walkie-talkie: battery behind the main board, 77 x 107.5 x 42 mm.
Places the KiCad board (source/) and the plug-in modules (components/), builds both shells and the key strip,
checks for clashes, and writes print/, step/, fcstd/ and viewer/.

Run with FreeCAD 1.1:   freecadcmd build_case.py
Resin (SLA) by default. For nylon (SLS/MJF) set the environment variable MATERIAL=nylon: smaller screw holes, thinner posts.

FRAME: X = width (+ right, seen from the front), Y = height (0 = bottom), Z = depth (0 = back).
  X = kicad_y - 129,   Y = kicad_x - 176.5,   main board underside at Z 18.9
"""
import os, json, math, base64, struct
import FreeCAD as App
import Part, Import
from FreeCAD import Vector as V
HERE = os.path.dirname(os.path.abspath(__file__))
COMP = os.path.join(HERE, "components")
OUT = HERE
for d in ("step", "fcstd", "viewer", "preview", "print"):
    os.makedirs(os.path.join(OUT, d), exist_ok=True)


def box(dx, dy, dz, cx, cy, cz):
    """Box centred on (cx,cy,cz)."""
    return Part.makeBox(dx, dy, dz, V(cx - dx / 2, cy - dy / 2, cz - dz / 2))


def cyl(r, h, p, d):
    return Part.makeCylinder(r, h, p, d)


def load(name, skip=()):
    meta = json.load(open(os.path.join(COMP, "meta", name + ".json")))
    cols = {i["label"]: i["colour"] for i in meta["items"]}
    doc = App.openDocument(os.path.join(COMP, "fcstd", name + ".FCStd"))
    items = [(o.Label, o.Shape.copy(), cols.get(o.Label, (0.6, 0.6, 0.6)))
             for o in doc.Objects if hasattr(o, "Shape") and not any(s in o.Label for s in skip)]
    App.closeDocument(doc.Name)
    return items


def xf(shape, rots=(), t=(0, 0, 0)):
    s = shape.copy()
    for axis, deg in rots:
        a = {"x": V(1, 0, 0), "y": V(0, 1, 0), "z": V(0, 0, 1)}[axis]
        s.rotate(V(0, 0, 0), a, deg)
    s.translate(V(*t))
    return s


class Asm:
    def __init__(self, name, title):
        self.name, self.title, self.parts = name, title, []   # dict(comp, label, shape, colour, group, opacity)
    def add_comp(self, comp, items, group, rots=(), t=(0, 0, 0), opacity=1.0):
        out = []
        for label, shp, col in items:
            s = xf(shp, rots, t)
            self.parts.append(dict(comp=comp, label=label, shape=s, colour=col, group=group, opacity=opacity))
            out.append((label, s))
        return out
    def add(self, comp, label, shape, colour, group, opacity=1.0):
        self.parts.append(dict(comp=comp, label=label, shape=shape, colour=colour, group=group, opacity=opacity))
        return shape
COL = dict(shell=(0.93, 0.55, 0.16), shell2=(0.30, 0.33, 0.38), carrier=(0.55, 0.42, 0.20), socket=(0.12, 0.12, 0.12),
           standoff=(0.80, 0.75, 0.55), dupont=(0.15, 0.15, 0.15), gasket=(0.25, 0.25, 0.25),
           key=(0.85, 0.20, 0.15), pipe=(0.85, 0.95, 1.0), pttpcb=(0.05, 0.40, 0.20), foam=(0.35, 0.35, 0.40),
           ferrite=(0.22, 0.22, 0.24))
R180 = [("z", 180)]                        # board USB -> global +X (right wall)
# handy points in each board's own frame (Z from PCB bottom)
LOCAL = dict(n16r8=dict(rgb_led=(-13.0, 0, 3.2), usb_com=(-32.35, 6.6, 3.23)),
             charger=dict(usb=(-13.6, 0, 3.23)),
             xiao=dict(boot=(-7.6, 6.4, 2.55), led=(-4.2, -6.0, 1.6), usb=(-11.8, 0, 2.83), ufl=(8.5, 3.5, -3.85), ufl_wifi=(8.3, 6.5, 2.45)))


def pt(p, rots, t):
    return xf(Part.Vertex(V(*p)), rots, t).Point


def side_wall(side):
    """Rotation that points a part's +Z out of the given side wall, long axis X -> Y."""
    return [("z", 90), ("y", 90 * side)]
# Printed key, both buttons 7 x 7 mm. Sized for SLS nylon at JLC3DP: 0.6 mm gap all round (their moving-part minimum).
KEY, KEY_GAP, LIP, LIP_L, LIP_W, POCKET = 7.0, 0.6, 1.6, 10.4, 9.8, 0.8
KEY_G, KEY_STEM_GAP = 0.1, 0.2          # lip to wall; pocket floor to button stem
KEY_PROUD = {"Talk button": 1.2, "Discard button": 1.2}      # same height, so all 9 keys on the strip are identical
KEY_SEAT = LIP - POCKET + KEY_G + KEY_STEM_GAP + 5.0        # inner wall face -> button board


def key_shape(name, wall=2.0):
    """Local frame: Z = 0 inner face of the lip, +Z out of the case, X along the case height. Pocket centres it on the stem."""
    top = LIP + KEY_G + wall + KEY_PROUD[name]
    k = box(KEY, KEY, top, 0, 0, top / 2)
    k = k.makeFillet(0.5, [e for e in k.Edges if all(abs(v.Point.z - top) < 1e-6 for v in e.Vertexes)])
    k = k.fuse(box(LIP_L, LIP_W, LIP, 0, 0, LIP / 2)).removeSplitter()
    return k.cut(cyl(1.8, POCKET + 1, V(0, 0, -1), V(0, 0, 1)))


def key_strip(n_talk=5, n_discard=4, pitch=13.0):
    """9 keys on one runner as a single solid. Snip the 2.4 x 1.6 mm tabs, sand flush."""
    n = n_talk + n_discard
    L = pitch * (n - 1) + LIP_L
    yr = LIP_W / 2 + 2.6                 # runner starts here, leaves room for flush cutters
    out = box(L, 3.0, 3.0, 0, yr + 1.5, 1.5)
    for i in range(n):
        x = -L / 2 + LIP_L / 2 + i * pitch
        k = key_shape("Talk button" if i < n_talk else "Discard button"); k.translate(V(x, 0, 0))
        out = out.fuse([k, Part.makeBox(2.4, 3.2, 1.6, V(x - 1.2, LIP_W / 2 - 0.4, 0))])
    out = out.removeSplitter()
    out.translate(V(0, LIP_W / 2, 0))
    return out


def fpc(a, which, rots, t):
    """Kit FPC antenna plate (pigtail not drawn: it is bent to suit). Returns (plate shape, feed point)."""
    fn, nice = {"lora": ("05a_FPC_antenna_LoRa_Wio", "LoRa antenna (FPC)"),
                "wifi": ("05b_FPC_antenna_WiFi_XIAO", "Wi-Fi antenna (FPC)")}[which]
    placed = a.add_comp(nice, load(fn, skip=("Pigtail", "UFL")), "antenna", rots, t)
    L = 40.0 if which == "lora" else 37.0
    return Part.makeCompound([s for _, s in placed]), pt((L / 2, 0, 0.2), rots, t)
TOP_WALL = [("x", 90)]                  # plate adhesive face up against the top wall, plate long axis along X


def rf_report(a, m, rf, plates):
    """For each antenna plate: distance to the noise sources, to the nearest other part, and pigtail reach."""
    out = {}
    others = [p for p in a.parts if p["comp"] != "Enclosure" and "antenna" not in p["comp"]]
    for name, (shape, feed, ufl) in plates.items():
        near = min(((shape.distToShape(p["shape"])[0], p["comp"] + "/" + p["label"]) for p in others), key=lambda x: x[0])
        out[name] = dict(to_boost_mm=round(shape.distToShape(m["boost"]["shape"])[0], 1),
                         to_n16r8_mm=round(shape.distToShape(m["n16r8"]["shape"])[0], 1),
                         nearest_mm=round(near[0], 1), nearest=near[1],
                         ufl_to_feed_mm=round((feed - ufl).Length, 1))
    sh = list(plates.values())
    out["lora_to_wifi_mm"] = round(sh[0][0].distToShape(sh[1][0])[0], 1)
    a.rf = out


def dupont(a, comp, pins_shape, group):
    """2.54 female Dupont housing (14 mm) on each pin, pins pointing -Z."""
    hs = []
    for so in pins_shape.Solids:
        b = so.BoundBox
        hs.append(Part.makeBox(2.54, 2.54, 14.0, V(b.Center.x - 1.27, b.Center.y - 1.27, b.ZMin - 8.0)))
    a.add(comp, "Dupont_housings", hs[0].fuse(hs[1:]).removeSplitter(), COL["dupont"], group)


def shell(W, H, D, wall=2.0, r=6.0):
    def rb(w, h, d, rr, z0):
        b = Part.makeBox(w, h, d, V(-w / 2, (H - h) / 2, z0))
        e = [x for x in b.Edges if abs(x.Vertexes[0].Point.z - x.Vertexes[-1].Point.z) > 1e-6]
        return b.makeFillet(rr, e)
    outer = rb(W, H, D, r, 0)
    outer = outer.makeFillet(1.5, [e for e in outer.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[-1].Point.z) < 1e-6
                                   and (abs(e.Vertexes[0].Point.z) < 1e-6 or abs(e.Vertexes[0].Point.z - D) < 1e-6)])
    inner = rb(W - 2 * wall, H - 2 * wall, D - 2 * wall, r - wall, wall)
    return outer.cut(inner)


def zslab(W, H, z0, z1):
    return Part.makeBox(W + 20, H + 20, z1 - z0, V(-W / 2 - 10, -10, z0))


def place_oled(a, X, Y, Zfront_in, group, right_angle=False):
    z0 = Zfront_in - 2.6 - 0.2
    if right_angle:                  # header pins bent 90 deg upward (+Y), Dupont plugs lie flat behind the panel
        a.add_comp("OLED 0.96in", load("06_OLED_0.96_SSD1306_I2C", skip=("Header",)), group, [], (X, Y, z0))
        yh = Y + 27.0 / 2 - 1.9
        a.add("OLED 0.96in", "Header_right_angle_1x4", box(10.16, 2.54, 2.5, X, yh, z0 - 1.25), COL["dupont"], group)
        a.add("OLED 0.96in", "Dupont_housings_flat", box(10.16, 14.0, 2.54, X, yh + 1.27 + 7.0, z0 - 1.27), COL["dupont"], group)
        return (X, Y + 1.8)
    placed = a.add_comp("OLED 0.96in", load("06_OLED_0.96_SSD1306_I2C"), group, [], (X, Y, z0))
    dupont(a, "OLED 0.96in", dict(placed)["Header_pins_1x4_GND_VDD_SCK_SDA"], group)
    return (X, Y + 1.8)          # active-area centre
MIC_TAPE, MIC_TAIL, MIC_RELIEF = 0.8, 0.8, 0.4   # sealing tape; solder tails trimmed to this; relief slot depth in the wall
MIC_XR = 3.67                                     # solder joints: rows 7.1 to 7.62 mm apart


def place_mic_flat(a, X, Y, Zfront_in, group):
    """Mic board taped flat to the inside of the front wall. Returns the two wall slots that clear the trimmed solder tails."""
    z0 = Zfront_in - MIC_TAPE - 1.2
    a.add_comp("Mic MS3625", load("02_MS3625_INMP441_mic", skip=("Header",)), group, [], (X, Y, z0))
    # no header, no plugs: six thin wires soldered to the pads, folded flat within 2 mm behind the board
    j = [cyl(0.85, 1.2 + MIC_TAIL + 1.0, V(X + sx * MIC_XR, Y + k * 2.54, z0 - 1.0), V(0, 0, 1)) for sx in (-1, 1) for k in (-1, 0, 1)]
    a.add("Mic MS3625", "Solder_joints_x6", Part.makeCompound(j), COL["standoff"], group)
    w = [cyl(0.5, 12.0 - k * 2.54, V(X + sx * (MIC_XR + k * 1.1), Y + k * 2.54, z0 - 1.5), V(0, 1, 0)) for sx in (-1, 1) for k in (-1, 0, 1)]
    a.add("Mic MS3625", "Soldered_wires_x6", Part.makeCompound(w), COL["dupont"], group)
    a.add("Mic MS3625", "Sealing_foam_strip", box(4.6, 12.0, MIC_TAPE, X, Y, z0 + 1.2 + MIC_TAPE / 2).cut(cyl(1.25, 3, V(X, Y, z0), V(0, 0, 1))),
          COL["gasket"], group)
    return [box(2.6, 7.8, 2 * MIC_RELIEF, X + sx * 3.7, Y, Zfront_in) for sx in (-1, 1)]


def cut_all(sh, cuts):
    for c in cuts:
        sh = sh.cut(c)
    return sh


def through_z(x, y, w, h, D):          # rectangular hole through the front wall
    return box(w, h, 6, x, y, D - 1.0)
# =================================================================== P1C detailed for printing
def oled_opening(x, y, w, h, D):
    """Straight opening plus a 45 degree flare over the outer 1 mm, so the wall doesn't hide the display edges."""
    def rect(e, z):
        return Part.makePolygon([V(x + sx * (w / 2 + e), y + sy * (h / 2 + e), z) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))])
    return through_z(x, y, w, h, D).fuse(Part.makeLoft([rect(0, D - 1.0), rect(1.1, D + 0.1)], True))


def closing_check(a):
    """Lower the whole front half onto the rear half in 1 mm steps."""
    fr = [p for p in a.parts if p["group"] in ("front", "shell_front")]
    bk = [p for p in a.parts if p["group"] not in ("front", "shell_front")]
    hits = {}
    for p in fr:
        s0 = p["shape"]
        for k in range(1, 26):
            s1 = s0.copy(); s1.translate(V(0, 0, k))
            for q in bk:
                if s1.BoundBox.intersect(q["shape"].BoundBox) and s1.common(q["shape"]).Volume > 0.05:
                    hits.setdefault("%s | %s" % (p["label"], q["comp"] + "/" + q["label"]), []).append(k)
    print("   CLOSING CHECK:", "clear over the last 25 mm" if not hits else hits)
INTENDED = [("Header_pins", "Carrier_PCB"), ("Pins_x3", "Control_perfboard"), ("Header_pins", "Sockets_"), ("Header_pins", "Dupont"), ("Standoff", "Carrier_PCB"),
            ("Gasket", "PCB"), ("Foam_pad", "Pouch"), 
            ("Ferrite", "Dupont")]


def clashes(a):
    res = []
    P = [p for p in a.parts if p["shape"] is not None]
    for i in range(len(P)):
        for j in range(i + 1, len(P)):
            p, q = P[i], P[j]
            if p["comp"] == q["comp"]:
                continue
            P_, Q_ = p["comp"] + "/" + p["label"], q["comp"] + "/" + q["label"]
            if any((x in P_ and y in Q_) or (x in Q_ and y in P_) for x, y in INTENDED):
                continue
            if not p["shape"].BoundBox.intersect(q["shape"].BoundBox):
                continue
            try:
                v = p["shape"].common(q["shape"]).Volume
            except Exception:
                v = -1
            if v > 0.05:
                res.append(("%s/%s" % (p["comp"], p["label"]), "%s/%s" % (q["comp"], q["label"]), round(v, 2)))
    return res


def b64f(arr, fmt):
    return base64.b64encode(struct.pack("<%d%s" % (len(arr), fmt), *arr)).decode()


def export(a):
    doc = App.newDocument(a.name)
    objs = []
    for k, p in enumerate(a.parts):
        o = doc.addObject("Part::Feature", "P%03d" % k)
        o.Shape = p["shape"]; o.Label = "%s__%s" % (p["comp"], p["label"])
        objs.append(o)
    doc.recompute()
    Import.export(objs, os.path.join(OUT, "step", a.name + ".step"))
    doc.saveAs(os.path.join(OUT, "fcstd", a.name + ".FCStd"))
    App.closeDocument(doc.Name)
    meshes = []
    for p in a.parts:
        pts, tri = p["shape"].tessellate(0.12)
        pos = [round(c, 2) for v in pts for c in (v.x, v.y, v.z)]
        idx = [i for t in tri for i in t]
        if not idx:
            continue
        meshes.append(dict(comp=p["comp"], label=p["label"], group=p["group"], colour=p["colour"],
                           opacity=p["opacity"], pos=b64f(pos, "f"), idx=b64f(idx, "I")))
    cl = clashes(a)
    W, H, D = a.dims
    data = dict(name=a.name, title=a.title, dims=dict(W=W, H=H, D=D), rf=a.rf, explode=a.explode, clashes=cl, meshes=meshes)
    with open(os.path.join(OUT, "viewer", a.name + ".json"), "w") as f:
        json.dump(data, f, separators=(",", ":"))
    print("%s  %.1f x %.1f x %.1f mm  volume %.0f cm3  parts %d  clashes %d" % (a.name, W, H, D, W * H * D / 1000, len(a.parts), len(cl)))
    for k in ("lora", "wifi"):
        r = a.rf[k]
        print("   %s plate: boost %s, N16R8 %s, nearest %s (%s), U.FL->feed %s mm" % (
            k, r["to_boost_mm"], r["to_n16r8_mm"], r["nearest_mm"], r["nearest"], r["ufl_to_feed_mm"]))
    print("   LoRa plate <-> Wi-Fi plate %s mm" % a.rf["lora_to_wifi_mm"])
    for c in cl:
        print("   CLASH", c)

NYLON = os.environ.get("MATERIAL", "resin").lower() == "nylon"
PRE = "A2_nylon_" if NYLON else "A2_resin_"
STEP_IN = os.path.join(HERE, "source", "adaptor_board_2026-12-29_with_J7.step")

# ------------------------------------------------------------------ board placement
gx, gy = lambda ky: ky - KY, lambda kx: kx - KX
SOCK = 8.5                                # female socket height; + 2.5 mm header plastic = 11 mm under the dev board
MODULE_PINS = 2.5                         # charger and booster sit on ordinary header plastic
iy = lambda ky: IY0 - ky
STUB = 0.5                                # leftover of the snapped tabs that is drawn
post = lambda x, y, z0, z1, r: cyl(r, z1 - z0, V(x, y, z0), V(0, 0, 1))
bx = lambda x0, x1, y0, y1, z0, z1: Part.makeBox(abs(x1 - x0), abs(y1 - y0), abs(z1 - z0), V(min(x0, x1), min(y0, y1), min(z0, z1)))


def load_step():
    s = Part.Shape(); s.read(STEP_IN)
    pcb = max(s.Solids, key=lambda q: q.Volume)
    parts = [q for q in s.Solids if not q.isSame(pcb)]
    big = pcb.common(Part.makeBox(98.0, 80, 5, V(182.0, -169, -1)))
    small = pcb.common(Part.makeBox(14.5 + STUB, 80, 5, V(164.5, -169, -1)))
    return pcb, big, small, parts


def to_main(q):
    q = q.copy(); q.rotate(V(0, 0, 0), V(0, 0, 1), 90); q.translate(V(-KY, -KX, ZB)); return q


def to_island(q):                         # kicad right -> +Z, kicad down -> -Y, component side -> -X (left wall)
    q = q.copy(); q.translate(V(-164.5, 0, -1.5)); q.rotate(V(0, 0, 0), V(0, 1, 0), -90); q.translate(V(-SEAT, IY0, IZ0)); return q


def part_name(b):
    cx, cy = b.Center.x, -b.Center.y
    tab = {"J2 spare header 1x22": (242, 127.7), "J1 spare header 1x22": (200, 127.7), "R3 100k": (265.5, 143.5), "R2 100k": (260.8, 143.5), "R1 1k": (189.5, 106.4),
           "BT1 battery socket JST PH": (187, 133.5), "DS1 display header 1x4": (189.7, 145.9), "J5 header to control board": (194, 105.5), "J4 spare header 1x7": (249, 147),
           "J3 spare header 1x7": (277, 147), "D2 1N5817": (221, 130), "D1 1N5817": (251.2, 160.5), "C1 100nF": (263, 152.6), "J6 header to main board": (171.9, 150.5)}
    n = min(tab, key=lambda k: math.hypot(tab[k][0] - cx, tab[k][1] - cy))
    assert math.hypot(tab[n][0] - cx, tab[n][1] - cy) < 2.5, (cx, cy)
    return n


def stack(a, key, nice, items, rots, t, group, sock_color=True):
    """Module on female sockets: a 2.54 mm socket under every header pin."""
    placed = a.add_comp(nice, items, group, rots, t)
    socks = [Part.makeBox(2.54, 2.54, SOCK, V(so.BoundBox.Center.x - 1.27, so.BoundBox.Center.y - 1.27, ZT))
             for l, s in placed if l.startswith("Header_pins") for so in s.Solids]
    a.add("Main board", "Sockets_" + key, Part.makeCompound(socks), COL["socket"], "electronics")
    return Part.makeCompound([s for _, s in placed]), t


# ------------------------------------------------------------------ dimensions
WIRE_GAP, TOP_GAP = 3.5, 2.0              # below the board: cables to the front side; above it: LoRa pigtail to the back
W, H, WALL = 77.0, 2 + WIRE_GAP + 98 + TOP_GAP + 2, 2.0
ZB, TB = 18.9, 1.6                        # set by the control board standing on edge (14.5 mm) behind the main board
ZT = ZB + TB
ZF = ZT + 19.5                            # set by the XIAO's USB-C shell, which gets a 0.8 mm pocket in the front wall
D = ZF + WALL
XI = W / 2 - WALL
KX, KY = 182.0 - WALL - WIRE_GAP, 129.0
SEAT = XI - KEY_SEAT
IZ0, ITOP = 2.4, 71.0                     # control board: back edge, top edge (71: clears J7 on the back of the main board)
J7_KX, J7_KY = 251.55, 106.0              # GPS connector JST-PH 6p, pin 1, on the BACK of the main board, pins 2 mm apart towards smaller ky
IY0 = ITOP + 102.5
IZ = IZ0 + 7.5
PORT_Z = ZT + MODULE_PINS + 1.2 + 1.63
SPLIT = PORT_Z + 3.85                     # seam = upper edge of the charge port: both rims are flat
HOLES = {k: (gx(ky), gy(kx)) for k, (kx, ky) in {"top_left": (276, 97), "top_right": (276, 161), "mid_right": (240, 161), "low_right": (186, 161), "low_left": (186, 97)}.items()}
BOARD_ONLY = HOLES["mid_right"]
CASE = [v for k, v in HOLES.items() if k != "mid_right"]
SEAT_Z, SCREW_L, R_CB = 4.0, 25.0, 2.8    # counterbore depth, pan-head screw length, counterbore radius
R_CASE, R_POST = (4.3 if NYLON else 4.45), 3.25
# JLC3DP SLS design rules (2026-12-29): holes up to 3x their diameter deep, 0.6 mm round moving parts, engraving 0.8 mm deep
R_PILOT, R_SIDE = (1.05, 2.6) if NYLON else (1.15, 2.8)      # screw hole radius (resin cracks more easily than nylon); radius of the two control board posts
PILOT = 6.3                               # length of the 2.1 mm part of a screw hole; the rest of its mouth is 2.9 mm wide
Z_WIDE, R_WIDE = 8.0, 2.1                 # case screw holes in the rear shell: 2.9 mm up to here, then 4.2 mm wide
SLOT_L, SLOT_W = 4.8, 2.7                 # slider slot: handle 1.5 x 1.5, travel 2.1, 0.6 mm all round
MIC_RELIEF = 0.8
POCKET = 1.1                              # after SEAT is set: button stem to key 0.5 mm (was 0.2), 0.6 mm total key play

GPS_X, GPS_Y = 6.0, 74.0                  # centre of the GPS placeholder


# ------------------------------------------------------------------ checks and output
def gaps(a, lim=1.0):
    """Smallest distance between parts of different units (and to the shells)."""
    P, rows = a.parts, []
    skip = INTENDED + [("Sockets_", "PCB_main"), ("LoRa", "Enclosure"), ("Foam_pad", "Enclosure"), ("Sealing_foam", "Enclosure"), ("Fasteners", "Enclosure"), ("Fasteners", "PCB_")]
    for i in range(len(P)):
        for j in range(i + 1, len(P)):
            p, q = P[i], P[j]
            if p["comp"] == q["comp"]: continue
            A, B = p["comp"] + "/" + p["label"], q["comp"] + "/" + q["label"]
            if any((x in A and y in B) or (x in B and y in A) for x, y in skip): continue
            b = p["shape"].BoundBox; b.enlarge(lim)
            if not b.intersect(q["shape"].BoundBox): continue
            d = p["shape"].distToShape(q["shape"])[0]
            if d < lim: rows.append((round(d, 2), A, B))
    print("   GAPS under %.1f mm:" % lim)
    for r in sorted(rows): print("     %.2f  %s | %s" % r)

def print_files(a):
    import MeshPart
    for lab in ("Rear_shell", "Front_shell"):
        s = [p["shape"] for p in a.parts if p["label"] == lab][0]
        fn = os.path.join(OUT, "print", PRE + lab.lower())
        s.exportStep(fn + ".step")
        s = Part.Shape(); s.read(fn + ".step")
        me = MeshPart.meshFromShape(Shape=s, LinearDeflection=0.05, AngularDeflection=0.3)
        me.write(fn + ".stl")
        b = s.BoundBox
        print("   PRINT %s: %.1f x %.1f x %.1f mm, %.1f cm3, valid %s, solids %d, mesh closed %s" % (lab, b.XLength, b.YLength, b.ZLength, s.Volume / 1000, s.isValid(), len(s.Solids), me.isSolid()))


# ------------------------------------------------------------------ build
def build():
    a = Asm("A2_battery_behind", "A2: battery behind the main board")
    pcb, big, small, parts = load_step()
    a.add("Main board", "PCB_main_98x72", to_main(big), (0.05, 0.40, 0.20), "electronics")
    a.add("Control board", "PCB_controls_53x14.5", to_island(small), (0.05, 0.40, 0.20), "controls")
    n_parts = 0
    for q in parts:
        c = q.BoundBox.Center; n_parts += 1
        n = "J7 GPS header JST PH 6p" if math.hypot(c.x - 251.0, -c.y - 101.0) < 2.5 else part_name(q.BoundBox)
        col = (0.95, 0.95, 0.92) if "JST" in n else (0.85, 0.70, 0.45) if n[0] == "R" else (0.75, 0.40, 0.15) if n[0] == "C" else (0.12, 0.12, 0.13)
        if n.startswith("J6"): a.add("Control board", n, to_island(q), col, "controls")
        else: a.add("Main board", n, to_main(q), col, "electronics")
    assert n_parts == 15

    z = ZT + MODULE_PINS
    a.add_comp("Charger TP4056", load("11b_Charger_TP4056_USB-C"), "low_boards", R180, (gx(150), gy(221), z))
    a.add("Charger TP4056", "Pins_x6", Part.makeCompound([post(gx(ky), gy(kx), ZB - 1.5, z, 0.4) for kx, ky in
          ((214, 162.1), (228, 162.1), (228, 139.1), (225.46, 139.1), (216.54, 139.1), (214, 139.1))]), COL["standoff"], "low_boards")
    trim = bx(-50, 50, -50, 50, -(MODULE_PINS + TB) - 1.5, 50)
    boo = a.add_comp("Boost 5V", [(l, s.common(trim) if l.startswith("Header_pins") else s, c) for l, s, c in load("13c_Boost_TPS61023_4pin")],
                     "low_boards", [], (gx(117.15), gy(221.19), z))
    m = dict(boost=dict(shape=Part.makeCompound([s for _, s in boo])))
    items = []
    for l, s, c in load("01_ESP32-S3-N16R8_DevKitC"):                          # outline as in the KiCad footprint
        s = s.copy()
        if l.startswith("ESP32-S3-WROOM"): s.translate(V(1.9, 0, 0))
        elif not l.startswith("Header"): s.translate(V(-4.2, 0, 0))
        items.append((l, s, c))
    m["n16r8"] = dict(shape=stack(a, "n16r8", "N16R8 (STT)", items, R180, (gx(127.67), gy(220.7), ZT + SOCK + 2.5), "boards")[0])
    xt = (gx(147.0), gy(263.0), ZT + SOCK + 6.6)
    stack(a, "xiao", "XIAO+Wio-SX1262", load("03_XIAO-ESP32S3_WioSX1262_kit"), R180, xt, "boards")
    ufl = {k: pt(LOCAL["xiao"][k], R180, xt) for k in ("ufl", "ufl_wifi")}

    # battery upright behind the main board, cable end down
    bxc, byc = 10.0, 33.0
    a.add_comp("LiPo 2000mAh", load("10_LiPo_1S_2000mAh_103450", skip=("Wire", "JST")), "battery", [("z", -90)], (bxc, byc, WALL + 0.5))
    a.add("LiPo 2000mAh", "Foam_pad", box(32, 48, 0.5, bxc, byc, WALL + 0.25), COL["foam"], "battery")

    # GPS placeholder (QUESCAN AN251, simple placeholder model): above the battery, antenna to the back, connector to the left
    gps = Part.read(os.path.join(HERE, "source", "GPS_QUESCAN_AN251_placeholder.step"))
    gps.translate(V(7.5, -34.9, 12.1))                                        # antenna face at Y 0, board centred on X 0, Z 0
    for i, (n, col) in enumerate((("Antenna_and_PCB", (0.85, 0.80, 0.70)), ("Shield", (0.75, 0.75, 0.78)), ("Connector_SH_6pin", (0.95, 0.95, 0.92)))):
        a.add("GPS AN251 (placeholder)", n, xf(gps.Solids[i], [("x", -90), ("z", -90)], (GPS_X, GPS_Y, WALL + 0.5)), col, "battery")
    a.add("GPS AN251 (placeholder)", "Foam_tape", box(22, 22, 0.5, GPS_X, GPS_Y, WALL + 0.25), COL["foam"], "battery")

    # GPS cable: plug on J7 (to 9 mm behind the board) and plug at the module (envelope: 6 mm past its edge)
    a.add("Cables", "Plug_GPS_J7", bx(gx(J7_KY) - 11.0, gx(J7_KY) + 1.0, gy(J7_KX) - 1.2, gy(J7_KX) + 2.3, ZB - 9.0, ZB - 6.1), COL["pipe"], "electronics")
    a.add("Cables", "Plug_GPS_module", bx(GPS_X - 12.7 - 6.0, GPS_X - 12.75, GPS_Y - 4.0, GPS_Y + 4.0, 7.4, 10.4), COL["pipe"], "battery")

    # cable plugs
    x0 = gx(145.04)
    a.add("Cables", "Plugs_display_cable_DS1", Part.makeCompound([bx(x0, x0 + 14, gy(kx) - 1.27, gy(kx) + 1.27, ZT, ZT + 2.54) for kx in (185.92, 188.46, 191.0, 193.54)]), COL["dupont"], "electronics")
    a.add("Cables", "Plugs_control_cable_J5", Part.makeCompound([box(2.54, 2.54, 14, gx(ky), gy(194), ZT + 2.54 + 7) for ky in (100.46, 103.0, 105.54, 108.08, 110.62)]), COL["dupont"], "electronics")
    a.add("Cables", "Plugs_control_cable_J6", Part.makeCompound([box(14, 2.54, 2.54, -SEAT + 1.5 + 2.54 + 7, iy(150.5), IZ0 + kx - 164.5) for kx in (166.84, 169.38, 171.92, 174.46, 177.0)]), COL["dupont"], "controls")
    a.add("Cables", "Battery_plug_BT1", box(6.0, 4.5, 3.0, gx(133.5), gy(187.0), ZT + 7.5), COL["pipe"], "electronics")

    # control board parts and keys
    L = -1
    sw_y, talk_y, disc_y = iy(142.5), iy(124.5), iy(107.5)
    a.add_comp("Power switch SS12D00", load("12b_Power_switch_slide_SS12D00_6mm"), "controls", side_wall(L), (L * (SEAT + 3.6), sw_y, IZ))
    keyrot, w = [("z", 90)] + side_wall(L), KEY + 2 * KEY_GAP
    for name, y in (("Talk button", talk_y), ("Discard button", disc_y)):
        a.add_comp(name, load("07c_Push_button_5.2x5.2_H5"), "controls", side_wall(L), (L * SEAT, y, IZ))
        a.add(name, "Printed_key", xf(key_shape(name), keyrot, (L * (XI - KEY_G - LIP), y, IZ)), COL["key"], "controls")
    ox, oy = 0.0, gy(228.5)
    aa = place_oled(a, ox, oy, ZF - 0.2, "front", right_angle=True)
    mx, my = gx(121.33), gy(190.46)
    mic_slots = place_mic_flat(a, mx, my, ZF, "front")

    # ================================================================ shells
    port_z, port_y, g_ = PORT_Z, gy(221), 0.25
    sh = cut_all(shell(W, H, D, WALL), [oled_opening(aa[0], aa[1], 23.2, 13.6, D)])
    vert = lambda s: [e for e in s.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[-1].Point.z) > 1e-6]
    body = Part.makeBox(W - 1, H - 1, D - 1, V(-W / 2 + 0.5, 0.5, 0.5)); body = body.makeFillet(5.5, vert(body))
    room = Part.makeBox(W - 2 * WALL - 2 * g_, H - 2 * WALL - 2 * g_, 60, V(-XI + g_, WALL + g_, -5)); room = room.makeFillet(4.0 - g_, vert(room))
    low, wx = zslab(W, H, -1, SPLIT), W / 2 - 1.0
    fit = lambda q: (q.cut(low).common(body).fuse(q.common(low).common(room)) if q.BoundBox.ZMin < SPLIT - 1e-6 else q.common(body))     # below the seam: clear of the rear shell's wall

    # ---- rear shell
    add = []
    for x, y in HOLES.values():
        s, r = (1 if x > 0 else -1), (R_POST if (x, y) == BOARD_ONLY else R_CASE)
        add += [post(x, y, 1.0, ZB, r), bx(x, s * wx, y - r, y + r, 1.0, ZB)]
        if y > H - 15: add += [bx(x, s * wx, y, H - 1.0, 1.0, ZB)]            # fill to the top corner: no slits that trap powder
    for ky in (115.5, 132.5):                                                 # control board posts, solid down to the floor
        add += [cyl(R_SIDE, 7.0, V(-SEAT, iy(ky), IZ), V(-1, 0, 0)).fuse(bx(-SEAT - 7.0, -SEAT, iy(ky) - R_SIDE, iy(ky) + R_SIDE, 1.0, IZ))]
    rear = sh.common(low).fuse([q.common(body) for q in add])
    rear = cut_all(rear, [post(x, y, -1, SEAT_Z, R_CB) for x, y in CASE] + [post(x, y, 1, Z_WIDE, 1.45) for x, y in CASE] + [post(x, y, Z_WIDE, 40, R_WIDE) for x, y in CASE]
                   + [post(*BOARD_ONLY, ZB - 7.5, 40, R_PILOT), post(*BOARD_ONLY, ZB - 7.5 + PILOT, 40, 1.45)]
                   + [cyl(R_PILOT, 5.5, V(-SEAT + 0.01, iy(ky), IZ), V(-1, 0, 0)) for ky in (115.5, 132.5)]
                   + [bx(-W / 2 - 1, -XI + 0.01, y - w / 2, y + w / 2, IZ - w / 2, IZ + w / 2) for y in (talk_y, disc_y)]       # plain windows
                   + [bx(-W / 2 - 1, -XI + 0.01, sw_y - SLOT_L / 2, sw_y + SLOT_L / 2, IZ - SLOT_W / 2, IZ + SLOT_W / 2)]
                   + [bx(XI - 1.0, W / 2 + 1, port_y - 6.5, port_y + 6.5, port_z - 3.85, SPLIT + 1)]).removeSplitter()        # charge port, open to the seam

    # ---- front shell
    tip = {p: ZT + 0.1 for p in CASE}; tip[HOLES["low_right"]] = ZT + 2.9     # above the display plug
    add = []
    for x, y in CASE:
        s = 1 if x > 0 else -1
        add += [fit(q) for q in (post(x, y, tip[(x, y)], D - 1.0, R_POST), bx(x, s * wx, y - R_POST, H - 1.0 if y > H - 15 else y + R_POST, tip[(x, y)], D - 1.0))]
    pocket = Part.makeBox(25.6, 28.1, 3.0, V(-12.8, oy - 14.3, ZF - 4.8))
    for sx in (-1, 1):
        for y0, y1 in ((oy + 10.1, oy + 15.6), (oy - 16.1, oy - 10.1)):
            add += [Part.makeBox(5.6, y1 - y0, 3.5, V(9.0 if sx > 0 else -14.6, y0, ZF - 3.0)).cut(pocket)]
    add += [post(mx, my, ZF - 2.0, ZF + 0.5, 9.2).cut(post(mx, my, ZF - 4, ZF, 7.4))]
    # alignment ribs, 2 mm thick, 2 mm past the seam, 0.25 mm off the rear wall, 0.5 mm lead-in
    tipz = SPLIT - 2.0
    def rib(x0_, x1_, y0, y1, nx, ny):
        b = bx(x0_, x1_, y0, y1, tipz, D - 1.0); e = 0.5
        if nx:
            f = x1_ if nx > 0 else x0_; q = f - nx * g_
            b = b.cut(bx(q, f + nx, y0 - 1, y1 + 1, tipz - 1, SPLIT))
            wd = Part.Face(Part.makePolygon([V(q, y0 - 1, tipz), V(q - nx * e, y0 - 1, tipz), V(q, y0 - 1, tipz + e), V(q, y0 - 1, tipz)])).extrude(V(0, y1 - y0 + 2, 0))
        else:
            f = y1 if ny > 0 else y0; q = f - ny * g_
            b = b.cut(bx(x0_ - 1, x1_ + 1, q, f + ny, tipz - 1, SPLIT))
            wd = Part.Face(Part.makePolygon([V(x0_ - 1, q, tipz), V(x0_ - 1, q - ny * e, tipz), V(x0_ - 1, q, tipz + e), V(x0_ - 1, q, tipz)])).extrude(V(x1_ - x0_ + 2, 0, 0))
        return b.cut(wd)
    add += [rib(XI - 2, XI, 16.0, 29.0, 1, 0), rib(XI - 2, XI, 62.0, 93.0, 1, 0), rib(-XI, -XI + 2, 16.0, 30.0, -1, 0), rib(-XI, -XI + 2, 58.0, 93.0, -1, 0),
            rib(-26.0, 26.0, H - WALL - 2, H - WALL, 0, 1), rib(3.0, 26.0, WALL, WALL + 2, 0, -1), rib(-26.0, -19.0, WALL, WALL + 2, 0, -1)]      # bottom rib leaves the mic ring free
    front = sh.common(zslab(W, H, SPLIT, D + 1))
    front = front.fuse(add)
    front = cut_all(front, [post(x, y, tip[(x, y)] - 0.01, SEAT_Z + SCREW_L + 1.0, R_PILOT) for x, y in CASE]
                    + [post(x, y, tip[(x, y)] - 0.01, SEAT_Z + SCREW_L + 1.0 - PILOT, 1.45) for x, y in CASE] + [cyl(1.0, 6, V(mx, my, D - 4), V(0, 0, 1))] + mic_slots
                    + [bx(20.5, 31.5, gy(263) - 5.5, gy(263) + 5.5, ZF - 1.0, ZF + 0.8)])     # pocket over the XIAO's USB-C shell.removeSplitter()
    a.add("Enclosure", "Rear_shell", rear, COL["shell2"], "shell_rear", 0.35)
    a.add("Enclosure", "Front_shell", front, COL["shell"], "shell_front", 0.35)

    st = (0.7, 0.7, 0.72)
    for x, y in CASE:
        t0 = tip[(x, y)]
        a.add("Fasteners", "Case_screw_2.5x25_pan", post(x, y, SEAT_Z - 1.9, SEAT_Z, 2.4).fuse(post(x, y, SEAT_Z, t0, 1.25)).fuse(post(x, y, t0, SEAT_Z + SCREW_L, 1.05)), st, "shell_rear")
    x, y = BOARD_ONLY
    a.add("Fasteners", "Board_screw_2.5x6", post(x, y, ZT, ZT + 1.8, 2.4).fuse(post(x, y, ZB, ZT, 1.25)).fuse(post(x, y, ZT - 6.0, ZB, 1.05)), st, "shell_rear")
    for ky in (115.5, 132.5):
        xb = -SEAT + 1.5
        a.add("Fasteners", "Control_board_screw_2.5x6", cyl(2.4, 1.8, V(xb, iy(ky), IZ), V(1, 0, 0)).fuse(cyl(1.25, 1.5, V(xb, iy(ky), IZ), V(-1, 0, 0))).fuse(cyl(1.05, 4.5, V(-SEAT, iy(ky), IZ), V(-1, 0, 0))), st, "controls")

    lora = fpc(a, "lora", TOP_WALL, (-8.0, H - WALL - 0.05, 8.5))
    wifi = fpc(a, "wifi", [], (gx(116.0), gy(264), ZT + 0.05))
    rf_report(a, m, None, dict(lora=lora + (ufl["ufl"],), wifi=wifi + (ufl["ufl_wifi"],)))
    u, f, edge = ufl["ufl"], lora[1], H - WALL - 1.0                          # pigtail goes over the board's top edge
    path = math.dist((u.x, u.y, u.z), (u.x, edge, ZT + 1)) + math.dist((u.x, edge, ZT + 1), (f.x, f.y, f.z))
    scr = [p["shape"] for p in a.parts if p["comp"] == "Fasteners"]
    print("   SCREWS: nearest metal screw to LoRa plate %.1f mm, to Wi-Fi plate %.1f mm; LoRa pigtail path %.1f mm of 40" % (*(min(q.distToShape(k[0])[0] for q in scr) for k in (lora, wifi)), path))
    bat = Part.makeCompound([p["shape"] for p in a.parts if p["comp"].startswith("LiPo")])
    print("   BATTERY: to main board %.1f mm, to LoRa plate %.1f mm" % (bat.distToShape([p["shape"] for p in a.parts if p["label"].startswith("PCB_main")][0])[0], bat.distToShape(lora[0])[0]))
    gp = Part.makeCompound([p["shape"] for p in a.parts if p["comp"].startswith("GPS")]); b = gp.BoundBox
    print("   GPS box x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f" % (b.XMin, b.XMax, b.YMin, b.YMax, b.ZMin, b.ZMax))
    near = {}
    for p in a.parts:
        if p["comp"].startswith("GPS") or p["label"] == "Rear_shell": continue
        near[p["comp"] + "/" + p["label"]] = gp.distToShape(p["shape"])[0]
    for k in sorted(near, key=near.get)[:7] + [k for k in near if k.startswith(("LoRa antenna (FPC)/Plate", "Wi-Fi antenna (FPC)/Plate", "Boost 5V/Header_pins"))]: print("   GPS to %s %.1f" % (k, near[k]))
    for lab in ("J7 GPS header JST PH 6p", "Plug_GPS_J7", "Plug_GPS_module", "PCB_controls_53x14.5"):
        q0 = [p for p in a.parts if p["label"] == lab][0]
        d_ = sorted((q0["shape"].distToShape(p["shape"])[0], p["comp"] + "/" + p["label"]) for p in a.parts if p is not q0)
        print("   NEAR %s: %s" % (lab, "; ".join("%.2f %s" % x for x in d_[:9])))
    a.dims = (W, H, round(D, 1))
    sh_ = {p["label"]: p["shape"] for p in a.parts if p["comp"] == "Enclosure"}
    def rim(s, up):                                                           # every face lying in the seam plane, and what sticks past it at the outer wall
        band = s.common(shell(W, H, D, 1.0)).common(zslab(W, H, SPLIT + 0.001, D + 1) if up else zslab(W, H, -1, SPLIT - 0.001))
        return band.Volume
    print("   SEAM z %.2f: rear wall above it %.3f mm3, front wall below it %.3f mm3" % (SPLIT, rim(sh_["Rear_shell"], True), rim(sh_["Front_shell"], False)))
    for lab in ("XIAO_USB-C", "ESP32-S3-WROOM-1_N16R8"):
        q = [p["shape"] for p in a.parts if p["label"] == lab][0]
        print("   ROOM %s to front shell %.2f, to display %.2f" % (lab, q.distToShape(sh_["Front_shell"])[0], min(q.distToShape(p["shape"])[0] for p in a.parts if p["comp"].startswith("OLED"))))
    pl = [p["shape"] for p in a.parts if p["label"] == "Dupont_housings_flat"][0]
    print("   DISPLAY centre y %.1f; its plugs to Wi-Fi plate %.1f mm" % (oy, pl.distToShape(wifi[0])[0]))
    a.explode = dict(shell_front=(0, 0, 1.6), front=(0, 0, 1.3), boards=(0, 0, 1.0), low_boards=(0, 0, 0.7), electronics=(0, 0, 0.5), antenna=(0, 0, 0.5), battery=(0, 0, 0.0), controls=(0, 0, 0.0), shell_rear=(0, 0, -0.5))
    print("   HEIGHTS: discard %.1f talk %.1f slider %.1f; port y %.1f z %.1f; seam %.1f" % (disc_y, talk_y, sw_y, port_y, port_z, SPLIT))
    return a

def print_keys():
    """A2's own key strip: the shared 9-key strip with the deeper pocket."""
    import MeshPart
    s = key_strip(); fn = os.path.join(OUT, "print", PRE + "key_strip_9pcs")
    s.exportStep(fn + ".step")
    me = MeshPart.meshFromShape(Shape=s, LinearDeflection=0.03, AngularDeflection=0.2); me.write(fn + ".stl")
    b = s.BoundBox
    print("   PRINT key strip: %.1f x %.1f x %.1f mm, valid %s, solids %d, mesh closed %s" % (b.XLength, b.YLength, b.ZLength, s.isValid(), len(s.Solids), me.isSolid()))


try:
    INTENDED += [("J5 header", "Plugs_control_cable_J5"), ("J6 header", "Plugs_control_cable_J6"), ("DS1", "Plugs_display"), ("BT1", "Battery_plug"), ("Pins_x3", "PCB_controls"), ("Pins_x6", "PCB_main")]
    A2 = build(); print_files(A2); print_keys(); export(A2); closing_check(A2); gaps(A2); print("DONE")
except Exception:
    import traceback; traceback.print_exc(); print("FAILED")
