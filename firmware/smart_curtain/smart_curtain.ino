// Smart Curtains firmware v4.1f · protocol v4.1 = v4 + calibration from the app (see 05_final_project/lorawan/PROTOCOL.md)
// v4.1b: radio watchdog. When the RN2483 stops answering, re-sync its baud rate, else reset it and rejoin.
// v4.1c (27 Nov): buttons rewired (UP D5, STOP D4, DOWN D3). Power saving: the CPU sleeps (Idle mode) between
//   loop passes while the motor stands still, unused parts of the chip are switched off, the ADC is on only while reading.
// v4.1d (27 Nov, for testing): on the USB link, automatic mode decides every 5 s (5 min on LoRa) and the
//   airtime budget is off (it only matters on the radio).
// v4.1e (2 Dec): optional "real product" build for the power measurement (power/POWER_ANALYSIS.md), compiled with
//   -DCLASS_A_BUILD=1: Class A, a state uplink every 5 min, the radio sleeps ("sys sleep") between uplinks. App
//   commands can only arrive right after an uplink, and only if "Supports class C" is unticked on the TTN end device.
//   The default build (Class C) is the demo firmware and behaves exactly like v4.1d.
// v4.1f (2 Dec): the Class A build = the "real product": while the radio sleeps, the CPU goes into deep sleep
//   (power-down, ~µA) instead of idle sleep. The watchdog wakes it every 8 s (light readings, decisions, the 5-min
//   check-in); a button or the USB serial line wakes it at once. millis() is moved on 8 s per watchdog wake-up
//   (±10 %). No "#L" line in this build. Deep sleep needs Class A: in Class C a downlink can arrive at any moment and
//   waking from deep sleep would lose its first bytes, so the demo build keeps idle sleep.
// Board: Arduino Pro Mini 3.3 V / 8 MHz. Wiring (27 Nov; otherwise as in the 08_Curtain_Controller reference):
//   A0 outdoor LDR · A1 indoor LDR · buttons UP D5, DOWN D3, STOP D4 (HIGH = pressed, external pull-downs)
//   ULN2003 IN1..IN4 on D6..D9 · RN2483 TX → D10, RX ← D11, RST D12 · no home switch: calibrate with the buttons
// Calibration (started by the app's "calibrate" downlink, "CAL" over USB, or any button while uncalibrated):
//   DOWN runs the motor until STOP = the bottom, then UP runs it until STOP = the top. DOWN/UP can correct in between.
//
// The protocol bytes (FPort 1) travel over one of two links, chosen with "LINK U|L" over USB and saved in EEPROM:
//   USB  (test): PC → Arduino "DL <hex>", Arduino → PC "UL <hex>", 9600 baud. The radio is held in reset.
//   LoRa (live): the RN2483 joins TTN (OTAA, Class C when its firmware supports it) and carries the same bytes.
// Always on USB, whichever link is active:
//   "#..." debug lines (never sent over LoRa). "#R ..." = radio status, "#R> ..." = raw RN2483 reply.
//   Test-only input: "BTN U|D|S" (virtual button), "TICK <seconds>" (decision interval; default 5 s on USB,
//   300 s on LoRa), "CAL" (start calibration),
//   "STATE", "LINK U|L", "RADIO <command>" (raw RN2483 command while joined, e.g. "RADIO mac get dr")
#include <EEPROM.h>
#include <SoftwareSerial.h>
#include <avr/power.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#ifndef CLASS_A_BUILD
#define CLASS_A_BUILD 0                        // 1 = the "real product" build: Class A + deep sleep (v4.1e/f above)
#endif
#if __has_include("Credentials.h")
#include "Credentials.h"                       // appEui, appKey for the OTAA join (private: not in the hand-in zip)
const bool HAVE_KEYS = true;
#else
#include "Credentials.example.h"               // dummy keys: USB works, the LoRaWAN join will be refused
const bool HAVE_KEYS = false;
#endif

// ---------- hardware ----------
const byte PIN_OUT = A0, PIN_IN = A1;
const byte BTN[3] = {5, 3, 4};                 // UP, DOWN, STOP (rewired 27 Nov)
const byte COIL[4] = {6, 7, 8, 9};
const byte PHASES[8] = {1, 3, 2, 6, 4, 12, 8, 9};
const int UP_SIGN = 1;                         // set to -1 if UP turns the motor the wrong way
const unsigned long STEP_US = 3000;            // 28BYJ-48 half-step period
const byte RADIO_RX = 10, RADIO_TX = 11, RADIO_RST = 12;

