# Code Reference

A concise map of the most important files, functions, and modules across **Backend**, **Device (ESP32)**, **Frontend**, and **Database**. Use `Ctrl+F` to jump to any file or function name.

## 1. Backend (`backend/`)

### Entry Point & Config

| File | Key Symbols | Responsibility |
| --- | --- | --- |
| [index.js](../backend/index.js) | `app`, `cors`, `startDeviceWatchdog()` | Express 5 entry point (default port `3000`). Configures CORS, `1mb` JSON limit, mounts `/api/health`, `/api/auth`, `/api/users`, `/api/aquariums`, `/api/hardware`, error handler, and starts offline watchdog. |
| [config/database.js](../backend/config/database.js) | `databasePool`, `queryDatabase()`, `runInTransaction()` | `pg.Pool` connection to Supabase Session pooler (`DB_POOL_MAX`, SSL, `NUMERIC` → JS `Number`, `BEGIN`/`COMMIT`/`ROLLBACK` helper). |
| [config/aquarium-repository.js](../backend/config/aquarium-repository.js) | `findAccessibleAquarium()`, `getAquariumById()`, `buildAquariumResponse()`, `getLightingAverageHours()` | Single place where per-aquarium roles (`viewer < member < owner`) are computed and enforced (`403` if insufficient). Supports `FOR UPDATE` row locking. |
| [config/default-aquarium.js](../backend/config/default-aquarium.js) | `createDefaultAquariumConfig()` | Returns safe default JSONB configs (Manual mode, Heater & Lamp OFF, `targetTemp: 29`, `28–30 °C` thresholds, `pollFrequency: 30`, `Asia/Jakarta`). |

### Middleware & Routes

| File | Key Symbols | Responsibility |
| --- | --- | --- |
| [middleware/auth.js](../backend/middleware/auth.js) | `requireUserAuth()`, `requireDeviceKey()`, `requireDeviceOwnsAquarium()`, `hashDeviceKey()` | Verifies Supabase JWT via `getClaims()` (30 s cache) and ESP32 `x-device-key` via SHA-256 hash lookup (5 min cache), locking each device key to its own aquarium. |
| [routes/hardware.js](../backend/routes/hardware.js) | `POST /telemetry`, `POST /telemetry/backlog`, `GET /config` | Handles live telemetry (throttled history writes, lighting usage, alerts), bulk backlog ingestion (`1–50` items), and config long polling (`wait` up to `25 s`). |
| [routes/aquariums.js](../backend/routes/aquariums.js) | `createConfigPatchHandler()`, `registerDevice()`, `createJoinDecisionHandler()`, `escapeCsvCell()` | Multi-tenant aquarium CRUD, join requests, member management, device registration/key rotation/revocation, config patches, *Feed Now*, history, CSV export, and notifications. |
| [routes/auth.js](../backend/routes/auth.js) | `POST /session`, `POST /password-changed` | Syncs Supabase login into `profiles` and logs password-change notifications. |
| [routes/users.js](../backend/routes/users.js) | `GET /:userId`, `PUT /:userId` | Self-only profile read and update (`fullName`, `photoUrl`). |

### Core Utilities (`backend/utils/`)

