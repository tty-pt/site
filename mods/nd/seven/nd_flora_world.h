/*
 * nd_flora_world.h — Single Canonical Flora Placement Engine for NeverDark Seven.
 *
 * Pure C99, zero GL, zero DOM, deterministic, thread/worker-safe.
 * Owns ONE unified spatial chunk cache (ring-indexed 4-way LRU over
 * (world_id, tier, chunk_x, chunk_y)) backed by a single flat slab of
 * 32-byte `nd_flora_inst_t` records (2 per 64B cache line).
 *
 * Strict Subset Invariant (Horizon ⊂ Far ⊂ Mid ⊂ Near):
 *   Every tree generated at ND_FLORA_TIER_FAR_CANOPY for world cell (cx, cy)
 *   exists at the exact same (wx, wy, wz, scale, yaw_rad, species_id, variant,
 *   stage, biome_id, flags, seed_hash) at every camera distance (10 wu .. 520k wu)
 *   and across main thread + worker threads. Moving closer ONLY promotes LOD and
 *   adds finer tiers (MID_CANOPY, UNDERSTORY, MEADOW).
 */

#ifndef ND_FLORA_WORLD_H
#define ND_FLORA_WORLD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <nd/seven-world.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	ND_FLORA_TIER_FAR_CANOPY = 0, /* 320 wu grid: hero canopy trees (visible 0 .. horizon) */
	ND_FLORA_TIER_MID_CANOPY = 1, /* 128 wu grid: secondary canopy & sub-canopy (0 .. 4,500+ wu) */
	ND_FLORA_TIER_UNDERSTORY = 2, /*  64 wu grid: shrubs, saplings, ferns, logs, geobreaks (0 .. 900+ wu) */
	ND_FLORA_TIER_MEADOW     = 3, /*  32 wu grid: wildflowers, meadow clumps, reeds (0 .. 320+ wu) */
	ND_FLORA_TIER_COUNT
} nd_flora_tier_t;

#define ND_FLORA_SPECIES_NONE     0xFFFFu

/* Instance classification flags (nd_flora_inst_t.flags) */
#define ND_FLORA_F_SERVER_ROOM    (1u << 0) /* Originated from authoritative server room override */
#define ND_FLORA_F_ROCK           (1u << 1) /* Geological rock / boulder / stone */
#define ND_FLORA_F_DEAD           (1u << 2) /* Deadwood / fallen log / mossy stump */
#define ND_FLORA_F_SHRUB          (1u << 3) /* Shrub / bracken fern / sub-canopy bush */
#define ND_FLORA_F_GEOBREAK       (1u << 4) /* Ground-breaker hummock / scree / berm */
#define ND_FLORA_F_MEADOW_CLUMP   (1u << 5) /* Living meadow grass / reed / wildflower clump */
#define ND_FLORA_F_SAPLING        (1u << 6) /* Pole sapling woody regeneration */
#define ND_FLORA_F_FLIP_X         (1u << 7) /* Deterministic horizontal mirror bit */

/* 32-byte cache-aligned canonical flora placement record (2 per 64B cache line) */
typedef struct {
	float    wx, wy, wz;      /* 12B: authoritative world position (surface-snapped) */
	float    scale;           /*  4B: canonical height in world units (wu) */
	float    yaw_rad;         /*  4B: deterministic yaw [0, 2pi) */
	uint16_t species_id;      /*  2B: s_nd_plant_specs [0..ND_PLANT_MAX-1] or prop sub-ID */
	uint8_t  variant;         /*  1B: deterministic variant 0..3 */
	uint8_t  tier;            /*  1B: nd_flora_tier_t */
	uint8_t  stage;           /*  1B: 0=small, 1=big */
	uint8_t  biome_id;        /*  1B: canonical biome 0..18 */
	uint16_t flags;           /*  2B: ND_FLORA_F_* */
	uint32_t seed_hash;       /*  4B: deterministic tint/phase/wind hash */
} nd_flora_inst_t;
_Static_assert(sizeof(nd_flora_inst_t) == 32, "nd_flora_inst_t must be 32 bytes");

/* Server room override descriptor: masks/replaces procedural flora inside a room's bounds */
#define ND_FLORA_MAX_ROOM_OVERRIDES     64u
#define ND_FLORA_MAX_OVERRIDE_INSTANCES 16u

