# 01: Speech-to-text on its own (`whistle_demo`)

Hold a button, speak, and the text appears on your PC's serial monitor. This
checks the ESP32-S3 board and the microphone. No LoRa board is needed.

These steps are for **Windows** and start from a PC with nothing installed.

**Two separate things go onto the board:**

| What | Size | Where in flash | How often |
|---|---|---|---|
| The program (`whistle_demo`) | 0.3 MB | `0x10000` | after every code change |
| The speech model (`whistle_d4.cact`) | 14.5 MB | `0x210000` | once per board |

`idf.py flash` writes **only the program**. If you skip the model, the board
starts but cannot transcribe.

**Steps:** [1 Parts](#step-1-parts-and-wiring) ·
[2 ESP-IDF](#step-2-install-esp-idf-once-per-pc) ·
[3 Get this project](#step-3-get-this-project) ·
[4 Model](#step-4-download-and-trim-the-speech-model-once-per-pc) ·
[5 COM port](#step-5-connect-the-board-and-find-its-com-port) ·
[6 Check the board](#step-6-check-that-the-board-is-an-n16r8) ·
[7 Flash the program](#step-7-build-and-flash-the-program) ·
[8 Flash the model](#step-8-flash-the-speech-model-once-per-board) ·
[9 Test](#step-9-open-the-monitor-and-speak)

---

## Step 1: Parts and wiring

- **ESP32-S3 dev board, N16R8 version** (16 MB flash, 8 MB PSRAM). Smaller
  versions such as the N8R2 cannot hold the model.
- **MS3625 or INMP441 I2S microphone**
- USB cable that carries **data** (some only charge)

Wire the microphone with the board unplugged. Keep the wires under 15 cm.

| Microphone | N16R8 |
|---|---|
| VDD | 3V3 (**not 5V**) |
| GND | GND |
| L/R | GND |
| SCK | GPIO 5 |
| WS | GPIO 4 |
| SD | GPIO 6 |

The talk button is the board's own **BOOT** button, so there is nothing to add.

## Step 2: Install ESP-IDF (once per PC)

ESP-IDF is Espressif's tool for building and flashing. This project was built
with **v6.1**.

1. Download the **ESP-IDF Installation Manager** from
   <https://dl.espressif.com/dl/eim/> and run it.
2. Choose **Start Installation**, then **Start Easy Installation**. It installs the
   latest stable version and asks for Git and Python if they are missing.
3. Open the **ESP-IDF PowerShell** shortcut it creates on the desktop (for example
   `IDF_v6.1_Powershell`).

The window should say `Python environment activated`, and each line should start
with `(venv)`. **Use this window for all the steps below.** If you close it, open
it again from the same shortcut.

Details: [Espressif's Windows guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/windows-setup.html).

<details>
<summary>No shortcut?</summary>

Open a normal PowerShell and load ESP-IDF yourself. The first dot and the space
matter. The path below is the one used on the PC this was tested on; yours may differ:

```powershell
. "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
```
</details>

## Step 3: Get this project

On the GitHub page, choose **Code > Download ZIP** and unzip it, or use
`git clone`. Put it in a short path **outside OneDrive**, which can lock files
during a build. These steps assume:

```
C:\esp\offline-voice-lora-messenger
```

Go there. This is the **project folder** (it contains `01_stt_standalone` and `shared`):

```powershell
cd C:\esp\offline-voice-lora-messenger
```

## Step 4: Download and trim the speech model (once per PC)

The original model is 16.9 MB, which is more than the whole flash. A script keeps
4 of its decoder layers so that it fits. Run these from the project folder.

**Two ways to get the trimmed model:** do **4a to 4c** to make it from the original, or
go straight to **4d** to use the copy included in this project. You only need one.

**4a.** Create a separate Python environment, so the ESP-IDF one stays untouched:

```powershell
python -m venv .venv
```

```powershell
.\.venv\Scripts\python -m pip install numpy huggingface_hub
```

**4b.** Download the original model from
[Hugging Face](https://huggingface.co/Cactus-Compute/whistle/tree/main) (no account needed):

```powershell
.\.venv\Scripts\python -c "from huggingface_hub import hf_hub_download; import shutil; shutil.copy(hf_hub_download('Cactus-Compute/whistle','whistle.cact'), 'shared/model/whistle.cact')"
```

Or download `whistle.cact` from that page in your browser and put it in `shared\model`.

**4c.** Trim it:

```powershell
.\.venv\Scripts\python shared\tools\whistle_strip.py shared\model\whistle.cact 4 shared\model\whistle_d4.cact
```

You should see `(14515887 bytes, 14.52 MB)`.

**Credit:** The model is trimmed with `whistle_strip.py` from
[whistle-esp32](https://github.com/andrisgauracs/whistle-esp32) by Andris Gauracs. It
relies on the laddered decoder of the Whistle model by
[Cactus Compute](https://github.com/cactus-compute/needle), which was trained to run at
reduced depth.

**4d. Alternative: use the included copy.** Use this instead of 4a to 4c if the Hugging
Face download no longer works, if the model there has changed and the trim fails or
gives a different size, or if you just want the exact file this project was tested with:

```powershell
Copy-Item shared\model\backup\whistle_d4.cact shared\model\whistle_d4.cact
```

To confirm that the file is complete:

```powershell
(Get-FileHash shared\model\whistle_d4.cact).Hash
```

It should print:

```
E2CCBE2D342A8438EC9A7610809AD095ACDBCC359B959202FE18DC4FEF66DBB1
```

**Check:** whichever way you chose, `shared\model` now contains **`whistle_d4.cact`**.
That is the only model file that goes onto the board.

## Step 5: Connect the board and find its COM port

1. Plug the USB cable into the board's port marked **COM** or **UART**, not the one
   marked **USB**. This program prints its text on the COM port only.
2. Open **Device Manager > Ports (COM & LPT)**. Look for a name like
   `USB-Enhanced-SERIAL CH343 (COM11)`.
3. Not sure which one it is? Unplug the board and see which entry disappears.

The steps below use **COM11**. Replace it with your number every time.

## Step 6: Check that the board is an N16R8

Boards are sometimes sold with the wrong label, so check before you go on:

```powershell
python -m esptool -p COM11 flash-id
```

Look for these two values:

```
Embedded PSRAM 8MB
Detected flash size: 16MB
```

If it says 2MB PSRAM or 8MB flash, the model will not fit. You need another board.

**Cannot connect?** Hold **BOOT**, tap **RST**, release **BOOT**, and run the command
again. This also works for steps 7 and 8. Press **RST** once when you are done.

## Step 7: Build and flash the program

```powershell
cd 01_stt_standalone\whistle_demo
```

```powershell
$env:PYTHONUTF8 = "1"
```

```powershell
idf.py -p COM11 flash
```

The first build compiles about 1,000 files and can take 10 minutes or more. Later ones are
much faster. It has worked when the last lines are:

```
Hard resetting via RTS pin...
Done
```

## Step 8: Flash the speech model (once per board)

Stay in the `whistle_demo` folder:

```powershell
python -m esptool --chip esp32s3 -p COM11 -b 921600 write-flash 0x210000 ..\..\shared\model\whistle_d4.cact
```

This takes about 3 minutes and shows a progress bar. It has worked when you see:

```
Wrote 14515888 bytes (13644310 compressed) at 0x00210000 in 170.1 seconds
Hash of data verified.
```

If it stops partway, run it again with `-b 460800` instead of `-b 921600`.

## Step 9: Open the monitor and speak

```powershell
idf.py -p COM11 monitor
```

1. Wait for this:

   ```
   EVT  READY - hold the BOOT button, say a sentence, release
   EVT  English transcription (any words), max 8 s per clip
   ```

2. **Hold BOOT**, say "testing testing testing", then **release**.
3. Wait. It needs about 3 times as long as you spoke:

   ```
   >>> HEARD: "Testing testing testing."   (1.8 s of speech, 5.4 s to transcribe)
   ```

4. Press **Ctrl + ]** to leave the monitor.

The onboard LED is white while recording and pulses while transcribing. Two red
blinks mean it heard nothing. Lines starting with `EVT idle alive` every 10 seconds
are normal, and so are `LINK >` lines (see the end of this page).

Common sentences work best. Names and unusual short phrases often come out as
similar-sounding words.

---

## Doing it again

| You want to | Repeat |
|---|---|
| Set up a second board | steps 1 and 5 to 9 |
| Flash changed code | step 7 |
| Only watch the output | step 9, from the `whistle_demo` folder |

## Troubleshooting

| Problem | What to do |
|---|---|
| `idf.py` is not recognized | You are not in the ESP-IDF window (step 2) |
| `Failed to connect` or `No serial data received` | BOOT/RST trick in step 6. Check the COM number and close other programs using the port |
| No COM port in Device Manager | Try another cable, or install the driver for the board's USB chip (CH343 or CP210x) |
| `will not fit in 8388608 bytes of flash` | The board has only 8 MB of flash (step 6) |
| The model download or trim fails (4b, 4c) | Use the included copy, step 4d |
| `UnicodeEncodeError` | Run `$env:PYTHONUTF8 = "1"` and try again |
| Flashing works, but the monitor stays empty | Use the port marked COM or UART, then press RST |
| `ERR whistle_open` or `ERR no_model_partition` | Repeat step 7, then step 8, with `whistle_d4.cact` and address `0x210000` |
| `EVT no_speech` every time | Check SCK, WS and SD, that L/R is on GND, and that VDD is on 3V3 |
| Restarts over and over with PSRAM errors | The board is not an N16R8 (step 6) |

## Good to know

- Flashing replaces whatever was on the board.
- Each result is also sent over a UART (GPIO17 and 18) for the LoRa board. It works
  with nothing connected there. Format: [LINK.md](whistle_demo/LINK.md).
- The program is based on [whistle-esp32](https://github.com/andrisgauracs/whistle-esp32).
  That project wires SCK and WS the other way round and uses a separate button, so
  follow the wiring on this page. Changes: [NOTICE.md](../NOTICE.md).
