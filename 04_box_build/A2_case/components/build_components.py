# -*- coding: utf-8 -*-
# Copyright 2026 Jason H (JasonHEngineering). SPDX-License-Identifier: Apache-2.0
"""
Meshtastic-style STT walkie-talkie: component CAD generator (FreeCAD 1.1, headless).

Run:
  freecadcmd build_components.py     (KiCad 10 supplies some 3D models: set KICAD10_3DMODEL_DIR if it is not in C:/Program Files)

Writes, next to this file:
  step/<part>.step     one STEP per component (named solids)
  fcstd/<part>.FCStd   FreeCAD document per component
  meta/<part>.json     colours + bounding box + notes (used by build_case.py)

CONVENTIONS (all parts, unless the part's notes say otherwise)
  units mm.  Z = 0 is the BOTTOM face of the main PCB, +Z = component (top) side.
  XY origin = centre of the main PCB outline.  +X = the board's long axis,
  pointing AWAY from the USB connector(s) where there is one.
  Panel-mount parts (antenna, switch, panel button): Z = 0 is the OUTER face
  of the enclosure wall, +Z points out of the enclosure.

Every dimension below is a typical/datasheet value, NOT a caliper measurement of
real boards. Values marked VERIFY are the least certain: measure them and
re-run this script (just edit the constants).
"""
import os, json, math
import FreeCAD as App
import Part, Import
from FreeCAD import Vector as V

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD3D = os.environ.get("KICAD10_3DMODEL_DIR", "C:/Program Files/KiCad/10.0/share/kicad/3dmodels").rstrip("/\\") + "/"
for d in ("step", "fcstd", "meta"):
    os.makedirs(os.path.join(HERE, d), exist_ok=True)

# ---------------------------------------------------------------- colours
C = dict(
    pcb_black=(0.08, 0.08, 0.10), pcb_blue=(0.05, 0.25, 0.65), pcb_green=(0.05, 0.40, 0.20),
    metal=(0.78, 0.78, 0.80), gold=(0.85, 0.68, 0.25), plastic=(0.10, 0.10, 0.10),
    white=(0.92, 0.92, 0.90), chip=(0.15, 0.15, 0.15), glass=(0.20, 0.22, 0.25),
    oled_y=(0.95, 0.85, 0.15), oled_b=(0.25, 0.55, 0.95), led_rgb=(0.95, 0.95, 0.95),
    led_or=(1.0, 0.55, 0.1), red=(0.75, 0.1, 0.1), pouch=(0.80, 0.80, 0.83),
    tape=(0.95, 0.70, 0.10), wire_r=(0.85, 0.1, 0.1), wire_k=(0.1, 0.1, 0.1),
    beige=(0.90, 0.85, 0.70), brass=(0.80, 0.65, 0.30), copper=(0.75, 0.45, 0.25),
    hole=(0.0, 0.0, 0.0),
)

# ---------------------------------------------------------------- primitives
def box(dx, dy, dz, cx=0, cy=0, z0=0):
    """Box centred on (cx, cy) in XY, from z0 up by dz."""
    return Part.makeBox(dx, dy, dz, V(cx - dx / 2, cy - dy / 2, z0))

def cyl(r, h, cx=0, cy=0, z0=0, d=V(0, 0, 1)):
    return Part.makeCylinder(r, h, V(cx, cy, z0), d)

def rbox(dx, dy, dz, r, cx=0, cy=0, z0=0):
    """Box with vertical edges filleted (r)."""
    b = box(dx, dy, dz, cx, cy, z0)
    edges = [e for e in b.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[1].Point.z) > 1e-6]
    return b.makeFillet(r, edges) if r > 0 else b

def hexprism(af, h, cx=0, cy=0, z0=0):
    """Hexagon prism, across-flats af, axis Z."""
    R = af / math.sqrt(3)
    pts = [V(cx + R * math.cos(math.radians(60 * i)), cy + R * math.sin(math.radians(60 * i)), z0) for i in range(7)]
    return Part.Face(Part.makePolygon(pts)).extrude(V(0, 0, h))

