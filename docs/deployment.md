# Deployment Guide

## 1. Platform Overview

| Component | Platform | How It Runs |
| --- | --- | --- |
| Frontend (React) | Vercel | Built into static files (`dist/`) served via CDN |
| Backend (Express) | Render | Always-on Node.js service built from GitHub |
| Database & Auth | Supabase | Managed PostgreSQL and Supabase Auth |
| Device (ESP32) | Local USB | Firmware flashed via PlatformIO |

Frontend and backend **auto-deploy** when changes are merged into `main`. Database migrations and ESP32 firmware are deployed **manually**.

## 2. Deployment Flow

```mermaid
flowchart LR
    DEV["Developer"] -->|"git push"| GH["GitHub main"]
    GH -->|"frontend/"| FE["Vercel Build"]
    GH -->|"backend/"| BE["Render Deploy"]
    DEV -->|"CLI push"| DB[("Supabase DB")]
    DEV -->|"USB flash"| ESP["ESP32"]
    BE -.->|"SQL pooler"| DB
```

## 3. Setup Checklist

### Supabase

* Create a Supabase project and push the migrations:

    ```bash
    cd backend
    npx supabase link
    npx supabase db push --linked
    ```

* Copy the **Session pooler** connection string (port `5432`) from **Connect**. Do not use Direct connection (IPv6 does not work on Render Free).
* URL-encode special characters in the DB password (e.g., `@` to `%40`, `#` to `%23`).
* In **Authentication → URL Configuration**:
    * **Site URL:** Your Vercel URL.
    * **Redirect URLs:** Your Vercel URL followed by `/**`.

### Backend on Render

| Setting | Value |
| --- | --- |
| Source | GitHub repo, branch `main` |
| Root Directory | `backend` |
| Build Command | `npm ci` |
| Start Command | `npm start` |
| Health Check Path | `/api/health` |

Set these environment variables in Render:

| Variable | Value |
| --- | --- |
| `NODE_ENV` | `production` |
| `SUPABASE_URL` | Supabase project URL |
| `SUPABASE_ANON_KEY` | Supabase anon key |
| `DATABASE_URL` | **Session pooler** connection string |
| `DATABASE_SSL` | `true` |
| `DB_POOL_MAX` | `5` |
| `FRONTEND_ORIGIN` | Vercel URL, no trailing `/` (comma-separated for multiple) |

### Frontend on Vercel

| Setting | Value |
| --- | --- |
| Source | GitHub repo, branch `main` |
| Root Directory | `frontend` |
| Framework | Vite |
| Build Command | `pnpm build` |
| Output Directory | `dist` |

Set these environment variables (type **Config**):

| Variable | Value |
| --- | --- |
| `VITE_API_URL` | Render URL, **without** `/api` |
| `VITE_SUPABASE_URL` | Supabase project URL |
| `VITE_SUPABASE_ANON_KEY` | Supabase anon key |

`frontend/vercel.json` rewrites all routes to `/index.html` so refreshing nested pages works properly.

### ESP32 Device

1. Copy `device/include/secrets.example.h` to `device/include/secrets.h`.
2. Set `API_BASE_URL` to your Render HTTPS URL (without `/api`), plus `AQUARIUM_ID` and `DEVICE_KEY` from the dashboard.
3. Flash the board:

    ```bash
    pio run -d device -t upload
    ```

## 4. Production Communication

```mermaid
flowchart TB
    U["Browser"] -->|"Static app"| FE["Vercel"]
    U -->|"Login"| AUTH["Supabase Auth"]
    U -->|"REST + JWT"| BE["Render API"]
    ESP["ESP32"] -->|"HTTPS + Key"| BE
    BE -->|"Verify JWT"| AUTH
    BE -->|"SQL Pooler"| DB[("Supabase DB")]
```

Frontend and ESP32 **never** connect to PostgreSQL directly. All data access goes through the backend.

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
* [Troubleshooting Guide](troubleshooting.md)
* [Code Reference](code-reference.md)