// ---------- protocol ----------
enum { R_HEARTBEAT, R_STARTUP, R_BUTTON, R_APP, R_AUTO, R_SCHEDULE, R_CALIBRATED, R_REJECTED };
enum { C_POSITION = 1, C_MODE = 2, C_AUTO = 3, C_SCHEDULE = 4, C_CALIBRATE = 5 };
enum { F_AUTO = 1, F_MOVING = 2, F_CAL = 4, F_DAY = 8, F_CALIBRATING = 128 };  // uplink flags; bits 4-6 = auto config
enum { A_SUN_OPEN = 1, A_SUN_CLOSE = 2, A_MAINTAIN = 4 };      // auto config bits (downlink AUTO byte 2), saved
enum { A_AUTOMATIC = 8, A_DAY = 16, A_SET_MODE = 32, A_SET_DAY = 64 };  // v4: mode and day in the same downlink
enum { LINK_USB = 0, LINK_LORA = 1 };
const unsigned long HEARTBEAT_MS = 3600000UL;
// Class A only: a downlink can only arrive right after an uplink. The Class A build checks in every 5 min
// (288 × 51 ms = 14.7 s of TTN's 30 s/day at SF7); the Class C fallback (old radio firmware) every minute.
const unsigned long POLL_MS = CLASS_A_BUILD ? 300000UL : 60000UL;
const int DEADBAND = 5;                        // % indoor light error ignored by "maintain light"
const int MAX_STEP = 25;                       // max % of travel per decision
const long MIN_TRAVEL = 200;                   // calibration: top must be at least this many steps above the bottom

// ---------- saved state (EEPROM, written only when bytes change) ----------
struct Saved {
  byte magic, autoMode, config, target, thrOpen, thrClose, lastId, dayOpen;
  long travel, pos;                            // steps; pos 0 = fully down (closed), travel = fully up (open)
  byte link;                                   // LINK_USB or LINK_LORA
} st;
const byte MAGIC = 0xC3;
void save() { EEPROM.put(0, st); }

// ---------- motor ----------
int dir = 0;
byte phase = 0, moveReason = R_BUTTON;
long goal = 0;
unsigned long lastStep = 0;
byte calStep = 0;                              // calibration: 0 off, 1 looking for the bottom, 2 looking for the top

// ---------- light ----------
unsigned long tickMs = 300000UL, tickStart = 0, lastSample = 0, sumOut = 0, sumIn = 0;
unsigned int samples = 0, liveOut = 0, liveIn = 0;
byte outPct = 0, inPct = 0;                    // light averaged over the last tick, 0-100 %
bool openArmed = true;                         // sun-open waits for darkness after any close

// The decision interval (tick) follows the link: 5 min on LoRa (real use: calm, saves airtime), 5 s on USB
// (bench testing: automatic mode reacts at once). "TICK <s>" overrides it until the next link change or reset.
const unsigned long TICK_LORA_MS = 300000UL, TICK_USB_MS = 5000UL;
void setTick(unsigned long ms) { tickMs = ms; tickStart = millis(); sumOut = sumIn = samples = 0; }
void tickForLink() { setTick(st.link == LINK_USB ? TICK_USB_MS : TICK_LORA_MS); }

// ---------- uplink + budget guard ----------
long allowance = 3000;                         // ms of airtime; refills at 30 s/day
int costMs = 51;                               // 4-byte uplink: 51 ms at SF7, 165 ms at SF9
unsigned long lastRefill = 0, lastSent = 0;
bool havePending = false;
byte pendingReason = 0, lastReplyReason = R_APP;
byte up[4], upSent[4], upTries = 0;            // LoRa: the latest state waiting for the radio (newer replaces older)
bool upReady = false;

byte pct(unsigned int adc) { return (adc * 100UL + 511) / 1023; }
bool calibrated() { return st.travel > 0 && !calStep; }
byte positionClosed() {                        // UI convention: 0 = fully open, 100 = fully closed, 255 = unknown
  if (calStep == 2) return 100;                // calibrating: bottom found (the app shows step 2)
  if (!calibrated()) return 255;
  return 100 - (st.pos * 100 + st.travel / 2) / st.travel;
}
long stepsFor(byte closedPct) { return (st.travel * (100 - closedPct) + 50) / 100; }

void toHex(const byte *b, byte n, char *out) {
  const char hex[] = "0123456789ABCDEF";
  for (byte i = 0; i < n; i++) { out[2 * i] = hex[b[i] >> 4]; out[2 * i + 1] = hex[b[i] & 15]; }
  out[2 * n] = 0;
}
byte hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return 255;
}
byte parseHex(const char *p, byte *b, byte max) {          // returns the byte count, 0 on bad hex
  byte n = 0;
  for (; p[0] && p[1] && n < max; p += 2) {
    byte h = hexVal(p[0]), l = hexVal(p[1]);
    if (h > 15 || l > 15) return 0;
    b[n++] = h * 16 + l;
  }
  return n;
}

void sendState(byte reason, bool force) {
  bool radio = st.link == LINK_LORA;                           // the airtime budget only matters on the radio
  if (radio && !force && allowance < costMs) { havePending = true; pendingReason = reason; return; }
  if (radio) allowance -= costMs;
  havePending = false;
  lastSent = millis();
  byte f = (st.autoMode ? F_AUTO : 0) | (dir ? F_MOVING : 0) | (calibrated() ? F_CAL : 0) |
           (st.dayOpen ? F_DAY : 0) | (st.config << 4) | (calStep ? F_CALIBRATING : 0);
  byte b[4] = {st.lastId, reason, f, positionClosed()};
  if (st.link == LINK_LORA) { memcpy(up, b, 4); upReady = true; upTries = 0; return; }   // the radio sends it
  char h[9];
  toHex(b, 4, h);
  Serial.print(F("UL ")); Serial.println(h);
}
void sendState(byte reason) { sendState(reason, false); }

