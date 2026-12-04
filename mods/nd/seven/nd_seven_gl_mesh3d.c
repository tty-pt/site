/*
 * nd_seven_gl_mesh3d.c — Pure Typed 3D Instanced Mesh Renderer, Tree Shadow Pass & 3D Mob Actors.
 *
 * Consumes nd_scene_mesh3d_t and nd_mob_actor_in_t directly (typed 3D mesh & actor
 * spans only, no legacy 2D billboard multiplexing or packed-byte bit-unpacking).
 * Handles the 3-tier woody botanical ladder:
 *   Tier 0: Real 3D hero mesh (LOD 0)
 *   Tier 1: Real 3D simplified mesh (LOD 1)
 *   Tier 2: GPU-baked hemi-octahedral impostor (queued into nd_seven_gl_impostor.c)
 */

#include "nd_seven_gl_internal.h"
#include <nd/mob-gl.h>

static gl_mesh3d_inst_t s_mesh3d_staging[MAX_BB_INSTANCES];
static uint16_t s_mesh3d_staging_ids[MAX_BB_INSTANCES];
static gl_mesh3d_inst_t s_mesh3d_sorted[MAX_BB_INSTANCES];
static uint32_t s_mesh3d_counts[ND_SEVEN_MESH3D_ALLOC_TOTAL];
static uint32_t s_mesh3d_offsets[ND_SEVEN_MESH3D_ALLOC_TOTAL];
static uint32_t s_mesh3d_cursors[ND_SEVEN_MESH3D_ALLOC_TOTAL];
static uint8_t s_mesh3d_has_fade[ND_SEVEN_MESH3D_ALLOC_TOTAL];

static uint32_t s_mesh3d_frame_n = 0;
static bool s_mesh3d_frame_sun_sh = false;
static bool s_mesh3d_frame_lamb_sh = false;
static bool s_mob_shadow_done = false;
static bool s_mob_color_done = false;

static inline float gl_mixf(float a, float b, float t)
{
	return a + (b - a) * t;
}

static inline void gl_mix3(float out[3], const float a[3], const float b[3], float t)
{
	out[0] = a[0] + (b[0] - a[0]) * t;
	out[1] = a[1] + (b[1] - a[1]) * t;
	out[2] = a[2] + (b[2] - a[2]) * t;
}

/* CPU mirror of the terrain ground substrate evaluator (formerly in mesh3d FS/VS).
 * Runs once per mesh3d instance behind a 1024-entry direct-mapped cache instead of
 * executing 5x chaff_grad_noise2d across ~2M instanced vertices on the GPU. */
static inline void eval_mesh3d_ground_substrate_cpu(float wx, float wy, float wz,
                                                    float sea_level, int bio_id,
                                                    float out_rgb[3])
{
	static struct {
		int32_t  qx, qy, qz, qsea;
		uint16_t bio;
		uint16_t valid;
		float    rgb[3];
	} s_sub_cache[1024];

	int32_t qx = (int32_t)floorf(wx * 2.0f + 0.5f);
	int32_t qy = (int32_t)floorf(wy * 2.0f + 0.5f);
	int32_t qz = (int32_t)floorf(wz * 4.0f + 0.5f);
	int32_t qsea = (sea_level > -900.0f) ? (int32_t)floorf(sea_level * 4.0f + 0.5f) : -9999;
	uint16_t bio_u = (uint16_t)((bio_id >= 0 && bio_id <= 31) ? bio_id : 10);
	uint32_t h = ((uint32_t)qx * 2654435761u) ^ ((uint32_t)qy * 2246822519u) ^
	             ((uint32_t)qz * 3266489917u) ^ ((uint32_t)qsea * 668265263u) ^
	             ((uint32_t)bio_u * 374761393u);
	uint32_t slot = (h ^ (h >> 10)) & 1023u;
	if (s_sub_cache[slot].valid &&
	    s_sub_cache[slot].qx == qx && s_sub_cache[slot].qy == qy &&
	    s_sub_cache[slot].qz == qz && s_sub_cache[slot].qsea == qsea &&
	    s_sub_cache[slot].bio == bio_u) {
		out_rgb[0] = s_sub_cache[slot].rgb[0];
		out_rgb[1] = s_sub_cache[slot].rgb[1];
		out_rgb[2] = s_sub_cache[slot].rgb[2];
		return;
	}

	int b = (int)bio_u;
	float is_wood = (b == 8 || b == 9 || b == 11 || b == 12 || b == 13 || b == 16 || b == 17) ? 1.0f : 0.0f;
	float is_open = (b == 4 || b == 7 || b == 10 || b == 15) ? 1.0f : 0.0f;

	float dv, wgx, wgy, n_grove, n_copse, turf_var, macro_v, d1, d2;
	gl_chaff_grad_noise2d(wx * (1.0f / 220.0f), wy * (1.0f / 220.0f), 0x47525750u, &dv, &wgx, &wgy);
	wgx *= 64.0f;
	wgy *= 64.0f;
	gl_chaff_grad_noise2d((wx + wgx) * (1.0f / 520.0f), (wy + wgy) * (1.0f / 520.0f), 0x47524F56u, &n_grove, &d1, &d2);
	gl_chaff_grad_noise2d((wx - wgy * 0.5f) * (1.0f / 190.0f), (wy + wgx * 0.5f) * (1.0f / 190.0f), 0x434F5053u, &n_copse, &d1, &d2);
	float grove_m = 0.65f * n_grove + 0.35f * n_copse + is_wood * 0.14f - is_open * 0.10f;
	if (grove_m < 0.0f) grove_m = 0.0f;
	if (grove_m > 1.0f) grove_m = 1.0f;

	gl_chaff_grad_noise2d(wx * 0.28f, wy * 0.28f, 0x47524153u, &turf_var, &d1, &d2);
	gl_chaff_grad_noise2d(wx * 0.045f, wy * 0.045f, 0x474E4432u, &macro_v, &d1, &d2);

	nd_veg_palette_t pal;
	nd_veg_palette_for_biome((b >= 0 && b <= 18) ? (unsigned)b : 10u, &pal);
	float col[3];
	gl_mix3(col, pal.ground, pal.turf, (b == 1 || b == 18) ? 0.0f : macro_v);

	float tv_sc = 0.84f + 0.26f * turf_var;
	col[0] *= tv_sc;
	col[1] *= tv_sc;
	col[2] *= tv_sc;

	float duff_t = is_wood * gl_smoothstep01(0.42f, 0.78f, grove_m) * 0.42f;
	if (duff_t > 0.0f) {
		col[0] = gl_mixf(col[0], 0.07603f, duff_t);
		col[1] = gl_mixf(col[1], 0.05163f, duff_t);
		col[2] = gl_mixf(col[2], 0.02590f, duff_t);
	}

	float bank_t = (sea_level > -900.0f) ? (1.0f - gl_smoothstep01(0.6f, 6.5f, wz - sea_level)) : 0.0f;
	if (bank_t > 0.0f) {
		float b_sc = 0.86f + 0.24f * turf_var;
		float bt = bank_t * 0.45f;
		col[0] = gl_mixf(col[0], 0.17261f * b_sc, bt);
		col[1] = gl_mixf(col[1], 0.13321f * b_sc, bt);
		col[2] = gl_mixf(col[2], 0.07603f * b_sc, bt);
	}

	s_sub_cache[slot].qx = qx;
	s_sub_cache[slot].qy = qy;
	s_sub_cache[slot].qz = qz;
	s_sub_cache[slot].qsea = qsea;
	s_sub_cache[slot].bio = bio_u;
	s_sub_cache[slot].valid = 1u;
	s_sub_cache[slot].rgb[0] = col[0];
	s_sub_cache[slot].rgb[1] = col[1];
	s_sub_cache[slot].rgb[2] = col[2];
	out_rgb[0] = col[0];
	out_rgb[1] = col[1];
	out_rgb[2] = col[2];
}

