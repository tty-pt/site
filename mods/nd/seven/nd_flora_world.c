/*
 * nd_flora_world.c — Single Canonical Flora Placement Engine implementation.
 *
 * Pure C99, zero GL, zero DOM, zero global mutable state (except read-only
 * TLS surface caches inside header-only nd/field.h and nd/cover.h).
 */

#include "nd_flora_world.h"
#include "nd_room_objects.h"
#include <math.h>
#include <string.h>
#include <nd/field.h>
#include <nd/cover.h>
#include <nd/plant.h>

#define FLORA_TWO_PI 6.28318530718f

/* Meadow zone IDs matching nd_seven.h ND_MEADOW_* */
#define FLORA_MEADOW_REED       1u
#define FLORA_MEADOW_WILDFLOWER 2u
#define FLORA_MEADOW_GRASS      3u
#define FLORA_MEADOW_UNDERSTORY 4u
#define FLORA_MEADOW_TALL_GRASS 5u

/* Tier salts (distinct 32-bit FourCCs so tiers never correlate) */
#define FLORA_SALT_FAR_CANOPY   0x46415243u /* 'FARC' */
#define FLORA_SALT_MID_CANOPY   0x4D494443u /* 'MIDC' */
#define FLORA_SALT_UNDERSTORY   0x554E4452u /* 'UNDR' */
#define FLORA_SALT_MEADOW       0x4D454144u /* 'MEAD' */
#define FLORA_SALT_DYADIC       0x44594144u /* 'DYAD' */

static inline int32_t flora_fdiv(int32_t a, int32_t b)
{
	int32_t q = a / b;
	int32_t r = a % b;
	if (r != 0 && ((r < 0) != (b < 0)))
		q--;
	return q;
}

static inline uint32_t flora_mix32(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7FEB352Du;
	x ^= x >> 15;
	x *= 0x846CA68Bu;
	x ^= x >> 16;
	return x;
}

static inline uint32_t flora_hash3(int32_t x, int32_t y, int32_t z, uint32_t salt)
{
	uint32_t h = salt;
	h ^= (uint32_t)x * 0x9E3779B1u;
	h  = flora_mix32(h);
	h ^= (uint32_t)y * 0x85EBCA77u;
	h  = flora_mix32(h);
	h ^= (uint32_t)z * 0xC2B2AE3Du;
	return flora_mix32(h);
}

static inline float flora_u01(uint32_t bits, uint32_t mask)
{
	return (float)(bits & mask) / (float)mask;
}

static inline float flora_biome_canopy_mult(uint8_t bio)
{
	if (bio == 2u || bio == 3u || bio == 7u || bio == 10u)
		return 0.52f;
	if (bio == 4u || bio == 15u)
		return 0.68f;
	return 1.0f;
}

static inline bool flora_point_suppressed(float wx, float wy,
                                          const nd_room_override_t *overrides,
                                          uint32_t override_count)
{
	for (uint32_t i = 0; i < override_count; i++) {
		const nd_room_override_t *ov = &overrides[i];
		if (!ov->suppress_proc)
			continue;
		if (wx >= ov->wx0 && wx < ov->wx1 && wy >= ov->wy0 && wy < ov->wy1)
			return true;
	}
	return false;
}

uint16_t nd_flora_pick_species(uint8_t biome, float elev_above_water,
                               float moisture, float slope, uint32_t hash)
{
	unsigned r = (hash >> 8u) & 15u;

	/* Riparian wetland edge preference in temperate/grassland/woodland biomes */
	if (elev_above_water > 1.5f && elev_above_water < 16.0f && moisture > 0.52f &&
	    (biome == 10u || biome == 11u || biome == 12u) && (r < 4u)) {
		return 11u; /* Salix / willow along moist riverbanks */
	}

	/* Steep upland slopes in temperate/boreal zones favor rooted conifers */
	if (slope > 0.42f && (biome == 8u || biome == 9u || biome == 11u || biome == 12u || biome == 13u)) {
		return (r < 8u) ? 0u : ((r < 13u) ? 1u : 5u);
	}

	switch (biome) {
	case 2u: case 3u: /* Tundra / Alpine meadow: subarctic birch & Scots pine */
		return (r < 10u) ? 4u : 0u;
	case 4u: /* Mediterranean: olive, cypress, oak */
		return (r < 6u) ? 13u : ((r < 11u) ? 25u : 10u);
	case 5u: /* Wetland: willow, bald cypress, downy birch */
		return (r < 6u) ? 11u : ((r < 11u) ? 23u : 4u);
	case 7u: /* Shrubland: olive, acacia, oak */
		return (r < 7u) ? 13u : ((r < 13u) ? 7u : 10u);
	case 8u: case 9u: /* Coniferous / Boreal forest: pine, douglas fir, silver fir, birch */
		return (r < 6u) ? 0u : ((r < 10u) ? 1u : ((r < 13u) ? 5u : 2u));
	case 10u: /* Temperate grassland: scattered oak, cherry, birch */
		return (r < 6u) ? 10u : ((r < 11u) ? 28u : 2u);
	case 11u: case 12u: /* Woodland / Temperate seasonal: oak, maple, cherry, birch */
		return (r < 6u) ? 10u : ((r < 10u) ? 12u : ((r < 13u) ? 28u : 2u));
	case 13u: /* Temperate rainforest: douglas fir, maple, birch, emergent sequoia */
		return (r < 6u) ? 1u : ((r < 10u) ? 12u : ((r < 13u) ? 2u : 27u));
	case 15u: /* Savannah: umbrella acacia, olive, occasional baobab */
		return (r < 10u) ? 7u : ((r < 13u) ? 13u : 26u);
	case 16u: case 17u: /* Tropical seasonal / rainforest */
		if (r < 4u)  return 11u; /* Broad tropical sub-canopy */
		if (r < 8u)  return 13u; /* Evergreen broadleaf dome */
		if (r < 10u) return 7u;  /* Spreading mid-canopy */
		if (r < 12u) return 18u; /* Bambusa tall grove */
		if (r < 14u) return 16u; /* Ceiba emergent crown */
		return 17u;              /* Roystonea emergent palm */
	default: /* Ocean (0), Ice (1), Cold/Hot Desert (6, 14), Volcanic (18): no canopy trees */
		return ND_FLORA_SPECIES_NONE;
	}
}

void nd_flora_far_survivor_cell(int32_t sx, int32_t sy, uint8_t dyadic_level,
                                int32_t *out_cx, int32_t *out_cy)
{
	if (dyadic_level > 12u)
		dyadic_level = 12u;
	int32_t cx = (int32_t)((int64_t)sx << dyadic_level);
	int32_t cy = (int32_t)((int64_t)sy << dyadic_level);
	int32_t span = 1 << dyadic_level;
	while (span > 1) {
		uint32_t dh = flora_hash3(cx, cy, span, FLORA_SALT_DYADIC);
		span >>= 1;
		if (dh & 1u) cx += span;
		if (dh & 2u) cy += span;
	}
	if (out_cx) *out_cx = cx;
	if (out_cy) *out_cy = cy;
}

/* Compute exact FAR_CANOPY candidate anchor (wx, wy) + hashes for cell (cx, cy) without sampling field. */
static inline void flora_far_cell_anchor(uint16_t world_id, int32_t cx, int32_t cy,
                                         float *out_wx, float *out_wy,
                                         uint32_t *out_h0, uint32_t *out_h1)
{
	uint32_t h0 = flora_hash3(cx, cy, (int32_t)world_id, FLORA_SALT_FAR_CANOPY);
	uint32_t h1 = flora_hash3(cx * 7 + 3, cy * 11 + 5, (int32_t)(h0 & 0xFFFFu),
	                          FLORA_SALT_FAR_CANOPY ^ 0x54524545u);
	float jx = 0.08f + 0.84f * flora_u01(h0, 0xFFFFu);
	float jy = 0.08f + 0.84f * flora_u01(h0 >> 16u, 0xFFFFu);
	*out_wx = (float)(cx * 320) + jx * 320.0f;
	*out_wy = (float)(cy * 320) + jy * 320.0f;
	*out_h0 = h0;
	*out_h1 = h1;
}

