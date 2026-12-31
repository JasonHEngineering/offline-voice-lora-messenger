/*
 * STT walkie-talkie v6: ENCRYPTED LoRa link (+ v5 proofread, v4 split screen,
 * stage 3 ACK/retry/history).
 *
 * v6: every LoRa packet is AES-128-GCM encrypted and authenticated with the
 * pre-shared key in secret_key.h (same key on all nodes). The 12-byte header
 * stays readable but is authenticated; text without the key is random bytes;
 * forged/altered packets (incl. fake ACKs) and replays are rejected.
 * Packet format version 3: v5 and older nodes ignore it, so update both XIAOs.
 *
 * Works with two N16R8 programs: whistle_demo (package 01) sends each text at
 * once, so no draft appears; n16r8_whistle_walkie (package 04) adds drafts.
 *
 * v5: the N16R8 (package 04 program) sends a DRAFT after each
 * recording. This sketch shows it full-screen ("tap=send hold=redo"):
 *   N16R8 talk button tap  -> the N16R8 sends $STT -> radioed as before
 *   N16R8 talk button hold -> re-record ($REC), draft replaced by the new one
 *   XIAO BOOT hold 1 s     -> discard the draft ($DISCARD to the N16R8)
 * Optional battery gauge on D1 (BATT_SENSE, see README).
 *
 * v4 display: the OLED always shows the LAST SENT message (top half) and the
 * LAST RECEIVED message (bottom half). Text that needs more than its 2 rows
 * scrolls up smoothly, pauses, and starts over. XIAO BOOT steps through the
 * history full-screen (5 rows, also auto-scrolling).
 *
 * Each node:
 *   ESP32-S3-N16R8 running Whistle (push-to-talk on its BOOT, speech -> text)
 *     --UART-->  XIAO ESP32-S3 + Wio-SX1262 + 0.96" SSD1306 OLED  (this sketch)
 *
 * New in stage 3 (on top of stage 2):
 *   - delivery confirmation: the other node answers each message with an ACK;
 *     no ACK -> up to MAX_RETRIES resends; OLED shows sending / delivered /
 *     no reply
 *   - message history (last HISTORY_LEN messages): press the XIAO's own BOOT
 *     button to scroll back, hold it 1 s to jump to the newest; returns to the
 *     newest by itself after VIEW_TIMEOUT_MS
 *   - new-message alert: XIAO user LED blinks (and optional buzzer beeps)
 *     until BOOT is pressed
 *   - optional names for node IDs (NAMES table below)
 *
 * Flash this SAME sketch to both XIAOs (node ID = last 2 MAC bytes). Stage 3
 * packets are version 2: a stage 2 node ignores them, so update both XIAOs.
 * The N16R8 (Whistle) firmware is unchanged.
 *
 * Radio settings as LoRa_P2P_Test (Singapore, IMDA TS SRD row 30c):
 * 923.2 MHz, BW 125 kHz, SF7, CR 4/5, sync 0x12, <= 100 mW e.r.p.,
 * duty cycle <= 1 % (after every packet, wait 99x its airtime).
 *
 * Wiring: as stage 2 (see README.md). Attach the LoRa antenna first.
 * Libraries: RadioLib 8.x, Adafruit SSD1306 (+ GFX, BusIO).
 * Board: XIAO_ESP32S3, USB CDC On Boot: Enabled.
 */

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <RadioLib.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
#include "walkie_types.h"
#if __has_include("secret_key.h")
#include "secret_key.h"            // LORA_KEY[16], generated per installation
#else
#error "secret_key.h is missing: create it as described in README.md (The key)"
#endif
#include "mbedtls/gcm.h"
#include "esp_random.h"

#if !defined(RADIOLIB_VERSION_MAJOR) || RADIOLIB_VERSION_MAJOR < 8
#error "This sketch needs RadioLib 8.x - update it in the Library Manager"
#endif

// ======================== NAMES (optional) ==================================
// Node ID (shown on the OLED at start-up, e.g. "a3f1") -> name. Up to 8 chars
// fit nicely. Unknown IDs are shown as the hex ID.
struct NodeName { uint16_t id; const char *name; };
static const NodeName NAMES[] = {
  { 0x0000, "" },          // placeholder (keeps the table non-empty), never matches
  // { 0xa3f1, "Alice" },
  // { 0x11ec, "Bob" },
};

// ======================== behaviour =========================================
static const uint32_t ACK_WAIT_MS     = 20000;  // wait this long for an ACK: the
                                                // other node may be in its own
                                                // 1 % pause (up to ~18 s after a
                                                // 100-character message)
static const int      MAX_RETRIES     = 2;      // resends after the first try
static const uint32_t VIEW_TIMEOUT_MS = 20000;  // history view -> back to newest
#define HISTORY_LEN   20
#define BUZZER_PIN    -1                         // e.g. 1 (D0) for a passive buzzer, -1 = none

// Battery gauge: 100k/100k divider from the battery (after the switch) to D1.
// Leave 0 until the divider is wired: an unconnected pin reads random values.
#define BATT_SENSE    0
#define BATT_PIN      2                          // D1
#define BATT_DIVIDER  2.0f                       // 100k/100k halves the voltage

// ===================== SINGAPORE RADIO CONFIGURATION ========================
static const uint32_t LORA_FREQ_HZ    = 923200000UL;
static const uint32_t LORA_BW_HZ      = 125000UL;
static const uint8_t  LORA_SF         = 7;
static const uint8_t  LORA_CR         = 5;
static const uint8_t  LORA_SYNC_WORD  = 0x12;
static const uint16_t LORA_PREAMBLE   = 8;

static const float ERP_LIMIT_DBM     = 20.0;
static const float ANTENNA_GAIN_DBI  = 3.0;     // set to YOUR antenna's gain
static const float CABLE_LOSS_DB     = 0.0;
static const float DUTY_CYCLE_LIMIT  = 0.01;

