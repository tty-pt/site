/*
 * nd_seven_gl_core.c — WebGL2 Core State, Frame UBO, Static Grids, Async Boot & Sky/Frame Lifecycle.
 */

#include "nd_seven_gl_internal.h"
#include <nd/mob-gl.h>
#include <ttypt/stl_job.h>
#include "nd_seven_jobs.h"
#include <time.h>
#ifndef __wasm__
#include <unistd.h>
#endif

nd_seven_gl_state_t s_gl;

static double gl_now_ms(void)
{
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0.0;
	return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void create_static_grid(int quads, float *uv_buf, uint16_t *idx_buf,
                               GLuint *out_vbo, GLuint *out_ibo)
{
	int verts = quads + 1;
	int base_verts = verts * verts;
	for (int y = 0; y < verts; y++) {
		for (int x = 0; x < verts; x++) {
			int idx = (y * verts + x) * 2;
			uv_buf[idx]     = (float)x / (float)quads;
			uv_buf[idx + 1] = (float)y / (float)quads;
		}
	}

	/* ar_mat4_lookat_lh has det = -1, which reflects right-handed world space into screen space.
	 * Wind interior quads so (+tanU, +tanV) maps CCW on screen (matching the CCW perimeter skirts),
	 * allowing default GL_CULL_FACE (GL_BACK, GL_CCW) for terrain and water passes. */
	int i_idx = 0;
	for (int y = 0; y < quads; y++) {
		for (int x = 0; x < quads; x++) {
			uint16_t i0 = (uint16_t)(y * verts + x);
			uint16_t i1 = (uint16_t)(i0 + 1);
			uint16_t i2 = (uint16_t)((y + 1) * verts + x);
			uint16_t i3 = (uint16_t)(i2 + 1);

			if ((x + y) & 1) {
				idx_buf[i_idx++] = i0;
				idx_buf[i_idx++] = i3;
				idx_buf[i_idx++] = i1;
				idx_buf[i_idx++] = i0;
				idx_buf[i_idx++] = i2;
				idx_buf[i_idx++] = i3;
			} else {
				idx_buf[i_idx++] = i0;
				idx_buf[i_idx++] = i2;
				idx_buf[i_idx++] = i1;
				idx_buf[i_idx++] = i1;
				idx_buf[i_idx++] = i2;
				idx_buf[i_idx++] = i3;
			}
		}
	}

	/* Append perimeter skirt vertices (u shifted by -2.0f) to seal any 2:1 LOD T-junctions */
	int s_vert = base_verts;
	for (int e = 0; e < 4; e++) {
		int e_base = s_vert;
		for (int k = 0; k <= quads; k++) {
			int bx = (e == 0) ? k : ((e == 1) ? quads : ((e == 2) ? (quads - k) : 0));
			int by = (e == 0) ? 0 : ((e == 1) ? k : ((e == 2) ? quads : (quads - k)));
			uv_buf[s_vert * 2]     = ((float)bx / (float)quads) - 2.0f;
			uv_buf[s_vert * 2 + 1] = (float)by / (float)quads;
			s_vert++;
		}
		for (int k = 0; k < quads; k++) {
			int bx0 = (e == 0) ? k : ((e == 1) ? quads : ((e == 2) ? (quads - k) : 0));
			int by0 = (e == 0) ? 0 : ((e == 1) ? k : ((e == 2) ? quads : (quads - k)));
			int bx1 = (e == 0) ? (k + 1) : ((e == 1) ? quads : ((e == 2) ? (quads - k - 1) : 0));
			int by1 = (e == 0) ? 0 : ((e == 1) ? (k + 1) : ((e == 2) ? quads : (quads - k - 1)));
			uint16_t t0 = (uint16_t)(by0 * verts + bx0);
			uint16_t t1 = (uint16_t)(by1 * verts + bx1);
			uint16_t b0 = (uint16_t)(e_base + k);
			uint16_t b1 = (uint16_t)(e_base + k + 1);
			idx_buf[i_idx++] = t0;
			idx_buf[i_idx++] = t1;
			idx_buf[i_idx++] = b0;
			idx_buf[i_idx++] = t1;
			idx_buf[i_idx++] = b1;
			idx_buf[i_idx++] = b0;
		}
	}

	*out_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, *out_vbo);
	glBufferData(GL_ARRAY_BUFFER, uv_buf, (GLsizei)((size_t)s_vert * 2 * sizeof(float)), GL_STATIC_DRAW);

	*out_ibo = glCreateBuffer();
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, *out_ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx_buf, (GLsizei)((size_t)i_idx * sizeof(uint16_t)), GL_STATIC_DRAW);
}

