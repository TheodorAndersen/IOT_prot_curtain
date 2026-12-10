# Libraries, Runtimes & Container Images Reference

Complete inventory of external libraries, SDKs, runtimes, and container images used across the project.

---

## 1. Embedded Firmware ([`firmware/smart_curtain/smart_curtain.ino`](../firmware/smart_curtain/smart_curtain.ino#L30-L34))

All firmware dependencies come from the **Arduino AVR Boards** core toolchain (AVR-GCC + `avr-libc`); zero external third-party libraries are required.

| Library / Component | Version / Target | License | Role in Project | Source / Reference |
| :--- | :--- | :--- | :--- | :--- |
| **Arduino AVR Core** | Arduino Pro Mini 3.3 V / 8 MHz | LGPL-2.1 | GPIO, `millis()`, `micros()`, `analogRead()`, `Serial` UART (`9600` baud) | <https://github.com/arduino/ArduinoCore-avr> |
| **`EEPROM.h`** | AVR Core built-in | LGPL-2.1 | Non-volatile persistence of [`Saved`](../firmware/smart_curtain/smart_curtain.ino#L71-L75) config, calibration (`travel`, `pos`), `lastId`, and `link` (`EEPROM.get`/`EEPROM.put`) | <https://docs.arduino.cc/learn/built-in-libraries/eeprom/> |
| **`SoftwareSerial.h`** | AVR Core built-in | LGPL-2.1 | Emulated `9600`-baud UART on pins `D10`/`D11` for RN2483 LoRaWAN module | <https://docs.arduino.cc/learn/built-in-libraries/software-serial/> |
| **`avr/power.h`** (`avr-libc`) | AVR-GCC toolchain | BSD-3-Clause | Disables unused clocks (`SPI`, `TWI`, `Timer1`, `Timer2`, `ADC` between reads) | <https://www.nongnu.org/avr-libc/user-manual/group__avr__power.html> |
| **`avr/sleep.h`** (`avr-libc`) | AVR-GCC toolchain | BSD-3-Clause | `SLEEP_MODE_IDLE` CPU sleep while motor & radio TX are idle (Timer0/UART interrupts remain active); `SLEEP_MODE_PWR_DOWN` deep sleep with the brown-out detector off in the real-product build (`CLASS_A_BUILD`) | <https://www.nongnu.org/avr-libc/user-manual/group__avr__sleep.html> |
| **`avr/wdt.h`** (`avr-libc`) | AVR-GCC toolchain | BSD-3-Clause | Watchdog off at boot; in the real-product build the watchdog interrupt (no reset) wakes the CPU from deep sleep every 8 s | <https://www.nongnu.org/avr-libc/user-manual/group__avr__watchdog.html> |
| **Microchip RN2483 Firmware** | `v1.0.5` | Proprietary (Microchip) | EU868 LoRaWAN 1.0.x Class A/C MAC + PHY (`mac`/`sys` AT command interface) | <https://www.microchip.com/en-us/product/RN2483> |

---

## 2. Backend & Test Suite ([`backend/requirements.txt`](../backend/requirements.txt))

| Package | Constraint | License | Role in Project | Source / Reference |
| :--- | :--- | :--- | :--- | :--- |
| **`fastapi`** | `>=0.115,<1.0` | MIT | ASGI web framework, dependency injection, REST routing, OpenAPI/Swagger (`/api/docs`) | <https://fastapi.tiangolo.com/> |
| **`uvicorn`** | `>=0.32,<1.0` | BSD-3-Clause | ASGI HTTP server running FastAPI in development and production containers | <https://www.uvicorn.org/> |
| **`pydantic`** | `>=2.14,<3.0` | MIT | Strict request validation (`ConfigDict(extra="forbid")`, `StrictInt`, `StrictBool`) and typed response schemas | <https://docs.pydantic.dev/> |
| **`asyncpg`** | `>=0.32,<1.0` | Apache-2.0 | High-performance async PostgreSQL connection pool and parameterized SQL execution | <https://magicstack.github.io/asyncpg/> |
| **`paho-mqtt`** | `>=2.1,<3.0` | EPL-2.0 / EDL-1.0 | MQTT v3.1.1 / MQTTS (`CallbackAPIVersion.VERSION2`) client for TTN v3 and internal `DualTransport` | <https://eclipse.dev/paho/files/paho.mqtt.python/html/> |
| **`python-dotenv`** | `>=1.0,<2.0` | BSD-3-Clause | Loads local `.env` configuration into environment at backend startup | <https://github.com/theskumar/python-dotenv> |
| **`tzdata`** | `>=2024.1` | Apache-2.0 | IANA timezone database required by Python `zoneinfo.ZoneInfo("Europe/Copenhagen")` | <https://pypi.org/project/tzdata/> |
| **`pytest`** | `>=8.3,<9.0` | MIT | Unit, integration, and Docker E2E test runner (`-m "not docker"` / `-m docker`) | <https://docs.pytest.org/> |
| **`pytest-asyncio`** | `>=0.24,<1.0` | Apache-2.0 | Async test execution support for `FastAPI`, `asyncpg`, and `DeviceManager` | <https://pytest-asyncio.readthedocs.io/> |
| **`httpx`** | `>=0.27,<1.0` | BSD-3-Clause | `ASGITransport` in-process HTTP client and live Nginx HTTP client in E2E tests | <https://www.python-httpx.org/> |

Key **Python 3.12+/3.15 Standard Library** modules used: `asyncio`, `base64`, `dataclasses`, `datetime`, `enum`, `hashlib`, `json`, `logging`, `os`, `pathlib`, `ssl`, `struct`, `urllib.parse`, `uuid`, and `zoneinfo`.

---

## 3. USB Serial Bridge ([`usb_bridge/requirements.txt`](../usb_bridge/requirements.txt))

| Package | Constraint | License | Role in Project | Source / Reference |
| :--- | :--- | :--- | :--- | :--- |
| **`pyserial`** | `>=3.5` | BSD-3-Clause | Auto-detects CP210x COM port and exchanges `DL`/`UL` serial lines with Arduino Pro Mini | <https://pyserial.readthedocs.io/> |
| **`paho-mqtt`** | `>=2.1` | EPL-2.0 / EDL-1.0 | Connects over MQTT/TCP or MQTT-over-WSS (`wss://<domain>/mqtt`) with `will_set` presence | <https://eclipse.dev/paho/files/paho.mqtt.python/html/> |

Python stdlib `urllib.request`, `socket`, and `ipaddress` provide the DNS-over-HTTPS fallback (`dns.google`, `cloudflare-dns.com`) in [`pin_host()`](../usb_bridge/mqtt_usb_bridge.py#L70-L103).

---

## 4. Frontend Web, PWA & Android ([`FrontEnd/package.json`](../FrontEnd/package.json))

### Production Dependencies

| Package | Constraint | License | Role in Project | Source / Reference |
| :--- | :--- | :--- | :--- | :--- |
| **`react`** / **`react-dom`** | `^19.0.0` | MIT | Declarative UI rendering and DOM mounting (`StrictMode`) | <https://react.dev/> |
| **`react-router-dom`** | `^7.5.0` | MIT | Client-side routing (`/login`, `/`, `/settings`, `/calibrate`, `/debug`) and auth guards | <https://reactrouter.com/> |
| **`@tanstack/react-query`** | `^5.66.0` | MIT | Server-state caching, adaptive status/debug polling, and mutation invalidation | <https://tanstack.com/query/latest> |
| **`@phosphor-icons/react`** | `^2.1.7` | MIT | Accessible UI icon set across controls, status badges, and navigation | <https://phosphoricons.com/> |
| **`@capacitor/core`** | `^7.2.0` | MIT | Cross-platform native WebView bridge runtime and platform detection | <https://capacitorjs.com/> |
| **`@capacitor/android`** | `^7.2.0` | MIT | Android native project runtime (API 35 / Edge-to-Edge margin handling) | <https://capacitorjs.com/docs/android> |
| **`@capacitor/haptics`** | `^7.0.1` | MIT | Native tactile haptic impact feedback on drags and actions | <https://capacitorjs.com/docs/apis/haptics> |
| **`@capacitor/network`** | `^7.0.1` | MIT | Native network connectivity monitoring for offline banner | <https://capacitorjs.com/docs/apis/network> |
| **`@capacitor/preferences`** | `^7.0.1` | MIT | Native Android SharedPreferences persistence mirrored into [`storage`](../FrontEnd/src/utils/storage.ts#L6-L54) | <https://capacitorjs.com/docs/apis/preferences> |

### Build, Assets & Frontend Test Dependencies

| Package | Constraint | License | Role in Project | Source / Reference |
| :--- | :--- | :--- | :--- | :--- |
| **`typescript`** | `^5.7.3` | Apache-2.0 | Strict static type checking (`tsc --noEmit`) | <https://www.typescriptlang.org/> |
| **`@types/react`**, **`@types/react-dom`** | `^19.0.10`, `^19.0.4` | MIT | TypeScript type definitions for React 19 DOM and JSX APIs | <https://github.com/DefinitelyTyped/DefinitelyTyped> |
| **`vite`** / **`@vitejs/plugin-react`** | `^6.1.0` / `^4.3.4` | MIT | Fast ESM dev server (`/api` proxy) and production bundle builder | <https://vite.dev/> |
| **`vite-plugin-pwa`** | `^0.21.1` | MIT | Generates `manifest.webmanifest` + Workbox `sw.js` (`NetworkOnly` for `/api/*`; disabled in Capacitor APK builds) | <https://vite-pwa-org.netlify.app/> |
| **`@capacitor/cli`** | `^7.2.0` | MIT | Scaffolds/syncs native Android project (`cap add` / `cap sync`) | <https://capacitorjs.com/docs/cli> |
| **`@capacitor/assets`** | Installed in Docker build | MIT | Generates Android adaptive launcher icons and splash screens from PNG sources | <https://github.com/ionic-team/capacitor-assets> |
| **`vitest`** | `^3.0.7` | MIT | Frontend unit and component test runner | <https://vitest.dev/> |
| **`@testing-library/react`**, **`jest-dom`**, **`user-event`**, **`jsdom`** | `^16.2`, `^6.6`, `^14.6`, `^26.0` | MIT | DOM simulation and accessibility-first component testing | <https://testing-library.com/> |

---

## 5. Container Images & Build Toolchains ([`docker-compose.yml`](../docker-compose.yml) & Dockerfiles)

| Image / Tool | Tag / Version | Role in Stack | Source / Reference |
| :--- | :--- | :--- | :--- |
| **`postgres`** | `19-alpine` | Relational DB (`scram-sha-256`, `db_internal` isolated bridge, zero host ports) | <https://hub.docker.com/_/postgres> |
| **`python`** | `3.15-slim` | FastAPI backend runtime image ([`backend/Dockerfile`](../backend/Dockerfile), non-root `appuser`) | <https://hub.docker.com/_/python> |
| **`node`** | `22-alpine` | Multi-stage React/Vite frontend builder ([`FrontEnd/Dockerfile`](../FrontEnd/Dockerfile)) | <https://hub.docker.com/_/node> |
| **`nginx`** | `1.31.9-alpine` | Serves static SPA/PWA + reverse-proxies `/api/*`, `/health`, `/mqtt` with TLS 1.2/1.3 (pinned to mitigate CVE-2026-123634) | <https://hub.docker.com/_/nginx> |
| **`certbot/certbot`** | `latest` | Automated Let's Encrypt HTTP-01 issuance and 12 h renewal ([`deploy/gcp/`](../deploy/gcp/)) | <https://hub.docker.com/r/certbot/certbot> |
| **`eclipse-mosquitto`** | `2` | Opt-in MQTT/WebSocket broker (`usb-debug` profile) with ACL restriction to `v3/#` and `curtain/#` | <https://hub.docker.com/_/eclipse-mosquitto> |
| **`eclipse-temurin`** + **Android SDK** | `21-jdk-jammy` + API `35` (`build-tools;35.0.0`) | Reproducible Gradle APK builder in [`FrontEnd/Dockerfile.android`](../FrontEnd/Dockerfile.android) | <https://adoptium.net/> & <https://developer.android.com/studio> |
