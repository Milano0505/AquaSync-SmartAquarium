# Authentication & Authorization

This document explains how user sessions, device credentials, and role-based access control (RBAC) work across **Supabase Auth**, the **Express backend**, the **React frontend**, and the **ESP32 device**.

## 1. Authentication Overview

Smart Aquarium Control uses **stateless token/key authentication** (no server-side session store):

| Client | Mechanism | Issued By | Sent In | Verification |
| --- | --- | --- | --- | --- |
| **Web Dashboard (User)** | JWT (`access_token`) + refresh token | Supabase Auth (email & password login/signup) | `Authorization: Bearer <JWT>` | Backend verifies via `supabase.auth.getClaims()` (`30 s` in-memory TTL cache) |
| **ESP32 Device** | 32-byte random hex key (64 chars) | Express backend on device register / rotate key (shown **once**) | `x-device-key: <key>` | Backend hashes with SHA-256 and matches `devices.key_hash` (`5 min` TTL cache) |

### User Session Lifecycle

```mermaid
sequenceDiagram
    participant U as Browser
    participant SA as Supabase Auth
    participant BE as Express API
    participant DB as PostgreSQL

    U->>SA: Login / SignUp
    SA-->>U: JWT + Refresh
    U->>BE: POST /auth/session
    BE->>SA: getClaims(JWT)
    SA-->>BE: User Claims
    BE->>DB: Sync profiles
    BE-->>U: 200 Profile
    U->>BE: API + Bearer JWT
    Note over U,SA: Auto-refresh JWT; 401 signs out
```

1. **Issuance & storage:** Login and registration call `supabaseAuth.signInWithPassword()` / `signUp()` (`frontend/src/api/backendApi.js`). The client in `frontend/src/supabaseAuth.js` is configured with `persistSession: true` and `autoRefreshToken: true`, so Supabase manages token storage and background refresh in the browser.
2. **Profile sync:** Right after login (and on app reload via `supabaseAuth.onAuthStateChange`), the frontend calls `POST /api/auth/session` so the backend ensures a matching `profiles` row exists and returns the user profile.
3. **Request attachment & expiry handling:** Every backend call goes through `requestRaw()` in `frontend/src/api/backendApi.js`, which reads the current `access_token` via `supabaseAuth.getSession()` and attaches `Authorization: Bearer <token>`. If the backend responds with `401`, `requestRaw()` dispatches `sa:unauthorized`, which `AuthContext` listens to in order to sign out and clear state.

### Device Key Lifecycle

1. An aquarium `owner` registers a device (`POST /api/aquariums/:id/devices`) or rotates its key (`POST /api/aquariums/:id/devices/:devId/rotate-key`).
2. The backend generates a random 32-byte hex string, stores only its **SHA-256 hash** (`hashDeviceKey()`) in `devices.key_hash`, and returns the plaintext key **once** for flashing into `device/include/secrets.h`.
3. Rotating or revoking a device clears `deviceKeyCache` (`invalidateDeviceKeyCache()`) so the old key is rejected immediately.

## 2. Role Model (Multi-Tenant per Aquarium)

There is no global admin role. Every aquarium is an isolated tenant (`aquarium_id`), and a user's role is calculated per request for that aquarium:

| Role | Rank | Stored In DB | Capabilities |
| --- | --- | --- | --- |
| `viewer` | `1` | Not stored (default for any signed-in non-member) | Read dashboard monitoring & temperature chart; submit/cancel join request |
| `member` | `2` | `aquarium_members.role = 'member'` | All `viewer` rights + edit configs, trigger *Feed Now*, view history & alerts, export CSV, view members & device status, leave aquarium |
| `owner` | `3` | `aquarium_members.role = 'owner'` (exactly 1 per aquarium via `aquarium_one_owner`) | All `member` rights + approve/reject join requests, remove members, register/rotate/revoke device, rename or delete aquarium |

## 3. Backend Authorization

Backend enforcement is the **source of truth** and runs in two layers:

1. **Identity & scope middleware** (`backend/middleware/auth.js`):
    * `requireUserAuth`: validates the Bearer JWT via `getClaims()` and populates `req.authUser = { userId, email, name }`. Returns `401` if missing or invalid.
    * `requireDeviceKey`: hashes `x-device-key` with SHA-256, looks up `devices`, and populates `req.authDevice = { deviceId, aquariumId }`. Returns `401` if unknown.
    * `requireDeviceOwnsAquarium`: checks `req.params.aquariumId === req.authDevice.aquariumId` so one ESP32 can never read or write another aquarium's data (`403`).
