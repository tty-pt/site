/*
 * nd_seven_gl_impostor.c — GPU-Baked Hemi-Octahedral Botanical Impostor Baker
 * & Unified Instanced Mid-Range + Far-Horizon Renderer.
 *
 * Replaces the retired legacy far-tree dome pass and LOD 2..5 proxy meshes with a
 * single instanced octahedral impostor pass backed by two hardware-mipmapped
 * GL_TEXTURE_2D atlases (albedo+alpha and object-space normal+AO) baked once
 * at boot from the real LOD 0 plant meshes before the loading curtain lifts.
 */

#include "nd_seven_gl_internal.h"
#include "nd_seven_veg.h"
#include "nd_seven_mesh3d.h"

#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif

static nd_impostor_inst_gpu_t s_imp_mid_buf[ND_IMPOSTOR_MID_MAX_INSTS];
static nd_impostor_inst_gpu_t s_imp_far_buf[ND_FAR_TREE_MAX_INSTS];

static const float k_imp_ident_mat4[16] = {
	1.0f, 0.0f, 0.0f, 0.0f,
	0.0f, 1.0f, 0.0f, 0.0f,
	0.0f, 0.0f, 1.0f, 0.0f,
	0.0f, 0.0f, 0.0f, 1.0f
};

static const nd_mesh3d_slice_t *imp_species_bake_slice(uint32_t sp)
{
	if (sp >= (uint32_t)ND_PLANT_MAX)
		return NULL;
	/* Preferred mature LOD 0 allele (is_big=1, var=2, age=0.72 — matches LOD 1). */
	uint16_t pref_id = (uint16_t)(ND_MESH3D_PLANT_BASE + sp * 8u + 4u + 2u);
	const nd_mesh3d_slice_t *sl = nd_seven_mesh3d_slice(pref_id);
	if (sl && sl->idx_count > 0u && sl->vert_count > 0u)
		return sl;
	/* Fallback to any populated LOD 0 variant for this species. */
	for (uint32_t v = 0u; v < 8u; v++) {
		sl = nd_seven_mesh3d_slice((uint16_t)(ND_MESH3D_PLANT_BASE + sp * 8u + v));
		if (sl && sl->idx_count > 0u && sl->vert_count > 0u)
			return sl;
	}
	return NULL;
}

static void gl_impostor_upload_bounds_if_needed(void)
{
	if (!s_gl.impostor_atlas_ready || !s_gl.impostor_pipe.prog || s_gl.impostor_bounds_uploaded)
		return;
	gl_flush_cmd_ring();
	glUseProgram(s_gl.impostor_pipe.prog);
	for (uint32_t sp = 0u; sp < ND_IMPOSTOR_MAX_SPECIES; sp++) {
		GLint loc = s_gl.impostor_pipe.uImpBounds[sp];
		if (loc >= 0) {
			const nd_impostor_bounds_t *b = &s_gl.impostor_bounds[sp];
			glUniform4f(loc, b->center_z, b->bound_r, b->mesh_h_wu, b->base_z);
		}
	}
	s_gl.impostor_bounds_uploaded = true;
}