// ===================== PINS ==================================================
#define LORA_SCK    7
#define LORA_MISO   8
#define LORA_MOSI   9
#define LORA_NSS   41
#define LORA_DIO1  39
#define LORA_RST   42
#define LORA_BUSY  40
#define LORA_RXEN  38

#define OLED_SDA    5
#define OLED_SCL    6
#define OLED_ADDR   0x3C
#define OLED_W    128
#define OLED_H     64

#define LINK_RX_PIN  44            // D7  <- N16R8 TX (desktop GPIO17, adaptor board GPIO21)
#define LINK_TX_PIN  43            // D6  -> N16R8 RX (desktop GPIO18, adaptor board GPIO47)
#define LINK_BAUD    115200

#define BTN_PIN       0            // XIAO BOOT button (low = pressed)
#define USER_LED     21            // XIAO orange user LED (low = on)

// ===================== LoRa packet (version 2) ===============================
// [0..1] 'W','T'  [2] version  [3] type  [4..5] source  [6..7] destination
// (0xFFFF = everyone)  [8..9] message number  [10] part  [11] parts
// [12..] UTF-8 text (TEXT only)
#define PKT_MAGIC0     'W'
#define PKT_MAGIC1     'T'
#define PKT_VERSION    3            // v3 = encrypted
#define PKT_TEXT       1
#define PKT_ACK        2
#define PKT_HDR        12
#define PKT_IV         8            // session (4) + packet counter (4), sent in clear
#define PKT_TAG        8            // GCM authentication tag (truncated to 8 bytes)
#define PKT_MAX_TEXT   227          // 255 - header 12 - IV 8 - tag 8
#define MAX_PARTS      4
#define DST_ALL        0xFFFF

// ===================== display ===============================================
#define LINE_H        8            // size-1 font: 8 px per row
#define LINE_CHARS   21            // 128 px / 6 px per character
#define STATUS_H     16            // yellow status bar (rows 0-15)
// split view: two sections of header + 2 text rows (24 px each)
#define SEC_ME_Y     16            // "Me" header row; text rows 24-39
#define SEC_THEM_Y   40            // "Them" header row; text rows 48-63
#define SEC_ROWS      2
// history view: header + 5 text rows
#define HIST_Y       16
#define HIST_ROWS     5
// auto-scroll
#define SCROLL_PAUSE_MS  2000      // still at the start and at the end
#define SCROLL_STEP_MS     70      // 1 px per step (~0.6 s per text row)

SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, SPI);
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
bool oledOk = false, radioOk = false;

volatile bool radioIrq = false;
void IRAM_ATTR onRadioIrq() { radioIrq = true; }

uint16_t nodeId = 0;
int8_t   txPowerDbm = 0;

// ----- STT link (stage 1)
enum SttState { ST_WAITING, ST_READY, ST_REC, ST_BUSY, ST_NONE };
SttState sttState   = ST_WAITING;
uint32_t stateSince = 0;
uint32_t linkSeq    = 0;
uint32_t lastLinkMs = 0;
uint32_t lastPingMs = 0;
char     linkBuf[640];
size_t   linkLen    = 0;
char     usbBuf[256];
size_t   usbLen     = 0;

// ----- history
HistMsg  hist[HISTORY_LEN];
int      histCount = 0;            // messages stored (<= HISTORY_LEN)
int      histNewest = -1;          // ring index of the newest
int      viewBack = 0;             // 0 = split view; 1 = newest, 2 = one older ... (history view)
uint32_t lastBtnActivity = 0;
bool     unread = false;

TextArea areaMe, areaThem, areaHist, areaDraft;

// ----- proofread draft from the N16R8
bool     draftActive = false;
String   draftText;
String   noteText;                 // short status note in the bar, e.g. "Discarded"
uint32_t noteUntil = 0;

// ----- battery
int      battPct = -1;             // -1 = unknown / not wired
float    battV = 0;
uint32_t histGen = 0;
bool     redraw = true;

// ----- outgoing messages: one in flight, the rest wait here
#define OUTQ_LEN 4
struct OutMsg { String text; int hist; };
OutMsg   outq[OUTQ_LEN];
int      outHead = 0, outCount = 0;

bool     inflight = false;
uint16_t inflNo = 0;
String   inflText;
int      inflHist = -1;
int      inflParts = 0, inflNextPart = 0;
uint8_t  inflTries = 0;
uint32_t inflAckDeadline = 0;
uint16_t nextMsgNo = 1;

// ----- ACKs to send (they go out before new text)
#define ACKQ_LEN 4
struct AckOut { uint16_t to, no; };
AckOut   ackq[ACKQ_LEN];
int      ackHead = 0, ackCount = 0;

uint32_t nextTxAllowedMs = 0;
uint32_t lastTxMs = 0;

// ----- receive side
uint16_t rxFrom = 0, rxMsgNo = 0;
uint8_t  rxParts = 0, rxGot = 0;
String   rxText;
#define SEEN_LEN 8
struct Seen { uint16_t from, no; };
Seen     seen[SEEN_LEN];
int      seenNext = 0;

// ============================================================================
String nodeName(uint16_t id)
{
  for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++)
    if (NAMES[i].id == id) return String(NAMES[i].name);
  return String(id, HEX);
}

String toDisplayText(const String &in)        // OLED font has no UTF-8
{
  String out;
  for (size_t i = 0; i < in.length(); ) {
    uint8_t c = (uint8_t)in[i];
    if (c < 0x80) { out += (char)c; i++; continue; }
    uint32_t cp = 0; int n = 0;
    if      ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 1; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 2; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 3; }
    for (int k = 1; k <= n && i + k < in.length(); k++)
      cp = (cp << 6) | ((uint8_t)in[i + k] & 0x3F);
    i += n + 1;
    switch (cp) {
      case 0x2018: case 0x2019: out += '\''; break;
      case 0x201C: case 0x201D: out += '"';  break;
      case 0x2013: case 0x2014: out += '-';  break;
      case 0x2026: out += "...";             break;
      case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E4: out += 'a'; break;
      case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB: out += 'e'; break;
      case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF: out += 'i'; break;
      case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F6: out += 'o'; break;
      case 0x00F9: case 0x00FA: case 0x00FB: case 0x00FC: out += 'u'; break;
      case 0x00E7: out += 'c'; break;
      case 0x00F1: out += 'n'; break;
      default:     out += '?'; break;
    }
  }
  return out;
}