static uint32_t flora_eval_far_canopy_proc(uint16_t world_id, int32_t cx, int32_t cy,
                                           nd_flora_inst_t *out)
{
	float wx = 0.0f, wy = 0.0f;
	uint32_t h0 = 0u, h1 = 0u;
	flora_far_cell_anchor(world_id, cx, cy, &wx, &wy, &h0, &h1);

	int32_t iwx = (int32_t)floorf(wx);
	int32_t iwy = (int32_t)floorf(wy);
	nd_field_sample_t fs = nd_field_sample_step_f(world_id, 0.0f, iwx, iwy);
	float wz = (float)fs.elevation_q12_4 * 0.0625f;
	float water_z = (float)fs.water_level;
	if (fs.is_water || fs.bio == BIOME_WATER || wz <= water_z + 1.5f)
		return 0u;

	float slope = sqrtf(fs.grad_x * fs.grad_x + fs.grad_y * fs.grad_y);
	if (slope > 0.58f)
		return 0u;

	float rain_norm = (ND_FIELD_RAIN_MAX > 0u)
	                ? nd_cover_clamp01((float)fs.rain / (float)ND_FIELD_RAIN_MAX)
	                : 0.5f;
	uint16_t sp = nd_flora_pick_species(fs.bio, wz - water_z, rain_norm, slope, h1);
	if (sp == ND_FLORA_SPECIES_NONE || sp >= ND_PLANT_MAX)
		return 0u;

	nd_cover_sample_t cov = nd_cover_sample_from_field(world_id, &fs, iwx, iwy, 0.0f);
	if (cov.canopy < 0.14f)
		return 0u;

	float r_dens = flora_u01(h1 >> 16u, 0xFFu);
	if (r_dens > cov.canopy * flora_biome_canopy_mult(fs.bio))
		return 0u;

	uint8_t stage = (((h0 >> 12u) & 7u) >= 2u) ? 1u : 0u; /* 75% mature, 25% sub-mature */
	float w_wu = 0.0f, h_wu = 0.0f, ay_wu = 0.0f;
	nd_m3d_plant_metric_dims(sp, stage, &w_wu, &h_wu, &ay_wu);
	float r_size = flora_u01(h1 >> 24u, 0xFFu);
	float scale = h_wu * (0.78f + 0.36f * r_size) * (0.55f + 0.45f * cov.krummholz);
	if (scale < 72.0f)
		return 0u;
	if (scale > 1980.0f)
		scale = 1980.0f;

	out->wx         = wx;
	out->wy         = wy;
	out->wz         = wz;
	out->scale      = scale;
	out->yaw_rad    = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
	out->species_id = sp;
	out->variant    = (uint8_t)((h0 >> 8u) & 3u);
	out->tier       = (uint8_t)ND_FLORA_TIER_FAR_CANOPY;
	out->stage      = stage;
	out->biome_id   = fs.bio;
	out->flags      = ((h0 >> 28u) & 1u) ? (uint16_t)ND_FLORA_F_FLIP_X : 0u;
	out->seed_hash  = h1;
	return 1u;
}

/* Poisson crown-exclusion test: returns true if (wx, wy) sits inside a real FAR_CANOPY tree crown. */
static bool flora_overlaps_far_canopy(uint16_t world_id, float wx, float wy, float min_sep)
{
	const float sep2 = min_sep * min_sep;
	int32_t fx0 = flora_fdiv((int32_t)floorf(wx - min_sep), 320);
	int32_t fx1 = flora_fdiv((int32_t)floorf(wx + min_sep), 320);
	int32_t fy0 = flora_fdiv((int32_t)floorf(wy - min_sep), 320);
	int32_t fy1 = flora_fdiv((int32_t)floorf(wy + min_sep), 320);
	for (int32_t fy = fy0; fy <= fy1; fy++) {
		for (int32_t fx = fx0; fx <= fx1; fx++) {
			float fwx = 0.0f, fwy = 0.0f;
			uint32_t fh0 = 0u, fh1 = 0u;
			flora_far_cell_anchor(world_id, fx, fy, &fwx, &fwy, &fh0, &fh1);
			float dx = wx - fwx;
			float dy = wy - fwy;
			if (dx * dx + dy * dy < sep2) {
				nd_flora_inst_t dummy;
				if (flora_eval_far_canopy_proc(world_id, fx, fy, &dummy) > 0u)
					return true;
			}
		}
	}
	return false;
}

static uint32_t flora_eval_mid_canopy_proc(uint16_t world_id, int32_t cx, int32_t cy,
                                           nd_flora_inst_t *out)
{
	uint32_t h0 = flora_hash3(cx, cy, (int32_t)world_id, FLORA_SALT_MID_CANOPY);
	uint32_t h1 = flora_hash3(cx * 13 + 7, cy * 17 + 11, (int32_t)(h0 & 0xFFFFu),
	                          FLORA_SALT_MID_CANOPY ^ 0x5345434Eu);
	float jx = 0.10f + 0.80f * flora_u01(h0, 0xFFFFu);
	float jy = 0.10f + 0.80f * flora_u01(h0 >> 16u, 0xFFFFu);
	float wx = (float)(cx * 128) + jx * 128.0f;
	float wy = (float)(cy * 128) + jy * 128.0f;

	int32_t iwx = (int32_t)floorf(wx);
	int32_t iwy = (int32_t)floorf(wy);
	nd_field_sample_t fs = nd_field_sample_step_f(world_id, 0.0f, iwx, iwy);
	float wz = (float)fs.elevation_q12_4 * 0.0625f;
	float water_z = (float)fs.water_level;
	if (fs.is_water || fs.bio == BIOME_WATER || wz <= water_z + 1.2f)
		return 0u;

	float slope = sqrtf(fs.grad_x * fs.grad_x + fs.grad_y * fs.grad_y);
	if (slope > 0.56f)
		return 0u;

	nd_cover_sample_t cov = nd_cover_sample_from_field(world_id, &fs, iwx, iwy, 0.0f);
	float rain_norm = (ND_FIELD_RAIN_MAX > 0u)
	                ? nd_cover_clamp01((float)fs.rain / (float)ND_FIELD_RAIN_MAX)
	                : 0.5f;
	float r_dens = flora_u01(h1 >> 16u, 0xFFu);
	float r_size = flora_u01(h1 >> 24u, 0xFFu);
	uint16_t flip = ((h0 >> 28u) & 1u) ? (uint16_t)ND_FLORA_F_FLIP_X : 0u;

	/* 1. Secondary canopy / sub-canopy woody tree (Poisson-excluded from FAR_CANOPY crowns) */
	uint16_t sp = nd_flora_pick_species(fs.bio, wz - water_z, rain_norm, slope, h1);
	if (sp != ND_FLORA_SPECIES_NONE && sp < ND_PLANT_MAX &&
	    cov.canopy >= 0.14f &&
	    r_dens <= cov.canopy * flora_biome_canopy_mult(fs.bio) * 0.85f) {
		if (!flora_overlaps_far_canopy(world_id, wx, wy, 68.0f)) {
			uint8_t stage = (((h0 >> 12u) & 7u) >= 4u) ? 1u : 0u;
			float w_wu = 0.0f, h_wu = 0.0f, ay_wu = 0.0f;
			nd_m3d_plant_metric_dims(sp, stage, &w_wu, &h_wu, &ay_wu);
			float scale = h_wu * (0.68f + 0.36f * r_size) * (0.52f + 0.48f * cov.krummholz);
			if (scale >= 48.0f) {
				if (scale > 1980.0f)
					scale = 1980.0f;
				out->wx         = wx;
				out->wy         = wy;
				out->wz         = wz;
				out->scale      = scale;
				out->yaw_rad    = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
				out->species_id = sp;
				out->variant    = (uint8_t)((h0 >> 8u) & 3u);
				out->tier       = (uint8_t)ND_FLORA_TIER_MID_CANOPY;
				out->stage      = stage;
				out->biome_id   = fs.bio;
				out->flags      = flip;
				out->seed_hash  = h1;
				return 1u;
			}
		}
	}

	/* 2. Mid-field rocks/boulders on rocky slopes & outcrops (20..62 wu) */
	if (cov.rockiness >= 0.24f && ((h1 >> 4u) & 7u) < 3u) {
		uint8_t is_boulder = (cov.rockiness > 0.44f && ((h1 >> 7u) & 1u)) ? 1u : 0u;
		float scale = is_boulder ? (38.0f + 24.0f * r_size) : (20.0f + 18.0f * r_size);
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = scale;
		out->yaw_rad    = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
		out->species_id = is_boulder ? 1u : 0u; /* 0 = rock, 1 = boulder */
		out->variant    = (uint8_t)((h0 >> 8u) & 3u);
		out->tier       = (uint8_t)ND_FLORA_TIER_MID_CANOPY;
		out->stage      = is_boulder;
		out->biome_id   = fs.bio;
		out->flags      = (uint16_t)(ND_FLORA_F_ROCK | flip);
		out->seed_hash  = h1;
		return 1u;
	}

	/* 3. Scattered mid-field shrubs, tall bushes, & desert cacti (24..62 wu) */
	if (fs.bio != 0u && fs.bio != 1u && fs.bio != 18u && ((h1 >> 4u) & 15u) < 5u &&
	    (cov.understory >= 0.18f || cov.canopy >= 0.20f || fs.bio == 6u || fs.bio == 14u)) {
		bool is_desert = (fs.bio == 6u || fs.bio == 14u);
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = is_desert ? (28.0f + 34.0f * r_size) : (24.0f + 38.0f * r_size);
		out->yaw_rad    = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
		out->species_id = is_desert ? 6u : (uint16_t)((h1 >> 10u) & 3u);
		out->variant    = (uint8_t)((h0 >> 8u) & 3u);
		out->tier       = (uint8_t)ND_FLORA_TIER_MID_CANOPY;
		out->stage      = (r_size > 0.50f) ? 1u : 0u;
		out->biome_id   = fs.bio;
		out->flags      = is_desert ? flip : (uint16_t)(ND_FLORA_F_SHRUB | flip);
		out->seed_hash  = h1;
		return 1u;
	}

	return 0u;
}