void nd_seven_gl_link_impostor_bake_pipe(gl_impostor_bake_pipe_t *bp)
{
	if (!bp || !bp->prog)
		return;
	if (!glGetProgramParameter(bp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(bp->prog);
		bp->prog = 0;
		return;
	}
	GLuint p = bp->prog;
	bp->uImpBound      = glGetUniformLocation(p, "uImpBound", 9);
	bp->uBakeMode      = glGetUniformLocation(p, "uBakeMode", 9);
	bp->uBranchletTex  = glGetUniformLocation(p, "uBranchletTex", 13);
	bp->uBranchletNorm = glGetUniformLocation(p, "uBranchletNorm", 14);
}

void nd_seven_gl_link_impostor_pipe(gl_impostor_pipe_t *ip)
{
	if (!ip || !ip->prog)
		return;
	if (!glGetProgramParameter(ip->prog, GL_LINK_STATUS)) {
		glDeleteProgram(ip->prog);
		ip->prog = 0;
		return;
	}
	GLuint p = ip->prog;
	gl_bind_frame_ubo_prog(p);
	ip->uPlanetCenter   = glGetUniformLocation(p, "uPlanetCenter", 13);
	ip->uBodyRot        = glGetUniformLocation(p, "uBodyRot", 8);
	ip->uTorusRadii     = glGetUniformLocation(p, "uTorusRadii", 11);
	ip->uOriginXY       = glGetUniformLocation(p, "uOriginXY", 9);
	ip->uImpFade        = glGetUniformLocation(p, "uImpFade", 8);
	ip->uImpArrival     = glGetUniformLocation(p, "uImpArrival", 11);
	ip->uImpAlbedo      = glGetUniformLocation(p, "uImpAlbedo", 10);
	ip->uImpNormAO      = glGetUniformLocation(p, "uImpNormAO", 10);
	ip->uImpHalfTexel   = glGetUniformLocation(p, "uImpHalfTexel", 13);
	ip->uSeaLevel       = glGetUniformLocation(p, "uSeaLevel", 9);
	ip->uCloudShadowMap = glGetUniformLocation(p, "uCloudShadowMap", 15);
	ip->uTerrHorizonMap = glGetUniformLocation(p, "uTerrHorizonMap", 15);

	char name[20] = "uImpBounds[0]";
	for (uint32_t sp = 0u; sp < ND_IMPOSTOR_MAX_SPECIES; sp++) {
		size_t len = 11u;
		if (sp < 10u) {
			name[len++] = (char)('0' + sp);
		} else {
			name[len++] = (char)('0' + (sp / 10u));
			name[len++] = (char)('0' + (sp % 10u));
		}
		name[len++] = ']';
		name[len] = '\0';
		ip->uImpBounds[sp] = glGetUniformLocation(p, name, len);
	}

	glUseProgram(p);
	if (ip->uImpAlbedo >= 0)      glUniform1i(ip->uImpAlbedo, 0);
	if (ip->uImpNormAO >= 0)      glUniform1i(ip->uImpNormAO, 1);
	if (ip->uCloudShadowMap >= 0) glUniform1i(ip->uCloudShadowMap, 7);
	if (ip->uTerrHorizonMap >= 0) glUniform1i(ip->uTerrHorizonMap, 9);
	s_gl.impostor_bounds_uploaded = false;
	gl_impostor_upload_bounds_if_needed();
}

static void gl_ensure_impostor_quad(void)
{
	if (s_gl.impostor_quad_vbo && s_gl.impostor_quad_ibo)
		return;
	static const float k_quad_verts[8] = {
		-1.0f, -1.0f,
		 1.0f, -1.0f,
		 1.0f,  1.0f,
		-1.0f,  1.0f
	};
	static const uint16_t k_quad_idx[6] = { 0u, 1u, 2u, 0u, 2u, 3u };
	if (!s_gl.impostor_quad_vbo) {
		s_gl.impostor_quad_vbo = glCreateBuffer();
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.impostor_quad_vbo);
		glBufferData(GL_ARRAY_BUFFER, k_quad_verts, sizeof(k_quad_verts), GL_STATIC_DRAW);
	}
	if (!s_gl.impostor_quad_ibo) {
		s_gl.impostor_quad_ibo = glCreateBuffer();
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.impostor_quad_ibo);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, k_quad_idx, sizeof(k_quad_idx), GL_STATIC_DRAW);
	}
}

