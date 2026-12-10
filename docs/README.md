# IoT Smart Curtain — Technical Documentation & Setup

This directory contains the documentation covering everything required to build, run, verify, and maintain the **IoT Smart Curtain** system: prerequisites, external library references, and program-block / function-level documentation for the firmware, backend, USB bridge, frontend, and deployment automation.

## Documentation Map

| Document | Contents |
| :--- | :--- |
| [LIBRARIES.md](LIBRARIES.md) | Complete reference to all firmware, Python, TypeScript/React, Capacitor, Docker, and Android SDK libraries and versions |
| [FIRMWARE.md](FIRMWARE.md) | Arduino Pro Mini + RN2483 firmware ([`smart_curtain.ino`](../firmware/smart_curtain/smart_curtain.ino) v4.1f, demo and real-product builds) blocks, EEPROM layout, radio state machine, every function, and TTN payload formatter |
| [BACKEND.md](BACKEND.md) | FastAPI backend modules (`config`, `models`, `protocol` + `protocol.json`, `db`, `device_manager`, `transport`, `main`), PostgreSQL schema, sync planner, and USB bridge |
| [FRONTEND.md](FRONTEND.md) | React + Capacitor codebase architecture, routes, hooks, UI components, utilities, i18n, and Android/GCP build scripts |
| [../assets/PROTOCOL_FINAL.md](../assets/PROTOCOL_FINAL.md) | Authoritative LoRaWAN `v4.1` binary byte protocol specification |
| [../assets/iot_curtain_motor_backend_specification.md](../assets/iot_curtain_motor_backend_specification.md) | Backend specification (REST API contract, PostgreSQL schema, sync planner, and handshake state machine) |
| [../assets/iot_curtain_motor_frontend_specification.md](../assets/iot_curtain_motor_frontend_specification.md) | Frontend specification (screens, interaction flows, confirm-before-send UX, and PWA/Capacitor requirements) |
| [../assets/power/POWER_ANALYSIS.md](../assets/power/POWER_ANALYSIS.md) | Power measurements and battery-life analysis (Class C demo vs. Class A deep-sleep build) |
| [../deploy/gcp/README.md](../deploy/gcp/README.md) | GCP Compute Engine + Nginx + Let's Encrypt HTTPS deployment guide |
| [../deploy/android/README.md](../deploy/android/README.md) | Android PWA & Dockerized Capacitor APK build guide |
| [../usb_bridge/README.md](../usb_bridge/README.md) | Optional PC USB-to-MQTT bench bridge (`usb-debug` profile) guide |

---

## Everything Required Before Running the Code

### 1. Repository & Configuration File

1. **Clone / obtain repository:** Root directory contains `firmware/`, `backend/`, `FrontEnd/`, `usb_bridge/`, `deploy/`, `assets/`, [`docker-compose.yml`](../docker-compose.yml), and [`.env.example`](../.env.example).
2. **Create `.env` in repository root** (copied from [`.env.example`](../.env.example); gitignored):

| Variable | Required When | Purpose / Default |
| :--- | :--- | :--- |
| `TRANSPORT_MODE` | Always | `ttn_mqtt` (live TTN hardware) or `mock` (offline `MockTransport` simulator) |
| `MQTT_API_KEY` | `TRANSPORT_MODE=ttn_mqtt` | TTN v3 MQTT API key (Application → Integrations → MQTT) |
| `TTN_APPID` | `TRANSPORT_MODE=ttn_mqtt` | TTN Application ID |
| `TTN_DEVID` | Always | TTN End Device ID (also seeded into `devices.ttn_device_id`) |
| `TTN_REGION` | `TRANSPORT_MODE=ttn_mqtt` | TTN cluster region (default `eu1`) |
| `POSTGRES_USER`, `POSTGRES_PASSWORD`, `POSTGRES_DB` | PostgreSQL / Docker | Credentials (`curtain` / strong password / `curtain`); backend builds DSN automatically |
| `DATABASE_URL` | Bare-metal without `POSTGRES_PASSWORD` | Full `postgresql://user:pass@host:port/db` DSN |
| `PROTOCOL_VERSION` | Optional | `v4` (default; uses [`backend/protocol.json`](../backend/protocol.json)) or `v3` ([`protocol.v3.json`](../backend/protocol.v3.json)) |
| `SCHEDULE_TIMEZONE` | Optional | IANA timezone for open/close schedules (default `Europe/Copenhagen`) |
| `DEMO_USER_EMAIL`, `DEMO_USER_PASSWORD` | Auth seeding | Login email (`demo@example.com`) and plaintext password (hashed to MD5, then SHA-256 in DB; takes precedence over `DEMO_USER_PASSWORD_MD5`) |
| `DEVICE_NAME`, `DEVICE_DEV_EUI` | Seeded device row | Human label and 16-hex DevEUI |
| `NGINX_HTTP_PORT` | Local Docker | Loopback HTTP port (default `8080`, bound to `127.0.0.1`) |
| `DOMAIN`, `CERTBOT_EMAIL` | GCP HTTPS production | Public DNS hostname and Let's Encrypt email |
| `GCP_*`, `DEPLOY_*`, `VITE_API_BASE_URL` | GCP / APK scripts | Project, region/zone, Cloud DNS zone, VM/IP names, repo URL, and mobile API base URL |
| `COMPOSE_PROFILES`, `USB_MQTT_*` | Opt-in USB debug | Set `COMPOSE_PROFILES=usb-debug`, `USB_MQTT_HOST=mosquitto`, and strong `USB_MQTT_PASSWORD` only when debugging via USB |

