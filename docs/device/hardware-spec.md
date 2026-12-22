# Hardware Specification & Pinout

Pin assignments, I2C addresses, servo limits, and relay logic levels below are verified from `device/src/main.cpp`.

> [!IMPORTANT]
> The repository defines **GPIO pins, I2C addresses (`0x3C` OLED, `0x68` RTC), servo pulse limits, and active-LOW high-Z relay logic**. External parts (4.7 kΩ resistor, active buzzer, relay module type, fuses) reflect standard wiring—verify them against your physical circuit.

## 1. Bill of Materials

| Component | Purpose | Notes |
| --- | --- | --- |
| **ESP32 DevKit** (`esp32dev`) | Main controller (Wi-Fi 2.4 GHz, dual-core) | Built with PlatformIO (`Arduino` framework) |
| **DS18B20** (waterproof probe) | Digital water temperature sensor (1-Wire) | −55 to +125 °C, ±0.5 °C accuracy (−10 to +85 °C) |
| **4.7 kΩ resistor** | 1-Wire pull-up resistor | Connects DS18B20 data pin (DQ) to 3.3 V |
| **2-Channel Relay Module** | Switches AC heater and lamp | **Active LOW** (`OUTPUT LOW` = ON, `INPUT` high-Z = OFF; set `RELAY_ACTIVE_HIGH = true` for active-HIGH modules) |
| **SG90 Servo + 18-Slot Carousel** | Automated fish feeder | Advances 1 slot (20°, ~201 µs) per feeding; 50 Hz PWM on GPIO 13 |
| **SSD1306 OLED (128×64, I2C)** | Local status display | I2C address `0x3C`, refreshed every 1 s |
| **DS3231 RTC (I2C)** | Offline timekeeping (UTC) | I2C address `0x68`, synced from NTP when online |
| **Active Buzzer** | Local low-temperature alarm | Driven with 150 ms HIGH pulse every 1 s when water temp `< 28.0 °C` |
| **Aquarium Heater & Lamp** | AC loads | Wired through relay **NO (Normally Open)** contacts |
| **5 V Power Supply** | Powers ESP32, relays, and servo | Must be stable to avoid brownout resets during servo or relay switching |

## 2. GPIO Pinout

| Function | GPIO | Direction | Active Level / Protocol | Constant in Code |
| --- | --- | --- | --- | --- |
| DS18B20 Data (1-Wire) | **4** | Bidirectional | 1-Wire bus | `PIN_TEMP_SENSOR_DATA` |
| Alarm Buzzer | **5** | Output | **HIGH** = Sound (`< 28.0 °C`) | `PIN_BUZZER` |
| Feeder Servo (SG90) | **13** | Output (PWM) | 50 Hz, 500–2500 µs | `PIN_SERVO_FEEDER` |
| Heater Relay | **18** | Output / Input | **LOW** = ON, **INPUT (float)** = OFF | `PIN_RELAY_HEATER` |
| Lamp Relay | **19** | Output / Input | **LOW** = ON, **INPUT (float)** = OFF | `PIN_RELAY_LAMP` |
| I2C SDA (OLED + RTC) | **21** | Bidirectional | I2C 400 kHz (`0x3C`, `0x68`) | `PIN_I2C_SDA` |
| I2C SCL (OLED + RTC) | **22** | Output (Clock) | I2C 400 kHz (`0x3C`, `0x68`) | `PIN_I2C_SCL` |

## 3. Wiring Schematic

