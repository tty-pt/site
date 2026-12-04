/*
 * nd_room_objects.h — Single Canonical Room-Object Evaluator & Spot Layout.
 *
 * Pure C99, zero GL, zero DOM, deterministic, worker-safe.
 * Centralizes:
 *   1. The single canonical 16-slot entity placement ring (`s_spots[16][2]`)
 *      used by room entity rendering, tracking, and spatial resolution.
 *   2. Direct-mapped content-addressed caching of `ndw_tile_objects()` so
 *      rendering, collision (`nd_seven_motion.c`), object tracking
 *      (`nd_seven_objects.c`), and flora room overrides (`nd_flora_world.c`)
 *      share one single canonical evaluation per loaded room tile.
 */

#ifndef ND_ROOM_OBJECTS_H
#define ND_ROOM_OBJECTS_H

#include <stdint.h>
#include <stddef.h>
#include <nd/seven-world.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ND_ROOM_SPOT_COUNT       16u
#define ND_TILE_OBJ_CACHE_SLOTS  64u

typedef struct {
	int16_t   pos[4];
	uint32_t  tile_sig;   /* deterministic FNV-1a hash of ndw_tile_t fields */
	uint8_t   alt_flag;   /* 0 or 1 (ndw_tile_objects `alt` parameter) */
	uint8_t   valid;
	uint8_t   count;
	uint8_t   pad;
	ndw_obj_t objs[NDW_MAX_OBJ];
} nd_tile_obj_cache_entry_t;

/* Canonical 16-spot offset from tile center (NDW_CENTER_X, NDW_CENTER_Y). */
void nd_room_spot_offset(uint32_t spot_idx, int *dx, int *dy);

/* Deterministic tile-local entity coordinates for a server entity ref. */
void nd_seven_spot(uint32_t ref, int *sx, int *sy);

/* Content-addressed cached wrapper around canonical `ndw_tile_objects()`.
 * Automatically re-evaluates on any tile field mutation (harvest/chop/edit). */
int nd_room_tile_objects_cached(const ndw_tile_t *t, const int16_t pos[4],
                                int alt, ndw_obj_t out[NDW_MAX_OBJ]);

/* Cache control & telemetry (primarily for tests / world resets). */
void     nd_room_tile_objects_cache_reset(void);
uint32_t nd_room_tile_objects_cache_hits(void);
uint32_t nd_room_tile_objects_cache_misses(void);

#ifdef __cplusplus
}
#endif

#endif /* ND_ROOM_OBJECTS_H */
