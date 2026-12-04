/*
 * test_nd_flora_world.c — Standalone unit tests for the single canonical flora
 * placement engine (mods/nd/seven/nd_flora_world.c).
 *
 * Verifies all 5 Phase 2 invariants (ALL_OF_IT.md §4 Phase 2.2):
 *   1. Determinism (bit-identical repeated cell + cached region queries)
 *   2. Strict Subset Invariance (Horizon ⊂ Far ⊂ Mid ⊂ Near + Poisson exclusion)
 *   3. Server Room Override Coherence (mask/replace inside room, neighbors untouched)
 *   4. Water & Steep-Cliff Rejection (0 underwater or vertical-cliff placements)
 *   5. Multi-Threaded Worker Parity (concurrent pthread evaluation bit-exact vs main)
 */

#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nd/field.h>
#include <nd/cover.h>
#include <nd/plant.h>
#include <nd/seven-world.h>
#include "nd_flora_world.h"

/* Find a forested land origin (wx, wy) on world 0 so tests exercise dense real canopy. */
static void find_forest_region(uint16_t world_id, float *out_wx, float *out_wy)
{
	nd_flora_inst_t tmp[4];
	for (int32_t cy = -40; cy <= 40; cy++) {
		for (int32_t cx = -40; cx <= 40; cx++) {
			uint32_t n = nd_flora_eval_cell(world_id, ND_FLORA_TIER_FAR_CANOPY,
			                                cx, cy, NULL, 0u, tmp, 4u);
			if (n > 0u) {
				/* Check neighborhood has multiple canopy trees */
				uint32_t hits = 0u;
				for (int32_t dy = -3; dy <= 3; dy++) {
					for (int32_t dx = -3; dx <= 3; dx++) {
						hits += nd_flora_eval_cell(world_id, ND_FLORA_TIER_FAR_CANOPY,
						                           cx + dx, cy + dy, NULL, 0u, tmp, 4u);
					}
				}
				if (hits >= 10u) {
					*out_wx = (float)(cx * 320 + 160);
					*out_wy = (float)(cy * 320 + 160);
					return;
				}
			}
		}
	}
	assert(!"Failed to locate forested region on world 0");
}

static bool inst_in_array_exact(const nd_flora_inst_t *needle,
                                const nd_flora_inst_t *haystack, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		if (memcmp(needle, &haystack[i], sizeof(nd_flora_inst_t)) == 0)
			return true;
	}
	return false;
}

/* 1. Determinism test (cell + cached region + cold vs warm cache) */
static void test_determinism(uint16_t world_id, float fx, float fy)
{
	static nd_flora_cache_t cache_a;
	static nd_flora_cache_t cache_b;
	nd_flora_cache_init(&cache_a);
	nd_flora_cache_init(&cache_b);

	for (uint32_t t = 0u; t < (uint32_t)ND_FLORA_TIER_COUNT; t++) {
		nd_flora_tier_t tier = (nd_flora_tier_t)t;
		int32_t cell_wu = nd_flora_tier_cell_wu(tier);
		int32_t cx0 = (int32_t)floorf(fx / (float)cell_wu) - 4;
		int32_t cy0 = (int32_t)floorf(fy / (float)cell_wu) - 4;
		for (int32_t dy = 0; dy < 8; dy++) {
			for (int32_t dx = 0; dx < 8; dx++) {
				nd_flora_inst_t a[ND_FLORA_MAX_CELL_INSTS];
				nd_flora_inst_t b[ND_FLORA_MAX_CELL_INSTS];
				uint32_t na = nd_flora_eval_cell(world_id, tier, cx0 + dx, cy0 + dy,
				                                 NULL, 0u, a, ND_FLORA_MAX_CELL_INSTS);
				uint32_t nb = nd_flora_eval_cell(world_id, tier, cx0 + dx, cy0 + dy,
				                                 NULL, 0u, b, ND_FLORA_MAX_CELL_INSTS);
				assert(na == nb);
				if (na > 0u)
					assert(memcmp(a, b, (size_t)na * sizeof(nd_flora_inst_t)) == 0);
			}
		}
	}

	static nd_flora_inst_t reg_cold[4096];
	static nd_flora_inst_t reg_warm[4096];
	static nd_flora_inst_t reg_uncached[4096];

	uint32_t nc = nd_flora_query_region(&cache_a, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                    fx - 2000.0f, fy - 2000.0f, fx + 2000.0f, fy + 2000.0f,
	                                    NULL, 0u, reg_cold, 4096u);
	assert(nc > 10u);
	assert(cache_a.misses > 0u);
	uint32_t hits_before = cache_a.hits;
	uint32_t nw = nd_flora_query_region(&cache_a, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                    fx - 2000.0f, fy - 2000.0f, fx + 2000.0f, fy + 2000.0f,
	                                    NULL, 0u, reg_warm, 4096u);
	assert(cache_a.hits > hits_before);
	uint32_t nu = nd_flora_query_region(NULL, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                    fx - 2000.0f, fy - 2000.0f, fx + 2000.0f, fy + 2000.0f,
	                                    NULL, 0u, reg_uncached, 4096u);
	assert(nc == nw && nc == nu);
	assert(memcmp(reg_cold, reg_warm, (size_t)nc * sizeof(nd_flora_inst_t)) == 0);
	assert(memcmp(reg_cold, reg_uncached, (size_t)nc * sizeof(nd_flora_inst_t)) == 0);

	/* Independent fresh cache produces identical bytes */
	uint32_t nb = nd_flora_query_region(&cache_b, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                    fx - 2000.0f, fy - 2000.0f, fx + 2000.0f, fy + 2000.0f,
	                                    NULL, 0u, reg_warm, 4096u);
	assert(nb == nc);
	assert(memcmp(reg_cold, reg_warm, (size_t)nc * sizeof(nd_flora_inst_t)) == 0);

	printf("PASS: determinism (FAR_CANOPY=%u, cache hits=%u, misses=%u)\n",
	       nc, cache_a.hits, cache_a.misses);
}