| File | Key Symbols | Responsibility |
| --- | --- | --- |
| [config-change-events.js](../backend/utils/config-change-events.js) | `getConfigVersion()`, `publishConfigChange()`, `waitForConfigChange()` | In-memory long-poll hub per aquarium (`<serverBootId>.<counter>`). Wakes waiting ESP32 requests immediately when config changes. |
| [device-watchdog.js](../backend/utils/device-watchdog.js) | `startDeviceWatchdog()`, `recordTelemetryReceived()`, `offlineThresholdSeconds()` | Checks every `30 s` whether devices missed `max(60s, 3 × pollFrequency)` and emits **Device Offline** alerts. |
| [config-validation.js](../backend/utils/config-validation.js) | `configFieldRules`, `validateTemperatureThresholds()`, `calculateScheduleDurationHours()` | Validates ranges, allowed enums, `hh:mm AM/PM` schedules, and IANA timezones before DB writes. |
| [telemetry-changes.js](../backend/utils/telemetry-changes.js) | `detectTelemetryChanges()`, `refreshNextRecordChanges()` | Computes `changes[]` (`heater`, `led`, `feeder`, `temp` ≥ `0.5 °C`, `system`) for Data History filters, including recalculation after backlog inserts. |
| [access-roles.js](../backend/utils/access-roles.js) | `hasMinimumRole()`, `isValidAquariumId()`, `isUuid()` | Role rank check (`viewer < member < owner`) and ID format guards. |
| [notification-records.js](../backend/utils/notification-records.js) | `addAquariumNotification()`, `addUserNotification()`, `VISIBLE_NOTIFICATION_CONDITION` | Inserts deduplicated aquarium alerts and user-scoped notifications. |
| [rate-limiters.js](../backend/utils/rate-limiters.js) | `authRateLimiter`, `userApiRateLimiter` | Express rate limits (`100` / 15 min for auth; `2000` / 15 min for user APIs). |
| [ttl-cache.js](../backend/utils/ttl-cache.js) | `createTtlCache()` | Lightweight in-memory TTL cache with generation-safe invalidation (used for JWT and device key caches). |
| [profile-photo-validation.js](../backend/utils/profile-photo-validation.js) | `isValidProfilePhotoUrl()` | Validates JPEG data URLs (≤ 180 KB, checks `FF D8 FF` magic bytes) or `http(s)` URLs. |

---

## 2. Device Firmware (`device/`)

All firmware logic lives in [device/src/main.cpp](../device/src/main.cpp) (configured by [platformio.ini](../device/platformio.ini) with `OneWire`, `DallasTemperature`, `ArduinoJson`, `RTClib`, `Adafruit GFX Library`, `Adafruit SSD1306`, `ESP32Servo`, and [secrets.example.h](../device/include/secrets.example.h)).

### Data Structures

* `DashboardConfig` — Active control settings including up to 12 feeder schedules (saved as a raw struct blob to NVS `aquarium`/`config`).
* `DeviceStatus` — Latest sensor reading, heater/lamp/feeder states, and active alarm `event`.
* `BacklogReading` — Single offline queue slot (`measuredAt`, `temperature`, heater/lamp/feeder states, `event`) inside `backlogQueue[120]`.
* `FeederPhase` — Non-blocking servo state machine (`FEED_IDLE`, `FEED_MOVING`, `FEED_SETTLING`).

### Core Functions by Role