static uint32_t flora_eval_understory_proc(uint16_t world_id, int32_t cx, int32_t cy,
                                           nd_flora_inst_t *out)
{
	uint32_t h0 = flora_hash3(cx, cy, (int32_t)world_id, FLORA_SALT_UNDERSTORY);
	/* Fast pre-filter: ~50% of 64-wu cells skip field evaluation entirely */
	if ((h0 & 1u) != 0u)
		return 0u;

	uint32_t h1 = flora_hash3(cx * 19 + 3, cy * 23 + 7, (int32_t)(h0 >> 16u),
	                          FLORA_SALT_UNDERSTORY ^ 0x42555348u);
	float jx = 0.10f + 0.80f * flora_u01(h0 >> 1u, 0x7FFFu);
	float jy = 0.10f + 0.80f * flora_u01(h0 >> 16u, 0xFFFFu);
	float wx = (float)(cx * 64) + jx * 64.0f;
	float wy = (float)(cy * 64) + jy * 64.0f;

	int32_t iwx = (int32_t)floorf(wx);
	int32_t iwy = (int32_t)floorf(wy);
	nd_field_sample_t fs = nd_field_sample_step_f(world_id, 0.0f, iwx, iwy);
	float wz = (float)fs.elevation_q12_4 * 0.0625f;
	float water_z = (float)fs.water_level;
	if (fs.is_water || fs.bio == BIOME_WATER || fs.bio == 1u || fs.bio == 18u || wz <= water_z + 0.6f)
		return 0u;

	float slope = sqrtf(fs.grad_x * fs.grad_x + fs.grad_y * fs.grad_y);
	if (slope > 0.46f)
		return 0u;

	nd_cover_sample_t cov = nd_cover_sample_from_field(world_id, &fs, iwx, iwy, 0.0f);
	float r_size = flora_u01(h1 >> 24u, 0xFFu);
	uint16_t flip = ((h0 >> 29u) & 1u) ? (uint16_t)ND_FLORA_F_FLIP_X : 0u;
	float yaw = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
	uint8_t var = (uint8_t)((h1 >> 16u) & 3u);
	bool near_bank = (wz <= water_z + 8.5f);

	/* 1. Riparian shoreline reeds / cattails */
	if ((near_bank || fs.bio == 5u) && fs.bio != 6u && fs.bio != 14u && ((h1 >> 18u) & 3u) == 0u) {
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = 34.0f + 24.0f * r_size;
		out->yaw_rad    = yaw;
		out->species_id = 15u; /* Typha / reed */
		out->variant    = var;
		out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
		out->stage      = 1u;
		out->biome_id   = fs.bio;
		out->flags      = flip;
		out->seed_hash  = h1;
		return 1u;
	}

	/* 2. Forest-floor fallen logs & mossy stumps */
	if (cov.forest_floor >= 0.25f && cov.rockiness <= 0.45f && slope <= 0.36f &&
	    ((h1 >> 18u) % 9u) == 0u) {
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = 18.0f + 16.0f * r_size;
		out->yaw_rad    = yaw;
		out->species_id = (uint16_t)((h1 >> 20u) & 3u);
		out->variant    = var;
		out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
		out->stage      = 0u;
		out->biome_id   = fs.bio;
		out->flags      = (uint16_t)(ND_FLORA_F_DEAD | flip);
		out->seed_hash  = h1;
		return 1u;
	}

	/* 3. Ground-breaker relief props (mossy hummocks, scree outcrops, turf berms) */
	if (((h1 >> 18u) % 6u) == 0u && (cov.rockiness >= 0.16f || cov.forest_floor >= 0.20f || near_bank)) {
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = 12.0f + 14.0f * r_size;
		out->yaw_rad    = yaw;
		out->species_id = (uint16_t)((h1 >> 20u) & 7u);
		out->variant    = var;
		out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
		out->stage      = 0u;
		out->biome_id   = fs.bio;
		out->flags      = (uint16_t)(ND_FLORA_F_GEOBREAK | flip);
		out->seed_hash  = h1;
		return 1u;
	}

	/* 4. Sparse pole-sapling woody regeneration */
	if (cov.canopy >= 0.22f && fs.bio != 2u && fs.bio != 3u && ((h1 >> 18u) % 11u) == 0u) {
		float rain_norm = (ND_FIELD_RAIN_MAX > 0u)
		                ? nd_cover_clamp01((float)fs.rain / (float)ND_FIELD_RAIN_MAX)
		                : 0.5f;
		uint16_t sp = nd_flora_pick_species(fs.bio, wz - water_z, rain_norm, slope, h1);
		if (sp != ND_FLORA_SPECIES_NONE && sp < ND_PLANT_MAX &&
		    s_nd_plant_specs[sp].big_col > 0u && s_nd_plant_specs[sp].genes.big_h >= 150u) {
			float th = 60.0f + (55.0f + 75.0f * r_size) * cov.krummholz;
			if (th > 185.0f) th = 185.0f;
			out->wx         = wx;
			out->wy         = wy;
			out->wz         = wz;
			out->scale      = th;
			out->yaw_rad    = yaw;
			out->species_id = sp;
			out->variant    = var;
			out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
			out->stage      = 0u;
			out->biome_id   = fs.bio;
			out->flags      = (uint16_t)(ND_FLORA_F_SAPLING | flip);
			out->seed_hash  = h1;
			return 1u;
		}
	}

	/* 5. Biome understory shrubs, giant bracken ferns, wild tall flowering herbs, desert cacti */
	if (cov.rockiness > 0.50f)
		return 0u;
	if (fs.bio == 6u || fs.bio == 14u) {
		if (((h1 >> 18u) & 7u) != 0u)
			return 0u;
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = 28.0f + 26.0f * r_size;
		out->yaw_rad    = yaw;
		out->species_id = 6u; /* Columnar cactus */
		out->variant    = var;
		out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
		out->stage      = 1u;
		out->biome_id   = fs.bio;
		out->flags      = flip;
		out->seed_hash  = h1;
		return 1u;
	}

	if (cov.canopy < 0.16f && cov.understory < 0.22f)
		return 0u;

	unsigned fam = (h1 >> 18u) % 10u;
	if (fam < 7u) {
		/* Understory shrub / bracken fern */
		if (cov.canopy > 0.55f && ((h1 >> 15u) & 1u))
			return 0u;
		float th = (fam < 4u) ? (18.0f + 16.0f * r_size) : (34.0f + 34.0f * r_size);
		th = 18.0f + (th - 18.0f) * cov.krummholz;
		out->wx         = wx;
		out->wy         = wy;
		out->wz         = wz;
		out->scale      = th;
		out->yaw_rad    = yaw;
		out->species_id = (cov.forest_floor > 0.40f) ? 3u : (uint16_t)((h1 >> 20u) & 3u);
		out->variant    = var;
		out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
		out->stage      = (fam >= 4u) ? 1u : 0u;
		out->biome_id   = fs.bio;
		out->flags      = (uint16_t)(ND_FLORA_F_SHRUB | flip);
		out->seed_hash  = h1;
		return 1u;
	}

	/* Wild tall flowering herbs in sunlit glades */
	if (cov.understory < 0.28f)
		return 0u;
	uint16_t herb_sp;
	if (fs.bio == 2u || fs.bio == 3u)
		herb_sp = 24u;
	else if (fs.bio == 16u || fs.bio == 17u)
		herb_sp = 20u;
	else {
		static const uint16_t s_herbs[4] = { 3u, 8u, 9u, 30u };
		herb_sp = s_herbs[(h1 >> 20u) & 3u];
	}
	out->wx         = wx;
	out->wy         = wy;
	out->wz         = wz;
	out->scale      = 16.0f + 14.0f * r_size;
	out->yaw_rad    = yaw;
	out->species_id = herb_sp;
	out->variant    = var;
	out->tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
	out->stage      = 1u;
	out->biome_id   = fs.bio;
	out->flags      = flip;
	out->seed_hash  = h1;
	return 1u;
}

