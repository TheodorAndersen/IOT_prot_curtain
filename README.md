# IoT Smart Curtain — Prototype & Operations Guide

End-to-end LoRaWAN smart roller blind prototype featuring **Arduino Pro Mini + RN2483** firmware (`v4.1f`), a **FastAPI + PostgreSQL** backend driven declaratively by `protocol.json`, a **React SPA/PWA & Android Capacitor** app, an optional **USB serial bench bridge**, and containerized **Docker / GCP HTTPS** deployment.

## Documentation, Specifications & Repository Map

| Area | Entrypoint / File | Description |
| :--- | :--- | :--- |
| **Include List & Setup** | [`docs/README.md`](docs/README.md) | Complete prerequisites & setup checklist (hardware wiring, `.env`, firmware builds, Docker, tests) |
| **Library Inventory** | [`docs/LIBRARIES.md`](docs/LIBRARIES.md) | Reference for all firmware, Python, React/Capacitor, Android SDK, and Docker dependencies |
| **Firmware Docs** | [`docs/FIRMWARE.md`](docs/FIRMWARE.md) | [`smart_curtain.ino`](firmware/smart_curtain/smart_curtain.ino) (`v4.1f`: Class C demo + Class A deep-sleep builds) & [`ttn_payload_formatter.js`](assets/ttn_payload_formatter.js) |
| **Backend Docs** | [`docs/BACKEND.md`](docs/BACKEND.md) | FastAPI modules, declarative `protocol.json` codec, PostgreSQL schema, sync planner, USB bridge, and `pytest` suite |
| **Frontend Docs** | [`docs/FRONTEND.md`](docs/FRONTEND.md) | React 19 / TypeScript / Capacitor architecture, hooks, components, Vitest suite, and build scripts |
| **Protocol Spec** | [`assets/PROTOCOL_FINAL.md`](assets/PROTOCOL_FINAL.md) | Authoritative LoRaWAN `v4.1` binary framing, flag bitfields, calibration opcode, and sync contract |
| **System Specs** | [`iot_curtain_motor_backend_specification.md`](assets/iot_curtain_motor_backend_specification.md), [`iot_curtain_motor_frontend_specification.md`](assets/iot_curtain_motor_frontend_specification.md) | Authoritative backend & frontend specifications (legacy drafts archived under [`assets/archived/`](assets/archived/)) |
| **Power Analysis** | [`assets/power/POWER_ANALYSIS.md`](assets/power/POWER_ANALYSIS.md) | Power measurements and battery-life analysis (Class C demo vs. Class A deep-sleep build) |
| **Deployment & Bridge** | [`deploy/gcp/README.md`](deploy/gcp/README.md), [`deploy/android/README.md`](deploy/android/README.md), [`usb_bridge/README.md`](usb_bridge/README.md) | Scripted GCP HTTPS stack, Android PWA / Dockerized APK build, and optional PC USB-to-MQTT bench bridge |

## Architecture & Container Versions

- **`postgres` (`postgres:19-alpine`)**: PostgreSQL 19 on an isolated `internal: true` bridge network (`db_internal`) with **zero host ports** (never exposed to the host or internet) and `scram-sha-256` password authentication enforced on all connection types.
- **`backend` (`python:3.15-slim`)**: FastAPI + `asyncpg` + TTN MQTTS / `MockTransport` service driven declaratively by [`backend/protocol.json`](backend/protocol.json) (v4 default) or [`backend/protocol.v3.json`](backend/protocol.v3.json) (`PROTOCOL_VERSION=v3`). Exposes internal port `8000` only on `app_net` (zero host ports).
- **`nginx` (`nginx:1.31.9-alpine`)**: Serves the built React SPA/PWA (`/` from [`FrontEnd/`](FrontEnd/)) and reverse-proxies REST calls (`/api/*` and `/health`) to `backend:8000` (pinned to `1.31.9` to avoid CVE-2026-123634). Bound strictly to `127.0.0.1:8080` locally, or `80`/`443` with TLS 1.2/1.3 in GCP production.
- **`mosquitto` (`eclipse-mosquitto:2`)**: Opt-in MQTT broker (`COMPOSE_PROFILES=usb-debug`, `USB_MQTT_HOST=mosquitto`) for the **USB link** of the app's USB/TTN switch (Debug page `/debug` → Connection). Zero host ports: the backend uses `mosquitto:1883`, and the USB bridge on the PC with the board plugged in ([`usb_bridge/`](usb_bridge/README.md)) comes in through nginx at `/mqtt` (WebSocket). No login by default (curtain topics only); set `USB_MQTT_PASSWORD` in `.env` to require one.
- **`certbot` (`certbot/certbot:latest`)**: Let's Encrypt issuance and automatic 12-hour certificate renewal in GCP production.

