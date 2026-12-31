# XIAO sketch: encrypted text messages (`xiao_stt_walkie_v6`)

**Step-by-step instructions are in [package 03](../README.md).** This page is the
reference for the encryption.

Every LoRa packet is encrypted and authenticated (AES-128-GCM). The wire between the
two boards of one node is not encrypted, because it is not a radio link.
"v6" is this project's internal version number; earlier versions are not included.

Sketch folder (keep together):

| File | What |
|---|---|
| `xiao_stt_walkie_v6.ino` | the sketch |
| `walkie_types.h` | data types |
| `secret_key.h` | **your network key** (16 random bytes). Not in the repository: create it, see "The key" |
| `secret_key.example.h` | shows the format only |

## What the encryption does

| | Protected? |
|---|---|
| Message text | **Encrypted**: without the key it is random bytes |
| Header (sender ID, message number, packet type) | Readable, so nodes can sort and ACK packets, but **authenticated**: any change is detected |
| Forged packets, fake "delivered" ACKs | **Rejected** (wrong authentication tag) |
| Recorded packets sent again later (replay) | **Rejected** within a sender's power-on session |
| Who talks to whom, when, how long the text is | Not hidden (visible from the header and packet size) |

How: AES-128 in GCM mode (mbedtls, built into the ESP32 Arduino core; nothing to
install). Each packet carries an 8-byte value (random session number chosen at
power-up + a packet counter) that makes every encryption unique, and an 8-byte
authentication tag. Cost: +16 bytes per packet.

| Packet | Without encryption | With encryption |
|---|---|---|
| 30-character message | 87 ms on air, 8.6 s pause | 113 ms, 11.2 s pause |
| ACK | 41 ms, 4.1 s pause | 67 ms, 6.6 s pause |
| max text per packet | 243 characters | 227 characters |

Still far within the 1 % rule for normal use.

## The key

* `secret_key.h` is not included and is ignored by git. The sketch does not
  compile until you create it with the command below.
* **All nodes need the same key.** Flash every XIAO from this folder and they
  match automatically. A node with a different key shows `Wrong key?` in its
  status bar and logs `failed authentication`.
* **Keep it private**: anyone with this file can read and send messages. Don't
  post it or upload it to a public repository.
* **Create a key** (first time, or if the file leaked): run this in PowerShell in
  this folder, then flash **all** XIAOs from it. To replace an old key, delete
  `secret_key.h` first:

```powershell
if (Test-Path secret_key.h) { "secret_key.h already exists - nothing changed" } else { $r=[Security.Cryptography.RandomNumberGenerator]::Create();$b=New-Object byte[] 16;$r.GetBytes($b);"#pragma once`r`nstatic const uint8_t LORA_KEY[16] = { "+(($b|%{"0x{0:X2}" -f $_})-join ", ")+" };"|Set-Content -Encoding ascii secret_key.h; "Key created" }
```

## Compatibility

Uses packet version 3. It does not work with the sketches in package 02: they ignore
each other's packets. Flash **both** XIAOs with this sketch.

## Limits (by design, for now)

* One shared key for the whole group: every node can read every message.
* A replay check is per sender session. After a node reboots, packets from its
  *previous* session would pass the counter check once; duplicate message
  numbers are still filtered, so they cannot show twice.
* The node ID is not secret (it is in the clear header).

## Test

1. Flash both XIAOs with this sketch. Start screen shows `... SF7 AES128`.
2. Type `test` in one Serial Monitor: the other node shows it, the sender gets
   `delivered`.
3. Wrong-key check (optional): flash one XIAO with a different `secret_key.h`:
   the other shows `Wrong key?`, nothing is displayed or ACKed. Put the same key
   back afterwards.