// (Re)wrap `raw` into the area if it is a different text; restarts its scroll.
void wrapInto(TextArea &a, const String &raw, int rows)
{
  if (raw == a.src && rows == a.rows && a.n) return;
  a.src = raw;
  a.rows = rows;
  String text = toDisplayText(raw);
  text.trim();
  a.n = 0;
  String cur;
  int i = 0;
  while (i < (int)text.length() && a.n < WRAP_MAX) {
    int sp = text.indexOf(' ', i);
    String word = text.substring(i, sp < 0 ? text.length() : sp);
    i = sp < 0 ? text.length() : sp + 1;
    if (word.length() == 0) continue;
    while ((int)word.length() > LINE_CHARS && a.n < WRAP_MAX - 1) {
      if (cur.length()) { a.lines[a.n++] = cur; cur = ""; }
      a.lines[a.n++] = word.substring(0, LINE_CHARS);
      word = word.substring(LINE_CHARS);
    }
    if (cur.length() == 0)                                    cur = word;
    else if (cur.length() + 1 + word.length() <= LINE_CHARS) cur += " " + word;
    else { a.lines[a.n++] = cur; cur = word; }
  }
  if (cur.length() && a.n < WRAP_MAX) a.lines[a.n++] = cur;
  a.scrollPx = 0;
  a.phase = 0;
  a.phaseSince = millis();
}

// Advance the auto-scroll. Returns true if the area moved (needs a redraw).
bool scrollTick(TextArea &a, uint32_t now)
{
  int maxPx = (a.n - a.rows) * LINE_H;
  if (maxPx <= 0) { a.scrollPx = 0; return false; }      // fits: no scrolling
  switch (a.phase) {
    case 0:                                              // pause at the start
      if (now - a.phaseSince >= SCROLL_PAUSE_MS) { a.phase = 1; a.lastStep = now; }
      return false;
    case 1:                                              // scroll 1 px per step
      if (now - a.lastStep < SCROLL_STEP_MS) return false;
      a.lastStep = now;
      if (++a.scrollPx >= maxPx) { a.scrollPx = maxPx; a.phase = 2; a.phaseSince = now; }
      return true;
    default:                                             // pause at the end, restart
      if (now - a.phaseSince >= SCROLL_PAUSE_MS) {
        a.scrollPx = 0; a.phase = 0; a.phaseSince = now;
        return true;
      }
      return false;
  }
}

// Draw the area's text rows; `topY` = first text row. Rows that scroll
// outside the window are covered later by maskBand() and the headers.
void drawArea(const TextArea &a, int topY)
{
  for (int i = 0; i < a.n; i++) {
    int y = topY + i * LINE_H - a.scrollPx;
    if (y <= topY - LINE_H || y >= topY + a.rows * LINE_H) continue;
    display.setCursor(0, y);
    display.print(a.lines[i]);
  }
}

// Inverted header bar: white background, black text.
void drawHeader(int y, const String &left, const String &right, bool inverted)
{
  display.fillRect(0, y, OLED_W, LINE_H, inverted ? SSD1306_WHITE : SSD1306_BLACK);
  display.setTextColor(inverted ? SSD1306_BLACK : SSD1306_WHITE);
  display.setCursor(1, y);
  display.print(left);
  if (right.length()) {
    display.setCursor(OLED_W - 1 - 6 * right.length(), y);
    display.print(right);
  }
  display.setTextColor(SSD1306_WHITE);
}

// ----- history helpers
int histAdd(bool me, uint16_t peer, uint16_t no, const String &text, float rssi, uint8_t status)
{
  histNewest = (histNewest + 1) % HISTORY_LEN;
  if (histCount < HISTORY_LEN) histCount++;
  HistMsg &h = hist[histNewest];
  h.me = me; h.peer = peer; h.no = no; h.text = text; h.rssi = rssi;
  h.status = status; h.tries = 0; h.when = millis();
  // a new message is shown right away, unless the user is scrolling history
  if (viewBack > 0) viewBack = min(viewBack + 1, histCount);
  histGen++;
  redraw = true;
  return histNewest;
}

int histIndexForView()            // history view: viewBack 1 = newest, 2 = one older...
{
  if (histCount == 0 || viewBack < 1) return -1;
  int idx = histNewest - (viewBack - 1);
  while (idx < 0) idx += HISTORY_LEN;
  return idx;
}

int histNewestOf(bool me)         // ring index of the newest Me / Them message, -1 = none
{
  for (int k = 0; k < histCount; k++) {
    int idx = histNewest - k;
    while (idx < 0) idx += HISTORY_LEN;
    if (hist[idx].me == me) return idx;
  }
  return -1;
}

void histSetStatus(int idx, uint8_t status, uint16_t peer = 0, float rssi = 0)
{
  if (idx < 0) return;
  hist[idx].status = status;
  if (peer) { hist[idx].peer = peer; hist[idx].rssi = rssi; }
  histGen++;
  redraw = true;
}

String statusText(const HistMsg &h)
{
  switch (h.status) {
    case MS_QUEUED:    return "queued";
    case MS_SENDING:   return "sending";
    case MS_WAIT_ACK:  return h.tries ? "retry " + String(h.tries) : "sent..";
    case MS_DELIVERED: return "delivered";
    case MS_FAILED:    return "no reply!";
    default:           return "";
  }
}