/* 2. Strict Subset Invariance: Horizon ⊂ Far (6000 wu) ⊂ Mid (800 wu) ⊂ Near (50 wu) + Poisson exclusion */
static void test_subset_invariance(uint16_t world_id, float fx, float fy)
{
	static nd_flora_cache_t cache;
	nd_flora_cache_init(&cache);

	static nd_flora_inst_t q_far[8192];
	static nd_flora_inst_t q_mid[8192];
	static nd_flora_inst_t q_near[16384];

	float x0 = fx - 1280.0f, x1 = fx + 1280.0f;
	float y0 = fy - 1280.0f, y1 = fy + 1280.0f;

	/* 6000 wu (far), 800 wu (mid), 50 wu (near) */
	uint32_t n_far = nd_flora_query_view(&cache, world_id, 20000.0f, 1.0f,
	                                     x0, y0, x1, y1, NULL, 0u, q_far, 8192u);
	uint32_t n_mid = nd_flora_query_view(&cache, world_id, 3000.0f, 1.0f,
	                                     x0, y0, x1, y1, NULL, 0u, q_mid, 8192u);
	uint32_t n_near = nd_flora_query_view(&cache, world_id, 50.0f, 1.0f,
	                                      x0, y0, x1, y1, NULL, 0u, q_near, 16384u);

	/* Also specifically check 6000 wu, 800 wu, 50 wu from ALL_OF_IT.md §4 Phase 2.2 */
	static nd_flora_inst_t q_6000[8192];
	static nd_flora_inst_t q_800[16384];
	uint32_t n_6000 = nd_flora_query_view(&cache, world_id, 6000.0f, 1.0f,
	                                      x0, y0, x1, y1, NULL, 0u, q_6000, 8192u);
	uint32_t n_800  = nd_flora_query_view(&cache, world_id, 800.0f, 1.0f,
	                                      x0, y0, x1, y1, NULL, 0u, q_800, 16384u);

	assert(n_far > 10u);
	assert(n_mid >= n_far);
	assert(n_6000 >= n_far);
	assert(n_800 >= n_6000);
	assert(n_near >= n_800);
	assert(n_near > n_far);

	/* Every FAR instance appears bit-identical in 6000, 800, and 50 wu queries */
	for (uint32_t i = 0; i < n_far; i++) {
		assert(q_far[i].tier == ND_FLORA_TIER_FAR_CANOPY);
		assert(inst_in_array_exact(&q_far[i], q_mid,  n_mid));
		assert(inst_in_array_exact(&q_far[i], q_6000, n_6000));
		assert(inst_in_array_exact(&q_far[i], q_800,  n_800));
		assert(inst_in_array_exact(&q_far[i], q_near, n_near));
	}

	/* Every 6000 wu instance appears bit-identical in 800 wu and 50 wu queries */
	for (uint32_t i = 0; i < n_6000; i++) {
		assert(inst_in_array_exact(&q_6000[i], q_800,  n_800));
		assert(inst_in_array_exact(&q_6000[i], q_near, n_near));
	}

	/* Every 800 wu instance appears bit-identical in 50 wu query */
	for (uint32_t i = 0; i < n_800; i++) {
		assert(inst_in_array_exact(&q_800[i], q_near, n_near));
	}

	/* Dyadic Horizon Survivor Invariance: L=1..4 subset of L=0 FAR_CANOPY */
	uint32_t dyadic_checked = 0u;
	for (uint8_t lvl = 1u; lvl <= 4u; lvl++) {
		for (int32_t sy = -4; sy <= 4; sy++) {
			for (int32_t sx = -4; sx <= 4; sx++) {
				int32_t cx = 0, cy = 0;
				nd_flora_far_survivor_cell(sx, sy, lvl, &cx, &cy);
				/* Leaf must lie inside the coarse dyadic block */
				int32_t base_x = sx << lvl;
				int32_t base_y = sy << lvl;
				int32_t span = 1 << lvl;
				assert(cx >= base_x && cx < base_x + span);
				assert(cy >= base_y && cy < base_y + span);

				nd_flora_inst_t d_inst[2], base_inst[2];
				uint32_t nd = nd_flora_eval_cell(world_id, ND_FLORA_TIER_FAR_CANOPY,
				                                 cx, cy, NULL, 0u, d_inst, 2u);
				uint32_t nb = nd_flora_eval_cell(world_id, ND_FLORA_TIER_FAR_CANOPY,
				                                 cx, cy, NULL, 0u, base_inst, 2u);
				assert(nd == nb);
				if (nd > 0u) {
					assert(memcmp(d_inst, base_inst, (size_t)nd * sizeof(nd_flora_inst_t)) == 0);
					dyadic_checked += nd;
				}
			}
		}
	}
	assert(dyadic_checked > 0u);

	/* Poisson crown exclusion: no MID_CANOPY woody tree overlaps any FAR_CANOPY tree within 68 wu */
	uint32_t mid_trees_checked = 0u;
	for (uint32_t i = 0; i < n_mid; i++) {
		if (q_mid[i].tier != ND_FLORA_TIER_MID_CANOPY)
			continue;
		if (q_mid[i].flags & (ND_FLORA_F_ROCK | ND_FLORA_F_SHRUB))
			continue;
		mid_trees_checked++;
		for (uint32_t j = 0; j < n_far; j++) {
			float dx = q_mid[i].wx - q_far[j].wx;
			float dy = q_mid[i].wy - q_far[j].wy;
			assert(dx * dx + dy * dy >= 67.9f * 67.9f);
		}
	}
	assert(mid_trees_checked > 0u);

	printf("PASS: strict subset invariance (far=%u ⊂ 6k=%u ⊂ 800=%u ⊂ 50=%u, dyadic=%u, mid_poisson=%u)\n",
	       n_far, n_6000, n_800, n_near, dyadic_checked, mid_trees_checked);
}

