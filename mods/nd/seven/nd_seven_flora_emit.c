/*
 * nd_seven_flora_emit.c — Unified Canonical Flora Instancing, Far-Horizon Rings & Typed Scene Submission.
 */

#include "nd_seven_internal.h"

#define MID_MAX_DRAW 262144
#ifndef __wasm__
typedef struct {
	float x, y, z, w, h;
} mid_flora_telem_t;
static mid_flora_telem_t s_mid_telem[MID_MAX_DRAW];
#endif
static uint32_t s_last_mid_gpu_count = 0;

static inline int seven_add_faded_flora_mesh3d(nd_seven_scene_t *scene,
                                               const nd_scene_mesh3d_t *src,
                                               float fade_scale)
{
	float alpha = seven_eval_billboard_alpha(src->wx, src->wy, src->wz,
	                                         src->width, src->height) * fade_scale;
	uint32_t alpha_pack = seven_pack_white_alpha(alpha);
	if (alpha_pack == 0)
		return 0;
	nd_scene_mesh3d_t m = *src;
	m.tint_rgba = (src->tint_rgba & 0xFFFFFF00u) | (alpha_pack & 0xFFu);
	(void)nd_seven_scene_add_mesh3d(scene, &m);
#ifndef __wasm__
	if (s_last_mid_gpu_count < MID_MAX_DRAW) {
		s_mid_telem[s_last_mid_gpu_count].x = m.wx;
		s_mid_telem[s_last_mid_gpu_count].y = m.wy;
		s_mid_telem[s_last_mid_gpu_count].z = m.wz;
		s_mid_telem[s_last_mid_gpu_count].w = m.width;
		s_mid_telem[s_last_mid_gpu_count].h = m.height;
	}
#endif
	s_last_mid_gpu_count++;
	return 1;
}
/* --- Unified Canonical Flora Placement Engine Bridge (nd_flora_world) -----
 * Single unified spatial chunk cache (nd_flora_cache_t) feeding near/mid
 * billboards and far-horizon GPU-instanced trees from the exact same
 * deterministic world coordinates. */
static nd_flora_cache_t s_flora_world_cache;
static bool             s_flora_world_cache_init = false;
static uint32_t         s_flora_world_forget_seq = 0u;

static inline void seven_flora_cache_sync(void)
{
	uint32_t cur_seq = nd_seven_get_forget_seq();
	if (!s_flora_world_cache_init) {
		nd_flora_cache_init(&s_flora_world_cache);
		s_flora_world_cache_init = true;
		s_flora_world_forget_seq = cur_seq;
	} else if (cur_seq != s_flora_world_forget_seq) {
		nd_flora_cache_reset(&s_flora_world_cache);
		s_flora_world_forget_seq = cur_seq;
	}
}

static inline float seven_flora_aabb_min_dist2_2d(float px, float py,
                                                  float x0, float y0, float x1, float y1)
{
	float dx = (px < x0) ? (x0 - px) : ((px > x1) ? (px - x1) : 0.0f);
	float dy = (py < y0) ? (y0 - py) : ((py > y1) ? (py - y1) : 0.0f);
	return dx * dx + dy * dy;
}

/* Convert one canonical nd_flora_inst_t record into a typed 3D mesh entry.
 * Returns 1 if renderable, 0 if its mesh slice is not yet available. */