def usb_c(cx, cy, z0, mouth="-X", overhang=0.0):
    """USB-C receptacle shell 8.94 x 7.35 x 3.26, mouth facing -X/+X/-Y/+Y.
    cx,cy = point on the board edge where the mouth sits (mouth plane = edge - overhang)."""
    w, dpt, h, r = 8.94, 7.35, 3.26, 1.6
    # stadium cross-section in YZ, extruded along X
    shell = (Part.makeCylinder(r, dpt, V(0, -(w / 2 - r), h / 2 - 0), V(1, 0, 0))
             .fuse(Part.makeCylinder(r, dpt, V(0, (w / 2 - r), h / 2), V(1, 0, 0)))
             .fuse(Part.makeBox(dpt, w - 2 * r, 2 * r, V(0, -(w / 2 - r), h / 2 - r))))
    shell = shell.removeSplitter()
    cav = (Part.makeCylinder(r - 0.35, dpt - 1.0, V(-0.01, -(w / 2 - r), h / 2), V(1, 0, 0))
           .fuse(Part.makeCylinder(r - 0.35, dpt - 1.0, V(-0.01, (w / 2 - r), h / 2), V(1, 0, 0)))
           .fuse(Part.makeBox(dpt - 1.0, w - 2 * r, 2 * (r - 0.35), V(-0.01, -(w / 2 - r), h / 2 - r + 0.35))))
    shell = shell.cut(cav)
    tongue = Part.makeBox(dpt - 1.5, 6.6, 0.7, V(0.6, -3.3, h / 2 - 0.35))
    s = shell.fuse(tongue)
    s.translate(V(-overhang, 0, z0 - 0.0))  # mouth at local x = -overhang
    rot = {"-X": 0, "+Y": -90, "+X": 180, "-Y": 90}[mouth]
    s.rotate(V(0, 0, 0), V(0, 0, 1), rot)
    s.translate(V(cx, cy, 0))
    return s

def header_male(n, pitch, x0, y0, axis, pcb_bot, pcb_top, rows=1, row_pitch=2.54,
                body_h=2.5, mate_len=6.0, tail_above=1.4, body_top=None):
    """Straight male 2.54 header soldered with the plastic UNDER the board and the
    long (mating) pins pointing DOWN (-Z). Pins start at (x0,y0), step along axis 'x' or 'y'.
    Returns (plastic, pins)."""
    bt = pcb_bot if body_top is None else body_top
    plast, pins = [], []
    for r in range(rows):
        for i in range(n):
            dx, dy = (i * pitch, r * row_pitch) if axis == "x" else (r * row_pitch, i * pitch)
            x, y = x0 + dx, y0 + dy
            plast.append(box(pitch, pitch, body_h, x, y, bt - body_h))
            z_lo = bt - body_h - mate_len
            pins.append(box(0.64, 0.64, (pcb_top + tail_above) - z_lo, x, y, z_lo))
    return fuse_all(plast), fuse_all(pins)

def fuse_all(shapes):
    shapes = [s for s in shapes if s is not None]
    if not shapes:
        return None
    if len(shapes) == 1:
        return shapes[0]
    return shapes[0].fuse(shapes[1:]).removeSplitter()

def kicad(path):
    s = Part.Shape()
    s.read(KICAD3D + path)
    return s

def pcb(dx, dy, t, holes=(), r_corner=0.0, z0=0.0):
    p = rbox(dx, dy, t, r_corner, 0, 0, z0) if r_corner else box(dx, dy, t, 0, 0, z0)
    for (hx, hy, hd) in holes:
        p = p.cut(cyl(hd / 2, t + 2, hx, hy, z0 - 1))
    return p

