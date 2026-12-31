// Types used by xiao_stt_walkie_v6.ino. They live in a header so they are
// known before the function prototypes the Arduino IDE generates.
#pragma once
#include <Arduino.h>

enum MsgStatus { MS_QUEUED, MS_SENDING, MS_WAIT_ACK, MS_DELIVERED, MS_FAILED, MS_RECEIVED };

struct HistMsg {
  bool      me;
  uint16_t  peer;        // sender (Them) or who ACKed (Me)
  uint16_t  no;          // message number (Me: ours, Them: theirs)
  String    text;
  float     rssi;
  uint8_t   status;
  uint8_t   tries;
  uint32_t  when;        // millis()
};

// One scrolling text area: the wrapped lines of a message and its scroll state
#define WRAP_MAX 40
struct TextArea {
  String   src;                    // message text the lines were made from
  String   lines[WRAP_MAX];
  int      n = 0;
  int      rows = 2;               // visible rows
  int      scrollPx = 0;
  uint8_t  phase = 0;              // 0 pause at start, 1 scrolling, 2 pause at end
  uint32_t phaseSince = 0, lastStep = 0;
};