static uint32_t flora_eval_meadow_proc(uint16_t world_id, int32_t cx, int32_t cy,
                                       nd_flora_inst_t *out)
{
	uint32_t h0 = flora_hash3(cx, cy, (int32_t)world_id, FLORA_SALT_MEADOW);
	/* ~40% of 32-wu cells active */
	if ((h0 % 5u) >= 2u)
		return 0u;

	uint32_t h1 = flora_hash3(cx * 29 + 5, cy * 31 + 13, (int32_t)(h0 >> 16u),
	                          FLORA_SALT_MEADOW ^ 0x47524153u);
	float jx = 0.10f + 0.80f * flora_u01(h0 >> 3u, 0x1FFFu);
	float jy = 0.10f + 0.80f * flora_u01(h0 >> 16u, 0xFFFFu);
	float wx = (float)(cx * 32) + jx * 32.0f;
	float wy = (float)(cy * 32) + jy * 32.0f;

	int32_t iwx = (int32_t)floorf(wx);
	int32_t iwy = (int32_t)floorf(wy);
	nd_field_sample_t fs = nd_field_sample_step_f(world_id, 0.0f, iwx, iwy);
	float wz = (float)fs.elevation_q12_4 * 0.0625f;
	float water_z = (float)fs.water_level;
	if (fs.is_water || fs.bio == BIOME_WATER || fs.bio == 1u || fs.bio == 18u || wz <= water_z + 0.3f)
		return 0u;

	float slope = sqrtf(fs.grad_x * fs.grad_x + fs.grad_y * fs.grad_y);
	if (slope > 0.46f)
		return 0u;

	nd_cover_sample_t cov = nd_cover_sample_from_field(world_id, &fs, iwx, iwy, 0.0f);
	if (cov.rockiness > 0.56f)
		return 0u;

	bool near_bank = (wz <= water_z + 6.5f);
	uint16_t zone = 0u;
	float scale = 12.0f;
	float r_size = flora_u01(h1 >> 24u, 0xFFu);

	if (near_bank && fs.bio != 6u && fs.bio != 14u) {
		zone = FLORA_MEADOW_REED;
		scale = 18.0f + 14.0f * r_size;
	} else if (cov.understory >= 0.24f) {
		unsigned pick = (h1 >> 16u) % 10u;
		if (pick < 3u) {
			zone = FLORA_MEADOW_WILDFLOWER;
			scale = 10.0f + 8.0f * r_size;
		} else if (pick < 6u) {
			zone = FLORA_MEADOW_TALL_GRASS;
			scale = 14.0f + 10.0f * r_size;
		} else {
			zone = FLORA_MEADOW_GRASS;
			scale = 9.0f + 7.0f * r_size;
		}
	} else if (cov.forest_floor >= 0.30f && ((h1 >> 16u) & 1u) == 0u) {
		zone = FLORA_MEADOW_UNDERSTORY;
		scale = 11.0f + 8.0f * r_size;
	} else {
		return 0u;
	}

	out->wx         = wx;
	out->wy         = wy;
	out->wz         = wz;
	out->scale      = scale;
	out->yaw_rad    = FLORA_TWO_PI * flora_u01(h1, 0xFFFFu);
	out->species_id = zone;
	out->variant    = (uint8_t)((h1 >> 20u) & 3u);
	out->tier       = (uint8_t)ND_FLORA_TIER_MEADOW;
	out->stage      = 0u;
	out->biome_id   = fs.bio;
	out->flags      = (uint16_t)(ND_FLORA_F_MEADOW_CLUMP | (((h0 >> 29u) & 1u) ? ND_FLORA_F_FLIP_X : 0u));
	out->seed_hash  = h1;
	return 1u;
}

static uint32_t flora_eval_cell_proc(uint16_t world_id, nd_flora_tier_t tier,
                                     int32_t cx, int32_t cy,
                                     nd_flora_inst_t *out, uint32_t out_cap)
{
	if (!out || out_cap == 0u)
		return 0u;
	switch (tier) {
	case ND_FLORA_TIER_FAR_CANOPY:
		return flora_eval_far_canopy_proc(world_id, cx, cy, out);
	case ND_FLORA_TIER_MID_CANOPY:
		return flora_eval_mid_canopy_proc(world_id, cx, cy, out);
	case ND_FLORA_TIER_UNDERSTORY:
		return flora_eval_understory_proc(world_id, cx, cy, out);
	case ND_FLORA_TIER_MEADOW:
		return flora_eval_meadow_proc(world_id, cx, cy, out);
	default:
		return 0u;
	}
}

uint32_t nd_flora_eval_cell(uint16_t world_id, nd_flora_tier_t tier,
                            int32_t cx, int32_t cy,
                            const nd_room_override_t *overrides, uint32_t override_count,
                            nd_flora_inst_t *out, uint32_t out_cap)
{
	if (!out || out_cap == 0u || tier >= ND_FLORA_TIER_COUNT)
		return 0u;

	uint32_t written = 0u;
	nd_flora_inst_t proc_buf[ND_FLORA_MAX_CELL_INSTS];
	uint32_t proc_n = flora_eval_cell_proc(world_id, tier, cx, cy, proc_buf, ND_FLORA_MAX_CELL_INSTS);
	for (uint32_t i = 0; i < proc_n && written < out_cap; i++) {
		if (override_count > 0u && overrides &&
		    flora_point_suppressed(proc_buf[i].wx, proc_buf[i].wy, overrides, override_count))
			continue;
		out[written++] = proc_buf[i];
	}

	/* Append any authoritative server room override instances belonging to (tier, cx, cy) */
	if (override_count > 0u && overrides) {
		int32_t cell_wu = nd_flora_tier_cell_wu(tier);
		float cell_x0 = (float)(cx * cell_wu);
		float cell_y0 = (float)(cy * cell_wu);
		float cell_x1 = cell_x0 + (float)cell_wu;
		float cell_y1 = cell_y0 + (float)cell_wu;
		for (uint32_t k = 0; k < override_count && written < out_cap; k++) {
			const nd_room_override_t *ov = &overrides[k];
			if (ov->inst_count == 0u)
				continue;
			if (ov->wx1 <= cell_x0 || ov->wx0 >= cell_x1 ||
			    ov->wy1 <= cell_y0 || ov->wy0 >= cell_y1)
				continue;
			uint8_t icnt = ov->inst_count;
			if (icnt > ND_FLORA_MAX_OVERRIDE_INSTANCES)
				icnt = ND_FLORA_MAX_OVERRIDE_INSTANCES;
			for (uint8_t m = 0; m < icnt && written < out_cap; m++) {
				const nd_flora_inst_t *oi = &ov->insts[m];
				if (oi->tier != (uint8_t)tier)
					continue;
				if (flora_fdiv((int32_t)floorf(oi->wx), cell_wu) == cx &&
				    flora_fdiv((int32_t)floorf(oi->wy), cell_wu) == cy) {
					out[written++] = *oi;
				}
			}
		}
	}

	return written;
}

uint32_t nd_flora_eval_rect(uint16_t world_id, nd_flora_tier_t tier,
                            int32_t cx0, int32_t cy0,
                            int32_t cells_x, int32_t cells_y,
                            const nd_room_override_t *overrides, uint32_t override_count,
                            nd_flora_inst_t *out, uint32_t out_cap)
{
	if (!out || out_cap == 0u || cells_x <= 0 || cells_y <= 0 || tier >= ND_FLORA_TIER_COUNT)
		return 0u;
	uint32_t total = 0u;
	for (int32_t dy = 0; dy < cells_y && total < out_cap; dy++) {
		for (int32_t dx = 0; dx < cells_x && total < out_cap; dx++) {
			total += nd_flora_eval_cell(world_id, tier, cx0 + dx, cy0 + dy,
			                            overrides, override_count,
			                            out + total, out_cap - total);
		}
	}
	return total;
}

/* --- Unified spatial chunk cache (4-way LRU + 2 MB flat slab) ----------- */

