# Firmware & TTN Formatter Reference (`firmware/` & `assets/`)

Documents every program block, data structure, state machine, and function in [`firmware/smart_curtain/smart_curtain.ino`](../firmware/smart_curtain/smart_curtain.ino) (**fw v4.1d**, LoRaWAN protocol `v4.1`) and [`assets/ttn_payload_formatter.js`](../assets/ttn_payload_formatter.js).

---

## 1. Execution Architecture (`smart_curtain.ino`)

The firmware runs a single-threaded, non-blocking cooperative loop on an **Arduino Pro Mini 3.3 V / 8 MHz** (`ATmega328P`), entering `SLEEP_MODE_IDLE` whenever the motor and UART TX buffer are idle (~4.5 % CPU wake duty cycle).

```text
setup()
  ├─ Clear & log MCUSR reset cause (power-on, reset-pin, brown-out, watchdog)
  ├─ Configure GPIO (buttons D5/D3/D4, coils D6..D9 LOW)
  ├─ Load EEPROM struct Saved (initialize defaults if st.magic != 0xC3)
  ├─ Read initial outdoor (A0) / indoor (A1) LDR percentages, then call powerSetup()
  ├─ radioStart() if st.link == LINK_LORA else radioStop()
  └─ Queue R_STARTUP uplink (forced)

loop()   [executes every interrupt wake, ~500 Hz via Timer0 2 ms tick]
  ├─ serviceButtons()   30 ms debounce -> calibration or manual override
  ├─ serviceMotor()     half-step 28BYJ-48 every STEP_US (3000 us)
  ├─ serviceLink()      non-blocking USB serial line reader (9600 baud)
  ├─ serviceSensors()   1 Hz LDR sample (ADC enabled only during read) & tick decision
  ├─ serviceBudget()    leaky-bucket 30 s/day airtime refill + 1 h heartbeat
  ├─ serviceRadio()     non-blocking RN2483 AT state machine + watchdog
  └─ idle()             SLEEP_MODE_IDLE if !dir and radio TX buffer empty
```

---

## 2. Key Constants, EEPROM Persistence & Radio States

### Protocol & Control Constants (`L42–53`, `L79`)
- **Uplink reasons:** `R_HEARTBEAT (0)`, `R_STARTUP (1)`, `R_BUTTON (2)`, `R_APP (3)`, `R_AUTO (4)`, `R_SCHEDULE (5)`, `R_CALIBRATED (6)`, `R_REJECTED (7)`.
- **Downlink opcodes:** `C_POSITION (1)`, `C_MODE (2)`, `C_AUTO (3)`, `C_SCHEDULE (4)`, `C_CALIBRATE (5)`.
- **Timing & control:** `HEARTBEAT_MS = 3600000`, `POLL_MS = 60000` (Class A fallback), `DEADBAND = 5` (%), `MAX_STEP = 25` (% travel/tick), `MIN_TRAVEL = 200` steps, `TICK_LORA_MS = 300000` (5 min), `TICK_USB_MS = 5000` (5 s), `STEP_US = 3000`.

### EEPROM Struct `Saved` (`MAGIC = 0xC3`, `L56–62`)
`struct Saved { byte magic, autoMode, config, target, thrOpen, thrClose, lastId, dayOpen; long travel, pos; byte link; }`
- `pos` is stored in motor steps (`0` = bottom/closed, `travel` = top/open) and converted to wire `% closed` (`0 = open`, `100 = closed`, `255 = uncalibrated`) by `positionClosed()`.

### RN2483 State Machine (`rs`, `L277–278`)
`RS_OFF` → `RS_RESET` → `RS_BOOT` → `RS_BAUD` → `RS_SETUP` (10 AT steps ending in `mac join otaa`) → `RS_JOINING` → `RS_IDLE` ↔ (`RS_TX` → `RS_TX_WAIT`) / `RS_RAW` / `RS_RETRY` / (`RS_RESYNC` → `RS_RESYNC_CHECK`).

---

## 3. Firmware Function Reference

