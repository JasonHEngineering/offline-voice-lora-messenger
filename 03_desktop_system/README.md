# 03: Desktop system (speech + LoRa + OLED)

The two sub-systems joined: speak into one node, and the text is sent to the other node,
encrypted. This is the version wired with jumpers and powered over USB, without the adaptor
board, extra buttons, battery or switch.

```
[mic] -> [N16R8: whistle_demo] --UART--> [XIAO + SX1262 + OLED: xiao_stt_walkie_v6] ~~LoRa~~ other node
```

You build **two identical nodes**. Each node has two boards:

| Board (2 of each) | Program | What you do here |
|---|---|---|
| ESP32-S3-N16R8 | `whistle_demo`, from [package 01](../01_stt_standalone/README.md) | nothing: it is already on the board |
| XIAO ESP32-S3 + Wio-SX1262 | `xiao_stt_walkie_v6`, in this folder | create a key, then upload with the Arduino IDE |

> **Each sentence is sent as soon as it is transcribed**, mistakes included. You cannot check
> it first. Checking, re-recording and discarding come with the two push buttons in
> [package 04](../04_box_build/README.md).

**Status (Dec 2026):** the sketch compiles. The same chain with an earlier XIAO sketch (package
02, Test B) was confirmed on hardware. The encrypted sketch in this folder has no recorded
hardware test yet.

