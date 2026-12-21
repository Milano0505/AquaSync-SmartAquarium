# Hardware Specification & Pinout

Pin assignments and relay logic levels below are verified from `device/src/main.cpp`.

> [!IMPORTANT]
> The repository defines **GPIO pins and active-LOW relay logic**. External parts (4.7 kΩ resistor, active buzzer, relay module type, fuses) reflect standard wiring—verify them against your physical circuit.

## 1. Bill of Materials

| Component | Purpose | Notes |
| --- | --- | --- |
| **ESP32 DevKit** (`esp32dev`) | Main controller (Wi-Fi 2.4 GHz, dual-core) | Firmware uses ~74% flash |
| **DS18B20** (waterproof probe) | Digital water temperature sensor (1-Wire) | −55 to +125 °C, ±0.5 °C accuracy (−10 to +85 °C) |
| **4.7 kΩ resistor** | 1-Wire pull-up resistor | Connects DS18B20 data pin (DQ) to 3.3 V |
| **2-Channel Relay Module** | Switches AC heater and lamp | **Active LOW** (`LOW` = ON, `HIGH` = OFF) |
| **Active Buzzer** | Local alarm sound | Driven with 150 ms HIGH pulse every 1 s |
| **Aquarium Heater & Lamp** | AC loads | Wired through relay **NO (Normally Open)** contacts |
| **5 V Power Supply** | Powers ESP32 and relay coils | Must be stable to avoid brownout resets |

## 2. GPIO Pinout

| Function | GPIO | Direction | Active Level | Constant in Code |
| --- | --- | --- | --- | --- |
| DS18B20 Data (1-Wire) | **4** | Bidirectional | 1-Wire bus | `PIN_TEMP_SENSOR_DATA` |
| Heater Relay | **18** | Output | **LOW** = ON | `PIN_RELAY_HEATER` |
| Lamp Relay | **19** | Output | **LOW** = ON | `PIN_RELAY_LAMP` |
| Alarm Buzzer | **5** | Output | **HIGH** = Sound | `PIN_BUZZER` |

## 3. Wiring Schematic

```text
                 5V POWER SUPPLY (USB / Adapter)
                     │               │
                     │ 5V            │ GND
 ┌───────────────────┴───────────────┴─────────────────────┐
 │                      ESP32 DevKit                       │
 │                                                         │
 │  3V3 ─────────────┬──────────────┐                      │
 │                   │              │                      │
 │               [ 4.7 kΩ ]         │ VDD                  │
 │                   │              │                      │
 │  GPIO 4  ─────────┴─────────────►│ DQ  ┌──────────────┐ │
 │  GND ────────────────────────────│ GND │   DS18B20    │ │
 │                                        └──────────────┘ │
 │  GPIO 18 ──────────► IN1 ┐                              │
 │  GPIO 19 ──────────► IN2 ├─ 2-CH RELAY (Active LOW)     │
 │  5V (VIN) ─────────► VCC │                              │
 │  GND ──────────────► GND ┘                              │
 │                                                         │
 │  GPIO 5  ──────────► (+) ACTIVE BUZZER (-) ── GND       │
 └─────────────────────────────────────────────────────────┘

 AC LOAD SIDE (isolated by relay contacts):

   Live (L) ──► [FUSE] ──► RELAY1 COM ──[NO]──► HEATER ──┐
   Live (L) ──► [FUSE] ──► RELAY2 COM ──[NO]──► LAMP   ──┤
   Neutral (N) ──────────────────────────────────────────┴──► N
```

```mermaid
flowchart TB
    PSU["5V Power"] --> ESP["ESP32"]
    PSU --> RLY["2-Ch Relay"]
    ESP -->|"GPIO 18"| RLY
    ESP -->|"GPIO 19"| RLY
    ESP ---|"GPIO 4"| DS["DS18B20"]
    PU["4.7k Pull-up"] ---|"3.3V"| DS
    ESP -->|"GPIO 5"| BZ["Buzzer"]
    RLY -->|"NO 1"| HT["Heater AC"]
    RLY -->|"NO 2"| LP["Lamp AC"]
```

## 4. Component Behavior & Safety

* **DS18B20 Invalid Readings:** Both `−127 °C` (disconnected) and `85.0 °C` (power-on default) are rejected as `NAN` and trigger a `Sensor error`.
* **Glitch-Free Relay Boot (`initRelayPin`):** Firmware writes `HIGH` (OFF) **before** calling `pinMode(OUTPUT)` so relays do not momentarily click ON during boot.
* **Normally Open (NO) Contacts:** If the ESP32 loses power or resets, relay contacts stay physically open, keeping heater and lamp OFF.
* **Buzzer Pattern:** Beeps 150 ms ON / 850 ms OFF whenever an alarm is active. Note that GPIO 5 is an ESP32 strapping pin and may chirp briefly on boot.
* **Electrical Safety:** Always disconnect AC mains before wiring. Use properly rated relay contacts and a fuse on the live wire, and keep electronics away from water splashes.

## 5. Pre-Power Checklist

* [ ] Pins match GPIO 4 (sensor), 18 (heater), 19 (lamp), 5 (buzzer).
* [ ] 4.7 kΩ pull-up resistor is installed between DS18B20 DQ and 3.3 V.
* [ ] Relay module is confirmed **active LOW** (or invert `RELAY_LEVEL_ON`/`OFF` in code).
* [ ] AC loads use **NO** contacts with an inline fuse.
* [ ] Wi-Fi router broadcasts **2.4 GHz**.

## Related Docs

* [README](../../README.md)
* [System Overview](../architecture/system-overview.md)
* [Telemetry & Control Data Flow](../architecture/data-flow.md)
* [Authentication & Authorization](../architecture/auth-and-authorization.md)
* [Firmware Setup & Operation](firmware-setup.md)
* [API Reference](../backend/api-reference.md)
* [Database Schema](../backend/database-schema.md)
* [Web App Architecture](../frontend/web-architecture.md)
* [Dashboard UI/UX Guide](../frontend/ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