void init_grid_buffers(void)
{
	static float grid_uv_scratch[(GL_TOTAL_VERTS_HI + 4 * (GL_GRID_QUADS_HI + 1)) * 2];
	static uint16_t indices_scratch[GL_TOTAL_INDICES_HI + 4 * GL_GRID_QUADS_HI * 6];

	create_static_grid(GL_GRID_QUADS_MACRO, grid_uv_scratch, indices_scratch, &s_gl.grid_vbo_macro, &s_gl.grid_ibo_macro);
	create_static_grid(GL_GRID_QUADS_LO, grid_uv_scratch, indices_scratch, &s_gl.grid_vbo, &s_gl.grid_ibo);
	create_static_grid(GL_GRID_QUADS_HI, grid_uv_scratch, indices_scratch, &s_gl.grid_vbo_hi, &s_gl.grid_ibo_hi);
	nd_seven_gl_init_grass_mesh();

	/* Sub-Phase 6D / Phase 0: Instanced terrain chunk VBO (64 B/chunk) + 3 pre-configured terrain grid VAOs */
	s_gl.terr_inst_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.terr_inst_vbo);
	glBufferData(GL_ARRAY_BUFFER, NULL, MAX_TERR_DRAW_QUEUE * sizeof(gl_chunk_inst_t), GL_DYNAMIC_DRAW);
	{
		static const gl_chunk_inst_t k_init_inst = {
			{ 0.0f, 0.0f, 64.0f, 64.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f },
			{ -999.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 0.0f }
		};
		glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(k_init_inst), &k_init_inst);
		const GLuint vbos[3] = { s_gl.grid_vbo_macro, s_gl.grid_vbo, s_gl.grid_vbo_hi };
		const GLuint ibos[3] = { s_gl.grid_ibo_macro, s_gl.grid_ibo, s_gl.grid_ibo_hi };
		for (int lod = 0; lod < 3; lod++) {
			s_gl.grid_vao_arr[lod] = glCreateVertexArray();
			if (s_gl.grid_vao_arr[lod]) {
				glBindVertexArray(s_gl.grid_vao_arr[lod]);
				glBindBuffer(GL_ARRAY_BUFFER, vbos[lod]);
				glEnableVertexAttribArray(0);
				glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, 0);
				glVertexAttribDivisor(0, 0);
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibos[lod]);
				glBindBuffer(GL_ARRAY_BUFFER, s_gl.terr_inst_vbo);
				for (GLuint a = 0; a < 4; a++) {
					glEnableVertexAttribArray(1 + a);
					glVertexAttribPointer(1 + a, 4, GL_FLOAT, GL_FALSE, sizeof(gl_chunk_inst_t), (size_t)(a * 16));
					glVertexAttribDivisor(1 + a, 1);
				}
			}
		}
		glBindVertexArray(0);
	}

	s_gl.bb_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.bb_vbo);
	glBufferData(GL_ARRAY_BUFFER, NULL, MAX_BB_INSTANCES * sizeof(nd_seven_gl_bb_inst_t), GL_DYNAMIC_DRAW);

	s_gl.mesh3d_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
	glBufferData(GL_ARRAY_BUFFER, NULL,
	             (GLsizei)((size_t)ND_SEVEN_MESH3D_GPU_VERTS * sizeof(nd_mesh3d_vert_t)),
	             GL_STATIC_DRAW);

	s_gl.mesh3d_ibo = glCreateBuffer();
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, NULL,
	             (GLsizei)((size_t)ND_SEVEN_MESH3D_GPU_INDICES * sizeof(uint32_t)),
	             GL_STATIC_DRAW);

	if (nd_seven_mesh3d_is_ready()) {
		uint32_t m3d_vcnt = 0, m3d_icnt = 0;
		const nd_mesh3d_vert_t *m3d_verts = nd_seven_mesh3d_verts(&m3d_vcnt);
		const uint32_t *m3d_idx = nd_seven_mesh3d_indices(&m3d_icnt);
		if (m3d_vcnt > 0u) {
			glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
			glBufferSubData(GL_ARRAY_BUFFER, 0,
			                (size_t)m3d_vcnt * sizeof(nd_mesh3d_vert_t), m3d_verts);
		}
		if (m3d_icnt > 0u) {
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);
			glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0,
			                (size_t)m3d_icnt * sizeof(uint32_t), m3d_idx);
		}
		s_gl.mesh3d_done_mask = 0xFFu;
	} else {
		nd_seven_mesh3d_begin_async();
		s_gl.mesh3d_done_mask = 0u;
	}

	s_gl.mesh3d_inst_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_inst_vbo);
	glBufferData(GL_ARRAY_BUFFER, NULL, MAX_BB_INSTANCES * sizeof(gl_mesh3d_inst_t), GL_DYNAMIC_DRAW);

	/* Sub-Phase 6D: Pre-configured VAO for 3D instanced meshes (locations 0..2 + 3..10) */
	s_gl.mesh3d_vao = glCreateVertexArray();
	if (s_gl.mesh3d_vao) {
		glBindVertexArray(s_gl.mesh3d_vao);
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
		for (GLuint a = 0; a < 3; a++) {
			glEnableVertexAttribArray(a);
			glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE, sizeof(nd_mesh3d_vert_t), (size_t)(a * 16));
			glVertexAttribDivisor(a, 0);
		}
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_inst_vbo);
		for (GLuint a = 0; a < 8; a++) {
			glEnableVertexAttribArray(3 + a);
			glVertexAttribPointer(3 + a, 4, GL_FLOAT, GL_FALSE, sizeof(gl_mesh3d_inst_t), (size_t)(a * 16));
			glVertexAttribDivisor(3 + a, 1);
		}
		glBindVertexArray(0);
	}

	/* Phase 4B.4: Upload 1x1 neutral placeholders at init; bake full procedural
	 * atlases incrementally over the first 3 frames to eliminate startup stall. */
	{
		static const uint8_t k_neut_alb[4]  = { 128, 128, 128, 255 };
		static const uint8_t k_neut_norm[4] = { 128, 128, 255, 255 };
		struct { GLuint *tex; GLenum unit; GLenum wrap; const uint8_t *px; } ph[8] = {
			{ &s_gl.fol_atlas_tex,      GL_TEXTURE0 + 3,  GL_CLAMP_TO_EDGE, k_neut_alb  },
			{ &s_gl.fol_atlas_norm_tex, GL_TEXTURE0 + 4,  GL_CLAMP_TO_EDGE, k_neut_norm },
			{ &s_gl.fol_grass_tex,      GL_TEXTURE0 + 5,  GL_CLAMP_TO_EDGE, k_neut_alb  },
			{ &s_gl.fol_grass_norm_tex, GL_TEXTURE0 + 6,  GL_CLAMP_TO_EDGE, k_neut_norm },
			{ &s_gl.fol_bark_tex,       GL_TEXTURE0 + 8,  GL_REPEAT,        k_neut_alb  },
			{ &s_gl.fol_bark_norm_tex,  GL_TEXTURE0 + 9,  GL_REPEAT,        k_neut_norm },
			{ &s_gl.terr_detail_tex,    GL_TEXTURE0 + 10, GL_REPEAT,        k_neut_alb  },
			{ &s_gl.terr_norm_tex,      GL_TEXTURE0 + 11, GL_REPEAT,        k_neut_norm }
		};
		for (int i = 0; i < 8; i++) {
			if (!*ph[i].tex) {
				*ph[i].tex = glCreateTexture();
				glActiveTexture(ph[i].unit);
				glBindTexture(GL_TEXTURE_2D, *ph[i].tex);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)ph[i].wrap);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)ph[i].wrap);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, ph[i].px);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
		}
		glActiveTexture(GL_TEXTURE0);
		s_gl.atlas_bake_stage = 0;
	}

	/* Phase 4C.1: Persistent WebGL2 std140 Frame-Global UBO (binding 0) & Surface UBO (binding 1) */
	s_gl.frame_ubo = glCreateBuffer();
	glBindBuffer(GL_UNIFORM_BUFFER, s_gl.frame_ubo);
	glBufferData(GL_UNIFORM_BUFFER, NULL, sizeof(nd_frame_ubo_t), GL_DYNAMIC_DRAW);
	glBindBufferBase(GL_UNIFORM_BUFFER, 0, s_gl.frame_ubo);
	s_gl.surf_ubo = glCreateBuffer();
	glBindBuffer(GL_UNIFORM_BUFFER, s_gl.surf_ubo);
	glBufferData(GL_UNIFORM_BUFFER, NULL, sizeof(nd_surf_ubo_t), GL_DYNAMIC_DRAW);
	glBindBufferBase(GL_UNIFORM_BUFFER, 1, s_gl.surf_ubo);
	glBindBuffer(GL_UNIFORM_BUFFER, 0);

	/* Phase 4C.2: Flat uint32 WebGL command ring buffer */
	s_gl.cmd_buf.words = s_gl.cmd_words;
	s_gl.cmd_buf.cap = (uint32_t)(sizeof(s_gl.cmd_words) / sizeof(s_gl.cmd_words[0]));
	s_gl.cmd_buf.len = 0u;
}

static void gl_upload_prebuilt_atlas2d(GLuint *tex, GLenum unit, GLenum wrap,
                                       int aniso, int w, int h, int mip_levels,
                                       const uint8_t *mip_chain)
{
	if (!*tex)
		*tex = glCreateTexture();
	glActiveTexture(unit);
	glBindTexture(GL_TEXTURE_2D, *tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, mip_levels - 1);
	if (aniso > 1)
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	int cw = w, ch = h;
	const uint8_t *p = mip_chain;
	for (int mip = 0; mip < mip_levels; mip++) {
		glTexImage2D(GL_TEXTURE_2D, mip, GL_RGBA8, cw, ch, 0, GL_RGBA, GL_UNSIGNED_BYTE, p);
		p += (size_t)cw * (size_t)ch * 4u;
		cw = (cw > 1) ? (cw >> 1) : 1;
		ch = (ch > 1) ? (ch >> 1) : 1;
	}
	glBindTexture(GL_TEXTURE_2D, 0);
}

void gl_bind_frame_ubo_prog(GLuint prog)
{
	GLuint idx = glGetUniformBlockIndex(prog, "NdFrameUBO", 10);
	if (idx != GL_INVALID_INDEX)
		glUniformBlockBinding(prog, idx, 0);
	GLuint sidx = glGetUniformBlockIndex(prog, "NdSurfUBO", 9);
	if (sidx != GL_INVALID_INDEX)
		glUniformBlockBinding(prog, sidx, 1);
}