typedef struct {
	int32_t         room_x;        /* Authoritative server room X coordinate */
	int32_t         room_y;        /* Authoritative server room Y coordinate */
	float           wx0, wy0;      /* World-space inclusive min bounds */
	float           wx1, wy1;      /* World-space exclusive max bounds */
	uint8_t         suppress_proc; /* 1 = suppress procedural flora inside [wx0,wx1)x[wy0,wy1) */
	uint8_t         inst_count;    /* Replacement instances (0..ND_FLORA_MAX_OVERRIDE_INSTANCES) */
	uint16_t        pad;
	nd_flora_inst_t insts[ND_FLORA_MAX_OVERRIDE_INSTANCES];
} nd_room_override_t;

/* Unified spatial chunk cache constants (4x4 cells per cached chunk, 2 MB flat ring slab) */
#define ND_FLORA_CHUNK_CELLS     4
#define ND_FLORA_MAX_CELL_INSTS  2u
#define ND_FLORA_MAX_CHUNK_INSTS 32u
#define ND_FLORA_CACHE_SETS      512u
#define ND_FLORA_CACHE_WAYS      4u
#define ND_FLORA_CACHE_SLOTS     (ND_FLORA_CACHE_SETS * ND_FLORA_CACHE_WAYS)
#define ND_FLORA_SLAB_CAP        65536u

typedef struct {
	int32_t  ck_x;
	int32_t  ck_y;
	uint16_t world_id;
	uint8_t  tier;
	uint8_t  planet_bits;
	uint32_t planet_epoch;
	uint32_t slab_off;
	uint64_t slab_seq;
	uint32_t last_touch;
	uint16_t count;
	uint8_t  valid;
	uint8_t  pad;
} nd_flora_cache_slot_t;

typedef struct {
	nd_flora_cache_slot_t slots[ND_FLORA_CACHE_SLOTS];
	nd_flora_inst_t       slab[ND_FLORA_SLAB_CAP];
	uint64_t              slab_cursor;
	uint32_t              lru_tick;
	uint32_t              hits;
	uint32_t              misses;
} nd_flora_cache_t;

static inline int32_t nd_flora_tier_cell_wu(nd_flora_tier_t tier)
{
	switch (tier) {
	case ND_FLORA_TIER_FAR_CANOPY: return 320;
	case ND_FLORA_TIER_MID_CANOPY: return 128;
	case ND_FLORA_TIER_UNDERSTORY: return  64;
	case ND_FLORA_TIER_MEADOW:     return  32;
	default:                       return 320;
	}
}

/* Single canonical canopy species selector (biome + elevation + moisture + slope + hash).
 * Returns [0..ND_PLANT_MAX-1] or ND_FLORA_SPECIES_NONE (0xFFFF) for treeless biomes. */
uint16_t nd_flora_pick_species(uint8_t biome, float elev_above_water,
                               float moisture, float slope, uint32_t hash);

/* Dyadic world-space survivor descent for far-horizon rings:
 * maps coarse cell (sx, sy) at dyadic_level L (0..7) to the unique base FAR_CANOPY
 * leaf cell (out_cx, out_cy) so every outer-ring tree is bit-identical to L=0. */
void nd_flora_far_survivor_cell(int32_t sx, int32_t sy, uint8_t dyadic_level,
                                int32_t *out_cx, int32_t *out_cy);

/* Pure stateless single-cell evaluator (main-thread and worker-thread identical).
 * Returns number of instances written to out[0..out_cap-1]. */
uint32_t nd_flora_eval_cell(uint16_t world_id, nd_flora_tier_t tier,
                            int32_t cx, int32_t cy,
                            const nd_room_override_t *overrides, uint32_t override_count,
                            nd_flora_inst_t *out, uint32_t out_cap);

/* Pure stateless rectangular cell-block evaluator (used by ND_JOB_FLORA_CHUNK & cache fill). */
uint32_t nd_flora_eval_rect(uint16_t world_id, nd_flora_tier_t tier,
                            int32_t cx0, int32_t cy0,
                            int32_t cells_x, int32_t cells_y,
                            const nd_room_override_t *overrides, uint32_t override_count,
                            nd_flora_inst_t *out, uint32_t out_cap);