| Area | Functions | Behavior |
| --- | --- | --- |
| **Boot & Main Loop (Core 1)** | `setup()`, `loop()`, `relayDrive()`, `initRelayPin()` | Releases relays OFF (`INPUT` high-Z for active-LOW), initializes I2C (OLED + RTC), servo PWM, DS18B20, restores NVS config, starts Wi-Fi and Core 0 tasks, enables `enableLoopWDT()`. |
| **Cross-Core Sync** | `LockGuard`, `getConfigSnapshot()`, `getStatusSnapshot()` | RAII spinlock (`portENTER_CRITICAL`) snapshot copies shared safely between Core 0 and Core 1; `configApplyPending` and `feedNowRequested` signal Core 1. |
| **Temperature & Heater** | `updateTempSensorAndHeater()`, `applyHeaterControl()`, `setHeaterRelay()` | Non-blocking DS18B20 state machine (`5 s` interval + `800 ms` conversion). Forces heater OFF on `NAN` or `>= 36.0 °C`; `±1.0 °C` hysteresis in auto mode (default target `29 °C`); local danger events at `<= 28.0 °C` / `>= 30.0 °C`. |
| **Lighting & Time (RTC + NTP)** | `applyLampControl()`, `isMinuteInSchedule()`, `applyTimezone()`, `seedSystemTimeFromRtc()`, `syncRtcFromNtpIfNeeded()`, `updateWifiTime()` | Seeds UTC time from DS3231 (`0x68`) offline, updates RTC on NTP sync via `onNtpSynced()`, maps 25 POSIX timezones, supports overnight lamp schedules. |
| **Servo Feeder (SG90)** | `loadFeederState()`, `saveFeederState()`, `startFeeding()`, `feederBeginMove()`, `updateFeeder()`, `applyFeederControl()`, `handleFeedTrigger()` | Advances 18-slot carousel by 1 slot (`20°` / `201 µs`) smoothly at `500 µs/s`, reverses at endpoints, persists `homeUs`/`pos` in NVS (`feeder`), handles up to 12 daily schedules and *Feed Now* (`aquarium`/`feedTrig`, `300 s` max age). |
| **OLED Display** | `showBootMessage()`, `updateDisplay()` | Renders time, Wi-Fi/API or offline-since timestamp, large temperature, target/mode, actuator states, and inverted alarm banner on SSD1306 (`0x3C`) every `1 s`. |
| **Serial Calibration & Relay Test** | `handleFeederCalibrationSerial()`, `runFeederCalCommand()`, `runRelayTestCommand()`, `updateRelayTest()` | 115200-baud Serial CLI for servo alignment (`?`, `+`, `-`, `]`, `[`, `h`, `n`, `b`, `r`, `g`, `f`) and time-limited relay polarity testing (`t18on`/`off`, `t19on`/`off`, `t18l`/`h`, `t19l`/`h`, `tstop`). |
| **Alarms & Persistence** | `setAlarmEvent()`, `updateBuzzer()`, `loadConfigFromFlash()`, `storeConfigAndSaveToFlash()` | 150 ms/1 s buzzer pulse when water temp `< 28.0 °C`; writes NVS (`aquarium`/`config`) only when `memcmp` detects changes. |
| **Networking (Core 0)** | `configLongPollTask()`, `fetchConfigFromBackend()`, `telemetryTask()`, `sendTelemetry()`, `sendHttpRequest()` | Long-polls `/config?wait=20&v=<ver>` and posts telemetry on state change (heater/lamp/feeder/event) or every `pollFrequency` seconds with `x-device-key`. |
| **Offline Buffer** | `enqueueBacklogReading()`, `sendBacklogBatch()` | Circular buffer (`backlogHeadIndex`, `backlogSize`) overwriting oldest when full; sends 20 items/batch and frees slots only after backend confirmation. |
| **Watchdog & Recovery** | `restartIfNetworkTasksStalled()`, `getAbnormalBootReason()` | Restarts ESP32 (relays OFF via `relayDrive()`) if Core 0 heartbeats stall `> 120 s`; uses `RTC_NOINIT_ATTR` marker and reports abnormal resets once. |

---

## 3. Frontend (`frontend/src/`)

### Core Plumbing

| File | Key Symbols | Responsibility |
| --- | --- | --- |
| [App.jsx](../frontend/src/App.jsx) | `ProtectedRoute`, `AppRoutes` | Route tree, auth guard, viewer redirects (`/history`, `/notifications` → `/dashboard`), and global notification hooks. |
| [api/backendApi.js](../frontend/src/api/backendApi.js) | `requestRaw()`, `loginWithEmail()`, `registerAccount()`, REST helpers | Single gateway for all backend calls. Attaches `Authorization: Bearer <JWT>`, translates auth errors, and dispatches `sa:unauthorized` on `401`. |
| [supabaseAuth.js](../frontend/src/supabaseAuth.js) | `supabaseAuth` | Supabase client restricted to authentication (`persistSession`, `autoRefreshToken`). |
| [context/AuthContext.jsx](../frontend/src/context/AuthContext.jsx) | `AuthProvider`, `useAuth()` | Holds signed-in user, aquarium list, active aquarium (`sa_active_aquarium`), and derived role flags (`canControlAquarium`, `isViewer`). |

### Pages, Hooks & Key Components

