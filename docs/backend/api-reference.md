# API Reference

All endpoints are served by the Express backend under `/api`.

## 1. Conventions & Security

* **Format:** JSON (except CSV export), max body `1mb`.
* **User Auth:** `Authorization: Bearer <Supabase JWT>` (verified via `getClaims`, 30 s cache).
* **Device Auth:** `x-device-key: <64-char hex key>` (SHA-256 matched, 5 min cache, locked to one aquarium).
* **Rate Limits:** `/api/auth` → `100` req / 15 min / IP; `/api/users` & `/api/aquariums` → `2000` req / 15 min / IP; `/api/hardware` → unlimited.
* **Errors:** `{ "message": "..." }`. `5xx` errors return a generic message; details go to server logs.
* **Role Hierarchy:** `viewer < member < owner`. Listed role = minimum required.

## 2. User Endpoints (JWT Required)

### Auth & Profile

| Method | Path | Min Role | Purpose |
| --- | --- | --- | --- |
| `GET` | `/api/health` | Public | Health check (`{ "status": "ok" }`) |
| `POST` | `/api/auth/session` | Signed-in | Sync session & ensure `profiles` row exists |
| `POST` | `/api/auth/password-changed` | Signed-in | Record password-updated user notification |
| `GET` | `/api/users/:userId` | Self only | Read own profile (`403` for other users) |
| `PUT` | `/api/users/:userId` | Self only | Update `fullName` (1–120 chars) and/or `photoUrl` |

### Aquariums, Membership & Devices

| Method | Path | Min Role | Purpose |
| --- | --- | --- | --- |
| `GET` | `/api/aquariums` | Signed-in | List aquariums you belong to (with your role) |
| `GET` | `/api/aquariums/directory` | Signed-in | List all aquariums, owners, members, and pending join status |
| `POST` | `/api/aquariums` | Signed-in | Create aquarium (+ optional `deviceName`); creator becomes `owner` |
| `GET` | `/api/aquariums/:id` | `viewer` | Aquarium details, realtime state, configs, 7-day lighting averages |
| `PATCH` | `/api/aquariums/:id` | `owner` | Rename aquarium |
| `DELETE` | `/api/aquariums/:id` | `owner` | Delete aquarium and all related data |
| `POST` | `/api/aquariums/:id/claim` | Signed-in | Claim legacy aquarium that has no owner |
| `POST` | `/api/aquariums/:id/join-requests` | `viewer` | Request to join as member |
| `DELETE` | `/api/aquariums/:id/join-requests/mine` | Signed-in | Cancel your pending join request |
| `GET` | `/api/aquariums/:id/join-requests` | `owner` | List pending join requests |
| `POST` | `/api/aquariums/:id/join-requests/:reqId/approve` | `owner` | Approve request (adds as `member`) |
| `POST` | `/api/aquariums/:id/join-requests/:reqId/reject` | `owner` | Reject request |
| `GET` | `/api/aquariums/:id/members` | `member` | List aquarium members |
| `DELETE` | `/api/aquariums/:id/members/me` | `member` | Leave aquarium (`owner` cannot leave) |
| `DELETE` | `/api/aquariums/:id/members/:userId` | `owner` | Remove a member |
| `GET` | `/api/aquariums/:id/device` | `member` | Get registered device info (or `null`) |
| `POST` | `/api/aquariums/:id/devices` | `owner` | Register device (1 per aquarium; returns `deviceKey` **once**) |
| `POST` | `/api/aquariums/:id/devices/:devId/rotate-key` | `owner` | Generate new `deviceKey` (old key immediately revoked) |
| `DELETE` | `/api/aquariums/:id/devices/:devId` | `owner` | Revoke/delete device |

### Configuration, History & Notifications