static inline void eval_scene_mesh3d_anchor(const nd_scene_mesh3d_t *m, float out_grid_pos[3])
{
	bool is_grass = (m->style == ND_BB_STYLE_GRASS);
	float north_shift = (!is_grass && m->anchor_y > 0.0f) ? (m->anchor_y * 0.5f) : 0.0f;
	out_grid_pos[0] = m->wx;
	out_grid_pos[1] = m->wy - north_shift;
	out_grid_pos[2] = m->wz;
}

static inline void pack_scene_mesh3d_instance(const nd_scene_mesh3d_t *m,
                                              const billboard_basis_t *basis,
                                              const nd_mesh3d_slice_t *sl,
                                              bool want_shadow,
                                              bool want_lamb_shadow,
                                              float bb_sea_level,
                                              gl_mesh3d_inst_t *out_inst)
{
	nd_seven_gl_mesh3d_inst_t *out = &out_inst->base;
	float ref_w = (sl && sl->mesh_w_wu > 0.1f) ? sl->mesh_w_wu : ((sl && sl->sprite_w > 0.1f) ? (float)sl->sprite_w : 12.0f);
	float ref_h = (sl && sl->mesh_h_wu > 0.1f) ? sl->mesh_h_wu : ((sl && sl->sprite_h > 0.1f) ? (float)sl->sprite_h : 12.0f);
	float scale_xy, scale_z;
	if (nd_seven_mesh3d_is_plant_id(m->mesh_id)) {
		float scale_u = fmaxf(0.15f, m->height / ref_h);
		scale_xy = scale_u;
		scale_z  = scale_u;
	} else {
		scale_xy = fmaxf(0.15f, m->width / ref_w);
		scale_z  = fmaxf(0.15f, m->height / ref_h);
	}

	uint32_t h = (uint32_t)(m->wx * 73.0f) * 0x9E3779B1u ^ (uint32_t)(m->wy * 131.0f) * 0x85EBCA77u ^
	             ((uint32_t)m->mesh_id * 0xC2B2AE3Du);
	h ^= h >> 16;
	h *= 0x7FEB352Du;
	h ^= h >> 15;
	float yaw_norm = ((float)(h & 0xFFFFu) * (1.0f / 65535.0f)) - 0.5f;
	float flip = (m->flags & ND_SCENE_M3D_FLIP_X) ? -1.0f : 1.0f;

	const float *E = basis->E;
	const float *S = basis->S;
	const float *N = basis->N;

	float wind_sx = (basis->flora_sway_scale > 0.0f) ? basis->grass_sx : 0.0f;
	float wind_sy = (basis->flora_sway_scale > 0.0f) ? basis->grass_sy : 0.0f;

	float anchor[3];
	eval_scene_mesh3d_anchor(m, anchor);
	float bx = anchor[0];
	float by = anchor[1];
	float bz = anchor[2];
	float north_shift = m->wy - by;
	out->base_scale[0] = basis->base_pos[0] - S[0] * north_shift;
	out->base_scale[1] = basis->base_pos[1] - S[1] * north_shift;
	out->base_scale[2] = basis->base_pos[2] - S[2] * north_shift;
	out->base_scale[3] = scale_xy;

	out->axis_e[0] = E[0];
	out->axis_e[1] = E[1];
	out->axis_e[2] = E[2];
	out->axis_e[3] = scale_z;

	out->axis_s[0] = S[0];
	out->axis_s[1] = S[1];
	out->axis_s[2] = S[2];
	out->axis_s[3] = wind_sx;

	out->axis_n[0] = N[0];
	out->axis_n[1] = N[1];
	out->axis_n[2] = N[2];
	out->axis_n[3] = wind_sy;

	float rgba[4];
	nd_seven_gl_unpack_rgba_u32(m->tint_rgba, rgba);
	float sheen = (m->style == ND_BB_STYLE_GRASS || m->sway_kind == ND_SCENE_SWAY_HERB)
	              ? (basis->grass_rustle * 0.14f) : 0.0f;
	out->tint[0] = fminf(1.0f, rgba[0] + sheen);
	out->tint[1] = fminf(1.0f, rgba[1] + sheen * 1.1f);
	out->tint[2] = fminf(1.0f, rgba[2] + sheen * 0.5f);
	out->tint[3] = rgba[3];

	uint8_t bio_slot = ((m->flags & ND_SCENE_M3D_HAS_BIOME) && m->biome_id <= 18u)
	                   ? (uint8_t)(m->biome_id + 1u) : 0u;
	bool can_sub = (m->flags & ND_SCENE_M3D_CAN_SUBMERGE) != 0u;
	out->param[0] = bx;
	out->param[1] = by;
	out->param[2] = bz;
	out->param[3] = (float)m->style + (can_sub ? 16.0f : 0.0f) + (float)bio_slot * 32.0f;

	float gx = 0.0f, gy = 0.0f, curv = 0.0f;
	float dx_c = bx - s_gl.cur_tx;
	float dy_c = by - s_gl.cur_ty;
	float d2_c = dx_c * dx_c + dy_c * dy_c;
	bool want_slope_norm = (m->style == ND_BB_STYLE_GRASS || m->style == ND_BB_STYLE_FLORA) &&
	                       (d2_c < 650.0f * 650.0f);
	bool need_terr_plane = want_lamb_shadow || want_slope_norm || (want_shadow && !s_gl.tree_shadow_ready);
	if (need_terr_plane && nd_seven_get_chunk_sys()) {
		static struct {
			int32_t  qx, qy, qz;
			uint32_t key_epoch;
			float    gx, gy, curv;
		} s_terr_cache[2048][4];
		static uint8_t s_terr_rr[2048];
		int32_t qx = (int32_t)floorf(bx + 0.5f);
		int32_t qy = (int32_t)floorf(by + 0.5f);
		int32_t qz = (int32_t)floorf(bz * 16.0f + 0.5f);
		uint32_t world_id = (uint32_t)nd_seven_get_world();
		uint32_t lod_bkt = (uint32_t)(s_gl.cur_dist * 0.01f);
		uint32_t epoch = ((nd_seven_ground_forget_seq() & 0xFFFFu) << 16) ^
		                 ((world_id & 0xFFu) << 8) ^ (lod_bkt & 0xFFu);
		if (epoch == 0u) epoch = 1u;
		uint32_t th = ((uint32_t)qx * 2654435761u) ^ ((uint32_t)qy * 2246822519u) ^
		              ((uint32_t)qz * 3266489917u) ^ (epoch * 668265263u);
		uint32_t set = (th ^ (th >> 11)) & 2047u;
		int hit = -1;
		for (int w = 0; w < 4; w++) {
			if (s_terr_cache[set][w].key_epoch == epoch &&
			    s_terr_cache[set][w].qx == qx &&
			    s_terr_cache[set][w].qy == qy &&
			    s_terr_cache[set][w].qz == qz) {
				hit = w;
				break;
			}
		}
		if (hit >= 0) {
			gx = s_terr_cache[set][hit].gx;
			gy = s_terr_cache[set][hit].gy;
			curv = s_terr_cache[set][hit].curv;
		} else {
			const float step = 16.0f;
			float dz_e = shadow_corner_terrain_dz(bx + step, by, bz, step, 0.0f);
			float dz_w = shadow_corner_terrain_dz(bx - step, by, bz, -step, 0.0f);
			float dz_s = shadow_corner_terrain_dz(bx, by + step, bz, 0.0f, step);
			float dz_n = shadow_corner_terrain_dz(bx, by - step, bz, 0.0f, -step);
			gx = (dz_e - dz_w) * (0.5f / step);
			gy = (dz_s - dz_n) * (0.5f / step);
			curv = (dz_e + dz_w + dz_s + dz_n) * (0.25f / (step * step));
			int dst_w = -1;
			for (int w = 0; w < 4; w++) {
				if (s_terr_cache[set][w].key_epoch != epoch) {
					dst_w = w;
					break;
				}
			}
			if (dst_w < 0)
				dst_w = (int)(s_terr_rr[set]++ & 3u);
			s_terr_cache[set][dst_w].qx = qx;
			s_terr_cache[set][dst_w].qy = qy;
			s_terr_cache[set][dst_w].qz = qz;
			s_terr_cache[set][dst_w].key_epoch = epoch;
			s_terr_cache[set][dst_w].gx = gx;
			s_terr_cache[set][dst_w].gy = gy;
			s_terr_cache[set][dst_w].curv = curv;
		}
	}
	float sh_flags = (want_shadow ? 1.0f : 0.0f) + (want_lamb_shadow ? 2.0f : 0.0f);
	float yaw01 = fminf(0.999f, fmaxf(0.001f, yaw_norm + 0.5f));
	out->terr[0] = gx;
	out->terr[1] = gy;
	out->terr[2] = curv;
	out->terr[3] = flip * (sh_flags + yaw01);

	bool is_grass = (m->style == ND_BB_STYLE_GRASS);
	bool need_sub = (is_grass && d2_c < 1650.0f * 1650.0f) ||
	                (bio_slot > 0u &&
	                 (m->style == ND_BB_STYLE_FLORA ||
	                  m->style == ND_BB_STYLE_STANDARD ||
	                  m->style == ND_BB_STYLE_MINERAL) &&
	                 d2_c < 1250.0f * 1250.0f);
	if (need_sub) {
		int bio_id = (bio_slot > 0u) ? ((int)bio_slot - 1) : 10;
		eval_mesh3d_ground_substrate_cpu(bx, by, bz, bb_sea_level, bio_id, out_inst->sub_col);
	} else {
		out_inst->sub_col[0] = 0.0f;
		out_inst->sub_col[1] = 0.0f;
		out_inst->sub_col[2] = 0.0f;
	}
	out_inst->sub_col[3] = 0.0f;
}