void gl_upload_frame_ubo(void)
{
	if (!s_gl.frame_ubo)
		return;
	nd_frame_ubo_t ubo;
	memset(&ubo, 0, sizeof(ubo));
	memcpy(ubo.uMVP, s_gl.cur_mvp, sizeof(ubo.uMVP));

	bool ts_active = (s_gl.tree_shadow_ready && s_gl.tree_shadow_read_valid &&
	                  s_gl.tree_shadow_active > 0.001f);
	if (ts_active) {
		memcpy(ubo.uTreeShadowVP, s_gl.tree_shadow_read_vp, sizeof(ubo.uTreeShadowVP));
		ubo.uTreeShadowOrigin[0] = s_gl.tree_shadow_read_origin[0];
		ubo.uTreeShadowOrigin[1] = s_gl.tree_shadow_read_origin[1];
		ubo.uTreeShadowOrigin[2] = s_gl.tree_shadow_read_origin[2];
		ubo.uTreeShadowActive = s_gl.tree_shadow_active;
	}

	ubo.uRefTrig[0] = s_gl.cur_ref_trig[0];
	ubo.uRefTrig[1] = s_gl.cur_ref_trig[1];
	ubo.uRefTrig[2] = s_gl.cur_ref_trig[2];
	ubo.uRefTrig[3] = s_gl.cur_ref_trig[3];

	ubo.uLambLight[0] = s_gl.cur_lamb_light[0];
	ubo.uLambLight[1] = s_gl.cur_lamb_light[1];
	ubo.uLambLight[2] = s_gl.cur_lamb_light[2];
	ubo.uLambLight[3] = s_gl.cur_lamb_light[3];

	ubo.uCameraPos[0] = s_gl.cur_eye[0];
	ubo.uCameraPos[1] = s_gl.cur_eye[1];
	ubo.uCameraPos[2] = s_gl.cur_eye[2];
	ubo.uAnimTime = s_gl.cur_anim_time;

	nd_cloud_deck_t deck = nd_seven_gl_cloud_deck();
	nd_atmo_regime_t reg = nd_seven_gl_atmo_regime();
	float space_t = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - reg.space_start) / reg.space_span));
	float fog_scale = 1.0f + space_t * 250.0f;
	ubo.uSkyColor[0] = 0.55f * (1.0f - space_t) + 0.002f * space_t;
	ubo.uSkyColor[1] = 0.70f * (1.0f - space_t) + 0.003f * space_t;
	ubo.uSkyColor[2] = 0.85f * (1.0f - space_t) + 0.006f * space_t;
	ubo.uAtmoIntensity = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 1200.0f) / 8000.0f));

	/* Planetary aerial perspective visibility (220k..680k wu) once uAtmoIntensity engages,
	 * preserving close-range grass fog (cur_dist <= 1200) while keeping mid/far forested hills
	 * and distant mountain ridges legible across the full 520k wu FAR_FOREST horizon. */
	float near_fog_start = s_gl.cur_dist * 1.5f;
	float near_fog_end   = s_gl.cur_dist * 4.0f;
	float far_fog_start  = fmaxf(near_fog_start, 220000.0f) * fog_scale;
	float far_fog_end    = fmaxf(near_fog_end,   680000.0f) * fog_scale;
	float fog_blend      = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - 1200.0f) / 1200.0f));

	ubo.uSunDir[0] = s_gl.cur_sun_dir[0];
	ubo.uSunDir[1] = s_gl.cur_sun_dir[1];
	ubo.uSunDir[2] = s_gl.cur_sun_dir[2];
	ubo.uFogStart = near_fog_start + (far_fog_start - near_fog_start) * fog_blend;

	ubo.uMoonDir[0] = s_gl.cur_moon_dir[0];
	ubo.uMoonDir[1] = s_gl.cur_moon_dir[1];
	ubo.uMoonDir[2] = s_gl.cur_moon_dir[2];
	ubo.uFogEnd = near_fog_end + (far_fog_end - near_fog_end) * fog_blend;

	if (s_gl.csm_valid) {
		ubo.uCsm[0] = s_gl.csm_win.cx;
		ubo.uCsm[1] = s_gl.csm_win.cy;
		ubo.uCsm[2] = s_gl.csm_win.half;
	} else if (nd_seven_get_cloud_quality() <= ND_CLOUD_QUALITY_LOW) {
		ubo.uCsm[2] = -2.0f;
	} else if (s_gl.csm_clear_sky) {
		ubo.uCsm[2] = -1.0f;
	}
	ubo.uBaseSeaLevel = s_gl.cur_base_sea_level;

	nd_planet_scale_t pscale = nd_field_get_planet_scale();
	ubo.uWorldDim[0] = (float)pscale.world_w_wu;
	ubo.uWorldDim[1] = (float)pscale.world_h_wu;
	ubo.uCamDist = s_gl.cur_dist;
	int q = nd_seven_get_quality_preset();
	ubo.uTerrFastDist = (q == ND_QUALITY_LOW) ? 240.0f
	                  : ((q == ND_QUALITY_MEDIUM) ? 360.0f : 520.0f);
	ubo.uPlanetMetric[0] = pscale.wu_per_meter;
	ubo.uPlanetMetric[1] = (float)pscale.max_elev_wu;
	ubo.uPlanetMetric[2] = pscale.snowline_base_wu;
	ubo.uPlanetMetric[3] = pscale.cloud_lcl_wu;
	if (s_gl.terr_horizon_valid) {
		ubo.uTerrHoriz0[0] = s_gl.terr_horizon_rings[0].cx;
		ubo.uTerrHoriz0[1] = s_gl.terr_horizon_rings[0].cy;
		ubo.uTerrHoriz0[2] = s_gl.terr_horizon_rings[0].half_wu;
		ubo.uTerrHoriz0[3] = s_gl.terr_horizon_rings[0].base_z_wu;
		ubo.uTerrHoriz1[0] = s_gl.terr_horizon_rings[1].cx;
		ubo.uTerrHoriz1[1] = s_gl.terr_horizon_rings[1].cy;
		ubo.uTerrHoriz1[2] = s_gl.terr_horizon_rings[1].half_wu;
		ubo.uTerrHoriz1[3] = s_gl.terr_horizon_rings[1].base_z_wu;
	}
	ubo.uCloudDeck[0] = deck.z_bot;
	ubo.uCloudDeck[1] = deck.z_top;
	ubo.uCloudDeck[2] = deck.thickness;
	ubo.uCloudDeck[3] = deck.cirrus_z;
	ubo.uAtmoRegime[0] = reg.space_start;
	ubo.uAtmoRegime[1] = reg.space_span;
	ubo.uAtmoRegime[2] = reg.limb_start;
	ubo.uAtmoRegime[3] = reg.limb_end;

	glBindBuffer(GL_UNIFORM_BUFFER, s_gl.frame_ubo);
	glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(ubo), &ubo);
}

void gl_init_noise_lut_placeholders(void)
{
	static const uint8_t k_neutral[4] = { 128u, 128u, 128u, 128u };
	if (!s_gl.noise2d_tex) {
		s_gl.noise2d_tex = glCreateTexture();
		glActiveTexture(GL_TEXTURE0 + 13);
		glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, k_neutral);
	}
	if (!s_gl.noise3d_tex) {
		s_gl.noise3d_tex = glCreateTexture();
		glActiveTexture(GL_TEXTURE0 + 14);
		glBindTexture(GL_TEXTURE_3D, s_gl.noise3d_tex);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, 0);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, k_neutral);
	}
	if (!s_gl.cloud_shape3d_tex) {
		s_gl.cloud_shape3d_tex = glCreateTexture();
		glActiveTexture(GL_TEXTURE0 + 15);
		glBindTexture(GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, 0);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 1, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, k_neutral);
	}
	s_gl.noise_lut_stage = 0;
	glActiveTexture(GL_TEXTURE0);
}

static uint8_t *gl_ensure_job_scratch(uint32_t need)
{
	if (s_gl.job_scratch_cap >= need && s_gl.job_scratch_buf)
		return s_gl.job_scratch_buf;
	uint8_t *nb = (uint8_t *)realloc(s_gl.job_scratch_buf, need);
	if (!nb)
		return NULL;
	s_gl.job_scratch_buf = nb;
	s_gl.job_scratch_cap = need;
	return nb;
}

static bool gl_boot_jobs_complete(void)
{
	return (s_gl.noise_done_mask == 0x7u &&
	        s_gl.atlas_done_mask == 0xFu &&
	        s_gl.mesh3d_done_mask == 0xFFu &&
	        s_gl.mob_tile_done_mask == 0xFFFFu);
}

static void gl_maybe_shrink_job_scratch(void)
{
	if (!gl_boot_jobs_complete())
		return;
	if (s_gl.job_scratch_buf && s_gl.job_scratch_cap > (uint32_t)sizeof(nd_job_horizon_out_t)) {
		free(s_gl.job_scratch_buf);
		s_gl.job_scratch_buf = NULL;
		s_gl.job_scratch_cap = 0u;
	}
}

void gl_submit_boot_jobs(void)
{
	if (s_gl.boot_jobs_submitted)
		return;
	s_gl.boot_jobs_submitted = true;

	/* Submit essential Frame-1 boot jobs Longest-Processing-Time-First (LPT) so the
	 * heaviest procedural 2D atlases (especially foliage) start immediately on tick 0
	 * while the remaining workers drain noise LUTs and the 8 small mesh3d batches in
	 * parallel — eliminating the ~430ms single-worker tail straggler. */
	s_gl.job_atlas[3] = stl_job_submit(ND_JOB_FOLIAGE_ATLAS, NULL, 0u,
	    (uint32_t)(nd_job_atlas2d_mip_chain_bytes(ND_FOL_ATLAS_SIZE, ND_FOL_ATLAS_SIZE, ND_FOL_MIP_LEVELS) * 2u));
	s_gl.job_atlas[1] = stl_job_submit(ND_JOB_BARK_ATLAS, NULL, 0u,
	    (uint32_t)(nd_job_atlas2d_mip_chain_bytes(ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS) * 2u));
	s_gl.job_atlas[2] = stl_job_submit(ND_JOB_GRASS_ATLAS, NULL, 0u,
	    (uint32_t)(nd_job_atlas2d_mip_chain_bytes(ND_GRASS_ATLAS_W, ND_GRASS_ATLAS_H, ND_GRASS_MIP_LEVELS) * 2u));
	s_gl.job_atlas[0] = stl_job_submit(ND_JOB_TERR_ATLAS, NULL, 0u,
	    (uint32_t)(nd_job_atlas2d_mip_chain_bytes(ND_TERR_ATLAS_SIZE, ND_TERR_ATLAS_SIZE, ND_TERR_MIP_LEVELS) * 2u));

	s_gl.job_noise[1] = stl_job_submit(ND_JOB_NOISE3D_LUT, NULL, 0u,
	    (uint32_t)(ND_JOB_NOISE3D_DIM * ND_JOB_NOISE3D_DIM * ND_JOB_NOISE3D_DIM * 4u));
	s_gl.job_noise[0] = stl_job_submit(ND_JOB_NOISE2D_LUT, NULL, 0u,
	    (uint32_t)nd_job_atlas2d_mip_chain_bytes((int)ND_JOB_NOISE2D_DIM, (int)ND_JOB_NOISE2D_DIM, (int)ND_JOB_NOISE2D_MIPS));

	if (s_gl.mesh3d_done_mask != 0xFFu) {
		for (uint32_t b = 0u; b < ND_JOB_MESH3D_BATCH_COUNT; b++) {
			nd_job_mesh3d_batch_in_t bin;
			nd_job_mesh3d_batch_range(b, &bin.first_mid, &bin.count);
			s_gl.job_mesh3d[b] = stl_job_submit(ND_JOB_MESH3D_BATCH, &bin,
			                                    (uint32_t)sizeof(bin),
			                                    ND_JOB_MESH3D_BATCH_OUT_CAP);
		}
	}
}