void coilsOff() { for (byte i = 0; i < 4; i++) digitalWrite(COIL[i], LOW); }
void halt() { dir = 0; goal = st.pos; coilsOff(); }
void go(long dest, byte reason) {
  if (!calStep) dest = constrain(dest, 0L, st.travel);
  goal = dest;
  moveReason = reason;
  dir = (goal > st.pos) - (goal < st.pos);
  if (!dir) coilsOff();                        // a new goal at the current spot stops the motor
  lastStep = micros();
}

void serviceMotor() {
  if (!dir || micros() - lastStep < STEP_US) return;
  lastStep = micros();
  phase = (phase + 8 + dir * UP_SIGN) % 8;
  for (byte i = 0; i < 4; i++) digitalWrite(COIL[i], (PHASES[phase] >> i) & 1);
  st.pos += dir;
  if (st.pos == goal) {
    halt();
    if (!calStep) { save(); sendState(moveReason, moveReason == R_APP || moveReason == R_SCHEDULE); }
  }
}

// ---------- automatic mode: runs on every tick and right after a settings change ----------
void decide(byte reason) {
  if (!st.autoMode || !calibrated()) return;
  if (outPct < st.thrClose) openArmed = true;
  if (!st.dayOpen && (st.config & A_SUN_OPEN) && openArmed && outPct > st.thrOpen) { st.dayOpen = 1; reason = R_AUTO; }
  else if (st.dayOpen && (st.config & A_SUN_CLOSE) && outPct < st.thrClose) { st.dayOpen = 0; openArmed = false; reason = R_AUTO; }
  long dest;
  if (!st.dayOpen) dest = 0;                                   // night: closed
  else if (st.config & A_MAINTAIN) {                           // day + maintain: nudge toward target
    int err = (int)st.target - (int)inPct;                     // > 0: too dark → open more
    dest = abs(err) <= DEADBAND ? st.pos : st.pos + st.travel * constrain(err, -MAX_STEP, MAX_STEP) / 100;
  } else dest = st.travel;                                     // day: fully open
  dest = constrain(dest, 0L, st.travel);
  if (dest == st.pos) halt();                                  // stay here (stops a move under way)
  else if (dest != goal) go(dest, reason);                     // new goal (changes course mid-move)
  save();
}

// ---------- buttons ----------
bool raw[3], stable[3];
unsigned long changedAt[3];

void startCalibration() {                                     // forget the old ends; the buttons set new ones
  halt();
  calStep = 1; st.travel = 0; st.pos = 0; st.autoMode = 0; save();
  Serial.println(F("# Calibrating: DOWN to the bottom, then STOP"));
}

void calibrationPress(byte b) {                               // 0 UP, 1 DOWN, 2 STOP
  if (!calStep) {                                             // uncalibrated: any button starts calibration
    startCalibration();
    sendState(R_BUTTON, true);
    if (b == 2) return;
  }
  if (b == 0) go(st.pos + 2000000L, R_CALIBRATED);            // UP: run until STOP
  else if (b == 1) go(calStep == 1 ? st.pos - 2000000L : 0, R_CALIBRATED);   // DOWN: run (step 2: not below the bottom)
  else {                                                      // STOP: this is the end we were looking for
    halt();
    if (calStep == 1) {
      st.pos = 0; goal = 0; calStep = 2;
      Serial.println(F("# Bottom set: UP to the top, then STOP"));
      sendState(R_BUTTON, true);
    } else if (st.pos >= MIN_TRAVEL) {
      st.travel = st.pos; calStep = 0; save();
      Serial.print(F("# Calibrated: travel steps ")); Serial.println(st.travel);
      sendState(R_CALIBRATED, true);
    } else Serial.println(F("# Too short: UP to the top first, then STOP"));
  }
}

void press(byte b) {                                           // 0 UP, 1 DOWN, 2 STOP
  Serial.print(F("#B ")); Serial.println("UDS"[b]);
  if (!calibrated()) { calibrationPress(b); return; }
  bool modeChanged = st.autoMode;
  st.autoMode = 0;                                             // the person at the window wins
  if (b == 2) { halt(); save(); sendState(R_BUTTON); return; }
  long dest = b == 0 ? st.travel : 0;
  if (dest == st.pos) { save(); if (modeChanged) sendState(R_BUTTON); return; }
  go(dest, R_BUTTON);
}

void serviceButtons() {
  for (byte i = 0; i < 3; i++) {
    bool v = digitalRead(BTN[i]);
    if (v != raw[i]) { raw[i] = v; changedAt[i] = millis(); }
    if (v != stable[i] && millis() - changedAt[i] >= 30) { stable[i] = v; if (v) press(i); }
  }
}

