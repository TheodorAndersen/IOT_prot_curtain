# Frontend, Mobile & Deployment Reference (`FrontEnd/` & `deploy/`)

Documents every module, hook, component, utility, and build/deployment script across [`FrontEnd/src/`](../FrontEnd/src/) and [`deploy/`](../deploy/), implementing [`assets/iot_curtain_motor_frontend_specification.md`](../assets/iot_curtain_motor_frontend_specification.md) and [`assets/PROTOCOL_FINAL.md`](../assets/PROTOCOL_FINAL.md).

---

## 1. Frontend Architecture & Routing ([`FrontEnd/src/`](../FrontEnd/src/))

Built with **React 19 + TypeScript 5 + Vite 6 + TanStack Query v5 + Capacitor 7**.
The wire protocol represents positions as **`% closed`** (`0 = open`, `100 = closed`), whereas the UI renders **`% open`** (`100 = open`, `0 = closed`) via [`closedToOpenPct()`](../FrontEnd/src/utils/formatters.ts#L3) / [`openToClosedPct()`](../FrontEnd/src/utils/formatters.ts#L7).

```text
main.tsx :: bootstrap() (hydrateNativeKeys -> render <App />)
  └─ App.tsx :: App() & AppRoutes() (QueryClientProvider -> I18nProvider -> AuthProvider -> BrowserRouter)
       ├─ /login      -> LoginPage      (MD5 login + server URL test)
       ├─ /           -> HomePage       (CurtainWindow, PositionControls, AutoRulesPanel, SaveBar)
       ├─ /settings   -> SettingsPage   (Thresholds, Calibration link, Name, Language, Theme, Server URL, Logout)
       ├─ /calibrate  -> CalibratePage  (4-step guided remote calibration with live button diagram)
       └─ /debug      -> DebugPage      (System/Budget, Optional USB/TTN link card, Device/Flags, Cmd/UL cards, WireLogTable)
```

- Application boot & routing entrypoints: [`bootstrap()`](../FrontEnd/src/main.tsx#L8), [`App()`](../FrontEnd/src/App.tsx#L71), [`AppRoutes()`](../FrontEnd/src/App.tsx#L30).

---

## 2. API Layer & Domain Types

| Module | Exports | Role & Behavior |
| :--- | :--- | :--- |
| [`api/client.ts`](../FrontEnd/src/api/client.ts) | [`NetError`](../FrontEnd/src/api/client.ts#L3), [`ApiError`](../FrontEnd/src/api/client.ts#L10), [`getDefaultApiBaseUrl`](../FrontEnd/src/api/client.ts#L23), [`getApiBaseUrl`](../FrontEnd/src/api/client.ts#L29), [`setApiBaseUrl`](../FrontEnd/src/api/client.ts#L35), [`getStoredToken`](../FrontEnd/src/api/client.ts#L44), [`setStoredToken`](../FrontEnd/src/api/client.ts#L48), [`registerUnauthorizedHandler`](../FrontEnd/src/api/client.ts#L58), [`apiRequest`](../FrontEnd/src/api/client.ts#L62) | Fetch wrapper with 8 s `AbortController` timeout, automatic `Bearer` header injection, `401` session expiration callback, and runtime `apiBaseUrl` override (defaults to `VITE_API_BASE_URL` or same-origin `/api`). |
| [`api/endpoints.ts`](../FrontEnd/src/api/endpoints.ts) | [`api`](../FrontEnd/src/api/endpoints.ts#L16-L46): [`getHealth`](../FrontEnd/src/api/endpoints.ts#L17-L21), [`login`](../FrontEnd/src/api/endpoints.ts#L23-L24), [`getStatus`](../FrontEnd/src/api/endpoints.ts#L26), [`postPosition`](../FrontEnd/src/api/endpoints.ts#L28-L29), [`putMode`](../FrontEnd/src/api/endpoints.ts#L31), [`putAuto`](../FrontEnd/src/api/endpoints.ts#L33), [`putSettings`](../FrontEnd/src/api/endpoints.ts#L35-L36), [`postSync`](../FrontEnd/src/api/endpoints.ts#L38), [`postCalibrate`](../FrontEnd/src/api/endpoints.ts#L40), [`putLink`](../FrontEnd/src/api/endpoints.ts#L42), [`getDebug`](../FrontEnd/src/api/endpoints.ts#L44-L45) | Typed endpoint methods backed by `apiRequest`. |
| [`types/api.ts`](../FrontEnd/src/types/api.ts) | [`CurtainMode`](../FrontEnd/src/types/api.ts#L1), [`CommandKind`](../FrontEnd/src/types/api.ts#L3), [`CommandStatus`](../FrontEnd/src/types/api.ts#L10), [`UplinkReason`](../FrontEnd/src/types/api.ts#L18), [`StatusResponse`](../FrontEnd/src/types/api.ts#L75), [`DebugResponse`](../FrontEnd/src/types/api.ts#L146), request/response interfaces | Strict TypeScript contracts synchronized with [`backend/models.py`](../backend/models.py). |

---

## 3. Custom React Hooks (`FrontEnd/src/hooks/`)

| Hook | Behavior |
| :--- | :--- |
| [`useAuth()`](../FrontEnd/src/hooks/useAuth.tsx#L57) ([`AuthProvider`](../FrontEnd/src/hooks/useAuth.tsx#L20)) | Manages `token` state, `login()` (hashes password client-side with [`md5()`](../FrontEnd/src/utils/md5.ts#L2) before `POST /login`), `logout()`, and global 401 handler registration. |
| [`useStatusPolling(fastPollActive)`](../FrontEnd/src/hooks/useStatusPolling.ts#L5) | Polls `GET /status` every `5000 ms`, automatically accelerating to `1500 ms` when `status.moving` is `true` or `fastPollActive` (e.g., calibration) is enabled; pauses when tab is backgrounded. |
| [`useDebugPolling(intervalMs, limit)`](../FrontEnd/src/hooks/useDebugPolling.ts#L7) | Configurable `GET /debug` polling (`2000 ms`, `5000 ms`, or paused `false`, via [`DebugIntervalMs`](../FrontEnd/src/hooks/useDebugPolling.ts#L5)). |
| [`useHaptics()`](../FrontEnd/src/hooks/useHaptics.ts#L5) | Triggers `@capacitor/haptics` (`ImpactStyle.Light`) on native mobile, `navigator.vibrate(8)` on Android browsers, and iOS 18+ hidden `<input switch>` haptic click fallback on iOS Safari. |
| [`useNetworkStatus()`](../FrontEnd/src/hooks/useNetworkStatus.ts#L5) | Combines `navigator.onLine` events with `@capacitor/network` listeners for instant offline banner state. |
| [`useSkyPhase()`](../FrontEnd/src/hooks/useSkyPhase.ts#L12) | Returns [`SkyPhase`](../FrontEnd/src/hooks/useSkyPhase.ts#L3) (`"day"`, `"dusk"`, or `"night"`) based on local clock hour to theme `<CurtainWindow />` sky gradients. |
| [`useTheme()`](../FrontEnd/src/hooks/useTheme.ts#L6) | Manages [`ThemeChoice`](../FrontEnd/src/hooks/useTheme.ts#L4) (`"system"`, `"light"`, or `"dark"`) via the `data-theme` attribute on `documentElement`. |

---

## 4. Shared UI Components (`FrontEnd/src/components/`)

| Component | Behavior |
| :--- | :--- |
| [`AppShell`](../FrontEnd/src/components/AppShell.tsx#L9) | Responsive layout wrapper: persistent desktop top bar (with connection status dot), mobile bottom navigation bar, offline warning banner, and sign-out control. |
| [`BudgetBadge`](../FrontEnd/src/components/BudgetBadge.tsx#L11) | Displays rolling 24 h downlink consumption (`used / budget`) with semantic warning/danger styling when nearing `10/10` and local time when the next slot frees (`downlinkNextSlotAt`). |
| [`CurtainWindow`](../FrontEnd/src/components/CurtainWindow.tsx#L18) | Interactive animated roller blind graphic: supports pointer drag ([`posFromClientY`](../FrontEnd/src/components/CurtainWindow.tsx#L45-L58) snapping near `0/50/100`), pending "ghost" target indicator, time-of-day sky background, and an invisible full-overlay `<input type="range">` (`aria-valuetext`) for screen readers and keyboards. |
| [`SaveBar`](../FrontEnd/src/components/SaveBar.tsx#L15) | Sticky bottom confirmation bar implementing confirm-before-sending UX (prevents accidental downlink waste on slider drags or rule edits). |
| [`StatusPill`](../FrontEnd/src/components/StatusPill.tsx#L3) | Semantic status badge rendering `CONFIRMED`, `IN_FLIGHT`, `QUEUED`, `REJECTED`, `NOT_DELIVERED`, and `SUPERSEDED` states. |
| [`Toast`](../FrontEnd/src/components/Toast.tsx#L8) | `aria-live="polite"` notification banner with optional Undo / Retry action callbacks. |

---

## 5. Feature Pages (`FrontEnd/src/features/`)

| File | Symbol | Role & Behavior |
| :--- | :--- | :--- |
| [`auth/LoginPage.tsx`](../FrontEnd/src/features/auth/LoginPage.tsx) | [`LoginPage`](../FrontEnd/src/features/auth/LoginPage.tsx#L10) | Sign-in form + collapsible server URL configuration and `/health` connectivity check (expanded automatically on native Capacitor builds). |
| [`control/HomePage.tsx`](../FrontEnd/src/features/control/HomePage.tsx) | [`HomePage`](../FrontEnd/src/features/control/HomePage.tsx#L80) | Primary blind control view: `<CurtainWindow />`, `PositionControls`, mode switcher (`manual`/`automatic`), `AutoRulesPanel` (rules + inline outdoor sunrise/sunset thresholds), calibration prompts, and unified `<SaveBar />` committing `POST /position` / `PUT /mode` / `Promise.all([putAuto, putSettings])`. |
| [`control/PositionControls.tsx`](../FrontEnd/src/features/control/PositionControls.tsx) | [`PositionControls`](../FrontEnd/src/features/control/PositionControls.tsx#L16) | Preset action tiles (`Open`, `50%`, `Closed`) and `Stop`/instant feedback helpers. |
| [`control/AutoRulesPanel.tsx`](../FrontEnd/src/features/control/AutoRulesPanel.tsx) | [`AutoRulesPanel`](../FrontEnd/src/features/control/AutoRulesPanel.tsx#L15) | Controls for time-based vs sun-based open/close triggers, `"HH:MM"` time pickers, indoor light target regulation, and inline sun threshold sliders (`outsideThresholdClose < outsideThresholdOpen`). |
| [`settings/SettingsPage.tsx`](../FrontEnd/src/features/settings/SettingsPage.tsx) | [`SettingsPage`](../FrontEnd/src/features/settings/SettingsPage.tsx#L17) | Blind calibration link, outdoor threshold sliders, custom blind name, Danish/English switcher, theme selector, instant-vs-confirm send preference, runtime server URL editor, PWA install instructions, and logout. |
| [`calibration/CalibratePage.tsx`](../FrontEnd/src/features/calibration/CalibratePage.tsx) | [`CalibratePage`](../FrontEnd/src/features/calibration/CalibratePage.tsx#L55) | 4-phase guided wizard (`intro` → `sending` → `bottom` → `top` → `done`/`failed`) with an illustrated 3-button board guide driven by live `calibrationStep` status uplinks. |
| [`debug/DebugPage.tsx`](../FrontEnd/src/features/debug/DebugPage.tsx) | [`DebugPage`](../FrontEnd/src/features/debug/DebugPage.tsx#L22) | Engineering inspector displaying server/transport state, optional `USB cable` / `LoRaWAN (TTN)` radio toggle (rendered strictly when `status.link != null`), `CommandCard`, `UplinkCard`, `FlagsInspector`, `WireLogTable`, `Force State Sync`, and JSON export. |
| `debug/` subcomponents | [`CommandCard`](../FrontEnd/src/features/debug/CommandCard.tsx#L21), [`UplinkCard`](../FrontEnd/src/features/debug/UplinkCard.tsx#L18), [`FlagsInspector`](../FrontEnd/src/features/debug/FlagsInspector.tsx#L20), [`WireLogTable`](../FrontEnd/src/features/debug/WireLogTable.tsx#L25) | Decode 8-bit `flagsRaw`, command round-trip ms, and unified chronological `DL`/`UL` hex tables. |

---

## 6. Utilities & Localization (`FrontEnd/src/utils/` & `i18n/`)

| Module | Exports | Role & Behavior |
| :--- | :--- | :--- |
| [`utils/formatters.ts`](../FrontEnd/src/utils/formatters.ts) | [`closedToOpenPct`](../FrontEnd/src/utils/formatters.ts#L3), [`openToClosedPct`](../FrontEnd/src/utils/formatters.ts#L7), [`formatHexBytes`](../FrontEnd/src/utils/formatters.ts#L11), [`toBinary8`](../FrontEnd/src/utils/formatters.ts#L17), [`decodeFlagsByte`](../FrontEnd/src/utils/formatters.ts#L21), [`formatDurationMs`](../FrontEnd/src/utils/formatters.ts#L33), [`formatRelativeAge`](../FrontEnd/src/utils/formatters.ts#L39), [`formatLocalClock`](../FrontEnd/src/utils/formatters.ts#L52), [`formatLocalDateTime`](../FrontEnd/src/utils/formatters.ts#L67) | Translates `% closed ↔ % open`, formats monospace byte payloads (`16 01 28`), decodes 8-bit flags, and formats relative/local timestamps (`da`/`en`). |
| [`utils/md5.ts`](../FrontEnd/src/utils/md5.ts) | [`md5(str)`](../FrontEnd/src/utils/md5.ts#L2) | Self-contained RFC 1321 MD5 implementation (used for browser/WebView password digest without requiring WebCrypto MD5). |
| [`utils/storage.ts`](../FrontEnd/src/utils/storage.ts) | [`storage`](../FrontEnd/src/utils/storage.ts#L6-L54) ([`hydrateNativeKeys`](../FrontEnd/src/utils/storage.ts#L39-L53)) | Unified synchronous `localStorage` + async `@capacitor/preferences` persistence (`hydrateNativeKeys` runs before initial React render in [`main.tsx`](../FrontEnd/src/main.tsx#L8)). |
| [`i18n/index.tsx`](../FrontEnd/src/i18n/index.tsx), [`da.ts`](../FrontEnd/src/i18n/da.ts), [`en.ts`](../FrontEnd/src/i18n/en.ts) | [`I18nProvider`](../FrontEnd/src/i18n/index.tsx#L29), [`useI18n`](../FrontEnd/src/i18n/index.tsx#L73), [`da`](../FrontEnd/src/i18n/da.ts#L1), [`en`](../FrontEnd/src/i18n/en.ts#L1) | Full Danish and English dictionary with typed key checking ([`I18nKey`](../FrontEnd/src/i18n/index.tsx#L8)) and template interpolation. |

---

## 7. Styling, Configuration & Automated Test Suite

### Styling & App Config

| File | Purpose |
| :--- | :--- |
| [`FrontEnd/vite.config.ts`](../FrontEnd/vite.config.ts) | Vite build, Vitest `jsdom` config, `/api` & `/health` dev proxy, and `VitePWA` / Workbox service worker manifest (disabled when `CAPACITOR_BUILD=1`). |
| [`FrontEnd/capacitor.config.ts`](../FrontEnd/capacitor.config.ts) | Native mobile Capacitor configuration (`appId: dk.dtu.group7.smartcurtain`, `androidScheme: https`, `adjustMarginsForEdgeToEdge: auto`). |
| [`FrontEnd/src/styles/tokens.css`](../FrontEnd/src/styles/tokens.css) | Design tokens (light/dark color variables, spacing, typography, semantic `ok`/`warn`/`danger` and `dl`/`ul` wire tints). |
| [`FrontEnd/src/styles/global.css`](../FrontEnd/src/styles/global.css) | Global responsive layout rules, blind animation styling, accessible touch targets, and mobile safe-area insets. |

### Automated Test Suite (`FrontEnd/src/test/`)

| File | Scope & Behavior |
| :--- | :--- |
| [`test/setup.ts`](../FrontEnd/src/test/setup.ts) | Registers `@testing-library/jest-dom/vitest` matchers and mocks `window.matchMedia` for `jsdom`. |
| [`test/formatters.test.ts`](../FrontEnd/src/test/formatters.test.ts) | Unit tests for `% closed ↔ % open` conversion, hex/binary formatting, 8-bit flag decoding, and duration formatting. |
| [`test/md5.test.ts`](../FrontEnd/src/test/md5.test.ts) | Verifies client-side RFC 1321 `md5()` digests match backend seeded password hashes. |
| [`test/control.test.tsx`](../FrontEnd/src/test/control.test.tsx) | Component/integration tests for `HomePage` & `SettingsPage` state staging, confirm-before-send `SaveBar`, and API mutations. |
| [`test/debug.test.tsx`](../FrontEnd/src/test/debug.test.tsx) | Component tests for `DebugPage`, wire log rendering, flags inspector, and opt-in USB/TTN link toggle visibility. |

---

## 8. Build, Container & Deployment Scripts (`deploy/` & Docker)

See [`deploy/gcp/README.md`](../deploy/gcp/README.md) and [`deploy/android/README.md`](../deploy/android/README.md) for step-by-step usage guides.

| File | Purpose |
| :--- | :--- |
| [`FrontEnd/Dockerfile`](../FrontEnd/Dockerfile) | Two-stage production container: builds `FrontEnd/dist` in `node:22-alpine`, serves static assets in `nginx:1.31.9-alpine`. |
| [`FrontEnd/Dockerfile.android`](../FrontEnd/Dockerfile.android) | Multi-stage APK pipeline (`eclipse-temurin:21-jdk-jammy` + Android SDK 35 + Node 22 + `@capacitor/assets` + Gradle `assembleDebug`) exporting `SmartCurtain-debug.apk`. |
| [`deploy/android/build-apk.ps1`](../deploy/android/build-apk.ps1) | Windows helper reading `VITE_API_BASE_URL` / `DOMAIN` from `.env` and exporting the built APK into gitignored `dist-mobile/`. |
| [`deploy/gcp/scripts/_load-env.ps1`](../deploy/gcp/scripts/_load-env.ps1) | Safe `.env` parser/updater and `gcloud` / base64 SSH wrappers: [`Import-DeployEnv`](../deploy/gcp/scripts/_load-env.ps1#L12-L40), [`Assert-EnvKeys`](../deploy/gcp/scripts/_load-env.ps1#L42-L56), [`Set-EnvKey`](../deploy/gcp/scripts/_load-env.ps1#L64-L96), [`Invoke-Gcloud`](../deploy/gcp/scripts/_load-env.ps1#L98-L115), [`Invoke-GcloudSshScript`](../deploy/gcp/scripts/_load-env.ps1#L117-L134), [`Invoke-GcloudValue`](../deploy/gcp/scripts/_load-env.ps1#L136-L159), [`Test-GcloudResource`](../deploy/gcp/scripts/_load-env.ps1#L161-L174), [`Resolve-StaticIp`](../deploy/gcp/scripts/_load-env.ps1#L176-L203). |
| [`deploy/gcp/scripts/`](../deploy/gcp/README.md) | Modular GCP provisioning ([`01-static-ip.ps1`](../deploy/gcp/scripts/01-static-ip.ps1), [`02-firewall.ps1`](../deploy/gcp/scripts/02-firewall.ps1), [`03-vm.ps1`](../deploy/gcp/scripts/03-vm.ps1) + [`vm-bootstrap.sh`](../deploy/gcp/scripts/vm-bootstrap.sh), [`04-dns.ps1`](../deploy/gcp/scripts/04-dns.ps1)), deployment ([`06-deploy-app.ps1`](../deploy/gcp/scripts/06-deploy-app.ps1) + [`init-letsencrypt.sh`](../deploy/gcp/init-letsencrypt.sh)), verification ([`07-verify.ps1`](../deploy/gcp/scripts/07-verify.ps1)), pre-teardown backup ([`08-backup.ps1`](../deploy/gcp/scripts/08-backup.ps1)), and non-destructive teardown ([`99-teardown.ps1`](../deploy/gcp/scripts/99-teardown.ps1), preserves DNS zone & domain registration). |
| [`deploy/nginx/default.http.conf`](../deploy/nginx/default.http.conf), [`default.https.conf.template`](../deploy/nginx/default.https.conf.template) | Nginx SPA/PWA routing + dynamic Docker DNS proxy (`resolver 127.0.0.11`) for `/health`, `/api/*`, and opt-in `/mqtt`. |
| [`deploy/mosquitto/mosquitto.conf`](../deploy/mosquitto/mosquitto.conf), [`deploy/mosquitto/entrypoint.sh`](../deploy/mosquitto/entrypoint.sh) | Opt-in (`usb-debug` profile) Mosquitto MQTT + WebSocket broker config, dynamic password generation, and `v3/#` / `curtain/#` ACL enforcement. |
