# Dashboard UI/UX & Frontend Structure

The web dashboard is a single-page application built with **React 19**, **Vite 8**, **Tailwind CSS 4**, and **React Router 7**.

## 1. Frontend Project Structure

```text
frontend/src/
├── main.jsx                         # React root mount wrapped in ErrorBoundary
├── App.jsx                          # BrowserRouter, ProtectedRoute, role-based route tree, global alert hooks
├── supabaseAuth.js                  # Supabase client restricted to auth (persistSession, autoRefreshToken)
├── index.css                        # Tailwind CSS 4 entry and theme styles
├── api/
│   └── backendApi.js                # Single HTTP gateway attaching Bearer JWT & handling 401 sign-out
├── context/
│   └── AuthContext.jsx              # Global auth state, aquarium list, active aquarium & derived role flags
├── pages/
│   ├── Login.jsx & Register.jsx     # Email/password sign-in & sign-up
│   ├── Dashboard.jsx                # Overview, Temperature, Lighting, Feeder tabs + timed/fast polling
│   ├── DataHistory.jsx              # Paginated telemetry log, change filters, search & CSV export
│   ├── Notifications.jsx            # Aquarium & personal alerts, unread filter, mark-read & dismiss
│   ├── Aquariums.jsx                # Tab shell switching between All Aquariums and My Aquariums
│   └── Configuration.jsx            # Profile, System settings, Browser alerts, and About
├── components/
│   ├── AppLayout.jsx                # Responsive sidebar/header navigation shell & aquarium switcher
│   ├── ErrorBoundary.jsx            # Render-crash fallback UI
│   ├── TemperatureAreaChart.jsx     # Temperature history chart on Overview
│   ├── UiKit.jsx, Icons.jsx, RoleBadge.jsx, AvatarPreview.jsx
│   └── aquariums/                   # Modular aquarium management panels (Aquariums, MyAquariums,
│                                    # NewAquariumForm, PeopleSection, DevicesSection, AquariumSummary, AquariumUiParts)
├── hooks/
│   ├── useUnreadNotificationCount.js  # Polls unread alert badge count every 10 s
│   └── useBrowserNotifications.js     # Polls new alerts every 15 s for Web Notification API pop-ups
└── utils/
    ├── displayFormatters.js         # °C/°F display conversion & timestamp/duration helpers
    └── profilePhoto.js              # Client-side image validation & JPEG compression
```

## 2. Routes & Access

| Route                 | Page                                                    | Access                      |
| --------------------- | ------------------------------------------------------- | --------------------------- |
| `/login`, `/register` | Sign In / Sign Up                                       | Public                      |
| `/aquariums/all`      | Directory of all aquariums                              | Signed-in                   |
| `/aquariums/mine`     | Create aquarium, manage members, join requests & device | Signed-in                   |
| `/dashboard/:tab?`    | Overview, Temperature, Lighting, Feeder                 | `viewer`, `member`, `owner` |
| `/history`            | Telemetry History & CSV export                          | `member`, `owner`           |
| `/notifications`      | Alerts & Notifications                                  | `member`, `owner`           |
| `/configuration`      | Profile, System, Alerts (Browser), About                | Signed-in                   |

- Signed-out users are redirected to `/login`.
- Viewers trying to open `/history` or `/notifications` are redirected to `/dashboard` and see a view-only banner.
- Users with no active aquarium are redirected to `/aquariums/all`.
- See [Authentication & Authorization](../architecture/auth-and-authorization.md) for route-guard and role-flag implementation details.

## 3. User Flow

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

## 4. Main Pages

### Dashboard (`/dashboard`)

* **Overview:** Current temperature, heater/lamp/feeder status, Online/Offline badge, live local clock, temperature area chart, 5 latest history rows, and 5 latest alerts.
* **Temperature:** Switch between `Automatic` and `Manual`, adjust target temp (`18–35 °C` slider, default `29 °C`; backend allows `10–35 °C`), and control heater manually.
* **Lighting:** `Automatic` or `Manual`, daily schedule (`hh:mm AM/PM`, supports overnight ranges), and 7-day average daily ON hours.
* **Feeder:** Up to 12 daily feeding schedules (`Automatic` mode) and a **Feed Now** button (`Manual` mode) that advances the ESP32 SG90 carousel feeder by 1 slot (`20°`).

### Data History (`/history`)

- Loads up to **500** latest records (10 rows per page).
- Filter by change type (`all`, `heater`, `led`, `feeder`, `temp`, `system`), search text, and **Export CSV**.

### Alerts (`/notifications`)

- Shows both aquarium-wide events (offline/online, sensor error, temp alerts, restarts, config edits) and personal account alerts (profile/password updates).
- Supports unread filter, **Mark all as read**, and per-user dismiss.

### Aquariums (`/aquariums`)

- **Aquariums (`all`):** Browse all aquariums and click **Request to join** (or cancel pending request).
- **My Aquariums (`mine`):** Create aquariums, approve/reject join requests, manage members, and register/rotate/revoke the ESP32 device (device key is shown **once**).

### Configuration (`/configuration`)

* **Profile:** Update name, upload JPEG profile photo, change password (requires current password).
* **System:** Set **Data Send Interval** (`pollFrequency`, `1–60 s`), timezone, and temperature unit (`°C` / `°F`—always stored in Celsius).
* **Alerts:** Set dashboard alert temperature thresholds (Min `10–30 °C`, Max `22–35 °C`, default `28–30 °C`) and enable/disable **Browser Notifications** while the tab is open.

## 5. Polling Behavior

| Feature                        | Interval             | Notes                                                          |
| ------------------------------ | -------------------- | -------------------------------------------------------------- |
| Dashboard data                 | `10 s`               | Only runs when browser tab is visible                          |
| Fast refresh (pending command) | `2.5 s` (max `90 s`) | Active after manual toggle or _Feed Now_ until device confirms |
| Unread alert badge             | `10 s`               | Paused when tab is hidden                                      |
| Browser pop-up alerts          | `15 s`               | Requires browser notification permission                       |

## 6. Developer Notes

- All backend requests go through `frontend/src/api/backendApi.js`; `frontend/src/supabaseAuth.js` is used **only** for login/session refresh.
- `401` responses emit `sa:unauthorized` and sign the user out automatically.
- Locked `localStorage` keys: `sa_active_aquarium` and `sa_browser_notifications:<userId>`.

## Related Docs

- [README](../../README.md)
- [System Overview](../architecture/system-overview.md)
- [Telemetry & Control Data Flow](../architecture/data-flow.md)
- [Authentication & Authorization](../architecture/auth-and-authorization.md)
- [Hardware Spec & Pinout](../device/hardware-spec.md)
- [Firmware Setup & Operation](../device/firmware-setup.md)
- [API Reference](../backend/api-reference.md)
- [Database Schema](../backend/database-schema.md)
- [Web App Architecture](web-architecture.md)
- [Deployment Guide](../deployment.md)
- [Troubleshooting Guide](../troubleshooting.md)
- [Code Reference](../code-reference.md)
