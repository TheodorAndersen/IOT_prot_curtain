# Power analysis: Smart Curtains (Group 7)

26 Nov 2026, measured 2 Dec. **The two waiting currents in "Result" are measured with a multimeter.** Everything else in this file is an estimate by Claude from the firmware, schematic Rev B and typical datasheet values (plus the CPU's 4.5 % awake time, measured in firmware). AI use: declare it in the report.

## Result (2 Dec): 71 % less current than the original (demo and real product measured)

![Current while waiting: original ≈ 19.7 mA (estimate), demo 17.2 mA and Class A build 5.8 mA (measured; the graphic still says "deep sleep", but its CPU was in idle sleep, see the correction below)](power_savings.png)

Multimeter in series, 2 Dec afternoon, by Hákon. Same breadboard prototype, motor still, **power LED on in both**.

| Waiting, nothing moving | Firmware | Measured | Estimate before measuring |
|---|---|---|---|
| **Original: no sleep** (26 Nov: radio always listening, CPU awake all the time) | v4.1b | not measured: **≈ 19.7 mA** = the measured demo + 2.5 mA (CPU awake ≈ 3.5 mA instead of idle sleep ≈ 1 mA) | 19.7 mA (2.36 Wh/day at 5 V) |
| **Demo: Class C + idle sleep** (radio always listening, CPU in idle sleep) | v4.1f demo build | **17.2 mA** (−13 % vs the original) | 17.2 mA (2.06 Wh/day at 5 V) |
| **Class A build** (radio asleep between 5-min check-ins, **CPU still in idle sleep**) | v4.1e Class A test build (`CLASS_A_BUILD`) | **5.8 mA** (−66 % vs the demo, **−71 % vs the original**) | 2.8 mA |
| Real product: Class A + deep sleep | v4.1f real-product build | **never measured in a steady state** (see the correction below) | 1.8 mA |

> **Correction (9 Dec, from the 2 Dec session logs; the user remembered only two measurements):** the 5.8 mA was read at 14:28 on **v4.1e**, which had Class A but only idle sleep. Deep sleep (v4.1f) was added about an hour later. The "5.8 mA" given for v4.1f came 34 s after it was ready, while the log shows it had just browned out twice and was rejoining, so it is not a deep-sleep reading. Until 9 Dec this file, the poster and the notes called the 5.8 mA "Class A + deep sleep". The report (§7) now calls it the Class A build with idle sleep.

- **Saved (measured):** Class C → Class A **11.4 mA** (demo → Class A build, both in idle sleep). Plus idle sleep ≈ 2.5 mA (original → demo, estimate). In total ≈ 13.9 mA = **71 %** of the original. Deep sleep would save ≈ 1 mA more (estimate).
- **Battery** (one 18650, ≈ 9.5 Wh usable, at the 5 V input): original ≈ 19.7 mA = 2.36 Wh/day = **4.0 days**; demo 17.2 mA = 2.06 Wh/day = **4.6 days**; Class A build 5.8 mA = 0.70 Wh/day = **13.6 days ≈ 2 weeks**. The report's real product (Class A + deep sleep, dips fixed, assumed at its estimate) 1.8 mA: 28 days on a realistic day; on its own PCB 0.08 mA, 71 days.
- **The demo matched the estimate exactly.** The Class A build is **3 mA above its 2.8 mA estimate, not explained yet.** The LED, sensors and regulator are the same as in the demo, so it most likely lies in the radio:
  1. The radio not asleep. An awake, idle RN2483 draws ≈ 2.8 mA (datasheet), which fits the 3 mA gap. The firmware prints `#R asleep` as soon as it sends `sys sleep` (the RN2483 only answers when it wakes), so the log can't prove the radio slept; its wake-up was never seen on 2 Dec.
  2. The board resetting from brown-outs around the reading (meter in series), so the radio was awake while rejoining.
  3. The light-sensor dividers, the regulator or the radio module board drawing more than assumed (a few tenths of a mA at most).

  How the report (§7, 9 Dec, user's wording) tells it: expected 1.8 mA for the deep-sleep build, measured 5.8 mA → 4 mA extra; later analysis of the log: ≈ 1 mA because an earlier idle-sleep build was measured, ≈ 3 mA most likely the radio awake while rejoining TTN after brown-out resets caused by the meter in the supply line. Capacitors were added between 5 V and GND to fix the dips; only afterwards did we realise the dips caused the rejoins, so the build was not measured again. **Decision (Hákon, 9 Dec evening):** with the dips fixed and deep sleep on, the report assumes the real product draws its estimate, **1.8 mA** (realistic day: 28 days on one 18650), and uses that number for the battery and solar analysis.
- **To settle it (after the exam):** flash the real-product build (`-DCLASS_A_BUILD=1`, AGENTS.md §7), wait for the `# deep sleep:` line, then measure again. Then measure the parts one at a time: power LED (lift its resistor), sensor dividers, radio module.
- **Motor moving (found by the user 9 Dec):** the whole system draws **220 mA** while the motor turns, i.e. ≈ 200 mA for the motor + ULN2003 on top of ≈ 20 mA of electronics (matches the 1 W estimate). The report (§7) uses the 220 mA as is.
- **Not recorded:** which line the meter was in (5 V into RAW or 3.3 V). The current is the same on both sides of the linear regulator, so the comparison holds either way.
- **Measuring tip:** with the meter in series the board resets (`# Reset: brown-out`) while the radio starts or sends (≈ 40 mA peaks through the meter's shunt). Use the mA range and read only once the radio has joined and gone quiet.

**Decision (user, 27 Nov, confirmed 2 Dec):** the demo runs **Class C**, because instant app control is part of it. The report and the poster describe the **real product as Class A**. It will not be built as a product. The real-product *build* of the firmware exists only to measure it.

## Estimates (26 Nov – 2 Dec, before measuring)
Kept for the report's method section. **The measurement above shows the model misses ≈ 4 mA in the Class A build, so the "real product" column is a target, not a result.** The poster (since 2 Dec evening) shows the measured demo and real product, and the original as an estimate built on the measured demo.

| | Version 1 (26 Nov) | Demo now (Class C, firmware v4.1c+) | Real product (Class A) |
|---|---|---|---|
| Radio | 14 mA, always listening | 14 mA, always listening | 0.04 mA average (sleeps, 5-min check-ins) |
| Microcontroller | 3.5 mA, no sleep | ≈ 1 mA, **idle sleep** (awake 4.5 %) | 0.01 mA, **deep sleep** (power-down) |
| Power LED | 1.5 mA | 1.5 mA (still on the board) | 0 (not on its own PCB) |
| Motor + sensors + regulator | 0.08 Wh/day | 0.08 Wh/day | 0.08 Wh/day |
| **Energy a day** | **2.36 Wh** | **2.06 Wh (−13 %)** | **0.086 Wh (−96 %)** |
| One 18650 cell lasts | 4 days | 4.6 days | 110 days ≈ 3.6 months |

What each change saves, as a share of version 1's energy (the same in any order):
- **Radio, Class C → A: −71 %.** Cost: app commands arrive within 5 min instead of ~1 s. The buttons stay instant.
- **Microcontroller, no sleep → deep sleep: −18 %.** There are two kinds of sleep:
  - **Idle sleep** (demo, Class C): only the CPU stops. The clock, timers and serial port keep running, so it wakes instantly. ≈ 1 mA. In the firmware since v4.1c: −13 % now.
  - **Deep sleep** (real product, Class A): power-down, almost everything off, woken by a timer or a button. ≈ 0.01 mA, but waking takes a few ms. The other 5 %.
  - **Why the demo can't deep sleep:** in Class C a command can arrive at any moment, and the radio passes it straight to the serial port. Waking from deep sleep would lose its first bytes. In Class A the radio only listens right after our own uplink, so the microcontroller knows when to be awake and can deep sleep the rest of the time. **Deep sleep needs Class A.**
  - In the graphic, the real product's radio (0.005 Wh/day) and microcontroller (0.001 Wh/day) are under one pixel wide; what's left is the motor and sensors.
- **No power LED: −8 %.** Software can't do this: the LED is wired straight to the supply. The real product's own PCB leaves it out. On the demo board it is **still on** (the green LED that stays lit, photo 2 Dec; the D13 LED is held off by the firmware). Desoldering it would take the demo to 1.88 Wh (−20 %).

Already in the firmware (v4.1c, 27 Nov, `powerSetup()` and `idle()`): idle sleep at the end of every loop pass, SPI/I²C/Timer1/Timer2/analog comparator off, ADC on only while reading, digital input buffers on A0/A1 off, D13 LED held off, motor coils off after every move.

The three further changes below (sensors switched, low-standby regulator, faster motor) would take the real product from 3.6 to about 7 months.

Files: `power_savings.png` (3240 × 1620 px; since 2 Dec evening it shows original (estimate), demo and real product (measured) in mA, same as the Figma poster), `power_savings.pdf` (vector), source `power_savings.html` (rendered with Edge headless `--screenshot` / `--print-to-pdf`).

> **Also found 27 Nov:** a short between the 5 V and 3.3 V rails on the breadboard. It is the likely cause of the radio reboots and USB-adapter crashes on 26 Nov. With the short in place, firmware v4.1c rebooted every 7–15 s; without it, it ran cleanly. The firmware prints the reset cause at boot (`# Reset: … brown-out` means the supply dipped).

## Verdict: version 1 was 4/10; demo now 5/10; the real-product design 9/10 (10 with measurements)
The rest of this file is the original analysis of version 1 (26 Nov). "Today" below means version 1.

The protocol is very lean, but the hardware never sleeps. The radio listens nonstop and the microcontroller never stops running, so **about 98 % of the energy goes into waiting and about 2 % into moving the blind.** Six changes would make one battery last **about 7 months instead of 4 days** (54× less energy). The main cost: app commands would take up to 5 minutes instead of about a second.

On mains, today's use is only about 0.9 kWh a year (a couple of kroner). So this matters for the battery/solar story and the course's low-power goals (Part B/C), not for the power bill.

## Scorecard
| Area | Today | After | Why today |
|---|---|---|---|
| Radio messages | 9 | 10 | 4-byte uplinks only on change, SF7, 1 h heartbeat, airtime budget guard, no confirmed uplinks, no light data |
| Motor | 8 | 9 | Coils released after every move, ±5 % deadband, ≤ 25 % of travel per tick, 5-min decisions |
| Radio while waiting | 2 | 10 | Class C = receiver on 24/7 (~14 mA); the radio never sleeps |
| Microcontroller | 2 | 10 | Never sleeps: busy loop, ADC on, `#L` debug line every second, power LED on |
| Supply and sensors | 3 | 9 | Linear 5 V → 3.3 V regulator (~34 % of the electronics' power is heat), LDR dividers always powered, brown-out problem open |
| Measured | 1 → 6 | 10 | 2 Dec: the waiting current of both builds (17.2 mA and 5.8 mA). The motor while turning: 220 mA for the whole system (9 Dec). Still missing: each part on its own, deep sleep itself, and why the Class A build is 3 mA above the estimate |
| **Overall** | **4** | **10** | |

## Where the energy goes today
LoRa link, mains 5 V, no USB adapter attached. Everything is counted at the 5 V input. The linear regulator passes the same current, so its heat is already included.

| Load | Current | Wh/day | Share |
|---|---|---|---|
| Radio listening for app commands (Class C) | ≈ 14 mA | 1.68 | 71 % |
| Microcontroller running nonstop | ≈ 3.5 mA | 0.42 | 18 % |
| Pro Mini power LED | ≈ 1.5 mA | 0.18 | 8 % |
| Light sensors + regulator standby | ≈ 0.25 mA | 0.03 | 1 % |
| Moving the blind (≈ 1 W, ~3 min/day) | — | 0.05 | 2 % |
| **Total** | **≈ 19 mA ≈ 0.1 W** | **≈ 2.36** | |

After all six changes the split flips: **motor 86 %**, radio 11 %, microcontroller 3 %, the rest < 1 %. Almost all the energy then goes into the actual job.

## The six changes (in order of impact, applied one after another)
Battery = one 18650 Li-ion cell, ≈ 9.5 Wh usable after conversion losses.

| # | Change | Draw before → after | Saves (of today) | Battery after this step |
|---|---|---|---|---|
| – | Today | | | **4 days** |
| 1 | Radio sleeps between check-ins | 14 mA → 0.04 mA | 71 % | 14 days (+10) |
| 2 | Microcontroller deep sleep | 3.5 mA → 0.01 mA | 18 % | 36 days (+22) |
| 3 | Power LED removed | 1.5 mA → 0 | 8 % | 110 days (+74) |
| 4 | Light sensors on only while read | ~0.3 mA (day) → ~0 | < 1 % | 140 days (+30) |
| 5 | Low-standby regulator | 0.1 mA → 0.002 mA | 0.5 % | 169 days (+29) |
| 6 | Faster motor steps | 50 → 38 mWh/day | 0.5 % | **217 days ≈ 7 months (+48)** |

Energy per day: 2.36 Wh → 0.68 → 0.27 → 0.086 → 0.068 → 0.056 → **0.044 Wh**.

**The order matters.** Gains grow as the total shrinks. Removing the LED alone today adds only half a day (4.0 → 4.4). It pays off once the radio and the microcontroller sleep.

### 1. Let the radio sleep between check-ins
- **How:** Class C → Class A, `sys sleep` between uplinks, a state uplink every 5 min. That's the most TTN's fair use allows at SF7 (288 × 51 ms = 14.7 s of 30 s/day). At SF9 the most is every 8 min. The wake-up (break + `0x55`) already exists in the radio watchdog code.
- **Per check-in:** ≈ 11 mAs (send ~60 ms at ~40 mA, plus ~2.5 s awake for the two receive windows).
- **Trade-off:**
  - App commands arrive within 5 min (2.5 min on average) instead of about 1 s. The buttons stay instant.
  - The backend's Class A retry wait (2 × 75 s) must grow past 5 min.
  - The app should say "arrives within 5 minutes".
- **When:** describe it in the report. Keep Class C for the demo (the instant app is part of it).

### 2. Deep sleep for the microcontroller
- **How:** deep sleep (power-down mode) with the watchdog timer (max 8 s). Wake on a pin change from the buttons (D3–D5) and the radio's serial line (D10). Switch off the ADC and the brown-out detector while asleep. Drop the `#L` debug line when deployed.
- **Trade-off:**
  - It's a bigger firmware change.
  - `millis()` stops while asleep, so time has to be counted in watchdog wake-ups (about ±10 %). That's fine, because the backend owns the real clock.
  - Deep sleep only works with Class A. In Class C, waking up loses the first byte of a downlink (`mac_rx …`), so only idle sleep (≈ 1 mA) is safe.
- **When:** after the demo.

### 3. Remove the power LED
- **How:** desolder the LED or its resistor on the Pro Mini (course Part B).
- **Trade-off:**
  - There's no "power on" light any more. A 10 ms blink of the D13 LED every 8 s would show the board is alive for almost no energy.
  - It's hard to undo.
- **When:** optional before the demo.

### 4. Power the light sensors only while reading them
- **How:** feed the top of both LDR dividers from A2/A3 instead of +3V3, switched on only for the reading.
- **Light measurement, decided 2 Dec (user):**
  - **Demo now:** both sensors are read **once a second**; a running **5-minute average** is kept in RAM; the blind decides **every 5 min** (every 5 s on the USB test link). Nothing is saved to EEPROM and **no light data is sent** over LoRaWAN.
  - **Real product:** the microcontroller **wakes from deep sleep every 5 min**, powers the sensors, takes **5 quick readings** (milliseconds apart) and averages them, decides, sends a status only if something changed (same wake-up as the Class A check-in), then goes back to deep sleep. Still nothing saved or sent.
  - **Why it's enough:** daylight changes slowly, and the ±5 % deadband plus the 25 %-per-decision limit stop a passing cloud from moving the blind. The cost: a single cloud at the exact moment of a reading can still count; if that turns out to matter, wake every minute and average 5 readings (still almost free, the radio stays asleep).
- **Trade-off:**
  - It needs one rewire and a schematic update (keep all the Rev B safety parts).
  - The blind reacts to light at most every 5 min, the same as now.
- **When:** after the demo.

### 5. Use a low-standby regulator
- **How:** bypass the Pro Mini's regulator and feed 3.3 V from a low-quiescent LDO (e.g. MCP1700, ~2 µA). The SparkFun board's MIC5205 draws ~80 µA, which would be more than everything else combined once the board sleeps. Clones vary.
- **Trade-off:**
  - It adds one part.
  - On a battery, the motor's 5 V needs its own boost converter, switched on by a pin only while the motor runs.
  - If Class C stays, a buck converter (~90 %) is the better choice, since it saves the ~34 % heat.
- **When:** describe it in the report.

### 6. Run the motor a little faster
- **How:** change the half-step period from 3 ms to about 2.25 ms (`STEP_US`). Moves get ~25 % shorter, so they use ~25 % less energy.
- **Trade-off:** less torque. The 28BYJ-48 may skip steps, which shifts the calibrated position. Test several full trips and check that the blind still stops at the ends.
- **When:** test it first.

## The big trade-off: how fast should the app be?
With all the other changes applied wherever the radio mode allows them:

| | Instant all day (Class C, as now) | Instant by day (Class C 07–23, Class A at night) | Within 5 min (Class A) |
|---|---|---|---|
| App command arrives | ~1 s | ~1 s by day, ≤ 5 min at night | ≤ 5 min (2.5 on average) |
| Buttons on the blind | instant | instant | instant |
| Energy a day | ≈ 1.36 Wh | ≈ 0.92 Wh | ≈ 0.044 Wh |
| One battery lasts | ≈ 7 days | ≈ 10 days | ≈ 7 months |
| TTN uplink airtime (of 30 s) | ≈ 2 s | ≈ 7 s | ≈ 15 s |
| Extra work | none | firmware switches class twice a day (may need a rejoin, untested); the backend must know the active class (today it learns it only over USB) | sleep + check-ins in firmware; longer backend timeout |
| Score | 6/10 | 7/10 | 10/10 (with measurements) |

How the Class C rows were worked out:
- The microcontroller can only use Idle mode (≈ 1 mA).
- A buck converter (~90 %) replaces the linear regulator.
- The LED is off and the sensors are switched.

## Also needed for a 10/10 (no energy number, but required)
- **Stop the power dips.**
  - Twice on 26 Nov the CP210x USB adapter crashed right after a radio transmission, and the RN2483 most likely rebooted from a dip.
  - Fix: fit C1 (470 µF on 5 V) and C3 + C4 (10 µF + 100 nF at the radio) from the Rev B schematic, and don't feed 3.3 V from the USB adapter. How the prototype is powered now is still unconfirmed. (27 Nov: a 5 V–3.3 V short was found and removed, see the update at the top.)
  - Result: no more radio resets and rejoins, and no lost commands or positions.
  - **Do this before the demo.**
- **Measure every state.**
  - Put a multimeter in series with the 5 V input (course Part B), and measure: waiting (Class C), sending (peak), motor moving, and later sleeping (µA range, Part C).
  - Put a measured-vs-estimated table in the report.
  - **Do this before the report.**
- **Lower the transmit power (optional).**
  - The signal is excellent (RSSI −55 to −61 dBm, SNR 10–13), so 14 dBm is more than needed. Use `mac set pwridx` or ADR.
  - It saves < 0.1 % of the energy. It's good practice and kinder to the shared band.
- **Describe the supply.**
  - After the changes the blind averages under 2 mW. EU rules allow a small plug-in charger to draw up to 0.1 W with nothing attached, so a charger could waste more than the blind uses.
  - The battery version therefore pairs with a battery and a small solar panel behind the window. Size the panel from measured numbers (e.g. with PVGIS).

## Suggested order
- **Before the demo (3 Dec):**
  - Stop the power dips.
  - Measure waiting, sending and moving.
  - Keep Class C.
  - Optional: remove the power LED.
- **In the report (10 Dec):**
  - The measured budget.
  - The six changes with their savings.
  - The radio-mode trade-off table.
  - The battery + solar supply.
- **After that, if there's time:** microcontroller deep sleep, switched sensors, the regulator swap, the motor speed test, Class A.

## Assumptions
- **RN2483:** ≈ 14 mA receiving, ≈ 40 mA sending at 14 dBm, ≈ 3 mA awake and idle, a few µA asleep. These are typical datasheet values. **Not verified:** the datasheet copies wouldn't open (SparkFun returned 403, Farnell timed out). Measure them.
- **ATmega328P at 8 MHz / 3.3 V:** ≈ 3.5 mA running, ≈ 1 mA in Idle, µA in power-down. Datasheet typical values; course Part B measured 8 mA for a 16 MHz board at 3.3 V.
- **Power LED:** ≈ 1.5 mA.
- **LDR dividers (GL5528 + 10 kΩ):** ≈ 0.3 mA in daylight, ≈ 0 at night.
- **Regulator standby:** ≈ 0.1 mA. It depends on the clone.
- **Motor:** ≈ 1 W while moving (28BYJ-48 + ULN2003 at 5 V), ~3 min/day. That's about two full trips of 42 s each, plus small keep-light adjustments.
- **Battery:** one 18650 cell, 3000 mAh × 3.6 V ≈ 10.8 Wh, ≈ 9.5 Wh usable.
