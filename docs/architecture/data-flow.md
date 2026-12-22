# Telemetry & Control Data Flow

This document explains how data moves between the ESP32, backend, database, and dashboard.

## 1. Communication Summary

| Direction | Mechanism | Interval / Trigger |
| --- | --- | --- |
| ESP32 sensor read | Local non-blocking state machine | Every ~5.8 s |
| ESP32 → Backend (telemetry) | `POST /telemetry` | Every `pollFrequency` (1–60 s, default 30 s) **and immediately** on heater/lamp/feeder/alarm change |
| ESP32 → Backend (offline queue) | `POST /telemetry/backlog` | 20 readings per batch once backend is reachable |
| ESP32 ← Backend (config) | `GET /config?wait=20&v=<ver>` (long poll) | Continuous; backend holds up to 20 s (max 25 s) until config changes |
| Dashboard ← Backend | REST polling with JWT | Every 10 s (drops to 2.5 s for up to 90 s while waiting for a command) |

> `pollFrequency` (*Data Send Interval*) only controls how often telemetry is sent. It does **not** affect heater response speed or feeder execution.

## 2. Telemetry Flow (Sensor → Dashboard)

```mermaid
sequenceDiagram
    participant E as ESP32
    participant B as Backend
    participant DB as PostgreSQL
    participant F as Dashboard

    E->>E: Read sensor & control actuators
    E->>B: POST /telemetry
    B->>DB: Update device_state
    B->>DB: Insert history if needed
    B-->>E: 201 Created
    F->>B: GET /aquariums/:id
    B->>DB: Read state & config
    B-->>F: 200 JSON
```

**Backend history throttling:** To save storage, `telemetry_history` only inserts a row when:

1. Heater, lamp, or feeder state changes, OR
2. Temperature crosses `minTempThreshold` / `maxTempThreshold` (default `28–30 °C`), OR
3. At least ~60 seconds have passed since the last history entry (55 s with slack).

**ESP32 response handling:**

* `201`: Success.
* `4xx`: Treated as done (invalid payload/key is not retried in the backlog).
* `5xx` / timeout / Wi-Fi down: Queued in RAM backlog and retried after 3 s.

## 3. Control Flow (Dashboard → Relay & Feeder)

```mermaid
sequenceDiagram
    participant F as Dashboard
    participant B as Backend
    participant C as ESP32 Config Task
    participant L as ESP32 Loop

    C->>B: GET /config?wait=20&v=ver1
    F->>B: PATCH config or POST /feeder/trigger
    B->>B: Save DB & bump version
    B-->>F: 200 OK
    B-->>C: 200 New config (ver2)
    C->>C: Check Feed Now, save NVS & set flag
    L->>L: Apply heater, lamp & feeder
    C->>B: GET /config?wait=20&v=ver2
```

* `configVersion` uses `<serverBootId>.<counter>`. If the backend restarts, `serverBootId` changes so the ESP32 immediately pulls a fresh config.
* The ESP32 writes to NVS flash **only if the config actually changed** (`memcmp`).
* For **Feed Now**, `POST /api/aquariums/:id/feeder/trigger` updates `feeder_last_triggered_at` and wakes long-polling devices. The ESP32 compares `lastTriggeredAt` against NVS (`aquarium`/`feedTrig`), ignores triggers older than `300 s`, advances the SG90 servo by 1 slot (`20°`), and reports `feederStatus: "Active"` then `"Idle"`.
* While `configApplyPending` is true, telemetry pauses briefly so stale actuator states are not reported.

## 4. Offline Queue & RTC Timekeeping Flow

```mermaid
flowchart TD
    A["Every 500 ms"] --> B{"Due or changed?"}
    B -->|"No"| C{"Queue > 0?"}
    B -->|"Yes"| D{"POST OK?"}
    D -->|"Yes"| E["Update last status"]
    D -->|"No"| F["Push to RAM backlog"]
    C -->|"Yes"| G["Send 20-item batch"]
    C -->|"No"| H["Wait"]
```

* **Offline clock:** On boot and every `60 s` while Wi-Fi is down, the ESP32 seeds system time from the DS3231 RTC (`UTC`) so lamp/feeder schedules and `measuredAt` timestamps stay accurate offline. When NTP syncs, the RTC is updated automatically.
* **Capacity:** **120 readings** in RAM circular buffer. When full, the oldest entry is overwritten.
* **Deduplication:** Identical status (heater, lamp, feeder, event) within 60 s is skipped, covering ~2 hours offline.
* **Safe drain:** Slots are freed only **after** the backend responds (`201` or `400`). Duplicates are ignored via unique `(aquarium_id, recorded_at)`.

## 5. Online / Offline Detection

Both backend (checked every 30 s) and dashboard use the same threshold:

```text
online if (now - lastUpdated) <= max(60s, 3 * pollFrequency)
```

Exceeding this creates a **Device Offline** alert; the next telemetry packet triggers **Device Back Online**.

## Related Docs

* [README](../../README.md)
* [System Overview](system-overview.md)
* [Authentication & Authorization](auth-and-authorization.md)
* [Hardware Spec & Pinout](../device/hardware-spec.md)
* [Firmware Setup & Operation](../device/firmware-setup.md)
* [API Reference](../backend/api-reference.md)
* [Database Schema](../backend/database-schema.md)
* [Web App Architecture](../frontend/web-architecture.md)
* [Dashboard UI/UX Guide](../frontend/ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
