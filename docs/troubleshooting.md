# Troubleshooting Guide

Quick reference for common errors across the **Frontend**, **Backend & Database**, **Deployment**, and **ESP32 Device**, along with how to fix them.

## 1. Frontend & Connection

| Error / Symptom                                                        | Cause                                                                                  | How to Fix                                                                                                                                      |
| ---------------------------------------------------------------------- | -------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- |
| **"Unable to connect to the API. Check that the backend is running."** | Backend is stopped, wrong `VITE_API_URL`, or network/CORS block.                       | Start backend (`cd backend && npm run dev`). Verify `VITE_API_URL` matches backend `PORT` (no `/api`). Restart `pnpm dev` after editing `.env`. |
| **CORS error in browser console**                                      | Backend is in `production` mode and frontend origin is missing from `FRONTEND_ORIGIN`. | Add your exact frontend URL (no trailing `/`) to `FRONTEND_ORIGIN` in backend env.                                                              |
| **`503 PGRST002` on `/rest/v1`**                                       | Supabase Data API is disabled by design.                                               | **Normal—ignore it.** All data must go through the Express `/api/*` endpoints.                                                                  |
| **404 on page refresh (Vercel)**                                       | Missing SPA rewrite rule.                                                              | Ensure `frontend/vercel.json` rewrites all paths to `/index.html`, then redeploy.                                                               |
| **"Something went wrong" screen**                                      | Unhandled React error caught by `ErrorBoundary`.                                       | Click **Reload**. If it repeats, open DevTools Console (`F12`) to inspect the error.                                                            |
| **Browser Notifications toggle won't enable**                          | Permission blocked, unsupported browser, or non-HTTPS origin.                          | Allow notifications in browser site settings and access via `localhost` or `https://`.                                                          |

## 2. Authentication, Roles & Forms

| Error / Symptom                                                  | Cause                                                                                                    | How to Fix                                                                                  |
| ---------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------- |
| **"Invalid email or password."**                                 | Wrong credentials or unregistered account.                                                               | Recheck email/password or sign up first.                                                    |
| **"Confirm your email first."**                                  | Email confirmation is enabled in Supabase Auth.                                                          | Click the link in your inbox, or disable email confirmation in Supabase for local dev.      |
| **"Unable to reach Supabase."**                                  | Wrong/missing `VITE_SUPABASE_URL` or `VITE_SUPABASE_ANON_KEY`, or offline.                               | Copy values from Supabase **Project Settings → API** into `frontend/.env` and restart Vite. |
| **Logged out immediately (`401`)**                               | Expired JWT or frontend/backend point to different Supabase projects.                                    | Sign in again. Verify `SUPABASE_URL` & `SUPABASE_ANON_KEY` match `VITE_SUPABASE_*`.         |
| **"Too many requests." (`429`)**                                 | Hit rate limit (`100` auth or `2000` API req / 15 min / IP).                                             | Wait a few minutes and close extra polling tabs/scripts.                                    |
| **View-only banner / redirected from History or Alerts (`403`)** | Your role for that aquarium is `viewer`.                                                                 | Open **Aquariums → Aquariums**, click **Request to join**, and wait for owner approval.     |
| **"The owner cannot leave the aquarium."**                       | Every aquarium requires one owner.                                                                       | Delete the aquarium instead if no longer needed.                                            |
| **"This aquarium already has a device." (`409`)**                | Limit is 1 ESP32 per aquarium.                                                                           | Revoke the old device in **My Aquariums** first, or use **Rotate key**.                     |
| **Form / photo validation error (`400`)**                        | Invalid thresholds (`min >= max`), identical lamp start/end time, or photo > 10 MB / unsupported format. | Fix the input values (or use a JPEG/PNG/WebP/GIF under 10 MB).                              |

## 3. Backend, Database & Deployment

| Error / Symptom                                                         | Cause                                                                            | How to Fix                                                                                 |
| ----------------------------------------------------------------------- | -------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------ |
| **Server crashes on start: `DATABASE_URL` or `SUPABASE_* must be set`** | Missing required variables in `backend/.env` or Render env.                      | Copy `backend/.env.example` to `backend/.env` and fill all required values.                |
| **DB connection fails / IPv6 error on Render**                          | Used Supabase Direct connection instead of Session pooler.                       | Switch `DATABASE_URL` to **Session pooler** (port `5432`) from Supabase **Connect**.       |
| **PostgreSQL auth error with special password chars**                   | Characters like `@`, `#`, `%` break URI parsing.                                 | URL-encode special characters in `DATABASE_URL` (e.g., `@` → `%40`, `#` → `%23`).          |
| **SSL error with local Supabase DB**                                    | `DATABASE_SSL` defaults to `true`.                                               | Set `DATABASE_SSL=false` in `backend/.env` for local non-SSL Postgres.                     |
| **Port mismatch / `EADDRINUSE`**                                        | Another process uses `PORT`, or backend defaults to `3000` when `PORT` is empty. | Set `PORT` explicitly (e.g., `5000`) and match `VITE_API_URL` and firmware `API_BASE_URL`. |
| **`supabase db push` fails on `one_device_per_aquarium`**               | Existing aquarium has > 1 device row.                                            | Revoke duplicate devices so each aquarium has at most one, then re-run `db push`.          |