// ---------- downlinks (from either link) ----------
void downlink(const byte *b, byte n) {
  if (n < 3 || b[0] == 0) return;
  byte id = b[0], type = b[1];
  if (id == st.lastId) { sendState(lastReplyReason, true); return; }   // duplicate: repeat the reply only
  bool ok;
  switch (type) {
    case C_POSITION: ok = n == 3 && b[2] <= 100 && calibrated(); break;
    case C_MODE:     ok = n == 3 && b[2] <= 1; break;
    case C_AUTO:     ok = n == 6 && b[2] < 128 && b[3] <= 100 && b[4] <= 100 && b[5] < b[4]; break;
    case C_SCHEDULE: ok = n == 3 && b[2] <= 1; break;
    case C_CALIBRATE: ok = n == 3 && b[2] == 1; break;
    default:         ok = false;
  }
  st.lastId = id;
  if (!ok) { lastReplyReason = R_REJECTED; save(); sendState(R_REJECTED, true); return; }
  lastReplyReason = type == C_SCHEDULE ? R_SCHEDULE : R_APP;
  switch (type) {
    case C_POSITION:
      st.autoMode = 0;
      go(stepsFor(b[2]), R_APP);                 // reply below says "moving" if the motor will run
      break;
    case C_MODE:
      st.autoMode = b[2];
      break;
    case C_AUTO:
      st.config = b[2] & 7; st.target = b[3]; st.thrOpen = b[4]; st.thrClose = b[5];
      openArmed = true;
      if (b[2] & A_SET_MODE) st.autoMode = (b[2] & A_AUTOMATIC) != 0;
      if (b[2] & A_SET_DAY) { st.dayOpen = (b[2] & A_DAY) != 0; if (!st.dayOpen) openArmed = false; }
      break;
    case C_SCHEDULE:
      st.dayOpen = b[2] == 0;
      if (!st.dayOpen) openArmed = false;
      break;
    case C_CALIBRATE:
      startCalibration();                        // the reply says "calibrating", position unknown
      break;
  }
  if (type != C_POSITION) decide(lastReplyReason);   // also mid-move: the newest command wins
  save();
  sendState(lastReplyReason, true);              // "got it", with "moving" if the motor is about to run
}

// ---------- RN2483 LoRaWAN link (live) ----------
// One command at a time, written one character per loop pass, so the motor and buttons never wait for the radio.
SoftwareSerial radio(RADIO_RX, RADIO_TX);
enum { RS_OFF, RS_RESET, RS_BOOT, RS_BAUD, RS_SETUP, RS_JOINING, RS_RETRY, RS_IDLE, RS_TX, RS_TX_WAIT, RS_RAW,
       RS_RESYNC, RS_RESYNC_CHECK,                       // watchdog: the radio stopped answering
       RS_SLEEP };                                       // Class A build: the radio sleeps between uplinks
byte rs = RS_OFF, setupStep = 0, dr = 5, joinFails = 0;
bool classC = false, waking = false;                     // waking: the re-sync below is a wake-up from "sys sleep"
unsigned long rsSince = 0, txAfter = 0;
char rIn[64], rOut[64], hweui[17];
byte rInLen = 0, rOutLen = 0, rOutPos = 0;
unsigned int deepSleeps = 0;                             // Class A build: deep-sleep wake-ups since the radio last woke

void enter(byte s) { rs = s; rsSince = millis(); }
void radioCmd(const __FlashStringHelper *cmd, const char *arg, byte next) {
  strcpy_P(rOut, (PGM_P)cmd);
  strncat(rOut, arg, sizeof(rOut) - 3 - strlen(rOut));
  strcat(rOut, "\r\n");
  rOutLen = strlen(rOut); rOutPos = 0;
  enter(next);
}

void radioStart() {                                          // hardware reset, then auto-baud, then the join script
  pinMode(RADIO_RST, OUTPUT); digitalWrite(RADIO_RST, LOW);
  rOutLen = rOutPos = rInLen = 0; classC = false; waking = false;
  enter(RS_RESET);
  Serial.println(F("#R starting"));
}
void radioStop() {                                           // USB link: keep the radio silent in reset
  radio.end();
  pinMode(RADIO_RST, OUTPUT); digitalWrite(RADIO_RST, LOW);
  rs = RS_OFF; upReady = false;
}
void printLink() { Serial.println(st.link == LINK_LORA ? F("#R link lora") : F("#R link usb")); }

void rejoinLater(const char *why) {
  Serial.print(F("#R failed ")); Serial.print(why); Serial.println(F(", retry in 30 s"));
  joinFails++;
  dr = joinFails & 1 ? 3 : 5;                                // alternate SF7 / SF9 in case the gateway is far
  enter(RS_RETRY);
}