**Steps:** [1 Do 01 and 02 first](#step-1-do-packages-01-and-02-first) ·
[2 Key](#step-2-create-the-encryption-key-once) ·
[3 Flash the XIAOs](#step-3-flash-both-xiao-boards) ·
[4 Test the radio](#step-4-test-the-radio-before-joining-the-boards) ·
[5 Join the boards](#step-5-join-the-two-boards-of-each-node) ·
[6 Speak](#step-6-speak-and-send)

---

## Step 1: Do packages 01 and 02 first

They install the tools and prove that each half works, which makes any problem here much
easier to find.

- [Package 01](../01_stt_standalone/README.md) on **both** N16R8 boards. `whistle_demo`, the
  speech model and the microphones are then in place. The N16R8s need no further flashing.
- [Package 02](../02_lora_standalone/README.md) on **both** XIAO boards. The antennas and OLEDs
  are then connected.

Leave that wiring as it is.

## Step 2: Create the encryption key (once)

Both XIAOs need the **same** secret key. It is not in this project, because anyone who has
it can read your messages. You create your own.

In a PowerShell window:

```powershell
cd C:\esp\offline-voice-lora-messenger\03_desktop_system\xiao_stt_walkie_v6
```

```powershell
if (Test-Path secret_key.h) { "secret_key.h already exists - nothing changed" } else { $r=[Security.Cryptography.RandomNumberGenerator]::Create();$b=New-Object byte[] 16;$r.GetBytes($b);"#pragma once`r`nstatic const uint8_t LORA_KEY[16] = { "+(($b|%{"0x{0:X2}" -f $_})-join ", ")+" };"|Set-Content -Encoding ascii secret_key.h; "Key created" }
```

It should print `Key created`. **Check:** the folder now contains `secret_key.h`. Open it in
Notepad if you like. It has two lines, and the second holds your key: 16 random bytes, each
written as `0x` and two characters (0-9, A-F). For example:

```cpp
#pragma once
static const uint8_t LORA_KEY[16] = { 0x3B, 0xC2, 0x2F, 0x07, 0xE9, 0x18, 0x36, 0x17, 0x86, 0x82, 0xBC, 0x48, 0x19, 0x05, 0x41, 0x4D };
```

> **This is only an example of the format. Do not use this key:** it is public, so anyone
> could read your messages. Yours will have different values.

Do this **once only**, not once per board. Never upload or share `secret_key.h`. Git ignores
it, but dragging the folder into GitHub's website does not.

## Step 3: Flash both XIAO boards

Attach the LoRa antenna first.

1. In the Arduino IDE, open `03_desktop_system\xiao_stt_walkie_v6\xiao_stt_walkie_v6.ino`.
   `walkie_types.h` and `secret_key.h` open as extra tabs.
2. Use the same **Tools** settings as in
   [package 02, step 5](../02_lora_standalone/README.md#step-5-connect-a-board-and-choose-the-settings).
3. Choose the port and click **Upload**. Repeat for the second XIAO. There is nothing to edit.

**It works when** the OLED shows `Walkie` with the node's ID, and `923.2MHz SF7 AES128` on the
bottom line. `No STT yet` at the top is normal for now.

## Step 4: Test the radio before joining the boards

1. Power both XIAOs, at least 30 cm apart.
2. Open the Serial Monitor for one of them (**115200 baud**, line ending **New Line**).
3. Type `hello` and press Enter.

**It works when** the other OLED shows `hello`, and yours changes from `Me: sending` to
`Me: delivered`. If you see `Wrong key?`, the two XIAOs were flashed with different keys:
flash both again from this folder.

## Step 5: Join the two boards of each node

**Unplug all USB cables first.** Then add three wires per node:

| N16R8 | XIAO |
|---|---|
| GPIO 17 (TX) | D7 (RX) |
| GPIO 18 (RX) | D6 (TX) |
| GND | GND |

Power each board with **its own USB cable**. Within about 10 seconds the top left of the OLED
should change from `No STT yet` to **`Ready`**.

<details>
<summary>All the wiring of one node in one place</summary>

| MS3625 / INMP441 | N16R8 |
|---|---|
| VDD | 3V3 (**not 5V**) |
| GND | GND |
| L/R | GND |
| SCK | GPIO 5 |
| WS | GPIO 4 |
| SD | GPIO 6 |

| OLED | XIAO |
|---|---|
| VCC (or VDD) | 3V3 |
| GND | GND |
| SDA | D4 |
| SCL (or SCK) | D5 |

| N16R8 | XIAO |
|---|---|
| GPIO 17 | D7 |
| GPIO 18 | D6 |
| GND | GND |

The Wio-SX1262 plugs onto the XIAO, with the LoRa antenna attached.
</details>

<details>
<summary>Optional: run both boards of a node from one USB cable</summary>

Plug USB into the **XIAO** only and add a wire from XIAO **5V** to N16R8 **5V**.

**Remove that wire before plugging a USB cable into the N16R8.** Otherwise two 5 V supplies
are joined, and current can flow back into one of the USB ports. One node can draw about 500 mA, so use a
phone charger or power bank rather than an old PC port.
</details>

## Step 6: Speak and send

1. **Hold** the BOOT button on the **N16R8**.
2. Say "can you keep a secret". Each recording can be up to 8 seconds.
3. **Release**, and wait about 5 seconds.

| When | Your OLED | The other OLED |
|---|---|---|
| holding BOOT | `* Recording` | |
| after releasing | `Transcribe 5s` | |
| then, by itself | `Me: sending`, then `Me: delivered` | your text |

The other node's XIAO light blinks until someone presses the XIAO's BOOT button.

**Reading older messages:** press BOOT on the **XIAO**. It returns to the newest after 20
seconds, or hold the button for 1 second.

---

## Troubleshooting

| Problem | What to do |
|---|---|
| Compile error `secret_key.h is missing` | Do step 2. The file must be in the `xiao_stt_walkie_v6` folder |
| `Wrong key?` on the OLED | Flash both XIAOs from the same folder, with the same `secret_key.h` |
| `No STT yet` stays after step 5 | Check the three wires: TX goes to RX, and GND is connected. The N16R8 must run `whistle_demo` |
| `STT link lost` | The N16R8 lost power or a wire came off |
| The OLED shows a draft with `tap=send hold=redo` | The N16R8 runs the package 04 program. Flash `whistle_demo` again (package 01, step 7) |
| `noRF` | The Wio-SX1262 is not fully seated |
| `Me: no reply!` | The other node is off, out of range, or runs a different sketch. The message was tried 3 times |
| `W11s` at the top right | Normal: the node is waiting before it may transmit again (1 % rule) |
| `Nothing heard` | See the microphone checks in [package 01](../01_stt_standalone/README.md#troubleshooting) |

## Good to know

- **Names instead of IDs:** edit the `NAMES` table near the top of `xiao_stt_walkie_v6.ino`.
- The battery gauge is off (`BATT_SENSE 0`).
- How the encryption works, and its limits: [xiao_stt_walkie_v6](xiao_stt_walkie_v6/README.md).
  Messages between the boards: [LINK.md](../01_stt_standalone/whistle_demo/LINK.md).