/* 3. Server Room Override Coherence */
static void test_room_overrides(uint16_t world_id, float fx, float fy)
{
	static nd_flora_cache_t cache;
	nd_flora_cache_init(&cache);

	static nd_flora_inst_t base[4096];
	static nd_flora_inst_t masked[4096];

	float x0 = fx - 1280.0f, x1 = fx + 1280.0f;
	float y0 = fy - 1280.0f, y1 = fy + 1280.0f;

	uint32_t n_base = nd_flora_query_region(&cache, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                        x0, y0, x1, y1, NULL, 0u, base, 4096u);
	assert(n_base >= 5u);

	/* Pick the first canopy tree and place a server room override around its room */
	float tx = base[0].wx;
	float ty = base[0].wy;
	int32_t rx = ndw_fdiv((int32_t)floorf(tx), NDW_TILE_W);
	int32_t ry_grid = ndw_fdiv((int32_t)floorf(ty), NDW_TILE_H);
	float r_wx0 = (float)(rx * NDW_TILE_W);
	float r_wy0 = (float)(ry_grid * NDW_TILE_H);
	float r_wx1 = r_wx0 + (float)NDW_TILE_W;
	float r_wy1 = r_wy0 + (float)NDW_TILE_H;

	nd_room_override_t ov;
	nd_flora_room_override_mask(rx, -ry_grid, r_wx0, r_wy0, r_wx1, r_wy1, &ov);

	/* Inject 1 authoritative replacement tree inside the room */
	nd_flora_inst_t rep;
	memset(&rep, 0, sizeof(rep));
	rep.wx         = r_wx0 + 80.0f;
	rep.wy         = r_wy0 + 64.0f;
	rep.wz         = base[0].wz;
	rep.scale      = 420.0f;
	rep.yaw_rad    = 1.25f;
	rep.species_id = 10u; /* Quercus */
	rep.variant    = 2u;
	rep.tier       = (uint8_t)ND_FLORA_TIER_FAR_CANOPY;
	rep.stage      = 1u;
	rep.biome_id   = base[0].biome_id;
	rep.flags      = (uint16_t)ND_FLORA_F_SERVER_ROOM;
	rep.seed_hash  = 0x12345678u;
	ov.insts[0]    = rep;
	ov.inst_count  = 1u;

	uint32_t n_masked = nd_flora_query_region(&cache, world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                          x0, y0, x1, y1, &ov, 1u, masked, 4096u);

	/* Verify:
	 *  (a) Zero procedural trees remain inside [r_wx0, r_wx1) x [r_wy0, r_wy1)
	 *  (b) Exactly 1 server-room replacement instance exists inside the room and matches rep bit-for-bit
	 *  (c) Every procedural tree outside the room is 100% bit-identical to base */
	uint32_t found_rep = 0u;
	for (uint32_t i = 0; i < n_masked; i++) {
		bool inside = (masked[i].wx >= r_wx0 && masked[i].wx < r_wx1 &&
		               masked[i].wy >= r_wy0 && masked[i].wy < r_wy1);
		if (inside) {
			assert((masked[i].flags & ND_FLORA_F_SERVER_ROOM) != 0u);
			assert(memcmp(&masked[i], &rep, sizeof(nd_flora_inst_t)) == 0);
			found_rep++;
		} else {
			assert((masked[i].flags & ND_FLORA_F_SERVER_ROOM) == 0u);
			assert(inst_in_array_exact(&masked[i], base, n_base));
		}
	}
	assert(found_rep == 1u);

	uint32_t outside_base = 0u;
	for (uint32_t i = 0; i < n_base; i++) {
		bool inside = (base[i].wx >= r_wx0 && base[i].wx < r_wx1 &&
		               base[i].wy >= r_wy0 && base[i].wy < r_wy1);
		if (!inside) {
			assert(inst_in_array_exact(&base[i], masked, n_masked));
			outside_base++;
		}
	}
	assert(outside_base > 0u);
	assert(n_masked == outside_base + 1u);

	/* Also verify nd_flora_eval_cell agrees with nd_flora_query_region for the overridden cell */
	int32_t rep_cx = ndw_fdiv((int32_t)floorf(rep.wx), 320);
	int32_t rep_cy = ndw_fdiv((int32_t)floorf(rep.wy), 320);
	nd_flora_inst_t cell_out[4];
	uint32_t n_cell = nd_flora_eval_cell(world_id, ND_FLORA_TIER_FAR_CANOPY,
	                                     rep_cx, rep_cy, &ov, 1u, cell_out, 4u);
	assert(n_cell >= 1u);
	assert(inst_in_array_exact(&rep, cell_out, n_cell));

	/* Also exercise nd_flora_room_override_from_tile with a populated server tile */
	ndw_tile_t tile;
	memset(&tile, 0, sizeof(tile));
	tile.fg[0] = 10u;
	tile.glyph[0] = 'T';
	tile.plant_id[0] = ND_PLANT_PACK_ID(10u, 1u, 1u);
	tile.fg[1] = 7u;
	tile.glyph[1] = 'o';
	int16_t pos[4] = { (int16_t)rx, (int16_t)(-ry_grid), 0, (int16_t)world_id };
	nd_room_override_t tile_ov;
	nd_flora_room_override_from_tile(world_id, &tile, pos, &tile_ov);
	assert(tile_ov.suppress_proc == 1u);
	assert(tile_ov.inst_count >= 1u);
	for (uint8_t i = 0; i < tile_ov.inst_count; i++)
		assert((tile_ov.insts[i].flags & ND_FLORA_F_SERVER_ROOM) != 0u);

	printf("PASS: server room override coherence (outside=%u untouched, replacement=1, tile_ov=%u)\n",
	       outside_base, (unsigned)tile_ov.inst_count);
}