void setupSend() {
  char n[4];
  switch (setupStep) {
    case 0: radioCmd(F("sys get ver"), "", RS_SETUP); break;
    case 1: radioCmd(F("sys get hweui"), "", RS_SETUP); break;
    case 2: radioCmd(F("mac reset 868"), "", RS_SETUP); break;
    case 3: radioCmd(F("mac set deveui "), hweui, RS_SETUP); break;
    case 4: radioCmd(F("mac set appeui "), appEui, RS_SETUP); break;
    case 5: radioCmd(F("mac set appkey "), appKey, RS_SETUP); break;
    case 6: itoa(dr, n, 10); radioCmd(F("mac set dr "), n, RS_SETUP); break;
    case 7: radioCmd(F("mac set rx2 3 869525000"), "", RS_SETUP); break;   // TTN EU868 RX2: SF9
#if CLASS_A_BUILD
    case 8: radioCmd(F("mac set class a"), "", RS_SETUP); break;
#else
    case 8: radioCmd(F("mac set class c"), "", RS_SETUP); break;
#endif
    case 9: radioCmd(F("mac join otaa"), "", RS_SETUP); break;
  }
}

void setupReply(char *s) {
  bool ok = !strcmp(s, "ok");
  switch (setupStep) {
    case 0:
      if (strncmp(s, "RN2483", 6)) return;                   // ignore boot noise until the version line
      Serial.print(F("#R ver ")); Serial.println(s);
      break;
    case 1: {
      byte b[8];
      if (strlen(s) != 16 || parseHex(s, b, 8) != 8) return;
      strcpy(hweui, s);
      Serial.print(F("#R eui ")); Serial.println(s);
      if (!HAVE_KEYS) { rejoinLater("no Credentials.h"); return; }
      break;
    }
    case 8: classC = ok && !CLASS_A_BUILD; break;            // older RN2483 firmware: "invalid_param" → Class A
    case 9:
      if (!ok) { rejoinLater(s); return; }
      enter(RS_JOINING);
      Serial.print(F("#R joining dr")); Serial.println(dr);
      return;
    default:
      if (!ok) { rejoinLater(s); return; }
  }
  setupStep++;
  setupSend();
}

void retryUplink(const char *why) {
  Serial.print(F("#R tx error ")); Serial.println(why);
  if (!upReady && ++upTries < 6) { memcpy(up, upSent, 4); upReady = true; }   // unless a newer state replaced it
  enter(RS_IDLE);
  txAfter = millis() + 3000UL * upTries;                     // no_free_ch (duty cycle) clears within seconds
}
void txDone() { Serial.println(F("#R tx ok")); enter(RS_IDLE); txAfter = millis() + 1000; }

// Watchdog (26 Nov): after a command that moved the motor, the RN2483 sometimes went silent for good
// (it had sent the reply, but every later command got no answer until a reset). Step 1: break + 0x55
// re-syncs its baud rate and keeps the LoRaWAN session. Step 2, if it still says nothing: hardware reset + rejoin.
void radioNoAnswer() {
  Serial.println(F("#R tx error no answer, re-syncing the radio"));
  if (!upReady && ++upTries < 6) { memcpy(up, upSent, 4); upReady = true; }   // unless a newer state replaced it
  rOutLen = rOutPos = rInLen = 0;
  digitalWrite(RADIO_TX, LOW); delay(10); digitalWrite(RADIO_TX, HIGH); delay(2);
  radio.write((byte)0x55);
  enter(RS_RESYNC);
}

// Class A build: the same break + 0x55 ends "sys sleep". The radio answers "ok" (ignored), then "sys get ver" checks it
// is awake; if not, the watchdog path above resets it and rejoins.
void radioWake() {
  rOutLen = rOutPos = rInLen = 0;
  digitalWrite(RADIO_TX, LOW); delay(10); digitalWrite(RADIO_TX, HIGH); delay(2);
  radio.write((byte)0x55);
  waking = true;
  enter(RS_RESYNC);
}

void radioLine(char *s) {
  if (!strncmp(s, "mac_rx ", 7)) {                           // a downlink: Class A after our uplink, Class C any time
    Serial.print(F("#R rx ")); Serial.println(s + 7);
    if (rs == RS_TX_WAIT) txDone();
    char *p = strchr(s + 7, ' ');
    byte b[16], n = p ? parseHex(p + 1, b, sizeof(b)) : 0;
    if (atoi(s + 7) == 1 && n) downlink(b, n);
    return;
  }
  switch (rs) {
    case RS_SETUP: setupReply(s); break;
    case RS_JOINING:
      if (strcmp(s, "accepted")) { rejoinLater(s); break; }   // "denied": no join accept heard
      enter(RS_IDLE);
      joinFails = 0;
      costMs = dr == 5 ? 51 : 165;
      txAfter = millis();
      Serial.print(F("#R joined class ")); Serial.println(classC ? 'C' : 'A');
      break;
    case RS_TX:
      if (!strcmp(s, "ok")) enter(RS_TX_WAIT);
      else if (!strcmp(s, "not_joined") || !strncmp(s, "frame_counter", 13)) {   // session lost (e.g. the radio reset)
        retryUplink(s);
        if (joinFails) rejoinLater(s); else radioStart();                         // first time: rejoin at once
      }
      else retryUplink(s);
      break;
    case RS_TX_WAIT:
      if (!strcmp(s, "mac_tx_ok")) txDone(); else retryUplink(s);
      break;
    case RS_RAW: Serial.print(F("#R> ")); Serial.println(s); enter(RS_IDLE); break;
    case RS_RESYNC_CHECK:
      if (!strncmp(s, "RN2483", 6)) {
        Serial.println(waking ? F("#R awake") : F("#R re-synced"));
        waking = false; enter(RS_IDLE); txAfter = millis();
      }
      break;
    case RS_IDLE:
    case RS_SLEEP: Serial.print(F("#R? ")); Serial.println(s); break;   // unexpected: log it (e.g. a garbled mac_rx)
    default: break;                                          // boot noise
  }
}