static int seven_flora_inst_to_mesh3d(const nd_flora_inst_t *inst, int16_t base_wl,
                                      nd_scene_mesh3d_t *out, float *out_cull_w)
{
	if (!inst || !out)
		return 0;

	bool flip = (inst->flags & ND_FLORA_F_FLIP_X) != 0u;
	uint32_t h = inst->seed_hash;
	unsigned bio = (unsigned)inst->biome_id;
	uint8_t bio_u8 = (bio <= 18u) ? (uint8_t)bio : 10u;
	uint8_t base_flags = (uint8_t)((flip ? ND_SCENE_M3D_FLIP_X : 0u) |
	                               (bio <= 18u ? ND_SCENE_M3D_HAS_BIOME : 0u));

	memset(out, 0, sizeof(*out));
	out->wx = inst->wx;
	out->wy = inst->wy;
	out->wz = inst->wz;
	out->biome_id = bio_u8;

	if (inst->flags & ND_FLORA_F_MEADOW_CLUMP) {
		int zone = (int)inst->species_id;
		if (zone < 1 || zone > 5)
			zone = ND_MEADOW_GRASS;
		uint16_t mid = nd_seven_meadow_mesh3d_id(zone, bio, h);
		if (mid == ND_MESH3D_NONE)
			return 0;
		nd_seven_sprite_rect_t sr;
		float aspect = 1.0f;
		if (meadow_lookup_rect(zone, bio, h >> 8u, &sr) && sr.h > 0)
			aspect = (float)sr.w / (float)sr.h;
		float bh = inst->scale;
		float bw = bh * aspect;
		if (bw < 4.0f) bw = 4.0f;
		out->width = bw;
		out->height = bh;
		out->tint_rgba = meadow_biome_tint(bio, zone, h >> 12u, 0u);
		out->mesh_id = mid;
		out->style = ND_BB_STYLE_GRASS;
		out->sway_kind = ND_SCENE_SWAY_HERB;
		out->flags = base_flags;
		if (out_cull_w) *out_cull_w = bw * 1.15f;
		return 1;
	}

	if (inst->flags & ND_FLORA_F_ROCK) {
		ndw_obj_t ro;
		memset(&ro, 0, sizeof(ro));
		ro.kind = inst->stage ? NDW_K_BOULDER : NDW_K_ROCK;
		ro.variant = inst->variant;
		ro.x = (uint8_t)(h & 0xFFu);
		ro.y = (uint8_t)((h >> 8u) & 0xFFu);
		uint16_t mid = nd_seven_stone_mesh3d_id(&ro);
		if (mid == ND_MESH3D_NONE)
			return 0;
		float bh = fmaxf(6.0f, fminf(120.0f, inst->scale));
		float bw = bh * 1.32f;
		const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice(mid);
		if (sl && sl->mesh_h_wu > 0.1f)
			bw = sl->mesh_w_wu * (bh / sl->mesh_h_wu);
		out->width = bw;
		out->height = bh;
		out->tint_rgba = 0xF2F0EC00u;
		out->mesh_id = mid;
		out->style = ND_BB_STYLE_MINERAL;
		out->sway_kind = ND_SCENE_SWAY_NONE;
		out->flags = (uint8_t)(base_flags |
		                       (inst->wz < (float)base_wl - 0.05f ? ND_SCENE_M3D_CAN_SUBMERGE : 0u));
		if (out_cull_w) *out_cull_w = bw;
		return 1;
	}

	if (inst->flags & (ND_FLORA_F_DEAD | ND_FLORA_F_GEOBREAK | ND_FLORA_F_SHRUB | ND_FLORA_F_SAPLING)) {
		uint16_t mid = ND_MESH3D_NONE;
		uint32_t rgb_tint = 0xEEF4EA00u;
		uint8_t style = ND_BB_STYLE_FLORA;
		uint8_t sway = ND_SCENE_SWAY_HERB;
		if (inst->flags & ND_FLORA_F_DEAD) {
			mid = nd_seven_understory_mesh3d_id(bio, h);
			rgb_tint = 0xEBEAE200u;
			style = ND_BB_STYLE_STANDARD;
			sway = ND_SCENE_SWAY_HERB;
		} else if (inst->flags & ND_FLORA_F_GEOBREAK) {
			mid = nd_seven_geobreak_mesh3d_id(bio, h);
			rgb_tint = 0xEEF2EA00u;
			style = ND_BB_STYLE_STANDARD;
			sway = ND_SCENE_SWAY_NONE;
		} else if (inst->flags & ND_FLORA_F_SHRUB) {
			mid = nd_seven_shrub_mesh3d_id(bio, h);
			rgb_tint = 0xEEF4EA00u;
			style = ND_BB_STYLE_FLORA;
			sway = ND_SCENE_SWAY_HERB;
		} else {
			mid = nd_seven_sapling_mesh3d_id(bio, h);
			rgb_tint = 0xF0F4EA00u;
			style = ND_BB_STYLE_FLORA;
			sway = ND_SCENE_SWAY_WOODY;
		}
		const nd_mesh3d_slice_t *sl = (mid != ND_MESH3D_NONE) ? nd_seven_mesh3d_slice(mid) : NULL;
		if (!sl || sl->mesh_h_wu <= 0.1f)
			return 0;
		float bh = fmaxf(6.0f, fminf(480.0f, inst->scale));
		float sc = bh / sl->mesh_h_wu;
		float bw = fmaxf(6.0f, fminf(480.0f, sl->mesh_w_wu * sc));
		out->width = bw;
		out->height = bh;
		out->tint_rgba = rgb_tint;
		out->mesh_id = mid;
		out->style = style;
		out->sway_kind = sway;
		out->flags = (uint8_t)(base_flags | ND_SCENE_M3D_UNDERSTORY |
		                       (bh >= 64.0f ? ND_SCENE_M3D_TALL_TREE : 0u));
		if (out_cull_w) *out_cull_w = bw;
		return 1;
	}

	/* Default: canonical plant species (canopy tree, tall herb, cactus) */
	if (inst->species_id >= (uint16_t)ND_PLANT_MAX)
		return 0;
	unsigned sp = (unsigned)inst->species_id;
	unsigned is_big = inst->stage ? 1u : 0u;
	unsigned var = (unsigned)(inst->variant & 3u);

	float mw = 64.0f, mh = 128.0f, may = 4.0f;
	nd_m3d_plant_metric_dims(sp, is_big, &mw, &mh, &may);
	float bh = fmaxf(8.0f, fminf(1980.0f, inst->scale));
	float sc = (mh > 1.0f) ? (bh / mh) : 1.0f;
	float bw = fmaxf(6.0f, fminf(1980.0f, mw * sc));
	float bay = fmaxf(0.0f, fminf(48.0f, may * sc));

	out->width = bw;
	out->height = bh;
	out->anchor_y = bay;
	out->tint_rgba = 0xFFFFFF00u;
	out->mesh_id = (uint16_t)(ND_MESH3D_PLANT_BASE + sp * 8u + is_big * 4u + var);
	out->style = ND_BB_STYLE_FLORA;
	out->sway_kind = ND_SCENE_SWAY_WOODY;
	out->flags = (uint8_t)(base_flags | ND_SCENE_M3D_CAST_SHADOW |
	                       (bh >= 90.0f ? ND_SCENE_M3D_TALL_TREE : 0u));
	if (out_cull_w) *out_cull_w = bw;
	return 1;
}