2. **Per-aquarium role check** (`backend/config/aquarium-repository.js` + `backend/utils/access-roles.js`):
    * `findAccessibleAquarium(aquariumId, authUser, minimumRole)` joins `aquariums` with `aquarium_members` for `authUser.userId`, defaults missing membership to `"viewer"`, and checks `hasMinimumRole(role, minimumRole)`. Insufficient roles throw a `403 Forbidden` error.
    * Self-only endpoints (`GET/PUT /api/users/:userId` in `backend/routes/users.js`) verify `req.params.userId === req.authUser.userId` (`403` otherwise).

### Backend Code Example

```js
// backend/config/aquarium-repository.js
const role = row.member_role ?? "viewer";
if (!hasMinimumRole(role, minimumRole)) {
    throw forbiddenError(`This action requires the ${minimumRole} role.`);
}
```

```js
// backend/routes/aquariums.js — route enforces minimum role "owner"
router.delete("/:id", requireUserAuth, async (req, res, next) => {
    const aquarium = await findAccessibleAquarium(req.params.id, req.authUser, "owner");
    ...
});
```

```js
// backend/routes/hardware.js — device auth + tenant isolation
router.post("/:aquariumId/telemetry", requireDeviceKey, requireDeviceOwnsAquarium, ...);
```

## 4. Frontend Authorization

Frontend authorization improves UX by blocking unauthorized pages and hiding controls users cannot run (while the backend still enforces every request):

1. **Authentication guard** (`frontend/src/App.jsx`): `ProtectedRoute` reads `isAuthenticated` and `isAuthLoading` from `useAuth()` and redirects signed-out visitors to `/login`.
2. **Role-based route guard** (`frontend/src/App.jsx`): Users with `isViewer === true` trying to access `/history` or `/notifications` are redirected to `/dashboard`, and alert polling hooks are disabled (`alertsAquariumId = isViewer ? null : activeAquariumId`).
3. **Derived role flags & UI controls** (`frontend/src/context/AuthContext.jsx`, `frontend/src/pages/Dashboard.jsx`, `frontend/src/components/aquariums/MyAquariums.jsx`):
    * `AuthContext` computes `activeAquariumRole`, `canControlAquarium` (`member` or `owner`), and `isViewer` for the active aquarium.
    * `Dashboard.jsx` shows a view-only banner and disables configuration/control actions when `!canControlAquarium`.
    * `MyAquariums.jsx` only renders owner-only actions (approve/reject join requests, remove members, register/rotate/revoke device, rename/delete aquarium) when `aquarium.role === "owner"`.

### Frontend Code Example

```jsx
// frontend/src/App.jsx
function ProtectedRoute({ children }) {
    const { isAuthenticated, isAuthLoading } = useAuth();
    if (isAuthLoading) return <div>Checking session…</div>;
    return isAuthenticated ? children : <Navigate to="/login" replace />;
}

// Role guard for viewer on member-only routes
<Route path="/history" element={isViewer ? <Navigate to="/dashboard" replace /> : <DataHistoryPage />} />
```

```js
// frontend/src/context/AuthContext.jsx
const canControlAquarium = activeAquariumRole === "member" || activeAquariumRole === "owner";
const isViewer = activeAquariumRole === "viewer";
```

## 5. Database Layer Defense-in-Depth

Even though the frontend holds `VITE_SUPABASE_ANON_KEY` for Supabase Auth, direct browser access to database tables is blocked:

* Row Level Security (RLS) is enabled on all 10 tables with **zero policies**.
* All privileges on tables, sequences, and functions in `public` are revoked from `anon` and `authenticated`.
* The Supabase Data API is disabled (`503 PGRST002` on `/rest/v1` is expected); only the Express backend connects to PostgreSQL directly via the `postgres` role.

## Related Docs

* [README](../../README.md)
* [System Overview](system-overview.md)
* [Telemetry & Control Data Flow](data-flow.md)
* [Hardware Spec & Pinout](../device/hardware-spec.md)
* [Firmware Setup & Operation](../device/firmware-setup.md)
* [API Reference](../backend/api-reference.md)
* [Database Schema](../backend/database-schema.md)
* [Web App Architecture](../frontend/web-architecture.md)
* [Dashboard UI/UX Guide](../frontend/ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
