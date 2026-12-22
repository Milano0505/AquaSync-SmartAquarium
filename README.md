# Smart Aquarium Control (AquaSync)

An IoT monitoring and control system for aquariums — [GitHub Repository](https://github.com/Milano0505/WebDashboard-SmartAquarium).

## Project Description

Maintaining a stable aquarium environment manually is error-prone: sudden water temperature swings, forgotten lighting schedules, or a faulty heater while the owner is away can harm aquatic life, and sharing aquarium care across multiple people is hard to coordinate.

* **Continuous sensing & local fail-safe:** The ESP32 reads water temperature (DS18B20), automates heater hysteresis (`±1.0 °C`), daily lighting schedules, and an 18-slot servo feeder (SG90), keeps time offline via RTC (DS3231), renders live status on an OLED (SSD1306), sounds a local buzzer below `28 °C`, and cuts off the heater if the sensor fails or water reaches `>= 36 °C`—even without Wi-Fi.
* **Remote monitoring & control:** Users view live temperature, actuator states, historical telemetry, and alerts (including offline detection and abnormal restart reports) from any browser, and push config changes immediately via HTTP long polling.
* **Multi-tenant collaboration:** Each aquarium has one `owner`, approved `member`s who can adjust controls, and `viewer`s who can monitor and request to join.

## System Architecture

* **Device (ESP32):** Reads water temperature (DS18B20), controls heater/lamp relays and an SG90 carousel feeder, keeps offline time via DS3231 RTC, displays live status on an SSD1306 OLED, drives the low-temp alarm buzzer, and communicates with the backend over HTTP(S).
* **Backend (Node.js / Express 5):** Single entry point to the database. Handles validation, JWT and device-key authentication, multi-tenant role checks, and offline detection.
* **Database & Auth (Supabase):** Stores users, aquariums, device state, telemetry history, and notifications. Handles user login.
* **Frontend (React + Vite + Tailwind CSS):** Web dashboard for real-time monitoring, configuration, history, alerts, and aquarium/device management.

## Quick Start

### Prerequisites

* Node.js 22+ and `pnpm` (for frontend)
* A Supabase project (or Supabase CLI for local Postgres)
* PlatformIO (VS Code extension or `pio` CLI) for ESP32 firmware

### Setup Steps

1. **Clone the repository**

    ```bash
    git clone https://github.com/Milano0505/WebDashboard-SmartAquarium.git
    cd WebDashboard-SmartAquarium
    ```

2. **Backend & database**

    ```bash
    cd backend
    cp .env.example .env
    npm install
    npm run dev
    ```

    Database migrations are in `backend/supabase/migrations/`.

3. **Frontend**

    ```bash
    cd frontend
    cp .env.example .env
    pnpm install
    pnpm dev
    ```

4. **Flash ESP32 firmware**

    * Open the `device/` folder in PlatformIO.
    * Copy `device/include/secrets.example.h` to `device/include/secrets.h` and fill in your credentials.
    * Upload firmware: `pio run -d device -t upload`

## Documentation

* [System Overview](docs/architecture/system-overview.md)
* [Telemetry & Control Data Flow](docs/architecture/data-flow.md)
* [Authentication & Authorization](docs/architecture/auth-and-authorization.md)
* [Hardware Spec & Pinout](docs/device/hardware-spec.md)
* [Firmware Setup & Operation](docs/device/firmware-setup.md)
* [API Reference](docs/backend/api-reference.md)
* [Database Schema](docs/backend/database-schema.md)
* [Web App Architecture](docs/frontend/web-architecture.md)
* [Dashboard UI/UX Guide](docs/frontend/ui-ux-guide.md)
* [Deployment Guide](docs/deployment.md)
* [Troubleshooting Guide](docs/troubleshooting.md)
* [Code Reference](docs/code-reference.md)

## Environment Variables

Each component has its own configuration file. Copy the example file and fill in your values. **Never commit secret files** (`.env`, `secrets.h`).

> Make sure backend `PORT`, frontend `VITE_API_URL`, and firmware `API_BASE_URL` all point to the same backend address.

### Backend (`backend/.env`)

Copy from `backend/.env.example`.

| Variable | Required | Description | Example |
| --- | --- | --- | --- |
| `PORT` | No | Server port (defaults to `3000` if omitted) | `5000` |
| `NODE_ENV` | No | Set to `production` to enable strict CORS and `trust proxy` | `development` |
| `FRONTEND_ORIGIN` | Yes (prod) | Allowed frontend origins (comma-separated) | `http://localhost:5173` |
| `SUPABASE_URL` | Yes | Supabase project URL | `https://PROJECT_REF.supabase.co` |
| `SUPABASE_ANON_KEY` | Yes | Supabase anon/publishable key (used for JWT verification) | - |
| `DATABASE_URL` | Yes | PostgreSQL connection string (**Session pooler**, port `5432`) | `postgresql://postgres.PROJECT_REF:[PASSWORD]@aws-0-REGION.pooler.supabase.com:5432/postgres` |
| `DATABASE_SSL` | No | Set to `false` for local DB without SSL (enabled by default) | `true` |
| `DB_POOL_MAX` | No | Max database connection pool size (default `5`) | `5` |

### Frontend (`frontend/.env`)

Copy from `frontend/.env.example`. All `VITE_*` variables are exposed to the browser, so only use public keys.

| Variable | Required | Description | Example |
| --- | --- | --- | --- |
| `VITE_API_URL` | Yes | Backend API base URL (no trailing `/api`) | `http://localhost:5000` |
| `VITE_SUPABASE_URL` | Yes | Supabase project URL | `https://PROJECT_REF.supabase.co` |
| `VITE_SUPABASE_ANON_KEY` | Yes | Supabase anon/publishable key | - |

### Device / Firmware (`device/include/secrets.h`)

Copy from `device/include/secrets.example.h`. This is a C++ header compiled into the firmware.

| Constant | Required | Description | Example |
| --- | --- | --- | --- |
| `WIFI_SSID` | Yes | Wi-Fi network name (**2.4 GHz** only) | `"YOUR_WIFI"` |
| `WIFI_PASSWORD` | Yes | Wi-Fi password | `"YOUR_PASSWORD"` |
| `API_BASE_URL` | Yes | Backend URL without `/api` (use LAN IP locally, not `localhost`) | `"http://192.168.1.10:5000"` |
| `AQUARIUM_ID` | Yes | Aquarium ID from the dashboard | `"aquarium-001"` |
| `DEVICE_KEY` | Yes | Device key (shown once when registering the device) | `"YOUR_DEVICE_KEY"` |