String ago(uint32_t when)                 // "12s", "5m", "2h"
{
  uint32_t s = (millis() - when) / 1000;
  if (s < 60)   return String(s) + "s";
  if (s < 3600) return String(s / 60) + "m";
  return String(s / 3600) + "h";
}

// ============================================================================
void drawScreen()
{
  if (!oledOk) return;
  uint32_t now = millis();
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  // ---- status bar (yellow): STT state left, radio state right
  String left, right;
  bool sttUp = lastLinkMs && (now - lastLinkMs < 35000 || sttState == ST_BUSY);
  if (!lastLinkMs)       left = "No STT yet";
  else if (!sttUp)       left = "STT link lost";
  else if (now < noteUntil) left = noteText;
  else if (draftActive && sttState != ST_REC && sttState != ST_BUSY) left = "Check draft";
  else switch (sttState) {
    case ST_REC:  left = "* Recording"; break;
    case ST_BUSY: left = "Transcribe " + String((now - stateSince) / 1000) + "s"; break;
    case ST_NONE: left = "Nothing heard"; break;
    default:      left = "Ready"; break;
  }
  bool txPending = ackCount || (inflight && inflNextPart < inflParts);
  if (!radioOk)                                            right = "noRF";
  else if (txPending && (int32_t)(nextTxAllowedMs - now) > 0)
                                                           right = "W" + String((nextTxAllowedMs - now + 999) / 1000) + "s";
  else if (txPending)                                      right = "TX..";
  else if (unread && ((now / 400) & 1))                    right = "NEW!";
  else if (battPct >= 0 && battPct <= 10 && ((now / 500) & 1)) right = "LOW";
  else if (battPct >= 0)                                   right = String(battPct) + "%";
  else                                                     right = nodeName(nodeId);
  if (right.length() > 6) right = right.substring(0, 6);
  if (left.length() > 14) left = left.substring(0, 14);
  // ---- body (blue)
  if (draftActive) {
    // ===== draft view: check before sending
    wrapInto(areaDraft, draftText, 4);
    drawArea(areaDraft, 16 + LINE_H);
    display.fillRect(0, 0, OLED_W, STATUS_H, SSD1306_BLACK);
    display.fillRect(0, 56, OLED_W, 8, SSD1306_BLACK);
    drawHeader(16, "tap=send hold=redo", "", true);
    display.setCursor(0, 56);
    display.print("XIAO hold = discard");
    display.setCursor(0, 4);
    display.print(left);
    display.setCursor(OLED_W - 6 * right.length(), 4);
    display.print(right);
    display.display();
    return;
  }
  if (histCount == 0) {
    display.setCursor(0, 18);
    display.print("Walkie ");
    display.print(nodeName(nodeId));
    if (nodeName(nodeId) != String(nodeId, HEX)) { display.print(" "); display.print(String(nodeId, HEX)); }
    display.setCursor(0, 30);
    display.print("Hold BOOT on the STT");
    display.setCursor(0, 40);
    display.print("board and speak.");
    display.setCursor(0, 52);
    display.printf("%.1fMHz SF%u AES128", LORA_FREQ_HZ / 1e6, LORA_SF);
    display.display();
    return;
  }

  if (viewBack == 0) {
    // ===== split view: last sent (top), last received (bottom)
    int iMe = histNewestOf(true), iThem = histNewestOf(false);
    if (iMe >= 0)   wrapInto(areaMe,   hist[iMe].text, SEC_ROWS);
    if (iThem >= 0) wrapInto(areaThem, hist[iThem].text, SEC_ROWS);

    // text first, then cover what scrolled outside its window, then headers
    if (iMe >= 0)   drawArea(areaMe,   SEC_ME_Y + LINE_H);
    if (iThem >= 0) drawArea(areaThem, SEC_THEM_Y + LINE_H);
    display.fillRect(0, 0, OLED_W, STATUS_H, SSD1306_BLACK);

    String meHead = iMe < 0 ? "Me: -" : "Me: " + statusText(hist[iMe]);
    String meTag  = (iMe >= 0 && hist[iMe].status == MS_DELIVERED) ? String((char)0xFB) : "";
    drawHeader(SEC_ME_Y, meHead, meTag, true);
    if (iMe < 0) { display.setCursor(0, SEC_ME_Y + LINE_H + 4); display.print("(nothing sent yet)"); }

    String thHead = iThem < 0 ? "Them: -" : nodeName(hist[iThem].peer) + " " +
                    String((int)lroundf(hist[iThem].rssi)) + "dBm";
    String thTag  = iThem < 0 ? "" : ago(hist[iThem].when);
    bool blinkOff = unread && ((now / 400) & 1);           // header blinks while unread
    drawHeader(SEC_THEM_Y, thHead, thTag, !blinkOff);
    if (iThem < 0) { display.setCursor(0, SEC_THEM_Y + LINE_H + 4); display.print("(nothing received)"); }
  } else {
    // ===== history view: one message, full height
    int idx = histIndexForView();
    HistMsg &h = hist[idx];
    wrapInto(areaHist, h.text, HIST_ROWS);
    drawArea(areaHist, HIST_Y + LINE_H);
    display.fillRect(0, 0, OLED_W, STATUS_H, SSD1306_BLACK);
    String head = h.me ? "Me: " + statusText(h)
                       : nodeName(h.peer) + " " + String((int)lroundf(h.rssi)) + "dBm";
    drawHeader(HIST_Y, head, String(viewBack) + "/" + String(histCount), true);
  }

  // status bar last (on top of any scrolled text)
  display.setCursor(0, 4);
  display.print(left);
  display.setCursor(OLED_W - 6 * right.length(), 4);
  display.print(right);
  display.display();
}

// ============================================================================
// Radio
int8_t computeTxPower()
{
  float conducted = ERP_LIMIT_DBM + 2.15f - ANTENNA_GAIN_DBI + CABLE_LOSS_DB;
  int8_t p = (int8_t)floorf(conducted);   // round DOWN to stay under the limit
  if (p > 22) p = 22;
  if (p < -9) p = -9;
  return p;
}

