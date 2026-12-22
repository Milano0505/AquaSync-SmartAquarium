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

## 2. Tables & Columns

| Table | Primary Key | Key Columns & Types | Purpose & Constraints |
| --- | --- | --- | --- |
| `profiles` | `id` (`uuid`, FK `auth.users`) | `full_name text`, `email text` (unique, lowercase), `photo_url text`, `created_at timestamptz`, `updated_at timestamptz` | User profile. Auto-created by trigger `on_auth_user_created`. |
| `aquariums` | `id` (`text`, `^[A-Za-z0-9_-]{1,64}$`) | `name text`, `hardware_info jsonb`, `temp_config jsonb`, `lighting_config jsonb`, `feeder_config jsonb`, `system_config jsonb`, `feeder_last_triggered_at timestamptz`, `created_by uuid`, `created_at timestamptz`, `updated_at timestamptz` | Tenant root storing aquarium metadata and all JSONB control settings. |
| `aquarium_members` | `(aquarium_id, user_id)` | `aquarium_id text`, `user_id uuid`, `role text` (`owner` \| `member`), `created_at timestamptz` | Membership per aquarium. Partial unique index `aquarium_one_owner` enforces **1 owner per aquarium**. `viewer` is not stored. |
| `aquarium_join_requests` | `id` (`uuid`) | `aquarium_id text`, `user_id uuid`, `created_at timestamptz` | Pending join requests, unique `(aquarium_id, user_id)`. Deleted when approved, rejected, or cancelled. |
| `devices` | `id` (`uuid`) | `aquarium_id text` (unique), `name text`, `key_hash text` (unique), `created_by uuid`, `created_at timestamptz` | Registered ESP32s. `devices_one_per_aquarium` enforces 1 device/aquarium. Stores SHA-256 `key_hash` only; plaintext key is never stored. |
| `device_state` | `aquarium_id` (`text`) | `current_temp numeric(4,1)`, `heater_status text`, `led_status text`, `feeder_status text`, `last_updated timestamptz`, `offline_notified boolean`, `sensor_error_notified boolean`, `last_history_at timestamptz` | Realtime snapshot (1 row/aquarium, auto-created by trigger `on_aquarium_created`). Separated from `aquariums` to avoid write contention on config rows. |
| `telemetry_history` | `id` (`bigint` identity) | `aquarium_id text`, `recorded_at timestamptz`, `temp numeric(4,1)` (`-10..60`), `heater_state text`, `led_state text`, `feeder_state text`, `event text`, `changes text[]` | Historical readings. Unique `(aquarium_id, recorded_at)` prevents backlog duplicates; indexed on `(aquarium_id, recorded_at desc)`. |
| `lighting_usage` | `(aquarium_id, day)` | `aquarium_id text`, `day date`, `on_seconds numeric`, `off_seconds numeric` | Daily lamp ON/OFF duration in aquarium timezone (7-day rolling window). |
| `notifications` | `id` (`uuid`) | `scope text` (`aquarium` \| `user`), `aquarium_id text`, `recipient_id uuid`, `actor_id uuid`, `actor_name text`, `title text`, `message text`, `type text` (`info` \| `alert` \| `success`), `dedupe_key text`, `created_at timestamptz` | Shared aquarium alerts or personal user alerts. Partial unique index `(aquarium_id, dedupe_key)` prevents duplicate alerts. |
| `notification_states` | `(notification_id, user_id)` | `notification_id uuid`, `user_id uuid`, `read_at timestamptz`, `dismissed_at timestamptz` | Per-user read and dismiss tracking. |

All aquarium-owned foreign keys use `ON DELETE CASCADE`; `created_by` / `actor_id` use `ON DELETE SET NULL`.

## 3. Default Config JSONB

Created by `backend/config/default-aquarium.js` (everything starts Manual & OFF):

```json
{
    "temp_config": { "unit": "Celsius", "targetTemp": 29, "minTempThreshold": 28, "maxTempThreshold": 30, "mode": "MANUAL", "manualControlState": "OFF" },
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

* [README](../../README.md)
* [System Overview](../architecture/system-overview.md)
* [Telemetry & Control Data Flow](../architecture/data-flow.md)
* [Authentication & Authorization](../architecture/auth-and-authorization.md)
* [Hardware Spec & Pinout](../device/hardware-spec.md)
* [Firmware Setup & Operation](../device/firmware-setup.md)
* [API Reference](api-reference.md)
* [Web App Architecture](../frontend/web-architecture.md)
* [Dashboard UI/UX Guide](../frontend/ui-ux-guide.md)
* [Deployment Guide](../deployment.md)
* [Troubleshooting Guide](../troubleshooting.md)
* [Code Reference](../code-reference.md)
