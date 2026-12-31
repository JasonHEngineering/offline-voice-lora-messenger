# Radio settings and Singapore rules

Background for all the LoRa sketches in this project. You don't need it to follow the
steps, but **check your local rules before transmitting outside Singapore**.

The rules come from the **IMDA TS SRD, Issue 1 Revision 3 (Sep 2023), Table 1**. In that
revision the old 920–925 MHz band was widened to **917–925 MHz**. Footnote 4 says the LPWAN
rows cover "Sigfox, LoRa etc.".

| Row | Band | Max power | Conditions | Applies to |
|-----|------|-----------|------------|------------|
| 30a | 917–925 MHz | 500 mW e.r.p. | ≤ 400 kHz bandwidth, transmit only as long as needed | RFID only |
| 30b | 917–925 MHz | 500 mW e.r.p. | duty cycle ≤ 10 %, mitigation techniques | LPWAN **gateways / access points** |
| **30c** | **917–925 MHz** | **100 mW e.r.p.** | **duty cycle ≤ 1 %**, mitigation techniques | **LPWAN end devices ← your two boards** |
| 29 | 866–869 MHz | 500 mW e.r.p. | under review "with the intent to refarm" | don't use |

The sketch uses these settings:

| Setting | Value | Why |
|---|---|---|
| Frequency | **923.2 MHz** | Inside 917–925 MHz. It is the first AS923 channel, the same plan LoRaWAN/TTN uses in Singapore. Change `LORA_FREQ_HZ` to `923400000UL` (923.4 MHz) or similar, on both boards, for a second channel. The sketch refuses to start if the channel falls outside 917–925 MHz. |
| Bandwidth | 125 kHz | Standard LoRa channel |
| SF / CR | SF7, 4/5 | Short airtime for quick bench tests. Raise to SF9–SF12 for range tests. |
| Sync word | 0x12 (private) | Keeps your packets separate from LoRaWAN traffic (0x34) |
| **TX power** | **19 dBm conducted** (from a 3 dBi antenna) | See the calculation below |
| **Duty cycle** | **≤ 1 %, enforced in code** | The sketch measures airtime and waits at least 99× that before the next send |

### Power calculation

The limit is **100 mW e.r.p. = 20 dBm e.r.p.** e.r.p. is measured against a dipole, so
e.i.r.p. = e.r.p. + 2.15 dB = **22.15 dBm e.i.r.p.**

```
max conducted power = 22.15 dBm − antenna gain (dBi) + cable loss (dB)
```

| Antenna gain | Max conducted setting |
|---|---|
| 2 dBi | 20 dBm |
| 3 dBi (sketch default) | 19 dBm |
| 5 dBi | 17 dBm |

Set `ANTENNA_GAIN_DBI` in the sketch to your antenna's gain. The code works out the power and
rounds **down**. The SX1262 can output up to 22 dBm, so **do not simply set 22 dBm**: with a
2–3 dBi antenna that is about 150–200 mW e.r.p., which is over the limit.

### Duty cycle (1 %)

Approximate airtime for the ~18-byte test packet at BW 125 kHz:

| SF | Airtime | Minimum gap at 1 % |
|---|---|---|
| 7 | ~52 ms | ~5 s |
| 9 | ~185 ms | ~18 s |
| 12 | ~1.3 s | ~130 s |

If `TX_INTERVAL_MS` is shorter than the minimum gap, the sketch lengthens the interval
automatically. The serial log prints the airtime and the actual gap used.

### If you later run Meshtastic on these kits

The kits ship with Meshtastic firmware. If you go back to it, set the region to **`SG_923`**.
Flashing this test sketch **replaces** Meshtastic; you can reflash it later from
flasher.meshtastic.org.

## Radio pins

Radio pins used by the sketch (from the Meshtastic `seeed_xiao_s3` board definition):

| SX1262 | ESP32-S3 GPIO |
|---|---|
| NSS / CS | 41 |
| DIO1 (IRQ) | 39 |
| BUSY | 40 |
| RESET | 42 |
| RXEN (RF switch) | 38 |
| SCK / MISO / MOSI | 7 / 8 / 9 |
| TCXO | 1.8 V via DIO3; DIO2 drives the RF switch |

## Sources

* IMDA TS SRD Issue 1 Rev 3 (Sep 2023), Table 1 rows 29–30d and footnotes 3–4:
  [imda.gov.sg — imdatssrd.pdf](https://www.imda.gov.sg/-/media/imda/files/regulation-licensing-and-consultations/ict-standards/telecommunication-standards/radio-comms/imdatssrd.pdf)
* Seeed wiki, XIAO ESP32S3 & Wio-SX1262 Kit (862–930 MHz SX1262, B2B connector):
  [wiki.seeedstudio.com](https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/)
* Pin mapping — Meshtastic `variants/esp32s3/seeed_xiao_s3/variant.h`:
  [github.com/meshtastic/firmware](https://github.com/meshtastic/firmware/blob/master/variants/esp32s3/seeed_xiao_s3/variant.h)
* OLED module listing (SSD1306, I2C, 128×64, 3.3–5 V):
  [AliExpress item 1005006700828250](https://www.aliexpress.com/item/1005006700828250.html)

*This is engineering guidance, not legal advice. Check the current IMDA TS SRD before deploying.*