# ---------------------------------------------------------------- export
def export(name, items, title, notes, ref_points=None):
    """items: list of (label, shape, colour_key)"""
    doc = App.newDocument(name)
    objs, meta_items = [], []
    for label, shape, ck in items:
        if shape is None:
            continue
        o = doc.addObject("Part::Feature", label)
        o.Shape = shape
        o.Label = label
        objs.append(o)
        meta_items.append(dict(label=label, colour=C[ck]))
    doc.recompute()
    comp = Part.makeCompound([o.Shape for o in objs])
    bb = comp.BoundBox
    Import.export(objs, os.path.join(HERE, "step", name + ".step"))
    doc.saveAs(os.path.join(HERE, "fcstd", name + ".FCStd"))
    App.closeDocument(doc.Name)
    meta = dict(name=name, title=title, notes=notes, items=meta_items,
                bbox=dict(xmin=bb.XMin, xmax=bb.XMax, ymin=bb.YMin, ymax=bb.YMax, zmin=bb.ZMin, zmax=bb.ZMax,
                          dx=bb.XLength, dy=bb.YLength, dz=bb.ZLength),
                ref_points=ref_points or {})
    with open(os.path.join(HERE, "meta", name + ".json"), "w") as f:
        json.dump(meta, f, indent=1)
    print("%-28s  %6.1f x %6.1f x %6.1f mm" % (name, bb.XLength, bb.YLength, bb.ZLength))

# =====================================================================
# 1. ESP32-S3-N16R8 dev board (DevKitC-1 style, YD-ESP32-S3 type: 2x USB-C)
# =====================================================================
def n16r8():
    L, W, T = 63.5, 28.0, 1.6            # VERIFY: sources give 63.5x28 and 57.15x27.94
    ROW = 25.4                           # header row spacing (1.0"); VERIFY
    NP = 22                              # pins per side
    PIN1_X = -26.67                      # first pin x (rows centred on board); VERIFY
    items = []
    items.append(("PCB", pcb(L, W, T), "pcb_black"))
    # WROOM-1 module (KiCad model, antenna rotated to +X, end flush with board edge)
    m = kicad("RF_Module.3dshapes/ESP32-S3-WROOM-1.step")
    m.rotate(V(0, 0, 0), V(0, 0, 1), -90)        # +Y (antenna) -> +X
    m.translate(V(L / 2 - 12.75, 0, T))
    items.append(("ESP32-S3-WROOM-1_N16R8", m, "metal"))
    # two USB-C at -X end. +Y = "COM" (CH343, used for flashing), -Y = "USB" (native) VERIFY sides
    items.append(("USB-C_COM", usb_c(-L / 2, 6.6, T, "-X", overhang=0.6), "metal"))
    items.append(("USB-C_USB", usb_c(-L / 2, -6.6, T, "-X", overhang=0.6), "metal"))
    # BOOT / RST tact switches (SMD 4x3, h 2.0 incl. actuator)  VERIFY positions
    for lab, y in (("BTN_BOOT", 9.0), ("BTN_RST", -9.0)):
        items.append((lab, box(3.0, 4.0, 1.5, -21.0, y, T), "metal"))
        items.append((lab + "_cap", box(1.4, 2.2, 0.6, -21.0, y, T + 1.5), "plastic"))
    items.append(("LED_RGB_GPIO48", box(5.0, 5.0, 1.6, -13.0, 0, T), "led_rgb"))
    items.append(("CH343P", box(3.0, 3.0, 0.8, -20.0, 0, T), "chip"))
    items.append(("LDO", box(3.0, 2.9, 1.1, -14.0, 9.0, T), "chip"))
    items.append(("LED_PWR", box(1.6, 0.8, 0.6, -14.0, -9.0, T), "red"))
    pl, pn = [], []
    for y in (ROW / 2, -ROW / 2):
        a, b = header_male(NP, 2.54, PIN1_X, y, "x", 0, T)
        pl.append(a); pn.append(b)
    items.append(("Header_plastic_2x22", fuse_all(pl), "plastic"))
    items.append(("Header_pins_2x22", fuse_all(pn), "gold"))
    export("01_ESP32-S3-N16R8_DevKitC", items,
           "ESP32-S3-N16R8 dev board (DevKitC-1 style, 2x USB-C), headers mounted",
           ["PCB 63.5 x 28 x 1.6 assumed (one source lists 57.15 x 27.94): MEASURE.",
            "2x22 male headers, rows 25.4 mm apart, plastic under PCB, 6 mm pins pointing -Z.",
            "USB-C ports at -X end; +Y port labelled COM (CH343, flashing), -Y port USB (native): CHECK silkscreen.",
            "BOOT (+Y) / RST (-Y) buttons, RGB LED (GPIO48) positions approximate.",
            "WROOM-1 geometry from the KiCad 10 library (accurate); antenna end at +X, keep metal/battery away from it."],
           dict(usb_com_mouth=[-L / 2 - 0.6, 6.6, T + 1.63], usb_native_mouth=[-L / 2 - 0.6, -6.6, T + 1.63],
                rgb_led=[-13.0, 0, T + 1.6], btn_boot=[-21, 9, T + 2.1], pin_tip_z=-2.5 - 6.0))

