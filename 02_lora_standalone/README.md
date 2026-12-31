# 02: LoRa and OLED on their own

Sends text from one LoRa board to another and shows it on small OLED screens. This checks
the radio, the antennas and the displays. No speech board is needed.

There are two tests. Do them in order:

| | Test A: `LoRa_P2P_Test` | Test B: `xiao_stt_walkie_lora` |
|---|---|---|
| **Question it answers** | Does the radio link work, and how far does it reach? | Can I send real messages both ways? |
| **Direction** | One way: one board sends, the other receives | Both boards send and receive |
| **What it sends** | A numbered packet every 10 s, by itself | Text you type, or speech if an N16R8 is connected |
| **What the OLED shows** | Signal strength and quality, packets received and lost | `Me:` and `Them:` messages |
| **Setup** | Change one line, so each board has its own role | Same sketch on both, nothing to edit |
| **Best for** | New boards and range tests | Checking messaging before adding speech |

If A works but B does not, the hardware is fine: look at the sketch or its settings. Both
boards must run the same test, because A and B cannot talk to each other.

## Before you start

**Finish [package 01](../01_stt_standalone/README.md) first.** Your ESP32-S3-N16R8 boards should
already have the program and the **speech model** on them, and show your speech as text on the
serial monitor. You need this for the complete system in package 03.

Put those boards aside for now. The two tests on this page use **only the XIAO boards**, so if
you just want to try LoRa, you can start here without package 01.

These steps are for **Windows**. They use the **Arduino IDE**, not the ESP-IDF tools from
package 01.