---

## Ports, Addresses & Routes

### Local Docker Stack (`docker compose up -d --build`)
Bound strictly to `127.0.0.1` on host port `${NGINX_HTTP_PORT:-8080}` (default `8080`):

| Address | What It Serves |
|---|---|
| `http://127.0.0.1:8080/` | React Web App / PWA Control page (curtain drag/presets, staged Manual/Automatic mode, rules & inline sunrise/sunset thresholds, 24h downlink budget) |
| `http://127.0.0.1:8080/login` | Login screen (`demo@example.com` / `curtain` by default, or `DEMO_USER_PASSWORD` from `.env`) |
| `http://127.0.0.1:8080/settings` | Settings screen (outdoor sunlight thresholds, language, theme, command confirmation mode, backend URL override) |
| `http://127.0.0.1:8080/calibrate` | Guided 4-step blind calibration wizard driven by live `calibrationStep` uplinks |
| `http://127.0.0.1:8080/debug` | Debug & Diagnostics page (transport/protocol state, 8-bit flags inspector, last command sent & queue, last uplink received, unified DL/UL wire log, Force State Sync) |
| `http://127.0.0.1:8080/health` & `/api/health` | Health check JSON (`ok`, `transportConnected`, `protocolVersion`) |
| `http://127.0.0.1:8080/api/docs` | Swagger UI interactive API docs (`/api/openapi.json` schema) |
| `http://127.0.0.1:8080/api/*` | REST API proxied to `backend:8000` (`/api/login`, `/api/status`, `/api/position`, `/api/mode`, `/api/auto`, `/api/settings`, `/api/calibrate`, `/api/link`, `/api/telemetry`, `/api/sync`, `/api/debug`, `/api/openapi.json`) |

### Internal Docker-Only & Outbound Addresses (Zero Host Ports)

| Address / Network | Service & Access |
|---|---|
| `http://backend:8000` (`app_net` bridge) | FastAPI backend container — internal only (not published to the host by `docker-compose.yml`) |
| `postgres:5432` (`db_internal` `internal: true` bridge) | PostgreSQL 19 container — zero host ports; inspect via `docker compose exec postgres psql -U curtain -d curtain` |
| `mosquitto:1883` / `mosquitto:9001` (`app_net` bridge) | USB-link MQTT broker — internal only; the USB bridge reaches port 9001 through nginx `/mqtt` |
| `<TTN_REGION>.cloud.thethings.network:8883` (outbound TLS) | TTN MQTTS broker when `TRANSPORT_MODE=ttn_mqtt` (disabled when `TRANSPORT_MODE=mock`) |

### GCP Production (`deploy/gcp/docker-compose.prod.yml`) & Local Dev / Test Ports

| Address | Purpose |
|---|---|
| `http://<DOMAIN>:80` | Let's Encrypt ACME challenge (`/.well-known/acme-challenge/`) & HTTP-to-HTTPS redirect |
| `https://<DOMAIN>:443` | Production Web/PWA (`/`, `/login`, `/settings`, `/debug`, `/calibrate`), `/health`, and `/api/*` over TLS 1.2/1.3 |
| `wss://<DOMAIN>/mqtt` | USB link: `python usb_bridge/mqtt_usb_bridge.py --server wss://<DOMAIN>/mqtt` on the PC with the board plugged in |
| `http://localhost:5173` | Optional Vite dev server (`cd FrontEnd && npm run dev`; proxies `/api` and `/health` to `http://127.0.0.1:8000`) |
| `http://127.0.0.1:8000` | Optional bare-metal FastAPI backend (`APP_HOST` / `APP_PORT` in `.env`, Swagger UI at `http://127.0.0.1:8000/docs`) |
| `http://127.0.0.1:18080` | Temporary port used by `backend/tests/test_docker_e2e.py` (`curtain-e2e-test` Compose project) |

---

## 1. Quickstart (Local Docker)

### Configure `.env`
Copy [`.env.example`](.env.example) to `.env` if you don't already have one, and fill in your credentials:
- `TRANSPORT_MODE` (`ttn_mqtt` for live hardware, or `mock` for offline UI/simulator testing without using TTN downlink quota)
- `MQTT_API_KEY`, `TTN_APPID`, `TTN_DEVID`, `TTN_REGION` (required when `TRANSPORT_MODE=ttn_mqtt`)
- `POSTGRES_USER`, `POSTGRES_PASSWORD`, `POSTGRES_DB` (when `POSTGRES_PASSWORD` is set, the backend builds the DSN automatically and safely URL-encodes special characters)
- `DEMO_USER_EMAIL`, `DEMO_USER_PASSWORD` (plaintext login password for the website; optional, takes precedence over `DEMO_USER_PASSWORD_MD5`)

