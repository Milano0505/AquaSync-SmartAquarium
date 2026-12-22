# System Overview

**Repository:** [github.com/Milano0505/WebDashboard-SmartAquarium](https://github.com/Milano0505/WebDashboard-SmartAquarium)

## 1. Project Description (Problem & Solution)

**Problem:** Keeping aquarium water at a safe temperature, maintaining daily lighting, and feeding fish on schedule manually requires constant attention. Temperature fluctuations, forgotten lights or feedings, or a stuck heater while nobody is home can stress or kill fish, and coordinating care among multiple caretakers lacks visibility and access control.

**Solution:** Smart Aquarium Control automates temperature, lighting, and feeding locally on an **ESP32** while giving users remote visibility, alerts, and multi-user management through a **React web dashboard** backed by **Express** and **Supabase PostgreSQL**:

* **Local automation & safety:** The ESP32 samples a DS18B20 probe, switches heater/lamp relays (`±1.0 °C` heater hysteresis, default `29 °C`) and an SG90 carousel feeder using RTC + NTP schedules, renders live status on an OLED, queues telemetry in RAM during outages, and enforces a hardware-side heater shutoff (`>= 36 °C` or sensor fault) regardless of network status.
* **Centralized backend & alerts:** Express validates all inputs, stores realtime state and throttled history, runs a background offline watchdog, and pushes config updates to ESP32 devices via HTTP long polling.
* **Multi-tenant access:** Users sign in with Supabase Auth and interact with aquariums under per-aquarium roles (`owner`, `member`, `viewer`).

## 2. Core Components

| Component | Stack | Role |
| --- | --- | --- |
| Device | ESP32, DS18B20, 2-channel relay, SG90 servo, DS3231 RTC, SSD1306 OLED, buzzer (C++ / PlatformIO) | Reads temperature, controls heater, lamp & feeder, displays local status, keeps offline time, runs fail-safe & alarms |
| Backend | Node.js, Express 5, `pg` | Single entry point to the DB; handles auth, roles, validation, and offline alerts |
| Database & Auth | Supabase (PostgreSQL + Auth) | Persists data and manages user login |
| Frontend | React 19, Vite, Tailwind 4, React Router 7 | Web dashboard for monitoring, control, history, and alerts |

## 3. Architecture Diagram

```mermaid
flowchart LR
    subgraph AQ["Aquarium (ESP32)"]
        S["DS18B20"] -->|"1-Wire"| E["ESP32"]
        E -->|"GPIO 18"| R1["Heater Relay"]
        E -->|"GPIO 19"| R2["Lamp Relay"]
        E -->|"GPIO 13"| SV["SG90 Feeder"]
        E <-->|"I2C 21/22"| IO["OLED + RTC"]
        E -->|"GPIO 5"| B["Buzzer"]
    end

    subgraph SRV["Backend & Data"]
        BE["Express 5 API"] -->|"SQL Pooler"| DB[("PostgreSQL")]
        BE -->|"getClaims"| AU["Supabase Auth"]
    end

    FE["React Dashboard"] -->|"REST + JWT"| BE
    FE -->|"Login"| AU
    E -->|"HTTP + Key"| BE
    E -.->|"NTP"| NTP["NTP Servers"]
```

## 4. Core Design Rules

| Rule | Why |
| --- | --- |
| **All data goes through the backend** | Frontend and ESP32 never query PostgreSQL directly. RLS is enabled with no policies, `anon`/`authenticated` privileges are revoked, and the Supabase Data API is disabled (`503 PGRST002` on `/rest/v1` is expected). |
| **Heater safety lives on the ESP32** | If the sensor fails or water hits ≥ 36 °C, the ESP32 forces the heater OFF in any mode—even if Wi-Fi or the server is down. |
| **Polling, not push** | No SSE or WebSockets. The ESP32 uses HTTP long polling; the dashboard uses timed polling. |
| **Multi-tenant per aquarium** | Shared database schema isolated by `aquarium_id`. One aquarium = one ESP32 device and one `owner`. |
| **Locked contracts** | Endpoint paths, JSON keys, DB columns, env vars, NVS namespace (`aquarium`/`config`), and `localStorage` keys must stay stable for flashed devices. |

## 5. Roles & Permissions

Roles are calculated per request per aquarium (no global admin). See [Authentication & Authorization](auth-and-authorization.md) for full token, session, and code-level details.

| Role | Who | Allowed Actions |
| --- | --- | --- |
| `owner` | Exactly 1 per aquarium (creator) | Full member rights + approve/reject join requests, remove members, register/rotate/revoke device, rename or delete aquarium |
| `member` | Approved by owner | Change configs, trigger *Feed Now*, view history & alerts, export CSV, view members & device status, leave aquarium |
| `viewer` | Any signed-in non-member | View dashboard & temperature chart, request to join |

## 6. Known Limitations

* **Local vs. dashboard alarm thresholds:** Dashboard Temperature Alerts use configurable `minTempThreshold`/`maxTempThreshold` (default `28–30 °C`), while the ESP32 OLED event banner uses fixed `<= 28 °C` / `>= 30 °C` limits and sounds the buzzer only below `28 °C`.
* **RAM offline queue:** Offline telemetry is stored in RAM (`backlogQueue`) and is lost if power fails.
* **Transport security:** `http://` is for trusted LAN testing only. In HTTPS mode, the firmware uses `setInsecure()` (encrypted, no CA verification).
* **Single-instance cache:** Backend in-memory caches (JWT 30s, device key 5m, long-poll hub) assume a single backend instance.

## Related Docs

* [README](../../README.md)
* [Telemetry & Control Data Flow](data-flow.md)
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