static void seven_emit_flora_detail_tier(seven_frame_ctx_t *ctx, nd_flora_tier_t tier,
                                         float emit_rad, float min_r2, float frustum_pad,
                                         uint32_t *builds_rem)
{
	const nd_client_state_t *st = ctx->st;
	nd_seven_scene_t *scene = ctx->scene;
	uint16_t world = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0u;
	int16_t base_wl = nd_field_water_level(world);

	int64_t lwx64 = 0, lwy64 = 0;
	nd_seven_world_pos(st, &lwx64, &lwy64);
	float lwx = (float)lwx64;
	float lwy = (float)lwy64;
	float rad2 = emit_rad * emit_rad;

	int32_t cell_wu = nd_flora_tier_cell_wu(tier);
	int32_t ck_wu = cell_wu * ND_FLORA_CHUNK_CELLS;
	int32_t ck_x0 = ndw_fdiv((int32_t)floorf(lwx - emit_rad), ck_wu);
	int32_t ck_x1 = ndw_fdiv((int32_t)floorf(lwx + emit_rad), ck_wu);
	int32_t ck_y0 = ndw_fdiv((int32_t)floorf(lwy - emit_rad), ck_wu);
	int32_t ck_y1 = ndw_fdiv((int32_t)floorf(lwy + emit_rad), ck_wu);

	for (int32_t cky = ck_y0; cky <= ck_y1 && scene->mesh3d_count < scene->mesh3d_cap; cky++) {
		float y0 = (float)(cky * ck_wu);
		float y1 = y0 + (float)ck_wu;
		for (int32_t ckx = ck_x0; ckx <= ck_x1 && scene->mesh3d_count < scene->mesh3d_cap; ckx++) {
			float x0 = (float)(ckx * ck_wu);
			float x1 = x0 + (float)ck_wu;
			if (seven_flora_aabb_min_dist2_2d(lwx, lwy, x0, y0, x1, y1) > rad2)
				continue;
			int fstate = 2;
			if (s_frame_frustum_valid) {
				fstate = seven_test_frustum_xy_state(x0 - frustum_pad, y0 - frustum_pad,
				                                     x1 + frustum_pad, y1 + frustum_pad,
				                                     lwx, lwy, -256.0f, 512.0f);
				if (fstate == 0)
					continue;
			}

			uint32_t cnt = 0u;
			const nd_flora_inst_t *insts = nd_flora_cache_get_chunk(
				&s_flora_world_cache, world, tier, ckx, cky, &cnt, builds_rem);
			if (!insts || cnt == 0u)
				continue;

			for (uint32_t i = 0u; i < cnt && scene->mesh3d_count < scene->mesh3d_cap; i++) {
				const nd_flora_inst_t *inst = &insts[i];
				float dx = inst->wx - lwx;
				float dy = inst->wy - lwy;
				float d2 = dx * dx + dy * dy;
				if (d2 > rad2 || d2 < min_r2)
					continue;
				if (fstate == 1) {
					if (!seven_test_frustum_xy(inst->wx - frustum_pad, inst->wy - frustum_pad,
					                           inst->wx + frustum_pad, inst->wy + frustum_pad,
					                           lwx, lwy, inst->wz - 16.0f, inst->wz + inst->scale + 16.0f))
						continue;
				}
				nd_scene_mesh3d_t m;
				float cull_w = 0.0f;
				if (!seven_flora_inst_to_mesh3d(inst, base_wl, &m, &cull_w))
					continue;
				float alpha = seven_eval_billboard_alpha(m.wx, m.wy, m.wz, cull_w, m.height);
				uint32_t a_pack = seven_pack_white_alpha(alpha);
				if (a_pack == 0u)
					continue;
				m.tint_rgba = (m.tint_rgba & 0xFFFFFF00u) | (a_pack & 0xFFu);
				(void)nd_seven_scene_add_mesh3d(scene, &m);
			}
		}
	}
}