| Method | Path | Min Role | Purpose |
| --- | --- | --- | --- |
| `PATCH` | `/api/aquariums/:id/temperature-config` | `member` | Update temperature settings |
| `PATCH` | `/api/aquariums/:id/lighting-config` | `member` | Update lighting mode & schedule |
| `PATCH` | `/api/aquariums/:id/feeder-config` | `member` | Update feeder mode & schedules |
| `PATCH` | `/api/aquariums/:id/system-config` | `member` | Update `pollFrequency`, `timezone`, or `unit` |
| `POST` | `/api/aquariums/:id/feeder/trigger` | `member` | Trigger *Feed Now* (`409` if feeder is not in `MANUAL` mode) |
| `GET` | `/api/aquariums/:id/telemetry` | `viewer` | Telemetry history (`startDate`, `endDate`, `limit` default 40 / max 500) |
| `GET` | `/api/aquariums/:id/telemetry/export?format=csv` | `member` | Download CSV (formula-injection protected) |
| `GET` | `/api/aquariums/:id/notifications` | `viewer` | List notifications (`limit`, `readStatus=read\|unread`) |
| `PATCH` | `/api/aquariums/:id/notifications/read-all` | `member` | Mark all visible notifications as read |
| `PATCH` | `/api/aquariums/:id/notifications/:nid/read` | `member` | Mark one notification as read |
| `DELETE` | `/api/aquariums/:id/notifications/:nid` | `member` | Dismiss notification (per user) |

### Key Config Validation Rules

| Section | Rules |
| --- | --- |
| `tempConfig` | `targetTemp`: `10–35`; `minTempThreshold`/`maxTempThreshold`: `0–40` (`min < max`); `mode`: `AUTOMATIC\|MANUAL`; `manualControlState`: `ON\|OFF`; `unit`: `Celsius\|Fahrenheit` |
| `lightingConfig` | `mode`, `manualControlState`; `schedule`: `startTime` & `endTime` in `hh:mm AM/PM` (`startTime !== endTime`), `isActive` boolean |
| `feederConfig` | `mode`; `schedules`: up to `12` unique `hh:mm AM/PM` entries with `isActive` |
| `systemConfig` | `pollFrequency`: integer `1–60`; `timezone`: valid IANA string; `unit`: `Celsius\|Fahrenheit` |

Unsupported fields return `400`. Successful config updates immediately wake long-polling ESP32 devices.

## 3. Hardware Endpoints (`x-device-key` Required)

Base path: `/api/hardware/:aquariumId`. Returns `401` for invalid key and `403` if the key belongs to a different aquarium.

| Method | Path | Purpose | Success |
| --- | --- | --- | --- |
| `POST` | `/telemetry` | Submit live sensor & actuator state | `201 { "status": "received", "timestamp": "..." }` |
| `POST` | `/telemetry/backlog` | Submit `1–50` queued offline readings | `201 { "accepted": n, "skipped": m }` |
| `GET` | `/config?wait=20&v=<ver>` | Long-poll config (max `wait=25`) | `200` config JSON + `configVersion` |

### Telemetry Validation

* `currentTemp`: `-10` to `60` °C (may be omitted **only** when reporting a sensor fault with a non-empty `event`).
* `heaterStatus` / `ledStatus`: `"ON"` or `"OFF"`; `feederStatus`: `"Idle"` or `"Active"`.
* `measuredAt`: UTC epoch seconds. Must be ≤ 5 min in the future, and ≤ 5 min old (live) or ≤ 7 days old (backlog). Invalid live timestamps fall back to server time; invalid backlog items are skipped.
* `bootReason`: Known abnormal reset text (`task watchdog`, `interrupt watchdog`, `other watchdog`, `crash (panic)`, `brownout (power dip)`, `network task stalled`).

## 4. Common HTTP Status Codes

| Code | Meaning |
| --- | --- |
| `200` / `201` | OK / Created |
| `400` | Validation failed |
| `401` | Missing or invalid JWT / device key |
| `403` | Insufficient role or wrong aquarium for device key |
| `404` | Resource not found (or invalid ID format) |
| `409` | Conflict (already has owner/device, already a member, feeder not manual) |
| `429` | Rate limit exceeded |
| `500` | Unexpected server error |

## Related Docs

* **Start:** [README](../../README.md) | [System Overview](../architecture/system-overview.md) | [Data Flow](../architecture/data-flow.md)
* **Device:** [Hardware Spec](../device/hardware-spec.md) | [Firmware Setup](../device/firmware-setup.md)
* **Backend:** [Database Schema](database-schema.md)
* **Frontend & Ops:** [UI/UX Guide](../frontend/ui-ux-guide.md) | [Deployment](../deployment.md) | [Troubleshooting](../troubleshooting.md) | [Code Reference](../code-reference.md)
