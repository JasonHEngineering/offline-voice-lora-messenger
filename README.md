# Offline voice LoRa messenger

Two identical nodes that work like a walkie-talkie, but deliver text instead of
audio. Hold a button and speak; the ESP32-S3 transcribes your speech on the chip.
The text goes to the other node over encrypted LoRa, with a delivery
confirmation, and appears on its OLED. No Wi-Fi, internet or phone.

```
[I2S mic] -> [ESP32-S3-N16R8: speech to text] -> UART -> [XIAO ESP32-S3 + SX1262 + OLED] ~~LoRa~~ other node
```

## Packages

| Folder | What it checks | You need |
|---|---|---|
| [01_stt_standalone](01_stt_standalone/README.md) | Speech to text, printed on serial | 1x N16R8, 1x mic |
| [02_lora_standalone](02_lora_standalone/README.md) | LoRa sender and receiver, shown on OLEDs | 2x XIAO ESP32-S3 + Wio-SX1262 kit, 2x OLED |
| [03_desktop_system](03_desktop_system/README.md) | Both combined, jumper-wired, USB-powered | 2x all of the above |
| [04_box_build](04_box_build/README.md) | **Work in progress:** circuit board, 3D-printed case, battery, and push buttons to check text before sending | **not tested** until the end of January 2027 |

`shared/` holds the speech engine, the model tools and the [model setup](shared/model/README.md)
used by 01, 03 and 04. Keep the folder structure: the apps refer to `shared/`.

**New here?** Start with [01_stt_standalone](01_stt_standalone/README.md). It walks through
everything from installing the tools to the first transcript.

## Parts for one node

- ESP32-S3 dev board, **N16R8** version
- MS3625 or INMP441 I2S microphone
- Seeed XIAO ESP32-S3 + Wio-SX1262 kit, with LoRa antenna
- 0.96" SSD1306 OLED, 128x64, I2C

## Software used

ESP-IDF v6.1 (N16R8); Arduino with esp32 core 3.3.13, RadioLib 8.0.0, Adafruit
SSD1306 2.5.17 (XIAO).

## Before you transmit

The radio is set for Singapore: 923.2 MHz, up to 100 mW e.r.p., 1 % duty cycle.
Check the rules where you live, and set `ANTENNA_GAIN_DBI` to match your antenna.

## Limits

- English only; about 3 times the speech length to transcribe.
- One shared encryption key per group. Text is encrypted in packages 03 and 04 only.
- In package 03, text is sent without a chance to check it. Package 04 adds that.
- After a message, the duty-cycle rule makes the node wait (about 11 s for 30 characters).

## Licence

You may use, change and share this project, as long as you credit Jason H (JasonHEngineering) with a
link to this repository. Code: [Apache 2.0](LICENSE). Case and circuit board designs:
[CC BY 4.0](04_box_build/LICENSE.md). Parts made by others keep their own licences.

## Credits

Speech recognition is built on [whistle-esp32](https://github.com/andrisgauracs/whistle-esp32)
and the Whistle model by [Cactus Compute](https://github.com/cactus-compute/needle),
both Apache 2.0. Details and changes: [NOTICE.md](NOTICE.md).