void seven_emit_flora_detail(seven_frame_ctx_t *ctx)
{
	if (!nd_boot_flora_cache_can_fill(nd_seven_mesh3d_is_ready()))
		return;
	seven_flora_cache_sync();

	bool cold = (!nd_seven_gl_curtain_lifted() || s_frame_dispatch_count <= 1u);
	uint32_t builds_rem = cold ? 256u : 24u;

	const nd_veg_stratum_t st_meadow = nd_veg_stratum_scaled(ND_VEG_STRATUM_MEADOW, s_frame_detail_scale);
	if (ctx->eff_cam_dist < st_meadow.max_cam_dist) {
		seven_emit_flora_detail_tier(ctx, ND_FLORA_TIER_MEADOW,
		                             st_meadow.emit_rad, 0.0f, 24.0f, &builds_rem);
	}

	const nd_veg_stratum_t st_under = nd_veg_stratum_scaled(ND_VEG_STRATUM_UNDERSTORY, s_frame_detail_scale);
	if (ctx->eff_cam_dist < st_under.max_cam_dist) {
		seven_emit_flora_detail_tier(ctx, ND_FLORA_TIER_UNDERSTORY,
		                             st_under.emit_rad, 24.0f * 24.0f, 48.0f, &builds_rem);
	}
}
#define SEVEN_FAR_HORIZON_MAX_INSTS 32768u

static nd_flora_inst_t s_far_horizon_insts[SEVEN_FAR_HORIZON_MAX_INSTS];
static uint32_t        s_far_horizon_count = 0u;
static bool            s_far_horizon_valid = false;
static uint16_t        s_far_horizon_world = 0u;
static uint32_t        s_far_horizon_forget_seq = 0u;
static uint32_t        s_far_horizon_planet_epoch = 0u;
static uint8_t         s_far_horizon_planet_bits = 0u;
static float           s_far_horizon_det_scale = 0.0f;
static float           s_far_horizon_ax = 0.0f;
static float           s_far_horizon_ay = 0.0f;
static float           s_far_horizon_fwd_x = 0.0f;
static float           s_far_horizon_fwd_y = -1.0f;