bool radioInit()
{
  if (LORA_FREQ_HZ - LORA_BW_HZ / 2 < 917000000UL ||
      LORA_FREQ_HZ + LORA_BW_HZ / 2 > 925000000UL) {
    Serial.println("[radio] frequency outside the SG 917-925 MHz band - radio off");
    return false;
  }
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  txPowerDbm = computeTxPower();

  radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;
  ConfigLoRa_t cfg;
  cfg.frequency       = LORA_FREQ_HZ;
  cfg.bandwidth       = LORA_BW_HZ;
  cfg.spreadingFactor = LORA_SF;
  cfg.codingRate      = LORA_CR;
  cfg.syncWord        = LORA_SYNC_WORD;
  cfg.power           = txPowerDbm;
  cfg.preambleLength  = LORA_PREAMBLE;

  int16_t st = radio.begin(cfg);
  if (st != RADIOLIB_ERR_NONE) { Serial.printf("[radio] begin failed %d\n", st); return false; }
  if ((st = radio.setDio2AsRfSwitch(true)) != RADIOLIB_ERR_NONE) { Serial.printf("[radio] rf switch %d\n", st); return false; }
  radio.setRfSwitchPins(LORA_RXEN, RADIOLIB_NC);
  if ((st = radio.setCurrentLimit(140.0)) != RADIOLIB_ERR_NONE) { Serial.printf("[radio] current limit %d\n", st); return false; }
  if ((st = radio.setCRC(2)) != RADIOLIB_ERR_NONE) { Serial.printf("[radio] crc %d\n", st); return false; }

  radio.setIrqAction(onRadioIrq);
  if ((st = radio.startReceive()) != RADIOLIB_ERR_NONE) { Serial.printf("[radio] startReceive %d\n", st); return false; }
  Serial.printf("[radio] %.3f MHz BW %lu kHz SF%u CR4/%u sync 0x%02X, %d dBm conducted\n",
                LORA_FREQ_HZ / 1e6, (unsigned long)(LORA_BW_HZ / 1000), LORA_SF, LORA_CR,
                LORA_SYNC_WORD, txPowerDbm);
  return true;
}

// ============================================================================
// Encryption: AES-128-GCM over [header | IV | ciphertext | tag]
//   nonce (12 B) = source node ID (2) | 'W' 'T' | IV (8)
//   IV           = random session number chosen at power-up (4) | counter (4)
// The nonce never repeats for one key: the counter goes up with every packet
// sent, and a reboot picks a new random session number. The header is the
// GCM "additional data": readable, but any change makes the tag check fail.
mbedtls_gcm_context gcm;
uint32_t txSession = 0, txCounter = 0;

struct PeerSeen { uint16_t id; uint32_t session, maxCtr; bool used; };
#define PEERS 8
PeerSeen peersSeen[PEERS];

void cryptoInit()
{
  mbedtls_gcm_init(&gcm);
  int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, LORA_KEY, 128);
  if (rc != 0) Serial.printf("[crypto] setkey failed %d\n", rc);
  do { txSession = esp_random(); } while (txSession == 0);
}

static void makeNonce(uint8_t nonce[12], uint16_t src, const uint8_t *iv)
{
  nonce[0] = src & 0xFF; nonce[1] = src >> 8; nonce[2] = 'W'; nonce[3] = 'T';
  memcpy(nonce + 4, iv, PKT_IV);
}

// out[0..PKT_HDR) must already hold the header. Appends IV, ciphertext, tag.
size_t sealPacket(uint8_t *out, const uint8_t *plain, size_t n)
{
  uint8_t *iv = out + PKT_HDR;
  uint32_t ctr = ++txCounter;
  memcpy(iv, &txSession, 4);
  memcpy(iv + 4, &ctr, 4);
  uint8_t nonce[12];
  makeNonce(nonce, nodeId, iv);
  static const uint8_t none = 0;
  int rc = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, n, nonce, sizeof(nonce),
                                     out, PKT_HDR, n ? plain : &none,
                                     out + PKT_HDR + PKT_IV, PKT_TAG,
                                     out + PKT_HDR + PKT_IV + n);
  if (rc != 0) { Serial.printf("[crypto] encrypt failed %d\n", rc); return 0; }
  return PKT_HDR + PKT_IV + n + PKT_TAG;
}

// Returns true and the plaintext if the packet is authentic.
bool openPacket(const uint8_t *buf, size_t len, uint8_t *plain, size_t *n,
                uint32_t *session, uint32_t *ctr)
{
  if (len < PKT_HDR + PKT_IV + PKT_TAG) return false;
  *n = len - PKT_HDR - PKT_IV - PKT_TAG;
  const uint8_t *iv = buf + PKT_HDR;
  uint16_t src = buf[4] | (buf[5] << 8);
  uint8_t nonce[12];
  makeNonce(nonce, src, iv);
  static uint8_t dummy;
  int rc = mbedtls_gcm_auth_decrypt(&gcm, *n, nonce, sizeof(nonce), buf, PKT_HDR,
                                    buf + PKT_HDR + PKT_IV + *n, PKT_TAG,
                                    *n ? buf + PKT_HDR + PKT_IV : &dummy,
                                    *n ? plain : &dummy);
  if (rc != 0) return false;
  memcpy(session, iv, 4);
  memcpy(ctr, iv + 4, 4);
  return true;
}