static void gl_submit_post_boot_jobs(void)
{
	if (s_gl.post_boot_jobs_submitted)
		return;
	s_gl.post_boot_jobs_submitted = true;
	s_gl.job_noise[2] = stl_job_submit(ND_JOB_CLOUD_SHAPE3D_LUT, NULL, 0u,
	    (uint32_t)nd_job_tex3d_mip_chain_bytes(ND_JOB_CLOUD_SHAPE3D_DIM, ND_JOB_CLOUD_SHAPE3D_MIPS));
	for (uint32_t t = 0u; t < 16u; t++) {
		nd_job_mob_tile_in_t tin = { t };
		s_gl.job_mob_tile[t] = stl_job_submit(ND_JOB_MOB_ATLAS_TILE, &tin,
		                                      (uint32_t)sizeof(tin),
		                                      (uint32_t)(MOB_ATLAS_TILE_MIP_BYTES * 2u));
	}
}

/* Poll completed off-thread compute jobs in boot-critical priority order and
 * upload one asset to the GPU. Returns true if an upload was performed. */
static bool gl_poll_upload_one_async_asset(void)
{
	/* 1. 3D Mesh Templates (8 parallel batches — highest priority, unblocks flora & trees) */
	for (uint32_t b = 0u; b < ND_JOB_MESH3D_BATCH_COUNT; b++) {
		if (s_gl.mesh3d_done_mask & (1u << b))
			continue;
		int32_t jid = s_gl.job_mesh3d[b];
		int st = (jid > 0) ? stl_job_poll(jid) : STL_JOB_ERROR;
		if (st == STL_JOB_PENDING)
			continue;
		s_gl.job_mesh3d[b] = 0;
		s_gl.mesh3d_done_mask |= (uint8_t)(1u << b);
		uint8_t *buf = gl_ensure_job_scratch(ND_JOB_MESH3D_BATCH_OUT_CAP);
		int32_t n = -1;
		if (st == STL_JOB_READY) {
			n = buf ? stl_job_take(jid, buf, ND_JOB_MESH3D_BATCH_OUT_CAP) : -1;
		} else if (jid > 0) {
			stl_job_take(jid, NULL, 0u);
		}
		if (buf && n < (int32_t)sizeof(nd_job_mesh3d_batch_out_hdr_t)) {
			nd_job_mesh3d_batch_in_t bin;
			nd_job_mesh3d_batch_range(b, &bin.first_mid, &bin.count);
			n = nd_seven_job_exec(ND_JOB_MESH3D_BATCH, &bin, (uint32_t)sizeof(bin),
			                      buf, ND_JOB_MESH3D_BATCH_OUT_CAP);
		}
		if (n >= (int32_t)sizeof(nd_job_mesh3d_batch_out_hdr_t)) {
			nd_job_mesh3d_batch_out_hdr_t hdr;
			memcpy(&hdr, buf, sizeof(hdr));
			uint32_t op_pad = (hdr.count + 3u) & ~3u;
			size_t slices_off = sizeof(hdr);
			size_t opaque_off = slices_off + (size_t)hdr.count * sizeof(nd_mesh3d_slice_t);
			size_t verts_off  = opaque_off + (size_t)op_pad;
			size_t idx_off    = verts_off + (size_t)hdr.vert_count * sizeof(nd_mesh3d_vert_t);
			size_t total      = idx_off + (size_t)hdr.idx_count * sizeof(uint32_t);
			if ((size_t)n >= total) {
				const nd_mesh3d_slice_t *slices = (const nd_mesh3d_slice_t *)(buf + slices_off);
				const uint8_t *opaque = buf + opaque_off;
				const nd_mesh3d_vert_t *verts = (const nd_mesh3d_vert_t *)(buf + verts_off);
				const uint32_t *indices = (const uint32_t *)(buf + idx_off);
				uint32_t v_off = 0u, i_off = 0u;
				if (nd_seven_mesh3d_commit_batch(hdr.first_mid, hdr.count, slices, opaque,
				                                 verts, hdr.vert_count, indices, hdr.idx_count,
				                                 &v_off, &i_off)) {
					const nd_mesh3d_vert_t *all_v = nd_seven_mesh3d_verts(NULL);
					const uint32_t *all_i = nd_seven_mesh3d_indices(NULL);
					if (hdr.vert_count > 0u && s_gl.mesh3d_vbo) {
						glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
						glBufferSubData(GL_ARRAY_BUFFER,
						                (size_t)v_off * sizeof(nd_mesh3d_vert_t),
						                (size_t)hdr.vert_count * sizeof(nd_mesh3d_vert_t),
						                &all_v[v_off]);
					}
					if (hdr.idx_count > 0u && s_gl.mesh3d_ibo) {
						glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);
						glBufferSubData(GL_ELEMENT_ARRAY_BUFFER,
						                (size_t)i_off * sizeof(uint32_t),
						                (size_t)hdr.idx_count * sizeof(uint32_t),
						                &all_i[i_off]);
					}
					gl_maybe_shrink_job_scratch();
					return true;
				}
			}
		}
	}

	/* 2. Procedural 2D Atlases (terrain detail, bark, grass, foliage) */
	{
		static const struct {
			int w, h, mips, aniso;
			GLenum u_alb, u_nrm, wrap;
		} k_atlas_desc[4] = {
			{ ND_TERR_ATLAS_SIZE, ND_TERR_ATLAS_SIZE, ND_TERR_MIP_LEVELS, 0, GL_TEXTURE0 + 10, GL_TEXTURE0 + 11, GL_REPEAT        },
			{ ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS, 8, GL_TEXTURE0 + 8,  GL_TEXTURE0 + 9,  GL_REPEAT        },
			{ ND_GRASS_ATLAS_W,   ND_GRASS_ATLAS_H,   ND_GRASS_MIP_LEVELS,8, GL_TEXTURE0 + 5,  GL_TEXTURE0 + 6,  GL_CLAMP_TO_EDGE },
			{ ND_FOL_ATLAS_SIZE,  ND_FOL_ATLAS_SIZE,  ND_FOL_MIP_LEVELS,  8, GL_TEXTURE0 + 3,  GL_TEXTURE0 + 4,  GL_CLAMP_TO_EDGE },
		};
		GLuint *alb_texs[4] = { &s_gl.terr_detail_tex, &s_gl.fol_bark_tex, &s_gl.fol_grass_tex, &s_gl.fol_atlas_tex };
		GLuint *nrm_texs[4] = { &s_gl.terr_norm_tex, &s_gl.fol_bark_norm_tex, &s_gl.fol_grass_norm_tex, &s_gl.fol_atlas_norm_tex };
		for (int i = 0; i < 4; i++) {
			if (s_gl.atlas_done_mask & (1u << i))
				continue;
			int32_t jid = s_gl.job_atlas[i];
			if (jid <= 0) {
				s_gl.atlas_done_mask |= (uint8_t)(1u << i);
				continue;
			}
			int st = stl_job_poll(jid);
			if (st == STL_JOB_PENDING)
				continue;
			s_gl.job_atlas[i] = 0;
			s_gl.atlas_done_mask |= (uint8_t)(1u << i);
			s_gl.atlas_bake_stage = (s_gl.atlas_done_mask == 0xFu) ? 3u : 1u;
			if (st != STL_JOB_READY) {
				stl_job_take(jid, NULL, 0u);
				continue;
			}
			size_t chain = nd_job_atlas2d_mip_chain_bytes(k_atlas_desc[i].w, k_atlas_desc[i].h, k_atlas_desc[i].mips);
			uint32_t need = (uint32_t)(chain * 2u);
			uint8_t *buf = gl_ensure_job_scratch(need);
			if (buf && stl_job_take(jid, buf, need) == (int32_t)need) {
				gl_upload_prebuilt_atlas2d(alb_texs[i], k_atlas_desc[i].u_alb, k_atlas_desc[i].wrap,
				                           k_atlas_desc[i].aniso, k_atlas_desc[i].w, k_atlas_desc[i].h,
				                           k_atlas_desc[i].mips, buf);
				gl_upload_prebuilt_atlas2d(nrm_texs[i], k_atlas_desc[i].u_nrm, k_atlas_desc[i].wrap,
				                           k_atlas_desc[i].aniso, k_atlas_desc[i].w, k_atlas_desc[i].h,
				                           k_atlas_desc[i].mips, buf + chain);
				glActiveTexture(GL_TEXTURE0);
				gl_maybe_shrink_job_scratch();
				return true;
			}
		}
	}

	/* 3. Essential Noise LUTs (2D noise + 3D noise) */
	for (int i = 0; i < 2; i++) {
		if (s_gl.noise_done_mask & (1u << i))
			continue;
		int32_t jid = s_gl.job_noise[i];
		if (jid <= 0) {
			s_gl.noise_done_mask |= (uint8_t)(1u << i);
			continue;
		}
		int st = stl_job_poll(jid);
		if (st == STL_JOB_PENDING)
			continue;
		s_gl.job_noise[i] = 0;
		s_gl.noise_done_mask |= (uint8_t)(1u << i);
		s_gl.noise_lut_stage = (s_gl.noise_done_mask == 0x7u) ? 3u : 1u;
		if (st != STL_JOB_READY) {
			stl_job_take(jid, NULL, 0u);
			continue;
		}

		if (i == 0 && s_gl.noise2d_tex) {
			uint32_t need = (uint32_t)nd_job_atlas2d_mip_chain_bytes((int)ND_JOB_NOISE2D_DIM, (int)ND_JOB_NOISE2D_DIM, (int)ND_JOB_NOISE2D_MIPS);
			uint8_t *buf = gl_ensure_job_scratch(need);
			if (buf && stl_job_take(jid, buf, need) == (int32_t)need) {
				gl_upload_prebuilt_atlas2d(&s_gl.noise2d_tex, GL_TEXTURE0 + 13, GL_REPEAT, 0,
				                           (int)ND_JOB_NOISE2D_DIM, (int)ND_JOB_NOISE2D_DIM,
				                           (int)ND_JOB_NOISE2D_MIPS, buf);
				glActiveTexture(GL_TEXTURE0);
				gl_maybe_shrink_job_scratch();
				return true;
			}
		} else if (i == 1 && s_gl.noise3d_tex) {
			uint32_t dim = ND_JOB_NOISE3D_DIM;
			uint32_t need = dim * dim * dim * 4u;
			uint8_t *buf = gl_ensure_job_scratch(need);
			if (buf && stl_job_take(jid, buf, need) == (int32_t)need) {
				glActiveTexture(GL_TEXTURE0 + 14);
				glBindTexture(GL_TEXTURE_3D, s_gl.noise3d_tex);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
				glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, 0);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, (GLsizei)dim, (GLsizei)dim, (GLsizei)dim,
				             0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
				glActiveTexture(GL_TEXTURE0);
				gl_maybe_shrink_job_scratch();
				return true;
			}
		}
	}

	/* 4. Horizon rings (Far first, then Near — fast 256 KB RGBA16F upload) */
	for (int r = ND_TERR_HORIZ_RINGS - 1; r >= 0; r--) {
		int32_t jid = s_gl.job_horizon[r];
		if (!s_gl.horizon_in_flight[r] || jid <= 0)
			continue;
		int st = stl_job_poll(jid);
		if (st == STL_JOB_PENDING)
			continue;
		s_gl.job_horizon[r] = 0;
		s_gl.horizon_in_flight[r] = 0u;
		if (st == STL_JOB_READY) {
			uint32_t need = (uint32_t)sizeof(nd_job_horizon_out_t);
			uint8_t *buf = gl_ensure_job_scratch(need);
			int32_t n = buf ? stl_job_take(jid, buf, need) : -1;
			if (n == (int32_t)need && s_gl.terr_horizon_tex) {
				const nd_job_horizon_out_t *out = (const nd_job_horizon_out_t *)buf;
				s_gl.terr_horizon_rings[r] = out->ring;
				s_gl.terr_horizon_rings[r].planet_epoch = s_gl.horizon_submit_epoch[r];
				glActiveTexture(GL_TEXTURE0 + 9);
				glBindTexture(GL_TEXTURE_2D, s_gl.terr_horizon_tex);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexSubImage2D(GL_TEXTURE_2D, 0,
				                r * ND_TERR_HORIZ_RES, 0,
				                ND_TERR_HORIZ_RES, ND_TERR_HORIZ_RES,
				                GL_RGBA, GL_FLOAT, out->rgba);
				glBindTexture(GL_TEXTURE_2D, 0);
				glActiveTexture(GL_TEXTURE0);
				s_gl.terr_horizon_near_reseed = (r == 1);
				s_gl.terr_horizon_valid = (s_gl.terr_horizon_rings[0].valid &&
				                           s_gl.terr_horizon_rings[1].valid);
				return true;
			}
		} else {
			stl_job_take(jid, NULL, 0u);
		}
	}

	/* 5. Optional 3D Cloud Shape LUT (Tier-B volumetric cloud detail) */
	if (s_gl.post_boot_jobs_submitted && !(s_gl.noise_done_mask & (1u << 2))) {
		int32_t jid = s_gl.job_noise[2];
		if (jid <= 0) {
			s_gl.noise_done_mask |= (uint8_t)(1u << 2);
		} else {
			int st = stl_job_poll(jid);
			if (st != STL_JOB_PENDING) {
				s_gl.job_noise[2] = 0;
				s_gl.noise_done_mask |= (uint8_t)(1u << 2);
				s_gl.noise_lut_stage = (s_gl.noise_done_mask == 0x7u) ? 3u : 1u;
				if (st != STL_JOB_READY) {
					stl_job_take(jid, NULL, 0u);
				} else if (s_gl.cloud_shape3d_tex) {
					uint32_t dim = ND_JOB_CLOUD_SHAPE3D_DIM;
					uint32_t mips = ND_JOB_CLOUD_SHAPE3D_MIPS;
					uint32_t need = (uint32_t)nd_job_tex3d_mip_chain_bytes(dim, mips);
					uint8_t *buf = gl_ensure_job_scratch(need);
					if (buf && stl_job_take(jid, buf, need) == (int32_t)need) {
						glActiveTexture(GL_TEXTURE0 + 15);
						glBindTexture(GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
						glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, (GLint)(mips - 1u));
						glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
						const uint8_t *p = buf;
						uint32_t cd = dim;
						for (uint32_t m = 0u; m < mips; m++) {
							glTexImage3D(GL_TEXTURE_3D, (GLint)m, GL_RGBA8,
							             (GLsizei)cd, (GLsizei)cd, (GLsizei)cd,
							             0, GL_RGBA, GL_UNSIGNED_BYTE, p);
							p += (size_t)cd * (size_t)cd * (size_t)cd * 4u;
							cd = (cd > 1u) ? (cd >> 1u) : 1u;
						}
						glActiveTexture(GL_TEXTURE0);
						gl_maybe_shrink_job_scratch();
						return true;
					}
				}
			}
		}
	}

	/* 6. Mob Atlas Tiles (16 parallel 512x512 tiles + mip pyramid swap in nd-mob-gl) */
	if (s_gl.post_boot_jobs_submitted) {
		for (uint32_t t = 0u; t < 16u; t++) {
			if (s_gl.mob_tile_done_mask & (uint16_t)(1u << t))
				continue;
			int32_t jid = s_gl.job_mob_tile[t];
			if (jid <= 0) {
				s_gl.mob_tile_done_mask |= (uint16_t)(1u << t);
				continue;
			}
			int st = stl_job_poll(jid);
			if (st == STL_JOB_PENDING)
				continue;
			s_gl.job_mob_tile[t] = 0;
			s_gl.mob_tile_done_mask |= (uint16_t)(1u << t);
			if (st != STL_JOB_READY) {
				stl_job_take(jid, NULL, 0u);
				continue;
			}
			uint32_t need = (uint32_t)(MOB_ATLAS_TILE_MIP_BYTES * 2u);
			uint8_t *buf = gl_ensure_job_scratch(need);
			if (buf && stl_job_take(jid, buf, need) == (int32_t)need) {
				(void)nd_mob_gl_upload_atlas_tile(t, buf, buf + MOB_ATLAS_TILE_MIP_BYTES);
				gl_maybe_shrink_job_scratch();
				return true;
			}
		}
	}

	return false;
}