void serviceRadio() {
  if (rs == RS_OFF) return;
  while (radio.available()) {
    char c = radio.read();
    if (c == '\r') continue;
    if (c == '\n') { rIn[rInLen] = 0; if (rInLen) radioLine(rIn); rInLen = 0; }
    else if (rInLen < sizeof(rIn) - 1) rIn[rInLen++] = c;
  }
  if (rOutPos < rOutLen) { radio.write(rOut[rOutPos++]); return; }
  unsigned long t = millis() - rsSince;
  switch (rs) {
    case RS_RESET: if (t >= 500) { digitalWrite(RADIO_RST, HIGH); enter(RS_BOOT); } break;
    case RS_BOOT:                                            // RN2483 boots at 57600: break + 0x55 sets it to 9600
      if (t < 500) break;
      radio.begin(9600);
      pinMode(RADIO_TX, OUTPUT); digitalWrite(RADIO_TX, LOW); delay(10); digitalWrite(RADIO_TX, HIGH); delay(2);
      radio.write((byte)0x55);
      enter(RS_BAUD);
      break;
    case RS_BAUD: if (t >= 100) { rInLen = 0; setupStep = 0; setupSend(); } break;
    case RS_SETUP: if (t >= 5000) rejoinLater("no answer"); break;
    case RS_JOINING: if (t >= 20000) rejoinLater("join timeout"); break;
    case RS_RETRY: if (t >= 30000) radioStart(); break;
    case RS_TX: if (t >= 3000) radioNoAnswer(); break;      // "ok" comes within milliseconds
    case RS_TX_WAIT: if (t >= 20000) radioNoAnswer(); break;
    case RS_RESYNC: if (t >= 100) { rInLen = 0; radioCmd(F("sys get ver"), "", RS_RESYNC_CHECK); } break;
    case RS_RESYNC_CHECK:
      if (t >= 2000) { Serial.println(F("#R still no answer, resetting the radio")); radioStart(); }
      break;
    case RS_RAW: if (t >= 5000) { Serial.println(F("#R> (no answer)")); enter(RS_IDLE); } break;
    case RS_IDLE:
      if (upReady && (long)(millis() - txAfter) >= 0) {
        char h[9];
        memcpy(upSent, up, 4); upReady = false;
        toHex(upSent, 4, h);
        radioCmd(F("mac tx uncnf 1 "), h, RS_TX);
        Serial.print(F("#R tx ")); Serial.println(h);
      } else if (!classC && !upReady && millis() - lastSent >= POLL_MS) sendState(R_HEARTBEAT);
#if CLASS_A_BUILD
      else if (!upReady) {                                   // nothing to send: sleep until we wake it (24 h at most)
        radioCmd(F("sys sleep 86400000"), "", RS_SLEEP);
        Serial.println(F("#R asleep"));
      }
#endif
      break;
    case RS_SLEEP:                                           // wake it for the 5-min check-in or a new state
      if (!upReady && millis() - lastSent >= POLL_MS) sendState(R_HEARTBEAT);
      if (upReady && t >= 200) {                             // 200 ms: let it fall asleep first
        Serial.print(F("# deep sleep: ")); Serial.print(deepSleeps); Serial.println(F(" wake-ups since the radio slept"));
        deepSleeps = 0;
        radioWake();
      }
      break;
  }
}

// ---------- USB serial: test link + test-only commands ----------
char line[40];
byte used = 0;
unsigned long lastUsbRx = 0;                                 // Class A build: no deep sleep for 5 s after USB input