void nd_seven_gl_impostor_bake_all(void)
{
	if (s_gl.impostor_atlas_ready || !s_gl.impostor_bake_pipe.prog ||
	    !s_gl.mesh3d_vbo || !s_gl.mesh3d_ibo)
		return;

	gl_flush_cmd_ring();

	uint32_t total_verts = 0u;
	const nd_mesh3d_vert_t *verts = nd_seven_mesh3d_verts(&total_verts);
	const nd_mesh3d_slice_t *slices[ND_IMPOSTOR_MAX_SPECIES];
	memset(slices, 0, sizeof(slices));

	for (uint32_t sp = 0u; sp < ND_IMPOSTOR_MAX_SPECIES; sp++) {
		s_gl.impostor_bounds[sp].center_z  = 24.0f;
		s_gl.impostor_bounds[sp].bound_r   = 28.0f;
		s_gl.impostor_bounds[sp].mesh_h_wu = 48.0f;
		s_gl.impostor_bounds[sp].base_z    = 0.0f;

		if (sp >= (uint32_t)ND_PLANT_MAX)
			continue;
		const nd_mesh3d_slice_t *sl = imp_species_bake_slice(sp);
		if (!sl)
			continue;
		slices[sp] = sl;
		if (verts && sl->first_vert + sl->vert_count <= total_verts) {
			nd_impostor_bounds_t b;
			nd_impostor_compute_bounds(verts,
			                           sl->first_vert,
			                           sl->vert_count,
			                           sl->mesh_h_wu,
			                           &b);
			s_gl.impostor_bounds[sp] = b;
		} else if (sl->mesh_h_wu > 0.1f) {
			float mh = sl->mesh_h_wu;
			float mw = (sl->mesh_w_wu > 0.1f) ? sl->mesh_w_wu : (mh * 0.65f);
			s_gl.impostor_bounds[sp].center_z  = mh * 0.5f;
			s_gl.impostor_bounds[sp].bound_r   = sqrtf((mh * 0.5f) * (mh * 0.5f) + (mw * 0.5f) * (mw * 0.5f));
			s_gl.impostor_bounds[sp].mesh_h_wu = mh;
			s_gl.impostor_bounds[sp].base_z    = 0.0f;
		}
	}

	uint32_t cell_px = (nd_seven_get_quality_preset() == ND_QUALITY_LOW)
	                   ? ND_IMPOSTOR_CELL_PX_LO
	                   : ND_IMPOSTOR_CELL_PX_HI;
	uint32_t tile_px = cell_px * ND_IMPOSTOR_GRID_N;
	uint32_t atlas_w = tile_px * ND_IMPOSTOR_TILE_COLS;
	uint32_t atlas_h = tile_px * ND_IMPOSTOR_TILE_ROWS;
	int max_mip = (cell_px >= 64u) ? 4 : 3;

	if (!s_gl.impostor_albedo_tex)
		s_gl.impostor_albedo_tex = glCreateTexture();
	if (!s_gl.impostor_norm_ao_tex)
		s_gl.impostor_norm_ao_tex = glCreateTexture();

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s_gl.impostor_albedo_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max_mip);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)atlas_w, (GLsizei)atlas_h, 0,
	             GL_RGBA, GL_UNSIGNED_BYTE, NULL);

	glBindTexture(GL_TEXTURE_2D, s_gl.impostor_norm_ao_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max_mip);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)atlas_w, (GLsizei)atlas_h, 0,
	             GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);

	GLuint bake_fbo = glCreateFramebuffer();
	GLuint bake_depth_rb = glCreateRenderbuffer();
	glBindRenderbuffer(GL_RENDERBUFFER, bake_depth_rb);
	glRenderbufferStorageMultisample(GL_RENDERBUFFER, 0, GL_DEPTH_COMPONENT24,
	                                 (GLsizei)atlas_w, (GLsizei)atlas_h);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	glBindFramebuffer(GL_FRAMEBUFFER, bake_fbo);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
	                          GL_RENDERBUFFER, bake_depth_rb);

	GLuint bake_vao = glCreateVertexArray();
	if (bake_vao) {
		glBindVertexArray(bake_vao);
	}
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.mesh3d_vbo);
	for (GLuint a = 0; a < 3; a++) {
		glEnableVertexAttribArray(a);
		glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE,
		                      sizeof(nd_mesh3d_vert_t), (size_t)(a * 16));
		glVertexAttribDivisor(a, 0);
	}
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.mesh3d_ibo);

	gl_impostor_bake_pipe_t *bp = &s_gl.impostor_bake_pipe;
	glUseProgram(bp->prog);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	glDisable(GL_CULL_FACE);
	glDisable(GL_STENCIL_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	glActiveTexture(GL_TEXTURE0 + 3);
	glBindTexture(GL_TEXTURE_2D, s_gl.fol_atlas_tex);
	if (bp->uBranchletTex >= 0)
		glUniform1i(bp->uBranchletTex, 3);
	glActiveTexture(GL_TEXTURE0 + 4);
	glBindTexture(GL_TEXTURE_2D, s_gl.fol_atlas_norm_tex);
	if (bp->uBranchletNorm >= 0)
		glUniform1i(bp->uBranchletNorm, 4);
	glActiveTexture(GL_TEXTURE0);

	for (int pass = 0; pass < 2; pass++) {
		GLuint dst_tex = (pass == 0) ? s_gl.impostor_albedo_tex : s_gl.impostor_norm_ao_tex;
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
		                       GL_TEXTURE_2D, dst_tex, 0);
		glViewport(0, 0, (GLsizei)atlas_w, (GLsizei)atlas_h);
		if (pass == 0)
			glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		else
			glClearColor(0.5f, 0.5f, 1.0f, 0.75f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		if (bp->uBakeMode >= 0)
			glUniform1i(bp->uBakeMode, pass);

		for (uint32_t sp = 0u; sp < (uint32_t)ND_PLANT_MAX; sp++) {
			const nd_mesh3d_slice_t *sl = slices[sp];
			if (!sl || sl->idx_count == 0u)
				continue;
			uint32_t scol = sp & 7u;
			uint32_t srow = (sp >> 3u) & 3u;
			glViewport((GLint)(scol * tile_px), (GLint)(srow * tile_px),
			           (GLsizei)tile_px, (GLsizei)tile_px);
			if (bp->uImpBound >= 0) {
				const nd_impostor_bounds_t *b = &s_gl.impostor_bounds[sp];
				glUniform4f(bp->uImpBound, b->center_z, b->bound_r, b->mesh_h_wu, b->base_z);
			}
			glDrawElementsInstanced(GL_TRIANGLES,
			                        (GLsizei)sl->idx_count,
			                        GL_UNSIGNED_INT,
			                        (size_t)sl->first_idx * sizeof(uint32_t),
			                        (GLsizei)ND_IMPOSTOR_VIEWS);
		}
	}

	if (bake_vao) {
		glBindVertexArray(0);
		glDeleteVertexArray(bake_vao);
	} else {
		for (GLuint a = 0; a < 3; a++)
			glDisableVertexAttribArray(a);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glDeleteFramebuffer(bake_fbo);
	glDeleteRenderbuffer(bake_depth_rb);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s_gl.impostor_albedo_tex);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, s_gl.impostor_norm_ao_tex);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);

	if (s_gl.frame_open) {
		gl_bind_scene_target();
	} else if (s_gl.stage_w > 0u && s_gl.stage_h > 0u) {
		glViewport(0, 0, (GLsizei)s_gl.stage_w, (GLsizei)s_gl.stage_h);
	}

	s_gl.impostor_atlas_w = atlas_w;
	s_gl.impostor_atlas_h = atlas_h;
	s_gl.impostor_cell_px = cell_px;
	s_gl.impostor_atlas_ready = true;
	s_gl.impostor_bounds_uploaded = false;
	gl_impostor_upload_bounds_if_needed();
}