static bool gl_drain_async_assets(double budget_ms)
{
	double t0 = gl_now_ms();
	bool did_any = false;
	for (int guard = 0; guard < 48; guard++) {
		if (stl_job_worker_count() == 0 &&
		    (!gl_boot_jobs_complete() || s_gl.horizon_in_flight[0] || s_gl.horizon_in_flight[1]))
			(void)stl_job_step(1u);
		if (!gl_poll_upload_one_async_asset())
			break;
		did_any = true;
		if (budget_ms > 0.0 && (gl_now_ms() - t0) >= budget_ms)
			break;
	}
	return did_any;
}

static uint16_t gl_popcount_u32(uint32_t v)
{
	uint16_t c = 0u;
	while (v != 0u) {
		c += (uint16_t)(v & 1u);
		v >>= 1u;
	}
	return c;
}

void gl_sync_boot_state(void)
{
	if (!s_gl.initialized)
		return;

	if (!s_gl.impostor_atlas_ready &&
	    s_gl.impostor_bake_pipe.prog &&
	    s_gl.mesh3d_done_mask == 0xFFu &&
	    nd_seven_mesh3d_is_ready() &&
	    (s_gl.atlas_done_mask & 0xFu) == 0xFu) {
		nd_seven_gl_impostor_bake_all();
	}

	uint16_t sh_rdy = 0u;
	if (!s_gl.sky_pipe.pending_prog) sh_rdy++;
	if (!s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].pending_prog) sh_rdy++;
	if (!s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR].pending_prog) sh_rdy++;
	if (!s_gl.water_pipe.pending_prog) sh_rdy++;
	if (!s_gl.post_pipe.pending_prog) sh_rdy++;
	if (!s_gl.bb_pipe.pending_prog) sh_rdy++;
	if (!s_gl.mesh3d_pipe.pending_prog) sh_rdy++;
	if (!s_gl.mesh3d_opaque_pipe.pending_prog) sh_rdy++;
	if (!s_gl.grass_pipe.pending_prog) sh_rdy++;
	if (!s_gl.impostor_bake_pipe.pending_prog) sh_rdy++;
	if (!s_gl.impostor_pipe.pending_prog) sh_rdy++;
	if (!s_gl.csm_pipe.pending_prog) sh_rdy++;
	if (!s_gl.terrain_shadow_pipe.pending_prog) sh_rdy++;
	if (!s_gl.mesh3d_shadow_alpha_pipe.pending_prog) sh_rdy++;
	if (!s_gl.mesh3d_shadow_opaque_pipe.pending_prog) sh_rdy++;
	if (!s_gl.ssao_pipe.pending_prog) sh_rdy++;
	if (!s_gl.bloom_pipe.pending_prog) sh_rdy++;

	uint16_t asset_rdy = (uint16_t)(gl_popcount_u32(s_gl.noise_done_mask & 0x3u) +
	                                gl_popcount_u32(s_gl.atlas_done_mask & 0xFu) +
	                                gl_popcount_u32(s_gl.mesh3d_done_mask & 0xFFu) +
	                                (s_gl.impostor_atlas_ready ? 1u : 0u));
	nd_boot_set_counts(&s_gl.boot, sh_rdy, 17u, asset_rdy, 15u);

	uint32_t flags = 0u;
	if (s_gl.pipelines_ready)
		flags |= ND_BOOT_SHADERS_ESSENTIAL;
	if ((s_gl.noise_done_mask & 0x3u) == 0x3u)
		flags |= ND_BOOT_NOISE_LUTS;
	if ((s_gl.atlas_done_mask & 0xFu) == 0xFu)
		flags |= ND_BOOT_FOLIAGE_ATLAS;
	if (s_gl.mesh3d_done_mask == 0xFFu && nd_seven_mesh3d_is_ready())
		flags |= ND_BOOT_MESH3D_LOD01;
	if (s_gl.impostor_atlas_ready)
		flags |= ND_BOOT_IMPOSTOR_ATLAS;
	if (flags != 0u)
		nd_boot_mark_ready(&s_gl.boot, flags);
}
void nd_seven_gl_drain_async(void)
{
	if (!s_gl.initialized)
		return;
	gl_submit_post_boot_jobs();
#ifndef __wasm__
	if (check_pipelines_ready()) {
		s_gl.prewarm_frame0_seen = true;
		for (int s = 0; s < 64 && !s_gl.tier_b_done; s++)
			poll_tier_b_pipelines(true);
	}
#endif
	for (int iter = 0; iter < 4000; iter++) {
		if (stl_job_worker_count() == 0)
			stl_job_step(4u);

		bool uploaded = false;
		while (gl_poll_upload_one_async_asset())
			uploaded = true;

		/* If Far horizon landed while Near still needs seeding, kick Near immediately */
		if (s_gl.horizon_have_req && s_gl.terr_horizon_rings[1].valid &&
		    !s_gl.terr_horizon_rings[0].valid && !s_gl.horizon_in_flight[0]) {
			if (gl_submit_horizon_ring_if_needed(0))
				continue;
		}

		bool pending_horiz = (s_gl.horizon_in_flight[0] || s_gl.horizon_in_flight[1]);
		if (gl_boot_jobs_complete() && !pending_horiz)
			break;

#ifndef __wasm__
		if (!uploaded && stl_job_worker_count() > 0)
			usleep(500);
#else
		if (!uploaded && stl_job_worker_count() > 0)
			break; /* Browser Web Workers cannot block synchronously on main/render thread */
#endif
	}
	gl_sync_boot_state();
}