void nd_flora_cache_init(nd_flora_cache_t *cache)
{
	if (!cache)
		return;
	memset(cache, 0, sizeof(*cache));
	cache->slab_cursor = 1u;
	cache->lru_tick = 1u;
}

void nd_flora_cache_reset(nd_flora_cache_t *cache)
{
	nd_flora_cache_init(cache);
}

const nd_flora_inst_t *nd_flora_cache_get_chunk(nd_flora_cache_t *cache,
                                                uint16_t world_id, nd_flora_tier_t tier,
                                                int32_t ck_x, int32_t ck_y,
                                                uint32_t *out_count,
                                                uint32_t *max_builds_rem)
{
	if (out_count) *out_count = 0u;
	if (!cache || tier >= ND_FLORA_TIER_COUNT)
		return NULL;
	if (cache->slab_cursor == 0u)
		nd_flora_cache_init(cache);

	uint8_t pbits = nd_field_get_planet_bits();
	uint32_t epoch = nd_field_get_planet_epoch();
	uint32_t h = flora_hash3(ck_x, ck_y, ((int32_t)world_id << 4) | (int32_t)tier, 0x43484E4Bu);
	uint32_t set_base = (h & (ND_FLORA_CACHE_SETS - 1u)) * ND_FLORA_CACHE_WAYS;

	nd_flora_cache_slot_t *victim = &cache->slots[set_base];
	uint32_t oldest_touch = UINT32_MAX;

	for (uint32_t w = 0; w < ND_FLORA_CACHE_WAYS; w++) {
		nd_flora_cache_slot_t *s = &cache->slots[set_base + w];
		if (s->valid &&
		    s->ck_x == ck_x && s->ck_y == ck_y &&
		    s->world_id == world_id && s->tier == (uint8_t)tier &&
		    s->planet_bits == pbits && s->planet_epoch == epoch &&
		    (cache->slab_cursor - s->slab_seq) <= (uint64_t)ND_FLORA_SLAB_CAP) {
			s->last_touch = ++cache->lru_tick;
			cache->hits++;
			if (out_count) *out_count = s->count;
			return &cache->slab[s->slab_off];
		}
		if (!s->valid) {
			victim = s;
			oldest_touch = 0u;
		} else if (oldest_touch != 0u && s->last_touch < oldest_touch) {
			oldest_touch = s->last_touch;
			victim = s;
		}
	}

	if (max_builds_rem) {
		if (*max_builds_rem == 0u)
			return NULL;
		(*max_builds_rem)--;
	}

	cache->misses++;
	nd_flora_inst_t tmp[ND_FLORA_MAX_CHUNK_INSTS];
	int32_t cx0 = ck_x * ND_FLORA_CHUNK_CELLS;
	int32_t cy0 = ck_y * ND_FLORA_CHUNK_CELLS;
	uint32_t cnt = nd_flora_eval_rect(world_id, tier, cx0, cy0,
	                                  ND_FLORA_CHUNK_CELLS, ND_FLORA_CHUNK_CELLS,
	                                  NULL, 0u, tmp, ND_FLORA_MAX_CHUNK_INSTS);

	uint32_t off = (uint32_t)(cache->slab_cursor & (ND_FLORA_SLAB_CAP - 1u));
	if (off + cnt > ND_FLORA_SLAB_CAP) {
		cache->slab_cursor += (uint64_t)(ND_FLORA_SLAB_CAP - off);
		off = 0u;
	}
	if (cnt > 0u)
		memcpy(&cache->slab[off], tmp, (size_t)cnt * sizeof(nd_flora_inst_t));
	uint64_t start_seq = cache->slab_cursor;
	cache->slab_cursor += (uint64_t)cnt;

	victim->ck_x         = ck_x;
	victim->ck_y         = ck_y;
	victim->world_id     = world_id;
	victim->tier         = (uint8_t)tier;
	victim->planet_bits  = pbits;
	victim->planet_epoch = epoch;
	victim->slab_off     = off;
	victim->slab_seq     = start_seq + (uint64_t)cnt;
	victim->last_touch   = ++cache->lru_tick;
	victim->count        = (uint16_t)cnt;
	victim->valid        = 1u;

	if (out_count) *out_count = cnt;
	return &cache->slab[off];
}

uint32_t nd_flora_query_region(nd_flora_cache_t *cache,
                               uint16_t world_id, nd_flora_tier_t tier,
                               float min_wx, float min_wy, float max_wx, float max_wy,
                               const nd_room_override_t *overrides, uint32_t override_count,
                               nd_flora_inst_t *out, uint32_t out_cap)
{
	if (!out || out_cap == 0u || tier >= ND_FLORA_TIER_COUNT)
		return 0u;
	if (max_wx < min_wx || max_wy < min_wy)
		return 0u;

	int32_t cell_wu = nd_flora_tier_cell_wu(tier);
	int32_t chunk_wu = cell_wu * ND_FLORA_CHUNK_CELLS;

	int32_t ck_x0 = flora_fdiv((int32_t)floorf(min_wx), chunk_wu);
	int32_t ck_x1 = flora_fdiv((int32_t)floorf(max_wx), chunk_wu);
	int32_t ck_y0 = flora_fdiv((int32_t)floorf(min_wy), chunk_wu);
	int32_t ck_y1 = flora_fdiv((int32_t)floorf(max_wy), chunk_wu);

	/* Union AABB of active room overrides for O(1) chunk skip */
	bool has_ov = (overrides != NULL && override_count > 0u);
	float ov_x0 = 0.0f, ov_y0 = 0.0f, ov_x1 = 0.0f, ov_y1 = 0.0f;
	if (has_ov) {
		ov_x0 = overrides[0].wx0; ov_y0 = overrides[0].wy0;
		ov_x1 = overrides[0].wx1; ov_y1 = overrides[0].wy1;
		for (uint32_t k = 1u; k < override_count; k++) {
			if (overrides[k].wx0 < ov_x0) ov_x0 = overrides[k].wx0;
			if (overrides[k].wy0 < ov_y0) ov_y0 = overrides[k].wy0;
			if (overrides[k].wx1 > ov_x1) ov_x1 = overrides[k].wx1;
			if (overrides[k].wy1 > ov_y1) ov_y1 = overrides[k].wy1;
		}
	}

	uint32_t written = 0u;
	for (int32_t cky = ck_y0; cky <= ck_y1 && written < out_cap; cky++) {
		float cy0 = (float)(cky * chunk_wu);
		float cy1 = cy0 + (float)chunk_wu;
		for (int32_t ckx = ck_x0; ckx <= ck_x1 && written < out_cap; ckx++) {
			float cx0 = (float)(ckx * chunk_wu);
			float cx1 = cx0 + (float)chunk_wu;
			bool check_ov = has_ov && !(cx1 <= ov_x0 || cx0 >= ov_x1 || cy1 <= ov_y0 || cy0 >= ov_y1);

			uint32_t cnt = 0u;
			nd_flora_inst_t local_buf[ND_FLORA_MAX_CHUNK_INSTS];
			const nd_flora_inst_t *src = NULL;
			if (cache) {
				src = nd_flora_cache_get_chunk(cache, world_id, tier, ckx, cky, &cnt, NULL);
			} else {
				cnt = nd_flora_eval_rect(world_id, tier,
				                         ckx * ND_FLORA_CHUNK_CELLS, cky * ND_FLORA_CHUNK_CELLS,
				                         ND_FLORA_CHUNK_CELLS, ND_FLORA_CHUNK_CELLS,
				                         NULL, 0u, local_buf, ND_FLORA_MAX_CHUNK_INSTS);
				src = local_buf;
			}
			if (!src || cnt == 0u)
				continue;

			for (uint32_t i = 0; i < cnt && written < out_cap; i++) {
				const nd_flora_inst_t *inst = &src[i];
				if (inst->wx < min_wx || inst->wx > max_wx ||
				    inst->wy < min_wy || inst->wy > max_wy)
					continue;
				if (check_ov && flora_point_suppressed(inst->wx, inst->wy, overrides, override_count))
					continue;
				out[written++] = *inst;
			}
		}
	}

	/* Append authoritative server room override instances inside [min_wx..max_wx] x [min_wy..max_wy] */
	if (has_ov) {
		for (uint32_t k = 0; k < override_count && written < out_cap; k++) {
			const nd_room_override_t *ov = &overrides[k];
			if (ov->inst_count == 0u)
				continue;
			if (ov->wx1 < min_wx || ov->wx0 > max_wx || ov->wy1 < min_wy || ov->wy0 > max_wy)
				continue;
			uint8_t icnt = ov->inst_count;
			if (icnt > ND_FLORA_MAX_OVERRIDE_INSTANCES)
				icnt = ND_FLORA_MAX_OVERRIDE_INSTANCES;
			for (uint8_t m = 0; m < icnt && written < out_cap; m++) {
				const nd_flora_inst_t *oi = &ov->insts[m];
				if (oi->tier != (uint8_t)tier)
					continue;
				if (oi->wx >= min_wx && oi->wx <= max_wx &&
				    oi->wy >= min_wy && oi->wy <= max_wy) {
					out[written++] = *oi;
				}
			}
		}
	}

	return written;
}

