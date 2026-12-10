# Backend & USB Bridge Reference (`backend/` & `usb_bridge/`)

Documents every module, class, database table, and function in the **FastAPI** backend and **USB serial bridge**.

---

## 1. Module Architecture & Data Flow

```text
HTTP REST (/api/*) ──▶ main.py ──▶ DeviceManager (device_manager.py)
                                        │ enqueue / 30 ms coalesce / dispatch_once
                                        ▼
                                   db.py (PostgreSQL via asyncpg + plan_sync)
                                        │
LoRaTransport (transport.py) ◀──────────┘ Enqueue/Emit via ProtocolCodec (protocol.py)
  ├─ TTNMqttTransport  ──▶ TTN v3 MQTTS (port 8883 outbound TLS)
  ├─ DualTransport     ──▶ Internal Mosquitto (usb-debug) ◀─ WSS /mqtt ─ mqtt_usb_bridge.py
  └─ MockTransport     ──▶ In-memory LoRaWAN simulator (offline tests)
```

---

## 2. Configuration (`backend/config.py`)

| Symbol | Role |
| :--- | :--- |
| `Settings` (L21) | Frozen dataclass holding TTN/MQTT credentials, PostgreSQL DSN, FastAPI bind (`app_host`, `app_port`, `app_root_path`), transport/protocol versions, poll intervals, timezone, auth/seed config, and optional `usb_mqtt_*` / `link_*` settings. |
| `_get_str`, `_get_int`, `_get_float`, `_get_bool` (L59–95) | Typed environment variable parsers with explicit range/format validation (`ValueError` on invalid input). |
| `load_settings(env)` (L98) | Loads and validates `.env` / `os.environ`. Resolves `protocol.json` (`v4`) or `protocol.v3.json` (`v3`), URL-encodes `POSTGRES_PASSWORD` safely into `DATABASE_URL`, and hashes plaintext `DEMO_USER_PASSWORD` to lowercase MD5 (overriding `DEMO_USER_PASSWORD_MD5`). |

---

## 3. Domain & REST Schemas (`backend/models.py`)

| Symbol | Role |
| :--- | :--- |
| `CommandKind` (L20) | Enum: `set_position`, `set_mode`, `set_auto_settings`, `set_schedule`, `calibrate`. |
| `CommandStatus` (L30) | Lifecycle enum: `QUEUED`, `IN_FLIGHT`, `CONFIRMED`, `REJECTED`, `NOT_DELIVERED`, `SUPERSEDED`. |
| `DecodedStateUplink`, `DecodedLightTelemetry`, `EncodedDownlink`, `DecodedDownlink` (L42–89) | Frozen dataclasses exchanged between `ProtocolCodec`, `DeviceManager`, and transports. |
| `LoginRequest`, `PositionRequest`, `ModeRequest`, `AutoRequest`, `LinkRequest`, `SettingsRequest` (L91–153) | Strict Pydantic v2 request models (`extra="forbid"`): enforces `position` `0..100`, `0/1` strict integers, `"HH:MM"` 24h times, and `outsideThresholdClose < outsideThresholdOpen`. |
| `HealthResponse`, `OkResponse`, `LoginResponse`, `StatusResponse`, `DebugResponse`, `TelemetryResponse` (L155–325) | Typed JSON response schemas (including `calibrating`, `calibrationStep`, optional `link`/`usbBridgeOnline`, `decodedFlags`, `wirePayloadHex`, and rolling 24h downlink budget). |

---

## 4. Declarative Binary Codec (`backend/protocol.py`)

Zero DB/MQTT/FastAPI dependencies; driven entirely by [`backend/protocol.json`](../backend/protocol.json) (or `protocol.v3.json`).

| Symbol | Role |
| :--- | :--- |
| `CmdIdSpec`, `HandshakeSpec`, `StateUplinkSpec`, `CommandSpec`, `DownlinksSpec`, `TelemetryUplinkSpec`, `ProtocolSpec` (L36–105) | Validated dataclasses compiled from `protocol.json`. |
| `_require_strict_int`, `_compile_struct`, `_validate_struct_field_count` (L108–133) | Startup validators requiring explicit endianness (`>`, `<`, `!`, `=`) and exact struct field counts. |
| `load_protocol_spec(path)` (L136) | Reads JSON spec and compiles `struct.Struct` objects; supports optional v4.1 commands (`_OPTIONAL_COMMANDS = {CommandKind.CALIBRATE}`). |
| `ProtocolCodec.from_file(path)` / `with_handshake_timeout(timeout_sec)` (L300–308) | Constructs codec and optionally overrides handshake timeout from env. |
| `ProtocolCodec.next_cmd_id(current)` (L310) | Increments command ID in `cmd_id.min..cmd_id.max` (`1..255`, never `0`). |
| `ProtocolCodec.decode_uplink(f_port, payload)` (L316) | Dispatches FPort 1 state uplinks (`_decode_state_uplink`, 4 bytes) and optional FPort 2 telemetry (`_decode_telemetry_uplink`). |
| `ProtocolCodec.encode_command(cmd_id, kind, args)` (L409) | Encodes semantic commands (`set_position`, `set_mode`, `set_auto_settings` with v4 bits `3–6` guard for v3 specs, `set_schedule`, `calibrate`) to `EncodedDownlink`. |
| `ProtocolCodec.decode_downlink(f_port, payload)` / `encode_state_uplink(state)` (L528–616) | Inverse wire helpers used by `MockTransport` and codec round-trip tests. |
| `ProtocolCodec.decode_flags_dict`, `describe_command`, `describe_state_uplink` (L618–672) | Human-readable descriptions and 8-bit flag maps exposed in `/debug`. |

