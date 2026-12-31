/*
 * LoRa point-to-point test for 2x Seeed XIAO ESP32-S3 + Wio-SX1262 kits
 * with a 0.96" SSD1306 128x64 I2C OLED on each node.
 *
 * Flash the SAME sketch to both boards, changing only NODE_ROLE:
 *   board 1: #define NODE_ROLE ROLE_TX   (sends a numbered packet periodically)
 *   board 2: #define NODE_ROLE ROLE_RX   (listens, shows RSSI / SNR / lost packets)
 *
 * Radio settings are fixed for SINGAPORE (IMDA TS SRD Issue 1 Rev 3, Sep 2023,
 * Table 1 row 30c "LPWAN end devices"): 917-925 MHz, <= 100 mW e.r.p.,
 * duty cycle <= 1 %. See README.md for the derivation.
 *
 * Libraries (Arduino Library Manager):
 *   - RadioLib            by Jan Gromes   (v8.x - compile-tested with 8.0.0)
 *   - Adafruit SSD1306    by Adafruit     (pulls in Adafruit GFX + BusIO)
 *
 * Board: "XIAO_ESP32S3" (esp32 by Espressif core), USB CDC On Boot: Enabled.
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

// ============================== NODE ROLE ===================================
#define ROLE_TX 1
#define ROLE_RX 2
#define NODE_ROLE ROLE_TX          // <-- change to ROLE_RX for the second board

// ===================== SINGAPORE RADIO CONFIGURATION ========================
// Frequency: must stay inside 917-925 MHz (incl. the whole 125 kHz channel).
// 923.2 MHz is the first AS923 channel, the plan used by LoRaWAN/TTN in Singapore.
static const uint32_t LORA_FREQ_HZ    = 923200000UL;  // 923.2 MHz
static const uint32_t LORA_BW_HZ      = 125000UL;     // 125 kHz channel
static const float    LORA_FREQ_MHZ   = LORA_FREQ_HZ / 1e6f;   // for display only
static const float    LORA_BW_KHZ     = LORA_BW_HZ / 1e3f;     // for display only
static const uint8_t  LORA_SF         = 7;       // 7 = fast bench test; 9-12 = longer range, more airtime
static const uint8_t  LORA_CR         = 5;       // coding rate 4/5
static const uint8_t  LORA_SYNC_WORD  = 0x12;    // private network (not LoRaWAN 0x34)
static const uint16_t LORA_PREAMBLE   = 8;

// Power: IMDA limit for LoRa end devices is 100 mW e.r.p. = 20 dBm e.r.p.
// e.i.r.p. = e.r.p. + 2.15 dB  ->  22.15 dBm e.i.r.p.
// Conducted power allowed = 22.15 - antenna gain (dBi) + cable loss (dB).
static const float ERP_LIMIT_DBM     = 20.0;    // 100 mW e.r.p.
static const float ANTENNA_GAIN_DBI  = 3.0;     // set to YOUR antenna's gain (kit antenna: assume 2-3 dBi)
static const float CABLE_LOSS_DB     = 0.0;     // U.FL pigtail loss, 0 if unknown (conservative)
static const float DUTY_CYCLE_LIMIT  = 0.01;    // 1 % (IMDA, LPWAN end devices)

// Desired transmit interval. The sketch automatically stretches it if needed
// so that the 1 % duty cycle is never exceeded.
static const uint32_t TX_INTERVAL_MS = 10000;

// ===================== XIAO ESP32-S3 + Wio-SX1262 PINS ======================
// (B2B connector; same mapping as Meshtastic's seeed_xiao_s3 variant)
#define LORA_SCK    7
#define LORA_MISO   8
#define LORA_MOSI   9
#define LORA_NSS   41
#define LORA_DIO1  39
#define LORA_RST   42
#define LORA_BUSY  40
#define LORA_RXEN  38               // RF switch RX enable (DIO2 handles TX side)
// The module's TCXO is powered at 1.8 V from DIO3 (set in setup()).

// OLED on the XIAO default I2C pins: SDA = D4 (GPIO5), SCL = D5 (GPIO6)
#define OLED_SDA    5
#define OLED_SCL    6
#define OLED_ADDR   0x3C            // most 0.96" modules; try 0x3D if blank
#define OLED_W    128
#define OLED_H     64

// ============================================================================
SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, SPI);
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
bool oledOk = false;

volatile bool radioIrq = false;
void IRAM_ATTR onRadioIrq() { radioIrq = true; }

int8_t   txPowerDbm   = 0;
uint32_t packetCount  = 0;      // TX: packets sent / RX: packets received
uint32_t lastSeq      = 0;      // RX only
uint32_t lostPackets  = 0;      // RX only
bool     haveLastSeq  = false;  // RX only

// ---------------------------------------------------------------------------
// OLED helper. On yellow/blue modules the top 16 rows are yellow, so the
// title goes there and the data goes in the blue area below.
void showScreen(const String& title, const String& l1, const String& l2 = "",
                const String& l3 = "", const String& l4 = "") {
  if (!oledOk) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 4);  display.print(title);
  display.setCursor(0, 18); display.print(l1);
  display.setCursor(0, 30); display.print(l2);
  display.setCursor(0, 42); display.print(l3);
  display.setCursor(0, 54); display.print(l4);
  display.display();
}

void haltWithError(const char* what, int16_t code) {
  Serial.printf("[ERROR] %s failed, RadioLib code %d\n", what, code);
  showScreen("ERROR", what, "code " + String(code), "check antenna/pins");
  while (true) delay(1000);
}

int8_t computeTxPower() {
  float conducted = ERP_LIMIT_DBM + 2.15f - ANTENNA_GAIN_DBI + CABLE_LOSS_DB;
  int8_t p = (int8_t)floorf(conducted);   // round DOWN to stay under the limit
  if (p > 22) p = 22;                     // SX1262 maximum
  if (p < -9) p = -9;                     // SX1262 minimum
  return p;
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);  // don't block without USB

  // --- OLED ---
  Wire.begin(OLED_SDA, OLED_SCL);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (!oledOk) Serial.println("[WARN] OLED not found at 0x3C - continuing without display");
  showScreen("LoRa P2P test", "Starting radio...");

  // --- Sanity check: whole channel must be inside 917-925 MHz ---
  if (LORA_FREQ_HZ - LORA_BW_HZ / 2 < 917000000UL ||
      LORA_FREQ_HZ + LORA_BW_HZ / 2 > 925000000UL) {
    haltWithError("Freq outside SG band", -1);
  }

  // --- Radio ---
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  txPowerDbm = computeTxPower();

  radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;  // must be set before begin()
  ConfigLoRa_t cfg;
  cfg.frequency       = LORA_FREQ_HZ;
  cfg.bandwidth       = LORA_BW_HZ;
  cfg.spreadingFactor = LORA_SF;
  cfg.codingRate      = LORA_CR;
  cfg.syncWord        = LORA_SYNC_WORD;
  cfg.power           = txPowerDbm;
  cfg.preambleLength  = LORA_PREAMBLE;

  int16_t st = radio.begin(cfg);
  if (st != RADIOLIB_ERR_NONE) haltWithError("radio.begin", st);

  st = radio.setDio2AsRfSwitch(true);
  if (st != RADIOLIB_ERR_NONE) haltWithError("setDio2AsRfSwitch", st);
  radio.setRfSwitchPins(LORA_RXEN, RADIOLIB_NC);

  st = radio.setCurrentLimit(140.0);
  if (st != RADIOLIB_ERR_NONE) haltWithError("setCurrentLimit", st);

  st = radio.setCRC(2);   // 16-bit CRC: corrupted packets are rejected
  if (st != RADIOLIB_ERR_NONE) haltWithError("setCRC", st);

  Serial.println("=== LoRa P2P test (Singapore settings) ===");
  Serial.printf("Role      : %s\n", NODE_ROLE == ROLE_TX ? "TX" : "RX");
  Serial.printf("Frequency : %.3f MHz  BW %.0f kHz  SF%u  CR4/%u  sync 0x%02X\n",
                LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR, LORA_SYNC_WORD);
  Serial.printf("TX power  : %d dBm conducted (antenna %.1f dBi -> %.1f dBm e.r.p., limit %.1f)\n",
                txPowerDbm, ANTENNA_GAIN_DBI,
                txPowerDbm + ANTENNA_GAIN_DBI - CABLE_LOSS_DB - 2.15f, ERP_LIMIT_DBM);

#if NODE_ROLE == ROLE_RX
  radio.setIrqAction(onRadioIrq);
  st = radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) haltWithError("startReceive", st);
  showScreen("RX  " + String(LORA_FREQ_MHZ, 1) + "MHz",
             "SF" + String(LORA_SF) + " BW" + String((int)LORA_BW_KHZ),
             "Waiting for packets");
#else
  showScreen("TX  " + String(LORA_FREQ_MHZ, 1) + "MHz",
             "SF" + String(LORA_SF) + " BW" + String((int)LORA_BW_KHZ),
             "Pwr " + String(txPowerDbm) + " dBm");
#endif
}

// ---------------------------------------------------------------------------
#if NODE_ROLE == ROLE_TX
void loop() {
  static uint32_t nextTxAt = 0;
  if ((int32_t)(millis() - nextTxAt) < 0) { delay(5); return; }

  packetCount++;
  char msg[48];
  snprintf(msg, sizeof(msg), "SG#%lu up=%lus",
           (unsigned long)packetCount, (unsigned long)(millis() / 1000));
  size_t len = strlen(msg);

  // Time-on-air in microseconds -> enforce 1 % duty cycle
  uint32_t toaMs = radio.getTimeOnAir(len) / 1000;
  uint32_t minGapMs = (uint32_t)(toaMs * (1.0f / DUTY_CYCLE_LIMIT - 1.0f)) + 1;
  uint32_t gapMs = max(TX_INTERVAL_MS, minGapMs);

  int16_t st = radio.transmit((uint8_t*)msg, len);
  if (st == RADIOLIB_ERR_NONE) {
    Serial.printf("[TX] \"%s\"  %u B  airtime %lu ms  next in %lu ms\n",
                  msg, (unsigned)len, (unsigned long)toaMs, (unsigned long)gapMs);
    showScreen("TX  " + String(LORA_FREQ_MHZ, 1) + "MHz",
               String(msg),
               "Airtime " + String(toaMs) + " ms",
               "Pwr " + String(txPowerDbm) + " dBm",
               "Next in " + String(gapMs / 1000) + " s");
  } else {
    Serial.printf("[TX] failed, code %d\n", st);
    showScreen("TX ERROR", "code " + String(st));
  }
  nextTxAt = millis() + gapMs;
}

#else  // ROLE_RX
void loop() {
  if (!radioIrq) { delay(5); return; }
  radioIrq = false;

  uint8_t buf[256];
  size_t len = radio.getPacketLength();
  if (len > sizeof(buf) - 1) len = sizeof(buf) - 1;
  int16_t st = radio.readData(buf, len);

  if (st == RADIOLIB_ERR_NONE) {
    buf[len] = '\0';
    packetCount++;
    float rssi = radio.getRSSI();
    float snr  = radio.getSNR();

    // Count gaps in the sequence number to estimate packet loss
    unsigned long seq = 0;
    if (sscanf((char*)buf, "SG#%lu", &seq) == 1) {
      if (haveLastSeq && seq > lastSeq + 1) lostPackets += seq - lastSeq - 1;
      if (haveLastSeq && seq <= lastSeq) lostPackets = 0;   // TX was reset
      lastSeq = seq; haveLastSeq = true;
    }

    Serial.printf("[RX] \"%s\"  RSSI %.1f dBm  SNR %.1f dB  rx=%lu lost=%lu\n",
                  (char*)buf, rssi, snr,
                  (unsigned long)packetCount, (unsigned long)lostPackets);
    showScreen("RX  " + String(LORA_FREQ_MHZ, 1) + "MHz",
               String((char*)buf),
               "RSSI " + String(rssi, 1) + " dBm",
               "SNR  " + String(snr, 1) + " dB",
               "Rx " + String(packetCount) + "  Lost " + String(lostPackets));
  } else if (st == RADIOLIB_ERR_CRC_MISMATCH) {
    Serial.println("[RX] CRC error (corrupted packet)");
  } else {
    Serial.printf("[RX] readData failed, code %d\n", st);
  }

  radio.startReceive();   // back to listening
}
#endif