bool nd_seven_gl_pipelines_ready(void)
{
	if (!s_gl.initialized)
		init_pipelines();
	return check_pipelines_ready();
}

bool nd_seven_gl_boot_step(void)
{
	bool first_init = !s_gl.initialized;
	if (first_init)
		init_pipelines();
	if (!s_gl.initialized)
		return false;
#ifdef __wasm__
	/* Flush Frame 0's async shader-compile command buffer without an immediate
	 * synchronous GL_COMPLETION_STATUS_KHR round-trip on the GPU process. */
	if (first_init)
		return false;
#endif

	(void)check_pipelines_ready();

	if (!nd_boot_is_curtain_lifted(&s_gl.boot)) {
		(void)gl_drain_async_assets(0.0);
		gl_sync_boot_state();
#ifndef __wasm__
		/* Native headless/unit tests call nd_seven_render() once without a multi-frame
		 * rAF loop; drain pre-scene worker jobs synchronously so Frame 1 is complete. */
		if (s_gl.pipelines_ready && !nd_boot_pre_scene_ready(&s_gl.boot)) {
			for (int iter = 0; iter < 4000; iter++) {
				if (stl_job_worker_count() == 0)
					(void)stl_job_step(4u);
				bool uploaded = gl_drain_async_assets(0.0);
				gl_sync_boot_state();
				if (nd_boot_pre_scene_ready(&s_gl.boot))
					break;
				if (!uploaded) {
					if (stl_job_worker_count() > 0)
						usleep(500);
					else
						break;
				}
			}
		}
#endif
	}

	gl_sync_boot_state();
	return nd_boot_pre_scene_ready(&s_gl.boot);
}

bool nd_seven_gl_curtain_lifted(void)
{
	return nd_boot_is_curtain_lifted(&s_gl.boot);
}

bool nd_seven_gl_should_bypass_fade(void)
{
	return nd_boot_should_bypass_fade(&s_gl.boot);
}

uint8_t nd_seven_gl_boot_progress_pct(void)
{
	if (!s_gl.initialized)
		return 0u;
	gl_sync_boot_state();
	return nd_boot_progress_pct(&s_gl.boot);
}

void nd_seven_gl_boot_mark_scene_ready(bool terrain_ready, bool flora_ready)
{
	if (!s_gl.initialized)
		return;
	gl_sync_boot_state();
	/* Hold curtain for 1 hidden warmup frame when double-buffered tree shadows
	 * just rendered into the write FBO so Reveal Frame 1 displays live shadows. */
	bool shadow_warm = !s_gl.tree_shadow_ready ||
	                   s_gl.cur_dist > 2200.0f ||
	                   s_gl.tree_shadow_active > 0.001f ||
	                   !s_gl.tree_shadow_write_draws;
	uint32_t flags = 0u;
	if (terrain_ready && shadow_warm)
		flags |= ND_BOOT_TERRAIN_INIT;
	if (flora_ready)
		flags |= ND_BOOT_FLORA_INIT;
	if (flags != 0u)
		nd_boot_mark_ready(&s_gl.boot, flags);
	(void)nd_boot_tick(&s_gl.boot);
}

void nd_seven_gl_set_focal_water(float water_level)
{
	s_gl.focal_sea_level = water_level;
	if (water_level > -900.0f) {
		if (s_gl.cur_sea_level <= -900.0f || water_level > s_gl.cur_sea_level)
			s_gl.cur_sea_level = water_level;
	}
}

void nd_seven_gl_set_render_scales(float res_scale, float cloud_scale)
{
	if (res_scale < 0.25f) res_scale = 0.25f;
	if (res_scale > 1.0f) res_scale = 1.0f;
	if (cloud_scale < 0.125f) cloud_scale = 0.125f;
	if (cloud_scale > 1.0f) cloud_scale = 1.0f;
	s_gl.cur_res_scale = res_scale;
	s_gl.cur_cloud_scale = cloud_scale;
	s_gl.render_scales_set = true;
}

void nd_seven_gl_set_lod_morph_params(float px_scale, float torus_sx, float torus_sy)
{
	s_gl.lod_px_scale = (px_scale > 0.0f) ? px_scale : 0.0f;
	s_gl.lod_torus_sx = (torus_sx > 0.05f) ? torus_sx : 1.0f;
	s_gl.lod_torus_sy = (torus_sy > 0.05f) ? torus_sy : 1.0f;
}

void nd_seven_gl_set_lamb_light(float wx, float wy, float wz, float intensity)
{
	float cl_int = (intensity > 0.0f) ? intensity : 0.0f;
	s_gl.cur_lamb_light[0] = wx;
	s_gl.cur_lamb_light[1] = wy;
	s_gl.cur_lamb_light[2] = wz;
	s_gl.cur_lamb_light[3] = cl_int;
	s_lamb_shadow_light[0] = wx;
	s_lamb_shadow_light[1] = wy;
	s_lamb_shadow_light[2] = wz;
	s_lamb_shadow_light[3] = cl_int;
	s_grass_lamb_pos.x = wx;
	s_grass_lamb_pos.y = wy;
	if (!s_view_wind_ready)
		gl_update_view_wind(0.0f, 0.0f, s_grass_anim_time);
	gl_end_terrain_pass();
	if (s_gl.frame_open && s_gl.frame_ubo)
		gl_upload_frame_ubo();
}

