# System Overview

Smart Aquarium Control monitors water temperature, automates heating and lighting, and provides a web dashboard for remote monitoring and multi-user management.

## 1. Core Components

| Component | Stack | Role |
| --- | --- | --- |
| Device | ESP32, DS18B20, 2-channel relay, buzzer (C++ / PlatformIO) | Reads temperature, controls heater & lamp, runs local fail-safe & alarms |
| Backend | Node.js, Express 5, `pg` | Single entry point to the DB; handles auth, roles, validation, and offline alerts |
| Database & Auth | Supabase (PostgreSQL + Auth) | Persists data and manages user login |
| Frontend | React 19, Vite, Tailwind 4, React Router 7 | Web dashboard for monitoring, control, history, and alerts |

## 2. Architecture Diagram

```mermaid
flowchart LR
    subgraph AQ["Aquarium"]
        S["DS18B20"] --> E["ESP32"]
        E --> R1["Heater Relay"]
        E --> R2["Lamp Relay"]
        E --> B["Buzzer"]
    end

    subgraph SRV["Server"]
        BE["Express API"] -->|"SQL Pooler"| DB[("PostgreSQL")]
        BE -->|"getClaims"| AU["Supabase Auth"]
    end

    FE["React Dashboard"] -->|"REST + JWT"| BE
    FE -->|"Login"| AU
    E -->|"HTTP + Key"| BE
```

## 3. Core Design Rules

| Rule | Why |
| --- | --- |
| **All data goes through the backend** | Frontend and ESP32 never query PostgreSQL directly. RLS is enabled with no policies, `anon`/`authenticated` privileges are revoked, and the Supabase Data API is disabled (`503 PGRST002` on `/rest/v1` is expected). |
| **Heater safety lives on the ESP32** | If the sensor fails or water hits ≥ 36 °C, the ESP32 forces the heater OFF in any mode—even if Wi-Fi or the server is down. |
| **Polling, not push** | No SSE or WebSockets. The ESP32 uses HTTP long polling; the dashboard uses timed polling. |
| **Multi-tenant per aquarium** | Shared database schema isolated by `aquarium_id`. One aquarium = one ESP32 device and one `owner`. |
| **Locked contracts** | Endpoint paths, JSON keys, DB columns, env vars, NVS namespace (`aquarium`/`config`), and `localStorage` keys must stay stable for flashed devices. |

## 4. Roles & Permissions

Roles are calculated per request per aquarium (no global admin):

| Role | Who | Allowed Actions |
| --- | --- | --- |
| `owner` | Exactly 1 per aquarium (creator) | Full member rights + approve/reject join requests, remove members, register/rotate/revoke device, rename or delete aquarium |
| `member` | Approved by owner | Change configs, trigger *Feed Now*, view history & alerts, export CSV, view members & device status, leave aquarium |
| `viewer` | Any signed-in non-member | View dashboard & temperature chart, request to join |

## 5. Known Limitations

* **Feeder stub:** Dashboard and backend support feeder schedules and *Feed Now*, but the ESP32 firmware currently sends `feederStatus: "Idle"`.
* **RAM offline queue:** Offline telemetry is stored in RAM (`backlogQueue`) and is lost if power fails.
* **Transport security:** `http://` is for trusted LAN testing only. In HTTPS mode, the firmware uses `setInsecure()` (encrypted, no CA verification).
* **Single-instance cache:** Backend in-memory caches (JWT 30s, device key 5m, long-poll hub) assume a single backend instance.

## Related Docs

* **Start:** [README](../../README.md) | [Data Flow](data-flow.md)
* **Device:** [Hardware Spec](../device/hardware-spec.md) | [Firmware Setup](../device/firmware-setup.md)
* **Backend:** [API Reference](../backend/api-reference.md) | [Database Schema](../backend/database-schema.md)
* **Frontend & Ops:** [UI/UX Guide](../frontend/ui-ux-guide.md) | [Deployment](../deployment.md) | [Troubleshooting](../troubleshooting.md) | [Code Reference](../code-reference.md)
