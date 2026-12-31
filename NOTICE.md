# Credits and licences

Copyright 2026 Jason H (JasonHEngineering) for the parts written for this project. You may use them
if you keep this credit. Code is under the Apache License 2.0 ([LICENSE](LICENSE)). The case and
circuit board designs in `04_box_build` are under CC BY 4.0
([04_box_build/LICENSE.md](04_box_build/LICENSE.md)).

The speech recognition in this repository is based on
[whistle-esp32](https://github.com/andrisgauracs/whistle-esp32) by Andris
Gauracs and contributors (commit `383e008`), Apache License 2.0. The Whistle model and its weights are by
[Cactus Compute](https://github.com/cactus-compute/needle), Apache 2.0. The
original weights are not stored here; a trimmed copy is (see below). See
[LICENSE](LICENSE).

| Folder | Origin | Changes |
|---|---|---|
| `shared/engine`, `shared/tools` | whistle-esp32 | none |
| `shared/components/needle` | whistle-esp32 | path to the engine |
| `01_stt_standalone/whistle_demo` | whistle-esp32 `esp32/whistle_demo` | see `LOCAL CHANGES` at the top of `main/main.c`: pins, BOOT button, English only, high-pass filter, UART text link, UART console |
| `04_box_build/n16r8_whistle_walkie` | derived from the app above | adds draft / send / re-record / discard, two push buttons and the link wiring setting |
| `02_lora_standalone`, `03_desktop_system/xiao_stt_walkie_v6` | written for this project | |
| `04_box_build/A2_case`, `04_box_build/kicad` | designed for this project, with some symbols, footprints and 3D models by others | see [04_box_build/LICENSE.md](04_box_build/LICENSE.md) |

## Model trimming

The model is trimmed with `whistle_strip.py` from
[whistle-esp32](https://github.com/andrisgauracs/whistle-esp32) by Andris Gauracs. It
relies on the laddered decoder of the Whistle model by
[Cactus Compute](https://github.com/cactus-compute/needle), which was trained to run at
reduced depth.

Both trimming scripts in `shared/tools` are used unchanged.

`shared/model/backup/whistle_d4.cact` is a **modified copy** of Cactus Compute's
`whistle.cact` ([source](https://huggingface.co/Cactus-Compute/whistle), Apache 2.0,
downloaded December 2026). The change: reduced from the full decoder to 4 layers with the script
above. It is included so that this project keeps working if the original changes or is
no longer available.

## Libraries and pin mapping

Arduino libraries (installed separately): RadioLib, Adafruit SSD1306, Adafruit
GFX, Adafruit BusIO. LoRa pin mapping taken from Meshtastic's
`seeed_xiao_s3` board definition.