| File | Responsibility |
| --- | --- |
| [pages/Dashboard.jsx](../frontend/src/pages/Dashboard.jsx) | Overview, Temperature, Lighting, and Feeder tabs; `10 s` polling (`2.5 s` fast refresh up to `90 s` while waiting for commands) and online check. |
| [pages/DataHistory.jsx](../frontend/src/pages/DataHistory.jsx) | Paginated history (up to 500 records), `changes` filters, text search, and CSV download. |
| [pages/Notifications.jsx](../frontend/src/pages/Notifications.jsx) | Alert feed with read/unread filter, mark-all-read, and per-user dismiss. |
| [pages/Aquariums.jsx](../frontend/src/pages/Aquariums.jsx) + [components/aquariums/](../frontend/src/components/aquariums/MyAquariums.jsx) | Directory (`All Aquariums`) and management (`My Aquariums`: create, join requests, members, device registration & key rotation). |
| [pages/Configuration.jsx](../frontend/src/pages/Configuration.jsx) | Profile/photo/password, system settings (`pollFrequency`, timezone, unit), browser alert toggle, and About tab. |
| [pages/Login.jsx](../frontend/src/pages/Login.jsx) & [pages/Register.jsx](../frontend/src/pages/Register.jsx) | Email/password sign-in and account registration with optional profile photo. |
| [hooks/useBrowserNotifications.js](../frontend/src/hooks/useBrowserNotifications.js) & [hooks/useUnreadNotificationCount.js](../frontend/src/hooks/useUnreadNotificationCount.js) | Background polling (`15 s` / `10 s`) for browser Notification API pop-ups and sidebar unread badge. |
| [components/UiKit.jsx](../frontend/src/components/UiKit.jsx), [AppLayout.jsx](../frontend/src/components/AppLayout.jsx), [ErrorBoundary.jsx](../frontend/src/components/ErrorBoundary.jsx) | Shared UI primitives, responsive navigation shell, and render-crash fallback UI. |
| [utils/displayFormatters.js](../frontend/src/utils/displayFormatters.js) & [utils/profilePhoto.js](../frontend/src/utils/profilePhoto.js) | °C/°F display conversion and client-side image validation/JPEG compression. |

---

## 4. Database (`backend/supabase/migrations/`)

Six SQL migrations define the 10-table schema (see [Database Schema](backend/database-schema.md) for full details):

* [20261028000000_init.sql](../backend/supabase/migrations/20261028000000_init.sql) — Core tables, `on_auth_user_created` & `on_aquarium_created` triggers, RLS enabled (no policies), `anon`/`authenticated` revoked.
* [20261028040017_viewer_monitoring.sql](../backend/supabase/migrations/20261028040017_viewer_monitoring.sql) — Legacy `monitoring_public` column (later dropped).
* [20261028041718_one_device_per_aquarium.sql](../backend/supabase/migrations/20261028041718_one_device_per_aquarium.sql) — Unique constraint limiting 1 device per aquarium.
* [20261103000000_telemetry_changes.sql](../backend/supabase/migrations/20261103000000_telemetry_changes.sql) — `changes text[]` column and historical backfill.
* [20261103010000_function_search_path.sql](../backend/supabase/migrations/20261103010000_function_search_path.sql) — Locks `search_path = ''` on `create_device_state()`.
* [20261123000000_multi_tenant.sql](../backend/supabase/migrations/20261123000000_multi_tenant.sql) — `aquarium_one_owner` unique index, `aquarium_join_requests` table, removes global admin role.

## Related Docs

* [README](../README.md)
* [System Overview](architecture/system-overview.md)
* [Telemetry & Control Data Flow](architecture/data-flow.md)
* [Authentication & Authorization](architecture/auth-and-authorization.md)
* [Hardware Spec & Pinout](device/hardware-spec.md)
* [Firmware Setup & Operation](device/firmware-setup.md)
* [API Reference](backend/api-reference.md)
* [Database Schema](backend/database-schema.md)
* [Web App Architecture](frontend/web-architecture.md)
* [Dashboard UI/UX Guide](frontend/ui-ux-guide.md)
* [Deployment Guide](deployment.md)
* [Troubleshooting Guide](troubleshooting.md)