---

## 5. PostgreSQL Persistence & Sync Planner (`backend/db.py`)

### Database Tables (`_SCHEMA_DDL`, `L201–314`)
1. `users` — accounts (`id`, `email`, `password_hash` SHA-256 over lowercase MD5).
2. `auth_tokens` — 168 h Bearer tokens (`token_hash` SHA-256).
3. `devices` — live reported state (`mode`, `position`, `device_flags`, `is_moving`, `is_calibrated`, `is_day`), desired intent (`desired_mode`, `target_position`, `sync_pending`), `last_confirmed_auto_settings` JSONB, and `next_cmd_id`.
4. `device_settings` — auto rules (`auto_open`, `auto_open_time`, `auto_close`, `auto_close_time`, `maintain_light`, `target_light_level`, `outside_threshold_open`, `outside_threshold_close`) and schedule deduplication dates.
5. `device_commands` — command lifecycle (`QUEUED`, `IN_FLIGHT`, `CONFIRMED`, `REJECTED`, `NOT_DELIVERED`, `SUPERSEDED`), guarded by partial unique index `uq_one_inflight_per_device` (`WHERE status = 'IN_FLIGHT'`).
6. `device_events` — chronological history of decoded uplinks + raw hex/FPort.
7. `light_telemetry` — optional FPort 2 light samples (unused in `v4.1`).
8. `downlink_transmissions` — server-side audit log of every LoRaWAN downlink sent (drives rolling 24 h budget).

### Pure Helpers & `Database` Methods

| Symbol | Role |
| :--- | :--- |
| `compute_day_hint(...)` / `compute_is_day(...)` (L47–84) | Derives clock-implied `day` (`True`/`False`/`None`) solely for time-driven open/close sides; returns `None` when sun-only so backend never overrides sensor decisions. |
| `is_settings_in_sync(dev, settings_row, codec)` (L107) | Checks whether `last_confirmed_auto_settings` and live uplink flags match `device_settings`. |
| `compute_sync_commands(dev, settings_row, day_hint, codec)` (L128) | Computes the minimal `v4` (or `v3` fallback) downlink list; short-circuits in `manual` mode (`SET_MODE` only if `reported_mode != "manual"`, `0` downlinks when already manual). |
| `DispatchAction` / `DatabaseConflictError` (L23, L182) | Returned payload instruction for transmission and HTTP 409 state error. |
| `Database.connect` / `close` / `init_schema` / `seed_defaults` (L348–419) | Lifecycle pool management, idempotent schema DDL, and user/device seeding. |
| `get_user_by_email`, `create_auth_token`, `get_user_id_by_token_hash` (L424–461) | Token creation and Bearer authentication lookup. |
| `get_device_and_settings_by_user`, `get_debug_snapshot`, `list_devices`, `get_telemetry` (L462–685) | Snapshot queries powering `/status`, `/debug`, `/telemetry`, and startup sync. |
| `enqueue_position`, `enqueue_calibrate`, `enqueue_mode`, `enqueue_sync`, `enqueue_startup_sync_for_unseen_devices` (L686–969) | Enqueues commands transactionally with `FOR UPDATE` locking, superseding stale queued commands and skipping no-op mode transitions. |
| `update_auto_settings`, `update_thresholds` (L970–1092) | Persists `device_settings` and marks `sync_pending = TRUE` only when values changed; returns whether dispatcher wakeup is needed. |
| `apply_state_uplink(...)` (L1093) | Reconciles incoming FPort 1 uplink: updates reported device state ("device wins on mode"), logs `device_events`, confirms matching `IN_FLIGHT` command (storing `last_confirmed_auto_settings` on Type 3 confirmation), or marks mismatching `IN_FLIGHT` rejected (`REJECTED` reason). |
| `prepare_dispatch_action(device_id, now_utc, now_local, codec)` (L1348) | Single-publisher state machine: handles active `IN_FLIGHT` timeout/retry (`25 s` × `2` attempts) or `NOT_DELIVERED` clear, runs `compute_sync_commands()` + `plan_sync` when `sync_pending`, promotes next `QUEUED` command, allocates `cmd_id`, and encodes bytes right at transmit time. |
| `record_downlink_transmission(...)` (L1558) | Inserts row in `downlink_transmissions` strictly after transport publish and returns rolling 24 h count. |
| `run_schedule_tick(now_local)` (L1595) | Emits `set_schedule` commands when local `"HH:MM"` matches `auto_open_time` or `auto_close_time` on automatic devices (at most once per date per side). |