/* Restore Seven's shared noise LUT bindings on units 13..15 after external/nd-mob-gl draws */
void gl_restore_noise_lut_units(void)
{
	if (s_gl.noise2d_tex) {
		glActiveTexture(GL_TEXTURE0 + 13);
		glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
	}
	if (s_gl.noise3d_tex) {
		glActiveTexture(GL_TEXTURE0 + 14);
		glBindTexture(GL_TEXTURE_3D, s_gl.noise3d_tex);
	}
	if (s_gl.cloud_shape3d_tex) {
		glActiveTexture(GL_TEXTURE0 + 15);
		glBindTexture(GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
	}
	glActiveTexture(GL_TEXTURE0);
}

static void gl_bind_mesh3d_pipe_uniforms(const gl_mesh3d_pipe_t *pipe,
                                         float bb_sea_level, float space_t,
                                         bool bind_textures)
{
	(void)space_t;
	glUseProgram(pipe->prog);
	gl_bind_csm(pipe->uCloudShadowMap);
	gl_bind_terr_horizon(pipe->uTerrHorizonMap, 10);
	if (s_gl.terr_detail_tex && pipe->uTerrDetailTex >= 0) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 1);
			glBindTexture(GL_TEXTURE_2D, s_gl.terr_detail_tex);
		}
		glUniform1i(pipe->uTerrDetailTex, 1);
	}
	if (s_gl.terr_norm_tex && pipe->uTerrNormTex >= 0) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 2);
			glBindTexture(GL_TEXTURE_2D, s_gl.terr_norm_tex);
		}
		glUniform1i(pipe->uTerrNormTex, 2);
	}
	if (s_gl.fol_atlas_tex && pipe->uBranchletTex >= 0) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 3);
			glBindTexture(GL_TEXTURE_2D, s_gl.fol_atlas_tex);
		}
		glUniform1i(pipe->uBranchletTex, 3);
		if (s_gl.fol_atlas_norm_tex && pipe->uBranchletNorm >= 0) {
			if (bind_textures) {
				glActiveTexture(GL_TEXTURE0 + 4);
				glBindTexture(GL_TEXTURE_2D, s_gl.fol_atlas_norm_tex);
			}
			glUniform1i(pipe->uBranchletNorm, 4);
		}
	}
	if (s_gl.fol_grass_tex && pipe->uGrassTex >= 0) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 5);
			glBindTexture(GL_TEXTURE_2D, s_gl.fol_grass_tex);
		}
		glUniform1i(pipe->uGrassTex, 5);
		if (s_gl.fol_grass_norm_tex && pipe->uGrassNorm >= 0) {
			if (bind_textures) {
				glActiveTexture(GL_TEXTURE0 + 6);
				glBindTexture(GL_TEXTURE_2D, s_gl.fol_grass_norm_tex);
			}
			glUniform1i(pipe->uGrassNorm, 6);
		}
	}
	if (s_gl.fol_bark_tex && pipe->uBarkTex >= 0) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 8);
			glBindTexture(GL_TEXTURE_2D, s_gl.fol_bark_tex);
		}
		glUniform1i(pipe->uBarkTex, 8);
		if (s_gl.fol_bark_norm_tex && pipe->uBarkNorm >= 0) {
			if (bind_textures) {
				glActiveTexture(GL_TEXTURE0 + 9);
				glBindTexture(GL_TEXTURE_2D, s_gl.fol_bark_norm_tex);
			}
			glUniform1i(pipe->uBarkNorm, 9);
		}
	}
	if (s_gl.noise2d_tex) {
		if (bind_textures) {
			glActiveTexture(GL_TEXTURE0 + 13);
			glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
		}
		if (pipe->uNoise2DTex >= 0)
			glUniform1i(pipe->uNoise2DTex, 13);
	}
	if (bind_textures)
		glActiveTexture(GL_TEXTURE0);
	glUniform1f(pipe->uSeaLevel, bb_sea_level);
}

static void gl_draw_mesh3d_bucket(uint32_t m)
{
	uint32_t icnt = s_mesh3d_counts[m];
	if (icnt == 0) return;
	const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice((uint16_t)m);
	if (!sl || sl->idx_count == 0) return;

	size_t inst_base_bytes = (size_t)s_mesh3d_offsets[m] * sizeof(gl_mesh3d_inst_t);
	for (GLuint a = 0; a < 8; a++) {
		lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 3 + a, 4, GL_FLOAT, GL_FALSE,
		                             sizeof(gl_mesh3d_inst_t),
		                             inst_base_bytes + (size_t)(a * 16));
	}
	lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, (GLsizei)sl->idx_count, GL_UNSIGNED_INT,
	                                   (size_t)sl->first_idx * sizeof(uint32_t), (GLsizei)icnt);
	s_gl.perf_mesh3d_draws++;
	if (s_gl.indirect_cmd_count < ND_GPU_INDIRECT_MAX) {
		nd_gpu_draw_elements_indirect_cmd_t *cmd = &s_gl.indirect_cmds[s_gl.indirect_cmd_count++];
		cmd->count = sl->idx_count;
		cmd->instance_count = icnt;
		cmd->first_index = sl->first_idx;
		cmd->base_vertex = 0;
		cmd->base_instance = s_mesh3d_offsets[m];
	}
}

