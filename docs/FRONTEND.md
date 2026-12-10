# Frontend, Mobile & Deployment Reference (`FrontEnd/` & `deploy/`)

Documents every module, hook, component, utility, and build/deployment script across [`FrontEnd/src/`](../FrontEnd/src/) and [`deploy/`](../deploy/).

---

## 1. Frontend Architecture & Routing (`FrontEnd/src/`)

Built with **React 19 + TypeScript 5 + Vite 6 + TanStack Query v5 + Capacitor 7**.
The wire protocol represents positions as **`% closed`** (`0 = open`, `100 = closed`), whereas the UI renders **`% open`** (`100 = open`, `0 = closed`) via `closedToOpenPct()` / `openToClosedPct()`.

```text
main.tsx (hydrateNativeKeys -> render <App />)
  └─ App.tsx (QueryClientProvider -> I18nProvider -> AuthProvider -> BrowserRouter)
       ├─ /login      -> LoginPage      (MD5 login + server URL test)
       ├─ /           -> HomePage       (CurtainWindow, PositionControls, AutoRulesPanel, SaveBar)
       ├─ /settings   -> SettingsPage   (Thresholds, Calibration link, Name, Language, Theme, Server URL, Logout)
       ├─ /calibrate  -> CalibratePage  (4-step guided remote calibration with live button diagram)
       └─ /debug      -> DebugPage      (System/Budget, Optional USB/TTN link card, Device/Flags, Cmd/UL cards, WireLogTable)
```

---

## 2. API Layer & Domain Types

| Module | Exports | Role & Behavior |
| :--- | :--- | :--- |
| [`api/client.ts`](../FrontEnd/src/api/client.ts) | `NetError`, `ApiError`, `getDefaultApiBaseUrl`, `getApiBaseUrl`, `setApiBaseUrl`, `getStoredToken`, `setStoredToken`, `registerUnauthorizedHandler`, `apiRequest` | Fetch wrapper with 8 s `AbortController` timeout, automatic `Bearer` header injection, `401` session expiration callback, and runtime `apiBaseUrl` override (defaults to `VITE_API_BASE_URL` or same-origin `/api`). |
| [`api/endpoints.ts`](../FrontEnd/src/api/endpoints.ts) | `api` | Typed endpoint methods: `getHealth`, `login`, `getStatus`, `postPosition`, `putMode`, `putAuto`, `putSettings`, `postSync`, `postCalibrate`, `putLink`, `getDebug`. |
| [`types/api.ts`](../FrontEnd/src/types/api.ts) | `CurtainMode`, `CommandKind`, `CommandStatus`, `UplinkReason`, `StatusResponse`, `DebugResponse`, request/response interfaces | Strict TypeScript contracts synchronized with `backend/models.py`. |

---

## 3. Custom React Hooks (`FrontEnd/src/hooks/`)

| Hook | Behavior |
| :--- | :--- |
| `useAuth()` (`AuthProvider`) | Manages `token` state, `login()` (hashes password client-side with `md5()` before `POST /login`), `logout()`, and global 401 handler registration. |
| `useStatusPolling(fastPollActive)` | Polls `GET /status` every `5000 ms`, automatically accelerating to `1500 ms` when `status.moving` is `true` or `fastPollActive` (e.g., calibration) is enabled; pauses when tab is backgrounded. |
| `useDebugPolling(intervalMs, limit)` | Configurable `GET /debug` polling (`2000 ms`, `5000 ms`, or paused `false`). |
| `useHaptics()` | Triggers `@capacitor/haptics` (`ImpactStyle.Light`) on native mobile, `navigator.vibrate(8)` on Android browsers, and iOS 18+ hidden `<input switch>` haptic click fallback on iOS Safari. |
| `useNetworkStatus()` | Combines `navigator.onLine` events with `@capacitor/network` listeners for instant offline banner state. |
| `useSkyPhase()` | Returns `"day"`, `"dusk"`, or `"night"` based on local clock hour to theme `<CurtainWindow />` sky gradients. |
| `useTheme()` | Manages `"system"`, `"light"`, or `"dark"` theme choice (`data-theme` attribute on `documentElement`). |

---

## 4. Shared UI Components (`FrontEnd/src/components/`)

| Component | Behavior |
| :--- | :--- |
| `AppShell` | Responsive layout wrapper: persistent desktop top bar (with connection status dot), mobile bottom navigation bar, offline warning banner, and sign-out control. |
| `BudgetBadge` | Displays rolling 24 h downlink consumption (`used / budget`) with semantic warning/danger styling when nearing `10/10` and local time when the next slot frees (`downlinkNextSlotAt`). |
| `CurtainWindow` | Interactive animated roller blind graphic: supports pointer drag (`posFromClientY` snapping near `0/50/100`), pending "ghost" target indicator, time-of-day sky background, and an invisible full-overlay `<input type="range">` (`aria-valuetext`) for screen readers and keyboards. |
| `SaveBar` | Sticky bottom confirmation bar implementing confirm-before-sending UX (prevents accidental downlink waste on slider drags or rule edits). |
| `StatusPill` | Semantic status badge rendering `CONFIRMED`, `IN_FLIGHT`, `QUEUED`, `REJECTED`, `NOT_DELIVERED`, and `SUPERSEDED` states. |
| `Toast` | `aria-live="polite"` notification banner with optional Undo / Retry action callbacks. |

---

## 5. Feature Pages (`FrontEnd/src/features/`)

