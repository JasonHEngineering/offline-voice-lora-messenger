# Circuit board (KiCad 10)

> **Not tested.** This board has not been made or tested yet. Testing will not take place until the
> end of January 2027. KiCad's checks find no wiring or clearance errors (two printed labels overlap),
> but that does not prove that it works.

- Open `walkie_talkie/walkie_talkie.kicad_pro`. Gerber files for ordering: `walkie_talkie/production/walkie_talkie.zip`.
- You may use, change and share this design if you credit Jason H (JasonHEngineering): CC BY 4.0. Some symbols and footprints are by others and keep their own licences: see [LICENSE.md](../LICENSE.md).

## Symbols and footprints

Espressif and Seeed files are CC BY-SA 4.0, the mic is based on an MIT file (see `licenses/`). Downloaded 2026-12-26.

| Board | Symbol | Footprint |
|---|---|---|
| ESP32-S3-N16R8 | `ESP32-S3-DevKitC` | `ESP32-S3-N16R8_rows25.4mm` (or `ESP32-S3-DevKitC` if the rows are 22.86 mm apart) |
| XIAO ESP32-S3 + Wio-SX1262, header pins | `XIAO-ESP32-S3_WioSX1262_headers` | `XIAO-ESP32-S3-DIP` |
| XIAO ESP32-S3, soldered flat | `XIAO-ESP32-S3-SMD` | `XIAO-ESP32-S3-SMD` |
| MS3625 I2S mic module | `MS3625_I2S_Mic_Module` | `MS3625_I2S_Mic_Module` |
| TP4056 USB-C charger | `TP4056_USB-C_Protected_Module` | `TP4056_USB-C_Protected_Module` |
| TPS61023 5 V booster | `TPS61023_Boost_5V_4pin` | `TPS61023_Boost_5V_4pin` |
| Talk / discard button | `TactSwitch_5.2x5.2_H5mm` | `TactSwitch_5.2x5.2_H5mm` |
| On/off slide switch | `SlideSwitch_SS12D00_SPDT` | `SlideSwitch_SS12D00_SPDT` |
| Resistors R1-R3 | KiCad `Device:R` | `R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal` (1/4 W) |
| Capacitor C1 | KiCad `Device:C` | `C_Disc_D5.0mm_W2.5mm_P5.00mm` |
| Diodes D1, D2 (1N5817) | KiCad `Device:D_Schottky` | `D_DO-41_SOD81_P10.16mm_Horizontal` |
| OLED | KiCad `Conn_01x04` | `PinHeader_1x04_P2.54mm_Horizontal` (1 GND, 2 VDD, 3 SCK, 4 SDA) |
| Battery | KiCad `Device:Battery_Cell` | `JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical` (pin 1 = +) |
| Spare headers J1, J2 (N16R8) | KiCad `Conn_01x22` | `PinHeader_1x22_P2.54mm_Vertical` (J1 = pins 1-22, J2 = pins 44-23) |
| Spare headers J3, J4 (XIAO) | KiCad `Conn_01x07` | `PinHeader_1x07_P2.54mm_Vertical` (J3 = D0-D6, J4 = 5V, GND, 3V3, D10, D9, D8, D7) |
| Main-to-island headers J5, J6 | KiCad `Conn_01x05` | `PinHeader_1x05_P2.54mm_Vertical` |
| GPS connector J7 (QUESCAN AN251) | KiCad `Conn_01x06` | `JST_PH_B6B-PH-K_1x06_P2.00mm_Vertical` (through-hole, hand soldered) |

The spare headers copy every pin of the boards, in the same order. Do not use N16R8 GPIO35-37 or XIAO D8-D10. Leave J1-J4 empty in the A2 case.

**Island board** (2026-12-27): SW1, SW2, SW3 and J6 sit on a separate board, made in the same PCB file and snapped off by hand. Join J5 and J6 pin 1 to pin 1. Island nets end in `_ISL`, so no track may cross the break line. KiCad's `Panelization` library has mouse-bite tabs.