void handleLine(char *s) {
  if (!strncmp(s, "DL ", 3)) {
    if (st.link == LINK_LORA) { Serial.println(F("# DL over USB ignored: link is lora")); return; }
    byte b[16], n = parseHex(s + 3, b, sizeof(b));
    if (n) downlink(b, n);
  } else if (!strncmp(s, "BTN ", 4)) {
    const char *k = strchr("UDS", s[4]);
    if (s[4] && k) press(k - "UDS");
  } else if (!strncmp(s, "TICK ", 5)) {
    long sec = atol(s + 5);
    if (sec >= 5 && sec <= 3600) setTick(sec * 1000UL);
  } else if (!strcmp(s, "CAL")) {
    startCalibration();
    sendState(R_HEARTBEAT, true);
  } else if (!strcmp(s, "STATE")) {
    sendState(R_HEARTBEAT, true);
  } else if (!strncmp(s, "LINK ", 5) && (s[5] == 'U' || s[5] == 'L')) {
    byte l = s[5] == 'L' ? LINK_LORA : LINK_USB;
    if (l != st.link) {
      st.link = l; save();
      if (l == LINK_LORA) radioStart(); else { radioStop(); costMs = 51; }
      tickForLink();
      printLink();
      sendState(R_HEARTBEAT, true);                          // tell the backend where we are, on the new link
    } else printLink();
  } else if (!strncmp(s, "RADIO ", 6)) {
    if (rs == RS_IDLE && rOutPos >= rOutLen) radioCmd(F(""), s + 6, RS_RAW);
    else Serial.println(rs == RS_OFF ? F("#R> (radio off: link is usb)") :
                        rs == RS_SLEEP ? F("#R> (radio asleep: Class A build)") : F("#R> (radio busy, try again)"));
  }
}

void serviceLink() {
  while (Serial.available()) {
    lastUsbRx = millis();
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') { if (used < sizeof(line) - 1) line[used++] = c; continue; }
    line[used] = 0; used = 0;
    handleLine(line);
  }
}

// ---------- sensors, ticks, heartbeat ----------
// The ADC draws current whenever it is enabled, so it is on only for the four readings per second.
void adcOn() { power_adc_enable(); ADCSRA |= _BV(ADEN); }
void adcOff() { ADCSRA &= ~_BV(ADEN); power_adc_disable(); }   // ADEN must be cleared before the ADC's clock stops
unsigned int readLight(byte pin) { analogRead(pin); return analogRead(pin); }   // 1st read after switching input: discard

void serviceSensors() {
  if (millis() - lastSample < 1000) return;
  lastSample = millis();
  adcOn();
  liveOut = readLight(PIN_OUT);
  liveIn = readLight(PIN_IN);
  adcOff();
  sumOut += liveOut; sumIn += liveIn; samples++;
  if (millis() - tickStart >= tickMs) {
    tickStart = millis();
    outPct = pct(sumOut / samples); inPct = pct(sumIn / samples);
    sumOut = sumIn = samples = 0;
    if (!dir) decide(R_AUTO);
  }
  if (CLASS_A_BUILD) return;                                 // real product: no debug line (it would keep the CPU awake)
  if (Serial.availableForWrite() < 50) return;               // never block the motor for debug output
  // #L outRaw inRaw outAvg% inAvg% posSteps travelSteps secondsToTick tickSeconds allowanceMs
  Serial.print(F("#L ")); Serial.print(liveOut); Serial.print(' '); Serial.print(liveIn); Serial.print(' ');
  Serial.print(outPct); Serial.print(' '); Serial.print(inPct); Serial.print(' ');
  Serial.print(st.pos); Serial.print(' '); Serial.print(st.travel); Serial.print(' ');
  Serial.print((tickMs - (millis() - tickStart)) / 1000); Serial.print(' '); Serial.print(tickMs / 1000);
  Serial.print(' '); Serial.println(allowance);
}

void serviceBudget() {
  while (millis() - lastRefill >= 2880) {                    // 86 400 000 ms / 30 000 ms = 2880
    lastRefill += 2880;
    if (allowance < 3000) allowance++;
  }
  if (havePending && allowance >= costMs && !dir) sendState(pendingReason);
  if (millis() - lastSent >= HEARTBEAT_MS) sendState(R_HEARTBEAT, true);
}

// ---------- power saving (v4.1c) ----------
// Idle mode stops only the CPU: timers, USB serial and the radio's serial pin keep running, and any interrupt wakes it
// at once. Timer0 (millis) ticks every 2 ms at 8 MHz, so the loop still runs about 500 times a second and the buttons,
// the radio and the USB link behave as before. Deeper modes would lose the first byte of a Class C downlink.
// Measured 27 Nov: the CPU is awake about 4.5 % of the time while the motor stands still (was 100 %).
// The Pro Mini's red power LED is wired straight to the supply: software can't switch it off (desolder it or its resistor).
void powerSetup() {
  power_spi_disable(); power_twi_disable();                  // not used
  power_timer1_disable(); power_timer2_disable();            // no PWM, tone or servo; SoftwareSerial needs no timer
  ACSR |= _BV(ACD);                                          // analog comparator off
  DIDR0 = _BV(ADC0D) | _BV(ADC1D);                           // A0/A1 sit mid-rail: their digital input buffers would leak
  pinMode(LED_BUILTIN, OUTPUT); digitalWrite(LED_BUILTIN, LOW);   // D13 LED off (unused, nothing else on D13)
  adcOff();
}

void idle() {
  if (dir || rOutPos < rOutLen) return;                      // a moving motor and radio output need every loop pass
  set_sleep_mode(SLEEP_MODE_IDLE);
  sleep_mode();                                              // wakes on the next interrupt, at most ~2 ms later
}