# =====================================================================
# 2. MS3625 / INMP441 I2S microphone breakout
# =====================================================================
def mic():
    D, T = 14.0, 1.2                     # round board, VERIFY (MS3625 may be rectangular)
    XR = 3.67                            # pin rows at x = +/-XR (published footprints: rows 7.1 to 7.62 apart), 2.54 pitch  VERIFY
    items = []
    board = cyl(D / 2, T)
    board = board.cut(cyl(0.5, T + 2, 0, 0, -1))           # acoustic port through PCB
    items.append(("PCB", board, "pcb_blue"))
    # mic chip on BOTTOM (header side); sound port opens on TOP face (faces the user)
    items.append(("INMP441_chip_bottom", box(3.76, 4.72, 1.0, 0, 0, -1.0), "metal"))
    items.append(("SOUND_PORT_marker_top", cyl(0.5, 0.05, 0, 0, T), "hole"))
    pl, pn = [], []
    for x in (-XR, XR):
        a, b = header_male(3, 2.54, x, -2.54, "y", 0, T)
        pl.append(a); pn.append(b)
    items.append(("Header_plastic_2x3", fuse_all(pl), "plastic"))
    items.append(("Header_pins_2x3", fuse_all(pn), "gold"))
    export("02_MS3625_INMP441_mic", items,
           "MS3625 (INMP441-compatible) I2S MEMS mic breakout, headers mounted",
           ["Round PCB dia 14 x 1.2 assumed (common INMP441 module): MEASURE the MS3625.",
            "Mic chip on the header (bottom) side; acoustic port (dia 1.0) through the PCB, opening on the TOP face (+Z).",
            "Enclosure: +Z face goes against the wall behind a sound hole; add a foam/rubber gasket ring.",
            "6 pins: two rows of 3 at x = +/-3.67 (rows 7.1 to 7.62 mm apart in published footprints), 2.54 pitch, pins pointing -Z."],
           dict(sound_port=[0, 0, T]))