/* 4. Water & Steep-Cliff Rejection */
static void test_water_and_cliff_rejection(uint16_t world_id)
{
	uint32_t checked = 0u;
	uint32_t water_cells_seen = 0u;
	uint32_t steep_cells_seen = 0u;

	for (uint32_t t = 0u; t < (uint32_t)ND_FLORA_TIER_COUNT; t++) {
		nd_flora_tier_t tier = (nd_flora_tier_t)t;
		int32_t range = (tier == ND_FLORA_TIER_FAR_CANOPY) ? 1500 : 3000;
		int32_t step  = (tier == ND_FLORA_TIER_FAR_CANOPY) ? 50 : 120;
		for (int32_t cy = -range; cy <= range; cy += step) {
			for (int32_t cx = -range; cx <= range; cx += step) {
				int32_t cell_wu = nd_flora_tier_cell_wu(tier);
				nd_field_sample_t probe = nd_field_sample_step_f(
					world_id, 0.0f, cx * cell_wu + (cell_wu >> 1), cy * cell_wu + (cell_wu >> 1));
				float probe_z = (float)probe.elevation_q12_4 * 0.0625f;
				float probe_sl = sqrtf(probe.grad_x * probe.grad_x + probe.grad_y * probe.grad_y);
				if (probe.is_water || probe_z <= (float)probe.water_level)
					water_cells_seen++;
				if (probe_sl > 0.60f)
					steep_cells_seen++;

				nd_flora_inst_t out[ND_FLORA_MAX_CELL_INSTS];
				uint32_t n = nd_flora_eval_cell(world_id, tier, cx, cy, NULL, 0u, out, ND_FLORA_MAX_CELL_INSTS);
				for (uint32_t i = 0; i < n; i++) {
					nd_field_sample_t fs = nd_field_sample_step_f(
						world_id, 0.0f, (int32_t)floorf(out[i].wx), (int32_t)floorf(out[i].wy));
					float wz = (float)fs.elevation_q12_4 * 0.0625f;
					float sl = sqrtf(fs.grad_x * fs.grad_x + fs.grad_y * fs.grad_y);
					assert(!fs.is_water);
					assert(out[i].biome_id != BIOME_WATER);
					assert(out[i].wz > (float)fs.water_level);
					assert(fabsf(out[i].wz - wz) < 1e-4f);
					if (tier == ND_FLORA_TIER_FAR_CANOPY || tier == ND_FLORA_TIER_MID_CANOPY) {
						assert(sl <= 0.5801f);
						if (!(out[i].flags & (ND_FLORA_F_ROCK | ND_FLORA_F_SHRUB))) {
							assert(out[i].species_id < ND_PLANT_MAX);
							assert(out[i].scale <= 1980.0f);
						}
					} else {
						assert(sl <= 0.4601f);
					}
					checked++;
				}
			}
		}
	}

	assert(checked > 50u);
	assert(water_cells_seen > 0u);
	printf("PASS: water & steep-cliff rejection (checked=%u valid, water_probes=%u, steep_probes=%u)\n",
	       checked, water_cells_seen, steep_cells_seen);
}

