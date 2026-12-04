/*
 * nd_room_objects.c — Single Canonical Room-Object Evaluator & Spot Layout.
 *
 * The sole call site of `ndw_tile_objects()` and sole owner of `s_spots[16][2]`
 * across `mods/nd/seven/`.
 */

#include "nd_room_objects.h"
#include <string.h>

static const int8_t s_spots[ND_ROOM_SPOT_COUNT][2] = {
	{ -16,  26 }, {  16,  26 }, { -28,  12 }, {  28,  12 },
	{ -38,  -6 }, {  38,  -6 }, { -22, -18 }, {  22, -18 },
	{ -52,   0 }, {  52,   0 }, { -46,  24 }, {  46,  24 },
	{ -30,  34 }, {  30,  34 }, { -46, -22 }, {  46, -22 }
};

void nd_room_spot_offset(uint32_t spot_idx, int *dx, int *dy)
{
	uint32_t idx = spot_idx % ND_ROOM_SPOT_COUNT;
	if (dx) *dx = (int)s_spots[idx][0];
	if (dy) *dy = (int)s_spots[idx][1];
}

void nd_seven_spot(uint32_t ref, int *sx, int *sy)
{
	int dx = 0, dy = 0;
	nd_room_spot_offset(ndw_mix(ref), &dx, &dy);
	if (sx) *sx = NDW_CENTER_X + dx;
	if (sy) *sy = NDW_CENTER_Y + dy;
}

static nd_tile_obj_cache_entry_t s_tile_obj_cache[ND_TILE_OBJ_CACHE_SLOTS];
static uint32_t s_tile_obj_hits = 0u;
static uint32_t s_tile_obj_misses = 0u;

static uint32_t tile_signature(const ndw_tile_t *t)
{
	/* Hash semantic tile fields explicitly (never uninitialized struct padding). */
	uint32_t h = 2166136261u;
	h = (h ^ t->biome) * 16777619u;
	h = (h ^ t->exits) * 16777619u;
	h = (h ^ t->flags) * 16777619u;
	for (int i = 0; i < 3; i++) {
		h = (h ^ t->glyph[i]) * 16777619u;
		h = (h ^ t->fg[i]) * 16777619u;
		h = (h ^ t->plant_id[i]) * 16777619u;
	}
	return h;
}

static uint32_t tile_cache_slot(const int16_t pos[4], uint8_t alt_flag)
{
	uint32_t h = (uint32_t)(uint16_t)pos[0] * 73856093u ^
	             (uint32_t)(uint16_t)pos[1] * 19349663u ^
	             (uint32_t)(uint16_t)pos[2] * 83492791u ^
	             (uint32_t)(uint16_t)pos[3] * 2654435761u ^
	             ((uint32_t)alt_flag * 0x9E3779B9u);
	return (h ^ (h >> 16)) & (ND_TILE_OBJ_CACHE_SLOTS - 1u);
}

int nd_room_tile_objects_cached(const ndw_tile_t *t, const int16_t pos[4],
                                int alt, ndw_obj_t out[NDW_MAX_OBJ])
{
	if (!t || !pos || !out)
		return 0;

	uint8_t alt_flag = alt ? 1u : 0u;
	uint32_t sig = tile_signature(t);
	uint32_t slot = tile_cache_slot(pos, alt_flag);
	nd_tile_obj_cache_entry_t *e = &s_tile_obj_cache[slot];

	if (e->valid &&
	    e->alt_flag == alt_flag &&
	    e->tile_sig == sig &&
	    e->pos[0] == pos[0] && e->pos[1] == pos[1] &&
	    e->pos[2] == pos[2] && e->pos[3] == pos[3]) {
		s_tile_obj_hits++;
		if (e->count > 0u)
			memcpy(out, e->objs, (size_t)e->count * sizeof(ndw_obj_t));
		return (int)e->count;
	}

	s_tile_obj_misses++;
	int n = ndw_tile_objects(t, pos, alt, e->objs);
	if (n < 0) n = 0;
	if (n > NDW_MAX_OBJ) n = NDW_MAX_OBJ;

	memcpy(e->pos, pos, sizeof(e->pos));
	e->tile_sig = sig;
	e->alt_flag = alt_flag;
	e->count = (uint8_t)n;
	e->valid = 1u;
	if (n > 0)
		memcpy(out, e->objs, (size_t)n * sizeof(ndw_obj_t));
	return n;
}

void nd_room_tile_objects_cache_reset(void)
{
	memset(s_tile_obj_cache, 0, sizeof(s_tile_obj_cache));
	s_tile_obj_hits = 0u;
	s_tile_obj_misses = 0u;
}

uint32_t nd_room_tile_objects_cache_hits(void)
{
	return s_tile_obj_hits;
}

uint32_t nd_room_tile_objects_cache_misses(void)
{
	return s_tile_obj_misses;
}