# =====================================================================
# 3+4. Seeed XIAO ESP32-S3 + Wio-SX1262 (kit, B2B stacked)
# =====================================================================
def xiao_kit():
    L, W, T = 21.0, 17.8, 1.2
    items = []
    items.append(("XIAO_PCB", pcb(L, W, T, r_corner=1.0), "pcb_black"))
    items.append(("XIAO_shield_can", box(10.5, 12.0, 1.45, 1.8, 0, T), "metal"))
    items.append(("XIAO_USB-C", usb_c(-L / 2, 0, T, "-X", overhang=1.3), "metal"))
    # BOOT (B) and RESET (R) either side of USB-C on top  VERIFY which side is which
    for lab, y in (("XIAO_BTN_BOOT", 6.4), ("XIAO_BTN_RESET", -6.4)):
        items.append((lab, box(2.6, 3.0, 0.9, -7.6, y, T), "metal"))
        items.append((lab + "_cap", box(1.2, 1.6, 0.45, -7.6, y, T + 0.9), "white"))
    items.append(("XIAO_LED_user_orange_GPIO21", box(1.0, 0.5, 0.4, -4.2, -6.0, T), "led_or"))
    items.append(("XIAO_LED_charge_red", box(1.0, 0.5, 0.4, -4.2, 6.0, T), "red"))
    uf = kicad("Connector_Coaxial.3dshapes/U.FL_Hirose_U.FL-R-SMT-1_Vertical.step")
    uf.translate(V(L / 2 - 2.2, W / 2 - 2.4, T))
    items.append(("XIAO_UFL_WiFi_antenna", uf, "gold"))
    # castellated pads + headers: 7 per side, rows y = +/-7.62, x = -7.62..+7.62
    # Wio-SX1262 for XIAO under the XIAO on the B2B connector  VERIFY stack gap & component side
    GAP, WT = 1.6, 1.0                   # mated B2B height, Wio PCB thickness
    wz = -GAP - WT                       # Wio PCB bottom z
    wio = pcb(L, W, WT, r_corner=1.0, z0=wz)
    for x in [-7.62 + 2.54 * i for i in range(7)]:      # edge notches for the header pins
        for y in (7.62, -7.62):
            wio = wio.cut(box(1.6, 3.0, WT + 2, x, y + (1.3 if y > 0 else -1.3), wz - 1))
    items.append(("WioSX1262_PCB", wio, "pcb_black"))
    items.append(("B2B_connector_mated", box(5.0, 3.0, GAP, 2.0, 0, -GAP), "plastic"))
    items.append(("WioSX1262_module", box(9.0, 9.0, 1.4, 1.5, 0, wz - 1.4), "metal"))
    uf2 = kicad("Connector_Coaxial.3dshapes/U.FL_Hirose_U.FL-R-SMT-1_Vertical.step")
    uf2.rotate(V(0, 0, 0), V(1, 0, 0), 180)
    uf2.translate(V(L / 2 - 2.0, 3.5, wz))
    items.append(("WioSX1262_UFL_LoRa_antenna", uf2, "gold"))
    items.append(("WioSX1262_user_button", box(2.6, 3.0, 1.2, -6.0, -3.5, wz - 1.2), "metal"))
    plast_top = wz - 1.5                 # header plastic sits below the Wio components
    pl, pn = [], []
    for y in (7.62, -7.62):
        a, b = header_male(7, 2.54, -7.62, y, "x", 0, T, body_top=plast_top)
        pl.append(a); pn.append(b)
    items.append(("Header_plastic_2x7", fuse_all(pl), "plastic"))
    items.append(("Header_pins_2x7", fuse_all(pn), "gold"))
    export("03_XIAO-ESP32S3_WioSX1262_kit", items,
           "Seeed XIAO ESP32-S3 + Wio-SX1262 (B2B stacked), headers mounted",
           ["XIAO 21 x 17.8 x 1.2 PCB (Seeed figure). USB-C at -X, protrudes ~1.3 mm.",
            "BOOT (+Y) and RESET (-Y) beside the USB-C, orange user LED (GPIO21): CHECK sides on your board.",
            "Wio-SX1262 modelled UNDER the XIAO, 1.6 mm B2B gap, LoRa U.FL on its underside at +X: STACK HEIGHT, U.FL AND BUTTON POSITIONS ARE ESTIMATES, MEASURE.",
            "Headers (2x7, rows 15.24 apart) modelled as passing the Wio board edge, plastic below the Wio; pin tips ~ -12.1.",
            "The XIAO's own Wi-Fi U.FL (+X,+Y corner) is unused."],
           dict(usb_mouth=[-L / 2 - 1.3, 0, T + 1.63], btn_boot=[-7.6, 6.4, T + 1.35],
                led_user=[-4.2, -6.0, T + 0.4], ufl_lora=[L / 2 - 2.0, 3.5, wz - 1.25]))