| File | Symbol | Role & Behavior |
| :--- | :--- | :--- |
| `auth/LoginPage.tsx` | `LoginPage` | Sign-in form + collapsible server URL configuration and `/health` connectivity check (expanded automatically on native Capacitor builds). |
| `control/HomePage.tsx` | `HomePage` | Primary blind control view: `<CurtainWindow />`, `PositionControls`, mode switcher (`manual`/`automatic`), `AutoRulesPanel` (rules + inline outdoor sunrise/sunset thresholds), calibration prompts, and unified `<SaveBar />` committing `POST /position` / `PUT /mode` / `Promise.all([putAuto, putSettings])`. |
| `control/PositionControls.tsx` | `PositionControls` | Preset action tiles (`Open`, `50%`, `Closed`) and `Stop`/instant feedback helpers. |
| `control/AutoRulesPanel.tsx` | `AutoRulesPanel` | Controls for time-based vs sun-based open/close triggers, `"HH:MM"` time pickers, indoor light target regulation, and inline sun threshold sliders (`outsideThresholdClose < outsideThresholdOpen`). |
| `settings/SettingsPage.tsx` | `SettingsPage` | Blind calibration link, outdoor threshold sliders, custom blind name, Danish/English switcher, theme selector, instant-vs-confirm send preference, runtime server URL editor, PWA install instructions, and logout. |
| `calibration/CalibratePage.tsx` | `CalibratePage` | 4-phase guided wizard (`intro` → `sending` → `bottom` → `top` → `done`/`failed`) with an illustrated 3-button board guide driven by live `calibrationStep` status uplinks. |
| `debug/DebugPage.tsx` | `DebugPage` | Engineering inspector displaying server/transport state, optional `USB cable` / `LoRaWAN (TTN)` radio toggle (rendered strictly when `status.link != null`), `CommandCard`, `UplinkCard`, `FlagsInspector`, `WireLogTable`, `Force State Sync`, and JSON export. |
| `debug/CommandCard.tsx`, `UplinkCard.tsx`, `FlagsInspector.tsx`, `WireLogTable.tsx` | Subcomponents | Decode 8-bit `flagsRaw`, command round-trip ms, and unified chronological `DL`/`UL` hex tables. |

---

## 6. Utilities & Localization (`FrontEnd/src/utils/` & `i18n/`)

| Module | Exports | Role & Behavior |
| :--- | :--- | :--- |
| `utils/formatters.ts` | `closedToOpenPct`, `openToClosedPct`, `formatHexBytes`, `toBinary8`, `decodeFlagsByte`, `formatDurationMs`, `formatRelativeAge`, `formatLocalClock`, `formatLocalDateTime` | Translates `% closed ↔ % open`, formats monospace byte payloads (`16 01 28`), decodes 8-bit flags, and formats relative/local timestamps (`da`/`en`). |
| `utils/md5.ts` | `md5(str)` | Self-contained RFC 1321 MD5 implementation (used for browser/WebView password digest without requiring WebCrypto MD5). |
| `utils/storage.ts` | `storage` | Unified synchronous `localStorage` + async `@capacitor/preferences` persistence (`hydrateNativeKeys` runs before initial React render in `main.tsx`). |
| `i18n/index.tsx`, `da.ts`, `en.ts` | `I18nProvider`, `useI18n`, `da`, `en` | Full Danish and English dictionary with typed key checking and template interpolation. |

---

## 7. Build, Container & Deployment Scripts (`deploy/` & Docker)

| File | Purpose |
| :--- | :--- |
| [`FrontEnd/Dockerfile`](../FrontEnd/Dockerfile) | Two-stage production container: builds `FrontEnd/dist` in `node:22-alpine`, serves static assets in `nginx:1.31.9-alpine`. |
| [`FrontEnd/Dockerfile.android`](../FrontEnd/Dockerfile.android) | Multi-stage APK pipeline (`eclipse-temurin:21-jdk-jammy` + Android SDK 35 + Node 22 + `@capacitor/assets` + Gradle `assembleDebug`) exporting `SmartCurtain-debug.apk`. |
| [`deploy/android/build-apk.ps1`](../deploy/android/build-apk.ps1) | Windows helper reading `VITE_API_BASE_URL` / `DOMAIN` from `.env` and exporting the built APK into gitignored `dist-mobile/`. |
| [`deploy/gcp/scripts/_load-env.ps1`](../deploy/gcp/scripts/_load-env.ps1) | Safe `.env` parser/updater + Windows PowerShell 5.1 `gcloud` / base64 SSH wrappers (`Invoke-Gcloud`, `Invoke-GcloudSshScript`, `Test-GcloudResource`). |
| [`deploy/gcp/scripts/01..04, 06, 07, 99`](../deploy/gcp/README.md) | Modular GCP provisioning (`01-static-ip`, `02-firewall`, `03-vm` + `vm-bootstrap.sh`, `04-dns`), deployment (`06-deploy-app` + [`init-letsencrypt.sh`](../deploy/gcp/init-letsencrypt.sh)), verification (`07-verify`), and non-destructive teardown (`99-teardown`, preserves DNS zone & domain registration). |
| [`deploy/nginx/default.http.conf`](../deploy/nginx/default.http.conf), [`default.https.conf.template`](../deploy/nginx/default.https.conf.template) | Nginx SPA/PWA routing + dynamic Docker DNS proxy (`resolver 127.0.0.11`) for `/health`, `/api/*`, and opt-in `/mqtt`. |
