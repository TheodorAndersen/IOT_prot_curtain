# Backend & USB Bridge Reference (`backend/` & `usb_bridge/`)

Documents every module, class, database table, and function in the **FastAPI** backend and **USB serial bridge**, implementing [`assets/iot_curtain_motor_backend_specification.md`](../assets/iot_curtain_motor_backend_specification.md) and [`assets/PROTOCOL_FINAL.md`](../assets/PROTOCOL_FINAL.md).

---

## 1. Module Architecture & Data Flow

```text
HTTP REST (/api/*) ──▶ main.py ──▶ DeviceManager (device_manager.py)
                                        │ enqueue / 30 ms coalesce / dispatch_once
                                        ▼
                                   db.py (PostgreSQL via asyncpg + plan_sync)
                                        │                        ▲
LoRaTransport (transport.py) ◀──────────┴── ProtocolCodec (protocol.py) ◀── protocol.json / protocol.v3.json
  ├─ TTNMqttTransport  ──▶ TTN v3 MQTTS (port 8883 outbound TLS)
  ├─ DualTransport     ──▶ Internal Mosquitto (usb-debug) ◀─ WSS /mqtt ─ mqtt_usb_bridge.py
  └─ MockTransport     ──▶ In-memory LoRaWAN simulator (offline tests)
```

---

## 2. Configuration ([`backend/config.py`](../backend/config.py))