uint32_t nd_flora_active_tiers_mask(float cam_dist, float detail_scale)
{
	float det = (detail_scale < 0.25f) ? 0.25f : ((detail_scale > 2.50f) ? 2.50f : detail_scale);
	float near_det = (det < 0.55f) ? 0.55f : ((det > 1.65f) ? 1.65f : det);
	uint32_t mask = 0u;

	if (cam_dist <= 520000.0f * det)
		mask |= (1u << ND_FLORA_TIER_FAR_CANOPY);
	if (cam_dist <= 13440.0f * det)
		mask |= (1u << ND_FLORA_TIER_MID_CANOPY);
	if (cam_dist <= 2800.0f * near_det)
		mask |= (1u << ND_FLORA_TIER_UNDERSTORY);
	if (cam_dist <= 2200.0f * near_det)
		mask |= (1u << ND_FLORA_TIER_MEADOW);

	return mask;
}

uint32_t nd_flora_query_view(nd_flora_cache_t *cache,
                             uint16_t world_id,
                             float cam_dist, float detail_scale,
                             float min_wx, float min_wy, float max_wx, float max_wy,
                             const nd_room_override_t *overrides, uint32_t override_count,
                             nd_flora_inst_t *out, uint32_t out_cap)
{
	if (!out || out_cap == 0u)
		return 0u;
	uint32_t mask = nd_flora_active_tiers_mask(cam_dist, detail_scale);
	uint32_t total = 0u;
	for (uint32_t t = 0u; t < (uint32_t)ND_FLORA_TIER_COUNT && total < out_cap; t++) {
		if ((mask & (1u << t)) == 0u)
			continue;
		total += nd_flora_query_region(cache, world_id, (nd_flora_tier_t)t,
		                               min_wx, min_wy, max_wx, max_wy,
		                               overrides, override_count,
		                               out + total, out_cap - total);
	}
	return total;
}

void nd_flora_room_override_mask(int32_t room_x, int32_t room_y,
                                 float wx0, float wy0, float wx1, float wy1,
                                 nd_room_override_t *out)
{
	if (!out)
		return;
	memset(out, 0, sizeof(*out));
	out->room_x        = room_x;
	out->room_y        = room_y;
	out->wx0           = wx0;
	out->wy0           = wy0;
	out->wx1           = wx1;
	out->wy1           = wy1;
	out->suppress_proc = 1u;
	out->inst_count    = 0u;
}

void nd_flora_room_override_from_tile(uint16_t world_id,
                                      const ndw_tile_t *tile,
                                      const int16_t pos[4],
                                      nd_room_override_t *out)
{
	if (!out || !tile || !pos)
		return;
	int32_t rx = (int32_t)pos[0];
	int32_t ry_grid = -(int32_t)pos[1];
	float wx0 = (float)(rx * NDW_TILE_W);
	float wy0 = (float)(ry_grid * NDW_TILE_H);
	nd_flora_room_override_mask(rx, (int32_t)pos[1],
	                            wx0, wy0, wx0 + (float)NDW_TILE_W, wy0 + (float)NDW_TILE_H,
	                            out);

	ndw_obj_t objs[NDW_MAX_OBJ];
	int n = nd_room_tile_objects_cached(tile, pos, 0, objs);
	for (int i = 0; i < n && out->inst_count < ND_FLORA_MAX_OVERRIDE_INSTANCES; i++) {
		const ndw_obj_t *o = &objs[i];
		float wx = wx0 + (float)o->x;
		float wy = wy0 + (float)o->y;
		nd_field_sample_t fs = nd_field_sample_step_f(world_id, 0.0f, (int32_t)floorf(wx), (int32_t)floorf(wy));
		float wz = (float)fs.elevation_q12_4 * 0.0625f;
		uint32_t h = flora_hash3((int32_t)floorf(wx), (int32_t)floorf(wy), (int32_t)world_id, 0x524F4F4Du);

		nd_flora_inst_t inst;
		memset(&inst, 0, sizeof(inst));
		inst.wx        = wx;
		inst.wy        = wy;
		inst.wz        = wz;
		inst.yaw_rad   = FLORA_TWO_PI * flora_u01(h, 0xFFFFu);
		inst.biome_id  = fs.bio;
		inst.seed_hash = h;
		inst.flags     = (uint16_t)ND_FLORA_F_SERVER_ROOM;

		if (o->plant_id && ND_PLANT_UNPACK_PRESENT(o->plant_id)) {
			unsigned sp = ND_PLANT_UNPACK_IDX(o->plant_id);
			unsigned is_big = ND_PLANT_UNPACK_BIG(o->plant_id);
			unsigned var = (ND_PLANT_UNPACK_VAR(o->plant_id) - 1u) & 3u;
			float w_wu = 0.0f, h_wu = 0.0f, ay_wu = 0.0f;
			nd_m3d_plant_metric_dims(sp, is_big, &w_wu, &h_wu, &ay_wu);
			inst.species_id = (uint16_t)sp;
			inst.variant    = (uint8_t)var;
			inst.stage      = (uint8_t)is_big;
			inst.scale      = (h_wu > 4.0f) ? h_wu : 24.0f;
			inst.tier       = (inst.scale >= 120.0f) ? (uint8_t)ND_FLORA_TIER_FAR_CANOPY
			                : ((inst.scale >= 48.0f) ? (uint8_t)ND_FLORA_TIER_MID_CANOPY
			                                         : (uint8_t)ND_FLORA_TIER_UNDERSTORY);
			out->insts[out->inst_count++] = inst;
		} else if (o->kind == NDW_K_STONE || o->kind == NDW_K_ROCK || o->kind == NDW_K_BOULDER) {
			uint8_t st_stage = (o->kind == NDW_K_BOULDER) ? 2u : ((o->kind == NDW_K_ROCK) ? 1u : 0u);
			inst.species_id = st_stage;
			inst.variant    = (uint8_t)(h & 3u);
			inst.stage      = st_stage;
			inst.scale      = (st_stage == 2u) ? 44.0f : ((st_stage == 1u) ? 24.0f : 12.0f);
			inst.tier       = (uint8_t)ND_FLORA_TIER_UNDERSTORY;
			inst.flags     |= (uint16_t)ND_FLORA_F_ROCK;
			out->insts[out->inst_count++] = inst;
		}
	}
}

/* =========================================================================
 * Canonical CPU Grass Chunk Builder (Layer 1 — Zero GL)
 * ========================================================================= */

static inline uint32_t grass_rotl32(uint32_t x, int r)
{
	return (x << r) | (x >> (32 - r));
}

static inline uint32_t grass_chaff_hash3(int32_t px, int32_t py, int32_t pz, uint32_t seed)
{
	uint32_t v1 = ((uint32_t)py & 0xFFFFu) | (((uint32_t)px & 0xFFFFu) << 16u);
	uint32_t v2 = ((uint32_t)pz & 0xFFFFu);
	uint32_t h = seed + 0x165667B1u + 6u;
	h += v1 * 0xC2B2AE3Du;
	h = grass_rotl32(h, 17) * 0x27D4EB2Fu;
	h += v2 * 0x85EBCA77u;
	h = grass_rotl32(h, 13) * 0xC2B2AE3Du;
	h ^= h >> 15u;
	h *= 0x85EBCA77u;
	h ^= h >> 16u;
	return h;
}

