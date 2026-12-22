# Firmware Setup & Operation

All ESP32 firmware lives in a single file: `device/src/main.cpp`, built with **PlatformIO** (`esp32dev`, Arduino framework, 115200 baud). Library dependencies (`OneWire`, `DallasTemperature`, `ArduinoJson`, `RTClib`, `Adafruit GFX Library`, `Adafruit SSD1306`, `ESP32Servo`) are declared in `device/platformio.ini`.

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

HTTP calls block when networks stall, so networking is isolated on Core 0 while real-time control, servo motion, Serial calibration, and I2C access (OLED + RTC) run exclusively on Core 1:

```mermaid
flowchart LR
    subgraph C1["Core 1 (Control & I2C)"]
        L1["Sensor & Heater"] --> L2["Lamp & Feeder"]
        L2 --> L3["OLED, RTC & Serial"]
        L3 --> L4["Watchdog & Buzzer"]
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
    L2 --> NVS
```

* **Synchronization:** `currentConfig` and `currentStatus` are protected by a spinlock (`portENTER_CRITICAL` via RAII `LockGuard`). Readers copy snapshots (`getConfigSnapshot()`, `getStatusSnapshot()`) so locks stay brief.
* **Apply Flag:** `configLongPollTask` updates `feedNowRequested` and sets `volatile bool configApplyPending = true`; `loop()` applies heater, lamp, and feeder changes immediately before clearing the flag.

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

### Heater Control, Fail-Safe & Local Alarms

```mermaid
flowchart TD
    A{"OK & < 36°C?"} -->|"No"| B["Heater OFF + Alarm"]
    A -->|"Yes"| C{"Auto Mode?"}
    C -->|"No"| D["Follow Manual"]
    C -->|"Yes"| E{"< Target - 1.0?"}
    E -->|"Yes"| F["Heater ON"]
    E -->|"No"| G{">= Target + 1.0?"}
    G -->|"Yes"| H["Heater OFF"]
    G -->|"No"| I["Hold State"]
```

* **Fail-safe priority:** `NAN` or `>= 36.0 °C` always forces the heater OFF, overriding Manual mode.
* **Hysteresis (`±1.0 °C`):** Default target is `29.0 °C` (auto heater ON `< 28.0 °C`, OFF `>= 30.0 °C`).
* **Local danger range & buzzer:** Firmware sets `event` to `"Temperature too low"` at `<= 28.0 °C` and `"Temperature too high"` at `>= 30.0 °C` (shown inverted on OLED and sent in telemetry). The local buzzer beeps (150 ms ON / 850 ms OFF) when temperature is `< 28.0 °C`. Dashboard/backend Temperature Alerts still evaluate the configured `minTempThreshold`/`maxTempThreshold` (default `28–30 °C`).

### Automated Feeder (SG90 18-Slot Carousel)

* **Motion:** Each feeding advances the rotor by exactly **1 slot** (`360° / 18 = 20°`, `201 µs` default step) at `500 µs/s`, waits `500 ms` (`FEEDER_SETTLE_MS`), and detaches PWM. At either servo pulse limit, direction reverses smoothly without jumping back to home.
* **Schedules (`AUTOMATIC` mode):** Reads up to `12` active daily times (`hh:mm AM/PM`) from `feederConfig.schedules` and triggers once per day/minute (`lastFeedScheduleKey`).
* **Feed Now (`MANUAL` mode):** Watches `feederConfig.lastTriggeredAt` and stores the last processed timestamp in NVS (`aquarium`/`feedTrig`). Commands older than `300 s` (`FEED_NOW_MAX_AGE_S`) or already present on first boot are ignored; fresh triggers run immediately and report `feederStatus: "Active"` then `"Idle"`.

### RTC DS3231, NTP & Offline Timekeeping

* On boot, `seedSystemTimeFromRtc()` loads UTC time from the DS3231 (`0x68`) if valid and power was not lost, allowing lamp and feeder schedules to run before Wi-Fi connects.
* When NTP syncs (`pool.ntp.org`, `time.google.com`) using the built-in **25 POSIX timezones** table, `onNtpSynced()` triggers `rtc.adjust()` in `loop()`.
* While Wi-Fi is disconnected, `updateWifiTime()` refreshes system time from the RTC every `60 s` and records `wifiOffSinceEpoch` for the OLED display (`Off sejak HH:MM`).
* Automatic lamp schedules support **overnight ranges** (e.g., `06:00 PM` to `06:00 AM`).

### OLED Status Display (SSD1306 128×64)

Refreshed every `1 s` on I2C `0x3C`:

* **Top bar:** Local time (`HH:MM`) plus `WiFi:OK/-- API:OK/--`, or `Off sejak HH:MM` while Wi-Fi is down.
* **Middle:** Large live temperature (`ERR` on sensor fault), target temperature, heater mode (`AUTO`/`MANUAL`), heater/lamp states, and feeder state/mode.
* **Bottom bar:** `Status normal`, or an inverted alert banner showing `currentStatus.event`.

### Serial Monitor Calibration & Relay Test

Connect at **115200 baud** (send commands with Enter):