static void gl_draw_mob_shadow_pass(float bb_sea_level)
{
	if (s_gl.mob_actor_count == 0 || s_mob_shadow_done)
		return;
	nd_mob_shadow_pass_t spass;
	memcpy(spass.light_vp, s_gl.tree_shadow_write_vp, sizeof(spass.light_vp));
	spass.shadow_origin[0] = s_gl.tree_shadow_write_origin[0];
	spass.shadow_origin[1] = s_gl.tree_shadow_write_origin[1];
	spass.shadow_origin[2] = s_gl.tree_shadow_write_origin[2];
	spass.sea_level = bb_sea_level;
	(void)nd_mob_gl_draw_shadow(&spass);
	gl_restore_noise_lut_units();
	s_mob_shadow_done = true;
}

static void flush_mesh3d_staging(uint32_t mesh3d_n, float bb_sea_level, float space_t,
                                 bool any_sun_shadow, bool any_lamb_shadow)
{
	if (mesh3d_n == 0 || !s_gl.mesh3d_pipe.prog || !s_gl.mesh3d_vbo || !s_gl.mesh3d_ibo || !s_gl.mesh3d_inst_vbo)
		return;

	memset(s_mesh3d_counts, 0, sizeof(s_mesh3d_counts));
	memset(s_mesh3d_has_fade, 0, sizeof(s_mesh3d_has_fade));
	for (uint32_t i = 0; i < mesh3d_n; i++) {
		uint16_t mid = s_mesh3d_staging_ids[i];
		if (mid > 0 && mid < ND_SEVEN_MESH3D_ALLOC_TOTAL) {
			s_mesh3d_counts[mid]++;
			if (s_mesh3d_staging[i].base.tint[3] < 0.995f)
				s_mesh3d_has_fade[mid] = 1u;
		}
	}
	uint32_t running = 0;
	bool any_opaque_c1 = false;
	bool any_alpha_c2 = false;
	bool has_opaque_prog = (s_gl.mesh3d_opaque_pipe.prog != 0);
	for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
		s_mesh3d_offsets[m] = running;
		s_mesh3d_cursors[m] = running;
		running += s_mesh3d_counts[m];
		if (s_mesh3d_counts[m] > 0) {
			if (has_opaque_prog && nd_seven_mesh3d_is_opaque((uint16_t)m) && !s_mesh3d_has_fade[m])
				any_opaque_c1 = true;
			else
				any_alpha_c2 = true;
		}
	}
	if (running == 0) return;

	for (uint32_t i = 0; i < mesh3d_n; i++) {
		uint16_t mid = s_mesh3d_staging_ids[i];
		if (mid > 0 && mid < ND_SEVEN_MESH3D_ALLOC_TOTAL)
			s_mesh3d_sorted[s_mesh3d_cursors[mid]++] = s_mesh3d_staging[i];
	}

	gl_end_terrain_pass();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_inst_vbo);
	glBufferSubData(GL_ARRAY_BUFFER, 0, running * sizeof(gl_mesh3d_inst_t), s_mesh3d_sorted);

	bool run_pass_a = (s_gl.tree_shadow_ready && !s_gl.tree_shadow_skip_write && s_gl.cur_dist < 2300.0f);
	if (run_pass_a) {
		glTimerBegin(ND_GPU_PASS_TREE_SHADOW);
		int write_idx = 1 - s_gl.tree_shadow_read_idx;
		GLuint dummy = gl_ensure_tree_shadow_dummy();
		glActiveTexture(GL_TEXTURE0 + 12);
		glBindTexture(GL_TEXTURE_2D, dummy);
		glActiveTexture(GL_TEXTURE0);
		glBindFramebuffer(GL_FRAMEBUFFER, s_gl.tree_shadow_fbo[write_idx]);
		glViewport(0, 0, ND_TREE_SHADOW_RES, ND_TREE_SHADOW_RES);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glDisable(GL_BLEND);
		glDisable(GL_STENCIL_TEST);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_TRUE);
		if (s_gl.terr_shadow_q_count > 0) {
			gl_flush_terrain_shadows_to_fbo();
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, s_gl.atlas_tex);
		}
		if (s_gl.mob_actor_count > 0 && !s_mob_shadow_done) {
			gl_draw_mob_shadow_pass(bb_sea_level);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, s_gl.atlas_tex);
		}
	}

	if (s_gl.mesh3d_vao) {
		glBindVertexArray(s_gl.mesh3d_vao);
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_inst_vbo);
	} else {
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
		for (GLuint a = 0; a < 3; a++) {
			glEnableVertexAttribArray(a);
			glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE, sizeof(nd_mesh3d_vert_t), (size_t)(a * 16));
			glVertexAttribDivisor(a, 0);
		}
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_inst_vbo);
		for (GLuint a = 3; a < 10; a++) {
			glEnableVertexAttribArray(a);
			glVertexAttribDivisor(a, 1);
		}
	}

	if (run_pass_a) {
		bool any_sh_opaque = false;
		bool any_sh_alpha = false;
		for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
			if ((m >= ND_MESH3D_MEADOW_BASE && m < ND_MESH3D_MEADOW_BASE + ND_MESH3D_MEADOW_COUNT) ||
			    nd_seven_mesh3d_is_plant_lod_id((uint16_t)m))
				continue;
			if (s_mesh3d_counts[m] == 0) continue;
			if (nd_seven_mesh3d_is_opaque((uint16_t)m))
				any_sh_opaque = true;
			else
				any_sh_alpha = true;
		}

		const gl_mesh3d_shadow_pipe_t *op = s_gl.mesh3d_shadow_opaque_pipe.prog
			? &s_gl.mesh3d_shadow_opaque_pipe : &s_gl.mesh3d_shadow_alpha_pipe;
		if (any_sh_opaque && op->prog) {
			glUseProgram(op->prog);
			if (op->uTreeShadowWriteOrigin >= 0)
				glUniform3fv(op->uTreeShadowWriteOrigin, 1, s_gl.tree_shadow_write_origin);
			if (op->uTreeShadowWriteVP >= 0)
				glUniformMatrix4fv(op->uTreeShadowWriteVP, 1, GL_FALSE, s_gl.tree_shadow_write_vp);
			if (op == &s_gl.mesh3d_shadow_alpha_pipe && op->uSeaLevel >= 0)
				glUniform1f(op->uSeaLevel, bb_sea_level);
			for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
				if ((m >= ND_MESH3D_MEADOW_BASE && m < ND_MESH3D_MEADOW_BASE + ND_MESH3D_MEADOW_COUNT) ||
				    nd_seven_mesh3d_is_plant_lod_id((uint16_t)m))
					continue;
				if (!nd_seven_mesh3d_is_opaque((uint16_t)m)) continue;
				uint32_t icnt = s_mesh3d_counts[m];
				if (icnt == 0) continue;
				const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice((uint16_t)m);
				if (!sl || sl->idx_count == 0) continue;

				size_t inst_base_bytes = (size_t)s_mesh3d_offsets[m] * sizeof(gl_mesh3d_inst_t);
				for (GLuint a = 0; a < 8; a++) {
					lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 3 + a, 4, GL_FLOAT, GL_FALSE,
					                             sizeof(gl_mesh3d_inst_t),
					                             inst_base_bytes + (size_t)(a * 16));
				}
				lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, (GLsizei)sl->idx_count, GL_UNSIGNED_INT,
				                                   (size_t)sl->first_idx * sizeof(uint32_t), (GLsizei)icnt);
			}
			gl_flush_cmd_ring();
		}

		const gl_mesh3d_shadow_pipe_t *ap = &s_gl.mesh3d_shadow_alpha_pipe;
		if (any_sh_alpha && ap->prog) {
			if (s_gl.fol_atlas_tex) {
				glActiveTexture(GL_TEXTURE0 + 3);
				glBindTexture(GL_TEXTURE_2D, s_gl.fol_atlas_tex);
			}
			if (s_gl.fol_grass_tex) {
				glActiveTexture(GL_TEXTURE0 + 5);
				glBindTexture(GL_TEXTURE_2D, s_gl.fol_grass_tex);
			}
			if (s_gl.noise2d_tex) {
				glActiveTexture(GL_TEXTURE0 + 13);
				glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
			}
			glActiveTexture(GL_TEXTURE0);
			glUseProgram(ap->prog);
			if (ap->uTreeShadowWriteOrigin >= 0)
				glUniform3fv(ap->uTreeShadowWriteOrigin, 1, s_gl.tree_shadow_write_origin);
			if (ap->uTreeShadowWriteVP >= 0)
				glUniformMatrix4fv(ap->uTreeShadowWriteVP, 1, GL_FALSE, s_gl.tree_shadow_write_vp);
			if (ap->uSeaLevel >= 0)
				glUniform1f(ap->uSeaLevel, bb_sea_level);
			for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
				if ((m >= ND_MESH3D_MEADOW_BASE && m < ND_MESH3D_MEADOW_BASE + ND_MESH3D_MEADOW_COUNT) ||
				    nd_seven_mesh3d_is_plant_lod_id((uint16_t)m))
					continue;
				if (nd_seven_mesh3d_is_opaque((uint16_t)m)) continue;
				uint32_t icnt = s_mesh3d_counts[m];
				if (icnt == 0) continue;
				const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice((uint16_t)m);
				if (!sl || sl->idx_count == 0) continue;

				size_t inst_base_bytes = (size_t)s_mesh3d_offsets[m] * sizeof(gl_mesh3d_inst_t);
				for (GLuint a = 0; a < 8; a++) {
					lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 3 + a, 4, GL_FLOAT, GL_FALSE,
					                             sizeof(gl_mesh3d_inst_t),
					                             inst_base_bytes + (size_t)(a * 16));
				}
				lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, (GLsizei)sl->idx_count, GL_UNSIGNED_INT,
				                                   (size_t)sl->first_idx * sizeof(uint32_t), (GLsizei)icnt);
			}
			gl_flush_cmd_ring();
		}

		glTimerEnd(ND_GPU_PASS_TREE_SHADOW);
		s_gl.tree_shadow_write_draws = true;
		gl_bind_scene_target();
	}

	if (!s_gl.mesh3d_vao) {
		glEnableVertexAttribArray(10);
		glVertexAttribDivisor(10, 1);
	}

	gl_bind_mesh3d_pipe_uniforms(&s_gl.mesh3d_pipe, bb_sea_level, space_t, true);
	gl_bind_tree_shadow_read(s_gl.mesh3d_pipe.uTreeShadowTex);

	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_STENCIL_TEST);

	bool run_planar_sun = any_sun_shadow && !s_gl.tree_shadow_ready;
	if (run_planar_sun || any_lamb_shadow) {
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		glDepthMask(GL_FALSE);
		for (int sp = 1; sp <= 2; sp++) {
			if (sp == 1 && !run_planar_sun) continue;
			if (sp == 2 && !any_lamb_shadow) continue;
			GLuint sbit = (sp == 1) ? 0x02u : 0x04u;
			glUniform1i(s_gl.mesh3d_pipe.uShadowPass, sp);
			glStencilMask(sbit);
			glStencilFunc(GL_EQUAL, 0, sbit);
			glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
			for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
				uint32_t icnt = s_mesh3d_counts[m];
				if (icnt == 0) continue;
				const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice((uint16_t)m);
				if (!sl || sl->idx_count == 0) continue;

				size_t inst_base_bytes = (size_t)s_mesh3d_offsets[m] * sizeof(gl_mesh3d_inst_t);
				for (GLuint a = 0; a < 8; a++) {
					lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 3 + a, 4, GL_FLOAT, GL_FALSE,
					                             sizeof(gl_mesh3d_inst_t),
					                             inst_base_bytes + (size_t)(a * 16));
				}
				lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, (GLsizei)sl->idx_count, GL_UNSIGNED_INT,
				                                   (size_t)sl->first_idx * sizeof(uint32_t), (GLsizei)icnt);
			}
			gl_flush_cmd_ring();
		}
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	}

	glDepthMask(GL_TRUE);
	glStencilMask(0x09);
	glStencilFunc(GL_ALWAYS, 0x01, 0x09);
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

	if (any_opaque_c1) {
		s_gl.perf_veg_passes++;
		glTimerBegin(ND_GPU_PASS_MESH3D_OPAQUE);
		glDisable(GL_BLEND);
		gl_bind_mesh3d_pipe_uniforms(&s_gl.mesh3d_opaque_pipe, bb_sea_level, space_t, false);
		gl_bind_tree_shadow_read(s_gl.mesh3d_opaque_pipe.uTreeShadowTex);
		if (s_gl.mesh3d_opaque_pipe.uShadowPass >= 0)
			glUniform1i(s_gl.mesh3d_opaque_pipe.uShadowPass, 0);
		for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
			if (s_mesh3d_counts[m] == 0) continue;
			if (nd_seven_mesh3d_is_opaque((uint16_t)m) && !s_mesh3d_has_fade[m])
				gl_draw_mesh3d_bucket(m);
		}
		gl_flush_cmd_ring();
		glTimerEnd(ND_GPU_PASS_MESH3D_OPAQUE);
	}

	if (any_alpha_c2) {
		s_gl.perf_veg_passes++;
		glTimerBegin(ND_GPU_PASS_MESH3D_ALPHA);
		if (any_opaque_c1) {
			glUseProgram(s_gl.mesh3d_pipe.prog);
			glEnable(GL_BLEND);
		}
		glUniform1i(s_gl.mesh3d_pipe.uShadowPass, 0);
		for (uint32_t m = 1; m < ND_SEVEN_MESH3D_ALLOC_TOTAL; m++) {
			if (s_mesh3d_counts[m] == 0) continue;
			if (!has_opaque_prog || !nd_seven_mesh3d_is_opaque((uint16_t)m) || s_mesh3d_has_fade[m])
				gl_draw_mesh3d_bucket(m);
		}
		gl_flush_cmd_ring();
		glTimerEnd(ND_GPU_PASS_MESH3D_ALPHA);
	}

	s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;

	glStencilMask(0xFF);
	glDisable(GL_STENCIL_TEST);
	if (s_gl.mesh3d_vao) {
		glBindVertexArray(0);
	} else {
		for (GLuint a = 1; a < 11; a++) {
			if (a >= 3) glVertexAttribDivisor(a, 0);
			glDisableVertexAttribArray(a);
		}
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}
}

