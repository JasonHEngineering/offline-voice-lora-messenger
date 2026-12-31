# Two-way text test (`xiao_stt_walkie_lora`)

**Step-by-step instructions are in [package 02, step 7](../README.md#step-7-test-b-two-way).**
This page is the reference: what the screen shows, the radio settings and the wiring,
including how to add a speech board.

```
 node A                                                           node B
 [N16R8 Whistle] --UART--> [XIAO+SX1262+OLED] ~~LoRa 923.2 MHz~~ [XIAO+SX1262+OLED] <--UART-- [N16R8 Whistle]
```

The N16R8 speech boards are optional. Both XIAOs run this same sketch. Each takes a node ID
from its chip (shown on the OLED, e.g. `a3f1`), so there is nothing to edit.

## What it does

| Event | OLED | LoRa |
|---|---|---|
| You speak on your STT board | `Me:` + your text | sent to the other node |
| The other node's text arrives | `Them a3f1 -48dBm` + their text | - |
| You type a line in the Serial Monitor (115200) | `Me:` + the text | sent (radio test without speaking) |

Status bar: left = STT state (Ready / * Recording / Transcribe 4s / Nothing
heard / STT link lost), right = radio (`TX..`, `Sent`, `W6s` = waiting for the
1 % airtime rule, `noRF` = radio failed to start, otherwise the node ID).

## Radio (unchanged from LoRa_P2P_Test, Singapore)

923.2 MHz, BW 125 kHz, SF7, CR 4/5, sync word 0x12, 19 dBm conducted for a
3 dBi antenna (set `ANTENNA_GAIN_DBI` to yours). The 1 % duty cycle is enforced:
after each packet the node waits 99x its airtime before the next one; messages
spoken in the meantime wait in a queue (8 packets).

| Text length | Airtime (SF7) | Wait before next send |
|---|---|---|
| 30 characters | ~82 ms | ~8 s |
| 100 characters | ~185 ms | ~18 s |

Whistle needs 5-9 s per sentence, so short messages rarely wait.

## Packet format

`[W][T][version 1][type 1][node ID, 2 B][message no., 2 B][part][parts][UTF-8 text]`

Text longer than 245 bytes is split into up to 4 packets. Repeated packets are
ignored; a lost middle part shows the message incomplete. Packets from other
LoRa devices on the same channel are ignored (wrong header).

## Complete wiring (one node; build two identical nodes)

```
                 MS3625 mic                                  0.96" SSD1306 OLED (I2C)
             VDD GND L/R SCK WS SD                              VCC  GND  SDA  SCL
              |   |   |   |   |  |                               |    |    |    |
              |   |   |   |   |  |                               |    |    |    |
   +----------+---+---+---+---+--+---------+      +-------------+----+----+----+---------+
   |         3V3 GND GND GP5 GP4 GP6       |      |            3V3  GND  D4   D5         |
   |                                       |      |                                      |
   |        ESP32-S3-N16R8 dev board       |      |     XIAO ESP32-S3                    |
   |        (Whistle STT firmware)         |      |     (xiao_stt_walkie_lora sketch)    |
   |                                       |      |                                      |
   |   BOOT button = push-to-talk          |      |     Wio-SX1262 on the B2B connector  |
   |                                       |      |     + LoRa antenna (U.FL)            |
   |   GPIO17 (TX) ------------------------------------> D7 / GPIO44 (RX)                 |
   |   GPIO18 (RX) <------------------------------------ D6 / GPIO43 (TX)                 |
   |   GND --------------------------------------------- GND                              |
   |   5V  <···················(optional)··············· 5V                               |
   |                                       |      |                                      |
   |   USB-C "COM" (CH343): flashing/monitor|     |     USB-C: power + flashing          |
   +---------------------------------------+      +--------------------------------------+
```

### 1. Microphone -> ESP32-S3-N16R8

| MS3625 pin | N16R8 pin | Notes |
|---|---|---|
| VDD | 3V3 | **not 5V** |
| GND | GND | |
| L/R | GND | mic outputs on the left I2S slot |
| SCK | GPIO 5 | I2S bit clock |
| WS | GPIO 4 | I2S word select |
| SD | GPIO 6 | I2S data |

Keep these wires short (< 15 cm). The mic's sound hole is on the side opposite the
mic chip: point it at the speaker and keep it uncovered.

### 2. ESP32-S3-N16R8 -> XIAO ESP32-S3 (text link, UART 115200 8N1)

| N16R8 pin | XIAO pin | Signal |
|---|---|---|
| GPIO 17 | **D7** (GPIO 44) | N16R8 TX -> XIAO RX: transcripts and status |
| GPIO 18 | **D6** (GPIO 43) | XIAO TX -> N16R8 RX: PING link check |
| GND | GND | **always required** |
| 5V | 5V | *optional*: the XIAO's USB powers the N16R8 (see Power) |

TX always goes to RX. Both boards use 3.3 V logic: connect directly.

### 3. OLED -> XIAO ESP32-S3

| OLED pin | XIAO pin |
|---|---|
| VCC | **3V3** |
| GND | GND |
| SDA | **D4** (GPIO 5) |
| SCL | **D5** (GPIO 6) |

I2C address 0x3C (change `OLED_ADDR` to 0x3D if the screen stays blank). On
yellow/blue OLEDs the top rows are yellow: that is the status bar.

### 4. Wio-SX1262 -> XIAO ESP32-S3

Plugs onto the XIAO's B2B connector, no wires. **Press on the LoRa antenna (U.FL)
before powering the XIAO**: transmitting without an antenna can damage the
SX1262. The radio uses GPIO 7/8/9 (D8/D9/D10) and GPIO 38-42 internally.

### Pins in use (keep the rest free if you add parts)

| Board | Used | Do not use for anything else |
|---|---|---|
| N16R8 | 0 (BOOT = talk button), 4/5/6 (mic), 17/18 (link), 48 (onboard RGB LED) | 19/20 (USB), 26-37 (flash + octal PSRAM) |
| XIAO | D4/D5 (OLED), D6/D7 (link) | D8/D9/D10 and GPIO 38-42 (LoRa) |

### Power

| Option | How | When |
|---|---|---|
| **Each board on its own USB** | USB-C to each board, 5V wire **not** connected | simplest; always while flashing the N16R8 |
| **One USB for both** | USB-C to the XIAO only, plus the XIAO 5V -> N16R8 5V wire | normal use |

With one USB for both: **remove the 5V wire whenever the N16R8's own USB cable is
plugged in** (two 5 V supplies joined can push current back into a USB port). For a
permanent build, put a Schottky diode (1N5817 / SS14) in that wire: anode at the
XIAO 5V, striped end (cathode) at the N16R8 5V. Then both USB cables can be
connected at the same time. GND and the link wires can always stay connected.

Worst-case current for one node is about 500 mA (Whistle transcribing + LoRa
transmitting + OLED), fine for a phone charger or power bank; a PC USB 2.0 port is
at its limit. On a LiPo at the XIAO's battery pads the XIAO's 5V pin is **not**
powered, so the N16R8 would need its own supply (a 5 V boost converter).

### N16R8 firmware reminder

[`01_stt_standalone/whistle_demo`](../../01_stt_standalone/README.md) (Whistle, English, BOOT =
push-to-talk, link on GPIO17/18). Message format: `LINK.md` there.

## Arduino settings

See [package 02, steps 4 and 5](../README.md#step-4-install-the-arduino-ide-board-support-and-libraries-once-per-pc).
The compiler prints a RadioLib
warning about USB CDC debug output: harmless here (RadioLib debug output is off).

## Test order

1. Both XIAOs with this sketch, no STT boards needed: type a line in one
   Serial Monitor -> the other OLED shows `Them ...`.
2. Connect one STT board: speak -> `Me:` on that OLED, `Them:` on the other.
3. Both STT boards: talk back and forth.

## What package 03 adds

Delivery confirmation and retry, message history, a new-message alert, and
encryption: see [package 03](../../03_desktop_system/README.md).