| Symbol | Role |
| :--- | :--- |
| [`Settings`](../backend/config.py#L21-L56) | Frozen dataclass holding TTN/MQTT credentials, PostgreSQL DSN, FastAPI bind (`app_host`, `app_port`, `app_root_path`), transport/protocol versions, poll intervals, timezone, auth/seed config, and optional `usb_mqtt_*` / `link_*` settings. |
| [`_get_str`](../backend/config.py#L59-L63), [`_get_int`](../backend/config.py#L66-L73), [`_get_float`](../backend/config.py#L76-L83), [`_get_bool`](../backend/config.py#L86-L95) | Typed environment variable parsers with explicit range/format validation (`ValueError` on invalid input). |
| [`load_settings(env)`](../backend/config.py#L98-L271) | Loads and validates `.env` / `os.environ`. Resolves [`protocol.json`](../backend/protocol.json) (`v4`) or [`protocol.v3.json`](../backend/protocol.v3.json) (`v3`), URL-encodes `POSTGRES_PASSWORD` safely into `DATABASE_URL`, and hashes plaintext `DEMO_USER_PASSWORD` to lowercase MD5 (overriding `DEMO_USER_PASSWORD_MD5`). |

---

## 3. Domain & REST Schemas ([`backend/models.py`](../backend/models.py))

| Symbol | Role |
| :--- | :--- |
| [`CommandKind`](../backend/models.py#L20-L27) | Enum: `set_position`, `set_mode`, `set_auto_settings`, `set_schedule`, `calibrate`. |
| [`CommandStatus`](../backend/models.py#L30-L38) | Lifecycle enum: `QUEUED`, `IN_FLIGHT`, `CONFIRMED`, `REJECTED`, `NOT_DELIVERED`, `SUPERSEDED`. |
| [`DecodedStateUplink`](../backend/models.py#L42-L56), [`DecodedLightTelemetry`](../backend/models.py#L60-L65), [`EncodedDownlink`](../backend/models.py#L69-L74), [`DecodedDownlink`](../backend/models.py#L78-L83) | Frozen dataclasses exchanged between `ProtocolCodec`, `DeviceManager`, and transports. |
| [`LoginRequest`](../backend/models.py#L91-L103), [`PositionRequest`](../backend/models.py#L106-L109), [`ModeRequest`](../backend/models.py#L112-L115), [`AutoRequest`](../backend/models.py#L118-L126), [`LinkRequest`](../backend/models.py#L129-L132), [`SettingsRequest`](../backend/models.py#L135-L147) | Strict Pydantic v2 request models (`extra="forbid"`): enforces `position` `0..100`, `0/1` strict integers, `"HH:MM"` 24h times, and `outsideThresholdClose < outsideThresholdOpen`. |
| [`HealthResponse`](../backend/models.py#L155-L158), [`OkResponse`](../backend/models.py#L161-L162), [`LoginResponse`](../backend/models.py#L165-L166), [`StatusResponse`](../backend/models.py#L169-L193), [`DebugResponse`](../backend/models.py#L303-L312), [`TelemetryResponse`](../backend/models.py#L320-L325) | Typed JSON response schemas (including `calibrating`, `calibrationStep`, optional `link`/`usbBridgeOnline`, `decodedFlags`, `wirePayloadHex`, and rolling 24h downlink budget). |

---

## 4. Declarative Protocol & Binary Codec ([`backend/protocol.json`](../backend/protocol.json) & [`backend/protocol.py`](../backend/protocol.py))

Zero DB/MQTT/FastAPI dependencies; wire framing is driven declaratively by [`backend/protocol.json`](../backend/protocol.json) (default `v4` / `v4.1`) or [`backend/protocol.v3.json`](../backend/protocol.v3.json) (`v3`).

### How the Protocol Declaration Is Handled

1. **Startup selection:** [`load_settings()`](../backend/config.py#L98-L271) ([L153–163](../backend/config.py#L153-L163)) resolves [`backend/protocol.json`](../backend/protocol.json) when `PROTOCOL_VERSION=v4` (default) or [`backend/protocol.v3.json`](../backend/protocol.v3.json) when `PROTOCOL_VERSION=v3`, with an optional `PROTOCOL_CONFIG_PATH` override.
2. **Fail-fast compilation:** [`create_app()`](../backend/main.py#L61-L309) ([L71–73](../backend/main.py#L71-L73)) constructs [`ProtocolCodec.from_file()`](../backend/protocol.py#L300-L301), which runs [`load_protocol_spec()`](../backend/protocol.py#L136-L290) to check explicit `struct` endianness, field counts, distinct FPorts, and `0..7` bit positions, compiling `struct.Struct` objects once into a frozen [`ProtocolSpec`](../backend/protocol.py#L97-L105). Optional commands (such as `calibrate`) are gated via `_OPTIONAL_COMMANDS`, and `HANDSHAKE_TIMEOUT_SEC` can override `handshake.timeout_sec` via [`with_handshake_timeout()`](../backend/protocol.py#L303-L308).
3. **Schema sections in [`backend/protocol.json`](../backend/protocol.json):**

| Section | Lines | Declared Contract |
| :--- | :--- | :--- |
| `version`, `confirmed_downlinks`, `features` | [L2–7](../backend/protocol.json#L2-L7) | Protocol tag, unconfirmed downlinks flag, and feature switches (`consolidated_config_downlink`, `calibration_command`; in [`protocol.v3.json`](../backend/protocol.v3.json#L2-L6), consolidation is `false` and `calibrate` is omitted). |
| `cmd_id`, `handshake` | [L8–16](../backend/protocol.json#L8-L16) | Wrapping sequence bounds (`1..255`), retry timer (`25 s`), max attempts (`2`), and daily downlink warning threshold (`10`). |
| `state_uplink` | [L17–42](../backend/protocol.json#L17-L42) | FPort `1`, `>BBBB` wire layout (`last_cmd_id`, `reason`, `flags`, `position`), `uncalibrated_position: 255`, `reasons` `0..7`, and 8-bit `flag_bits` (including v4.1 bit `7` `is_calibrating`). |
| `downlinks` | [L43–84](../backend/protocol.json#L43-L84) | FPort `1` commands (`set_position`, `set_mode`, `set_auto_settings`, `set_schedule`, `calibrate`) with per-opcode `struct_format`, enum tables, and Type 3 `cfg_bits` (`0..6`). |
| `telemetry_uplink` | [L85–96](../backend/protocol.json#L85-L96) | Optional FPort `2` batch light telemetry (`>BB12H`, `enabled: false` in `v4.1`). |

4. **Runtime consumers:** [`compute_sync_commands()`](../backend/db.py#L128-L178) reads `consolidated_config_downlink` to emit a single consolidated Type 3 downlink (`v4`) or sequential commands (`v3`); [`prepare_dispatch_action()`](../backend/db.py#L1348-L1556) encodes bytes right before transmit; [`MockTransport`](../backend/transport.py#L416-L587) uses the same `ProtocolCodec` for offline simulation; and `/debug` and `/health` expose `version`, decoded flags, and command summaries straight from `ProtocolSpec`.

### Why This Modular Architecture Sped Up Development

- **Parallel work across layers:** FastAPI routes (`main.py`), Pydantic schemas (`models.py`), PostgreSQL intent tables (`db.py`), and the React frontend operate strictly on semantic domain fields (`position`, `mode`, `autoOpen`, `calibrate`), decoupling API and UI progress from ongoing byte-layout tuning.
- **Low-friction protocol evolution (`v3` → `v4` → `v4.1`):** Adding consolidated Type 3 mode/day bits (`3–6`) and remote calibration (`opcode 5`, bit `7` `is_calibrating`) required editing [`protocol.json`](../backend/protocol.json) and localized codec/planner logic rather than rewriting HTTP endpoints, database queues, or MQTT transport code — while [`protocol.v3.json`](../backend/protocol.v3.json) remained testable side by side.
- **Fast hardware-free testing:** Because [`protocol.py`](../backend/protocol.py) has zero DB/MQTT/FastAPI dependencies and [`MockTransport`](../backend/transport.py#L416-L587) shares the same `ProtocolCodec`, codec round-trip tests ([`test_protocol.py`](../backend/tests/test_protocol.py)) and end-to-end API/sync tests run in milliseconds without burning TTN downlink quota or waiting on physical radio hardware.
- **Single source of truth & fail-fast safety:** Startup validation catches malformed bitmasks or struct mismatches immediately, and `/debug` flag decoding and wire descriptions stay automatically synchronized with the active wire specification.

### Codec Functions & Classes (`backend/protocol.py`)

| Symbol | Role |
| :--- | :--- |
| [`CmdIdSpec`](../backend/protocol.py#L36-L38), [`HandshakeSpec`](../backend/protocol.py#L42-L45), [`StateUplinkSpec`](../backend/protocol.py#L49-L57), [`CommandSpec`](../backend/protocol.py#L61-L71), [`DownlinksSpec`](../backend/protocol.py#L75-L78), [`TelemetryUplinkSpec`](../backend/protocol.py#L82-L93), [`ProtocolSpec`](../backend/protocol.py#L97-L105) | Validated dataclasses compiled from `protocol.json`. |
| [`_require_strict_int`](../backend/protocol.py#L108-L113), [`_compile_struct`](../backend/protocol.py#L116-L124), [`_validate_struct_field_count`](../backend/protocol.py#L127-L133) | Startup validators requiring explicit endianness (`>`, `<`, `!`, `=`) and exact struct field counts. |
| [`load_protocol_spec(path)`](../backend/protocol.py#L136-L290) | Reads JSON spec and compiles `struct.Struct` objects; supports optional v4.1 commands (`_OPTIONAL_COMMANDS = {CommandKind.CALIBRATE}`). |
| [`ProtocolCodec`](../backend/protocol.py#L293-L681) (`from_file` [L300–301](../backend/protocol.py#L300-L301) / `with_handshake_timeout` [L303–308](../backend/protocol.py#L303-L308)) | Constructs codec and optionally overrides handshake timeout from env. |
| [`next_cmd_id(current)`](../backend/protocol.py#L310-L314) | Increments command ID in `cmd_id.min..cmd_id.max` (`1..255`, never `0`). |
| [`decode_uplink(f_port, payload)`](../backend/protocol.py#L316-L331) | Dispatches FPort 1 state uplinks ([`_decode_state_uplink`](../backend/protocol.py#L333-L372), 4 bytes) and optional FPort 2 telemetry ([`_decode_telemetry_uplink`](../backend/protocol.py#L374-L407)). |
| [`encode_command(cmd_id, kind, args)`](../backend/protocol.py#L409-L526) | Encodes semantic commands (`set_position`, `set_mode`, `set_auto_settings` with v4 bits `3–6` guard for v3 specs, `set_schedule`, `calibrate`) to `EncodedDownlink`. |
| [`decode_downlink(f_port, payload)`](../backend/protocol.py#L528-L577) / [`encode_state_uplink(state)`](../backend/protocol.py#L579-L616) | Inverse wire helpers used by `MockTransport` and codec round-trip tests. |
| [`decode_flags_dict`](../backend/protocol.py#L618-L630), [`describe_command`](../backend/protocol.py#L632-L663), [`describe_state_uplink`](../backend/protocol.py#L665-L681) | Human-readable descriptions and 8-bit flag maps exposed in `/debug`. |

---

## 5. PostgreSQL Persistence & Sync Planner ([`backend/db.py`](../backend/db.py))

### Database Tables ([`_SCHEMA_DDL`](../backend/db.py#L193-L314))
1. [`users`](../backend/db.py#L194-L199) — accounts (`id`, `email`, `password_hash` SHA-256 over lowercase MD5).
2. [`auth_tokens`](../backend/db.py#L201-L206) — 168 h Bearer tokens (`token_hash` SHA-256).
3. [`devices`](../backend/db.py#L208-L229) — live reported state (`mode`, `position`, `device_flags`, `is_moving`, `is_calibrated`, `is_day`), desired intent (`desired_mode`, `target_position`, `sync_pending`), `last_confirmed_auto_settings` JSONB, and `next_cmd_id`.
4. [`device_settings`](../backend/db.py#L237-L251) — auto rules (`auto_open`, `auto_open_time`, `auto_close`, `auto_close_time`, `maintain_light`, `target_light_level`, `outside_threshold_open`, `outside_threshold_close`) and schedule deduplication dates.
5. [`device_commands`](../backend/db.py#L253-L266) — command lifecycle (`QUEUED`, `IN_FLIGHT`, `CONFIRMED`, `REJECTED`, `NOT_DELIVERED`, `SUPERSEDED`), guarded by partial unique index [`uq_one_inflight_per_device`](../backend/db.py#L268-L269) (`WHERE status = 'IN_FLIGHT'`).
6. [`device_events`](../backend/db.py#L274-L285) — chronological history of decoded uplinks + raw hex/FPort.
7. [`light_telemetry`](../backend/db.py#L290-L295) — optional FPort 2 light samples (unused in `v4.1`).
8. [`downlink_transmissions`](../backend/db.py#L303-L310) — server-side audit log of every LoRaWAN downlink sent (drives rolling 24 h budget).

### Pure Helpers & [`Database`](../backend/db.py#L335-L1669) Methods

| Symbol | Role |
| :--- | :--- |
| [`compute_day_hint(...)`](../backend/db.py#L47-L75) / [`compute_is_day(...)`](../backend/db.py#L78-L82) | Derives clock-implied `day` (`True`/`False`/`None`) solely for time-driven open/close sides; returns `None` when sun-only so backend never overrides sensor decisions. |
| [`is_settings_in_sync(...)`](../backend/db.py#L107-L125) | Checks whether `last_confirmed_auto_settings` and live uplink flags match `device_settings`. |
| [`compute_sync_commands(...)`](../backend/db.py#L128-L178) | Computes the minimal `v4` (or `v3` fallback) downlink list; short-circuits in `manual` mode (`SET_MODE` only if `reported_mode != "manual"`, `0` downlinks when already manual). |
| [`DatabaseConflictError`](../backend/db.py#L23-L28), [`DispatchAction`](../backend/db.py#L182-L190) | HTTP 409 state conflict exception and payload instruction returned for transmission. |
| [`connect`](../backend/db.py#L348-L355) / [`close`](../backend/db.py#L357-L360) / [`init_schema`](../backend/db.py#L362-L364) / [`seed_defaults`](../backend/db.py#L366-L418) | Lifecycle pool management, idempotent schema DDL, and user/device seeding. |
| [`get_user_by_email`](../backend/db.py#L424-L429), [`create_auth_token`](../backend/db.py#L431-L445), [`get_user_id_by_token_hash`](../backend/db.py#L447-L456) | Token creation and Bearer authentication lookup. |
| [`get_device_and_settings_by_user`](../backend/db.py#L462-L528), [`get_debug_snapshot`](../backend/db.py#L530-L653), [`list_devices`](../backend/db.py#L655-L657), [`get_telemetry`](../backend/db.py#L659-L680) | Snapshot queries powering `/status`, `/debug`, `/telemetry`, and startup sync. |
| [`enqueue_position`](../backend/db.py#L686-L749), [`enqueue_calibrate`](../backend/db.py#L751-L786), [`enqueue_mode`](../backend/db.py#L788-L866), [`enqueue_sync`](../backend/db.py#L868-L923), [`enqueue_startup_sync_for_unseen_devices`](../backend/db.py#L925-L968) | Enqueues commands transactionally with `FOR UPDATE` locking, superseding stale queued commands and skipping no-op mode transitions. |
| [`update_auto_settings`](../backend/db.py#L970-L1044), [`update_thresholds`](../backend/db.py#L1046-L1087) | Persists `device_settings` and marks `sync_pending = TRUE` only when values changed; returns whether dispatcher wakeup is needed. |
| [`apply_state_uplink(...)`](../backend/db.py#L1093-L1311) | Reconciles incoming FPort 1 uplink: updates reported device state ("device wins on mode"), logs `device_events`, confirms matching `IN_FLIGHT` command (storing `last_confirmed_auto_settings` on Type 3 confirmation), or marks mismatching `IN_FLIGHT` rejected (`REJECTED` reason). |
| [`prepare_dispatch_action(...)`](../backend/db.py#L1348-L1556) | Single-publisher state machine: handles active `IN_FLIGHT` timeout/retry (`25 s` × `2` attempts) or `NOT_DELIVERED` clear, runs `compute_sync_commands()` + `plan_sync` when `sync_pending`, promotes next `QUEUED` command, allocates `cmd_id`, and encodes bytes right at transmit time. |
| [`record_downlink_transmission(...)`](../backend/db.py#L1558-L1593) | Inserts row in `downlink_transmissions` strictly after transport publish and returns rolling 24 h count. |
| [`run_schedule_tick(now_local)`](../backend/db.py#L1595-L1669) | Emits `set_schedule` commands when local `"HH:MM"` matches `auto_open_time` or `auto_close_time` on automatic devices (at most once per date per side). |

---

## 6. Orchestrator ([`backend/device_manager.py`](../backend/device_manager.py))

| Symbol | Role |
| :--- | :--- |
| [`ConflictError`](../backend/device_manager.py#L44-L45), [`UnauthorizedError`](../backend/device_manager.py#L48-L49), [`BadRequestError`](../backend/device_manager.py#L52-L53) | Mapped cleanly to HTTP 409, 401, and 400 JSON `{"error": ...}` responses. |
| [`DeviceManager`](../backend/device_manager.py#L76-L648) ([`start()`](../backend/device_manager.py#L97-L110) / [`stop()`](../backend/device_manager.py#L112-L123)) | Connects transport (`on_uplink = handle_uplink`), schedules optional startup sync, and runs `_dispatch_loop` & `_scheduler_loop` background tasks. |
| [`login()`](../backend/device_manager.py#L133-L149), [`authenticate_token()`](../backend/device_manager.py#L151-L158) | Validates SHA-256(MD5) password hash and issues/verifies Bearer tokens. |
| [`get_status()`](../backend/device_manager.py#L160-L210), [`get_debug()`](../backend/device_manager.py#L341-L469), [`get_telemetry()`](../backend/device_manager.py#L471-L492) | Assembles API payloads including `calibrationStep` derivation (`sending`/`bottom`/`top`), `link`/`usbBridgeOnline`, decoded flags, and rolling 24 h budget. |
| [`calibrate()`](../backend/device_manager.py#L212-L219), [`set_link()`](../backend/device_manager.py#L221-L226), [`set_position()`](../backend/device_manager.py#L228-L233), [`set_mode()`](../backend/device_manager.py#L235-L241), [`sync_device()`](../backend/device_manager.py#L243-L248), [`set_auto()`](../backend/device_manager.py#L250-L264), [`set_settings()`](../backend/device_manager.py#L266-L276) | REST mutation handlers delegating to `db.py` and signalling `dispatch_event.set()` on state changes. |
| [`handle_uplink(...)`](../backend/device_manager.py#L498-L565) | Persists incoming uplinks via `db.apply_state_uplink()`, wakes dispatcher on confirmation or startup drift. |
| [`_dispatch_loop()`](../backend/device_manager.py#L571-L591) / [`dispatch_once()`](../backend/device_manager.py#L593-L631) | Waits on `dispatch_event` with `30 ms` coalescing sleep (so simultaneous REST calls merge into 1 downlink), transmits via `transport.send_downlink()` or `clear_downlinks()`, and records rolling 24 h count (skipping budget count when `transport.link == "usb"`). |
| [`_scheduler_loop()`](../backend/device_manager.py#L633-L641) / [`scheduler_once()`](../backend/device_manager.py#L643-L648) | Polls every `SCHEDULER_POLL_SEC` (`10 s`) in `SCHEDULE_TIMEZONE` (`Europe/Copenhagen`). |

---

## 7. Transports & HTTP Entrypoint (`backend/transport.py` & `backend/main.py`)

### Transports ([`backend/transport.py`](../backend/transport.py))
- [`LoRaTransport`](../backend/transport.py#L26-L50): Abstract interface (`is_connected`, [`start`](../backend/transport.py#L34-L36), [`stop`](../backend/transport.py#L38-L40), [`send_downlink`](../backend/transport.py#L42-L46), [`clear_downlinks`](../backend/transport.py#L48-L50)).
- [`TTNMqttTransport`](../backend/transport.py#L53-L292): `paho-mqtt` client publishing via [`send_downlink()`](../backend/transport.py#L143-L170) to `v3/<app>@<tenant>/devices/<dev_id>/down/replace` (`confirmed=False`, base64 `frm_payload`) and bridging MQTT callbacks onto the asyncio event loop via `asyncio.Queue` ([`_handle_message`](../backend/transport.py#L229-L251) → [`_process_uplink_message`](../backend/transport.py#L253-L280)).
- [`DualTransport`](../backend/transport.py#L307-L413): Opt-in USB/TTN switcher (`USB_MQTT_HOST` non-empty); subscribes to `curtain/bridge`, switches active link in [`set_link()`](../backend/transport.py#L394-L405), persists link (`usb`/`ttn`) to `LINK_STATE_FILE` (`/data/link_state.json`), publishes retained link on `curtain/link`, and filters uplinks from the inactive link.
- [`MockTransport`](../backend/transport.py#L416-L587): Simulates FPort 1 state uplinks, calibration steps, and `v4` downlinks in memory ([`send_downlink()`](../backend/transport.py#L476-L487), [`inject_uplink()`](../backend/transport.py#L495-L505), [`_simulate_reply()`](../backend/transport.py#L524-L569)) for offline development and tests.

### FastAPI Endpoints ([`backend/main.py`](../backend/main.py), [`create_app`](../backend/main.py#L61-L309))
- Unauthenticated: [`GET /health`](../backend/main.py#L210-L216) (`HealthResponse`), [`POST /login`](../backend/main.py#L218-L223) (`LoginResponse`), Swagger `GET /docs` (`/api/docs` via `APP_ROOT_PATH=/api`).
- Authenticated (`Authorization: Bearer <token>` via [`require_user`](../backend/main.py#L198-L208)):
  [`GET /status`](../backend/main.py#L225-L230), [`POST /position`](../backend/main.py#L232-L239), [`PUT /mode`](../backend/main.py#L241-L248), [`POST /sync`](../backend/main.py#L250-L256), [`PUT /auto`](../backend/main.py#L258-L265), [`POST /calibrate`](../backend/main.py#L267-L273), [`PUT /link`](../backend/main.py#L275-L282), [`PUT /settings`](../backend/main.py#L284-L291), [`GET /debug`](../backend/main.py#L293-L299) (`?limit=20`), [`GET /telemetry`](../backend/main.py#L301-L307) (`?hours=24`).

---

## 8. USB Serial Bench Bridge ([`usb_bridge/mqtt_usb_bridge.py`](../usb_bridge/mqtt_usb_bridge.py), [`usb_bridge/README.md`](../usb_bridge/README.md))

| Function | Source | Role & Behavior |
| :--- | :--- | :--- |
| [`read_env(path)`](../usb_bridge/mqtt_usb_bridge.py#L43-L53) | [L43–53](../usb_bridge/mqtt_usb_bridge.py#L43-L53) | Minimal `.env` reader requiring zero external packages beyond `pyserial` and `paho-mqtt`. |
| [`parse_server(url)`](../usb_bridge/mqtt_usb_bridge.py#L56-L64) | [L56–64](../usb_bridge/mqtt_usb_bridge.py#L56-L64) | Parses `mqtt://`, `mqtts://`, `ws://`, and `wss://` broker URLs (defaulting port and `/mqtt` path). |
| [`pin_host(host)`](../usb_bridge/mqtt_usb_bridge.py#L70-L103) | [L70–103](../usb_bridge/mqtt_usb_bridge.py#L70-L103) | DNS-over-HTTPS fallback (`dns.google` / `cloudflare-dns.com`) when a restrictive local DNS server returns `NXDOMAIN`; overrides `socket.getaddrinfo` only within the bridge process while preserving TLS hostname verification. |
| [`find_port(preferred)`](../usb_bridge/mqtt_usb_bridge.py#L106-L112) | [L106–112](../usb_bridge/mqtt_usb_bridge.py#L106-L112) | Returns explicit `--port` or auto-detects the first Silicon Labs `CP210x` USB-UART adapter. |
| [`main()`](../usb_bridge/mqtt_usb_bridge.py#L115-L315) | [L115–315](../usb_bridge/mqtt_usb_bridge.py#L115-L315) | Connects to MQTT/WSS broker with `curtain/bridge` Last Will (`offline`), opens COM port at `9600` baud, forwards `LINK U`/`LINK L` EEPROM switches, translates `UL <hex>` serial lines into TTN-shaped JSON uplinks, forwards `down/replace` payloads as `DL <hex>` lines, and auto-reconnects if USB unplugs. |

---

## 9. Automated Test Suite (`backend/tests/` & [`pyproject.toml`](../pyproject.toml))

Configured with Pytest markers in [`pyproject.toml`](../pyproject.toml) (`-m "not docker"` runs fast offline tests; full suite also runs Docker-backed MQTT and E2E tests):

| File | Scope & Behavior |
| :--- | :--- |
| [`backend/tests/conftest.py`](../backend/tests/conftest.py) | Adds `backend/` to `sys.path` so test modules import backend packages cleanly. |
| [`backend/tests/test_protocol.py`](../backend/tests/test_protocol.py) | Pure codec tests verifying `v4` & `v3` `protocol.json` loading, struct packing/unpacking, bitfields, calibration command, and invalid-payload rejection. |
| [`backend/tests/test_app.py`](../backend/tests/test_app.py) | Integration and behavioral tests for FastAPI REST endpoints, auth, `DeviceManager`, `plan_sync`, scheduler, `DualTransport`, and `/debug` using in-memory mocks. |
| [`backend/tests/test_mqtt_local.py`](../backend/tests/test_mqtt_local.py) | Live integration test exercising `TTNMqttTransport` against a temporary Eclipse Mosquitto container (`@pytest.mark.docker`). |
| [`backend/tests/test_docker_e2e.py`](../backend/tests/test_docker_e2e.py) | Full-stack Docker Compose E2E verification over Nginx (`postgres`, `backend`, `nginx`, plus security port/auth/GCP config checks; `@pytest.mark.docker`). |