static inline void grass_chaff_grad_dir(int32_t cx, int32_t cy, uint32_t seed,
                                        float *out_gx, float *out_gy)
{
	uint32_t h = grass_chaff_hash3(cx, cy, 0, seed);
	float gx = (float)((int32_t)(h & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
	float gy = (float)((int32_t)(h >> 16u) - 32768) * (1.0f / 32768.0f);
	float inv_len = 1.0f / sqrtf(gx * gx + gy * gy + 1e-6f);
	*out_gx = gx * inv_len;
	*out_gy = gy * inv_len;
}

static inline float grass_chaff_grad_noise2d_val(float px, float py, uint32_t seed)
{
	float ipx = floorf(px);
	float ipy = floorf(py);
	float fpx = px - ipx;
	float fpy = py - ipy;
	float ux = fpx * fpx * fpx * (fpx * (fpx * 6.0f - 15.0f) + 10.0f);
	float uy = fpy * fpy * fpy * (fpy * (fpy * 6.0f - 15.0f) + 10.0f);
	int32_t cx = (int32_t)ipx;
	int32_t cy = (int32_t)ipy;

	float g00x, g00y, g10x, g10y, g01x, g01y, g11x, g11y;
	grass_chaff_grad_dir(cx,     cy,     seed, &g00x, &g00y);
	grass_chaff_grad_dir(cx + 1, cy,     seed, &g10x, &g10y);
	grass_chaff_grad_dir(cx,     cy + 1, seed, &g01x, &g01y);
	grass_chaff_grad_dir(cx + 1, cy + 1, seed, &g11x, &g11y);

	float v00 = g00x * fpx + g00y * fpy;
	float v10 = g10x * (fpx - 1.0f) + g10y * fpy;
	float v01 = g01x * fpx + g01y * (fpy - 1.0f);
	float v11 = g11x * (fpx - 1.0f) + g11y * (fpy - 1.0f);

	float k0 = v10 - v00;
	float k1 = v01 - v00;
	float k2 = v11 - v01 - k0;
	float val = 0.5f + 0.70710678f * (v00 + k0 * ux + k1 * uy + k2 * ux * uy);
	if (val < 0.0f) val = 0.0f;
	if (val > 1.0f) val = 1.0f;
	return val;
}

static inline float grass_smoothstep01(float e0, float e1, float x)
{
	float t = (x - e0) / (e1 - e0);
	t = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);
	return t * t * (3.0f - 2.0f * t);
}

static inline float grass_eval_trail_weight(float px, float py, float slope_mag)
{
	if (slope_mag >= 0.40f)
		return 0.0f;
	float u1 = px * 0.0042f + py * 0.0029f
	         + 0.85f * sinf(py * 0.0061f - px * 0.0033f)
	         + 0.40f * cosf(px * 0.0117f + py * 0.0089f);
	float u2 = px * -0.0031f + py * 0.0046f
	         + 0.80f * sinf(px * 0.0057f + py * 0.0037f)
	         + 0.38f * cosf(py * 0.0109f - px * 0.0083f);
	float d1 = fabsf(sinf(u1));
	float d2 = fabsf(sinf(u2));
	float g1 = grass_smoothstep01(0.15f, 0.55f, sinf(px * 0.0011f - py * 0.0014f + 0.6f));
	float g2 = grass_smoothstep01(0.20f, 0.60f, cosf(px * 0.0013f + py * 0.0009f - 0.4f));
	float t1 = (1.0f - grass_smoothstep01(0.038f, 0.095f, d1)) * g1;
	float t2 = (1.0f - grass_smoothstep01(0.035f, 0.088f, d2)) * g2;
	float t = (t1 > t2) ? t1 : t2;
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	return t * (1.0f - grass_smoothstep01(0.20f, 0.40f, slope_mag));
}

uint32_t nd_flora_build_grass_chunk(uint16_t world,
                                    int32_t ox, int32_t oy,
                                    int32_t span_w, int32_t span_h,
                                    int32_t grid_n, float sea_level,
                                    const int32_t *height_i32,
                                    const uint32_t *color_rgba,
                                    uint32_t chunk_w, uint32_t chunk_h,
                                    const nd_room_override_t *overrides,
                                    uint32_t override_count,
                                    nd_grass_tuft_t *out_tufts,
                                    uint32_t out_cap)
{
	if (!height_i32 || !color_rgba || !out_tufts || out_cap == 0u ||
	    chunk_w == 0u || chunk_h == 0u)
		return 0u;
	if (grid_n < 1) grid_n = 1;
	if (grid_n > 68) grid_n = 68;

	uint32_t count = 0u;
	float max_cx = (chunk_w > 1u) ? (float)(chunk_w - 1u) : 1.0f;
	float max_cy = (chunk_h > 1u) ? (float)(chunk_h - 1u) : 1.0f;
	int32_t ic_max_x = (int32_t)(chunk_w - 1u);
	int32_t ic_max_y = (int32_t)(chunk_h - 1u);
	float tex_to_world_x = max_cx / ((span_w > 1) ? (float)span_w : 1.0f);
	float tex_to_world_y = max_cy / ((span_h > 1) ? (float)span_h : 1.0f);
	float inv_gn = 1.0f / (float)grid_n;
	int32_t oxI = (int32_t)floorf((float)ox * 0.25f);
	int32_t oyI = (int32_t)floorf((float)oy * 0.25f);
	float base_wl_f = (float)nd_field_water_level(world);

	const nd_cover_surfs_t *cov_surfs = nd_cover_get_surfaces(world);
	nd_field_sample_t fs_chunk = nd_field_sample(world, 0, ox + (span_w / 2), oy + (span_h / 2));
	int32_t sea_t_c_i = (int32_t)fs_chunk.climate_temp +
	                    nd_field_lapse_cool(fs_chunk.coarse_elev - fs_chunk.water_level);
	if (sea_t_c_i < -32000) sea_t_c_i = -32000;
	if (sea_t_c_i >  32000) sea_t_c_i =  32000;
	float rain_norm_c = (ND_FIELD_RAIN_MAX > 0u)
	                  ? nd_cover_clamp01((float)fs_chunk.rain / (float)ND_FIELD_RAIN_MAX)
	                  : 0.5f;
	float snow_z_c = nd_field_snowline_z_wu((int16_t)sea_t_c_i, fs_chunk.rain);
	float inv_snow_ref_c = 1.0f / fmaxf(nd_field_get_planet_scale().snowline_base_wu, 1550.0f);

	for (int iy = 0; iy < grid_n; iy++) {
		for (int ix = 0; ix < grid_n; ix++) {
			if (count >= out_cap)
				return count;

			uint32_t h0 = grass_chaff_hash3(ix + oxI * 17, iy + oyI * 29, oxI ^ (oyI * 31), 0x47524153u);
			uint32_t h1 = grass_chaff_hash3(ix * 3 + oxI * 13, iy * 5 + oyI * 19, (int32_t)(h0 & 0xFFFFu), 0x434C4F56u);
			float jx = 0.08f + 0.84f * ((float)(h0 & 0xFFFFu) * (1.0f / 65535.0f));
			float jy = 0.08f + 0.84f * ((float)((h0 >> 16u) & 0xFFFFu) * (1.0f / 65535.0f));
			float rYaw  = FLORA_TWO_PI * ((float)(h1 & 0xFFFFu) * (1.0f / 65535.0f));
			float rSize = (float)((h1 >> 16u) & 0xFFu) * (1.0f / 255.0f);
			float rHue  = (float)((h1 >> 24u) & 0xFFu) * (1.0f / 255.0f);

			float uvx = ((float)ix + jx) * inv_gn;
			float uvy = ((float)iy + jy) * inv_gn;
			if (uvx < 0.002f) uvx = 0.002f; else if (uvx > 0.998f) uvx = 0.998f;
			if (uvy < 0.002f) uvy = 0.002f; else if (uvy > 0.998f) uvy = 0.998f;

			float wx = (float)ox + uvx * (float)span_w;
			float wy = (float)oy + uvy * (float)span_h;
			if (override_count > 0u && flora_point_suppressed(wx, wy, overrides, override_count))
				continue;

			float px = uvx * max_cx;
			float py = uvy * max_cy;
			int32_t i0x = (int32_t)floorf(px);
			int32_t i0y = (int32_t)floorf(py);
			if (i0x < 0) i0x = 0; else if (i0x > ic_max_x) i0x = ic_max_x;
			if (i0y < 0) i0y = 0; else if (i0y > ic_max_y) i0y = ic_max_y;
			int32_t i1x = (i0x < ic_max_x) ? (i0x + 1) : ic_max_x;
			int32_t i1y = (i0y < ic_max_y) ? (i0y + 1) : ic_max_y;
			float fx = px - (float)i0x;
			float fy = py - (float)i0y;
			if (fx < 0.0f) fx = 0.0f; else if (fx > 1.0f) fx = 1.0f;
			if (fy < 0.0f) fy = 0.0f; else if (fy > 1.0f) fy = 1.0f;

			size_t row0 = (size_t)i0y * (size_t)chunk_w;
			size_t row1 = (size_t)i1y * (size_t)chunk_w;
			float h00 = (float)height_i32[row0 + (size_t)i0x];
			float h10 = (float)height_i32[row0 + (size_t)i1x];
			float h01 = (float)height_i32[row1 + (size_t)i0x];
			float h11 = (float)height_i32[row1 + (size_t)i1x];
			float hm0 = h00 + (h10 - h00) * fx;
			float hm1 = h01 + (h11 - h01) * fx;
			float wz  = (hm0 + (hm1 - hm0) * fy) * 0.0625f;

			uint32_t c00 = color_rgba[row0 + (size_t)i0x];
			uint32_t c10 = color_rgba[row0 + (size_t)i1x];
			uint32_t c01 = color_rgba[row1 + (size_t)i0x];
			uint32_t c11 = color_rgba[row1 + (size_t)i1x];
			float w00 = (1.0f - fx) * (1.0f - fy);
			float w10 = fx * (1.0f - fy);
			float w01 = (1.0f - fx) * fy;
			float w11 = fx * fy;
			float sa = ((float)((c00 >> 24u) & 0xFFu) * w00 + (float)((c10 >> 24u) & 0xFFu) * w10 +
			            (float)((c01 >> 24u) & 0xFFu) * w01 + (float)((c11 >> 24u) & 0xFFu) * w11) * (1.0f / 255.0f);
			float eff_sea = (sea_level > base_wl_f + 0.5f && sa > 0.75f) ? base_wl_f : sea_level;

			float shoreEnv = (eff_sea > -900.0f) ? grass_smoothstep01(1.3f, 4.4f, wz - eff_sea) : 1.0f;
			if (shoreEnv <= 0.015f)
				continue;

			float gx = ((h10 - h00) + ((h11 - h01) - (h10 - h00)) * fy) * tex_to_world_x * 0.0625f;
			float gy = ((h01 - h00) + ((h11 - h10) - (h01 - h00)) * fx) * tex_to_world_y * 0.0625f;
			float slopeMag = sqrtf(gx * gx + gy * gy);
			float slopeEnv = 1.0f - grass_smoothstep01(0.24f, 0.46f, slopeMag);
			if (shoreEnv * slopeEnv <= 0.015f)
				continue;

			float sr = ((float)(c00 & 0xFFu) * w00 + (float)(c10 & 0xFFu) * w10 +
			            (float)(c01 & 0xFFu) * w01 + (float)(c11 & 0xFFu) * w11) * (1.0f / 255.0f);
			float sg = ((float)((c00 >> 8u) & 0xFFu) * w00 + (float)((c10 >> 8u) & 0xFFu) * w10 +
			            (float)((c01 >> 8u) & 0xFFu) * w01 + (float)((c11 >> 8u) & 0xFFu) * w11) * (1.0f / 255.0f);
			float sb = ((float)((c00 >> 16u) & 0xFFu) * w00 + (float)((c10 >> 16u) & 0xFFu) * w10 +
			            (float)((c01 >> 16u) & 0xFFu) * w01 + (float)((c11 >> 16u) & 0xFFu) * w11) * (1.0f / 255.0f);

			float maxRG = (sr > sg) ? sr : sg;
			float maxBio = (maxRG > sb) ? maxRG : sb;
			float minRG = (sr < sg) ? sr : sg;
			float minBio = (minRG < sb) ? minRG : sb;
			float wVolc   = 1.0f - grass_smoothstep01(0.18f, 0.32f, maxBio);
			float wPolar  = grass_smoothstep01(0.65f, 0.85f, minBio) * (1.0f - grass_smoothstep01(0.04f, 0.14f, maxRG - sb));
			float wDesert = grass_smoothstep01(0.62f, 0.72f, sr) * grass_smoothstep01(0.58f, 0.68f, sg) *
			                grass_smoothstep01(0.42f, 0.50f, sb) * (1.0f - wPolar);
			float wAlpine = grass_smoothstep01(0.44f, 0.62f, minBio) *
			                (1.0f - grass_smoothstep01(0.03f, 0.09f, maxBio - minBio)) * (1.0f - wPolar);
			float bioDensity = 1.0f - wVolc * 0.99f - wPolar * 0.96f - wDesert * 0.95f - wAlpine * 0.55f;
			if (bioDensity < 0.0f) bioDensity = 0.0f; else if (bioDensity > 1.0f) bioDensity = 1.0f;
			if (rSize > bioDensity * 1.10f)
				continue;

			/* Canonical ecological light-competition & geomorphic rockiness gate */
			chaff_eval_t cn = chaff_surf_eval_i32(&cov_surfs->canopy_surf, (int32_t)wx, (int32_t)wy, 0.0f);
			chaff_eval_t rn = chaff_surf_eval_i32(&cov_surfs->rock_surf,   (int32_t)wx, (int32_t)wy, 0.0f);
			float elev_rel = (eff_sea > -900.0f) ? (wz - eff_sea) : wz;
			nd_cover_input_t cin;
			cin.elev_above_water = elev_rel;
			cin.slope            = slopeMag;
			cin.convexity        = 0.0f;
			cin.sea_temp         = (float)sea_t_c_i;
			cin.climate_temp     = (float)sea_t_c_i - 81.0f * (fmaxf(0.0f, elev_rel) * inv_snow_ref_c);
			cin.rain_norm        = rain_norm_c;
			cin.snowline_z       = snow_z_c;
			cin.canopy_noise     = nd_cover_clamp01(0.5f + cn.val);
			cin.rock_noise       = nd_cover_clamp01(0.5f + rn.val);
			cin.bio              = (wVolc > 0.5f) ? BIOME_VOLCANIC : fs_chunk.bio;
			nd_cover_sample_t cov = nd_cover_eval(&cin);
			float eff_density = bioDensity * cov.understory;
			if (eff_density <= 0.04f || rSize > eff_density * 1.05f)
				continue;

			float patchN = grass_chaff_grad_noise2d_val(wx * 0.024f, wy * 0.024f, 0x47525041u);
			if (rSize > eff_density * (0.68f + 0.42f * patchN))
				continue;

			float trailEnv = 1.0f - grass_smoothstep01(0.18f, 0.62f, grass_eval_trail_weight(wx, wy, slopeMag));
			float staticEnv = shoreEnv * slopeEnv * trailEnv;
			if (staticEnv <= 0.015f)
				continue;

			float lushN = grass_chaff_grad_noise2d_val(wx * 0.0085f, wy * 0.0085f, 0x4C555348u);
			float lp_mix = lushN * 0.65f + patchN * 0.35f;
			if (lp_mix < 0.0f) lp_mix = 0.0f; else if (lp_mix > 1.0f) lp_mix = 1.0f;
			float lushBoost = (0.82f + (1.38f - 0.82f) * lp_mix) * (1.0f - wAlpine * 0.42f) *
			                  (0.50f + 0.50f * cov.understory);
			float tierH;
			if (rHue > 0.68f)
				tierH = 18.0f + (31.0f - 18.0f) * ((rHue - 0.68f) / 0.32f);
			else if (rHue < 0.28f)
				tierH = 8.0f + (14.0f - 8.0f) * (rHue / 0.28f);
			else
				tierH = 13.0f + (21.0f - 13.0f) * ((rHue - 0.28f) / 0.40f);
			float tuftHBase = tierH * lushBoost;
			float tuftWBase = (4.8f + 4.0f * rSize) * ((rHue < 0.28f) ? 1.25f : 1.0f);

			float nInv = 1.0f / sqrtf(gx * gx + gy * gy + 1.0f);
			float ntx = -gx * nInv;
			float nty = -gy * nInv;
			float ntz =  1.0f * nInv;

			nd_grass_tuft_t *t = &out_tufts[count++];
			t->tuft0[0] = uvx;
			t->tuft0[1] = uvy;
			t->tuft0[2] = wz;
			t->tuft0[3] = rYaw;
			t->tuft1[0] = tuftWBase;
			t->tuft1[1] = tuftHBase;
			t->tuft1[2] = staticEnv;
			t->tuft1[3] = rHue;
			t->sub_rgba[0] = (uint8_t)(sr * 255.0f + 0.5f);
			t->sub_rgba[1] = (uint8_t)(sg * 255.0f + 0.5f);
			t->sub_rgba[2] = (uint8_t)(sb * 255.0f + 0.5f);
			t->sub_rgba[3] = 255u;
			t->nterr_rgba[0] = (uint8_t)((ntx * 0.5f + 0.5f) * 255.0f + 0.5f);
			t->nterr_rgba[1] = (uint8_t)((nty * 0.5f + 0.5f) * 255.0f + 0.5f);
			t->nterr_rgba[2] = (uint8_t)((ntz * 0.5f + 0.5f) * 255.0f + 0.5f);
			t->nterr_rgba[3] = 255u;
		}
	}

	return count;
}