float nd_seven_gl_eval_lamb_light(float frag_wx, float frag_wy, float frag_wz,
                                  float lamb_wx, float lamb_wy, float lamb_wz,
                                  float intensity)
{
	if (intensity <= 0.001f)
		return 0.0f;
	float dx = lamb_wx - frag_wx;
	float dy = lamb_wy - frag_wy;
	float dz = (lamb_wz + 10.0f) - frag_wz;
	float d2 = dx * dx + dy * dy + dz * dz;
	float r_max2 = 220.0f * 220.0f;
	float r_min2 = 28.0f * 28.0f;
	float t = (d2 - r_max2) / (r_min2 - r_max2);
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	float smooth_falloff = t * t * (3.0f - 2.0f * t);
	float atten = (1.0f / (1.0f + d2 * 0.00055f)) * smooth_falloff;
	return intensity * 0.24f * atten;
}


static void gl_render_sky(float space_t)
{
	(void)space_t;
	if (!s_gl.pipelines_ready || !s_gl.sky_pipe.prog)
		return;
	gl_end_terrain_pass();
	glTimerBegin(ND_GPU_PASS_SKY);
	/* Early-Z sky dome: vertex shader emits z = 1.0, so GL_LEQUAL rejects every pixel
	 * already covered by opaque terrain without executing the sky fragment shader. */
	glDepthFunc(GL_LEQUAL);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	lam_gl_cmd_buf_t *cb = &s_gl.cmd_buf;
	lam_gl_cmd_enable(cb, GL_DEPTH_TEST);
	lam_gl_cmd_depth_mask(cb, GL_FALSE);
	lam_gl_cmd_disable(cb, GL_BLEND);
	lam_gl_cmd_disable(cb, GL_CULL_FACE);
	lam_gl_cmd_disable(cb, GL_STENCIL_TEST);
	lam_gl_cmd_use_program(cb, s_gl.sky_pipe.prog);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uCamFwd, s_gl.cur_cam_fwd[0], s_gl.cur_cam_fwd[1], s_gl.cur_cam_fwd[2]);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uCamRight, s_gl.cur_cam_right[0], s_gl.cur_cam_right[1], s_gl.cur_cam_right[2]);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uCamUp, s_gl.cur_cam_up[0], s_gl.cur_cam_up[1], s_gl.cur_cam_up[2]);
	lam_gl_cmd_uniform2f(cb, s_gl.sky_pipe.uTanHalfAspect, s_gl.cur_tan_half, s_gl.cur_aspect);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uEast, s_gl.cur_E[0], s_gl.cur_E[1], s_gl.cur_E[2]);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uSouth, s_gl.cur_S[0], s_gl.cur_S[1], s_gl.cur_S[2]);
	lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uZenith, s_gl.cur_N[0], s_gl.cur_N[1], s_gl.cur_N[2]);
	if (s_gl.sky_pipe.uTorusEye >= 0 && s_gl.sky_pipe.uTorusRadii >= 0 && s_gl.sky_pipe.uAtmoHaloVis >= 0) {
		float eye_t[3] = {
			(float)(s_gl.cur_origin[0] + (double)s_gl.cur_eye[0] - (double)s_gl.cur_pdef.center[0]),
			(float)(s_gl.cur_origin[1] + (double)s_gl.cur_eye[1] - (double)s_gl.cur_pdef.center[1]),
			(float)(s_gl.cur_origin[2] + (double)s_gl.cur_eye[2] - (double)s_gl.cur_pdef.center[2])
		};
		float max_elev_wu = nd_field_get_planet_scale().max_elev_wu;
		float halo_start = fmaxf(20000.0f, max_elev_wu * 2.0f);
		float halo_span  = fmaxf(100000.0f, max_elev_wu * 5.0f);
		float halo_vis = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - halo_start) / halo_span));
		lam_gl_cmd_uniform3f(cb, s_gl.sky_pipe.uTorusEye, eye_t[0], eye_t[1], eye_t[2]);
		lam_gl_cmd_uniform2f(cb, s_gl.sky_pipe.uTorusRadii, s_gl.cur_pdef.major_r, s_gl.cur_pdef.minor_r);
		lam_gl_cmd_uniform1f(cb, s_gl.sky_pipe.uAtmoHaloVis, (s_gl.cur_pdef.major_r > 1.0f && s_gl.cur_pdef.minor_r > 1.0f) ? halo_vis : 0.0f);
	}
	lam_gl_cmd_draw_arrays(cb, GL_TRIANGLES, 0, 3);
	lam_gl_cmd_depth_mask(cb, GL_TRUE);
	lam_gl_cmd_flush(cb);
	glTimerEnd(ND_GPU_PASS_SKY);
	s_gl.res_color_valid = false;
}

void nd_seven_gl_flush_sky(void)
{
	if (s_gl.sky_rendered || !s_gl.pipelines_ready)
		return;
	s_gl.sky_rendered = true;
	gl_render_sky(s_gl.cur_space_t);
}