# =====================================================================
# 5b. Kit FPC antennas (as supplied with the XIAO ESP32S3 & Wio-SX1262 kit)
# =====================================================================
def fpc_antennas():
    """Plate lies in XY, Z = 0 is the adhesive face. Feed (cable solder point) at the +X end.
    Pigtail drawn straight along +X (real cable is bent to suit), 1.13 mm coax, U.FL plug at the end."""
    T = 0.2
    for fname, title, L, Wd, col in (("05a_FPC_antenna_LoRa_Wio", "LoRa FPC antenna (Wio-SX1262), 40 x 7 mm plate, 40 mm pigtail", 40.0, 7.0, "copper"),
                                     ("05b_FPC_antenna_WiFi_XIAO", "Wi-Fi/BT FPC antenna (XIAO ESP32-S3), 37 x 12 mm plate, 40 mm pigtail", 37.0, 12.0, "pcb_black")):
        items = [("Plate", box(L, Wd, T, 0, 0, 0), col),
                 ("Solder_pad", box(3.0, 2.5, 0.6, L / 2 - 1.5, 0, T), "metal"),
                 ("Pigtail_1.13mm_40mm", cyl(0.57, 40.0, L / 2, 0, T + 0.6, V(1, 0, 0)), "wire_k"),
                 ("UFL_plug", cyl(1.0, 2.0, L / 2 + 41.0, 0, 0.0), "gold")]
        export(fname, items, title,
               ["Plate %.0f x %.0f x %.1f (measured); stick it flat to a PLASTIC wall with its adhesive." % (L, Wd, T),
                "Pigtail ~40 mm (measured): the U.FL socket must be within ~30 mm straight line of the feed end.",
                "Keep >= 5-10 mm from boards, battery and metal; keep the two antennas apart and at right angles to each other."],
               dict(feed=[L / 2, 0, T]))

# =====================================================================
# 6. 0.96" SSD1306 OLED, I2C, 4 pins
# =====================================================================
def oled():
    # Source: kitsguru.com KLCD052 drawing + page text, notch corrected 19 -> 14 by the user (2026-12-24).
    W, H, T = 25.0, 27.0, 1.2            # drawing; the page text says 27.5 long
    HX, HY, HD = 21.2, 23.1, 2.1         # hole spacing and dia SCALED from the drawing (not dimensioned): do not rely on them
    holes = [(sx * HX / 2, sy * HY / 2, HD) for sx in (-1, 1) for sy in (-1, 1)]
    items = []
    items.append(("PCB", pcb(W, H, T, holes).cut(box(14.0, 2.0, T + 2, 0, -H / 2 + 1.0, -1)), "pcb_blue"))
    GW, GH, GT, GY = 24.4, 18.7, 1.4, -0.1        # drawn size (label says 16 high, but it is drawn 18.7): larger one kept
    items.append(("Glass_24.4x18.7", box(GW, GH, GT - 0.05, 0, GY, T), "glass"))
    AW, AH, AY = 21.74, 10.86, 1.9                # lit area from the page; centre scaled from the drawing's 22 x 13 frame
    items.append(("ActiveArea_yellow_rows0-15", box(AW, AH * 16 / 64, 0.05, 0, AY + AH / 2 - AH * 8 / 64, T + GT - 0.05), "oled_y"))
    items.append(("ActiveArea_blue_rows16-63", box(AW, AH * 48 / 64, 0.05, 0, AY - AH / 2 + AH * 24 / 64, T + GT - 0.05), "oled_b"))
    items.append(("FPC_fold", box(12.0, 1.0, 0.3, 0, GY - GH / 2 - 0.5, T), "copper"))
    items.append(("Back_components", box(14.0, 6.0, 1.0, 0, -6.0, -1.0), "chip"))
    a, b = header_male(4, 2.54, -3.81, H / 2 - 1.9, "x", 0, T)
    items.append(("Header_plastic_1x4", a, "plastic"))
    items.append(("Header_pins_1x4_GND_VDD_SCK_SDA", b, "gold"))
    export("06_OLED_0.96_SSD1306_I2C", items,
           '0.96" 128x64 SSD1306 I2C OLED module, header mounted (pins to the back)',
           ["PCB 25 x 27 x 1.2, glass 1.4 thick (kitsguru KLCD052 drawing); page text says 27.5 long.",
            "Hole spacing 21.2 x 23.1 is scaled from the drawing, not dimensioned: locate the board by its edges.",
            "Lit area 21.74 x 10.86; yellow band = top 16 rows (nearest the pins).",
            "Pin order GND VDD SCK SDA (1 to 4)."],
           dict(active_area_centre=[0, AY, T + GT], active_area=[AW, AH]))


