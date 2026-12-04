/*
 * nd_seven_jobs.h — Binary job descriptors and dispatcher for NeverDark Seven
 * off-thread compute jobs (executed natively on pthread pool or in browser on
 * htdocs/nd_worker.wasm Web Worker pool via libstele stl_job).
 */

#ifndef ND_SEVEN_JOBS_H
#define ND_SEVEN_JOBS_H

#include <stdint.h>
#include <stddef.h>
#include "nd_seven_compute.h"
#include "nd_flora_world.h"
#include <nd/mob_atlas.h>
#include <nd/plant_foliage_atlas.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Cache-busted Web Worker WASM URL so browsers never execute stale plant/terrain compute code. */
#define ND_WORKER_WASM_URL "/nd_worker.wasm?v=imp1"

typedef enum {
	ND_JOB_MOB_ATLAS_TILE    = 1u,
	ND_JOB_TERR_ATLAS        = 2u,
	ND_JOB_BARK_ATLAS        = 3u,
	ND_JOB_GRASS_ATLAS       = 4u,
	ND_JOB_FOLIAGE_ATLAS     = 5u,
	ND_JOB_NOISE2D_LUT       = 6u,
	ND_JOB_NOISE3D_LUT       = 7u,
	ND_JOB_CLOUD_SHAPE3D_LUT = 8u,
	ND_JOB_MESH3D_BATCH      = 9u,
	ND_JOB_HORIZON_RING      = 10u,
	ND_JOB_TERRAIN_CHUNK     = 11u,
	ND_JOB_FLORA_CHUNK       = 12u
} nd_seven_job_kind_t;

#define ND_JOB_MESH3D_BATCH_COUNT     8u
#define ND_JOB_MESH3D_BATCH_MAX_SLICE \
	(((uint32_t)ND_SEVEN_MESH3D_TOTAL - 1u + ND_JOB_MESH3D_BATCH_COUNT - 1u) / ND_JOB_MESH3D_BATCH_COUNT)
#define ND_JOB_MESH3D_BATCH_OUT_CAP   (16u * 1024u * 1024u)

#define ND_JOB_NOISE2D_DIM          256u
#define ND_JOB_NOISE2D_MIPS         9u
#define ND_JOB_NOISE3D_DIM          64u
#define ND_JOB_CLOUD_SHAPE3D_DIM    64u
#define ND_JOB_CLOUD_SHAPE3D_MIPS   7u

static inline size_t nd_job_atlas2d_mip_chain_bytes(int w, int h, int mip_levels)
{
	size_t total = 0;
	int cw = w, ch = h;
	for (int m = 0; m < mip_levels; m++) {
		total += (size_t)cw * (size_t)ch * 4u;
		cw = (cw > 1) ? (cw >> 1) : 1;
		ch = (ch > 1) ? (ch >> 1) : 1;
	}
	return total;
}

static inline size_t nd_job_tex3d_mip_chain_bytes(uint32_t dim, uint32_t mip_levels)
{
	size_t total = 0;
	uint32_t d = dim;
	for (uint32_t m = 0; m < mip_levels; m++) {
		total += (size_t)d * (size_t)d * (size_t)d * 4u;
		d = (d > 1u) ? (d >> 1u) : 1u;
	}
	return total;
}

typedef struct {
	uint32_t tile; /* 0..15 */
} nd_job_mob_tile_in_t;

typedef struct {
	uint32_t first_mid; /* 1..ND_SEVEN_MESH3D_TOTAL-1 */
	uint32_t count;     /* number of consecutive mesh IDs */
} nd_job_mesh3d_batch_in_t;

typedef struct {
	uint32_t first_mid;
	uint32_t count;
	uint32_t vert_count;
	uint32_t idx_count;
} nd_job_mesh3d_batch_out_hdr_t;

typedef struct {
	uint16_t world_id;
	uint8_t  tier;        /* nd_flora_tier_t */
	uint8_t  planet_bits;
	int32_t  room_w;
	int32_t  room_h;
	int32_t  room_d;
	int32_t  cx;
	int32_t  cy;
	int32_t  cw;
	int32_t  ch;
	uint32_t max_out;
} nd_job_flora_chunk_in_t;

typedef struct {
	uint32_t count;
	uint32_t pad;
} nd_job_flora_chunk_out_hdr_t;

static inline size_t nd_job_flora_chunk_out_bytes(uint32_t max_out)
{
	return sizeof(nd_job_flora_chunk_out_hdr_t) +
	       (size_t)max_out * sizeof(nd_flora_inst_t);
}

typedef struct {
	uint16_t world_id;
	uint8_t  planet_bits;
	uint8_t  ring_idx;
	uint8_t  need_height;
	uint8_t  has_prev_ring;
	uint8_t  has_far_seed;
	uint8_t  pad;
	int32_t  room_w;
	int32_t  room_h;
	int32_t  room_d;
	float    sea_level;
	float    cx;
	float    cy;
	float    half_wu;
	float    sun_local[3];
} nd_job_horizon_in_hdr_t;

typedef struct {
	nd_seven_horizon_ring_t ring;
	float rgba[ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RES * 4];
} nd_job_horizon_out_t;

typedef struct {
	uint16_t world;
	uint8_t  level;
	uint8_t  planet_bits;
	int32_t  room_w;
	int32_t  room_h;
	int32_t  room_d;
	int32_t  ox;
	int32_t  oy;
	int32_t  w;
	int32_t  h;
	uint32_t grid_dim;
	uint32_t default_rgba;
} nd_job_chunk_in_t;

typedef struct {
	int32_t  min_val;
	int32_t  max_val;
	uint32_t flags;
	uint32_t vert_count;
} nd_job_chunk_out_hdr_t;

static inline size_t nd_job_chunk_out_bytes(uint32_t grid_dim)
{
	size_t vcnt = (size_t)(grid_dim + 1u) * (size_t)(grid_dim + 1u);
	return sizeof(nd_job_chunk_out_hdr_t)
	     + vcnt * (sizeof(int32_t) + sizeof(uint32_t) + sizeof(ar_sample_t));
}

/* Compute helper: divide 1..ND_SEVEN_MESH3D_TOTAL-1 into ND_JOB_MESH3D_BATCH_COUNT ranges. */
static inline void nd_job_mesh3d_batch_range(uint32_t batch_idx,
                                             uint32_t *out_first_mid,
                                             uint32_t *out_count)
{
	uint32_t total = (uint32_t)ND_SEVEN_MESH3D_TOTAL - 1u;
	uint32_t start = 1u + (batch_idx * total) / ND_JOB_MESH3D_BATCH_COUNT;
	uint32_t end   = 1u + ((batch_idx + 1u) * total) / ND_JOB_MESH3D_BATCH_COUNT;
	if (out_first_mid) *out_first_mid = start;
	if (out_count)     *out_count     = (end > start) ? (end - start) : 0u;
}

/* Pure stateless compute dispatcher matching stl_job_exec_fn signature. */
int32_t nd_seven_job_exec(uint32_t kind, const void *in_buf, uint32_t in_len,
                          void *out_buf, uint32_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* ND_SEVEN_JOBS_H */