```text
                 5V POWER SUPPLY (USB / Adapter)
                     │               │
                     │ 5V            │ GND
 ┌───────────────────┴───────────────┴─────────────────────────┐
 │                        ESP32 DevKit                         │
 │                                                             │
 │  3V3 ─────────────┬──────────────┐                          │
 │                   │              │                          │
 │               [ 4.7 kΩ ]         │ VDD                      │
 │                   │              │                          │
 │  GPIO 4  ─────────┴─────────────►│ DQ  ┌──────────────┐     │
 │  GND ────────────────────────────│ GND │   DS18B20    │     │
 │                                        └──────────────┘     │
 │  GPIO 18 ──────────► IN1 ┐                                  │
 │  GPIO 19 ──────────► IN2 ├─ 2-CH RELAY (Active LOW)         │
 │  5V (VIN) ─────────► VCC │                                  │
 │  GND ──────────────► GND ┘                                  │
 │                                                             │
 │  GPIO 13 ──────────► SIG ┐                                  │
 │  5V ───────────────► VCC ├─ SG90 SERVO (18-Slot Carousel)   │
 │  GND ──────────────► GND ┘                                  │
 │                                                             │
 │  GPIO 21 (SDA) ────┬─────────► SDA ┌──────────────────┐     │
 │  GPIO 22 (SCL) ────┼──┬──────► SCL │ OLED SSD1306     │     │
 │  3V3 / GND ────────┼──┼──────► PWR │ (0x3C)           │     │
 │                    │  │            └──────────────────┘     │
 │                    └──┼──────► SDA ┌──────────────────┐     │
 │                       └──────► SCL │ RTC DS3231       │     │
 │  3V3 / GND ──────────────────► PWR │ (0x68)           │     │
 │                                    └──────────────────┘     │
 │  GPIO 5  ──────────► (+) ACTIVE BUZZER (-) ── GND           │
 └─────────────────────────────────────────────────────────────┘

 AC LOAD SIDE (isolated by relay contacts):

   Live (L) ──► [FUSE] ──► RELAY1 COM ──[NO]──► HEATER ──┐
   Live (L) ──► [FUSE] ──► RELAY2 COM ──[NO]──► LAMP   ──┤
   Neutral (N) ──────────────────────────────────────────┴──► N
```

```mermaid
flowchart TB
    PSU["5V Power"] --> ESP["ESP32"]
    PSU --> RLY["2-Ch Relay"]
    PSU --> SRV["SG90 Servo"]
    ESP -->|"GPIO 18"| RLY
    ESP -->|"GPIO 19"| RLY
    ESP -->|"GPIO 13 PWM"| SRV
    ESP ---|"GPIO 4"| DS["DS18B20"]
    PU["4.7k Pull-up"] ---|"3.3V"| DS
    ESP <-->|"I2C 21/22"| OLED["OLED 0x3C"]
    ESP <-->|"I2C 21/22"| RTC["DS3231 0x68"]
    ESP -->|"GPIO 5"| BZ["Buzzer"]
    RLY -->|"NO 1"| HT["Heater AC"]
    RLY -->|"NO 2"| LP["Lamp AC"]
```

## 4. Component Behavior & Safety

* **DS18B20 Invalid Readings:** Both `−127 °C` (disconnected) and `85.0 °C` (power-on default) are rejected as `NAN` and trigger a `Sensor error`.
* **High-Z Active-LOW Relay Drive (`relayDrive`):** Many 5 V active-LOW relay modules stay latched when driven by a 3.3 V `HIGH` signal from an ESP32. To switch OFF cleanly, firmware sets the pin to `INPUT` (high-Z) so the module's own 5 V pull-up releases the coil; to switch ON without a boot glitch, it writes `LOW` before setting `pinMode(OUTPUT)`. Set `RELAY_ACTIVE_HIGH = true` for active-HIGH modules.
* **Normally Open (NO) Contacts:** If the ESP32 loses power or resets, relay contacts stay physically open, keeping heater and lamp OFF.
* **Feeder Servo Safety:** Moves smoothly at `500 µs/s`, clamps each move to at most 1 slot (`20°` / `201 µs`), reverses direction at servo pulse endpoints (`500–2500 µs` with `20 µs` margin), and detaches PWM `500 ms` after settling to prevent jitter and reduce current draw.
* **Shared I2C Bus (400 kHz):** Both SSD1306 (`0x3C`) and DS3231 (`0x68`) share GPIO 21/22 and are accessed exclusively from Core 1 (`setup()` and `loop()`). Missing OLED or RTC modules are detected gracefully without halting control.
* **Buzzer Pattern:** Beeps 150 ms ON / 850 ms OFF when water temperature drops below `28.0 °C` (`TEMP_DANGER_LOW_C`). Note that GPIO 5 is an ESP32 strapping pin and may chirp briefly on boot.
* **Electrical Safety:** Always disconnect AC mains before wiring. Use properly rated relay contacts and a fuse on the live wire, and keep electronics away from water splashes.

## 5. Pre-Power Checklist

* [ ] Pins match GPIO 4 (sensor), 5 (buzzer), 13 (servo), 18 (heater), 19 (lamp), 21 (SDA), 22 (SCL).
* [ ] 4.7 kΩ pull-up resistor is installed between DS18B20 DQ and 3.3 V.
* [ ] Relay module polarity is verified (`RELAY_ACTIVE_HIGH = false` for active-LOW, or test safely via Serial Monitor `t18on`/`tstop`).
* [ ] AC loads use **NO** contacts with an inline fuse.
* [ ] DS3231 backup battery (CR2032) is seated if offline timekeeping is required.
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