void nd_seven_gl_impostor_begin_frame(void)
{
	s_gl.impostor_mid_count = 0u;
	s_gl.impostor_far_flushed = false;
}

void nd_seven_gl_queue_impostor(float wx, float wy, float wz,
                                float height_wu, float yaw_rad,
                                uint8_t species_id, float alpha,
                                uint8_t bio_id, float var_hash)
{
	if (!s_gl.impostor_atlas_ready || !s_gl.impostor_pipe.prog)
		return;
	if (species_id >= (uint8_t)ND_PLANT_MAX || s_gl.impostor_mid_count >= ND_IMPOSTOR_MID_MAX_INSTS)
		return;
	float h01 = var_hash;
	if (h01 < 0.0f) h01 = 0.0f;
	if (h01 > 0.99f) h01 = 0.99f;

	nd_impostor_inst_gpu_t *dst = &s_imp_mid_buf[s_gl.impostor_mid_count++];
	dst->wx       = (float)((double)wx - (double)s_gl.cur_tx);
	dst->wy       = (float)((double)wy - (double)s_gl.cur_ty);
	dst->wz       = wz;
	dst->height   = height_wu;
	dst->yaw      = yaw_rad;
	dst->sp       = (float)species_id;
	dst->alpha    = alpha;
	dst->var_hash = (float)bio_id + h01;
}

