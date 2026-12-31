/*
 * STT walkie-talkie, stage 2: speech -> text -> LoRa -> the other node's OLED.
 *
 * Each node:
 *   ESP32-S3-N16R8 running Whistle (push-to-talk on BOOT, speech -> text)
 *     --UART-->  XIAO ESP32-S3 + Wio-SX1262 + 0.96" SSD1306 OLED  (this sketch)
 *
 * Flash this SAME sketch to both XIAOs: each takes its node ID from its chip's
 * MAC address, nothing to edit per board.
 *
 *   - transcript from the local STT board -> shown as "Me:" and sent over LoRa
 *   - text received over LoRa            -> shown as "Them:" with RSSI
 *   - typing a line in the Serial Monitor (115200) sends it too (radio test
 *     without speaking)
 *
 * Radio: settings from LoRa_P2P_Test (Singapore, IMDA TS SRD row 30c):
 * 923.2 MHz, BW 125 kHz, SF7, CR 4/5, sync 0x12, power for <= 100 mW e.r.p.,
 * duty cycle <= 1 % enforced (messages wait in a queue when needed).
 *
 * Wiring (as stage 1):
 *   N16R8 GPIO17 (TX) -> XIAO D7 / GPIO44 (RX)
 *   N16R8 GPIO18 (RX) <- XIAO D6 / GPIO43 (TX)
 *   N16R8 GND         -- XIAO GND
 *   OLED VCC 3V3, GND, SDA D4 (GPIO5), SCL D5 (GPIO6)
 *   Wio-SX1262 on the B2B connector. ALWAYS attach the LoRa antenna first.
 *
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

#if !defined(RADIOLIB_VERSION_MAJOR) || RADIOLIB_VERSION_MAJOR < 8
#error "This sketch needs RadioLib 8.x - update it in the Library Manager"
#endif

// ===================== SINGAPORE RADIO CONFIGURATION ========================
// (identical to LoRa_P2P_Test: both nodes must use the same values)
static const uint32_t LORA_FREQ_HZ    = 923200000UL;  // 923.2 MHz, inside 917-925
static const uint32_t LORA_BW_HZ      = 125000UL;
static const uint8_t  LORA_SF         = 7;
static const uint8_t  LORA_CR         = 5;            // 4/5
static const uint8_t  LORA_SYNC_WORD  = 0x12;         // private network
static const uint16_t LORA_PREAMBLE   = 8;

static const float ERP_LIMIT_DBM     = 20.0;    // 100 mW e.r.p.
static const float ANTENNA_GAIN_DBI  = 3.0;     // set to YOUR antenna's gain
static const float CABLE_LOSS_DB     = 0.0;
static const float DUTY_CYCLE_LIMIT  = 0.01;    // 1 %

// ===================== XIAO ESP32-S3 + Wio-SX1262 PINS ======================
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

#define LINK_RX_PIN  44            // D7  <- N16R8 GPIO17
#define LINK_TX_PIN  43            // D6  -> N16R8 GPIO18
#define LINK_BAUD    115200

// ============================ LoRa packet ===================================
// [0..1] 'W','T'  [2] version  [3] type  [4..5] source node  [6..7] message
// number  [8] part index  [9] part count  [10..] UTF-8 text
#define PKT_MAGIC0     'W'
#define PKT_MAGIC1     'T'
#define PKT_VERSION    1
#define PKT_TEXT       1
#define PKT_HDR        10
#define PKT_MAX_TEXT   245         // 255-byte SX1262 limit minus header
#define MAX_PARTS      4           // texts up to ~980 bytes
#define TXQ_LEN        8

// ============================== display =====================================
#define BODY_Y       18
#define LINE_H        8
#define TEXT_LINES    4            // under the "Me:" / "Them:" header line
#define LINE_CHARS   21
#define PAGE_MS    2500

SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, SPI);
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
bool oledOk = false, radioOk = false;

volatile bool radioIrq = false;
void IRAM_ATTR onRadioIrq() { radioIrq = true; }

uint16_t nodeId = 0;
int8_t   txPowerDbm = 0;

// ----- STT link state (from stage 1)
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

// ----- what the screen shows: the most recent message (mine or theirs)
bool     shownIsMe  = true;
bool     haveShown  = false;
uint16_t shownFrom  = 0;
float    shownRssi  = 0, shownSnr = 0;
String   lines[40];
int      nLines = 0, page = 0;
uint32_t pageSince = 0;
bool     redraw = true;
uint32_t sentCount = 0, rcvdCount = 0;

// ----- radio TX queue
struct TxPkt { uint8_t data[PKT_HDR + PKT_MAX_TEXT]; size_t len; };
TxPkt    txq[TXQ_LEN];
int      txHead = 0, txCount = 0;
uint32_t nextTxAllowedMs = 0;
uint16_t nextMsgNo = 1;
uint32_t lastTxMs = 0;

// ----- RX reassembly (one message at a time per sender is enough here)
uint16_t rxFrom = 0, rxMsgNo = 0;
uint8_t  rxParts = 0, rxGot = 0;
String   rxText;
uint16_t lastDoneFrom = 0, lastDoneMsg = 0;

// ============================================================================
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

void wrapText(const String &raw)
{
  String text = toDisplayText(raw);
  text.trim();
  nLines = 0;
  String cur;
  int i = 0;
  const int maxL = 40;
  while (i < (int)text.length() && nLines < maxL) {
    int sp = text.indexOf(' ', i);
    String word = text.substring(i, sp < 0 ? text.length() : sp);
    i = sp < 0 ? text.length() : sp + 1;
    if (word.length() == 0) continue;
    while ((int)word.length() > LINE_CHARS && nLines < maxL - 1) {
      if (cur.length()) { lines[nLines++] = cur; cur = ""; }
      lines[nLines++] = word.substring(0, LINE_CHARS);
      word = word.substring(LINE_CHARS);
    }
    if (cur.length() == 0)                                    cur = word;
    else if (cur.length() + 1 + word.length() <= LINE_CHARS) cur += " " + word;
    else { lines[nLines++] = cur; cur = word; }
  }
  if (cur.length() && nLines < maxL) lines[nLines++] = cur;
  page = 0;
  pageSince = millis();
  redraw = true;
}

void showMessage(bool isMe, const String &text, uint16_t from = 0, float rssi = 0, float snr = 0)
{
  shownIsMe = isMe;
  shownFrom = from;
  shownRssi = rssi;
  shownSnr  = snr;
  haveShown = true;
  wrapText(text);
}

// ============================================================================
void drawScreen()
{
  if (!oledOk) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  // ---- status bar (yellow): STT state left, radio state right
  uint32_t now = millis();
  String left, right;
  bool sttUp = lastLinkMs && (now - lastLinkMs < 35000 || sttState == ST_BUSY);
  if (!lastLinkMs)       left = "No STT yet";
  else if (!sttUp)       left = "STT link lost";
  else switch (sttState) {
    case ST_REC:  left = "* Recording"; break;
    case ST_BUSY: left = "Transcribe " + String((now - stateSince) / 1000) + "s"; break;
    case ST_NONE: left = "Nothing heard"; break;
    default:      left = "Ready"; break;
  }
  if (!radioOk)                 right = "noRF";
  else if (txCount && (int32_t)(nextTxAllowedMs - now) > 0)
                                right = "W" + String((nextTxAllowedMs - now + 999) / 1000) + "s";
  else if (txCount)             right = "TX..";
  else if (now - lastTxMs < 1500 && lastTxMs) right = "Sent";
  else                          right = String(nodeId, HEX);
  display.setCursor(0, 4);
  display.print(left);
  display.setCursor(OLED_W - 6 * right.length(), 4);
  display.print(right);

  // ---- body (blue): latest message
  if (!haveShown) {
    display.setCursor(0, BODY_Y);
    display.print("Walkie node ");
    display.print(String(nodeId, HEX));
    display.setCursor(0, BODY_Y + 12);
    display.print("Hold BOOT on the STT");
    display.setCursor(0, BODY_Y + 22);
    display.print("board and speak.");
    display.setCursor(0, BODY_Y + 34);
    display.printf("%.1fMHz SF%u %ddBm", LORA_FREQ_HZ / 1e6, LORA_SF, txPowerDbm);
  } else {
    display.setCursor(0, BODY_Y);
    if (shownIsMe) display.print("Me:");
    else           display.printf("Them %X %ddBm", shownFrom, (int)lroundf(shownRssi));
    int pages = (nLines + TEXT_LINES - 1) / TEXT_LINES;
    for (int k = 0; k < TEXT_LINES; k++) {
      int idx = page * TEXT_LINES + k;
      if (idx >= nLines) break;
      display.setCursor(0, BODY_Y + (k + 1) * LINE_H + 2);
      display.print(lines[idx]);
    }
    if (pages > 1) {
      char pm[8];
      snprintf(pm, sizeof(pm), "%d/%d", page + 1, pages);
      display.setCursor(OLED_W - 6 * strlen(pm), BODY_Y);
      display.print(pm);
    }
  }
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

  radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;   // before begin()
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

// Split the text into packets and queue them.
void queueText(const String &text)
{
  if (!radioOk) { Serial.println("[radio] not available - not sent"); return; }
  size_t len = text.length();
  if (len == 0) return;
  int parts = (len + PKT_MAX_TEXT - 1) / PKT_MAX_TEXT;
  if (parts > MAX_PARTS) { parts = MAX_PARTS; len = MAX_PARTS * PKT_MAX_TEXT; }
  if (txCount + parts > TXQ_LEN) { Serial.println("[radio] queue full - message dropped"); return; }
  uint16_t no = nextMsgNo++;
  for (int p = 0; p < parts; p++) {
    TxPkt &k = txq[(txHead + txCount) % TXQ_LEN];
    size_t off = p * PKT_MAX_TEXT;
    size_t n   = min((size_t)PKT_MAX_TEXT, len - off);
    k.data[0] = PKT_MAGIC0; k.data[1] = PKT_MAGIC1; k.data[2] = PKT_VERSION; k.data[3] = PKT_TEXT;
    k.data[4] = nodeId & 0xFF; k.data[5] = nodeId >> 8;
    k.data[6] = no & 0xFF;     k.data[7] = no >> 8;
    k.data[8] = p;             k.data[9] = parts;
    memcpy(k.data + PKT_HDR, text.c_str() + off, n);
    k.len = PKT_HDR + n;
    txCount++;
  }
  Serial.printf("[radio] queued message %u (%d packet%s)\n", no, parts, parts > 1 ? "s" : "");
  redraw = true;
}

void serviceTx()
{
  if (!radioOk || txCount == 0) return;
  uint32_t now = millis();
  if ((int32_t)(nextTxAllowedMs - now) > 0) return;          // 1 % duty cycle

  TxPkt &k = txq[txHead];
  uint32_t toaMs = radio.getTimeOnAir(k.len) / 1000;
  int16_t st = radio.transmit(k.data, k.len);                  // blocking, ~50-400 ms
  radioIrq = false;                                            // TX-done IRQ, not a packet
  radio.startReceive();

  uint32_t gap = (uint32_t)(toaMs * (1.0f / DUTY_CYCLE_LIMIT - 1.0f)) + 1;
  nextTxAllowedMs = millis() + gap;
  lastTxMs = millis();
  txHead = (txHead + 1) % TXQ_LEN;
  txCount--;
  if (st == RADIOLIB_ERR_NONE) {
    sentCount++;
    Serial.printf("[radio] sent %u B, airtime %lu ms, next allowed in %lu ms\n",
                  (unsigned)k.len, (unsigned long)toaMs, (unsigned long)gap);
  } else {
    Serial.printf("[radio] transmit failed %d\n", st);
  }
  redraw = true;
}

void serviceRx()
{
  if (!radioOk || !radioIrq) return;
  radioIrq = false;

  uint8_t buf[256];
  size_t len = radio.getPacketLength();
  if (len > sizeof(buf)) len = sizeof(buf);
  int16_t st = radio.readData(buf, len);
  float rssi = radio.getRSSI(), snr = radio.getSNR();
  radio.startReceive();

  if (st == RADIOLIB_ERR_CRC_MISMATCH) { Serial.println("[radio] CRC error"); return; }
  if (st != RADIOLIB_ERR_NONE)         { Serial.printf("[radio] read failed %d\n", st); return; }
  if (len < PKT_HDR || buf[0] != PKT_MAGIC0 || buf[1] != PKT_MAGIC1 ||
      buf[2] != PKT_VERSION || buf[3] != PKT_TEXT) {
    Serial.printf("[radio] ignored foreign packet (%u B)\n", (unsigned)len);
    return;
  }
  uint16_t from  = buf[4] | (buf[5] << 8);
  uint16_t no    = buf[6] | (buf[7] << 8);
  uint8_t  part  = buf[8], parts = buf[9];
  if (from == nodeId || parts == 0 || part >= parts) return;
  if (from == lastDoneFrom && no == lastDoneMsg) return;       // duplicate

  String piece;
  piece.reserve(len - PKT_HDR);
  for (size_t i = PKT_HDR; i < len; i++) piece += (char)buf[i];

  if (part == 0 || from != rxFrom || no != rxMsgNo) {          // new message
    if (rxGot && rxGot < rxParts)
      Serial.println("[radio] previous message incomplete (part lost)");
    rxFrom = from; rxMsgNo = no; rxParts = parts; rxGot = 0; rxText = "";
    if (part != 0) rxText = "... ";                            // missed the start
  }
  rxText += piece;
  rxGot++;
  if (part == parts - 1) {
    rcvdCount++;
    lastDoneFrom = from; lastDoneMsg = no;
    Serial.printf("[THEM %X] \"%s\"  RSSI %.1f dBm  SNR %.1f dB\n",
                  from, rxText.c_str(), rssi, snr);
    showMessage(false, rxText, from, rssi, snr);
    rxGot = 0;
  }
}

// ============================================================================
// UART link to the STT board (from stage 1)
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
  if (t == "STT") {
    Serial.printf("[ME] \"%s\"\n", text);
    setState(ST_READY);
    showMessage(true, String(text));
    queueText(String(text));
  }
  else if (t == "REC")   setState(ST_REC);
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

// Typed test messages from the Serial Monitor
void serviceUsb()
{
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (usbLen) {
        usbBuf[usbLen] = 0;
        Serial.printf("[ME typed] \"%s\"\n", usbBuf);
        showMessage(true, String(usbBuf));
        queueText(String(usbBuf));
        usbLen = 0;
      }
    } else if (usbLen < sizeof(usbBuf) - 1) usbBuf[usbLen++] = c;
  }
}

// ============================================================================
void setup()
{
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);

  uint64_t mac = ESP.getEfuseMac();
  nodeId = (uint16_t)((mac >> 32) & 0xFFFF);                   // last 2 MAC bytes
  if (nodeId == 0) nodeId = 1;

  Wire.begin(OLED_SDA, OLED_SCL);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (!oledOk) Serial.println("[WARN] OLED not found at 0x3C");
  display.cp437(true);
  drawScreen();

  radioOk = radioInit();
  Serial1.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
  Serial.printf("\n=== STT walkie stage 2 - node %X ===\n", nodeId);
  Serial.println("Type a line here to send it over LoRa as a test.");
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

  uint32_t now = millis();
  int pages = (nLines + TEXT_LINES - 1) / TEXT_LINES;
  if (pages > 1 && now - pageSince > PAGE_MS) {
    page = (page + 1) % pages;
    pageSince = now;
    redraw = true;
  }
  static uint32_t lastTick = 0;
  if (now - lastTick > 1000) { lastTick = now; redraw = true; }
  if (redraw) { redraw = false; drawScreen(); }
  delay(2);
}
