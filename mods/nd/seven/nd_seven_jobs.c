/*
 * nd_seven_jobs.c — Pure-C stateless compute job dispatcher for NeverDark Seven.
 *
 * Compiled into both nd.so/nd.wasm (native pthread pool + cooperative fallback)
 * and htdocs/nd_worker.wasm (browser Web Worker compute pool).
 */

#include "nd_seven_jobs.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef void (*nd_atlas_down_fn_t)(const uint8_t *src, int w, int h, uint8_t *dst);

static void build_atlas2d_mips_inplace(uint8_t *base, int w, int h, int mip_levels,
                                       nd_atlas_down_fn_t down_fn)
{
	int cw = w, ch = h;
	uint8_t *src = base;
	for (int m = 1; m < mip_levels; m++) {
		uint8_t *dst = src + (size_t)cw * (size_t)ch * 4u;
		down_fn(src, cw, ch, dst);
		src = dst;
		cw = (cw > 1) ? (cw >> 1) : 1;
		ch = (ch > 1) ? (ch >> 1) : 1;
	}
}

static int32_t exec_atlas2d_pair(void *out_buf, uint32_t out_cap,
                                 int w, int h, int mip_levels,
                                 void (*bake_alb)(uint8_t *),
                                 void (*bake_nrm)(const uint8_t *, uint8_t *),
                                 nd_atlas_down_fn_t down_alb,
                                 nd_atlas_down_fn_t down_nrm)
{
	size_t chain = nd_job_atlas2d_mip_chain_bytes(w, h, mip_levels);
	size_t total = chain * 2u;
	if (!out_buf || out_cap < total)
		return -1;
	uint8_t *alb = (uint8_t *)out_buf;
	uint8_t *nrm = alb + chain;
	bake_alb(alb);
	bake_nrm(alb, nrm);
	build_atlas2d_mips_inplace(alb, w, h, mip_levels, down_alb);
	build_atlas2d_mips_inplace(nrm, w, h, mip_levels, down_nrm);
	return (int32_t)total;
}

static int32_t exec_mob_atlas_tile(const void *in_buf, uint32_t in_len,
                                   void *out_buf, uint32_t out_cap)
{
	if (!in_buf || in_len < sizeof(nd_job_mob_tile_in_t))
		return -1;
	nd_job_mob_tile_in_t in;
	memcpy(&in, in_buf, sizeof(in));
	if (in.tile >= 16u)
		return -1;
	size_t total = (size_t)MOB_ATLAS_TILE_MIP_BYTES * 2u;
	if (!out_buf || out_cap < total)
		return -1;
	uint8_t *alb = (uint8_t *)out_buf;
	uint8_t *nrm = alb + MOB_ATLAS_TILE_MIP_BYTES;
	mob_atlas_generate_tile_mips(in.tile, alb, nrm);
	return (int32_t)total;
}

static int32_t exec_noise2d_lut(void *out_buf, uint32_t out_cap)
{
	const int dim = (int)ND_JOB_NOISE2D_DIM;
	const int mips = (int)ND_JOB_NOISE2D_MIPS;
	size_t total = nd_job_atlas2d_mip_chain_bytes(dim, dim, mips);
	if (!out_buf || out_cap < total)
		return -1;
	uint8_t *base = (uint8_t *)out_buf;
	nd_comp_bake_noise2d_lut(base, (uint32_t)dim, 32u);
	int cw = dim, ch = dim;
	uint8_t *src = base;
	for (int m = 1; m < mips; m++) {
		uint8_t *dst = src + (size_t)cw * (size_t)ch * 4u;
		nd_comp_downsample_rgba8_box(src, cw, ch, dst);
		src = dst;
		cw >>= 1;
		ch >>= 1;
	}
	return (int32_t)total;
}

static int32_t exec_noise3d_lut(void *out_buf, uint32_t out_cap)
{
	const uint32_t dim = ND_JOB_NOISE3D_DIM;
	size_t total = (size_t)dim * (size_t)dim * (size_t)dim * 4u;
	if (!out_buf || out_cap < total)
		return -1;
	nd_comp_bake_noise3d_lut((uint8_t *)out_buf, dim, 8u);
	return (int32_t)total;
}

static int32_t exec_cloud_shape3d_lut(void *out_buf, uint32_t out_cap)
{
	const uint32_t dim = ND_JOB_CLOUD_SHAPE3D_DIM;
	const uint32_t mips = ND_JOB_CLOUD_SHAPE3D_MIPS;
	size_t total = nd_job_tex3d_mip_chain_bytes(dim, mips);
	if (!out_buf || out_cap < total)
		return -1;
	uint8_t *base = (uint8_t *)out_buf;
	nd_comp_bake_cloud_shape3d_lut(base, dim);
	uint32_t cd = dim;
	uint8_t *src = base;
	for (uint32_t m = 1u; m < mips; m++) {
		uint8_t *dst = src + (size_t)cd * (size_t)cd * (size_t)cd * 4u;
		nd_comp_downsample_rgba8_3d(src, cd, dst);
		src = dst;
		cd >>= 1u;
	}
	return (int32_t)total;
}

