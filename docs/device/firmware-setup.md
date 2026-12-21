# Firmware Setup & Operation

All ESP32 firmware lives in a single file: `device/src/main.cpp` (~710 lines), built with **PlatformIO** (`esp32dev`, Arduino framework, 115200 baud).

## 1. Quick Setup & Flashing

1. **Register the device in the dashboard:** Go to **Aquariums → My Aquariums**, create an aquarium (or open an existing one), register a device, and copy the **Aquarium ID** and **Device Key** (shown once).
2. **Create `secrets.h`:**

    ```bash
    cp device/include/secrets.example.h device/include/secrets.h
    ```

    Fill in `WIFI_SSID` (2.4 GHz), `WIFI_PASSWORD`, `API_BASE_URL` (LAN IP locally, Render HTTPS URL in prod, no `/api`), `AQUARIUM_ID`, and `DEVICE_KEY`. Never commit `secrets.h`.

3. **Build, flash, and monitor:**

    ```bash
    pio run -d device                 # compile
    pio run -d device -t upload       # flash via USB
    pio device monitor -d device      # serial monitor (115200)
    ```

> [!NOTE]
> C/C++ IntelliSense errors in VS Code usually happen when opening the repo root instead of `device/`. They do not affect compilation.

## 2. Dual-Core Architecture

HTTP calls block for 5–25 seconds when networks stall, so networking is isolated on Core 0 while real-time control runs on Core 1:

```mermaid
flowchart LR
    subgraph C1["Core 1 (Control)"]
        L1["Sensor & Heater"] --> L2["Lamp & Buzzer"]
        L2 --> L3["Watchdog Check"]
    end

    subgraph C0["Core 0 (Network)"]
        T1["Config Long Poll"]
        T2["Telemetry & Backlog"]
    end

    SH[("Shared State")]
    NVS[("NVS Flash")]

    C1 <--> SH
    C0 <--> SH
    T1 --> NVS
```

* **Synchronization:** `currentConfig` and `currentStatus` are protected by a spinlock (`portENTER_CRITICAL` via `runLocked()`). Readers copy snapshots (`getConfigSnapshot()`, `getStatusSnapshot()`) so locks stay brief.
* **Apply Flag:** `configLongPollTask` sets `volatile bool configApplyPending = true`; `loop()` applies heater and lamp changes immediately.

## 3. Core Embedded Features

### Non-Blocking Temperature Sensing

`tempSensor.setWaitForConversion(false)` drives a `millis()` state machine (safe across 49.7-day rollover):

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Converting: Every 5s
    Converting --> Idle: After 800ms
```

Total cycle is ~5.8 s. Readings of `−127 °C` or `85.0 °C` become `NAN`.

### Heater Control & Fail-Safe

```mermaid
flowchart TD
    A{"OK & < 36°C?"} -->|"No"| B["Heater OFF + Alarm"]
    A -->|"Yes"| C{"Auto Mode?"}
    C -->|"No"| D["Follow Manual"]
    C -->|"Yes"| E{"< Target - 0.5?"}
    E -->|"Yes"| F["Heater ON"]
    E -->|"No"| G{">= Target + 0.5?"}
    G -->|"Yes"| H["Heater OFF"]
    G -->|"No"| I["Hold State"]
```

* **Fail-safe priority:** `NAN` or `>= 36.0 °C` always forces the heater OFF, overriding Manual mode.
* **Hysteresis (±0.5 °C):** Prevents rapid relay chatter around `targetTemp`.
* **Threshold alarms:** `> maxTemp` (`Temperature too high`) and `< minTemp` (`Temperature too low`) trigger the buzzer and alert without overriding heater logic unless the 36 °C cutoff is reached.

### Lamp Schedule & NTP Time

* No hardware RTC is used. Time syncs via NTP (`pool.ntp.org`, `time.google.com`) using a built-in table of **25 POSIX timezones** (including `Asia/Jakarta`, `Asia/Makassar`, `Asia/Jayapura`).
* Automatic schedules support **overnight ranges** (e.g., `06:00 PM` to `06:00 AM`). Until NTP syncs (epoch ≥ `1700000000`), automatic lighting stays OFF.

### NVS Flash Persistence

* Config is saved in NVS (`Preferences`, namespace `aquarium`, key `config`) **only when changed** (`memcmp`) to reduce flash wear.
* On boot, relays are initialized OFF first, then the last saved config is restored so the device operates even without Wi-Fi.

### Offline Circular Buffer (`backlogQueue`)

* Stores up to **120 readings** in RAM (~6.2 KB) using `backlogHeadIndex` and `backlogSize`.
* Overwrites the oldest entry when full; skips duplicate states within 60 s (~2 hours offline capacity).
* Drains in **20-item batches** (`POST /telemetry/backlog`); slots are freed only after backend confirmation.

### Watchdog & Restart Reporting

* **Loop WDT:** `enableLoopWDT()` resets the ESP32 if `loop()` hangs.
* **Network Stall Watchdog:** If either Core 0 task stops updating its heartbeat for **> 120 s**, `loop()` writes a marker to `RTC_NOINIT_ATTR`, turns both relays OFF, and calls `ESP.restart()`.
* **Abnormal Boot Report:** Watchdog resets, crashes (`panic`), brownouts, and network stalls are reported once in the next telemetry packet (`bootReason`, `bootedAt`) so the dashboard logs a **Device Restarted** alert.

## 4. Key Constants

| Constant | Value | Meaning |
| --- | --- | --- |
| `HEATER_HYSTERESIS_C` | `0.5` °C | Auto heater deadband |
| `HEATER_CUTOFF_C` | `36.0` °C | Hard safety shutoff |
| `TEMP_READ_INTERVAL_MS` | `5000` ms | Pause between sensor reads |
| `TEMP_SENSOR_CONVERSION_MS` | `800` ms | DS18B20 12-bit conversion wait |
| `CONFIG_LONG_POLL_WAIT_S` | `20` s | Backend long-poll hold duration |
| `BACKLOG_MAX_READINGS` | `120` | Offline RAM queue size |
| `BACKLOG_BATCH_SIZE` | `20` | Readings per backlog POST |
| `NETWORK_TASK_STALL_TIMEOUT_MS` | `120000` ms | Network stall auto-restart timeout |

## 5. Serial Troubleshooting

| Serial Output | Cause & Fix |
| --- | --- |
| `[TEMP] DS18B20 sensors found: 0` | Wrong GPIO (must be 4), missing 4.7 kΩ pull-up, or loose wire |
| `[API] ... failed (HTTP -1)` | Backend unreachable. Check LAN IP, port, firewall, and 2.4 GHz Wi-Fi |
| `HTTP 401` | Invalid, rotated, or revoked `DEVICE_KEY`—update `secrets.h` and reflash |
| `HTTP 403` | `AQUARIUM_ID` does not match the device key's aquarium |
| `Timezone ... is not in the firmware list` | Pick one of the 25 supported timezones in dashboard System settings |
| Relay works backwards | Your module is active HIGH—swap `RELAY_LEVEL_ON` and `RELAY_LEVEL_OFF` |

## Related Docs

* [README](../../README.md)
* [System Overview](../architecture/system-overview.md)
* [Telemetry & Control Data Flow](../architecture/data-flow.md)
* [Authentication & Authorization](../architecture/auth-and-authorization.md)
* [Hardware Spec & Pinout](hardware-spec.md)
* [API Reference](../backend/api-reference.md)
* [Database Schema](../backend/database-schema.md)
* [Web App Architecture](../frontend/web-architecture.md)
* [Dashboard UI/UX Guide](../frontend/ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