| J5 / J6 pin | Signal | Main board | Island board |
|---|---|---|---|
| 1 | GND | GND | both buttons, slider pin 3 |
| 2 | TALK | N16R8 GPIO15 | talk button |
| 3 | DISCARD | N16R8 GPIO7 | discard button |
| 4 | EN | booster En | slider pin 2 |
| 5 | SLIDER_ON | battery+ through R1 (1k) | slider pin 1 |

**GPS connector J7** (2026-12-29): on the N16R8, in the AN251's own pin order (1 to 1 ... 6 to 6). Placed on the back of the main board and routed (DRC clean, 2026-12-29). No firmware uses it yet.

| J7 pin | AN251 | N16R8 | Net |
|---|---|---|---|
| 1 | TX | GPIO41 (receives) | GPS_TX |
| 2 | RX | GPIO42 (sends) | GPS_RX |
| 3 | GND | GND | GND |
| 4 | VCC (3.3-5 V) | 3V3 | 3V3_N16R8 |
| 5 | SCL | GPIO2 | GPS_SCL |
| 6 | SDA | GPIO1 | GPS_SDA |

All four signals are on the row beside J7 (pins 44-23), in an order that routes without crossing. GPIO41 and 42 are also JTAG pins: no external JTAG debugger while the GPS is connected.
The I2C bus is separate from the OLED's (XIAO). No pull-up resistors are drawn: check whether the AN251 has them.
J7 is JST-PH (2.0 mm) because JST-SH has no through-hole version. The AN251's own socket is believed to be JST-SH (1.0 mm): MEASURE it. The cable is then SH on the GPS end, PH on the board end, wired 1 to 1. Check it with a meter: a reversed cable swaps power and ground.

Schematic of the whole device: `walkie_talkie/walkie_talkie.kicad_pro` (also as PDF and PNG). The slide switch controls the booster's En pin. The symbols and footprints are in `footprints_and_symbols/`; if you move or rename that folder, correct the paths in `walkie_talkie/fp-lib-table` and `sym-lib-table`.

Sources:
* Espressif: https://github.com/espressif/kicad-libraries (commit d5b68fd)
* Seeed: https://github.com/Seeed-Studio/OPL_Kicad_Library (Seeed Studio XIAO Series Library, commit b0035c5)
* Mic: no MS3625 file exists. Drawn from https://github.com/barafael/inmp441-breakout-kicad (MIT; pin numbers, 14 mm outline, 3 mm sound hole, rows 7.62 mm), pin order cross-checked with https://github.com/Carenuity/C3-Mini-Sensor-MS3625-Microphone-Plug-n-Play (rows about 7.0 mm, measured from its picture).
* TP4056: drawn from the seller drawing (14 x 23 mm pads, B+/B- 8.92 apart); same pad positions and polarity as https://github.com/siliwho/TP4056_module.
* TPS61023: drawn from Adafruit's 4654 board layout, https://github.com/adafruit/Adafruit-TPS61023-PCB (same size, labels and pin order as the bought board).
* Button and slide switch: symbols are KiCad's own SW_Push and SW_SPDT (CC BY-SA 4.0 with the KiCad library exception); footprints drawn from the seller drawings (AliExpress 1005010272405994 and 1005006035950088).

Changes from the originals:
* `ESP32-S3-N16R8_rows25.4mm`: Espressif's DevKitC footprint with the rows moved from 22.86 to 25.4 mm, holes 0.8 -> 1.0, pads 1.2 -> 1.7 wide.
* `XIAO-ESP32-S3-DIP`: holes 0.889 -> 1.0, pads 1.524 -> 1.7; broken 3D model links removed.
* `XIAO-ESP32-S3_WioSX1262_headers`: Seeed's SMD symbol reduced to the 14 header pins.
* Footprint links in the symbols point to the library name `Meshstatic`.
* `ESP32-S3-DevKitC` footprint: unchanged (0.8 mm holes, tight for square header pins).
* `MS3625_I2S_Mic_Module`: slotted holes (1.4 x 1.0) fit rows 7.0 to 7.62 mm apart. MEASURE the module and check its pin labels before ordering.

TP4056: never join B- and OUT-; the protection sits between them. Use OUT- as the circuit ground.

Do not use: XIAO D8, D9, D10 (used by the Wio); N16R8 GPIO35, 36, 37 (used by the module's PSRAM).