# =====================================================================
# 10. 1S LiPo 103450 2000 mAh + PCM + JST-PH
# =====================================================================
def lipo():
    TH, WD, LN = 10.0, 34.0, 50.0        # thickness (Z), width (Y), length (X)  VERIFY per cell
    items = []
    cell = box(LN - 4.0, WD, TH, -2.0, 0, 0)
    try:
        cell = cell.makeFillet(1.5, [e for e in cell.Edges])
    except Exception:
        pass
    items.append(("Pouch_cell", cell, "pouch"))
    items.append(("PCM_with_tape", box(4.0, WD - 4.0, TH - 3.0, LN / 2 - 2.0, 0, 1.5), "tape"))
    items.append(("Wire_red", cyl(0.6, 50.0, LN / 2, 1.2, TH / 2, V(1, 0, 0)), "wire_r"))
    items.append(("Wire_black", cyl(0.6, 50.0, LN / 2, -1.2, TH / 2, V(1, 0, 0)), "wire_k"))
    items.append(("JST-PH_2p_plug", box(6.0, 6.0, 4.5, LN / 2 + 53.0, 0, TH / 2 - 2.25), "white"))
    export("10_LiPo_1S_2000mAh_103450", items,
           "1S LiPo 2000 mAh, 103450 pouch (10 x 34 x 50) with PCM, JST-PH lead",
           ["Origin: cell centre in XY, Z = 0 bottom face. PCM end at +X.",
            "Leads shown 50 mm straight + JST-PH 2.0 plug (6 x 6 x 4.5).",
            "Allow +~10 % thickness for swelling: pocket ~ 11 x 35 x 51 min, no sharp edges, keep away from the antenna."],
           {})


# =====================================================================
# 7c. Chosen push button (x2 per device): 5.2 x 5.2 SMT tact, H = 5.0 (AliExpress 1005010272405994 drawing)
# =====================================================================
def tact_5x5():
    H = 5.0
    body = box(5.2, 5.2, 1.3)
    legs = [box(1.0, 0.5, 0.2, sx * 2.75, sy * 1.85) for sx in (-1, 1) for sy in (-1, 1)]
    items = [("Body_5.2x5.2", body, "metal"), ("Stem_dia2", cyl(1.0, H - 1.3, 0, 0, 1.3), "brass"),
             ("Legs_SMT", fuse_all(legs).cut(body), "metal")]
    export("07c_Push_button_5.2x5.2_H5", items,
           "Push button 5.2 x 5.2 mm SMT tactile, H 5.0 mm, NO (used twice: talk and discard)",
           ["Seller drawing: body 5.2 x 5.2 x 1.3, total height 5.0 +/-0.1, stem dia 2.0 +/-0.2, legs 6.5 overall x 3.7 pitch.",
            "Z = 0 is the PCB face. Rated 50 mA / 12 V DC: signal use only (GPIO to GND).",
            "Pins 1-2 are joined and 3-4 are joined: wire across 1 and 3."],
           dict(actuator_top=[0, 0, H]))

# =====================================================================
# 12b. Chosen on/off switch: SS12D00 slide, 6 mm handle (AliExpress 1005006035950088 drawing)
# =====================================================================
def slide_ss12d00():
    BL, BW, BH, HL = 8.5, 3.5, 3.6, 6.0
    items = [("Body_8.5x3.5", box(BL, BW, BH, 0, 0, -BH).cut(box(3.6, 1.64, 1.0, 0, 0, -1.0)), "metal"),
             ("Handle_6mm", box(1.5, 1.5, HL + 0.9, 1.05, 0, -0.9), "plastic"),
             ("Pins_x3", fuse_all([box(0.5, 0.3, 3.8, 2.5 * i, 0, -BH - 3.8) for i in (-1, 0, 1)]), "metal")]
    export("12b_Power_switch_slide_SS12D00_6mm", items,
           "On/off slide switch SS12D00 (SPDT), 6 mm handle",
           ["Seller drawing: body 8.5 x 3.5, slot 3.6 x 1.64, handle 1.5 wide, pin pitch 2.5. Body height 3.6 and pin length 3.8 scaled from the drawing: MEASURE.",
            "Z = 0 is the body face the handle comes out of; handle drawn at one end of its ~2.1 mm travel.",
            "RATING: SS12D00-type parts are 0.3-0.5 A. The calculated peak is about 1 A, so it controls the booster's En pin, not the full current."],
           dict(handle_top=[1.05, 0, HL]))

