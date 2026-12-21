# Web App System Architecture

This document explains the internal architecture of the **AquaSync** React web application (`frontend/`): its layered design, feature modules, state and polling flows, and directory structure.

## 1. Layered Architecture Diagram

The frontend is a single-page application (**React 19**, **Vite 8**, **Tailwind CSS 4**, **React Router 7**) structured into three lightweight layers with no external state-management library:

```mermaid
flowchart TB
    U["Browser"]

    subgraph SPA["React Web App"]
        SHELL["App & Layout"]
        PAGES["Pages & UI"]
        STATE["Auth & Hooks"]
        API["backendApi.js"]
        SA["supabaseAuth.js"]
    end

    BE["Express API"]
    AUTH["Supabase Auth"]

    U --> SHELL --> PAGES
    PAGES <--> STATE
    PAGES --> API
    STATE --> API
    STATE --> SA
    API -->|"REST + JWT"| BE
    SA -->|"Login"| AUTH
```

| Layer | Key Modules | Responsibility |
| --- | --- | --- |
| **App Shell, State & Hooks** | `main.jsx`, `App.jsx`, `AuthContext.jsx`, `hooks/*` | Top-level `ErrorBoundary`, route & role guards (`ProtectedRoute`, `isViewer`), global session/aquarium state, and background alert polling. |
| **Presentation** | `AppLayout.jsx`, `pages/*`, `components/*` | Responsive desktop sidebar & mobile bottom tab bar, page-level data fetching, SVG temperature chart, forms, and modular aquarium panels. |
| **Client Gateway** | `backendApi.js`, `supabaseAuth.js`, `utils/*` | Single REST gateway injecting `Authorization: Bearer <JWT>`, `401` sign-out (`sa:unauthorized`), Supabase session auto-refresh, `localStorage`, and formatting/JPEG compression. |

## 2. Feature Architecture

Each major web feature owns its local UI state and fetches data directly through `frontend/src/api/backendApi.js`, reading shared identity and role flags from `AuthContext`:

```mermaid
flowchart LR
    NAV["App Router"]

    subgraph FEAT["Features"]
        F1["Login & Register"]
        F2["Dashboard"]
        F3["Data History"]
        F4["Alerts"]
        F5["Aquariums"]
        F6["Configuration"]
    end

    AUTH["Supabase Auth"]
    API["Express API"]

    NAV --> F1 & F2 & F3 & F4 & F5 & F6
    F1 --> AUTH
    F1 & F2 & F3 & F4 & F5 & F6 --> API
```

| Feature | Entry Page & Components | State & Hooks | Backend Endpoints |
| --- | --- | --- | --- |
| **Authentication & Session** | `Login.jsx`, `Register.jsx`, `AuthContext.jsx` | `supabaseAuth.onAuthStateChange`, `sa:unauthorized` | Supabase Auth + `POST /api/auth/session` |
| **Live Monitoring & Control** | `Dashboard.jsx`, `TemperatureAreaChart.jsx`, `UiKit.jsx` | `10 s` visible-tab poll; `2.5 s` fast refresh (max `90 s`) via `isAwaitingDevice()` | `GET /api/aquariums/:id`, `PATCH /*-config`, `POST /feeder/trigger` |
| **Data History & Export** | `DataHistory.jsx` | Client pagination (10/page, up to 500 rows), `changes` filter & text search | `GET /api/aquariums/:id/telemetry`, `GET /telemetry/export?format=csv` |
| **Alerts & Browser Pop-ups** | `Notifications.jsx`, `AppLayout.jsx` | `useUnreadNotificationCount` (`10 s`), `useBrowserNotifications` (`15 s`, Web Notification API) | `GET /notifications`, `PATCH /read`, `PATCH /read-all`, `DELETE /:nid` |
| **Multi-Tenant Aquariums & Devices** | `Aquariums.jsx`, `components/aquariums/*` (`MyAquariums`, `PeopleSection`, `DevicesSection`, `NewAquariumForm`) | `AuthContext` (`aquariums`, `activeAquariumId`, `openAquarium` viewer mode) | `GET/POST/PATCH/DELETE /aquariums`, `/join-requests`, `/members`, `/devices` |
| **Profile & System Settings** | `Configuration.jsx`, `AvatarPreview.jsx`, `utils/profilePhoto.js` | `AuthContext.setUser`, `localStorage` (`sa_browser_notifications:<userId>`) | `PUT /api/users/:userId`, `POST /api/auth/password-changed`, `PATCH /system-config` |

## 3. Project Structure

```text
frontend/src/
├── main.jsx                         # React root mount wrapped in ErrorBoundary
├── App.jsx                          # BrowserRouter, ProtectedRoute, viewer guards, global alert hooks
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
│   ├── AppLayout.jsx                # Responsive desktop sidebar + mobile bottom tab bar + aquarium switcher
│   ├── ErrorBoundary.jsx            # Render-crash fallback UI
│   ├── TemperatureAreaChart.jsx     # SVG temperature history chart on Overview
│   ├── UiKit.jsx, Icons.jsx, RoleBadge.jsx, AvatarPreview.jsx
│   └── aquariums/                   # Modular aquarium management panels (Aquariums, MyAquariums,
│                                    # NewAquariumForm, PeopleSection, DevicesSection, AquariumSummary, AquariumUiParts)
├── hooks/
│   ├── useUnreadNotificationCount.js  # Polls unread alert badge count every 10 s while tab is visible
│   └── useBrowserNotifications.js     # Polls new alerts every 15 s for Web Notification API pop-ups
└── utils/
    ├── displayFormatters.js         # °C/°F display conversion & timestamp/duration helpers
    └── profilePhoto.js              # Client-side image validation & JPEG compression (<= 180 KB)
```

## 4. Cross-Cutting Architecture Details

* **Responsive Mobile & Desktop Shell (`AppLayout.jsx`):** Renders a fixed bottom navigation bar on mobile (`md:hidden`) with `env(safe-area-inset-bottom)` padding and unread badge, and switches to a collapsible left sidebar on desktop (`hidden md:flex`). The header hosts the aquarium switcher and active role badge.
* **Visibility-Aware & Adaptive Polling:** Dashboard (`10 s`) and unread-badge (`10 s`) timers pause when `document.visibilityState !== "visible"` to save battery and bandwidth. After a manual relay toggle or *Feed Now*, `Dashboard.jsx` switches to `2.5 s` fast refresh (up to `90 s`) until `realtimeState` confirms the change.
* **Centralized Error & Session Handling:** `ErrorBoundary` catches unexpected React render crashes with a reload fallback; `backendApi.js` translates network/auth errors and dispatches `sa:unauthorized` on `401` so `AuthContext` signs out cleanly.
* **Role-Based UI Gating:** `AuthContext` computes `activeAquariumRole`, `canControlAquarium` (`member` or `owner`), and `isViewer`. See [Authentication & Authorization](../architecture/auth-and-authorization.md) for route guards and code examples.

## Related Docs

* [README](../../README.md)
* [System Overview](../architecture/system-overview.md)
* [Telemetry & Control Data Flow](../architecture/data-flow.md)
* [Authentication & Authorization](../architecture/auth-and-authorization.md)
* [Hardware Spec & Pinout](../device/hardware-spec.md)
* [Firmware Setup & Operation](../device/firmware-setup.md)
* [API Reference](../backend/api-reference.md)
* [Database Schema](../backend/database-schema.md)
* [Dashboard UI/UX Guide](ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