// Replay check: within one session of a sender, the counter must go up.
// A new session number (the sender rebooted) starts over.
bool freshPacket(uint16_t src, uint32_t session, uint32_t ctr)
{
  int freeSlot = -1;
  for (int i = 0; i < PEERS; i++) {
    if (!peersSeen[i].used) { if (freeSlot < 0) freeSlot = i; continue; }
    if (peersSeen[i].id != src) continue;
    if (peersSeen[i].session != session) {               // sender rebooted
      peersSeen[i].session = session; peersSeen[i].maxCtr = ctr;
      return true;
    }
    if (ctr <= peersSeen[i].maxCtr) return false;        // old packet replayed
    peersSeen[i].maxCtr = ctr;
    return true;
  }
  if (freeSlot < 0) freeSlot = esp_random() % PEERS;     // table full: reuse a slot
  peersSeen[freeSlot] = { src, session, ctr, true };
  return true;
}

void putHeader(uint8_t *b, uint8_t type, uint16_t dst, uint16_t no, uint8_t part, uint8_t parts)
{
  b[0] = PKT_MAGIC0; b[1] = PKT_MAGIC1; b[2] = PKT_VERSION; b[3] = type;
  b[4] = nodeId & 0xFF; b[5] = nodeId >> 8;
  b[6] = dst & 0xFF;    b[7] = dst >> 8;
  b[8] = no & 0xFF;     b[9] = no >> 8;
  b[10] = part;         b[11] = parts;
}

// Send one packet (blocking, ~40-400 ms), then go back to receiving and
// schedule the next allowed transmission (1 % duty cycle).
bool transmitPacket(uint8_t *b, size_t len)
{
  uint32_t toaMs = radio.getTimeOnAir(len) / 1000;
  int16_t st = radio.transmit(b, len);
  radioIrq = false;                                  // TX-done IRQ, not a packet
  radio.startReceive();
  uint32_t gap = (uint32_t)(toaMs * (1.0f / DUTY_CYCLE_LIMIT - 1.0f)) + 1;
  nextTxAllowedMs = millis() + gap;
  lastTxMs = millis();
  redraw = true;
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[radio] transmit failed %d\n", st);
    return false;
  }
  Serial.printf("[radio] sent %u B type %u, airtime %lu ms, next TX allowed in %lu ms\n",
                (unsigned)len, b[3], (unsigned long)toaMs, (unsigned long)gap);
  return true;
}

void queueText(const String &text)
{
  if (text.length() == 0) return;
  int h = histAdd(true, 0, 0, text, 0, MS_QUEUED);
  if (!radioOk) { histSetStatus(h, MS_FAILED); Serial.println("[radio] not available"); return; }
  if (outCount >= OUTQ_LEN) { histSetStatus(h, MS_FAILED); Serial.println("[radio] queue full"); return; }
  OutMsg &o = outq[(outHead + outCount) % OUTQ_LEN];
  o.text = text;
  o.hist = h;
  outCount++;
}

void queueAck(uint16_t to, uint16_t no)
{
  for (int i = 0; i < ackCount; i++) {               // already queued
    AckOut &a = ackq[(ackHead + i) % ACKQ_LEN];
    if (a.to == to && a.no == no) return;
  }
  if (ackCount >= ACKQ_LEN) return;
  ackq[(ackHead + ackCount) % ACKQ_LEN] = { to, no };
  ackCount++;
}

void serviceTx()
{
  if (!radioOk) return;
  uint32_t now = millis();

  // start the next message when nothing is in flight
  if (!inflight && outCount) {
    OutMsg &o = outq[outHead];
    outHead = (outHead + 1) % OUTQ_LEN;
    outCount--;
    inflight = true;
    inflNo = nextMsgNo++;
    if (nextMsgNo == 0) nextMsgNo = 1;
    inflText = o.text;
    inflHist = o.hist;
    size_t len = inflText.length();
    if (len > (size_t)MAX_PARTS * PKT_MAX_TEXT) len = MAX_PARTS * PKT_MAX_TEXT;
    inflParts = (len + PKT_MAX_TEXT - 1) / PKT_MAX_TEXT;
    inflNextPart = 0;
    inflTries = 0;
    hist[inflHist].no = inflNo;
    histSetStatus(inflHist, MS_SENDING);
  }

  // no ACK in time: resend or give up
  if (inflight && inflNextPart >= inflParts && (int32_t)(now - inflAckDeadline) > 0) {
    if (inflTries < MAX_RETRIES) {
      inflTries++;
      inflNextPart = 0;
      hist[inflHist].tries = inflTries;
      histSetStatus(inflHist, MS_WAIT_ACK);
      Serial.printf("[radio] no ACK for message %u - retry %u\n", inflNo, inflTries);
    } else {
      Serial.printf("[radio] message %u not confirmed - giving up\n", inflNo);
      histSetStatus(inflHist, MS_FAILED);
      inflight = false;
    }
  }

  if ((int32_t)(nextTxAllowedMs - now) > 0) return;       // 1 % duty cycle

  uint8_t b[256];
  if (ackCount) {                                          // ACKs first
    AckOut a = ackq[ackHead];
    ackHead = (ackHead + 1) % ACKQ_LEN;
    ackCount--;
    putHeader(b, PKT_ACK, a.to, a.no, 0, 1);
    size_t L = sealPacket(b, nullptr, 0);                  // authenticated, no text
    if (L) transmitPacket(b, L);
    return;
  }
  if (inflight && inflNextPart < inflParts) {
    size_t len = min(inflText.length(), (size_t)MAX_PARTS * PKT_MAX_TEXT);
    size_t off = inflNextPart * PKT_MAX_TEXT;
    size_t n   = min((size_t)PKT_MAX_TEXT, len - off);
    putHeader(b, PKT_TEXT, DST_ALL, inflNo, inflNextPart, inflParts);
    size_t L = sealPacket(b, (const uint8_t *)inflText.c_str() + off, n);
    if (L) transmitPacket(b, L);
    inflNextPart++;
    if (inflNextPart >= inflParts) {
      inflAckDeadline = millis() + ACK_WAIT_MS;
      histSetStatus(inflHist, MS_WAIT_ACK);
    }
  }
}