# =====================================================================
# 11b + 13c. The power boards actually bought (seller drawings)
# =====================================================================
def tp4056():
    L, W, T = 28.0, 17.2, 1.2            # drawing 28 x 17.2; thickness NOT given: 1.2 assumed, the case accepts 1.0-1.6
    OV = 1.0                             # USB shell past the board edge: 0.6 on the drawing, about 1.3 on the photo
    X_IN, X_OUT = -L / 2 + 1.9, -L / 2 + 24.9                       # pad rows 23 apart
    pads = [(X_IN, -7), (X_IN, 7), (X_OUT, -7), (X_OUT, 7), (X_OUT, -4.46), (X_OUT, 4.46)]
    b = pcb(L, W, T, [(x, y, 1.2) for x, y in pads]).cut(box(1.4, 13.2, T + 2, L / 2 - 0.7, 0, -1))
    items = [("PCB", b, "pcb_blue"), ("USB-C_charge_in", usb_c(-L / 2, 0, T, "-X", overhang=OV), "metal"),
             ("TP4056_SOP8", box(5.0, 6.0, 1.6, -1.5, 0.5, T), "chip"), ("Protection_FET", box(3.0, 6.4, 1.2, 7.0, 3.0, T), "chip"),
             ("Protection_IC", box(3.0, 3.0, 1.2, 7.0, -3.5, T), "chip"), ("LEDs", box(8.0, 1.6, 0.8, -1.0, -7.2, T), "red"),
             ("Solder_tails", fuse_all([cyl(0.9, 1.2, x, y, -1.2) for x, y in pads]), "metal")]
    export("11b_Charger_TP4056_USB-C", items, "TP4056 1 A LiPo charger with battery protection, USB-C (bought)",
           ["28 x 17.2 mm; pad columns 14.0 apart, rows 23 apart, B-/B+ 8.92 apart: not a 2.54 grid, so wire it.",
            "PCB thickness and USB overhang not dimensioned: MEASURE.", "No power path: charge with the device switched off."],
           dict(usb_mouth=[-L / 2 - OV, 0, T + 1.63]))

def boost_tps61023_4pin():
    L, W, T = 17.8, 11.3, 1.6            # drawing 17.8 x 11.3 x 4.4 overall
    items = [("PCB", pcb(L, W, T, [(-L / 2 + 2.6, 2.6, 2.5)], r_corner=1.0), "pcb_black"),
             ("Inductor_1R0", box(4.4, 4.2, 2.8, -0.5, 1.2, T), "chip"), ("Parts", box(6.0, 3.0, 1.2, 0.5, -3.0, T), "beige")]
    a, b = header_male(4, 2.54, L / 2 - 2.54, -3.81, "y", 0, T)
    items += [("Header_plastic_1x4", a, "plastic"), ("Header_pins_1x4_VIN_GND_5V_EN", b, "gold")]
    export("13c_Boost_TPS61023_4pin", items, "TPS61023 5 V boost board, 4 pins on the short edge (bought), header mounted",
           ["17.8 x 11.3 x 4.4 mm (seller drawing). Pins VIN GND 5V EN, 2.54 from the edge as on Adafruit 4654 (same size and labels)."], {})

if True:
    n16r8(); mic(); xiao_kit(); fpc_antennas(); oled(); tact_5x5(); lipo(); slide_ss12d00(); tp4056(); boost_tps61023_4pin()
    print("DONE")