### EEPROM, Timing & Conversion Helpers

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void save()` | L62 | Persists `st` (`Saved` struct) to EEPROM address `0` using wear-leveling `EEPROM.put()`. |
| `void setTick(unsigned long ms)` | L80 | Sets automatic sensor decision interval `tickMs` and resets averaging accumulators (`sumOut`, `sumIn`, `samples`). |
| `void tickForLink()` | L81 | Selects `TICK_USB_MS` (5 s) on `LINK_USB` or `TICK_LORA_MS` (5 min) on `LINK_LORA`. |
| `byte pct(unsigned int adc)` | L92 | Converts 10-bit ADC sample (`0..1023`) to rounded integer percentage (`0..100`). |
| `bool calibrated()` | L93 | Returns `true` when `st.travel > 0` and calibration is not currently in progress (`!calStep`). |
| `byte positionClosed()` | L94–98 | Converts internal step counter `st.pos` to protocol `% closed` (`0..100`, `100` during `calStep == 2`, `255` when uncalibrated). |
| `long stepsFor(byte closedPct)` | L99 | Converts wire `% closed` (`0..100`) to motor step coordinate inside `0..st.travel`. |
| `void toHex(const byte *b, byte n, char *out)` | L101–105 | Formats `n` raw bytes as uppercase NUL-terminated hexadecimal ASCII. |
| `byte hexVal(char c)` | L106–111 | Decodes one ASCII hex digit (`0-9`, `A-F`, `a-f`), or `255` on invalid input. |
| `byte parseHex(const char *p, byte *b, byte max)` | L112–120 | Parses uppercase/lowercase hex pairs into `b` up to `max` bytes; returns parsed byte count (`0` on bad hex). |

### Telemetry Emission & Stepper Motor Control

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void sendState(byte reason, bool force)` | L122–135 | Builds the 4-byte uplink `[lastId, reason, flags, positionClosed()]`. Enforces leaky-bucket airtime allowance on `LINK_LORA` when `force == false` (defers via `havePending`). Queues in `up[]` for RN2483 or prints `UL <hex>` over USB. |
| `void sendState(byte reason)` | L136 | Overload calling `sendState(reason, false)`. |
| `void coilsOff()` | L138 | De-energizes all 4 ULN2003 stepper coils (`D6..D9` LOW) when idle to minimize power/heat. |
| `void halt()` | L139 | Stops motor immediately (`dir = 0`, `goal = st.pos`) and calls `coilsOff()`. |
| `void go(long dest, byte reason)` | L140–147 | Sets target step `dest` (clamped to `0..st.travel` unless calibrating), movement direction `dir` (`-1`, `0`, `+1`), and `moveReason`. Calls `coilsOff()` if already at target. |
| `void serviceMotor()` | L149–159 | Non-blocking half-step advance every `STEP_US` (3000 us) via 8-state `PHASES[]`. When `st.pos == goal`, halts, saves EEPROM, and transmits completion uplink (forced for `R_APP` / `R_SCHEDULE`). |

### Automatic Light Rules, Buttons & Calibration

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void decide(byte reason)` | L162–177 | Runs in `automatic` mode on 5-min ticks and immediately after mode/settings/schedule downlinks. Evaluates `A_SUN_OPEN` (with `openArmed` hysteresis) and `A_SUN_CLOSE` on `outPct`, then targets `0` (night), `st.travel` (day), or closed-loop `A_MAINTAIN` nudge toward `st.target` (`±DEADBAND`, clamped to `±MAX_STEP`), interrupting any in-progress move cleanly. |
| `void startCalibration()` | L183–187 | Halts motor, enters `calStep = 1`, clears `st.travel`/`st.pos`, switches to manual mode, saves EEPROM, and waits for bottom stop. |
| `void calibrationPress(byte b)` | L189–209 | Handles `0=UP`, `1=DOWN`, `2=STOP` during uncalibrated state or `calStep 1..2`. `STOP` in step 1 sets `pos = 0` (`calStep = 2`, emits `pos=100, calibrating=1`). `STOP` in step 2 saves `st.travel` if `st.pos >= MIN_TRAVEL` (200) and emits `R_CALIBRATED`. |
| `void press(byte b)` | L211–220 | Dispatches debounced button presses. Delegates to `calibrationPress()` if uncalibrated; otherwise overrides to `manual` ("person at the window wins") and executes `UP`, `DOWN`, or `STOP`. |
| `void serviceButtons()` | L222–228 | Polls `BTN[3]` (`D5`, `D3`, `D4`) with 30 ms software debounce and calls `press(i)` on rising edge. |

### Downlink Handler & USB Serial Bridge Interface

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void downlink(const byte *b, byte n)` | L231–272 | Validates length and ranges for opcodes `1..5`. Repeats `lastReplyReason` without re-executing if `id == st.lastId` (idempotency). Rejects invalid/uncalibrated moves (`R_REJECTED`). Applies state, runs `decide()` immediately when appropriate, saves EEPROM, and forces a reply uplink (`calibrating` / `moving` / idle). |
| `void handleLine(char *s)` | L463–492 | Parses USB commands: `DL <hex>`, `BTN U\|D\|S`, `TICK <s_5..3600>`, `CAL`, `STATE`, `LINK U\|L` (switches EEPROM link, starts/stops RN2483, resets tick interval, emits `R_STARTUP`/`R_HEARTBEAT` state), and `RADIO <AT_cmd>`. |
| `void serviceLink()` | L494–502 | Non-blocking `Serial.read()` accumulator passing complete newline-delimited commands to `handleLine()`. |