void gl_mesh3d_reset_frame_state(void)
{
	s_mesh3d_frame_n = 0;
	s_mesh3d_frame_sun_sh = false;
	s_mesh3d_frame_lamb_sh = false;
	s_gl.mob_actor_count = 0;
	s_mob_shadow_done = false;
	s_mob_color_done = false;
}

void nd_seven_gl_flush_mesh3d(void)
{
	uint32_t mesh3d_n = s_mesh3d_frame_n;
	bool sun_sh = s_mesh3d_frame_sun_sh;
	bool lamb_sh = s_mesh3d_frame_lamb_sh;
	s_mesh3d_frame_n = 0;
	s_mesh3d_frame_sun_sh = false;
	s_mesh3d_frame_lamb_sh = false;

	if (mesh3d_n == 0 || !s_gl.initialized || !s_gl.pipelines_ready || !s_gl.mesh3d_pipe.prog)
		return;

	s_gl.perf_bb_flushes++;
	if (!s_gl.gpu_hiz_built && s_gl.scene_ok && s_gl.hiz_valid &&
	    !(mesh3d_n <= 2u && s_gl.cur_dist > 2500.0f)) {
		(void)gl_build_hiz_pyramid();
	}

	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;
	float space_t = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 12000.0f) / 40000.0f));
	s_gl.perf_mesh3d_count += mesh3d_n;
	flush_mesh3d_staging(mesh3d_n, bb_sea_level, space_t, sun_sh, lamb_sh);
}