bool alreadySeen(uint16_t from, uint16_t no)
{
  for (int i = 0; i < SEEN_LEN; i++)
    if (seen[i].from == from && seen[i].no == no) return true;
  return false;
}

void alertNewMessage()
{
  unread = true;
#if BUZZER_PIN >= 0
  tone(BUZZER_PIN, 2700, 80);
#endif
}

void serviceRx()
{
  if (!radioOk || !radioIrq) return;
  radioIrq = false;

  uint8_t buf[256];
  size_t len = radio.getPacketLength();
  if (len > sizeof(buf)) len = sizeof(buf);
  int16_t st = radio.readData(buf, len);
  float rssi = radio.getRSSI();
  radio.startReceive();

  if (st == RADIOLIB_ERR_CRC_MISMATCH) { Serial.println("[radio] CRC error"); return; }
  if (st != RADIOLIB_ERR_NONE)         { Serial.printf("[radio] read failed %d\n", st); return; }
  if (len < PKT_HDR || buf[0] != PKT_MAGIC0 || buf[1] != PKT_MAGIC1) {
    Serial.printf("[radio] ignored foreign packet (%u B)\n", (unsigned)len);
    return;
  }
  if (buf[2] != PKT_VERSION) {
    Serial.printf("[radio] ignored packet version %u (update the other node)\n", buf[2]);
    return;
  }
  uint16_t from = buf[4] | (buf[5] << 8);
  uint16_t dst  = buf[6] | (buf[7] << 8);
  uint16_t no   = buf[8] | (buf[9] << 8);
  uint8_t  part = buf[10], parts = buf[11];
  if (from == nodeId) return;
  if (dst != DST_ALL && dst != nodeId) return;             // not for us

  uint8_t plain[256];
  size_t  plen = 0;
  uint32_t session = 0, ctr = 0;
  if (!openPacket(buf, len, plain, &plen, &session, &ctr)) {
    Serial.printf("[crypto] packet from %X failed authentication (different key, or altered)\n", from);
    noteText = "Wrong key?";
    noteUntil = millis() + 3000;
    redraw = true;
    return;
  }
  if (!freshPacket(from, session, ctr)) {
    Serial.printf("[crypto] replayed packet from %X ignored\n", from);
    return;
  }

  if (buf[3] == PKT_ACK) {
    if (inflight && no == inflNo) {          // also while a resend is under way
      Serial.printf("[radio] message %u delivered to %s (RSSI %.0f dBm)\n",
                    no, nodeName(from).c_str(), rssi);
      histSetStatus(inflHist, MS_DELIVERED, from, rssi);
      inflight = false;
    }
    return;
  }
  if (buf[3] != PKT_TEXT || parts == 0 || part >= parts) return;

  if (alreadySeen(from, no)) {                              // a resend: ACK again only
    if (part == parts - 1) queueAck(from, no);
    return;
  }
  String piece;
  piece.reserve(plen);
  for (size_t i = 0; i < plen; i++) piece += (char)plain[i];

  if (part == 0 || from != rxFrom || no != rxMsgNo) {      // a new message starts
    rxFrom = from; rxMsgNo = no; rxParts = parts; rxGot = 0; rxText = "";
    if (part != 0) rxText = "... ";
  }
  rxText += piece;
  rxGot++;
  if (part == parts - 1) {
    seen[seenNext] = { from, no };
    seenNext = (seenNext + 1) % SEEN_LEN;
    bool complete = (rxGot == parts);
    Serial.printf("[%s] \"%s\"  RSSI %.1f dBm%s\n", nodeName(from).c_str(),
                  rxText.c_str(), rssi, complete ? "" : "  (incomplete)");
    histAdd(false, from, no, rxText, rssi, MS_RECEIVED);
    alertNewMessage();
    if (complete) queueAck(from, no);                       // incomplete -> sender retries
    rxGot = 0;
  }
}

// ============================================================================
// UART link to the STT board
uint8_t xorChecksum(const char *s, size_t n)
{
  uint8_t cs = 0;
  for (size_t i = 0; i < n; i++) cs ^= (uint8_t)s[i];
  return cs;
}

void linkSend(const char *body)
{
  char out[64];
  snprintf(out, sizeof(out), "$%s*%02X\r\n", body, xorChecksum(body, strlen(body)));
  Serial1.print(out);
}

// int parameter: Arduino's auto-generated prototypes can't see the enum
void setState(int s) { sttState = (SttState)s; stateSince = millis(); redraw = true; }

void handleLinkLine(char *line, size_t len)
{
  if (len < 4 || line[0] != '$') return;
  char *star = strrchr(line, '*');
  if (!star || (size_t)(line + len - star) != 3) return;
  uint8_t want = (uint8_t)strtoul(star + 1, nullptr, 16);
  if (want != xorChecksum(line + 1, star - (line + 1))) {
    Serial.printf("[link] checksum error: %s\n", line);
    return;
  }
  *star = 0;
  char *type = line + 1;
  char *c1 = strchr(type, ',');
  if (!c1) return;
  *c1 = 0;
  char *c2 = strchr(c1 + 1, ',');
  const char *text = "";
  if (c2) { *c2 = 0; text = c2 + 1; }
  uint32_t seq = strtoul(c1 + 1, nullptr, 10);
  if (linkSeq && seq != linkSeq + 1 && seq != 1)
    Serial.printf("[link] %lu line(s) lost\n", (unsigned long)(seq - linkSeq - 1));
  linkSeq = seq;
  lastLinkMs = millis();

  String t(type);
  if (t == "STT") {                                // draft confirmed (or old firmware)
    Serial.printf("[ME] \"%s\"\n", text);
    draftActive = false;
    setState(ST_READY);
    viewBack = 0;                                    // show my new message
    queueText(String(text));
  }
  else if (t == "DRAFT") {
    Serial.printf("[DRAFT] \"%s\" - tap to send, hold to re-record\n", text);
    draftActive = true;
    draftText = String(text);
    viewBack = 0;
    setState(ST_READY);
  }
  else if (t == "CANCEL") {
    Serial.println("[DRAFT] discarded");
    draftActive = false;
    noteText = "Discarded";
    noteUntil = millis() + 3000;
    setState(ST_READY);
  }
  else if (t == "REC")   { draftActive = false; setState(ST_REC); }   // re-record
  else if (t == "BUSY")  setState(ST_BUSY);
  else if (t == "NONE")  setState(ST_NONE);
  else if (t == "READY") setState(ST_READY);
  else if (t == "PONG")  redraw = true;
}