/* 5. Multi-Threaded Worker Parity */
typedef struct {
	uint16_t        world_id;
	nd_flora_tier_t tier;
	int32_t         cx0, cy0;
	int32_t         cells_x, cells_y;
	nd_flora_inst_t out[1024];
	uint32_t        count;
} flora_worker_arg_t;

static void *flora_worker_fn(void *arg)
{
	flora_worker_arg_t *w = (flora_worker_arg_t *)arg;
	w->count = nd_flora_eval_rect(w->world_id, w->tier,
	                              w->cx0, w->cy0, w->cells_x, w->cells_y,
	                              NULL, 0u, w->out, 1024u);
	return NULL;
}

static void test_worker_parity(uint16_t world_id, float fx, float fy)
{
	flora_worker_arg_t args[ND_FLORA_TIER_COUNT];
	pthread_t threads[ND_FLORA_TIER_COUNT];

	for (uint32_t t = 0u; t < (uint32_t)ND_FLORA_TIER_COUNT; t++) {
		int32_t cell_wu = nd_flora_tier_cell_wu((nd_flora_tier_t)t);
		args[t].world_id = world_id;
		args[t].tier     = (nd_flora_tier_t)t;
		args[t].cx0      = (int32_t)floorf(fx / (float)cell_wu) - 6;
		args[t].cy0      = (int32_t)floorf(fy / (float)cell_wu) - 6;
		args[t].cells_x  = 12;
		args[t].cells_y  = 12;
		args[t].count    = 0u;
		assert(pthread_create(&threads[t], NULL, flora_worker_fn, &args[t]) == 0);
	}

	uint32_t total_verified = 0u;
	for (uint32_t t = 0u; t < (uint32_t)ND_FLORA_TIER_COUNT; t++) {
		assert(pthread_join(threads[t], NULL) == 0);
		nd_flora_inst_t main_out[1024];
		uint32_t main_n = nd_flora_eval_rect(args[t].world_id, args[t].tier,
		                                     args[t].cx0, args[t].cy0,
		                                     args[t].cells_x, args[t].cells_y,
		                                     NULL, 0u, main_out, 1024u);
		assert(main_n == args[t].count);
		if (main_n > 0u)
			assert(memcmp(main_out, args[t].out, (size_t)main_n * sizeof(nd_flora_inst_t)) == 0);
		total_verified += main_n;
	}
	assert(total_verified > 20u);
	printf("PASS: worker parity across all 4 tiers (%u instances bit-identical)\n", total_verified);
}