static void gl_ensure_impostor_vao(GLuint *p_vao, GLuint inst_vbo)
{
	if (*p_vao || !inst_vbo)
		return;
	*p_vao = glCreateVertexArray();
	if (*p_vao) {
		glBindVertexArray(*p_vao);
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.impostor_quad_vbo);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2u * sizeof(float), 0);
		glVertexAttribDivisor(0, 0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.impostor_quad_ibo);

		glBindBuffer(GL_ARRAY_BUFFER, inst_vbo);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(nd_impostor_inst_gpu_t), 0);
		glVertexAttribDivisor(1, 1);
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(nd_impostor_inst_gpu_t), 16u);
		glVertexAttribDivisor(2, 1);
		glBindVertexArray(0);
	}
}

static void gl_emit_impostor_draw(lam_gl_cmd_buf_t *cb, GLuint vao, GLuint inst_vbo,
                                  uint32_t inst_count)
{
	if (vao) {
		lam_gl_cmd_bind_vao(cb, vao);
	} else {
		lam_gl_cmd_bind_buffer(cb, GL_ARRAY_BUFFER, s_gl.impostor_quad_vbo);
		lam_gl_cmd_enable_vaa(cb, 0);
		lam_gl_cmd_vertex_attrib_ptr(cb, 0, 2, GL_FLOAT, GL_FALSE, 2u * sizeof(float), 0);
		lam_gl_cmd_vertex_attrib_divisor(cb, 0, 0);
		lam_gl_cmd_bind_buffer(cb, GL_ELEMENT_ARRAY_BUFFER, s_gl.impostor_quad_ibo);

		lam_gl_cmd_bind_buffer(cb, GL_ARRAY_BUFFER, inst_vbo);
		lam_gl_cmd_enable_vaa(cb, 1);
		lam_gl_cmd_vertex_attrib_ptr(cb, 1, 4, GL_FLOAT, GL_FALSE, sizeof(nd_impostor_inst_gpu_t), 0);
		lam_gl_cmd_vertex_attrib_divisor(cb, 1, 1);
		lam_gl_cmd_enable_vaa(cb, 2);
		lam_gl_cmd_vertex_attrib_ptr(cb, 2, 4, GL_FLOAT, GL_FALSE, sizeof(nd_impostor_inst_gpu_t), 16u);
		lam_gl_cmd_vertex_attrib_divisor(cb, 2, 1);
	}

	lam_gl_cmd_draw_elements_instanced(cb, GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, (GLsizei)inst_count);

	if (vao) {
		lam_gl_cmd_bind_vao(cb, 0);
	} else {
		lam_gl_cmd_vertex_attrib_divisor(cb, 1, 0);
		lam_gl_cmd_vertex_attrib_divisor(cb, 2, 0);
		lam_gl_cmd_disable_vaa(cb, 2);
		lam_gl_cmd_disable_vaa(cb, 1);
		lam_gl_cmd_disable_vaa(cb, 0);
		lam_gl_cmd_bind_buffer(cb, GL_ELEMENT_ARRAY_BUFFER, 0);
	}
}