void nd_seven_gl_submit_mesh3d(const nd_scene_mesh3d_t *items, uint32_t count)
{
	if (!items || count == 0)
		return;
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.mesh3d_pipe.prog)
		return;

	float det_scale = nd_seven_get_detail_scale();
	bool emit_shadows = (s_gl.cur_dist < 5000.0f * det_scale);
	bool emit_grass_shadows = (s_gl.cur_dist < 1800.0f * det_scale);
	bool emit_lamb_shadows = (s_lamb_shadow_light[3] > 0.01f && s_gl.cur_dist < 3800.0f * det_scale);
	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;
	const nd_veg_stratum_t st_meadow = nd_veg_stratum_scaled(ND_VEG_STRATUM_MEADOW, det_scale);
	const nd_veg_stratum_t st_under  = nd_veg_stratum_scaled(ND_VEG_STRATUM_UNDERSTORY, det_scale);
	const nd_veg_stratum_t st_canopy = nd_veg_stratum_scaled(ND_VEG_STRATUM_CANOPY_TREE, det_scale);
	bool imp_ready = (s_gl.impostor_atlas_ready && s_gl.impostor_pipe.prog != 0);

	for (uint32_t i = 0; i < count; i++) {
		const nd_scene_mesh3d_t *m = &items[i];
		if (m->mesh_id == 0u || m->mesh_id >= ND_SEVEN_MESH3D_ALLOC_TOTAL)
			continue;

		float inst_a = (float)(m->tint_rgba & 0xFFu) * (1.0f / 255.0f);
		if (inst_a < 0.015f)
			continue;

		float dx_m = m->wx - s_gl.cur_eye_wx;
		float dy_m = m->wy - s_gl.cur_eye_wy;
		float dz_m = (m->wz + 0.5f * m->height) - s_gl.cur_eye_wz;
		float d_m = sqrtf(dx_m * dx_m + dy_m * dy_m + dz_m * dz_m);

		bool is_grass = (m->style == ND_BB_STYLE_GRASS);
		bool is_tall_tree = (m->flags & ND_SCENE_M3D_TALL_TREE) != 0u;

		uint16_t active_mid = m->mesh_id;
		uint16_t secondary_mid = 0u;
		const nd_mesh3d_slice_t *m3d_slice = NULL;
		const nd_mesh3d_slice_t *m3d_sec_slice = NULL;
		bool is_mesh3d = false;
		float lod_mesh_keep = 1.0f;
		float primary_tint_a = inst_a;
		float secondary_tint_a = 1.0f;
		bool override_primary_a = false;
		bool override_secondary_a = false;

		int plant_sp = is_tall_tree ? nd_seven_mesh3d_plant_species(m->mesh_id) : -1;
		unsigned plant_big = (plant_sp >= 0) ? nd_seven_mesh3d_plant_is_big(m->mesh_id) : 1u;
		uint16_t lod1_id = (plant_sp >= 0) ? nd_seven_mesh3d_plant_lod1_id_ex((unsigned)plant_sp, plant_big) : 0u;
		const nd_mesh3d_slice_t *lod1_sl = (lod1_id > 0u) ? nd_seven_mesh3d_slice(lod1_id) : NULL;
		if (lod1_sl && lod1_sl->idx_count == 0u) lod1_sl = NULL;

		if (is_tall_tree && plant_sp >= 0 && (lod1_sl != NULL || imp_ready)) {
			float lod0_lo = st_canopy.mesh_to_imp_lo;
			float lod0_hi = st_canopy.mesh_to_imp_hi;
			float lod1_lo = st_canopy.lod1_lo;
			float lod1_hi = st_canopy.lod1_hi;

			bool emit_imp = false;
			float imp_alpha = inst_a;

			if (d_m <= lod0_hi) {
				m3d_slice = nd_seven_mesh3d_slice(m->mesh_id);
				if (m3d_slice && m3d_slice->idx_count > 0u) {
					active_mid = m->mesh_id;
					is_mesh3d = true;
					if (d_m > lod0_lo) {
						float keep = fmaxf(0.02f, fminf(0.98f, nd_veg_eval_mesh_keep(d_m, lod0_lo, lod0_hi)));
						if (lod1_sl) {
							primary_tint_a = keep * inst_a;
							override_primary_a = true;
							secondary_tint_a = -(1.0f - (1.0f - keep) * inst_a);
							override_secondary_a = true;
							secondary_mid = lod1_id;
							m3d_sec_slice = lod1_sl;
						} else if (imp_ready) {
							primary_tint_a = keep * inst_a;
							override_primary_a = true;
							imp_alpha = -(1.0f - (1.0f - keep) * inst_a);
							emit_imp = true;
						}
					}
				}
			} else if (d_m <= lod1_hi && lod1_sl != NULL) {
				active_mid = lod1_id;
				m3d_slice = lod1_sl;
				is_mesh3d = true;
				if (d_m > lod1_lo && imp_ready) {
					float keep = fmaxf(0.02f, fminf(0.98f, nd_veg_eval_mesh_keep(d_m, lod1_lo, lod1_hi)));
					primary_tint_a = keep * inst_a;
					override_primary_a = true;
					imp_alpha = -(1.0f - (1.0f - keep) * inst_a);
					emit_imp = true;
				}
			} else if (imp_ready) {
				imp_alpha = (inst_a >= 0.995f) ? 1.0f : inst_a;
				emit_imp = true;
			} else if (lod1_sl != NULL) {
				active_mid = lod1_id;
				m3d_slice = lod1_sl;
				primary_tint_a = (inst_a >= 0.995f) ? 1.0f : inst_a;
				override_primary_a = true;
				is_mesh3d = true;
			}

			if (emit_imp) {
				uint32_t ih = (uint32_t)(m->wx * 73.0f) * 0x9E3779B1u ^
				              (uint32_t)(m->wy * 131.0f) * 0x85EBCA77u ^
				              ((uint32_t)m->mesh_id * 0xC2B2AE3Du);
				ih ^= ih >> 16;
				ih *= 0x7FEB352Du;
				ih ^= ih >> 15;
				float imp_yaw = (((float)(ih & 0xFFFFu) * (1.0f / 65535.0f)) - 0.5f) * TWO_PI_F;
				float imp_var = (float)((ih >> 16) & 0xFFu) * (1.0f / 255.0f);
				float imp_anchor[3];
				eval_scene_mesh3d_anchor(m, imp_anchor);
				uint8_t imp_bio = ((m->flags & ND_SCENE_M3D_HAS_BIOME) && m->biome_id <= 18u)
				                  ? m->biome_id : 10u;
				nd_seven_gl_queue_impostor(imp_anchor[0], imp_anchor[1], imp_anchor[2],
				                           m->height, imp_yaw,
				                           (uint8_t)plant_sp, imp_alpha,
				                           imp_bio, imp_var);
				if (!is_mesh3d)
					continue;
			}
		} else {
			const nd_veg_stratum_t *st_m = is_grass ? &st_meadow : (is_tall_tree ? &st_canopy : &st_under);
			if (d_m <= st_m->mesh_to_imp_hi) {
				m3d_slice = nd_seven_mesh3d_slice(m->mesh_id);
				if (m3d_slice && m3d_slice->idx_count > 0u) {
					float keep = nd_veg_eval_mesh_keep(d_m, st_m->mesh_to_imp_lo, st_m->mesh_to_imp_hi);
					if (keep > 0.005f) {
						is_mesh3d = true;
						if (d_m > st_m->mesh_to_imp_lo)
							lod_mesh_keep = fmaxf(0.02f, fminf(0.98f, keep));
					}
				}
			}
		}

		if (!is_mesh3d || !m3d_slice)
			continue;

		bool want_shadow = false;
		bool want_lamb_shadow = false;
		if ((m->tint_rgba & 0xFFu) >= 90u) {
			if (is_grass)
				want_shadow = emit_grass_shadows && (m->width >= 4.0f && m->height >= 4.0f);
			else if (active_mid == m->mesh_id)
				want_shadow = emit_shadows && (m->width >= 8.0f && m->height >= 8.0f);
		}
		if (want_shadow && emit_lamb_shadows) {
			float north_shift = (!is_grass && m->anchor_y > 0.0f) ? (m->anchor_y * 0.5f) : 0.0f;
			float dx_l = m->wx - s_lamb_shadow_light[0];
			float dy_l = (m->wy - north_shift) - s_lamb_shadow_light[1];
			float d2_l = dx_l * dx_l + dy_l * dy_l;
			want_lamb_shadow = (d2_l >= 4.0f && d2_l <= 290.0f * 290.0f);
		}

		uint32_t need = (secondary_mid > 0u && m3d_sec_slice) ? 2u : 1u;
		if (s_mesh3d_frame_n + need > MAX_BB_INSTANCES)
			nd_seven_gl_flush_mesh3d();

		billboard_basis_t basis;
		gl_eval_world_basis(m->wx, m->wy, m->wz, m->height, m->style, m->sway_kind,
		                    &s_gl.cur_pdef, s_gl.cur_origin, &basis);

		if (want_shadow) s_mesh3d_frame_sun_sh = true;
		if (want_lamb_shadow) s_mesh3d_frame_lamb_sh = true;

		s_mesh3d_staging_ids[s_mesh3d_frame_n] = active_mid;
		pack_scene_mesh3d_instance(m, &basis, m3d_slice, want_shadow, want_lamb_shadow,
		                           bb_sea_level, &s_mesh3d_staging[s_mesh3d_frame_n]);
		if (override_primary_a)
			s_mesh3d_staging[s_mesh3d_frame_n].base.tint[3] = primary_tint_a;
		else if (lod_mesh_keep < 0.995f)
			s_mesh3d_staging[s_mesh3d_frame_n].base.tint[3] *= lod_mesh_keep;
		s_mesh3d_frame_n++;

		if (secondary_mid > 0u && m3d_sec_slice) {
			s_mesh3d_staging_ids[s_mesh3d_frame_n] = secondary_mid;
			pack_scene_mesh3d_instance(m, &basis, m3d_sec_slice, false, false,
			                           bb_sea_level, &s_mesh3d_staging[s_mesh3d_frame_n]);
			if (override_secondary_a)
				s_mesh3d_staging[s_mesh3d_frame_n].base.tint[3] = secondary_tint_a;
			s_mesh3d_frame_n++;
		}

		bool can_sub = ((m->flags & ND_SCENE_M3D_CAN_SUBMERGE) != 0u) &&
		               (m->style == ND_BB_STYLE_STANDARD ||
		                m->style == ND_BB_STYLE_MINERAL ||
		                m->style == ND_BB_STYLE_GLOW);
		if (can_sub && bb_sea_level > -900.0f && m->wz < bb_sea_level + 0.15f)
			s_gl.sprites_in_water = true;
	}
}