**Steps:** [1 Parts](#step-1-parts) ·
[2 Antenna and wiring](#step-2-antenna-and-wiring-both-boards) ·
[3 Get this project](#step-3-get-this-project) ·
[4 Arduino IDE](#step-4-install-the-arduino-ide-board-support-and-libraries-once-per-pc) ·
[5 Board settings](#step-5-connect-a-board-and-choose-the-settings) ·
[6 Test A](#step-6-test-a-one-way) ·
[7 Test B](#step-7-test-b-two-way)

> **Before you transmit:** the radio is set for **Singapore** (923.2 MHz, up to 100 mW
> e.r.p., 1 % duty cycle). Elsewhere, check your local rules first. Details:
> [RADIO_SETTINGS.md](RADIO_SETTINGS.md).

---

## Step 1: Parts

Two of each:

- **Seeed XIAO ESP32-S3 + Wio-SX1262 kit** (two small boards that plug together)
- **LoRa antenna** for 915-925 MHz
- **0.96" SSD1306 OLED**, 128x64, I2C, 4 pins
- 4 jumper wires, and a USB-C cable that carries **data** (some only charge)

## Step 2: Antenna and wiring (both boards)

Do this with the boards unplugged.

1. **Plug the Wio-SX1262 onto the XIAO** if it isn't already. Press until it is fully seated.
   It needs no wires.
2. **Connect the LoRa antenna to the connector on the Wio-SX1262 board.** This is a small
   push-on connector (U.FL / IPEX): line it up and press straight down until it clicks.
   The kit's Wi-Fi antenna is not needed.

   > **Never power the board without the LoRa antenna.** Transmitting without one can
   > damage the radio.

3. **Wire the OLED.** The pin order differs between OLED modules, so go by the printed names:

   | OLED | XIAO |
   |---|---|
   | VCC (or VDD) | 3V3 |
   | GND | GND |
   | SDA | D4 |
   | SCL (or SCK) | D5 |

Leave D8, D9 and D10 free: the radio uses them.

## Step 3: Get this project

Skip this if you did it for package 01. On the GitHub page, choose **Code > Download ZIP**
and unzip it, or use `git clone`. These steps assume it is here:

```
C:\esp\offline-voice-lora-messenger
```

Keep each `.ino` file inside its own folder. The folder and the file must have the same name.

## Step 4: Install the Arduino IDE, board support and libraries (once per PC)

1. Install **Arduino IDE 2** from <https://www.arduino.cc/en/software>.
2. Open **File > Preferences**. In **Additional boards manager URLs**, paste:

   ```
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```

3. Open **Tools > Board > Boards Manager**, search for `esp32`, and install
   **esp32 by Espressif Systems**. Tested with 3.3.13. The download is large.
4. Open **Tools > Manage Libraries** and install:

   | Library | By | Version |
   |---|---|---|
   | **RadioLib** | Jan Gromes | **8.x** (tested with 8.0.0; 7.x does not work) |
   | **Adafruit SSD1306** | Adafruit | tested with 2.5.17 |

   When asked, choose **Install all**, so that Adafruit GFX and BusIO are added too.

## Step 5: Connect a board and choose the settings

1. Plug in **one** board by USB-C.
2. Choose **Tools > Board > esp32 > XIAO_ESP32S3** (not *XIAO_ESP32S3_Plus*).
3. Choose **Tools > Port**. Not sure which one it is? Unplug the board and see which entry
   disappears.
4. Check the **Tools** menu. The first two matter most; the others are normally right already.

   | Setting | Value |
   |---|---|
   | **USB CDC On Boot** | **Enabled** (otherwise the Serial Monitor stays empty) |
   | **Erase All Flash Before Sketch Upload** | **Enabled for the first upload to a new kit**, then **Disabled** |
   | USB Mode | Hardware CDC and JTAG |
   | Upload Mode | UART0 / Hardware CDC |
   | CPU Frequency | 240MHz (WiFi) |
   | Flash Mode | QIO 80MHz |
   | Flash Size | 8MB (64Mb) |
   | Partition Scheme | Default with spiffs (3MB APP/1.5MB SPIFFS) |
   | PSRAM | Disabled |
   | Upload Speed | 921600 |
   | Core Debug Level | None |

New kits come with **Meshtastic** firmware, which this replaces. You can put it back later
from <https://flasher.meshtastic.org> (region `SG_923` in Singapore).

## Step 6: Test A, one way

Both boards get the same sketch with **one line changed**: one sends, one receives.

1. Open `02_lora_standalone\LoRa_P2P_Test\LoRa_P2P_Test.ino`.
2. **Board 1, the sender.** Check that this line near the top says `ROLE_TX`:

   ```cpp
   #define NODE_ROLE ROLE_TX
   ```

   Click **Upload** (the arrow). The first build can take 10 minutes or more, because
   RadioLib is large. Later ones are much faster.
3. Unplug board 1 and plug in board 2. Choose its port again under **Tools > Port**.
4. **Board 2, the receiver.** Change the line, then click **Upload**:

   ```cpp
   #define NODE_ROLE ROLE_RX
   ```

5. Power both boards, at least 30 cm apart. One can run from a phone charger.

**It works when** the receiver's OLED changes every 10 seconds:

| Sender's OLED | Receiver's OLED |
|---|---|
| `TX  923.2MHz` | `RX  923.2MHz` |
| `SG#5 up=42s` | `SG#5 up=42s` |
| `Airtime 41 ms` | `RSSI -38.5 dBm` |
| `Pwr 19 dBm` | `SNR  9.8 dB` |
| `Next in 10 s` | `Rx 5  Lost 0` |

The Serial Monitor (**Tools > Serial Monitor**, **115200 baud**) shows the same:

```
[RX] "SG#5 up=42s"  RSSI -38.5 dBm  SNR 9.8 dB  rx=5 lost=0
```

RSSI is the signal strength; closer to 0 is stronger. Two boards on one desk usually read
about -20 to -60 dBm. Now carry the receiver away and watch `RSSI` drop and `Lost` go up. That is
your range test.

**Upload will not start?** Hold **BOOT**, tap **RESET**, release **BOOT**, then click
**Upload** again. If that fails, hold **BOOT** while plugging in the USB cable.

## Step 7: Test B, two way

Both boards get exactly the same sketch, with nothing to edit.

1. Open `02_lora_standalone\xiao_stt_walkie_lora\xiao_stt_walkie_lora.ino`.
2. Upload it to **both** boards, one after the other. Choose the right port each time.
   A warning about RadioLib and USB CDC is harmless.
3. Each OLED now shows `Walkie node` and a short ID, which comes from the chip. `No STT yet`
   at the top is normal: it means no speech board is connected.
4. Open the Serial Monitor for one board. Set **115200 baud** and the line ending to
   **New Line**.
5. Type `hello` and press Enter.

**It works when** your board shows `Me:` with your text, and the other shows `Them`, the
sender's ID, the signal strength and the text.

Then try the other direction. If you send a second message straight away, the board shows
`W8s` or similar: it is waiting before it may send again, to stay within the 1 % rule. The
message goes out when the wait ends.

**Next:** [package 03](../03_desktop_system/README.md) adds speech. This sketch's own
[README](xiao_stt_walkie_lora/README.md) has more detail.

---

## Troubleshooting

| Problem | What to do |
|---|---|
| `This sketch needs RadioLib 8.x` | Update RadioLib in the Library Manager |
| `XIAO_ESP32S3` is not in the board list | Repeat step 4, parts 2 and 3 |
| No COM port appears | Try another cable. Hold **BOOT** while plugging in |
| Serial Monitor is empty | Set *USB CDC On Boot* to **Enabled**, upload again, press RESET |
| OLED stays blank | Check that SDA and SCL are not swapped and VCC is on 3V3. Then try `OLED_ADDR 0x3D` in the sketch |
| OLED shows `ERROR radio.begin code -2`, or `noRF` | The Wio-SX1262 is not fully seated on the XIAO |
| `radio.begin` with code `-706` or `-707` | The radio is there but does not respond properly. Unplug the board, reseat the Wio-SX1262, and use the sketch unchanged |
| Receiver stays on `Waiting for packets` | Check that one board is `ROLE_TX` and the other `ROLE_RX`, that both antennas are on, and that the boards are more than 30 cm apart |
| Test B: nothing arrives | Both boards must run test B. Tests A and B do not understand each other |
| Typing does nothing | Set the Serial Monitor line ending to **New Line** |

## Good to know

- Messages in these two tests are **not encrypted**. Package 03 adds encryption.
- Set `ANTENNA_GAIN_DBI` in the sketch to your antenna's gain. The sketch then lowers the
  power to stay within the limit ([how](RADIO_SETTINGS.md#power-calculation)).
- The kit's flat antenna is meant for testing. Seeed recommends a better one for real range.