static void seven_update_far_horizon_trees(nd_seven_scene_t *scene, uint16_t world,
                                           float eff_cam_dist, float lwx, float lwy)
{
	const float det_scale = s_frame_detail_scale;
	const nd_veg_stratum_t ff_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, det_scale);
	if (eff_cam_dist >= ff_st.max_cam_dist || !nd_boot_flora_cache_can_fill(nd_seven_mesh3d_is_ready())) {
		s_far_horizon_count = 0u;
		s_far_horizon_valid = false;
		scene->impostors = NULL;
		scene->impostor_count = 0u;
		return;
	}

	float fx = lwx - s_cam_eye_x;
	float fy = lwy - s_cam_eye_y;
	float flen = sqrtf(fx * fx + fy * fy);
	bool use_cone = (flen > 16.0f);
	float fwd_x = use_cone ? (fx / flen) : 0.0f;
	float fwd_y = use_cone ? (fy / flen) : -1.0f;

	uint32_t cur_forget = nd_seven_get_forget_seq();
	uint32_t cur_epoch = nd_field_get_planet_epoch();
	uint8_t cur_pbits = nd_field_get_planet_bits();

	float mdx = s_cam_eye_x - s_far_horizon_ax;
	float mdy = s_cam_eye_y - s_far_horizon_ay;
	float yaw_dot = fwd_x * s_far_horizon_fwd_x + fwd_y * s_far_horizon_fwd_y;
	bool need_rebuild = !s_far_horizon_valid ||
	                    s_far_horizon_world != world ||
	                    s_far_horizon_forget_seq != cur_forget ||
	                    s_far_horizon_planet_epoch != cur_epoch ||
	                    s_far_horizon_planet_bits != cur_pbits ||
	                    fabsf(s_far_horizon_det_scale - det_scale) > 0.02f ||
	                    (mdx * mdx + mdy * mdy) > (640.0f * 640.0f) ||
	                    (use_cone && yaw_dot < 0.9659f); /* ~15 deg */

	if (need_rebuild) {
		seven_flora_cache_sync();
		uint32_t out_n = 0u;
		float r_in = fmaxf(0.0f, ff_st.mesh_to_imp_lo * 0.85f);
		float r_max = ff_st.fade_out_hi;
		const float ring_outer[6] = {
			14000.0f, 30000.0f, 64000.0f, 140000.0f, 300000.0f, r_max
		};
		/* cos(62 deg) gives a generous 124 deg forward cone around 60 deg FOV */
		const float cone_cos = 0.469f;

		for (uint8_t L = 0u; L < 6u && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; L++) {
			float r_lo = (L == 0u) ? r_in : fmaxf(r_in, ring_outer[L - 1u]);
			float r_hi = fminf(ring_outer[L], r_max);
			if (r_hi <= r_lo)
				continue;
			float r_lo2 = r_lo * r_lo;
			float r_hi2 = r_hi * r_hi;

			if (L == 0u) {
				int32_t ck_wu = 320 * ND_FLORA_CHUNK_CELLS;
				int32_t ck_x0 = ndw_fdiv((int32_t)floorf(s_cam_eye_x - r_hi), ck_wu);
				int32_t ck_x1 = ndw_fdiv((int32_t)floorf(s_cam_eye_x + r_hi), ck_wu);
				int32_t ck_y0 = ndw_fdiv((int32_t)floorf(s_cam_eye_y - r_hi), ck_wu);
				int32_t ck_y1 = ndw_fdiv((int32_t)floorf(s_cam_eye_y + r_hi), ck_wu);
				for (int32_t cky = ck_y0; cky <= ck_y1 && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; cky++) {
					float cy_c = (float)(cky * ck_wu) + 0.5f * (float)ck_wu;
					for (int32_t ckx = ck_x0; ckx <= ck_x1 && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; ckx++) {
						float cx_c = (float)(ckx * ck_wu) + 0.5f * (float)ck_wu;
						float dx = cx_c - s_cam_eye_x;
						float dy = cy_c - s_cam_eye_y;
						float d2 = dx * dx + dy * dy;
						float pad = (float)ck_wu;
						if (d2 > (r_hi + pad) * (r_hi + pad))
							continue;
						if (r_lo > pad && d2 < (r_lo - pad) * (r_lo - pad))
							continue;
						if (use_cone && d2 > pad * pad) {
							float inv_d = 1.0f / sqrtf(d2);
							if ((dx * fwd_x + dy * fwd_y) * inv_d < cone_cos - 0.15f)
								continue;
						}
						uint32_t cnt = 0u;
						const nd_flora_inst_t *insts = nd_flora_cache_get_chunk(
							&s_flora_world_cache, world, ND_FLORA_TIER_FAR_CANOPY,
							ckx, cky, &cnt, NULL);
						for (uint32_t i = 0u; i < cnt && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; i++) {
							float ix = insts[i].wx - s_cam_eye_x;
							float iy = insts[i].wy - s_cam_eye_y;
							float id2 = ix * ix + iy * iy;
							if (id2 < r_lo2 || id2 >= r_hi2)
								continue;
							if (use_cone && id2 > 1.0f) {
								float inv_d = 1.0f / sqrtf(id2);
								if ((ix * fwd_x + iy * fwd_y) * inv_d < cone_cos)
									continue;
							}
							s_far_horizon_insts[out_n++] = insts[i];
						}
					}
				}
			} else {
				int32_t coarse_wu = 320 << L;
				int32_t sx0 = ndw_fdiv((int32_t)floorf(s_cam_eye_x - r_hi), coarse_wu);
				int32_t sx1 = ndw_fdiv((int32_t)floorf(s_cam_eye_x + r_hi), coarse_wu);
				int32_t sy0 = ndw_fdiv((int32_t)floorf(s_cam_eye_y - r_hi), coarse_wu);
				int32_t sy1 = ndw_fdiv((int32_t)floorf(s_cam_eye_y + r_hi), coarse_wu);
				float half_c = 0.5f * (float)coarse_wu;
				for (int32_t sy = sy0; sy <= sy1 && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; sy++) {
					float cy_c = (float)(sy * coarse_wu) + half_c;
					for (int32_t sx = sx0; sx <= sx1 && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; sx++) {
						float cx_c = (float)(sx * coarse_wu) + half_c;
						float dx = cx_c - s_cam_eye_x;
						float dy = cy_c - s_cam_eye_y;
						float d2 = dx * dx + dy * dy;
						if (d2 < r_lo2 || d2 >= r_hi2)
							continue;
						if (use_cone && d2 > 1.0f) {
							float inv_d = 1.0f / sqrtf(d2);
							if ((dx * fwd_x + dy * fwd_y) * inv_d < cone_cos)
								continue;
						}
						int32_t leaf_cx = 0, leaf_cy = 0;
						nd_flora_far_survivor_cell(sx, sy, L, &leaf_cx, &leaf_cy);
						nd_flora_inst_t tmp[ND_FLORA_MAX_CELL_INSTS];
						uint32_t n = nd_flora_eval_cell(world, ND_FLORA_TIER_FAR_CANOPY,
						                                leaf_cx, leaf_cy, NULL, 0u,
						                                tmp, ND_FLORA_MAX_CELL_INSTS);
						for (uint32_t i = 0u; i < n && out_n < SEVEN_FAR_HORIZON_MAX_INSTS; i++)
							s_far_horizon_insts[out_n++] = tmp[i];
					}
				}
			}
		}

		s_far_horizon_count = out_n;
		s_far_horizon_valid = true;
		s_far_horizon_world = world;
		s_far_horizon_forget_seq = cur_forget;
		s_far_horizon_planet_epoch = cur_epoch;
		s_far_horizon_planet_bits = cur_pbits;
		s_far_horizon_det_scale = det_scale;
		s_far_horizon_ax = s_cam_eye_x;
		s_far_horizon_ay = s_cam_eye_y;
		s_far_horizon_fwd_x = fwd_x;
		s_far_horizon_fwd_y = fwd_y;
	}

	scene->impostors = s_far_horizon_insts;
	scene->impostor_count = s_far_horizon_count;
}

