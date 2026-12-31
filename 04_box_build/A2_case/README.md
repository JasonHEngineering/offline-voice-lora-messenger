# Meshstatic walkie-talkie: case A2

3D-printed case for a handheld LoRa speech-to-text walkie-talkie: ESP32-S3-N16R8, XIAO ESP32-S3 with Wio-SX1262 radio, 0.96 inch OLED, MS3625 microphone and a 2000 mAh LiPo, on a custom circuit board. The battery lies behind the main board. Build two for a pair.

**77 x 107.5 x 42 mm**, two shells and a strip of nine keys (two per device).

<img src="preview/A2_closed.png" width="400" alt="Closed case, drawn see-through"> <img src="preview/A2_pulled_apart.png" width="400" alt="Case pulled apart: front shell, boards, battery, rear shell">

> **Not tested, and not ready to print yet.** Nothing has been printed, built or test-fitted. Testing will not take place until the end of January 2027. The model also has one known error: the Wio-SX1262 plugs onto the **top** of the XIAO, but is drawn underneath. There is 8.5 mm from the XIAO's underside to the front wall. Measure the stack with its antenna plug on (aim for 8.0 mm or less) and the LoRa cable (about 40 mm plus slack is needed) first.

## Contents
| Path | What it is |
|---|---|
| `A2_parts_checklist.html` | Parts list with the 3D model. Download it and double-click; GitHub does not show it |
| `print/` | Files to order or print, STL and STEP |
| `step/`, `fcstd/` | Whole assembly, for any CAD program and for FreeCAD |
| `source/` | Circuit board exported from KiCad, and a GPS placeholder |
| `components/` | Models of the modules, and the script that makes them |
| `build_case.py` | Builds `print/`, `step/`, `fcstd/` and the 3D model |

## Printing
- Resin (SLA), a tough type such as JLC3DP CBY. Not for outdoor use, heat or UV without paint. Use non-metallic paint: metal weakens the antennas.
- For nylon (SLS/MJF), rebuild with `MATERIAL=nylon`: 2.1 mm screw holes instead of 2.3, slightly thinner posts.
- Snip the keys off the strip and sand the tabs flush.

## Screws per device
Self-tapping for plastic, pan head, heads up to 5 mm wide. Tighten slowly by hand.

| Qty | Screw | Where |
|---|---|---|
| 4 | 2.5 x 25 mm | From the back, through the main board's corner holes into the front shell |
| 1 | 2.5 x 6 mm | Main board to the rear shell, from the front. Only about 3.2 mm of grip |
| 2 | 2.5 x 6 mm | Button board. Not 8 mm: it hits the bottom of the hole |

## Assembly notes
- Put the keys and the button board into the empty rear shell first. Its two screws go in sideways, so use a stubby screwdriver.
- Solder pins to the XIAO only. A header through both XIAO boards shorts the radio's control lines.
- Check the battery plug's polarity with a meter: plus goes to pin 1 of BT1. Some batteries are wired the other way round.
- Fill the 5 mm gap between battery and pin ends with soft foam. Trim J5's solder tails flush: the button board is 0.3 mm away.
- Trim the charger and booster pins to 1.5 mm below the board.
- Keep metal away from the LoRa antenna on the inside of the top wall. Connect it before powering the radio.

## Rebuilding
Needs [FreeCAD 1.1](https://www.freecad.org/). `freecadcmd` and `python` below are the ones in FreeCAD's `bin` folder; that Python already has numpy.

```
freecadcmd build_case.py
python build_checklist.py
python check_overhangs.py
python check_walls.py A2_resin_rear_shell
```

- `build_case.py` takes about two minutes and must report `clashes 0`, `CLOSING CHECK: clear` and `DONE`.
- `build_checklist.py` needs internet. Edit the list itself in `viewer/parts_checklist.html`.
- The KiCad project is in [../kicad](../kicad/README.md). If the circuit board changes, export a new STEP into `source/` and update `STEP_IN`.
- `components/build_components.py` is only needed after changing a module's size. It takes some models from KiCad 10: set `KICAD10_3DMODEL_DIR` if KiCad is not in `C:/Program Files`.

## Licence and credits
- You may use, change and share this design if you credit Jason H (JasonHEngineering): CC BY 4.0. The scripts are Apache 2.0. Details and the credit line: [LICENSE.md](../LICENSE.md).
- Some module and connector models come from the [KiCad libraries](https://www.kicad.org/libraries/license/) (CC BY-SA 4.0 with an exception for designs that use them).
- The parts list includes [three.js](https://threejs.org/) (MIT).
