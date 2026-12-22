// cache TTL
import assert from "node:assert/strict";
import { test } from "node:test";
import { createTtlCache } from "../utils/ttl-cache.js";

test("getOrLoad tidak mengisi ulang cache jika di-clear saat query sedang berjalan", async () => {
    const cache = createTtlCache({ ttlMs: 60_000 });
    let resolveLoad;
    const pending = cache.getOrLoad("k1", () => new Promise(resolve => (resolveLoad = resolve)));

    cache.clear();
    resolveLoad({ deviceId: "old" });

    assert.deepEqual(await pending, { deviceId: "old" });
    assert.equal(cache.get("k1"), undefined);
});

test("getOrLoad mendukung cacheNull untuk kunci perangkat yang tidak ditemukan", async () => {
    const cache = createTtlCache({ ttlMs: 60_000 });
    let calls = 0;
    const loader = async () => {
        calls += 1;
        return null;
    };

    assert.equal(await cache.getOrLoad("missing", loader, { cacheNull: true }), null);
    assert.equal(await cache.getOrLoad("missing", loader, { cacheNull: true }), null);
    assert.equal(calls, 1);

    // tanpa cacheNull tidak menyimpan null
    assert.equal(await cache.getOrLoad("uncached", loader), null);
    assert.equal(cache.get("uncached"), undefined);
    assert.equal(calls, 2);
});