---

### 2. Hardware & Firmware Prerequisites ([`firmware/smart_curtain/`](../firmware/smart_curtain/smart_curtain.ino))

**Physical Components & Wiring**

| Component | MCU Pin(s) | Notes |
| :--- | :--- | :--- |
| Arduino Pro Mini (3.3 V / 8 MHz, ATmega328P) | — | Runs at 8 MHz; USB-UART adapter needed for flashing/debug (`9600` baud) |
| Microchip RN2483 LoRaWAN module (fw `1.0.5`) | `D10` (RX ← TX), `D11` (TX → RX), `D12` (`RST`) | `SoftwareSerial` at `9600` baud (auto-bauds RN2483 from `57600`); EU868 |
| ULN2003 driver + 28BYJ-48 stepper motor | `D6`, `D7`, `D8`, `D9` (`IN1`–`IN4`) | 8-phase half-stepping (`STEP_US = 3000`, `UP_SIGN = 1`) |
| Outdoor & indoor LDR light dividers | `A0` (outdoor), `A1` (indoor) | `DIDR0` disables digital input buffers on `ADC0`/`ADC1` |
| Physical override / calibration buttons | `D5` (Up), `D3` (Down), `D4` (Stop) | Active-HIGH with external pull-downs, 30 ms debounce (`v4.1c+` pinout) |

**Software & TTN Prerequisites**
1. **Toolchain:** Arduino IDE (or `arduino-cli`) with **Arduino AVR Boards** package (`avr-gcc`, `EEPROM.h`, `SoftwareSerial.h`, `avr/power.h`, `avr/sleep.h`, `avr/wdt.h` — all built into AVR Core; **no external third-party Arduino libraries required**).
2. **OTAA Keys (`Credentials.h`):** Copy [`firmware/smart_curtain/Credentials.example.h`](../firmware/smart_curtain/Credentials.example.h) to `firmware/smart_curtain/Credentials.h` (gitignored) and populate `appEui` (16 hex chars) and `appKey` (32 hex chars). Without `Credentials.h`, firmware still compiles and works on the USB test link (`LINK U`), while LoRaWAN OTAA joins are skipped.
3. **Pick the build:** the default compile is the **demo build** (Class C + idle sleep: app commands arrive within about a second). The **real-product build** (Class A + deep sleep, for battery use) compiles with `-DCLASS_A_BUILD=1`; give it its own build folder so the wrong one is never uploaded:
   ```powershell
   arduino-cli compile --fqbn arduino:avr:pro:cpu=8MHzatmega328 firmware/smart_curtain
   arduino-cli upload -p COM4 --fqbn arduino:avr:pro:cpu=8MHzatmega328 firmware/smart_curtain
   # real product:
   arduino-cli compile --fqbn arduino:avr:pro:cpu=8MHzatmega328 --build-property "compiler.cpp.extra_flags=-DCLASS_A_BUILD=1" --build-path build-real firmware/smart_curtain
   arduino-cli upload -p COM4 --fqbn arduino:avr:pro:cpu=8MHzatmega328 --input-dir build-real firmware/smart_curtain
   ```
   The boot banner over USB says which build runs (`fw v4.1f demo: Class C + idle sleep` / `fw v4.1f real product: Class A + deep sleep`).