void
seven_emit_flora_canopy_and_horizon(seven_frame_ctx_t *ctx)
{
	const nd_client_state_t *st = ctx->st;
	const float max_eff_sz = ctx->max_eff_sz;
	const float max_scenery_cull = ctx->max_scenery_cull;
	const int obj_i0 = ctx->obj_i0, obj_i1 = ctx->obj_i1;
	const int obj_j0 = ctx->obj_j0, obj_j1 = ctx->obj_j1;
	nd_seven_scene_t *scene = ctx->scene;

	s_last_mid_gpu_count = 0;

	uint16_t world = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0u;
	int16_t base_wl = nd_field_water_level(world);
	int64_t lwx64 = 0, lwy64 = 0;
	nd_seven_world_pos(st, &lwx64, &lwy64);
	float lwx = (float)lwx64;
	float lwy = (float)lwy64;

	float max_possible_tree_z = nd_field_active_global_max_z() + 220.0f;
	bool scenery_visible = (max_scenery_cull > 1.0f &&
	                        (s_cam_eye_z - max_possible_tree_z) < max_scenery_cull);

	if (scenery_visible && nd_boot_flora_cache_can_fill(nd_seven_mesh3d_is_ready())) {
		seven_flora_cache_sync();

		int16_t base_rx = st ? st->map_data.pos[0] : 0;
		int16_t base_ry = st ? st->map_data.pos[1] : 0;
		int32_t center_ry_grid = -(int32_t)base_ry;

		/* 7x7 authoritative server room exclusion window (already emitted by near pass) */
		float near_x0 = (float)((int32_t)base_rx + obj_i0) * (float)NDW_TILE_W;
		float near_x1 = (float)((int32_t)base_rx + obj_i1 + 1) * (float)NDW_TILE_W;
		float near_y0 = (float)(center_ry_grid + obj_j0) * (float)NDW_TILE_H;
		float near_y1 = (float)(center_ry_grid + obj_j1 + 1) * (float)NDW_TILE_H;

		float max_horiz = 2.88f * max_scenery_cull;
		int32_t rad_rx = (int32_t)(max_horiz / (float)NDW_TILE_W) + 2;
		int32_t rad_ry = (int32_t)(max_horiz / (float)NDW_TILE_H) + 2;
		if (rad_rx > SCENERY_RAD_MAX_ROOMS) rad_rx = SCENERY_RAD_MAX_ROOMS;
		if (rad_ry > SCENERY_RAD_MAX_ROOMS) rad_ry = SCENERY_RAD_MAX_ROOMS;

		int32_t eye_rx = ndw_fdiv((int32_t)lroundf(s_cam_eye_x), NDW_TILE_W);
		int32_t eye_ry = ndw_fdiv((int32_t)lroundf(s_cam_eye_y), NDW_TILE_H);
		int32_t min_center_rx = ((int32_t)base_rx < eye_rx) ? (int32_t)base_rx : eye_rx;
		int32_t max_center_rx = ((int32_t)base_rx > eye_rx) ? (int32_t)base_rx : eye_rx;
		int32_t min_center_ry = (center_ry_grid < eye_ry) ? center_ry_grid : eye_ry;
		int32_t max_center_ry = (center_ry_grid > eye_ry) ? center_ry_grid : eye_ry;
		float full_wx0 = (float)((min_center_rx - rad_rx) * NDW_TILE_W);
		float full_wx1 = (float)((max_center_rx + rad_rx + 1) * NDW_TILE_W);
		float full_wy0 = (float)((min_center_ry - rad_ry) * NDW_TILE_H);
		float full_wy1 = (float)((max_center_ry + rad_ry + 1) * NDW_TILE_H);

		float nz_min = (float)base_wl - 128.0f;
		float nz_max = max_possible_tree_z;
		float dist_per_sz = SEVEN_BB_DIST_PER_SIZE * s_frame_detail_scale;

		static uint32_t s_last_canopy_forget_seq = 0u;
		uint32_t cur_forget_seq = nd_seven_get_forget_seq();
		bool cold_scenery = (!nd_seven_gl_curtain_lifted() ||
		                     s_frame_dispatch_count <= 1u ||
		                     cur_forget_seq != s_last_canopy_forget_seq);
		s_last_canopy_forget_seq = cur_forget_seq;
#ifndef __wasm__
		uint32_t *builds_ptr = NULL;
		(void)cold_scenery;
#else
		uint32_t builds_rem = cold_scenery ? 512u : 96u;
		uint32_t *builds_ptr = &builds_rem;
#endif

		/* Emit FAR_CANOPY (320 wu) and MID_CANOPY (128 wu) through the single cache */
		static const nd_flora_tier_t k_canopy_tiers[2] = {
			ND_FLORA_TIER_FAR_CANOPY,
			ND_FLORA_TIER_MID_CANOPY
		};
		for (int ti = 0; ti < 2; ti++) {
			nd_flora_tier_t tier = k_canopy_tiers[ti];
			float tier_max_sz = (tier == ND_FLORA_TIER_FAR_CANOPY)
			                  ? max_eff_sz
			                  : fminf(max_eff_sz, 420.0f);
			int32_t cell_wu = nd_flora_tier_cell_wu(tier);
			int32_t ck_wu = cell_wu * ND_FLORA_CHUNK_CELLS;

			int32_t ck_x0 = ndw_fdiv((int32_t)floorf(full_wx0), ck_wu);
			int32_t ck_x1 = ndw_fdiv((int32_t)floorf(full_wx1), ck_wu);
			int32_t ck_y0 = ndw_fdiv((int32_t)floorf(full_wy0), ck_wu);
			int32_t ck_y1 = ndw_fdiv((int32_t)floorf(full_wy1), ck_wu);

			for (int32_t cky = ck_y0; cky <= ck_y1; cky++) {
				float y0 = (float)(cky * ck_wu);
				float y1 = y0 + (float)ck_wu;
				for (int32_t ckx = ck_x0; ckx <= ck_x1; ckx++) {
					float x0 = (float)(ckx * ck_wu);
					float x1 = x0 + (float)ck_wu;

					float dx_c = (s_cam_eye_x < x0) ? (x0 - s_cam_eye_x)
					           : ((s_cam_eye_x > x1) ? (s_cam_eye_x - x1) : 0.0f);
					float dy_c = (s_cam_eye_y < y0) ? (y0 - s_cam_eye_y)
					           : ((s_cam_eye_y > y1) ? (s_cam_eye_y - y1) : 0.0f);
					float dz_c = (s_cam_eye_z < nz_min) ? (nz_min - s_cam_eye_z)
					           : ((s_cam_eye_z > nz_max) ? (s_cam_eye_z - nz_max) : 0.0f);
					float min_vis_sz = sqrtf(dx_c * dx_c + dy_c * dy_c + dz_c * dz_c) / dist_per_sz;
					if (min_vis_sz >= tier_max_sz)
						continue;

					int fstate = 2;
					if (s_frame_frustum_valid) {
						fstate = seven_test_frustum_xy_state(x0 - 512.0f, y0 - 512.0f,
						                                     x1 + 512.0f, y1 + 512.0f,
						                                     lwx, lwy, nz_min, nz_max);
						if (fstate == 0)
							continue;
					}

					uint32_t cnt = 0u;
					const nd_flora_inst_t *insts = nd_flora_cache_get_chunk(
						&s_flora_world_cache, world, tier, ckx, cky, &cnt, builds_ptr);
					if (!insts || cnt == 0u)
						continue;

					for (uint32_t i = 0u; i < cnt; i++) {
						const nd_flora_inst_t *inst = &insts[i];
						if (inst->wx < full_wx0 || inst->wx >= full_wx1 ||
						    inst->wy < full_wy0 || inst->wy >= full_wy1)
							continue;
						if (inst->wx >= near_x0 && inst->wx < near_x1 &&
						    inst->wy >= near_y0 && inst->wy < near_y1)
							continue;
						if (inst->scale * 1.45f <= min_vis_sz)
							continue;

						nd_scene_mesh3d_t m;
						if (!seven_flora_inst_to_mesh3d(inst, base_wl, &m, NULL))
							continue;
						if (fstate == 1) {
							float bsz = (m.width > m.height) ? m.width : m.height;
							float pad = 0.5f * bsz + 16.0f;
							if (!seven_test_frustum_xy(m.wx - pad, m.wy - pad,
							                           m.wx + pad, m.wy + pad,
							                           lwx, lwy, m.wz - 16.0f,
							                           m.wz + m.height + 16.0f))
								continue;
						}
						seven_add_faded_flora_mesh3d(scene, &m, 1.0f);
					}
				}
			}
		}
	}

	/* Populate canonical dyadic FAR_CANOPY rings onto the typed scene packet */
	seven_update_far_horizon_trees(scene, world, ctx->eff_cam_dist, lwx, lwy);

	/* Single typed Layer 1 -> Layer 3 scene submission (grass, 3D meshes, impostors, sprites, particles, mobs) */
	scene->atlas_rgba = atlas_rgba();
	nd_seven_gl_submit_scene(scene);
}
uint32_t nd_seven_last_mid_billboard_count(void)
{
	return s_last_mid_gpu_count;
}

int nd_seven_last_mid_billboard(uint32_t idx, float *x, float *y, float *z, float *w, float *h)
{
#ifdef __wasm__
	(void)idx; (void)x; (void)y; (void)z; (void)w; (void)h;
	return 0;
#else
	if (idx >= s_last_mid_gpu_count || idx >= MID_MAX_DRAW)
		return 0;
	if (x) *x = s_mid_telem[idx].x;
	if (y) *y = s_mid_telem[idx].y;
	if (z) *z = s_mid_telem[idx].z;
	if (w) *w = s_mid_telem[idx].w;
	if (h) *h = s_mid_telem[idx].h;
	return 1;
#endif
}

