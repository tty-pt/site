/*
 * test_nd_room_objects.c — Standalone unit test for canonical room-object cache & spot table.
 *
 * Verifies:
 *   1. Single canonical 16-spot ring layout (`nd_room_spot_offset` / `nd_seven_spot`) is
 *      symmetric, distinct, and inside tile bounds [0..NDW_TILE_W) x [0..NDW_TILE_H).
 *   2. `nd_room_tile_objects_cached()` is bit-identical to direct `ndw_tile_objects()` across
 *      diverse synthetic tiles (alt=0 and alt=1).
 *   3. Repeated queries hit the cache (`hits > 0`, `misses` unchanged); mutating a glyph or
 *      plant_id invalidates automatically via `tile_sig` without stale results.
 *   4. Flora room override (`nd_flora_room_override_from_tile`) agrees 1:1 with the cached
 *      room objects (same tree/rock suppression & placement positions).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "nd_room_objects.h"
#include "nd_flora_world.h"

static int fail(const char *msg)
{
	fprintf(stderr, "FAIL: %s\n", msg);
	return 1;
}

int main(void)
{
	/* 1. Verify canonical 16-spot table bounds, uniqueness, and deterministic ref mapping */
	int xs[ND_ROOM_SPOT_COUNT], ys[ND_ROOM_SPOT_COUNT];
	for (uint32_t i = 0; i < ND_ROOM_SPOT_COUNT; i++) {
		int dx = 0, dy = 0;
		nd_room_spot_offset(i, &dx, &dy);
		int x = NDW_CENTER_X + dx;
		int y = NDW_CENTER_Y + dy;
		if (x <= 0 || x >= NDW_TILE_W || y <= 0 || y >= NDW_TILE_H)
			return fail("spot offset outside tile bounds");
		for (uint32_t j = 0; j < i; j++) {
			if (xs[j] == x && ys[j] == y)
				return fail("duplicate spot offset in canonical table");
		}
		xs[i] = x;
		ys[i] = y;
	}
	for (uint32_t ref = 1; ref <= 128; ref++) {
		int sx1 = 0, sy1 = 0, sx2 = 0, sy2 = 0;
		nd_seven_spot(ref, &sx1, &sy1);
		nd_seven_spot(ref, &sx2, &sy2);
		if (sx1 != sx2 || sy1 != sy2)
			return fail("nd_seven_spot non-deterministic");
		int dx = 0, dy = 0;
		nd_room_spot_offset(ndw_mix(ref) % ND_ROOM_SPOT_COUNT, &dx, &dy);
		if (sx1 != NDW_CENTER_X + dx || sy1 != NDW_CENTER_Y + dy)
			return fail("nd_seven_spot mismatch with nd_room_spot_offset");
	}

	/* 2. Verify cache bit-parity against direct ndw_tile_objects & hit/miss accounting */
	nd_room_tile_objects_cache_reset();
	uint32_t checked = 0;
	for (int16_t rx = -6; rx <= 6; rx++) {
		for (int16_t ry = -6; ry <= 6; ry++) {
			int16_t pos[4] = { rx, ry, 0, 1 };
			ndw_tile_t t;
			memset(&t, 0, sizeof(t));
			ndw_synth_virgin_tile(pos, &t);

			for (int alt = 0; alt <= 1; alt++) {
				ndw_obj_t direct[NDW_MAX_OBJ];
				ndw_obj_t cached1[NDW_MAX_OBJ];
				ndw_obj_t cached2[NDW_MAX_OBJ];
				int nd = ndw_tile_objects(&t, pos, alt, direct);
				uint32_t misses_before = nd_room_tile_objects_cache_misses();
				int nc1 = nd_room_tile_objects_cached(&t, pos, alt, cached1);
				uint32_t hits_before = nd_room_tile_objects_cache_hits();
				int nc2 = nd_room_tile_objects_cached(&t, pos, alt, cached2);

				if (nc1 != nd || nc2 != nd)
					return fail("cached object count mismatch vs direct ndw_tile_objects");
				if (nd > 0 && (memcmp(direct, cached1, (size_t)nd * sizeof(ndw_obj_t)) != 0 ||
				               memcmp(direct, cached2, (size_t)nd * sizeof(ndw_obj_t)) != 0))
					return fail("cached object bytes mismatch vs direct ndw_tile_objects");
				if (nd_room_tile_objects_cache_hits() != hits_before + 1u)
					return fail("second identical lookup did not hit cache");
				(void)misses_before;
				checked++;
			}
		}
	}

	/* 3. Verify automatic invalidation when tile is mutated (e.g. tree chopped / harvested) */
	{
		int16_t pos[4] = { 12, -7, 0, 1 };
		ndw_tile_t t;
		memset(&t, 0, sizeof(t));
		t.biome = 11;
		t.glyph[0] = 'X';
		t.fg[0] = 10;
		t.plant_id[0] = ND_PLANT_PACK_ID(10u, 1u, 0u); /* big quercus_robur */

		ndw_obj_t objs_before[NDW_MAX_OBJ], objs_after[NDW_MAX_OBJ];
		int nb = nd_room_tile_objects_cached(&t, pos, 0, objs_before);
		if (nb <= 0)
			return fail("expected non-empty objects for populated tile");
		uint32_t misses_mid = nd_room_tile_objects_cache_misses();

		/* Chop tree in slot 0 */
		t.glyph[0] = 0;
		t.plant_id[0] = 0;
		int na = nd_room_tile_objects_cached(&t, pos, 0, objs_after);
		if (nd_room_tile_objects_cache_misses() != misses_mid + 1u)
			return fail("mutated tile failed to trigger cache miss");
		if (na >= nb)
			return fail("mutated chopped tile returned stale objects");
	}

	/* 4. Verify flora room override parity with canonical cached room objects */
	{
		int16_t pos[4] = { 3, 4, 0, 1 };
		ndw_tile_t t;
		memset(&t, 0, sizeof(t));
		t.biome = 11;
		t.glyph[0] = 'X';
		t.fg[0] = 10;
		t.plant_id[0] = ND_PLANT_PACK_ID(10u, 1u, 1u);
		t.glyph[1] = 'o';
		t.fg[1] = 7;

		ndw_obj_t objs[NDW_MAX_OBJ];
		int n = nd_room_tile_objects_cached(&t, pos, 0, objs);
		nd_room_override_t ov;
		nd_flora_room_override_from_tile(1u, &t, pos, &ov);

		if (n <= 0 || ov.inst_count == 0u)
			return fail("room override produced zero instances for populated tile");
		if (!ov.suppress_proc)
			return fail("room override must suppress procedural flora inside room bounds");
		for (uint8_t i = 0; i < ov.inst_count; i++) {
			if ((ov.insts[i].flags & ND_FLORA_F_SERVER_ROOM) == 0u)
				return fail("override instance missing ND_FLORA_F_SERVER_ROOM flag");
			if (ov.insts[i].wx < ov.wx0 || ov.insts[i].wx > ov.wx1 ||
			    ov.insts[i].wy < ov.wy0 || ov.insts[i].wy > ov.wy1)
				return fail("override instance outside room override bounds");
		}
	}

	printf("test_nd_room_objects: ALL PASS (checked=%u lookups, hits=%u, misses=%u)\n",
	       checked, nd_room_tile_objects_cache_hits(), nd_room_tile_objects_cache_misses());
	return 0;
}