static void gl_flush_impostor_pass(bool include_mid, bool include_far)
{
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.impostor_atlas_ready ||
	    !s_gl.impostor_pipe.prog)
		return;

	uint32_t mid_cnt = include_mid ? s_gl.impostor_mid_count : 0u;
	if (include_mid)
		s_gl.impostor_mid_count = 0u;

	float det_scale = nd_seven_get_detail_scale();
	nd_veg_stratum_t ff_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, det_scale);
	uint32_t far_cnt = 0u;
	if (include_far && !s_gl.impostor_far_flushed && s_gl.impostor_far_vbo &&
	    s_gl.impostor_far_count > 0u && s_gl.cur_dist < ff_st.max_cam_dist) {
		far_cnt = s_gl.impostor_far_count;
	}
	if (include_far)
		s_gl.impostor_far_flushed = true;

	if (mid_cnt == 0u && far_cnt == 0u)
		return;

	gl_impostor_upload_bounds_if_needed();
	gl_ensure_impostor_quad();
	gl_end_terrain_pass();

	if (mid_cnt > 0u) {
		if (!s_gl.impostor_mid_vbo)
			s_gl.impostor_mid_vbo = glCreateBuffer();
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.impostor_mid_vbo);
		if (mid_cnt > s_gl.impostor_mid_cap) {
			uint32_t new_cap = s_gl.impostor_mid_cap ? s_gl.impostor_mid_cap : 1024u;
			while (new_cap < mid_cnt && new_cap < ND_IMPOSTOR_MID_MAX_INSTS)
				new_cap <<= 1u;
			if (new_cap > ND_IMPOSTOR_MID_MAX_INSTS)
				new_cap = ND_IMPOSTOR_MID_MAX_INSTS;
			glBufferData(GL_ARRAY_BUFFER, NULL,
			             (GLsizei)((size_t)new_cap * sizeof(nd_impostor_inst_gpu_t)),
			             GL_DYNAMIC_DRAW);
			s_gl.impostor_mid_cap = new_cap;
		}
		glBufferSubData(GL_ARRAY_BUFFER, 0,
		                (GLsizei)((size_t)mid_cnt * sizeof(nd_impostor_inst_gpu_t)),
		                s_imp_mid_buf);
		gl_ensure_impostor_vao(&s_gl.impostor_mid_vao, s_gl.impostor_mid_vbo);
	}
	if (far_cnt > 0u)
		gl_ensure_impostor_vao(&s_gl.impostor_far_vao, s_gl.impostor_far_vbo);

	float sea_lvl = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;
	float half_tx = (s_gl.impostor_atlas_w > 0u) ? (0.5f / (float)s_gl.impostor_atlas_w) : (0.5f / 4096.0f);
	float half_ty = (s_gl.impostor_atlas_h > 0u) ? (0.5f / (float)s_gl.impostor_atlas_h) : (0.5f / 2048.0f);

	glTimerBegin(ND_GPU_PASS_MESH3D_OPAQUE);
	glDepthFunc(GL_LEQUAL);
	glStencilMask(0x09);
	glStencilFunc(GL_ALWAYS, 0x00, 0x09);
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	gl_impostor_pipe_t *ip = &s_gl.impostor_pipe;
	lam_gl_cmd_buf_t *cb = &s_gl.cmd_buf;
	lam_gl_cmd_use_program(cb, ip->prog);
	lam_gl_cmd_enable(cb, GL_DEPTH_TEST);
	lam_gl_cmd_depth_mask(cb, GL_TRUE);
	lam_gl_cmd_disable(cb, GL_BLEND);
	lam_gl_cmd_disable(cb, GL_CULL_FACE);
	lam_gl_cmd_enable(cb, GL_STENCIL_TEST);

	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.impostor_albedo_tex);
	lam_gl_cmd_uniform1i(cb, ip->uImpAlbedo, 0);

	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 1);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.impostor_norm_ao_tex);
	lam_gl_cmd_uniform1i(cb, ip->uImpNormAO, 1);

	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 7);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.csm_valid ? s_gl.csm_tex : 0);
	lam_gl_cmd_uniform1i(cb, ip->uCloudShadowMap, 7);

	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 9);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D,
	                        (s_gl.terr_horizon_valid && s_gl.terr_horizon_tex)
	                        ? s_gl.terr_horizon_tex : 0);
	lam_gl_cmd_uniform1i(cb, ip->uTerrHorizonMap, 9);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);

	lam_gl_cmd_uniform3f(cb, ip->uPlanetCenter, 0.0f, 0.0f, 0.0f);
	lam_gl_cmd_uniform_mat4(cb, ip->uBodyRot, GL_FALSE, k_imp_ident_mat4);
	lam_gl_cmd_uniform2f(cb, ip->uTorusRadii, s_gl.cur_pdef.major_r, s_gl.cur_pdef.minor_r);
	lam_gl_cmd_uniform2f(cb, ip->uOriginXY, s_gl.cur_tx, s_gl.cur_ty);
	lam_gl_cmd_uniform1f(cb, ip->uImpArrival, 1.0f);
	lam_gl_cmd_uniform2f(cb, ip->uImpHalfTexel, half_tx, half_ty);
	lam_gl_cmd_uniform1f(cb, ip->uSeaLevel, sea_lvl);

	/* Draw mid-range impostors first (nearer -> better Early-Z), then far horizon */
	s_gl.perf_veg_passes++;
	if (mid_cnt > 0u) {
		lam_gl_cmd_uniform4f(cb, ip->uImpFade, -1.0f, -1.0f, 1e9f, 1e9f);
		gl_emit_impostor_draw(cb, s_gl.impostor_mid_vao, s_gl.impostor_mid_vbo, mid_cnt);
		s_gl.perf_impostor_instances += mid_cnt;
		s_gl.perf_impostor_draws++;
	}
	if (far_cnt > 0u) {
		lam_gl_cmd_uniform4f(cb, ip->uImpFade,
		                     ff_st.mesh_to_imp_lo, ff_st.mesh_to_imp_hi,
		                     ff_st.fade_out_lo, ff_st.fade_out_hi);
		gl_emit_impostor_draw(cb, s_gl.impostor_far_vao, s_gl.impostor_far_vbo, far_cnt);
		s_gl.perf_impostor_instances += far_cnt;
		s_gl.perf_impostor_draws++;
	}

	lam_gl_cmd_disable(cb, GL_STENCIL_TEST);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
	gl_flush_cmd_ring();
	glTimerEnd(ND_GPU_PASS_MESH3D_OPAQUE);
	glStencilMask(0xFF);
	s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;
}

