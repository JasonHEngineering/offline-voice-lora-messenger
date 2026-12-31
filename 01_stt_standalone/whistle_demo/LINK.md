# Text link: N16R8 (Whistle STT) -> XIAO ESP32-S3

Local addition. The N16R8 does speech-to-text only and sends each result as a
line of text over UART1. Any 3.3 V UART receiver can read it; the link is optional
for the standalone test.

## Wiring

| N16R8 | XIAO ESP32-S3 | |
|---|---|---|
| GPIO17 (TX) | D7 / GPIO44 (RX) | transcripts and status |
| GPIO18 (RX) | D6 / GPIO43 (TX) | optional: PING from the XIAO |
| GND | GND | required |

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
| PONG | reply to `$PING*XX` from the XIAO | |

In the transcript, `*`, `$` and line breaks are replaced by spaces; commas are
kept (the receiver takes everything after the second comma as the text).

The N16R8's own monitor also prints every line it sends, prefixed
`LINK >`, so the link can be checked without the XIAO.