### Start Stack (`postgres` + `backend` + `nginx`)
```powershell
# Uses TRANSPORT_MODE from .env
docker compose up -d --build

# Or override to offline simulator mode (MockTransport — does not touch TTN downlink quota)
$env:TRANSPORT_MODE="mock"; docker compose up -d --build
```

### Logs, Shutdown & Clean Reset
```powershell
# Follow backend logs
docker compose logs -f backend

# Stop all containers (keeps database data)
docker compose down

# Stop and delete persisted Postgres volume
docker compose down -v

# Full reset: remove containers, Postgres volume, and project-built images, then rebuild cleanly
docker compose down -v --rmi local --remove-orphans
docker compose build --no-cache
docker compose up -d
```

---

## 2. Running Tests

From the repository root using the project virtual environment (`.venv`):

```powershell
# Run ALL tests (protocol unit + FastAPI/workflow + local Mosquitto MQTT + full Docker Compose E2E)
.\.venv\Scripts\python.exe -m pytest backend/tests -v

# Fast tests only (skip the Docker container tests)
.\.venv\Scripts\python.exe -m pytest backend/tests -m "not docker" -v

# Pure LoRaWAN codec unit tests only (protocol.py + protocol.json)
.\.venv\Scripts\python.exe -m pytest backend/tests/test_protocol.py -v

# Local Eclipse Mosquitto MQTTS integration test only
.\.venv\Scripts\python.exe -m pytest backend/tests/test_mqtt_local.py -v

# Full-stack Docker Compose E2E & GCP config verification test only
.\.venv\Scripts\python.exe -m pytest backend/tests/test_docker_e2e.py -v
```

*(Ensure Docker Desktop is running before executing `test_mqtt_local.py` or `test_docker_e2e.py`.)*

Frontend type-check, Vitest suite, and production build (either locally in `FrontEnd/` or via Docker):

```powershell
docker run --rm -v ${PWD}/FrontEnd:/app -w /app node:22-alpine sh -c "npm install && npx tsc --noEmit && npm test && npm run build"
```

---

## 3. Using the Web App & REST API

- **Web App / PWA (local Docker):** `http://127.0.0.1:8080/` (routes: `/`, `/settings`, `/calibrate`, `/debug`)
- **API Base URL (via Nginx):** `http://127.0.0.1:8080/api`
- **Default seeded login:** `demo@example.com` / password `curtain` (MD5: `2805ba35a46fd703543fb61625cd9393`)

```powershell
# 1. Health check (no auth)
Invoke-RestMethod http://127.0.0.1:8080/health

# 2. Login -> Bearer token
$login = Invoke-RestMethod -Method Post http://127.0.0.1:8080/api/login `
  -ContentType "application/json" `
  -Body '{"username":"demo@example.com","password":"2805ba35a46fd703543fb61625cd9393"}'
$headers = @{ Authorization = "Bearer $($login.token)" }

# 3. Get current curtain status, saved settings & rolling 24h downlink budget
Invoke-RestMethod http://127.0.0.1:8080/api/status -Headers $headers

# 4. Move curtain (allowed in manual or automatic mode; 0 = fully open, 100 = fully closed)
Invoke-RestMethod -Method Post http://127.0.0.1:8080/api/position -Headers $headers `
  -ContentType "application/json" -Body '{"position":40}'

# 5. Switch mode ("manual" or "automatic")
Invoke-RestMethod -Method Put http://127.0.0.1:8080/api/mode -Headers $headers `
  -ContentType "application/json" -Body '{"mode":"automatic"}'

# 6. Update automatic settings (all 6 fields required; 0/1 strict integers)
Invoke-RestMethod -Method Put http://127.0.0.1:8080/api/auto -Headers $headers `
  -ContentType "application/json" `
  -Body '{"autoOpen":0,"autoOpenTime":"07:30","autoClose":1,"autoCloseTime":"21:00","maintainLight":1,"targetLightLevel":50}'

# 7. Update outdoor sun thresholds (outsideThresholdClose < outsideThresholdOpen)
Invoke-RestMethod -Method Put http://127.0.0.1:8080/api/settings -Headers $headers `
  -ContentType "application/json" -Body '{"outsideThresholdOpen":80,"outsideThresholdClose":25}'