void nd_seven_gl_begin_frame_ex(uint32_t stage_w, uint32_t stage_h,
                                float tx, float ty, float tz,
                                float dist, float yaw_deg, float pitch_deg, float fov_deg,
                                float anim_time,
                                const nd_planet_def_t *pdef)
{
	s_gl.frame_count++;
	gl_end_terrain_pass();
	gl_reset_billboard_frame_state();
	s_gl.terr_draw_count = 0;
	s_gl.terr_body_count = 0;
	s_gl.water_count = 0;
	s_gl.grass_q_count = 0;
	s_gl.grass_builds_this_frame = 0u;
	nd_seven_gl_impostor_begin_frame();
	{
		float det_scale = nd_seven_get_detail_scale();
		int32_t cur_l0_n = (det_scale < 0.75f) ? 36 : ((det_scale < 0.90f) ? 44 : 54);
		s_gl.grass_preset_changed = (s_gl.last_grass_l0_n != 0 && s_gl.last_grass_l0_n != cur_l0_n);
		if (s_gl.grass_pipe.prog)
			s_gl.last_grass_l0_n = cur_l0_n;
	}
	s_gl.sprites_in_water = false;
	s_gl.terrain_split_water_pending = false;
	s_gl.water_deep_pending = false;
	s_gl.sky_rendered = false;
	s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;
	s_gl.water_culled_occ2d = 0;
	s_gl.billboard_culled_hiz = 0;
	s_gl.perf_terrain_chunks = 0;
	s_gl.perf_bb_flushes = 0;
	s_gl.perf_mesh3d_count = 0;
	s_gl.perf_bb_count = 0;
	s_gl.perf_impostor_instances = 0;
	s_gl.perf_impostor_draws = 0;
	s_gl.perf_grass_chunks = 0;
	s_gl.perf_grass_draws = 0;
	s_gl.perf_mesh3d_draws = 0;
	s_gl.perf_veg_passes = 0;
	s_gl.local_light_count = 0;
	s_gl.gpu_hiz_built = false;
	s_gl.indirect_cmd_count = 0;
	s_gl.cur_sea_level = pdef ? (float)nd_field_water_level(pdef->world_id) : -999.0f;
	s_gl.cur_base_sea_level = s_gl.cur_sea_level;
	s_gl.focal_sea_level = -999.0f;
	if (pdef) s_gl.cur_pdef = *pdef;
	nd_seven_gl_eval_celestial_dirs(anim_time, s_gl.cur_sun_dir, s_gl.cur_moon_dir);
	s_shadow_sun_dir[0] = s_gl.cur_sun_dir[0];
	s_shadow_sun_dir[1] = s_gl.cur_sun_dir[1];
	s_shadow_sun_dir[2] = s_gl.cur_sun_dir[2];
	s_gl.cur_dist = (dist > 1.0f) ? dist : ND_SEVEN_CAM_DIST;
	s_gl.cur_yaw_deg = yaw_deg;
	s_gl.cur_pitch_deg = pitch_deg;
	s_gl.cur_anim_time = anim_time;
	s_gl.cur_tx = tx;
	s_gl.cur_ty = ty;
	s_gl.cur_tz = tz;
	s_grass_anim_time = anim_time;
	s_grass_lamb_pos.x = tx;
	s_grass_lamb_pos.y = ty;
	gl_update_view_wind(tx, ty, anim_time);

	/* Evaluate double-precision reference origin at (tx, ty, 0) to eliminate 32-bit float cancellation */
	float E[3], S[3], N[3];
	torus_frame_double((double)tx, (double)ty, 0.0, pdef, s_gl.cur_origin, E, S, N);
	for (int k = 0; k < 3; k++) {
		s_gl.cur_E[k] = E[k];
		s_gl.cur_S[k] = S[k];
		s_gl.cur_N[k] = N[k];
	}

	double u0 = 6.28318530717958647692 * ((double)tx / (double)ND_SEVEN_WORLD_DIM_W);
	double v0 = 6.28318530717958647692 * ((double)ty / (double)ND_SEVEN_WORLD_DIM_H);
	s_gl.cur_ref_trig[0] = (float)cos(u0);
	s_gl.cur_ref_trig[1] = (float)sin(u0);
	s_gl.cur_ref_trig[2] = (float)cos(v0);
	s_gl.cur_ref_trig[3] = (float)sin(v0);
	s_bb_ref_origin = s_gl.cur_origin;
	s_bb_ref_pdef = &s_gl.cur_pdef;
	s_bb_tx = tx;
	s_bb_ty = ty;
	s_bb_dist = s_gl.cur_dist;
	s_bb_ref_trig[0] = s_gl.cur_ref_trig[0];
	s_bb_ref_trig[1] = s_gl.cur_ref_trig[1];
	s_bb_ref_trig[2] = s_gl.cur_ref_trig[2];
	s_bb_ref_trig[3] = s_gl.cur_ref_trig[3];

	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);
	float d = s_gl.cur_dist;

	s_gl.cur_cos_y = cos_y;
	s_gl.cur_sin_y = sin_y;
	s_gl.cur_cos_p = cos_p;
	s_gl.cur_sin_p = sin_p;

	float horiz[3] = {
		sin_y * E[0] + cos_y * S[0],
		sin_y * E[1] + cos_y * S[1],
		sin_y * E[2] + cos_y * S[2]
	};
	float right[3] = {
		cos_y * E[0] - sin_y * S[0],
		cos_y * E[1] - sin_y * S[1],
		cos_y * E[2] - sin_y * S[2]
	};

	s_gl.cur_target[0] = tz * N[0];
	s_gl.cur_target[1] = tz * N[1];
	s_gl.cur_target[2] = tz * N[2];

	float view_to_eye[3] = {
		cos_p * horiz[0] + sin_p * N[0],
		cos_p * horiz[1] + sin_p * N[1],
		cos_p * horiz[2] + sin_p * N[2]
	};

	s_gl.cur_eye[0] = s_gl.cur_target[0] + d * view_to_eye[0];
	s_gl.cur_eye[1] = s_gl.cur_target[1] + d * view_to_eye[1];
	s_gl.cur_eye[2] = s_gl.cur_target[2] + d * view_to_eye[2];
	s_gl.cur_eye_wx = tx + d * cos_p * sin_y;
	s_gl.cur_eye_wy = ty + d * cos_p * cos_y;
	s_gl.cur_eye_wz = tz + d * sin_p;

	s_gl.cur_up[0] = -sin_p * horiz[0] + cos_p * N[0];
	s_gl.cur_up[1] = -sin_p * horiz[1] + cos_p * N[1];
	s_gl.cur_up[2] = -sin_p * horiz[2] + cos_p * N[2];

	for (int k = 0; k < 3; k++) {
		s_gl.cur_cam_right[k] = right[k];
		s_gl.cur_cam_up[k]    = s_gl.cur_up[k];
		s_gl.cur_cam_fwd[k]   = -view_to_eye[k];
	}

	float modelview[16], proj[16];
	ar_mat4_lookat_lh(modelview, s_gl.cur_eye, s_gl.cur_target, s_gl.cur_up);
	float fov_rad = fov_deg * (PI_F / 180.0f);
	float aspect = (stage_h > 0) ? ((float)stage_w / (float)stage_h) : 1.333333f;
	float near_z = (d * 0.005f > 2.0f) ? (d * 0.005f) : 2.0f;
	float far_z = (d * 20.0f > 80000000.0f) ? (d * 20.0f) : 80000000.0f;
	ar_mat4_perspective(proj, fov_rad, aspect, near_z, far_z);

	s_gl.cur_near = near_z;
	s_gl.cur_far = far_z;
	s_gl.cur_tan_half = tanf(fov_rad * 0.5f);
	s_gl.cur_aspect = aspect;
	ar_mat4_multiply(s_gl.cur_mvp, proj, modelview);
	ar_frustum_from_matrix(&s_gl.cur_frustum, s_gl.cur_mvp);

	if (!s_gl.initialized) init_pipelines();
	bool did_heavy_gpu_op = false;
	if (check_pipelines_ready()) {
		if (nd_boot_is_curtain_lifted(&s_gl.boot)) {
			gl_submit_post_boot_jobs();
			poll_tier_b_pipelines(false);
			did_heavy_gpu_op = gl_drain_async_assets(2.0);
		} else {
			did_heavy_gpu_op = gl_drain_async_assets(0.0);
		}
		gl_sync_boot_state();
	}

	s_gl.stage_w = stage_w;
	s_gl.stage_h = stage_h;
	s_gl.frame_open = true;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, (GLsizei)stage_w, (GLsizei)stage_h);
	if (s_gl.pipelines_ready)
		gl_ensure_scene_targets(stage_w, stage_h);

	/* Compute active sub-rect dimensions inside persistent native-sized FBOs (zero reallocation on zoom) */
	float res_sc = s_gl.render_scales_set ? s_gl.cur_res_scale : 1.0f;
	uint32_t rw = (uint32_t)((float)stage_w * res_sc + 0.5f);
	uint32_t rh = (uint32_t)((float)stage_h * res_sc + 0.5f);
	if (rw < 1u) rw = 1u;
	if (rh < 1u) rh = 1u;
	if (s_gl.scene_w > 0 && rw > s_gl.scene_w) rw = s_gl.scene_w;
	if (s_gl.scene_h > 0 && rh > s_gl.scene_h) rh = s_gl.scene_h;
	s_gl.render_w = rw;
	s_gl.render_h = rh;

	uint32_t prw = (rw > 1u) ? (rw >> 1) : 1u;
	uint32_t prh = (rh > 1u) ? (rh >> 1) : 1u;
	if (s_gl.post_half_w > 0 && prw > s_gl.post_half_w) prw = s_gl.post_half_w;
	if (s_gl.post_half_h > 0 && prh > s_gl.post_half_h) prh = s_gl.post_half_h;
	s_gl.post_rw = prw;
	s_gl.post_rh = prh;

	if (s_gl.render_scales_set) {
		uint32_t crw = (uint32_t)((float)stage_w * s_gl.cur_cloud_scale + 0.5f);
		uint32_t crh = (uint32_t)((float)stage_h * s_gl.cur_cloud_scale + 0.5f);
		if (crw < 1u) crw = 1u;
		if (crh < 1u) crh = 1u;
		if (s_gl.cloud_w > 0 && crw > s_gl.cloud_w) crw = s_gl.cloud_w;
		if (s_gl.cloud_h > 0 && crh > s_gl.cloud_h) crh = s_gl.cloud_h;
		s_gl.cloud_rw = crw;
		s_gl.cloud_rh = crh;
	} else {
		s_gl.cloud_rw = s_gl.cloud_w;
		s_gl.cloud_rh = s_gl.cloud_h;
	}
	s_gl.render_scales_set = false;

	gl_bind_scene_target();
	if (!did_heavy_gpu_op && s_gl.pipelines_ready && s_gl.scene_ok &&
	    !s_gl.pipelines_prewarmed && nd_boot_is_curtain_lifted(&s_gl.boot))
		gl_prewarm_pipelines();
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glDisable(GL_CULL_FACE);

	nd_atmo_regime_t reg = nd_seven_gl_atmo_regime();
	float space_t = fminf(1.0f, fmaxf(0.0f, (s_gl.cur_dist - reg.space_start) / reg.space_span));
	s_gl.cur_space_t = space_t;
	float sky_r = 0.55f * (1.0f - space_t) + 0.002f * space_t;
	float sky_g = 0.70f * (1.0f - space_t) + 0.003f * space_t;
	float sky_b = 0.85f * (1.0f - space_t) + 0.006f * space_t;

	glClearColor(sky_r, sky_g, sky_b, 1.0f);
	glClearStencil(0);
	glStencilMask(0xFF);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

	if (s_gl.pipelines_ready) {
		gl_render_cloud_shadow_map();
		gl_render_cloud_weather_rings();
		gl_update_terr_horizon_map(tx, ty, E, S, N);
		gl_prepare_tree_shadow_frame(tx, ty, tz, E, S, N);
	} else {
		s_gl.csm_valid = false;
		s_gl.csm_clear_sky = false;
		s_gl.terr_horizon_valid = false;
		s_gl.tree_shadow_active = 0.0f;
	}
	gl_upload_frame_ubo();
}

void nd_seven_gl_begin_frame(uint32_t stage_w, uint32_t stage_h,
                             float tx, float ty, float tz,
                             float dist, float pitch_deg, float fov_deg,
                             float anim_time,
                             const nd_planet_def_t *pdef)
{
	nd_seven_gl_begin_frame_ex(stage_w, stage_h, tx, ty, tz,
	                           dist, 0.0f, pitch_deg, fov_deg,
	                           anim_time, pdef);
}

