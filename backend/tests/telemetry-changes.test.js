// perubahan telemetry
import { PGlite } from "@electric-sql/pglite";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { detectTelemetryChanges, toTelemetrySnapshot } from "../utils/telemetry-changes.js";

const MIGRATIONS_DIR = new URL("../supabase/migrations/", import.meta.url);
const CHANGES_MIGRATION = "20261103000000_telemetry_changes.sql";

// catatan dasar
const baseRecord = { temp: 25, heaterState: "OFF", ledState: "ON", feederState: "Idle", event: "Telemetry update" };
const withChange = patch => ({ ...baseRecord, ...patch });

test("catatan pertama tanpa pembanding tidak punya perubahan", () => {
    assert.deepEqual(detectTelemetryChanges(null, baseRecord), []);
});

test("tidak ada yang berubah menghasilkan daftar kosong", () => {
    assert.deepEqual(detectTelemetryChanges(baseRecord, { ...baseRecord }), []);
});

test("satu perubahan menghasilkan satu nama filter", () => {
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ heaterState: "ON" })), ["heater"]);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ ledState: "OFF" })), ["led"]);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ feederState: "Active" })), ["feeder"]);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ temp: 25.5 })), ["temp"]);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ event: "Temperature too high" })), ["system"]);
});

test("suhu hanya ditandai kalau berubah minimal 0,5 derajat, naik atau turun", () => {
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ temp: 25.1 })), []);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ temp: 25.4 })), []);
    assert.deepEqual(detectTelemetryChanges(baseRecord, withChange({ temp: 24.5 })), ["temp"]);
    // selisih 24.9 - 24.4 di floating point sedikit di bawah 0.5, tetap harus dihitung
    assert.deepEqual(detectTelemetryChanges(withChange({ temp: 24.4 }), withChange({ temp: 24.9 })), ["temp"]);
});

test("beberapa perubahan sekaligus menghasilkan beberapa nama filter", () => {
    const changes = detectTelemetryChanges(baseRecord, withChange({ heaterState: "ON", ledState: "OFF", temp: 24 }));
    assert.deepEqual(changes.sort(), ["heater", "led", "temp"]);
});

test("suhu dibandingkan setelah dibulatkan seperti kolom database", () => {
    // di database tersimpan 24.3, kiriman baru 24.25 ikut dibulatkan ke 24.3 sehingga tidak dianggap berubah
    const stored = withChange({ temp: 24.3 });
    const incoming = toTelemetrySnapshot(
        { currentTemp: 24.25, heaterStatus: "OFF", ledStatus: "ON", feederStatus: "Idle" },
        undefined,
    );
    assert.equal(incoming.temp, 24.3);
    assert.equal(incoming.event, "Telemetry update");
    assert.deepEqual(detectTelemetryChanges(stored, incoming), []);
    assert.equal(toTelemetrySnapshot({ currentTemp: -2.25 }, "").temp, -2.3);
});

test("migrasi mengisi data lama per akuarium dengan aturan yang sama", async () => {
    const migrationFiles = readdirSync(MIGRATIONS_DIR)
        .filter(file => file.endsWith(".sql"))
        .sort();
    const db = new PGlite();
    await db.exec(`
        create role anon nologin; create role authenticated nologin; create role supabase_auth_admin nologin;
        create schema auth;
        create table auth.users (id uuid primary key default gen_random_uuid(), email text, raw_user_meta_data jsonb default '{}');
        grant usage on schema auth to supabase_auth_admin;
        grant insert on auth.users to supabase_auth_admin;
        grant usage on schema public to anon, authenticated;
    `);
    for (const file of migrationFiles.filter(name => name !== CHANGES_MIGRATION)) {
        await db.exec(readFileSync(new URL(file, MIGRATIONS_DIR), "utf8"));
    }

    for (const id of ["aq1", "aq2"]) {
        await db.query(
            `insert into public.aquariums (id, name, temp_config, lighting_config, feeder_config, system_config)
             values ($1, $1, '{}', '{}', '{}', '{}')`,
            [id],
        );
    }
    // aq1: 4 catatan, aq2: 1 catatan
    await db.exec(`
        insert into public.telemetry_history (aquarium_id, recorded_at, temp, heater_state, led_state, feeder_state, event) values
        ('aq1', '2026-11-01 10:00:00+00', 25.0, 'OFF', 'ON',  'Idle',   'Telemetry update'),
        ('aq1', '2026-11-01 10:01:00+00', 25.0, 'OFF', 'ON',  'Idle',   'Telemetry update'),
        ('aq1', '2026-11-01 10:02:00+00', 25.4, 'ON',  'OFF', 'Idle',   'Telemetry update'),
        ('aq1', '2026-11-01 10:03:00+00', 26.0, 'ON',  'OFF', 'Active', 'Temperature too high'),
        ('aq2', '2026-11-01 10:00:30+00', 20.0, 'ON',  'ON',  'Idle',   'Telemetry update')
    `);
    await db.exec(readFileSync(new URL(CHANGES_MIGRATION, MIGRATIONS_DIR), "utf8"));

    const { rows } = await db.query(
        "select aquarium_id, changes from public.telemetry_history order by aquarium_id, recorded_at",
    );
    assert.deepEqual(
        rows.map(row => [row.aquarium_id, [...row.changes].sort()]),
        [
            ["aq1", []],
            ["aq1", []],
            ["aq1", ["heater", "led"]], // suhu naik 0,4: di bawah ambang
            ["aq1", ["feeder", "system", "temp"]], // suhu naik 0,6
            ["aq2", []],
        ],
    );
});