| Command | Purpose |
| --- | --- |
| `?` | Show calibration/test help and current servo status |
| `+` / `-` | Nudge servo `+5` / `-5 µs` (coarse) |
| `]` / `[` | Nudge servo `+1` / `-1 µs` (fine) |
| `h` | Save current pulse as `HOME` (slot 0 aligned with outlet) |
| `n` / `b` / `r` | Step forward (`n`) or back (`b`/`r`) by 1 slot (`20°`) |
| `g <us>` | Move toward pulse `<us>` (clamped to max 1 slot per command) |
| `f` | Run a 1-slot test feed (same as *Feed Now*) |
| `t18on` / `t18off` / `t19on` / `t19off` | Pause auto control and test heater (`GPIO 18`) or lamp (`GPIO 19`) relay |
| `t18l` / `t18h` / `t19l` / `t19h` | Drive pin directly `LOW`/`HIGH` to check relay module polarity |
| `tstop` | Exit relay test mode and restore normal control |

Relay test safety: automatically turns relays OFF and exits after **10 s** of relay ON, **60 s** of inactivity, or if water reaches `>= 36.0 °C`.

### NVS Flash Persistence

* **Config (`aquarium`/`config`):** Saved only when changed (`memcmp`) to reduce flash wear. Restored on boot after relays are initialized OFF.
* **Feed Now guard (`aquarium`/`feedTrig`):** Stores the last seen `lastTriggeredAt` timestamp to avoid duplicate feeds across restarts.
* **Feeder state (`feeder`/`homeUs`, `feeder`/`pos`):** Persists calibrated home pulse and current carousel slot.

### Offline Circular Buffer (`backlogQueue`)

* Stores up to **120 readings** in RAM using `backlogHeadIndex` and `backlogSize` (including `feederActive`).
* Overwrites the oldest entry when full; skips duplicate states within 60 s (~2 hours offline capacity).
* Drains in **20-item batches** (`POST /telemetry/backlog`); slots are freed only after backend confirmation.

### Watchdog & Restart Reporting

* **Loop WDT:** `enableLoopWDT()` resets the ESP32 if `loop()` hangs.
* **Network Stall Watchdog:** If either Core 0 task stops updating its heartbeat for **> 120 s**, `loop()` writes a marker to `RTC_NOINIT_ATTR`, turns both relays OFF via `relayDrive()`, and calls `ESP.restart()`.
* **Abnormal Boot Report:** Watchdog resets, crashes (`panic`), brownouts, and network stalls are reported once in the next telemetry packet (`bootReason`, `bootedAt`) so the dashboard logs a **Device Restarted** alert.

## 4. Key Constants

| Constant | Value | Meaning |
| --- | --- | --- |
| `HEATER_HYSTERESIS_C` | `1.0` °C | Auto heater deadband (target `29 °C`: ON `< 28`, OFF `>= 30`) |
| `HEATER_CUTOFF_C` | `36.0` °C | Hard safety shutoff |
| `TEMP_DANGER_LOW_C` / `HIGH_C` | `28.0` / `30.0` °C | Local OLED/event danger thresholds (buzzer `< 28.0 °C`) |
| `TEMP_READ_INTERVAL_MS` | `5000` ms | Pause between sensor reads |
| `TEMP_SENSOR_CONVERSION_MS` | `800` ms | DS18B20 12-bit conversion wait |
| `CONFIG_LONG_POLL_WAIT_S` | `20` s | Backend long-poll hold duration |
| `FEEDER_SLOT_COUNT` / `STEP_US` | `18` / `201.0` µs | 18-slot carousel geometry (20° per slot) |
| `FEED_NOW_MAX_AGE_S` | `300` s | Stale *Feed Now* commands older than this are ignored |
| `BACKLOG_MAX_READINGS` | `120` | Offline RAM queue size |
| `BACKLOG_BATCH_SIZE` | `20` | Readings per backlog POST |
| `NETWORK_TASK_STALL_TIMEOUT_MS` | `120000` ms | Network stall auto-restart timeout |

## 5. Serial Troubleshooting

| Serial Output | Cause & Fix |
| --- | --- |
| `[TEMP] DS18B20 sensors found: 0` | Wrong GPIO (must be 4), missing 4.7 kΩ pull-up, or loose wire |
| `[OLED] NOT FOUND` / `[RTC] NOT FOUND` | Check SDA (`GPIO 21`), SCL (`GPIO 22`), 3.3 V/GND, and I2C addresses (`0x3C` / `0x68`) |
| `[API] ... failed (HTTP -1)` | Backend unreachable. Check LAN IP, port, firewall, and 2.4 GHz Wi-Fi |
| `HTTP 401` | Invalid, rotated, or revoked `DEVICE_KEY`—update `secrets.h` and reflash |
| `HTTP 403` | `AQUARIUM_ID` does not match the device key's aquarium |
| `Timezone ... is not in the firmware list` | Pick one of the 25 supported timezones in dashboard System settings |
| Relay works backwards or won't turn OFF | Test polarity with `t18l`/`t18h`/`tstop`; set `RELAY_ACTIVE_HIGH = true` for active-HIGH modules |
| Feeder slot misaligned with outlet | Open Serial Monitor (`115200`), use `+`/`-`/`]`/`[` to align, then press `h` to save HOME |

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