/* Cache lifecycle */
void nd_flora_cache_init(nd_flora_cache_t *cache);
void nd_flora_cache_reset(nd_flora_cache_t *cache);

/* Fetch a cached 4x4 procedural chunk (populates on miss; returns pointer into cache->slab).
 * If max_builds_rem != NULL and *max_builds_rem == 0 on a miss, returns NULL without building. */
const nd_flora_inst_t *nd_flora_cache_get_chunk(nd_flora_cache_t *cache,
                                                uint16_t world_id, nd_flora_tier_t tier,
                                                int32_t ck_x, int32_t ck_y,
                                                uint32_t *out_count,
                                                uint32_t *max_builds_rem);

/* Query a world-space AABB [min_wx, max_wx] x [min_wy, max_wy] for one tier,
 * reading through the unified spatial cache and applying server room overrides. */
uint32_t nd_flora_query_region(nd_flora_cache_t *cache,
                               uint16_t world_id, nd_flora_tier_t tier,
                               float min_wx, float min_wy, float max_wx, float max_wy,
                               const nd_room_override_t *overrides, uint32_t override_count,
                               nd_flora_inst_t *out, uint32_t out_cap);

/* Query active tiers for a camera distance (enforces strict Far ⊂ Mid ⊂ Near subset invariance).
 * Returns bitmask of tiers active at cam_dist (bit t = 1u << t). */
uint32_t nd_flora_active_tiers_mask(float cam_dist, float detail_scale);

/* Multi-tier view query: gathers all active tiers for cam_dist inside [min_wx..max_wx] x [min_wy..max_wy]. */
uint32_t nd_flora_query_view(nd_flora_cache_t *cache,
                             uint16_t world_id,
                             float cam_dist, float detail_scale,
                             float min_wx, float min_wy, float max_wx, float max_wy,
                             const nd_room_override_t *overrides, uint32_t override_count,
                             nd_flora_inst_t *out, uint32_t out_cap);

/* Build a suppression-only room override covering world bounds [wx0, wx1) x [wy0, wy1). */
void nd_flora_room_override_mask(int32_t room_x, int32_t room_y,
                                 float wx0, float wy0, float wx1, float wy1,
                                 nd_room_override_t *out);

/* Build a server room override populated from canonical ndw_tile_objects(). */
void nd_flora_room_override_from_tile(uint16_t world_id,
                                      const ndw_tile_t *tile,
                                      const int16_t pos[4],
                                      nd_room_override_t *out);

/* =========================================================================
 * Canonical CPU Grass Chunk Builder (Layer 1 -> Layer 3 VBO wire format)
 * ========================================================================= */

#define ND_GRASS_MAX_TUFTS_PER_CHUNK (68u * 68u)

/* 40-byte compact per-instance grass tuft descriptor (zero-copy GL VBO wire layout) */
typedef struct {
	float   tuft0[4];      /* loc 2: uv.x, uv.y, wz, rYaw */
	float   tuft1[4];      /* loc 3: tuftW_base, tuftH_base, staticEnv, rHue */
	uint8_t sub_rgba[4];   /* loc 4 (GL_UNSIGNED_BYTE norm): substrate.rgb, 255 */
	uint8_t nterr_rgba[4]; /* loc 5 (GL_UNSIGNED_BYTE norm): nTerr.xyz * 0.5 + 0.5, 255 */
} nd_grass_tuft_t;
_Static_assert(sizeof(nd_grass_tuft_t) == 40, "nd_grass_tuft_t must be 40 bytes");

typedef struct {
	uint16_t               world;
	uint8_t                level;
	uint8_t                pad0;
	uint32_t               rev;
	int32_t                ox, oy;
	int32_t                span_w, span_h;
	int32_t                grid_n;
	float                  sea_level;
	uint32_t               tuft_count;
	const nd_grass_tuft_t *tufts;
} nd_grass_chunk_data_t;

/* Pure stateless CPU grass tuft builder for a terrain chunk (zero GL).
 * Applies shore, slope, biome, ecological cover (nd_cover_eval), trail clearing,
 * and optional server room-override clearing masks. Returns tuft count written. */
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
                                    uint32_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* ND_FLORA_WORLD_H */