// ---------- deep sleep (v4.1f, Class A build only) ----------
// Power-down stops the clock, Timer0 (millis) and the UART; only the watchdog and pin changes wake it. Safe only while
// the radio sleeps (Class A: nothing can arrive), the motor stands still, nothing waits to be sent and no button is
// being debounced. Wake-ups: watchdog every 8 s; a button (D3/D4/D5) or USB input (D0) at once. The first characters
// of USB input are lost while it wakes; the 5-s grace below keeps it awake for the rest of a test session.
#if CLASS_A_BUILD
extern volatile unsigned long timer0_millis;               // Arduino core (wiring.c): the counter behind millis()
volatile bool wdtFired = false;
ISR(WDT_vect) { wdtFired = true; }                           // interrupt only: no reset

bool deepSleepOk() {
  if (st.link != LINK_LORA || rs != RS_SLEEP || millis() - rsSince < 200) return false;
  if (dir || upReady || rOutPos < rOutLen || millis() - lastUsbRx < 5000) return false;
  for (byte i = 0; i < 3; i++) if (raw[i] != stable[i]) return false;
  return true;
}

void deepSleep() {
  Serial.flush();                                            // finish debug output: the UART stops in power-down
  wdtFired = false;
  cli();
  MCUSR &= ~_BV(WDRF);
  WDTCSR = _BV(WDCE) | _BV(WDE);                             // timed sequence: then interrupt mode, 8 s
  WDTCSR = _BV(WDIE) | _BV(WDP3) | _BV(WDP0);
  PCMSK2 = _BV(PCINT16) | _BV(PCINT19) | _BV(PCINT20) | _BV(PCINT21);   // D0 (USB RX), D3, D4, D5 (buttons)
  PCIFR = _BV(PCIF2);
  PCICR |= _BV(PCIE2);                                       // (SoftwareSerial's PCINT2 handler runs and ignores it)
  set_sleep_mode(SLEEP_MODE_PWR_DOWN);
  sleep_enable();
  sleep_bod_disable();                                       // brown-out detector off while asleep (~20 µA)
  sei();
  sleep_cpu();
  sleep_disable();
  wdt_disable();
  PCICR &= ~_BV(PCIE2); PCMSK2 = 0;                          // awake: pin changes must not reach SoftwareSerial
  if (wdtFired) { cli(); timer0_millis += 8000; sei(); }     // millis() stood still for the 8 s
  deepSleeps++;
}
#else
bool deepSleepOk() { return false; }
void deepSleep() {}
#endif

void printResetCause(byte f) {                               // "brown-out" = the supply dipped: check the power wiring
  Serial.print(F("# Reset:"));
  if (f & _BV(PORF)) Serial.print(F(" power-on"));
  if (f & _BV(EXTRF)) Serial.print(F(" reset-pin"));         // also every time a program opens the USB port
  if (f & _BV(BORF)) Serial.print(F(" brown-out"));
  if (f & _BV(WDRF)) Serial.print(F(" watchdog"));
  if (!f) Serial.print(F(" none (software restart)"));
  Serial.println();
}

void setup() {
  byte resetFlags = MCUSR; MCUSR = 0;
  wdt_disable();
  Serial.begin(9600);
  if (CLASS_A_BUILD) PORTD |= _BV(0);                       // pull-up on D0 (USB RX): no false wake-ups without the adapter
  for (byte i = 0; i < 3; i++) pinMode(BTN[i], INPUT);
  for (byte i = 0; i < 4; i++) pinMode(COIL[i], OUTPUT);
  coilsOff();
  EEPROM.get(0, st);
  if (st.magic != MAGIC) {
    st = {MAGIC, 0, 0, 60, 80, 25, 0, 0, 0, 0, LINK_USB};
    save();
  }
  if (st.travel < 0 || st.pos < 0 || st.pos > st.travel) { st.travel = 0; st.pos = 0; save(); }
  if (st.link > LINK_LORA) { st.link = LINK_USB; save(); }  // EEPROM from before the LoRa link existed
  tickForLink();
  goal = st.pos;
  outPct = pct(readLight(PIN_OUT));
  inPct = pct(readLight(PIN_IN));
  powerSetup();                                              // after the first readings: this switches the ADC off
  Serial.println(CLASS_A_BUILD ? F("# Smart Curtains fw v4.1f real product: Class A + deep sleep")
                               : F("# Smart Curtains fw v4.1f demo: Class C + idle sleep"));
  printResetCause(resetFlags);
  printLink();
  if (st.link == LINK_LORA) radioStart(); else radioStop();
  if (!calibrated()) Serial.println(F("# Not calibrated: DOWN to the bottom, STOP, then UP to the top, STOP"));
  sendState(R_STARTUP, true);
}

void loop() {
  serviceButtons();
  serviceMotor();
  serviceLink();
  serviceSensors();
  serviceBudget();
  serviceRadio();
  if (deepSleepOk()) deepSleep(); else idle();
}