static int32_t exec_mesh3d_batch(const void *in_buf, uint32_t in_len,
                                 void *out_buf, uint32_t out_cap)
{
	if (!in_buf || in_len < sizeof(nd_job_mesh3d_batch_in_t) || !out_buf)
		return -1;
	nd_job_mesh3d_batch_in_t in;
	memcpy(&in, in_buf, sizeof(in));
	if (in.count == 0u || in.count > ND_JOB_MESH3D_BATCH_MAX_SLICE || in.first_mid == 0u ||
	    in.first_mid + in.count > (uint32_t)ND_SEVEN_MESH3D_TOTAL)
		return -1;

	const uint32_t vert_cap = 262144u;
	const uint32_t idx_cap  = 1048576u;
	nd_mesh3d_vert_t *tmp_verts = (nd_mesh3d_vert_t *)malloc((size_t)vert_cap * sizeof(nd_mesh3d_vert_t));
	uint32_t *tmp_idx = (uint32_t *)malloc((size_t)idx_cap * sizeof(uint32_t));
	if (!tmp_verts || !tmp_idx) {
		free(tmp_verts);
		free(tmp_idx);
		return -2;
	}

	nd_mesh3d_slice_t slices[ND_JOB_MESH3D_BATCH_MAX_SLICE];
	uint8_t opaque[ND_JOB_MESH3D_BATCH_MAX_SLICE];
	memset(slices, 0, sizeof(slices));
	memset(opaque, 0, sizeof(opaque));

	nd_mesh3d_builder_t b;
	b.verts      = tmp_verts;
	b.vert_count = 0u;
	b.vert_cap   = vert_cap;
	b.indices    = tmp_idx;
	b.idx_count  = 0u;
	b.idx_cap    = idx_cap;

	for (uint32_t i = 0u; i < in.count; i++) {
		uint16_t mid = (uint16_t)(in.first_mid + i);
		nd_comp_mesh3d_build_template(&b, mid, &slices[i]);
		opaque[i] = nd_comp_mesh3d_slice_is_opaque(b.verts, b.vert_count, &slices[i]);
	}

	uint32_t op_pad = (in.count + 3u) & ~3u;
	size_t slices_bytes = (size_t)in.count * sizeof(nd_mesh3d_slice_t);
	size_t verts_bytes  = (size_t)b.vert_count * sizeof(nd_mesh3d_vert_t);
	size_t idx_bytes    = (size_t)b.idx_count * sizeof(uint32_t);
	size_t total = sizeof(nd_job_mesh3d_batch_out_hdr_t) + slices_bytes + (size_t)op_pad + verts_bytes + idx_bytes;

	if (total > out_cap) {
		free(tmp_verts);
		free(tmp_idx);
		return -3;
	}

	nd_job_mesh3d_batch_out_hdr_t hdr;
	hdr.first_mid  = in.first_mid;
	hdr.count      = in.count;
	hdr.vert_count = b.vert_count;
	hdr.idx_count  = b.idx_count;

	uint8_t *p = (uint8_t *)out_buf;
	memcpy(p, &hdr, sizeof(hdr));        p += sizeof(hdr);
	memcpy(p, slices, slices_bytes);     p += slices_bytes;
	memset(p, 0, op_pad);
	memcpy(p, opaque, in.count);         p += op_pad;
	if (verts_bytes > 0u) {
		memcpy(p, b.verts, verts_bytes); p += verts_bytes;
	}
	if (idx_bytes > 0u) {
		memcpy(p, b.indices, idx_bytes); p += idx_bytes;
	}

	free(tmp_verts);
	free(tmp_idx);
	return (int32_t)total;
}