### RN2483 LoRaWAN Driver & Watchdog

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void enter(byte s)` | L285 | Transitions radio state `rs` and stamps `rsSince = millis()`. |
| `void radioCmd(cmd, arg, next)` | L286–292 | Formats `<PROGMEM_cmd><arg>\r\n` into `rOut` for staggered single-char transmission and enters `next`. |
| `void radioStart()` | L294–299 | Pulls `RADIO_RST` LOW (`500 ms` hardware reset) and restarts OTAA setup (`RS_RESET`). |
| `void radioStop()` | L300–304 | Ends `SoftwareSerial` and holds `RADIO_RST` LOW when `st.link == LINK_USB`. |
| `void printLink()` | L305 | Prints `#R link lora` or `#R link usb` to USB serial for `mqtt_usb_bridge.py` diagnostics. |
| `void rejoinLater(const char *why)` | L307–312 | Schedules retry in 30 s (`RS_RETRY`) and alternates `dr` between DR5 (SF7) and DR3 (SF9) on consecutive failures. |
| `void setupSend()` | L314–328 | Dispatches sequential RN2483 AT setup (`ver`, `hweui`, `mac reset 868`, keys, `dr`, `rx2`, `mac set class c`, `mac join otaa`). |
| `void setupReply(char *s)` | L330–356 | Validates `"ok"` / `"RN2483..."` / 16-hex HWEUI replies per setup step; treats failed `mac set class c` as Class A fallback (`classC = false`). |
| `void retryUplink(const char *why)` | L358–363 | Re-queues unreplaced `upSent` payload (up to 6 tries) with linear `3 s * upTries` backoff (`txAfter`). |
| `void txDone()` | L364 | Marks radio TX complete (`RS_IDLE`), setting 1 s inter-frame cooldown (`txAfter`). |
| `void radioNoAnswer()` | L369–376 | Two-stage radio watchdog: sends UART break + `0x55` (`RS_RESYNC`) to recover baud lock while preserving the LoRaWAN session; triggers hardware reset if `sys get ver` times out. |
| `void radioLine(char *s)` | L378–415 | Processes RN2483 responses: handles `mac_rx 1 <hex>` downlinks at any time (Class A or Class C), `accepted` OTAA join (`costMs = 51` ms @ DR5 or `165` ms @ DR3), `mac_tx_ok`, `not_joined`/`frame_counter`, and resync verification. |
| `void serviceRadio()` | L417–457 | Reads RN2483 UART lines, writes at most 1 byte of `rOut` per loop pass (keeping stepper timing jitter-free), drives state timeouts, emits `mac tx uncnf 1 <hex>` when idle, and triggers Class A 60 s polls if `!classC`. |

### Sensors, Airtime Guard & AVR Power Management

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `void adcOn()` / `void adcOff()` | L506–507 | Enables/disables ADC peripheral clock and `ADEN` strictly around sampling to cut idle current. |
| `unsigned int readLight(byte pin)` | L508 | Performs dummy `analogRead(pin)` after MUX/wake then returns the second settled reading. |
| `void serviceSensors()` | L510–531 | Samples `PIN_OUT` (`A0`) and `PIN_IN` (`A1`) at 1 Hz, averages over `tickMs`, calls `decide(R_AUTO)` when motor idle, and prints non-blocking `#L ...` USB telemetry (`availableForWrite() >= 50`). |
| `void serviceBudget()` | L533–540 | Refills `allowance` by `1 ms` every `2880 ms` (`30,000 ms / 24 h` TTN limit, capped at a `3,000 ms` burst allowance), transmits deferred `havePending` uplinks once budget and motor state permit, and forces a `1 h` `R_HEARTBEAT`. |
| `void powerSetup()` | L548–555 | Disables SPI, TWI, Timer1, Timer2, analog comparator (`ACSR |= ACD`), digital buffers on `A0`/`A1` (`DIDR0`), turns off `LED_BUILTIN` (`D13`), and turns ADC off. |
| `void idle()` | L557–561 | Executes `SLEEP_MODE_IDLE` whenever `!dir && rOutPos >= rOutLen` (woken by Timer0 / UART / pin-change interrupts within ≤ 2 ms). |
| `void printResetCause(byte f)` | L563–571 | Decodes `MCUSR` bits (`PORF`, `EXTRF`, `BORF`, `WDRF`) at startup. |
| `void setup()` / `void loop()` | L573–607 | Initialization sequence and non-blocking cooperative superloop. |

---

## 4. TTN Payload Formatter Reference (`assets/ttn_payload_formatter.js`)

Optional JavaScript codec for TTN Console Live Data readability (validated by `assets/test_formatter.js`):

| Function | Role |
| :--- | :--- |
| `decodeUplink(input)` (L8) | Validates `fPort === 1` and 4-byte length; decodes `lastCmdId`, `reason`, 8 `flags` booleans (including v4.1 `calibrating`), and `% closed` `position` (`255 → null`). |
| `pct(v)` (L38) | Validates integer percentage `0..100`. |
| `encodeDownlink(input)` (L39) | Encodes JSON commands (`position`, `mode`, `auto`, `schedule`, `calibrate`) into FPort 1 binary byte arrays with range validation. |
| `decodeDownlink(input)` (L73) | Inverse decoder converting FPort 1 downlink byte arrays back into structured command objects for TTN console inspection. |
