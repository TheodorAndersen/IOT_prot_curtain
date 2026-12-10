# Firmware & TTN Formatter Reference (`firmware/` & `assets/`)

Documents every program block, data structure, state machine, and function in [`firmware/smart_curtain/smart_curtain.ino`](../firmware/smart_curtain/smart_curtain.ino) (**fw v4.1f**, LoRaWAN protocol [`v4.1`](../assets/PROTOCOL_FINAL.md)) and [`assets/ttn_payload_formatter.js`](../assets/ttn_payload_formatter.js).

---

## 1. Execution Architecture (`smart_curtain.ino`)

The firmware runs a single-threaded, non-blocking cooperative loop on an **Arduino Pro Mini 3.3 V / 8 MHz** (`ATmega328P`). One source file compiles into two builds, chosen with the [`CLASS_A_BUILD`](../firmware/smart_curtain/smart_curtain.ino#L35-L37) flag:

| Build | Compile flag | LoRaWAN class | CPU sleep | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **Demo** (default) | none (`CLASS_A_BUILD = 0`) | **Class C**: commands arrive at any moment | **Idle sleep** (`SLEEP_MODE_IDLE`) whenever the motor stands still and no radio command is being written (~4.5 % CPU wake duty cycle, measured 27 Nov) | Live demo and testing: app commands are carried out within about a second |
| **Real product** | `-DCLASS_A_BUILD=1` | **Class A**: a state uplink every 5 min, commands arrive only right after it | **Deep sleep** (`SLEEP_MODE_PWR_DOWN`, brown-out detector off) while the RN2483 sleeps (`sys sleep`); the watchdog wakes it every 8 s | Battery operation (built for the power measurement, see [`assets/power/POWER_ANALYSIS.md`](../assets/power/POWER_ANALYSIS.md)) |

The boot banner says which build is running: `# Smart Curtains fw v4.1f demo: Class C + idle sleep` or `# Smart Curtains fw v4.1f real product: Class A + deep sleep`. Version history is at the top of the file ([L1–15](../firmware/smart_curtain/smart_curtain.ino#L1-L15)): v4.1b radio watchdog, v4.1c idle sleep + new button pins, v4.1d 5 s decisions on USB, v4.1e/f the real-product build.

```text
setup()
  ├─ Clear & log MCUSR reset cause (power-on, reset-pin, brown-out, watchdog), watchdog off
  ├─ Configure GPIO (buttons D5/D3/D4, coils D6..D9 LOW; real product: pull-up on D0 so it never wakes by itself)
  ├─ Load EEPROM struct Saved (initialize defaults if st.magic != 0xC3; reset an impossible travel/pos/link)
  ├─ tickForLink(), read initial outdoor (A0) / indoor (A1) LDR percentages, then call powerSetup()
  ├─ Print the build banner, reset cause and link
  ├─ radioStart() if st.link == LINK_LORA else radioStop()
  └─ Queue R_STARTUP uplink (forced)

loop()   [demo: executes every interrupt wake, ~500 Hz via Timer0 2 ms tick]
  ├─ serviceButtons()   30 ms debounce -> calibration or manual override
  ├─ serviceMotor()     half-step 28BYJ-48 every STEP_US (3000 us)
  ├─ serviceLink()      non-blocking USB serial line reader (9600 baud)
  ├─ serviceSensors()   1 Hz LDR sample (ADC enabled only during read) & tick decision
  ├─ serviceBudget()    leaky-bucket 30 s/day airtime refill + 1 h heartbeat
  ├─ serviceRadio()     non-blocking RN2483 AT state machine + watchdog (+ radio sleep in the real product)
  └─ deepSleep() if deepSleepOk() (real product only), else idle()
```

---

## 2. Key Constants, EEPROM Persistence & Radio States

### Protocol & Control Constants ([L56–68](../firmware/smart_curtain/smart_curtain.ino#L56-L68), [L94](../firmware/smart_curtain/smart_curtain.ino#L94))
- **Uplink reasons:** `R_HEARTBEAT (0)`, `R_STARTUP (1)`, `R_BUTTON (2)`, `R_APP (3)`, `R_AUTO (4)`, `R_SCHEDULE (5)`, `R_CALIBRATED (6)`, `R_REJECTED (7)`.
- **Downlink opcodes:** `C_POSITION (1)`, `C_MODE (2)`, `C_AUTO (3)`, `C_SCHEDULE (4)`, `C_CALIBRATE (5)`.
- **Timing & control:** `HEARTBEAT_MS = 3600000`, `POLL_MS = 60000` (demo build, only if the radio refuses Class C) or `300000` (real product: the 5-min check-in), `DEADBAND = 5` (%), `MAX_STEP = 25` (% travel/tick), `MIN_TRAVEL = 200` steps, `TICK_LORA_MS = 300000` (5 min), `TICK_USB_MS = 5000` (5 s), `STEP_US = 3000`.

### EEPROM Struct [`Saved`](../firmware/smart_curtain/smart_curtain.ino#L71-L77) (`MAGIC = 0xC3`)
`struct Saved { byte magic, autoMode, config, target, thrOpen, thrClose, lastId, dayOpen; long travel, pos; byte link; }`
- `pos` is stored in motor steps (`0` = bottom/closed, `travel` = top/open) and converted to wire `% closed` (`0 = open`, `100 = closed`, `255 = uncalibrated`) by [`positionClosed()`](../firmware/smart_curtain/smart_curtain.ino#L109-L113).

### RN2483 State Machine ([`RS_OFF..RS_SLEEP`](../firmware/smart_curtain/smart_curtain.ino#L292-L294), [`rs`](../firmware/smart_curtain/smart_curtain.ino#L295))
`RS_OFF` → `RS_RESET` → `RS_BOOT` → `RS_BAUD` → `RS_SETUP` (10 AT steps ending in `mac join otaa`) → `RS_JOINING` → `RS_IDLE` ↔ (`RS_TX` → `RS_TX_WAIT`) / `RS_RAW` / `RS_RETRY` / (`RS_RESYNC` → `RS_RESYNC_CHECK`).
- **Real product only:** `RS_IDLE` → `RS_SLEEP` (`sys sleep 86400000`) when nothing waits to be sent; for the next uplink [`radioWake()`](../firmware/smart_curtain/smart_curtain.ino#L401-L407) sends break + `0x55` → `RS_RESYNC` → `RS_RESYNC_CHECK` (`sys get ver`, prints `#R awake`) → `RS_IDLE`.

---

## 3. Firmware Function Reference

### EEPROM, Timing & Conversion Helpers

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void save()`](../firmware/smart_curtain/smart_curtain.ino#L77) | [L77](../firmware/smart_curtain/smart_curtain.ino#L77) | Persists `st` (`Saved` struct) to EEPROM address `0` with `EEPROM.put()`, which writes only the bytes that changed. |
| [`void setTick(unsigned long ms)`](../firmware/smart_curtain/smart_curtain.ino#L95) | [L95](../firmware/smart_curtain/smart_curtain.ino#L95) | Sets automatic sensor decision interval `tickMs` and resets averaging accumulators (`sumOut`, `sumIn`, `samples`). |
| [`void tickForLink()`](../firmware/smart_curtain/smart_curtain.ino#L96) | [L96](../firmware/smart_curtain/smart_curtain.ino#L96) | Selects `TICK_USB_MS` (5 s) on `LINK_USB` or `TICK_LORA_MS` (5 min) on `LINK_LORA`. |
| [`byte pct(unsigned int adc)`](../firmware/smart_curtain/smart_curtain.ino#L107) | [L107](../firmware/smart_curtain/smart_curtain.ino#L107) | Converts 10-bit ADC sample (`0..1023`) to rounded integer percentage (`0..100`). |
| [`bool calibrated()`](../firmware/smart_curtain/smart_curtain.ino#L108) | [L108](../firmware/smart_curtain/smart_curtain.ino#L108) | Returns `true` when `st.travel > 0` and calibration is not currently in progress (`!calStep`). |
| [`byte positionClosed()`](../firmware/smart_curtain/smart_curtain.ino#L109-L113) | [L109–113](../firmware/smart_curtain/smart_curtain.ino#L109-L113) | Converts internal step counter `st.pos` to protocol `% closed` (`0..100`, `100` during `calStep == 2`, `255` when uncalibrated). |
| [`long stepsFor(byte closedPct)`](../firmware/smart_curtain/smart_curtain.ino#L114) | [L114](../firmware/smart_curtain/smart_curtain.ino#L114) | Converts wire `% closed` (`0..100`) to motor step coordinate inside `0..st.travel`. |
| [`void toHex(const byte *b, byte n, char *out)`](../firmware/smart_curtain/smart_curtain.ino#L116-L120) | [L116–120](../firmware/smart_curtain/smart_curtain.ino#L116-L120) | Formats `n` raw bytes as uppercase NUL-terminated hexadecimal ASCII. |
| [`byte hexVal(char c)`](../firmware/smart_curtain/smart_curtain.ino#L121-L126) | [L121–126](../firmware/smart_curtain/smart_curtain.ino#L121-L126) | Decodes one ASCII hex digit (`0-9`, `A-F`, `a-f`), or `255` on invalid input. |
| [`byte parseHex(const char *p, byte *b, byte max)`](../firmware/smart_curtain/smart_curtain.ino#L127-L135) | [L127–135](../firmware/smart_curtain/smart_curtain.ino#L127-L135) | Parses uppercase/lowercase hex pairs into `b` up to `max` bytes; returns parsed byte count (`0` on bad hex). |

### Telemetry Emission & Stepper Motor Control

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void sendState(byte reason, bool force)`](../firmware/smart_curtain/smart_curtain.ino#L137-L150) | [L137–150](../firmware/smart_curtain/smart_curtain.ino#L137-L150) | Builds the 4-byte uplink `[lastId, reason, flags, positionClosed()]`. Enforces leaky-bucket airtime allowance on `LINK_LORA` when `force == false` (defers via `havePending`). Queues in `up[]` for RN2483 or prints `UL <hex>` over USB. |
| [`void sendState(byte reason)`](../firmware/smart_curtain/smart_curtain.ino#L151) | [L151](../firmware/smart_curtain/smart_curtain.ino#L151) | Overload calling `sendState(reason, false)`. |
| [`void coilsOff()`](../firmware/smart_curtain/smart_curtain.ino#L153) | [L153](../firmware/smart_curtain/smart_curtain.ino#L153) | De-energizes all 4 ULN2003 stepper coils (`D6..D9` LOW) when idle to minimize power/heat. |
| [`void halt()`](../firmware/smart_curtain/smart_curtain.ino#L154) | [L154](../firmware/smart_curtain/smart_curtain.ino#L154) | Stops motor immediately (`dir = 0`, `goal = st.pos`) and calls [`coilsOff()`](../firmware/smart_curtain/smart_curtain.ino#L153). |
| [`void go(long dest, byte reason)`](../firmware/smart_curtain/smart_curtain.ino#L155-L162) | [L155–162](../firmware/smart_curtain/smart_curtain.ino#L155-L162) | Sets target step `dest` (clamped to `0..st.travel` unless calibrating), movement direction `dir` (`-1`, `0`, `+1`), and `moveReason`. Calls [`coilsOff()`](../firmware/smart_curtain/smart_curtain.ino#L153) if already at target. |
| [`void serviceMotor()`](../firmware/smart_curtain/smart_curtain.ino#L164-L174) | [L164–174](../firmware/smart_curtain/smart_curtain.ino#L164-L174) | Non-blocking half-step advance every `STEP_US` (3000 us) via 8-state `PHASES[]`. When `st.pos == goal`, halts and (unless calibrating) saves EEPROM and transmits the completion uplink (forced for `R_APP` / `R_SCHEDULE`). |

### Automatic Light Rules, Buttons & Calibration

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void decide(byte reason)`](../firmware/smart_curtain/smart_curtain.ino#L177-L192) | [L177–192](../firmware/smart_curtain/smart_curtain.ino#L177-L192) | Runs in `automatic` mode on every tick (5 min on LoRa, 5 s on USB) and immediately after mode/settings/schedule downlinks. Evaluates `A_SUN_OPEN` (with `openArmed` hysteresis) and `A_SUN_CLOSE` on `outPct`, then targets `0` (night), `st.travel` (day), or closed-loop `A_MAINTAIN` nudge toward `st.target` (`±DEADBAND`, clamped to `±MAX_STEP`), interrupting any in-progress move cleanly. |
| [`void startCalibration()`](../firmware/smart_curtain/smart_curtain.ino#L198-L202) | [L198–202](../firmware/smart_curtain/smart_curtain.ino#L198-L202) | Halts motor, enters `calStep = 1`, clears `st.travel`/`st.pos`, switches to manual mode, saves EEPROM, and waits for bottom stop. |
| [`void calibrationPress(byte b)`](../firmware/smart_curtain/smart_curtain.ino#L204-L224) | [L204–224](../firmware/smart_curtain/smart_curtain.ino#L204-L224) | Handles `0=UP`, `1=DOWN`, `2=STOP` during uncalibrated state or `calStep 1..2`. `STOP` in step 1 sets `pos = 0` (`calStep = 2`, emits `pos=100, calibrating=1`). `STOP` in step 2 saves `st.travel` if `st.pos >= MIN_TRAVEL` (200) and emits `R_CALIBRATED`. |
| [`void press(byte b)`](../firmware/smart_curtain/smart_curtain.ino#L226-L235) | [L226–235](../firmware/smart_curtain/smart_curtain.ino#L226-L235) | Dispatches debounced button presses. Delegates to [`calibrationPress()`](../firmware/smart_curtain/smart_curtain.ino#L204-L224) if uncalibrated; otherwise overrides to `manual` ("person at the window wins") and executes `UP`, `DOWN`, or `STOP`. |
| [`void serviceButtons()`](../firmware/smart_curtain/smart_curtain.ino#L237-L243) | [L237–243](../firmware/smart_curtain/smart_curtain.ino#L237-L243) | Polls `BTN[3]` (`D5`, `D3`, `D4`) with 30 ms software debounce and calls [`press()`](../firmware/smart_curtain/smart_curtain.ino#L226-L235) on rising edge. |

### Downlink Handler & USB Serial Bridge Interface

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void downlink(const byte *b, byte n)`](../firmware/smart_curtain/smart_curtain.ino#L246-L287) | [L246–287](../firmware/smart_curtain/smart_curtain.ino#L246-L287) | Validates length and ranges for opcodes `1..5`. Repeats `lastReplyReason` without re-executing if `id == st.lastId` (idempotency). Rejects invalid/uncalibrated moves (`R_REJECTED`). Applies state, runs [`decide()`](../firmware/smart_curtain/smart_curtain.ino#L177-L192) immediately when appropriate, saves EEPROM, and forces a reply uplink (`calibrating` / `moving` / idle). |
| [`void handleLine(char *s)`](../firmware/smart_curtain/smart_curtain.ino#L513-L543) | [L513–543](../firmware/smart_curtain/smart_curtain.ino#L513-L543) | Parses USB commands: `DL <hex>`, `BTN U\|D\|S`, `TICK <s_5..3600>`, `CAL`, `STATE`, `LINK U\|L` (switches EEPROM link, starts/stops RN2483, resets tick interval, emits an `R_HEARTBEAT` state on the new link), and `RADIO <AT_cmd>`. |
| [`void serviceLink()`](../firmware/smart_curtain/smart_curtain.ino#L545-L554) | [L545–554](../firmware/smart_curtain/smart_curtain.ino#L545-L554) | Non-blocking `Serial.read()` accumulator passing complete newline-delimited commands to [`handleLine()`](../firmware/smart_curtain/smart_curtain.ino#L513-L543); stamps `lastUsbRx` (real product: no deep sleep for 5 s after USB input). |

### RN2483 LoRaWAN Driver & Watchdog

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void enter(byte s)`](../firmware/smart_curtain/smart_curtain.ino#L302) | [L302](../firmware/smart_curtain/smart_curtain.ino#L302) | Transitions radio state `rs` and stamps `rsSince = millis()`. |
| [`void radioCmd(cmd, arg, next)`](../firmware/smart_curtain/smart_curtain.ino#L303-L309) | [L303–309](../firmware/smart_curtain/smart_curtain.ino#L303-L309) | Formats `<PROGMEM_cmd><arg>\r\n` into `rOut` for staggered single-char transmission and enters `next`. |
| [`void radioStart()`](../firmware/smart_curtain/smart_curtain.ino#L311-L316) | [L311–316](../firmware/smart_curtain/smart_curtain.ino#L311-L316) | Pulls `RADIO_RST` LOW (`500 ms` hardware reset) and restarts OTAA setup (`RS_RESET`). |
| [`void radioStop()`](../firmware/smart_curtain/smart_curtain.ino#L317-L321) | [L317–321](../firmware/smart_curtain/smart_curtain.ino#L317-L321) | Ends `SoftwareSerial` and holds `RADIO_RST` LOW when `st.link == LINK_USB`. |
| [`void printLink()`](../firmware/smart_curtain/smart_curtain.ino#L322) | [L322](../firmware/smart_curtain/smart_curtain.ino#L322) | Prints `#R link lora` or `#R link usb` to USB serial for `mqtt_usb_bridge.py` diagnostics. |
| [`void rejoinLater(const char *why)`](../firmware/smart_curtain/smart_curtain.ino#L324-L329) | [L324–329](../firmware/smart_curtain/smart_curtain.ino#L324-L329) | Schedules retry in 30 s (`RS_RETRY`) and alternates `dr` between DR5 (SF7) and DR3 (SF9) on consecutive failures. |
| [`void setupSend()`](../firmware/smart_curtain/smart_curtain.ino#L331-L349) | [L331–349](../firmware/smart_curtain/smart_curtain.ino#L331-L349) | Dispatches sequential RN2483 AT setup (`ver`, `hweui`, `mac reset 868`, keys, `dr`, `rx2`, `mac set class c` — `mac set class a` in the real product — `mac join otaa`). |
| [`void setupReply(char *s)`](../firmware/smart_curtain/smart_curtain.ino#L351-L377) | [L351–377](../firmware/smart_curtain/smart_curtain.ino#L351-L377) | Validates `"ok"` / `"RN2483..."` / 16-hex HWEUI replies per setup step; treats failed `mac set class c` as Class A fallback (`classC = false`); the real product is always Class A. |
| [`void retryUplink(const char *why)`](../firmware/smart_curtain/smart_curtain.ino#L379-L384) | [L379–384](../firmware/smart_curtain/smart_curtain.ino#L379-L384) | Re-queues unreplaced `upSent` payload (up to 6 tries) with linear `3 s * upTries` backoff (`txAfter`). |
| [`void txDone()`](../firmware/smart_curtain/smart_curtain.ino#L385) | [L385](../firmware/smart_curtain/smart_curtain.ino#L385) | Marks radio TX complete (`RS_IDLE`), setting 1 s inter-frame cooldown (`txAfter`). |
| [`void radioNoAnswer()`](../firmware/smart_curtain/smart_curtain.ino#L390-L397) | [L390–397](../firmware/smart_curtain/smart_curtain.ino#L390-L397) | Two-stage radio watchdog: sends UART break + `0x55` (`RS_RESYNC`) to recover baud lock while preserving the LoRaWAN session; triggers hardware reset if `sys get ver` times out. |
| [`void radioWake()`](../firmware/smart_curtain/smart_curtain.ino#L401-L407) | [L401–407](../firmware/smart_curtain/smart_curtain.ino#L401-L407) | Real product: ends `sys sleep` with the same break + `0x55`, then `sys get ver` checks the radio is awake (`#R awake`); if it stays silent, the watchdog path resets it and rejoins. |
| [`void radioLine(char *s)`](../firmware/smart_curtain/smart_curtain.ino#L409-L450) | [L409–450](../firmware/smart_curtain/smart_curtain.ino#L409-L450) | Processes RN2483 responses: handles `mac_rx 1 <hex>` downlinks at any time (Class A or Class C), `accepted` OTAA join (`costMs = 51` ms @ DR5 or `165` ms @ DR3), `mac_tx_ok`, `not_joined`/`frame_counter`, resync/wake verification, and logs unexpected lines as `#R? ...`. |
| [`void serviceRadio()`](../firmware/smart_curtain/smart_curtain.ino#L452-L506) | [L452–506](../firmware/smart_curtain/smart_curtain.ino#L452-L506) | Reads RN2483 UART lines, writes at most 1 byte of `rOut` per loop pass (keeping stepper timing jitter-free), drives state timeouts, emits `mac tx uncnf 1 <hex>` when idle, and sends a state uplink every `POLL_MS` when not in Class C. Real product: puts the radio to sleep when idle (`#R asleep`) and, before waking it for the next uplink, prints `# deep sleep: N wake-ups since the radio slept`. |

### Sensors, Airtime Guard & AVR Power Management

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`void adcOn()`](../firmware/smart_curtain/smart_curtain.ino#L558) / [`void adcOff()`](../firmware/smart_curtain/smart_curtain.ino#L559) | [L558–559](../firmware/smart_curtain/smart_curtain.ino#L558-L559) | Enables/disables ADC peripheral clock and `ADEN` strictly around sampling to cut idle current. |
| [`unsigned int readLight(byte pin)`](../firmware/smart_curtain/smart_curtain.ino#L560) | [L560](../firmware/smart_curtain/smart_curtain.ino#L560) | Performs dummy `analogRead(pin)` after MUX/wake then returns the second settled reading. |
| [`void serviceSensors()`](../firmware/smart_curtain/smart_curtain.ino#L562-L584) | [L562–584](../firmware/smart_curtain/smart_curtain.ino#L562-L584) | Samples `PIN_OUT` (`A0`) and `PIN_IN` (`A1`) at 1 Hz, averages over `tickMs`, calls [`decide(R_AUTO)`](../firmware/smart_curtain/smart_curtain.ino#L177-L192) when motor idle, and prints non-blocking `#L ...` USB telemetry (`availableForWrite() >= 50`; demo build only). |
| [`void serviceBudget()`](../firmware/smart_curtain/smart_curtain.ino#L586-L593) | [L586–593](../firmware/smart_curtain/smart_curtain.ino#L586-L593) | Refills `allowance` by `1 ms` every `2880 ms` (`30,000 ms / 24 h` TTN limit, capped at a `3,000 ms` burst allowance), transmits deferred `havePending` uplinks once budget and motor state permit, and forces a `1 h` `R_HEARTBEAT`. |
| [`void powerSetup()`](../firmware/smart_curtain/smart_curtain.ino#L601-L608) | [L601–608](../firmware/smart_curtain/smart_curtain.ino#L601-L608) | Disables SPI, TWI, Timer1, Timer2, analog comparator (`ACSR |= ACD`), digital buffers on `A0`/`A1` (`DIDR0`), turns off `LED_BUILTIN` (`D13`), and turns ADC off. |
| [`void idle()`](../firmware/smart_curtain/smart_curtain.ino#L610-L614) | [L610–614](../firmware/smart_curtain/smart_curtain.ino#L610-L614) | Executes `SLEEP_MODE_IDLE` whenever `!dir && rOutPos >= rOutLen` (woken by Timer0 / UART / pin-change interrupts within ≤ 2 ms). |
| [`bool deepSleepOk()`](../firmware/smart_curtain/smart_curtain.ino#L626-L631) | [L626–631](../firmware/smart_curtain/smart_curtain.ino#L626-L631) (stub [L655](../firmware/smart_curtain/smart_curtain.ino#L655)) | Real product: `true` only on the LoRa link while the radio has slept for 200 ms+, the motor stands still, nothing waits to be sent, no USB input for 5 s, and no button is mid-debounce. Always `false` in the demo build. |
| [`void deepSleep()`](../firmware/smart_curtain/smart_curtain.ino#L633-L653) | [L633–653](../firmware/smart_curtain/smart_curtain.ino#L633-L653) (stub [L656](../firmware/smart_curtain/smart_curtain.ino#L656)) | Real product: power-down sleep with the brown-out detector off. Wakes on the watchdog (interrupt mode, 8 s; `millis()` is moved on 8 s) or a pin change on `D0` (USB RX) or the buttons `D3`/`D4`/`D5`; counts the wake-ups in `deepSleeps`. Empty in the demo build. |
| [`void printResetCause(byte f)`](../firmware/smart_curtain/smart_curtain.ino#L659-L667) | [L659–667](../firmware/smart_curtain/smart_curtain.ino#L659-L667) | Decodes `MCUSR` bits (`PORF`, `EXTRF`, `BORF`, `WDRF`) at startup. |
| [`void setup()`](../firmware/smart_curtain/smart_curtain.ino#L669-L696) / [`void loop()`](../firmware/smart_curtain/smart_curtain.ino#L698-L706) | [L669–706](../firmware/smart_curtain/smart_curtain.ino#L669-L706) | Initialization sequence and non-blocking cooperative superloop. |

---

## 4. TTN Payload Formatter Reference (`assets/ttn_payload_formatter.js`)

Optional JavaScript codec for TTN Console Live Data readability (validated by [`assets/test_formatter.js`](../assets/test_formatter.js)):

| Function | Role |
| :--- | :--- |
| [`decodeUplink(input)`](../assets/ttn_payload_formatter.js#L8-L28) | Validates `fPort === 1` and 4-byte length; decodes `last_command_id`, `reason`, 8 flag booleans (including v4.1 `calibrating`), and `% closed` `position` (`255 → null`). |
| [`pct(v)`](../assets/ttn_payload_formatter.js#L38) | Validates integer percentage `0..100`. |
| [`encodeDownlink(input)`](../assets/ttn_payload_formatter.js#L39-L71) | Encodes JSON commands (`position`, `mode`, `auto`, `schedule`, `calibrate`) into FPort 1 binary byte arrays with range validation. |
| [`decodeDownlink(input)`](../assets/ttn_payload_formatter.js#L73-L89) | Inverse decoder converting FPort 1 downlink byte arrays back into structured command objects for TTN console inspection. |