void nd_seven_gl_flush_mid_impostors(void)
{
	gl_flush_impostor_pass(true, true);
}

void nd_seven_gl_submit_far_trees(const nd_flora_inst_t *insts, uint32_t count)
{
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.impostor_atlas_ready ||
	    !s_gl.impostor_pipe.prog || !insts || count == 0u) {
		s_gl.impostor_far_count = 0u;
		s_gl.impostor_far_sig = 0u;
		return;
	}

	float det_scale = nd_seven_get_detail_scale();
	nd_veg_stratum_t ff_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, det_scale);
	if (s_gl.cur_dist >= ff_st.max_cam_dist) {
		s_gl.impostor_far_count = 0u;
		s_gl.impostor_far_sig = 0u;
		return;
	}

	int quality = nd_seven_get_quality_preset();
	uint32_t inst_cap = (quality == ND_QUALITY_LOW) ? 12000u
	                  : ((quality == ND_QUALITY_MEDIUM) ? 24000u : ND_FAR_TREE_MAX_INSTS);
	if (inst_cap > ND_FAR_TREE_MAX_INSTS)
		inst_cap = ND_FAR_TREE_MAX_INSTS;
	if (count > inst_cap)
		count = inst_cap;

	/* Fast signature check: skip re-packing & glBufferSubData on stationary frames */
	uint64_t sig = ((uint64_t)count << 32u) ^ (uint64_t)insts[0].seed_hash ^
	               ((uint64_t)insts[count >> 1u].seed_hash << 11u) ^
	               ((uint64_t)insts[count - 1u].seed_hash << 23u) ^
	               ((uint64_t)insts[0].species_id << 48u) ^ 0x9E3779B97F4A7C15ULL;
	if (sig == 0u) sig = 1u;
	if (s_gl.impostor_far_vbo && s_gl.impostor_far_count > 0u &&
	    s_gl.impostor_far_sig == sig &&
	    s_gl.impostor_far_tx == s_gl.cur_tx &&
	    s_gl.impostor_far_ty == s_gl.cur_ty) {
		return;
	}

	double ref_tx = (double)s_gl.cur_tx;
	double ref_ty = (double)s_gl.cur_ty;
	uint32_t total = 0u;

	/* Flat packing across all 31 species — zero per-species sorting required! */
	for (uint32_t i = 0u; i < count; i++) {
		const nd_flora_inst_t *src = &insts[i];
		uint16_t sp = src->species_id;
		if (sp >= (uint16_t)ND_PLANT_MAX ||
		    (src->flags & (ND_FLORA_F_ROCK | ND_FLORA_F_DEAD | ND_FLORA_F_SHRUB |
		                   ND_FLORA_F_GEOBREAK | ND_FLORA_F_MEADOW_CLUMP)) != 0u ||
		    src->scale < 40.0f)
			continue;
		nd_impostor_inst_gpu_t *dst = &s_imp_far_buf[total++];
		dst->wx       = (float)((double)src->wx - ref_tx);
		dst->wy       = (float)((double)src->wy - ref_ty);
		dst->wz       = src->wz;
		dst->height   = src->scale;
		dst->yaw      = src->yaw_rad;
		dst->sp       = (float)sp;
		dst->alpha    = 1.0f;
		float h01 = (float)((src->seed_hash >> 8u) & 0xFFu) * (0.99f / 255.0f);
		dst->var_hash = (float)src->biome_id + h01;
	}

	if (total == 0u) {
		s_gl.impostor_far_count = 0u;
		s_gl.impostor_far_sig = 0u;
		return;
	}

	gl_flush_cmd_ring();
	if (!s_gl.impostor_far_vbo)
		s_gl.impostor_far_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.impostor_far_vbo);
	if (total > s_gl.impostor_far_cap) {
		uint32_t new_cap = s_gl.impostor_far_cap ? s_gl.impostor_far_cap : 4096u;
		while (new_cap < total && new_cap < ND_FAR_TREE_MAX_INSTS)
			new_cap <<= 1u;
		if (new_cap > ND_FAR_TREE_MAX_INSTS)
			new_cap = ND_FAR_TREE_MAX_INSTS;
		glBufferData(GL_ARRAY_BUFFER, NULL,
		             (GLsizei)((size_t)new_cap * sizeof(nd_impostor_inst_gpu_t)),
		             GL_DYNAMIC_DRAW);
		s_gl.impostor_far_cap = new_cap;
	}
	glBufferSubData(GL_ARRAY_BUFFER, 0,
	                (GLsizei)((size_t)total * sizeof(nd_impostor_inst_gpu_t)),
	                s_imp_far_buf);
	s_gl.impostor_far_count = total;
	s_gl.impostor_far_sig = sig;
	s_gl.impostor_far_tx = s_gl.cur_tx;
	s_gl.impostor_far_ty = s_gl.cur_ty;
}

void nd_seven_gl_flush_far_trees(void)
{
	if (s_gl.impostor_far_flushed)
		return;
	gl_flush_impostor_pass(false, true);
}
