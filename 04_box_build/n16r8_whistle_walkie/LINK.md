# Text link: N16R8 (Whistle STT) -> XIAO ESP32-S3 (package 04)

This app is `whistle_demo` plus **proofread before
sending**. `whistle_demo` itself is unchanged.

## Proofread controls (talk = BOOT or GPIO15 -> GND, discard = GPIO7 -> GND)

| Action | Result |
|---|---|
| hold, speak, release | transcribe -> `$DRAFT` (shown on the XIAO, not sent), LED steady amber |
| tap (released within 0.4 s) | send the draft: `$STT` (the XIAO radios it), LED green blink |
| hold again | re-record (`$REC`): the old draft is dropped |
| hold the discard button 1 s, XIAO sends `$DISCARD`, or 2 min pass | draft dropped: `$CANCEL` |

Recording starts at the moment of the press, so a re-record keeps its first words;
a tap's audio is simply thrown away.

Local addition. The N16R8 does speech-to-text only and sends each result as a
line of text over UART1. Receiver sketch: `03_desktop_system/xiao_stt_walkie_v6`.

## Wiring

Set by `LINK_WIRING` in `main/main.c`:

| N16R8, adaptor board (default) | N16R8, jumper wires | XIAO ESP32-S3 | |
|---|---|---|---|
| GPIO21 (TX) | GPIO17 (TX) | D7 / GPIO44 (RX) | transcripts and status |
| GPIO47 (RX) | GPIO18 (RX) | D6 / GPIO43 (TX) | PING and DISCARD from the XIAO |
| GND | GND | GND | required |

Both boards are 3.3 V: connect directly. 115200 baud, 8N1. Do not connect the
two 3V3/5V pins together if both boards are powered by their own USB.

## Message format

One line per message: `$<TYPE>,<seq>[,<text>]*<XX>\r\n`

- `XX`: XOR of all bytes between `$` and `*`, two hex digits
- `seq`: counts from 1 after the N16R8 boots; a gap means a lost line

| Type | When | Example |
|---|---|---|
| READY | model loaded, ready for the button | `$READY,1*56` |
| REC | BOOT button pressed, recording | `$REC,2*4A` |
| BUSY | released, transcribing (~3x the speech length) | `$BUSY,3*02` |
| STT | the transcript | `$STT,4,Can you keep a secret?*1B` |
| NONE | nothing heard / too short | `$NONE,5*13` |
| DRAFT | transcript waiting for tap (send) or hold (redo) | `$DRAFT,4,Can you keep a secret?*..` |
| CANCEL | draft dropped (discard button, XIAO discard or timeout) | |
| PONG | reply to `$PING*XX` from the XIAO | |

From the XIAO to the N16R8: `$PING*XX` (answered with PONG) and `$DISCARD*XX`
(drop the draft). The checksum of these two is not checked by the N16R8.

In the transcript, `*`, `$` and line breaks are replaced by spaces; commas are
kept (the receiver takes everything after the second comma as the text).

The N16R8's own monitor also prints every line it sends, prefixed
`LINK >`, so the link can be checked without the XIAO.