# 8. Fetch optional FPort 2 outdoor light telemetry (hours: 1..168)
Invoke-RestMethod "http://127.0.0.1:8080/api/telemetry?hours=24" -Headers $headers

# 9. Force a 1-downlink state sync without toggling mode (useful on a fresh DB)
Invoke-RestMethod -Method Post http://127.0.0.1:8080/api/sync -Headers $headers

# 10. Inspect live device state, bitfields, command queue, and uplink wire log
Invoke-RestMethod "http://127.0.0.1:8080/api/debug?limit=20" -Headers $headers
```

> **Live TTN fresh-DB tip:** On a brand-new database, `calibrated` starts `false` until the first `FPort 1` uplink arrives. If your curtain is already calibrated in EEPROM, call `POST /api/sync` (or set `SYNC_ON_STARTUP=true` in `.env` so the backend sends a 1-downlink `set_mode` automatically when `last_seen_at IS NULL`).

---

## 4. Frontend (React Web, PWA, Capacitor Mobile) & Local USB Harness

- **React Web, PWA & Mobile App ([`FrontEnd/`](FrontEnd/)):** Implements [`assets/iot_curtain_motor_frontend_specification.md`](assets/iot_curtain_motor_frontend_specification.md) using React 19, TypeScript, Vite 6, TanStack Query, `vite-plugin-pwa`, and Capacitor (`FrontEnd/capacitor.config.ts`). Built automatically into the `nginx` container by [`FrontEnd/Dockerfile`](FrontEnd/Dockerfile).
  - **Local frontend dev:** In [`FrontEnd/`](FrontEnd/), run `npm install`, `npm run dev` (proxies `/api` and `/health` to `http://127.0.0.1:8000`), `npm test`, and `npm run build`.
  - **Native mobile (Capacitor):** Set `VITE_API_BASE_URL=https://<your-domain>/api` in `.env` and run [`.\deploy\android\build-apk.ps1`](deploy/android/build-apk.ps1) (Dockerized JDK 21 + Android SDK 35 APK build), or follow [`deploy/android/README.md`](deploy/android/README.md) for PWA install instructions and manual `npx cap sync`.
- **Calibration from the app (protocol v4.1):** Settings → Blind → Calibrate, or the banner on Home while the blind is uncalibrated. The app sends `[id] 05 01` (`POST /api/calibrate`) and then follows the steps on the blind's buttons: Down…Stop = bottom, Up…Stop = top. `/api/status` has `calibrating` and `calibrationStep` (`sending`, `bottom`, `top`).
- **USB/TTN switch:** Debug page (`/debug`) → Connection (`PUT /api/link`, `/api/status` has `link` and `usbBridgeOnline`). USB = the board on a PC's USB port via [`usb_bridge/mqtt_usb_bridge.py`](usb_bridge/README.md), same FPort 1 bytes, no TTN downlink budget used. TTN = LoRaWAN, Class C. The USB link is opt-in on the server (`COMPOSE_PROFILES=usb-debug`, `USB_MQTT_HOST=mosquitto`).
- **Firmware:** [`firmware/smart_curtain/`](firmware/smart_curtain/smart_curtain.ino) is v4.1f (protocol v4.1 + radio watchdog + idle sleep + 5 s decisions on the USB link; buttons Up D5 / Down D3 / Stop D4). The default build is the demo (Class C + idle sleep); `-DCLASS_A_BUILD=1` builds the real product (Class A + deep sleep), see [`docs/FIRMWARE.md`](docs/FIRMWARE.md). Copy `Credentials.example.h` to `Credentials.h` with the OTAA keys (private, gitignored). Serial test lines over USB: `BTN U|D|S`, `TICK`, `CAL`, `STATE`, `LINK U|L`.

---

## 5. GCP Production Deployment (HTTPS)

See [`deploy/gcp/README.md`](deploy/gcp/README.md) for both the scripted Windows PowerShell workflow (`deploy/gcp/scripts/01..07`) and manual VM setup ([`deploy/gcp/docker-compose.prod.yml`](deploy/gcp/docker-compose.prod.yml), [`deploy/gcp/init-letsencrypt.sh`](deploy/gcp/init-letsencrypt.sh), `systemd`). Ensure `POSTGRES_PASSWORD`, `DOMAIN`, and `CERTBOT_EMAIL` are set in `.env` before deploying. The USB link needs nothing extra (optional: `USB_MQTT_PASSWORD` to require a login).