static void gl_fill_mob_frame(float bb_sea_level, nd_mob_frame_t *out)
{
	memset(out, 0, sizeof(*out));
	memcpy(out->mvp, s_gl.cur_mvp, sizeof(out->mvp));

	bool ts_active = (s_gl.tree_shadow_ready && s_gl.tree_shadow_read_valid &&
	                  s_gl.tree_shadow_active > 0.001f);
	if (ts_active) {
		memcpy(out->shadow_vp, s_gl.tree_shadow_read_vp, sizeof(out->shadow_vp));
		out->shadow_origin[0] = s_gl.tree_shadow_read_origin[0];
		out->shadow_origin[1] = s_gl.tree_shadow_read_origin[1];
		out->shadow_origin[2] = s_gl.tree_shadow_read_origin[2];
		out->shadow_active = 1u;
	}
	out->shadow_tex_unit = 12u;

	out->cam_pos[0] = s_gl.cur_eye[0];
	out->cam_pos[1] = s_gl.cur_eye[1];
	out->cam_pos[2] = s_gl.cur_eye[2];
	out->sun_dir[0] = s_gl.cur_sun_dir[0];
	out->sun_dir[1] = s_gl.cur_sun_dir[1];
	out->sun_dir[2] = s_gl.cur_sun_dir[2];
	out->moon_dir[0] = s_gl.cur_moon_dir[0];
	out->moon_dir[1] = s_gl.cur_moon_dir[1];
	out->moon_dir[2] = s_gl.cur_moon_dir[2];

	float space_t = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 12000.0f) / 40000.0f));
	float fog_scale = 1.0f + space_t * 250.0f;
	out->sky_col[0] = 0.55f * (1.0f - space_t) + 0.002f * space_t;
	out->sky_col[1] = 0.70f * (1.0f - space_t) + 0.003f * space_t;
	out->sky_col[2] = 0.85f * (1.0f - space_t) + 0.006f * space_t;
	out->atmo_intensity = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 1200.0f) / 8000.0f));

	float near_fog_start = s_gl.cur_dist * 1.5f;
	float near_fog_end   = s_gl.cur_dist * 4.0f;
	float far_fog_start  = fmaxf(near_fog_start, 220000.0f) * fog_scale;
	float far_fog_end    = fmaxf(near_fog_end,   680000.0f) * fog_scale;
	float fog_blend      = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 1200.0f) / 1200.0f));
	out->fog_start = near_fog_start + (far_fog_start - near_fog_start) * fog_blend;
	out->fog_end   = near_fog_end + (far_fog_end - near_fog_end) * fog_blend;

	out->east[0]  = s_gl.cur_E[0]; out->east[1]  = s_gl.cur_E[1]; out->east[2]  = s_gl.cur_E[2];
	out->south[0] = s_gl.cur_S[0]; out->south[1] = s_gl.cur_S[1]; out->south[2] = s_gl.cur_S[2];
	out->up[0]    = s_gl.cur_N[0]; out->up[1]    = s_gl.cur_N[1]; out->up[2]    = s_gl.cur_N[2];

	out->owner_light[0] = s_gl.cur_lamb_light[0];
	out->owner_light[1] = s_gl.cur_lamb_light[1];
	out->owner_light[2] = s_gl.cur_lamb_light[2];
	out->owner_light[3] = s_gl.cur_lamb_light[3];

	out->sea_level = bb_sea_level;
	out->time_s = s_gl.cur_anim_time;
}