static int32_t exec_flora_chunk(const void *in_buf, uint32_t in_len,
                                void *out_buf, uint32_t out_cap)
{
	if (!in_buf || in_len < sizeof(nd_job_flora_chunk_in_t) ||
	    !out_buf || out_cap < sizeof(nd_job_flora_chunk_out_hdr_t))
		return -1;

	nd_job_flora_chunk_in_t in;
	memcpy(&in, in_buf, sizeof(in));
	if (in.tier >= (uint8_t)ND_FLORA_TIER_COUNT || in.cw <= 0 || in.ch <= 0)
		return -1;

	if (in.room_w >= 16 && in.room_h >= 16 && in.room_d >= 8)
		nd_field_set_room_dims(in.room_w, in.room_h, in.room_d);
	if (in.planet_bits >= 12 && in.planet_bits <= 23)
		nd_field_set_planet_bits(in.planet_bits);

	size_t cap_insts = ((size_t)out_cap - sizeof(nd_job_flora_chunk_out_hdr_t)) /
	                   sizeof(nd_flora_inst_t);
	uint32_t max_out = (in.max_out < (uint32_t)cap_insts) ? in.max_out : (uint32_t)cap_insts;

	nd_flora_inst_t *dst = (nd_flora_inst_t *)((uint8_t *)out_buf + sizeof(nd_job_flora_chunk_out_hdr_t));
	uint32_t n = nd_flora_eval_rect(in.world_id, (nd_flora_tier_t)in.tier,
	                                in.cx, in.cy, in.cw, in.ch,
	                                NULL, 0u, dst, max_out);

	nd_job_flora_chunk_out_hdr_t hdr;
	hdr.count = n;
	hdr.pad   = 0u;
	memcpy(out_buf, &hdr, sizeof(hdr));
	return (int32_t)(sizeof(hdr) + (size_t)n * sizeof(nd_flora_inst_t));
}

static int32_t exec_horizon_ring(const void *in_buf, uint32_t in_len,
                                 void *out_buf, uint32_t out_cap)
{
	if (!in_buf || in_len < sizeof(nd_job_horizon_in_hdr_t) ||
	    !out_buf || out_cap < sizeof(nd_job_horizon_out_t))
		return -1;

	nd_job_horizon_in_hdr_t hdr;
	memcpy(&hdr, in_buf, sizeof(hdr));
	size_t need_in = sizeof(hdr)
	               + (hdr.has_prev_ring ? sizeof(nd_seven_horizon_ring_t) : 0u)
	               + (hdr.has_far_seed  ? sizeof(nd_seven_horizon_ring_t) : 0u);
	if (in_len < need_in)
		return -1;

	if (hdr.room_w >= 16 && hdr.room_h >= 16 && hdr.room_d >= 8)
		nd_field_set_room_dims(hdr.room_w, hdr.room_h, hdr.room_d);
	if (hdr.planet_bits >= 12 && hdr.planet_bits <= 23)
		nd_field_set_planet_bits(hdr.planet_bits);

	nd_job_horizon_out_t *out = (nd_job_horizon_out_t *)out_buf;
	const uint8_t *tail = (const uint8_t *)in_buf + sizeof(hdr);
	if (hdr.has_prev_ring) {
		memcpy(&out->ring, tail, sizeof(nd_seven_horizon_ring_t));
		tail += sizeof(nd_seven_horizon_ring_t);
		out->ring.planet_epoch = nd_field_get_planet_epoch();
	} else {
		memset(&out->ring, 0, sizeof(out->ring));
	}

	nd_seven_horizon_ring_t *far_copy = NULL;
	if (hdr.has_far_seed) {
		far_copy = (nd_seven_horizon_ring_t *)malloc(sizeof(nd_seven_horizon_ring_t));
		if (!far_copy)
			return -2;
		memcpy(far_copy, tail, sizeof(nd_seven_horizon_ring_t));
	}

	if (hdr.need_height || !out->ring.height_valid) {
		nd_comp_horizon_sample_field(&out->ring, hdr.world_id, hdr.sea_level,
		                             hdr.cx, hdr.cy, hdr.half_wu);
		nd_comp_horizon_compute_sky_vis(&out->ring);
	}
	nd_comp_horizon_sweep_sun(&out->ring, hdr.sun_local, far_copy);
	nd_comp_horizon_pack_rgba(&out->ring, hdr.sun_local, out->rgba);
	free(far_copy);
	return (int32_t)sizeof(nd_job_horizon_out_t);
}

