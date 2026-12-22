// multi tenant
import { PGlite } from "@electric-sql/pglite";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

process.env.DATABASE_URL ||= "postgres://localhost/unused";
const { findAccessibleAquarium } = await import("../config/aquarium-repository.js");
const { hasMinimumRole } = await import("../utils/access-roles.js");

const MIGRATIONS_DIR = new URL("../supabase/migrations/", import.meta.url);
const TENANT_MIGRATION = "20261123000000_multi_tenant.sql";

// id user
const USER_IDS = {
    u1: "00000000-0000-4000-8000-000000000001",
    u2: "00000000-0000-4000-8000-000000000002",
    u3: "00000000-0000-4000-8000-000000000003",
    u4: "00000000-0000-4000-8000-000000000004",
};

// database uji
async function createDatabaseBeforeTenantMigration() {
    const db = new PGlite();
    await db.exec(`
        create role anon nologin; create role authenticated nologin; create role supabase_auth_admin nologin;
        create schema auth;
        create table auth.users (id uuid primary key default gen_random_uuid(), email text, raw_user_meta_data jsonb default '{}');
        grant usage on schema auth to supabase_auth_admin;
        grant insert on auth.users to supabase_auth_admin;
        grant usage on schema public to anon, authenticated;
    `);
    const migrationFiles = readdirSync(MIGRATIONS_DIR)
        .filter(file => file.endsWith(".sql") && file < TENANT_MIGRATION)
        .sort();
    for (const file of migrationFiles) await db.exec(readFileSync(new URL(file, MIGRATIONS_DIR), "utf8"));
    for (const [name, id] of Object.entries(USER_IDS)) {
        await db.query("insert into auth.users (id, email) values ($1, $2)", [id, `${name}@example.com`]);
    }
    return db;
}

// akuarium uji
async function insertAquarium(db, id, createdBy = null) {
    await db.query(
        `insert into public.aquariums (id, name, temp_config, lighting_config, feeder_config, system_config, created_by)
         values ($1, $1, '{}', '{}', '{}', '{}', $2)`,
        [id, createdBy],
    );
}

// anggota uji
async function insertMember(db, aquariumId, userId, role, createdAt) {
    await db.query(
        "insert into public.aquarium_members (aquarium_id, user_id, role, created_at) values ($1, $2, $3, $4)",
        [aquariumId, userId, role, createdAt],
    );
}

// daftar owner
async function loadOwners(db) {
    const { rows } = await db.query(
        "select aquarium_id, user_id from public.aquarium_members where role = 'owner' order by aquarium_id",
    );
    return Object.fromEntries(rows.map(row => [row.aquarium_id, row.user_id]));
}

test("migrasi merapikan owner: satu owner per akuarium", async () => {
    const db = await createDatabaseBeforeTenantMigration();
    // a: dua owner, u1 lebih tua
    await insertAquarium(db, "a");
    await insertMember(db, "a", USER_IDS.u1, "owner", "2026-01-01");
    await insertMember(db, "a", USER_IDS.u2, "owner", "2026-02-01");
    // b: tanpa owner, ada created_by
    await insertAquarium(db, "b", USER_IDS.u3);
    await insertMember(db, "b", USER_IDS.u4, "member", "2026-01-01");
    // c: tanpa owner dan tanpa created_by, member tertua jadi owner
    await insertAquarium(db, "c");
    await insertMember(db, "c", USER_IDS.u4, "member", "2026-03-01");
    await insertMember(db, "c", USER_IDS.u3, "member", "2026-01-01");
    // d: kosong
    await insertAquarium(db, "d");

    await db.exec(readFileSync(new URL(TENANT_MIGRATION, MIGRATIONS_DIR), "utf8"));

    assert.deepEqual(await loadOwners(db), { a: USER_IDS.u1, b: USER_IDS.u3, c: USER_IDS.u3 });
    const { rows } = await db.query(
        "select role from public.aquarium_members where aquarium_id = 'a' and user_id = $1",
        [USER_IDS.u2],
    );
    assert.equal(rows[0].role, "member");
});

test("indeks unik menolak owner kedua dan join request ganda", async () => {
    const db = await createDatabaseBeforeTenantMigration();
    await db.exec(readFileSync(new URL(TENANT_MIGRATION, MIGRATIONS_DIR), "utf8"));
    await insertAquarium(db, "a");
    await insertMember(db, "a", USER_IDS.u1, "owner", "2026-01-01");
    await assert.rejects(insertMember(db, "a", USER_IDS.u2, "owner", "2026-01-02"), /aquarium_one_owner/);

    await db.query("insert into public.aquarium_join_requests (aquarium_id, user_id) values ('a', $1)", [USER_IDS.u2]);
    await assert.rejects(
        db.query("insert into public.aquarium_join_requests (aquarium_id, user_id) values ('a', $1)", [USER_IDS.u2]),
        /duplicate key/,
    );
});

test("kolom role admin dan monitoring_public sudah dihapus", async () => {
    const db = await createDatabaseBeforeTenantMigration();
    await db.exec(readFileSync(new URL(TENANT_MIGRATION, MIGRATIONS_DIR), "utf8"));
    const { rows } = await db.query(
        `select table_name, column_name from information_schema.columns
         where table_schema = 'public'
           and ((table_name = 'profiles' and column_name = 'role')
             or (table_name = 'aquariums' and column_name = 'monitoring_public'))`,
    );
    assert.deepEqual(rows, []);
});

test("akses per akuarium: owner, member, dan viewer", async () => {
    const db = await createDatabaseBeforeTenantMigration();
    await db.exec(readFileSync(new URL(TENANT_MIGRATION, MIGRATIONS_DIR), "utf8"));
    await insertAquarium(db, "a");
    await insertMember(db, "a", USER_IDS.u1, "owner", "2026-01-01");
    await insertMember(db, "a", USER_IDS.u2, "member", "2026-01-02");
    // u3 owner di akuarium lain tetap viewer di "a"
    await insertAquarium(db, "b");
    await insertMember(db, "b", USER_IDS.u3, "owner", "2026-01-01");

    const roleOf = async (userId, minimumRole = "viewer") =>
        (await findAccessibleAquarium("a", { userId }, minimumRole, { client: db }))?.role;

    assert.equal(await roleOf(USER_IDS.u1, "owner"), "owner");
    assert.equal(await roleOf(USER_IDS.u2, "member"), "member");
    assert.equal(await roleOf(USER_IDS.u3), "viewer");
    assert.equal(await roleOf(USER_IDS.u4), "viewer");
    await assert.rejects(roleOf(USER_IDS.u3, "member"), { status: 403 });
    await assert.rejects(roleOf(USER_IDS.u2, "owner"), { status: 403 });
    assert.equal(await findAccessibleAquarium("tidak-ada", { userId: USER_IDS.u1 }, "viewer", { client: db }), null);
    assert.equal(hasMinimumRole("owner", "member"), true);
    assert.equal(hasMinimumRole("viewer", "member"), false);
});