void nd_seven_gl_submit_mob_actors(const nd_mob_actor_in_t *actors, uint32_t count, float dt)
{
	if (!actors || count == 0) {
		s_gl.mob_actor_count = 0;
		s_mob_shadow_done = true;
		s_mob_color_done = true;
		return;
	}
	if (count > ND_MOB_GL_MAX_ACTORS)
		count = ND_MOB_GL_MAX_ACTORS;

	static nd_mob_actor_in_t s_staged_mobs[ND_MOB_GL_MAX_ACTORS];
	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;
	bool has_chunks = (nd_seven_get_chunk_sys() != NULL);

	for (uint32_t i = 0; i < count; i++) {
		nd_mob_actor_in_t *a = &s_staged_mobs[i];
		*a = actors[i];

		double pos_d[3];
		float E[3], S[3], N[3];
		torus_frame_double((double)a->world_x, (double)a->world_y, (double)a->world_z,
		                   &s_gl.cur_pdef, pos_d, E, S, N);
		a->rel_x = (float)(pos_d[0] - s_gl.cur_origin[0]);
		a->rel_y = (float)(pos_d[1] - s_gl.cur_origin[1]);
		a->rel_z = (float)(pos_d[2] - s_gl.cur_origin[2]);

		float gx = a->ground_gx;
		float gy = a->ground_gy;
		if (has_chunks && (a->flags & (ND_MOB_ACT_AIRBORNE | ND_MOB_ACT_IN_WATER)) == 0u) {
			const float step = 16.0f;
			float dz_e = shadow_corner_terrain_dz(a->world_x + step, a->world_y, a->world_z, step, 0.0f);
			float dz_w = shadow_corner_terrain_dz(a->world_x - step, a->world_y, a->world_z, -step, 0.0f);
			float dz_s = shadow_corner_terrain_dz(a->world_x, a->world_y + step, a->world_z, 0.0f, step);
			float dz_n = shadow_corner_terrain_dz(a->world_x, a->world_y - step, a->world_z, 0.0f, -step);
			gx = (dz_e - dz_w) * (0.5f / step);
			gy = (dz_s - dz_n) * (0.5f / step);
			a->ground_gx = gx;
			a->ground_gy = gy;
		}
		if ((a->flags & (ND_MOB_ACT_LOCAL_PLAYER | ND_MOB_ACT_HAS_ANIM_PARAMS)) ==
		    (ND_MOB_ACT_LOCAL_PLAYER | ND_MOB_ACT_HAS_ANIM_PARAMS)) {
			nd_seven_fill_player_anim(gx, gy, &a->anim);
		}
		if ((a->flags & ND_MOB_ACT_IN_WATER) != 0u ||
		    (bb_sea_level > -900.0f && a->world_z < bb_sea_level + 0.15f)) {
			s_gl.sprites_in_water = true;
		}
	}

	(void)nd_mob_gl_register_mem();
	if (nd_mob_gl_sync(s_staged_mobs, count, dt) >= 0) {
		s_gl.mob_actor_count = count;
		s_mob_shadow_done = false;
		s_mob_color_done = false;
	} else {
		s_gl.mob_actor_count = 0;
		s_mob_shadow_done = true;
		s_mob_color_done = true;
	}
}

void gl_finish_mobs_and_shadows(float bb_sea_level)
{
	if (s_gl.mob_actor_count > 0) {
		if (!s_mob_shadow_done && s_gl.tree_shadow_ready &&
		    !s_gl.tree_shadow_skip_write && s_gl.cur_dist < 2300.0f) {
			glTimerBegin(ND_GPU_PASS_TREE_SHADOW);
			int write_idx = 1 - s_gl.tree_shadow_read_idx;
			GLuint dummy = gl_ensure_tree_shadow_dummy();
			glActiveTexture(GL_TEXTURE0 + 12);
			glBindTexture(GL_TEXTURE_2D, dummy);
			glActiveTexture(GL_TEXTURE0);
			glBindFramebuffer(GL_FRAMEBUFFER, s_gl.tree_shadow_fbo[write_idx]);
			glViewport(0, 0, ND_TREE_SHADOW_RES, ND_TREE_SHADOW_RES);
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
			glDisable(GL_BLEND);
			glDisable(GL_STENCIL_TEST);
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_TRUE);
			if (s_gl.terr_shadow_q_count > 0)
				gl_flush_terrain_shadows_to_fbo();
			gl_draw_mob_shadow_pass(bb_sea_level);
			glTimerEnd(ND_GPU_PASS_TREE_SHADOW);
			s_gl.tree_shadow_write_draws = true;
			gl_bind_scene_target();
		}
		if (!s_mob_color_done) {
			nd_mob_frame_t mf;
			gl_fill_mob_frame(bb_sea_level, &mf);
			gl_bind_tree_shadow_read(-1);
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_TRUE);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glDisable(GL_BLEND);
			glEnable(GL_STENCIL_TEST);
			glStencilMask(0x09);
			glStencilFunc(GL_ALWAYS, 0x01, 0x09);
			glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
			(void)nd_mob_gl_draw_color(&mf);
			gl_restore_noise_lut_units();
			glStencilMask(0xFF);
			glDisable(GL_STENCIL_TEST);
			s_mob_color_done = true;
			s_gl.res_depth_valid = false;
			s_gl.res_color_valid = false;
			s_gl.perf_mesh3d_count += s_gl.mob_actor_count;
		}
	}

	if (s_gl.terr_shadow_q_count > 0 && s_gl.tree_shadow_ready &&
	    !s_gl.tree_shadow_skip_write && s_gl.cur_dist < 2300.0f) {
		glTimerBegin(ND_GPU_PASS_TREE_SHADOW);
		int write_idx = 1 - s_gl.tree_shadow_read_idx;
		GLuint dummy = gl_ensure_tree_shadow_dummy();
		glActiveTexture(GL_TEXTURE0 + 12);
		glBindTexture(GL_TEXTURE_2D, dummy);
		glActiveTexture(GL_TEXTURE0);
		glBindFramebuffer(GL_FRAMEBUFFER, s_gl.tree_shadow_fbo[write_idx]);
		glViewport(0, 0, ND_TREE_SHADOW_RES, ND_TREE_SHADOW_RES);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glDisable(GL_BLEND);
		glDisable(GL_STENCIL_TEST);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_TRUE);
		gl_flush_terrain_shadows_to_fbo();
		glTimerEnd(ND_GPU_PASS_TREE_SHADOW);
		s_gl.tree_shadow_write_draws = true;
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
		gl_bind_scene_target();
	}
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
}