void serviceLink()
{
  while (Serial1.available()) {
    char c = (char)Serial1.read();
    if (c == '\n' || c == '\r') {
      if (linkLen) { linkBuf[linkLen] = 0; handleLinkLine(linkBuf, linkLen); linkLen = 0; }
    } else if (linkLen < sizeof(linkBuf) - 1) linkBuf[linkLen++] = c;
    else linkLen = 0;
  }
  if (millis() - lastPingMs > 10000) { lastPingMs = millis(); linkSend("PING"); }
}

void serviceUsb()                         // typed test messages
{
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (usbLen) {
        usbBuf[usbLen] = 0;
        Serial.printf("[ME typed] \"%s\"\n", usbBuf);
        viewBack = 0;
        queueText(String(usbBuf));
        usbLen = 0;
      }
    } else if (usbLen < sizeof(usbBuf) - 1) usbBuf[usbLen++] = c;
  }
}

// ============================================================================
// XIAO BOOT button: short press = older message (first press after a new
// message only clears the alert), hold 1 s = newest.
void serviceButton()
{
  static bool     down = false, longDone = false;
  static uint32_t downAt = 0, lastChange = 0;
  uint32_t now = millis();
  bool pressed = digitalRead(BTN_PIN) == LOW;

  if (pressed != down && now - lastChange > 30) {          // debounce
    lastChange = now;
    down = pressed;
    if (down) { downAt = now; longDone = false; }
    else if (!longDone) {                                  // short press released
      lastBtnActivity = now;
      if (draftActive) { unread = false; redraw = true; return; }  // draft on screen
      if (unread) { unread = false; viewBack = 0; }      // first press: clear alert
      else if (histCount > 0) viewBack = (viewBack + 1) % (histCount + 1);
      redraw = true;
    }
  }
  if (down && !longDone && now - downAt > 1000) {          // long press
    longDone = true;
    lastBtnActivity = now;
    if (draftActive) {                                     // discard the draft
      linkSend("DISCARD");
      noteText = "Discarding...";
      noteUntil = now + 1500;
      Serial.println("[DRAFT] discard requested");
    }
    unread = false;
    viewBack = 0;
    redraw = true;
  }
  if (viewBack > 0 && now - lastBtnActivity > VIEW_TIMEOUT_MS) {
    viewBack = 0;
    redraw = true;
  }
}

// Battery: average 16 readings every 5 s; LiPo voltage -> rough percentage.
void serviceBattery()
{
#if BATT_SENSE
  static uint32_t last = 0;
  if (last && millis() - last < 5000) return;
  last = millis();
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(BATT_PIN);
  battV = mv / 16.0f / 1000.0f * BATT_DIVIDER;
  static const float V[] = { 3.30f, 3.50f, 3.60f, 3.65f, 3.70f, 3.75f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f };
  static const int   P[] = {    0,     5,    12,    20,    30,    40,    50,    65,    80,    90,   100 };
  if (battV < 2.5f) { battPct = -1; return; }              // nothing connected
  int pct = 100;
  for (int i = 1; i < 11; i++)
    if (battV < V[i]) { pct = P[i - 1] + (int)((battV - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1])); break; }
  battPct = constrain(pct, 0, 100);
  redraw = true;
#endif
}

void serviceLed()
{
  // unread: blink 0.4 s on/off; otherwise off (LED is active-low)
  bool on = unread && ((millis() / 400) & 1);
  digitalWrite(USER_LED, on ? LOW : HIGH);
}

// ============================================================================
void setup()
{
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);

  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(USER_LED, OUTPUT);
  digitalWrite(USER_LED, HIGH);                    // off

  uint64_t mac = ESP.getEfuseMac();
  nodeId = (uint16_t)((mac >> 32) & 0xFFFF);
  if (nodeId == 0 || nodeId == DST_ALL) nodeId = 1;

  Wire.begin(OLED_SDA, OLED_SCL);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (!oledOk) Serial.println("[WARN] OLED not found at 0x3C");
  display.cp437(true);
  drawScreen();

  cryptoInit();
  radioOk = radioInit();
  Serial1.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
  Serial.printf("\n=== STT walkie v6 (encrypted, proofread) - node %X (%s) ===\n", nodeId, nodeName(nodeId).c_str());
  Serial.println("Type a line here to send it over LoRa. XIAO BOOT: short = older, hold = newest / discard draft.");
#if BATT_SENSE
  analogSetPinAttenuation(BATT_PIN, ADC_11db);
#endif
  linkSend("PING");
  lastPingMs = millis();
  redraw = true;
}

void loop()
{
  serviceLink();
  serviceUsb();
  serviceRx();
  serviceTx();
  serviceButton();
  serviceLed();
  serviceBattery();

  uint32_t now = millis();
  if (draftActive) {
    if (scrollTick(areaDraft, now)) redraw = true;
  } else if (viewBack == 0) {
    if (scrollTick(areaMe, now))   redraw = true;
    if (scrollTick(areaThem, now)) redraw = true;
  } else if (scrollTick(areaHist, now)) {
    redraw = true;
  }
  static uint32_t lastTick = 0;
  if (now - lastTick > (unread ? 400 : 1000)) { lastTick = now; redraw = true; }
  if (redraw) { redraw = false; drawScreen(); }
  delay(2);
}
