# Database Schema

Database: **Supabase PostgreSQL** (`public` schema, 10 tables, managed via 6 SQL migrations in `backend/supabase/migrations/`).

> Schema changes must always be added as a **new migration** (`npx supabase migration new <name>`). Never edit existing migrations or add RLS policies/`GRANT`s.

## 1. Entity Relationship Diagram

```mermaid
erDiagram
    AUTH_USERS ||--|| PROFILES : creates
    PROFILES ||--o{ AQUARIUM_MEMBERS : joins
    AQUARIUMS ||--o{ AQUARIUM_MEMBERS : has
    AQUARIUMS ||--o| DEVICES : owns
    AQUARIUMS ||--|| DEVICE_STATE : tracks
    AQUARIUMS ||--o{ TELEMETRY_HISTORY : logs
    AQUARIUMS ||--o{ LIGHTING_USAGE : counts
    AQUARIUMS ||--o{ AQUARIUM_JOIN_REQUESTS : receives
    PROFILES ||--o{ AQUARIUM_JOIN_REQUESTS : sends
    AQUARIUMS ||--o{ NOTIFICATIONS : emits
    PROFILES ||--o{ NOTIFICATIONS : receives
    NOTIFICATIONS ||--o{ NOTIFICATION_STATES : tracks
    PROFILES ||--o{ NOTIFICATION_STATES : reads
```

## 2. Tables Overview

| Table | Primary Key | Purpose & Key Constraints |
| --- | --- | --- |
| `profiles` | `id` (`uuid`, FK `auth.users`) | User profile (`full_name`, lowercase unique `email`, `photo_url`). Auto-created by trigger `on_auth_user_created`. |
| `aquariums` | `id` (`text`, `^[A-Za-z0-9_-]{1,64}$`) | Tenant root. Stores `name`, JSONB configs (`hardware_info`, `temp_config`, `lighting_config`, `feeder_config`, `system_config`), and `feeder_last_triggered_at`. |
| `aquarium_members` | `(aquarium_id, user_id)` | Membership (`role` ∈ `owner`, `member`). Partial unique index `aquarium_one_owner` enforces **1 owner per aquarium**. `viewer` is not stored. |
| `aquarium_join_requests` | `id` (`uuid`) | Pending join requests, unique `(aquarium_id, user_id)`. Deleted when approved, rejected, or cancelled. |
| `devices` | `id` (`uuid`) | Registered ESP32s. Unique `aquarium_id` (`devices_one_per_aquarium`) and unique `key_hash` (SHA-256). Plaintext key is never stored. |
| `device_state` | `aquarium_id` (`text`) | Realtime snapshot (1 row/aquarium, auto-created by trigger `on_aquarium_created`). Separated from `aquariums` to avoid write contention on config rows. |
| `telemetry_history` | `id` (`bigint` identity) | Historical readings (`temp` −10..60, states, `event`, `changes text[]`). Unique `(aquarium_id, recorded_at)` prevents backlog duplicates. |
| `lighting_usage` | `(aquarium_id, day)` | Daily `on_seconds` / `off_seconds` in aquarium timezone (7-day retention). |
| `notifications` | `id` (`uuid`) | `scope` = `aquarium` (shared) or `user` (personal). Optional unique `(aquarium_id, dedupe_key)` prevents duplicate alerts. |
| `notification_states` | `(notification_id, user_id)` | Per-user `read_at` and `dismissed_at` timestamps. |

All aquarium-owned foreign keys use `ON DELETE CASCADE`; `created_by` / `actor_id` use `ON DELETE SET NULL`.

## 3. Default Config JSONB

Created by `backend/config/default-aquarium.js` (everything starts Manual & OFF):

```json
{
    "temp_config": { "unit": "Celsius", "targetTemp": 24, "minTempThreshold": 20, "maxTempThreshold": 30, "mode": "MANUAL", "manualControlState": "OFF" },
    "lighting_config": { "mode": "MANUAL", "manualControlState": "OFF", "schedule": { "startTime": null, "endTime": null, "durationHours": null, "isActive": false } },
    "feeder_config": { "mode": "MANUAL", "schedules": [] },
    "system_config": { "pollFrequency": 30, "timezone": "Asia/Jakarta" }
}
```

## 4. `telemetry_history.changes` Column

Tracks what changed compared to the previous record for the same aquarium (used by Data History filters):

* `heater`, `led`, `feeder`: state toggled
* `temp`: temperature changed by `>= 0.5 °C`
* `system`: `event` text changed

## 5. Migrations History

| Migration | Summary |
| --- | --- |
| `20261028000000_init.sql` | Initial 9 tables, triggers, RLS enabled, `anon`/`authenticated` revoked |
| `20261028040017_viewer_monitoring.sql` | Added `monitoring_public` (later removed) |
| `20261028041718_one_device_per_aquarium.sql` | Enforced 1 device per aquarium |
| `20261103000000_telemetry_changes.sql` | Added `changes text[]` and backfilled existing rows |
| `20261103010000_function_search_path.sql` | Locked `search_path = ''` on `create_device_state()` |
| `20261123000000_multi_tenant.sql` | Enforced 1 owner/aquarium, added `aquarium_join_requests`, dropped global `role` and `monitoring_public` |

## 6. Database Security & Connection

* **Locked Down:** RLS is enabled on all 10 tables with **zero policies**, all privileges are revoked from `anon` and `authenticated` (including future objects via `ALTER DEFAULT PRIVILEGES`), and the Supabase Data API is turned off (`503 PGRST002` on `/rest/v1` is normal).
* **Backend Access Only:** Express connects directly via `pg.Pool` using the `postgres` role through the **Session pooler** (port `5432`, max `5` connections by default, parameterized queries `$1..$n`).

## Related Docs

* **Start:** [README](../../README.md) | [System Overview](../architecture/system-overview.md) | [Data Flow](../architecture/data-flow.md)
* **Device:** [Hardware Spec](../device/hardware-spec.md) | [Firmware Setup](../device/firmware-setup.md)
* **Backend:** [API Reference](api-reference.md)
* **Frontend & Ops:** [UI/UX Guide](../frontend/ui-ux-guide.md) | [Deployment](../deployment.md) | [Troubleshooting](../troubleshooting.md) | [Code Reference](../code-reference.md)