## 4. ESP32 Hardware & Firmware

| Error / Symptom                                                                 | Cause                                                                                    | How to Fix                                                                                 |
| ------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------ |
| **Dashboard shows "Offline"**                                                   | No telemetry for `> max(60s, 3 × pollFrequency)`.                                        | Check ESP32 power, **2.4 GHz** Wi-Fi, `API_BASE_URL`, and Serial Monitor (`115200`).       |
| **`[TEMP] DS18B20 sensors found: 0` or `Sensor Error` (`--`)**                  | Wrong pin, missing 4.7 kΩ pull-up, or sensor returned `−127 °C`/`85 °C`.                 | Check wiring on **GPIO 4** and the 4.7 kΩ pull-up to 3.3 V. Heater is safely forced OFF.   |
| **`[API] ... failed (HTTP -1)`**                                                | ESP32 cannot reach backend.                                                              | Locally, use your computer's **LAN IP** (not `localhost`), check firewall, and match port. |
| **Serial shows `HTTP 401` or `HTTP 403`**                                       | `401`: invalid/rotated/revoked `DEVICE_KEY`. `403`: `AQUARIUM_ID` doesn't match the key. | Rotate key in **My Aquariums**, update `device/include/secrets.h`, and reflash.            |
| **Lost Device Key**                                                             | Keys are hashed (SHA-256) and displayed only once.                                       | Click **Rotate key** in **My Aquariums**, copy the new key, and reflash ESP32.             |
| **Heater won't turn ON**                                                        | Sensor error, water ≥ `36.0 °C` (fail-safe cutoff), or Manual mode is OFF.               | Check Serial `[ALARM]` / `[TEMP]` logs and dashboard Heater mode.                          |
| **Relay turns ON when it should be OFF (or stays stuck ON)**                    | Module is active-HIGH, or a 5 V active-LOW module needs high-Z OFF.                      | Test safely via Serial Monitor (`t18l`/`t18h`/`tstop`). Set `RELAY_ACTIVE_HIGH = true` in `device/src/main.cpp` for active-HIGH modules, then reflash. |
| **Auto lamp or feeder schedule doesn't trigger**                                | Time not valid yet (RTC lost power & NTP not synced), or unsupported timezone.           | Check Serial for `[RTC]` / `[TIME] NTP synced`, replace CR2032 battery if needed, or pick one of the 25 supported timezones (e.g., `Asia/Jakarta`). |
| **`[OLED] NOT FOUND` or `[RTC] NOT FOUND`**                                     | Loose I2C wiring or wrong address.                                                       | Check SDA (`GPIO 21`), SCL (`GPIO 22`), 3.3 V/GND, and module addresses (`0x3C` OLED, `0x68` DS3231). |
| **Buzzer doesn't beep on overheat or sensor error**                             | Firmware intentionally sounds the buzzer only when water temp `< 28.0 °C`.               | Check OLED bottom banner and dashboard Alerts for overheat (`>= 30.0 °C`) and sensor errors. |
| **"Device Restarted" alert (`brownout` / `watchdog` / `network task stalled`)** | Unstable 5 V power supply (especially during servo/relay draw), hang, or stall > 120 s.  | Use a stable 5 V adapter with enough current for ESP32 + relays + SG90 servo; check Wi-Fi signal. |
| **Feeder doesn't move on _Feed Now_ or misses the outlet**                      | Feeder mode is `Automatic`, command is > 300 s old, or home pulse needs calibration.     | Switch feeder to `Manual` for _Feed Now_. For alignment, open Serial Monitor (`115200`), type `?`, adjust with `+`/`-`/`]`/`[`, and save with `h`. |
| **VS Code C/C++ IntelliSense red squiggles**                                    | Opened repo root instead of `device/`.                                                   | Open `device/` in PlatformIO or ignore—compile with `pio run -d device`.                   |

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
* [Code Reference](code-reference.md)