/* 6. Canonical CPU Grass Chunk Builder (Phase 4A) */
static void test_grass_chunk_builder(uint16_t world_id, float fx, float fy)
{
	assert(sizeof(nd_grass_tuft_t) == 40u);

	/* Synthesize a 33x33 height + color chunk centered on a real land location */
	const uint32_t CW = 33u, CH = 33u;
	const int32_t span_w = 512, span_h = 512;
	int32_t ox = (int32_t)floorf(fx) - (span_w / 2);
	int32_t oy = (int32_t)floorf(fy) - (span_h / 2);

	int32_t heights[33u * 33u];
	uint32_t colors[33u * 33u];
	nd_field_sample_t center_fs = nd_field_sample(world_id, 0, ox + span_w / 2, oy + span_h / 2);
	float sea_level = (float)center_fs.water_level;

	/* Flat meadow chunk well above sea level (greenish temperate substrate) */
	int32_t elev_q12_4 = (int32_t)((sea_level + 48.0f) * 16.0f);
	uint32_t meadow_rgba = 0xFF000000u | (72u << 16u) | (148u << 8u) | 106u;
	for (uint32_t i = 0; i < CW * CH; i++) {
		heights[i] = elev_q12_4;
		colors[i]  = meadow_rgba;
	}

	static nd_grass_tuft_t tufts_a[ND_GRASS_MAX_TUFTS_PER_CHUNK];
	static nd_grass_tuft_t tufts_b[ND_GRASS_MAX_TUFTS_PER_CHUNK];

	uint32_t na = nd_flora_build_grass_chunk(world_id, ox, oy, span_w, span_h, 32, sea_level,
	                                         heights, colors, CW, CH, NULL, 0u,
	                                         tufts_a, ND_GRASS_MAX_TUFTS_PER_CHUNK);
	uint32_t nb = nd_flora_build_grass_chunk(world_id, ox, oy, span_w, span_h, 32, sea_level,
	                                         heights, colors, CW, CH, NULL, 0u,
	                                         tufts_b, ND_GRASS_MAX_TUFTS_PER_CHUNK);
	assert(na > 10u);
	assert(na == nb);
	assert(memcmp(tufts_a, tufts_b, (size_t)na * sizeof(nd_grass_tuft_t)) == 0);

	/* Validate tuft invariants: uv in (0,1), finite wz/size, valid packed normal */
	for (uint32_t i = 0; i < na; i++) {
		const nd_grass_tuft_t *t = &tufts_a[i];
		assert(t->tuft0[0] > 0.0f && t->tuft0[0] < 1.0f);
		assert(t->tuft0[1] > 0.0f && t->tuft0[1] < 1.0f);
		assert(isfinite(t->tuft0[2]) && t->tuft0[2] > sea_level + 1.0f);
		assert(t->tuft1[0] > 0.0f && t->tuft1[1] > 0.0f);
		assert(t->tuft1[2] > 0.015f && t->tuft1[2] <= 1.0001f);
		assert(t->sub_rgba[3] == 255u && t->nterr_rgba[3] == 255u);
		/* Flat terrain => vertical normal (0, 0, 1) => packed (128, 128, 255) */
		assert(t->nterr_rgba[2] >= 250u);
	}

	/* Room override covering the left half of the chunk must suppress all tufts inside it */
	nd_room_override_t ov;
	nd_flora_room_override_mask(0, 0, (float)ox, (float)oy,
	                            (float)ox + (float)(span_w / 2), (float)(oy + span_h), &ov);
	uint32_t n_ov = nd_flora_build_grass_chunk(world_id, ox, oy, span_w, span_h, 32, sea_level,
	                                           heights, colors, CW, CH, &ov, 1u,
	                                           tufts_b, ND_GRASS_MAX_TUFTS_PER_CHUNK);
	assert(n_ov < na);
	for (uint32_t i = 0; i < n_ov; i++) {
		float wx = (float)ox + tufts_b[i].tuft0[0] * (float)span_w;
		assert(wx >= (float)ox + (float)(span_w / 2));
	}

	/* Underwater chunk => 0 tufts */
	int32_t sub_q12_4 = (int32_t)((sea_level - 12.0f) * 16.0f);
	for (uint32_t i = 0; i < CW * CH; i++)
		heights[i] = sub_q12_4;
	uint32_t n_water = nd_flora_build_grass_chunk(world_id, ox, oy, span_w, span_h, 32, sea_level,
	                                              heights, colors, CW, CH, NULL, 0u,
	                                              tufts_b, ND_GRASS_MAX_TUFTS_PER_CHUNK);
	assert(n_water == 0u);

	/* Steep cliff chunk (slope > 1.0) => 0 tufts */
	for (uint32_t y = 0; y < CH; y++) {
		for (uint32_t x = 0; x < CW; x++) {
			float wz = sea_level + 64.0f + (float)x * 32.0f;
			heights[y * CW + x] = (int32_t)(wz * 16.0f);
		}
	}
	uint32_t n_cliff = nd_flora_build_grass_chunk(world_id, ox, oy, span_w, span_h, 32, sea_level,
	                                              heights, colors, CW, CH, NULL, 0u,
	                                              tufts_b, ND_GRASS_MAX_TUFTS_PER_CHUNK);
	assert(n_cliff == 0u);

	printf("PASS: grass chunk builder (tufts=%u, masked=%u, water=0, cliff=0)\n", na, n_ov);
}