static int32_t exec_terrain_chunk(const void *in_buf, uint32_t in_len,
                                  void *out_buf, uint32_t out_cap)
{
	if (!in_buf || in_len < sizeof(nd_job_chunk_in_t) || !out_buf)
		return -1;
	nd_job_chunk_in_t in;
	memcpy(&in, in_buf, sizeof(in));
	if (in.grid_dim == 0u || in.grid_dim > 63u)
		return -1;
	size_t total = nd_job_chunk_out_bytes(in.grid_dim);
	if (out_cap < total)
		return -1;

	if (in.room_w >= 16 && in.room_h >= 16 && in.room_d >= 8)
		nd_field_set_room_dims(in.room_w, in.room_h, in.room_d);
	if (in.planet_bits >= 12 && in.planet_bits <= 23)
		nd_field_set_planet_bits(in.planet_bits);

	uint32_t gdim = in.grid_dim;
	uint32_t vdim = gdim + 1u;
	uint32_t vcnt = vdim * vdim;

	nd_job_chunk_out_hdr_t *hdr = (nd_job_chunk_out_hdr_t *)out_buf;
	int32_t *values = (int32_t *)((uint8_t *)out_buf + sizeof(nd_job_chunk_out_hdr_t));
	uint32_t *rgba = (uint32_t *)((uint8_t *)values + (size_t)vcnt * sizeof(int32_t));
	ar_sample_t *samples = (ar_sample_t *)((uint8_t *)rgba + (size_t)vcnt * sizeof(uint32_t));

	int16_t base_wl = nd_field_water_level(in.world);
	int32_t min_val = INT32_MAX;
	int32_t max_val = INT32_MIN;
	uint32_t flags = 0u;
	nd_field_sample_t row_fs[64];

	float step_wu = (float)in.w / (float)gdim;
	size_t idx = 0u;
	for (uint32_t r = 0u; r <= gdim; r++) {
		int32_t wy = in.oy + (int32_t)(((int64_t)r * (int64_t)in.h) / (int64_t)gdim);
		nd_field_sample_row_f(in.world, step_wu, wy, in.ox, in.w, vdim, row_fs);
		for (uint32_t c = 0u; c <= gdim; c++) {
			int32_t wx = in.ox + (int32_t)(((int64_t)c * (int64_t)in.w) / (int64_t)gdim);
			ar_sample_t *s = &samples[idx];
			nd_comp_pack_field_sample(in.world, in.level, wx, wy, base_wl, &row_fs[c], s);
			if (s->val < min_val) min_val = s->val;
			if (s->val > max_val) max_val = s->val;
			flags |= (s->flags & AR_NODE_USER_FLAGS_MASK);
			values[idx] = s->val;
			rgba[idx] = s->rgba ? s->rgba : in.default_rgba;
			idx++;
		}
	}

	hdr->min_val    = min_val;
	hdr->max_val    = max_val;
	hdr->flags      = flags;
	hdr->vert_count = vcnt;
	return (int32_t)total;
}

int32_t nd_seven_job_exec(uint32_t kind, const void *in_buf, uint32_t in_len,
                          void *out_buf, uint32_t out_cap)
{
	switch (kind) {
	case ND_JOB_MOB_ATLAS_TILE:
		return exec_mob_atlas_tile(in_buf, in_len, out_buf, out_cap);
	case ND_JOB_TERR_ATLAS:
		return exec_atlas2d_pair(out_buf, out_cap,
		                         ND_TERR_ATLAS_SIZE, ND_TERR_ATLAS_SIZE, ND_TERR_MIP_LEVELS,
		                         nd_terr_atlas_bake_level0, nd_terr_atlas_bake_normals_level0,
		                         nd_bark_atlas_downsample, nd_bark_atlas_downsample_normals);
	case ND_JOB_BARK_ATLAS:
		return exec_atlas2d_pair(out_buf, out_cap,
		                         ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS,
		                         nd_bark_atlas_bake_level0, nd_bark_atlas_bake_normals_level0,
		                         nd_bark_atlas_downsample, nd_bark_atlas_downsample_normals);
	case ND_JOB_GRASS_ATLAS:
		return exec_atlas2d_pair(out_buf, out_cap,
		                         ND_GRASS_ATLAS_W, ND_GRASS_ATLAS_H, ND_GRASS_MIP_LEVELS,
		                         nd_grass_atlas_bake_level0, nd_grass_atlas_bake_normals_level0,
		                         nd_grass_atlas_downsample, nd_foliage_atlas_downsample_normals);
	case ND_JOB_FOLIAGE_ATLAS:
		return exec_atlas2d_pair(out_buf, out_cap,
		                         ND_FOL_ATLAS_SIZE, ND_FOL_ATLAS_SIZE, ND_FOL_MIP_LEVELS,
		                         nd_foliage_atlas_bake_level0, nd_foliage_atlas_bake_normals_level0,
		                         nd_foliage_atlas_downsample, nd_foliage_atlas_downsample_normals);
	case ND_JOB_NOISE2D_LUT:
		return exec_noise2d_lut(out_buf, out_cap);
	case ND_JOB_NOISE3D_LUT:
		return exec_noise3d_lut(out_buf, out_cap);
	case ND_JOB_CLOUD_SHAPE3D_LUT:
		return exec_cloud_shape3d_lut(out_buf, out_cap);
	case ND_JOB_MESH3D_BATCH:
		return exec_mesh3d_batch(in_buf, in_len, out_buf, out_cap);
	case ND_JOB_HORIZON_RING:
		return exec_horizon_ring(in_buf, in_len, out_buf, out_cap);
	case ND_JOB_TERRAIN_CHUNK:
		return exec_terrain_chunk(in_buf, in_len, out_buf, out_cap);
	case ND_JOB_FLORA_CHUNK:
		return exec_flora_chunk(in_buf, in_len, out_buf, out_cap);
	default:
		return -1;
	}
}
