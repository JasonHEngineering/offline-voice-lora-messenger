# 04: Box build (adaptor board, push buttons, battery)

> **Work in progress, not tested.** The program compiles, but the circuit board, the case and the
> parts have not been built or tested yet. **Testing will not take place until the end of January 2027.**
> If you order or build anything before then, it is at your own risk.
> Build and test [package 03](../03_desktop_system/README.md) first.

The same messenger as package 03, moved from jumper wires onto an adaptor board in a case.
It adds **two push buttons**, so you can check a sentence before it is sent.

## What is in this folder

| Folder | What it is |
|---|---|
| [A2_case](A2_case/README.md) | 3D-printed case, print files and [parts checklist](A2_case/A2_parts_checklist.html) (download it to open it) |
| [kicad](kicad/README.md) | Schematic ([PDF](kicad/walkie_talkie/walkie_talkie.pdf)), circuit board and Gerber files |
| [n16r8_whistle_walkie](n16r8_whistle_walkie/LINK.md) | Program for the N16R8 |

**Known problem:** the case model shows the XIAO's radio board on the wrong side, so the case may
still change. See the [case notes](A2_case/README.md).

You may use and change these designs if you credit me: see [LICENSE.md](LICENSE.md).

## What is different from package 03

| | Package 03 (desktop) | Package 04 (box) |
|---|---|---|
| N16R8 program | `whistle_demo` | **`n16r8_whistle_walkie`** (this folder) |
| XIAO sketch and key | `xiao_stt_walkie_v6` | the same one, in [03_desktop_system](../03_desktop_system/xiao_stt_walkie_v6/README.md) |
| Speech model | `whistle_d4.cact` | the same one |
| After you speak | sent at once | shown as a **draft**: you send, repeat or discard it |
| Buttons | BOOT on the N16R8 | talk button and discard button |
| Link to the XIAO | GPIO17 and 18 | **GPIO21 and 47** |
| Power | USB | battery with an on/off switch |

## Connections

| Signal | N16R8 | Goes to |
|---|---|---|
| Text to the XIAO (TX) | GPIO 21 | XIAO D7 |
| Commands from the XIAO (RX) | GPIO 47 | XIAO D6 |
| Talk button | GPIO 15 | button, then GND |
| Discard button | GPIO 7 | button, then GND |

The buttons need no resistors. The microphone and OLED connections are the same as in package 03.

## Flash the N16R8 boards

The XIAO boards need no change. If the N16R8 already runs package 01, the speech model is on
it and only the program is replaced. In the ESP-IDF PowerShell window
([package 01, step 2](../01_stt_standalone/README.md#step-2-install-esp-idf-once-per-pc)):

```powershell
cd C:\esp\offline-voice-lora-messenger\04_box_build\n16r8_whistle_walkie
```

```powershell
$env:PYTHONUTF8 = "1"
```

Replace COM11 with your own number:

```powershell
idf.py -p COM11 flash monitor
```

Look for this line:

```
EVT link to XIAO: adaptor board wiring, TX=GPIO21 RX=GPIO47
```

**Trying it on jumper wires first?** In `main\main.c`, change `LINK_WIRING` to
`LINK_WIRING_DESKTOP` (GPIO17 and 18), and use BOOT as the talk button. Change it back
for the adaptor board.

## Use

| Action | How | What the OLED shows |
|---|---|---|
| Record | **hold** talk, speak, **release** | `* Recording`, then `Transcribe 5s` |
| Check | read it. Nothing has been sent yet | your text, with `tap=send hold=redo` |
| Send | **tap** talk (under 0.4 s) | `Me: sending`, then `Me: delivered` |
| Say it again | **hold** talk and speak | a new draft |
| Discard | **hold** discard for 1 second | `Discarded` |

An unsent draft is dropped after 2 minutes. BOOT on the N16R8 also works as talk, and holding
BOOT on the XIAO also discards.

## To do: testing, from the end of January 2027

- [ ] Measure the XIAO with its radio board and the LoRa cable, then correct the case

- [ ] Check the adaptor board for shorts, and its 5 V output, before plugging in any board
- [ ] N16R8 to XIAO link: the OLED changes from `No STT yet` to `Ready`
- [ ] Talk button: record, tap to send, hold to repeat
- [ ] Discard button: hold for 1 second
- [ ] Battery gauge: set `BATT_SENSE` to `1` in the XIAO sketch, only once its resistors are
      connected
- [ ] Runtime on battery, and radio range inside the case
- [ ] Add photos to this folder
