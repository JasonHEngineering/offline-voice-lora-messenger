# Licence for the box build

You may use, change, share and sell these designs, **as long as you credit me**.

| What | Licence |
|---|---|
| **Case and circuit board design:** the CAD models, print files, schematic, board layout, Gerber files, pictures, parts list and documents in [A2_case](A2_case) and [kicad](kicad) | [Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/) (CC BY 4.0), copyright 2026 Jason H (JasonHEngineering) |
| **Code:** the Python scripts and web page code in `A2_case`, and the program in [n16r8_whistle_walkie](n16r8_whistle_walkie) | [Apache License 2.0](../LICENSE), see [NOTICE.md](../NOTICE.md) |
| **Parts made by others**, listed below | their own licences |

## How to credit

Keep this line, with the links, wherever you share the design or something based on it:

> Based on [Offline voice LoRa messenger](https://github.com/JasonHEngineering/offline-voice-lora-messenger)
> by Jason H (JasonHEngineering), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

Say so if you changed something.

## Not tested, no warranty

**The case, the circuit board and the parts have not been built or tested yet.** Testing will not
take place until the end of January 2027. The designs may contain mistakes, and they include a
lithium battery and its charger. They are shared as they are, without any warranty. Check everything
yourself before you order, solder or charge anything.

## Parts made by others

These keep their own licences, also where they are copied inside the schematic, the board file or a
3D model. My licence does not replace them.

| Part | From | Licence |
|---|---|---|
| ESP32-S3 dev board symbol and footprints (`ESP32-S3-DevKitC`, `ESP32-S3-N16R8_rows25.4mm`: rows moved, holes and pads changed) | [Espressif](https://github.com/espressif/kicad-libraries) | [CC BY-SA 4.0, with an exception for designs made with them](kicad/licenses/Espressif_LICENSE.md) |
| XIAO ESP32-S3 symbols and footprints (`XIAO-ESP32-S3-*`: holes and pads changed, symbol reduced to the header pins) | [Seeed Studio](https://github.com/Seeed-Studio/OPL_Kicad_Library) | [CC BY-SA 4.0](kicad/licenses/Seeed_LICENSE.txt) |
| Microphone footprint (`MS3625_I2S_Mic_Module`: redrawn) | [Rafael Bachmann](https://github.com/barafael/inmp441-breakout-kicad) | [MIT](kicad/licenses/inmp441-breakout-kicad_LICENSE.txt) |
| Other symbols, footprints and some 3D models (connectors, resistors, ESP32 module) | [KiCad libraries](https://www.kicad.org/libraries/license/) | CC BY-SA 4.0, with an exception for designs made with them |
| 3D viewer inside `A2_parts_checklist.html` | [three.js](https://threejs.org/) | MIT |

CC BY-SA also asks you to credit the maker, and to share changed versions of *that part* under the
same licence.