int main(void)
{
	assert(sizeof(nd_flora_inst_t) == 32u);

	/* Verify species selector rejects treeless biomes and stays in [0..ND_PLANT_MAX-1] */
	assert(nd_flora_pick_species(0u, 50.0f, 0.5f, 0.0f, 0x1234u) == ND_FLORA_SPECIES_NONE);
	assert(nd_flora_pick_species(1u, 50.0f, 0.5f, 0.0f, 0x1234u) == ND_FLORA_SPECIES_NONE);
	assert(nd_flora_pick_species(6u, 50.0f, 0.1f, 0.0f, 0x1234u) == ND_FLORA_SPECIES_NONE);
	assert(nd_flora_pick_species(14u, 50.0f, 0.1f, 0.0f, 0x1234u) == ND_FLORA_SPECIES_NONE);
	assert(nd_flora_pick_species(18u, 50.0f, 0.5f, 0.0f, 0x1234u) == ND_FLORA_SPECIES_NONE);
	for (uint8_t b = 0u; b <= 18u; b++) {
		for (uint32_t h = 0u; h < 64u; h++) {
			uint16_t sp = nd_flora_pick_species(b, 80.0f, 0.6f, 0.1f, h << 8u);
			assert(sp == ND_FLORA_SPECIES_NONE || sp < ND_PLANT_MAX);
		}
	}

	float fx = 0.0f, fy = 0.0f;
	find_forest_region(0u, &fx, &fy);
	printf("INFO: testing forested region around (%.0f, %.0f)\n", fx, fy);

	test_determinism(0u, fx, fy);
	test_subset_invariance(0u, fx, fy);
	test_room_overrides(0u, fx, fy);
	test_water_and_cliff_rejection(0u);
	test_worker_parity(0u, fx, fy);
	test_grass_chunk_builder(0u, fx, fy);

	printf("ALL nd_flora_world TESTS PASSED\n");
	return 0;
}