4. **TTN Console End-Device Settings:**
   - Frequency plan: EU868 (RX2 DR3 / SF9 on `869.525 MHz`).
   - LoRaWAN Class: **Supports Class C** enabled on the TTN end-device profile for the demo build (otherwise TTN buffers downlinks until the next uplink). It only takes effect at the next join, so reset the board after changing it. The real-product build needs it **unticked**, or TTN sends commands while the radio sleeps.
   - DevEUI registered matching the RN2483 hardware EUI (`sys get hweui`, printed as `#R eui ...` on boot).
   - Payload formatters: optional copy of [`assets/ttn_payload_formatter.js`](../assets/ttn_payload_formatter.js) for readable console uplink/downlink inspection (the backend decodes raw `frm_payload` bytes directly).

---

### 3. Local Full-Stack Docker Prerequisites (Recommended)

- **Required software:** Docker Engine + Docker Compose plugin v2.24+ (Docker Desktop on Windows/macOS). No local Python, Node.js, or PostgreSQL installation is required to run the stack.
- **Launch:**
  ```powershell
  docker compose up -d --build
  ```
- **Verify:**
  - Web App / PWA: `http://127.0.0.1:8080/` (`/` Control, `/settings`, `/calibrate`, `/debug`)
  - Backend Health & Swagger OpenAPI: `http://127.0.0.1:8080/health`, `http://127.0.0.1:8080/api/docs`

---

### 4. Python Bare-Metal & Automated Test Prerequisites

- **Required software:** Python 3.12+ (recommended virtual environment `.venv`), PostgreSQL 16+ (or Docker Desktop for E2E/MQTT integration tests), and [`backend/requirements.txt`](../backend/requirements.txt).
- **Install & test commands:**
  ```powershell
  python -m venv .venv
  .\.venv\Scripts\pip install -r backend/requirements.txt
  .\.venv\Scripts\python.exe -m pytest backend/tests -v        # Full suite (requires Docker for MQTT & E2E)
  .\.venv\Scripts\python.exe -m pytest backend/tests -m "not docker" -v  # Fast unit/API tests only
  ```
- **Frontend tests (without local Node.js, via Docker):**
  ```powershell
  docker run --rm -v ${PWD}/FrontEnd:/app -w /app node:22-alpine sh -c "npm install && npx tsc --noEmit && npm test && npm run build"
  ```

---

### 5. Cloud Deployment (GCP) & Native Android APK Prerequisites

- **GCP Deployment (`deploy/gcp/scripts/`):** Google Cloud SDK (`gcloud`) authenticated with billing enabled on the target GCP project and an existing Cloud DNS managed zone for your domain. Run [`01-static-ip.ps1`](../deploy/gcp/scripts/01-static-ip.ps1) → [`02-firewall.ps1`](../deploy/gcp/scripts/02-firewall.ps1) → [`03-vm.ps1`](../deploy/gcp/scripts/03-vm.ps1) → [`04-dns.ps1`](../deploy/gcp/scripts/04-dns.ps1) → [`06-deploy-app.ps1`](../deploy/gcp/scripts/06-deploy-app.ps1) → [`07-verify.ps1`](../deploy/gcp/scripts/07-verify.ps1) (plus [`08-backup.ps1`](../deploy/gcp/scripts/08-backup.ps1) to archive DB/logs before [`99-teardown.ps1`](../deploy/gcp/scripts/99-teardown.ps1); see [`deploy/gcp/README.md`](../deploy/gcp/README.md)).
- **Android APK (`deploy/android/`):** Docker Desktop running Linux containers. Executing [`build-apk.ps1`](../deploy/android/build-apk.ps1) compiles the TypeScript/Vite app, installs Android SDK 35 + JDK 21 inside Docker, generates icons, syncs Capacitor, and outputs `dist-mobile\SmartCurtain-debug.apk` (see [`deploy/android/README.md`](../deploy/android/README.md)).
- **Optional USB Serial Bridge (`usb_bridge/`):** Python 3.10+, Silicon Labs CP210x USB-to-UART driver (closed Arduino Serial Monitor so COM port is free), `pip install -r` [`usb_bridge/requirements.txt`](../usb_bridge/requirements.txt), and `COMPOSE_PROFILES=usb-debug` + `USB_MQTT_HOST=mosquitto` + `USB_MQTT_PASSWORD` enabled on the backend (see [`usb_bridge/README.md`](../usb_bridge/README.md)).
