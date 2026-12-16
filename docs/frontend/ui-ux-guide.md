# Dashboard UI/UX Guide

The web dashboard is built with **React 19**, **Vite 8**, **Tailwind CSS 4**, and **React Router 7**.

## 1. Routes & Access

| Route | Page | Access |
| --- | --- | --- |
| `/login`, `/register` | Sign In / Sign Up | Public |
| `/aquariums/all` | Directory of all aquariums | Signed-in |
| `/aquariums/mine` | Create aquarium, manage members, join requests & device | Signed-in |
| `/dashboard/:tab?` | Overview, Temperature, Lighting, Feeder | `viewer`, `member`, `owner` |
| `/history` | Telemetry History & CSV export | `member`, `owner` |
| `/notifications` | Alerts & Notifications | `member`, `owner` |
| `/configuration` | Profile, System, Alerts (Browser), About | Signed-in |

* Signed-out users are redirected to `/login`.
* Viewers trying to open `/history` or `/notifications` are redirected to `/dashboard` and see a view-only banner.
* Users with no active aquarium are redirected to `/aquariums/all`.

## 2. User Flow

```mermaid
flowchart TD
    A["Open App"] --> B{"Signed in?"}
    B -->|"No"| C["Login or Register"]
    C --> D["Sync Session"]
    B -->|"Yes"| D
    D --> E{"Has Aquarium?"}
    E -->|"No"| F["Aquariums Page"]
    E -->|"Yes"| G["Dashboard"]
    F --> G
```

## 3. Main Pages

### Dashboard (`/dashboard`)

* **Overview:** Current temperature, heater/lamp/feeder status, Online/Offline badge, live local clock, temperature area chart, 5 latest history rows, and 5 latest alerts.
* **Temperature:** Switch between `Automatic` and `Manual`, adjust target temp (`10–35 °C`), min/max alarm thresholds (`0–40 °C`), and display unit (`°C` / `°F`—always stored in Celsius).
* **Lighting:** `Automatic` or `Manual`, daily schedule (`hh:mm AM/PM`, supports overnight ranges), and 7-day average daily ON hours.
* **Feeder:** Up to 12 feeding schedules and a **Feed Now** button (Manual mode only; firmware is currently a stub).

### Data History (`/history`)

* Loads up to **500** latest records (10 rows per page).
* Filter by change type (`all`, `heater`, `led`, `feeder`, `temp`, `system`), search text, and **Export CSV**.

### Alerts (`/notifications`)

* Shows both aquarium-wide events (offline/online, sensor error, temp alerts, restarts, config edits) and personal account alerts (profile/password updates).
* Supports unread filter, **Mark all as read**, and per-user dismiss.

### Aquariums (`/aquariums`)

* **Aquariums (`all`):** Browse all aquariums and click **Request to join** (or cancel pending request).
* **My Aquariums (`mine`):** Create aquariums, approve/reject join requests, manage members, and register/rotate/revoke the ESP32 device (device key is shown **once**).

### Configuration (`/configuration`)

* **Profile:** Update name, upload JPEG profile photo, change password (requires current password).
* **System:** Set **Data Send Interval** (`pollFrequency`, `1–60 s`), timezone, and temperature unit.
* **Alerts:** Enable/disable **Browser Notifications** while the tab is open.

## 4. Polling Behavior

| Feature | Interval | Notes |
| --- | --- | --- |
| Dashboard data | `10 s` | Only runs when browser tab is visible |
| Fast refresh (pending command) | `2.5 s` (max `90 s`) | Active after manual toggle or *Feed Now* until device confirms |
| Unread alert badge | `10 s` | Paused when tab is hidden |
| Browser pop-up alerts | `15 s` | Requires browser notification permission |

## 5. Developer Notes

* All backend requests go through `frontend/src/api/backendApi.js`; `frontend/src/supabaseAuth.js` is used **only** for login/session refresh.
* `401` responses emit `sa:unauthorized` and sign the user out automatically.
* Locked `localStorage` keys: `sa_active_aquarium` and `sa_browser_notifications:<userId>`.

## Related Docs

* **Start:** [README](../../README.md) | [System Overview](../architecture/system-overview.md) | [Data Flow](../architecture/data-flow.md)
* **Device:** [Hardware Spec](../device/hardware-spec.md) | [Firmware Setup](../device/firmware-setup.md)
* **Backend:** [API Reference](../backend/api-reference.md) | [Database Schema](../backend/database-schema.md)
* **Frontend & Ops:** [Deployment](../deployment.md) | [Troubleshooting](../troubleshooting.md) | [Code Reference](../code-reference.md)