---

## 6. Orchestrator (`backend/device_manager.py`)

| Symbol | Role |
| :--- | :--- |
| `ConflictError`, `UnauthorizedError`, `BadRequestError` (L44–55) | Mapped cleanly to HTTP 409, 401, and 400 JSON `{"error": ...}` responses. |
| `DeviceManager.start()` / `stop()` (L97–124) | Connects transport (`on_uplink = handle_uplink`), schedules optional startup sync, and runs `_dispatch_loop` & `_scheduler_loop` background tasks. |
| `login()`, `authenticate_token()` (L133–159) | Validates SHA-256(MD5) password hash and issues/verifies Bearer tokens. |
| `get_status()`, `get_debug()`, `get_telemetry()` (L160–497) | Assembles API payloads including `calibrationStep` derivation (`sending`/`bottom`/`top`), `link`/`usbBridgeOnline`, decoded flags, and rolling 24 h budget. |
| `calibrate()`, `set_link()`, `set_position()`, `set_mode()`, `sync_device()`, `set_auto()`, `set_settings()` (L212–277) | REST mutation handlers delegating to `db.py` and signalling `dispatch_event.set()` on state changes. |
| `handle_uplink(...)` (L498) | Persists incoming uplinks via `db.apply_state_uplink()`, wakes dispatcher on confirmation or startup drift. |
| `_dispatch_loop()` / `dispatch_once()` (L571–632) | Waits on `dispatch_event` with `30 ms` coalescing sleep (so simultaneous REST calls merge into 1 downlink), transmits via `transport.send_downlink()` or `clear_downlinks()`, and records rolling 24 h count (skipping budget count when `transport.link == "usb"`). |
| `_scheduler_loop()` / `scheduler_once()` (L633–648) | Polls every `SCHEDULER_POLL_SEC` (`10 s`) in `SCHEDULE_TIMEZONE` (`Europe/Copenhagen`). |

---

## 7. Transports & HTTP Entrypoint (`backend/transport.py` & `backend/main.py`)

### Transports (`backend/transport.py`)
- `LoRaTransport` (L26): Abstract interface (`is_connected`, `start`, `stop`, `send_downlink`, `clear_downlinks`).
- `TTNMqttTransport` (L53): `paho-mqtt` client publishing to `v3/<app>@<tenant>/devices/<dev_id>/down/replace` (`confirmed=False`, base64 `frm_payload`) and bridging MQTT callbacks onto the asyncio event loop via `asyncio.Queue`.
- `DualTransport` (L307): Opt-in USB/TTN switcher (`USB_MQTT_HOST` non-empty); subscribes to `curtain/bridge`, persists active link (`usb`/`ttn`) to `LINK_STATE_FILE` (`/data/link_state.json`), publishes retained link on `curtain/link`, and filters uplinks from the inactive link.
- `MockTransport` (L416): Simulates FPort 1 state uplinks, calibration steps, and `v4` downlinks in memory for offline development and tests.

### FastAPI Endpoints (`backend/main.py`, `create_app`, L61–312)
- Unauthenticated: `GET /health` (`HealthResponse`), `POST /login` (`LoginResponse`), Swagger `GET /docs` (`/api/docs` via `APP_ROOT_PATH=/api`).
- Authenticated (`Authorization: Bearer <token>` via `require_user`):
  `GET /status`, `POST /position`, `PUT /mode`, `POST /sync`, `PUT /auto`, `POST /calibrate`, `PUT /link`, `PUT /settings`, `GET /debug?limit=20`, `GET /telemetry?hours=24`.

---

## 8. USB Serial Bench Bridge (`usb_bridge/mqtt_usb_bridge.py`)

| Function | Lines | Role & Behavior |
| :--- | :--- | :--- |
| `read_env(path)` | L43–53 | Minimal `.env` reader requiring zero external packages beyond `pyserial` and `paho-mqtt`. |
| `parse_server(url)` | L56–64 | Parses `mqtt://`, `mqtts://`, `ws://`, and `wss://` broker URLs (defaulting port and `/mqtt` path). |
| `pin_host(host)` | L70–103 | DNS-over-HTTPS fallback (`dns.google` / `cloudflare-dns.com`) when a restrictive local DNS server returns `NXDOMAIN`; overrides `socket.getaddrinfo` only within the bridge process while preserving TLS hostname verification. |
| `find_port(preferred)` | L106–112 | Returns explicit `--port` or auto-detects the first Silicon Labs `CP210x` USB-UART adapter. |
| `main()` | L115–281 | Connects to MQTT/WSS broker with `curtain/bridge` Last Will (`offline`), opens COM port at `9600` baud, forwards `LINK U`/`LINK L` EEPROM switches, translates `UL <hex>` serial lines into TTN-shaped JSON uplinks, forwards `down/replace` payloads as `DL <hex>` lines, and auto-reconnects if USB unplugs. |
