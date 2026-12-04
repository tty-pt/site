/*
 * nd_seven_gl_terrain.c — Chunk Array Cache, Instanced Terrain Queue, Water & Terrain Shadow Pass.
 */

#include "nd_seven_gl_internal.h"

void gl_ensure_chunk_arrays(uint32_t w, uint32_t h)
{
	if (w == 0u || h == 0u) return;
	if (s_gl.height_array && s_gl.substrate_array &&
	    s_gl.chunk_array_w == w && s_gl.chunk_array_h == h)
		return;

	if (s_gl.terr_draw_count > 0u)
		gl_flush_terrain_queue();

	if (s_gl.height_array)    { glDeleteTexture(s_gl.height_array);    s_gl.height_array = 0; }
	if (s_gl.substrate_array) { glDeleteTexture(s_gl.substrate_array); s_gl.substrate_array = 0; }

	/* Dimension change invalidates all cached chunk slots */
	memset(s_gl.chunk_cache, 0, sizeof(s_gl.chunk_cache));
	memset(s_gl.chunk_hash, 0, sizeof(s_gl.chunk_hash));
	s_gl.chunk_cache_used = 0u;

	uint32_t max_dim = (w > h) ? w : h;
	int mips = 1;
	while ((max_dim >> mips) > 0u) mips++;

	static const float k_zero_layer_f32[128 * 128 * 4];
	static const uint8_t k_zero_layer_u8[128 * 128 * 4];

	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

	glActiveTexture(GL_TEXTURE0);
	s_gl.height_array = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA16F, (GLsizei)w, (GLsizei)h, MAX_CHUNK_TEXTURES);
	if (w <= 128u && h <= 128u)
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, (GLsizei)w, (GLsizei)h, 1,
		                GL_RGBA, GL_FLOAT, k_zero_layer_f32);

	glActiveTexture(GL_TEXTURE1);
	s_gl.substrate_array = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_ANISOTROPY_EXT, 4);
	glTexStorage3D(GL_TEXTURE_2D_ARRAY, mips, GL_RGBA8, (GLsizei)w, (GLsizei)h, MAX_CHUNK_TEXTURES);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, mips - 1);
	if (w <= 128u && h <= 128u)
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, (GLsizei)w, (GLsizei)h, 1,
		                GL_RGBA, GL_UNSIGNED_BYTE, k_zero_layer_u8);
	glGenerateMipmap(GL_TEXTURE_2D_ARRAY);

	s_gl.chunk_array_w = w;
	s_gl.chunk_array_h = h;
	s_gl.chunk_array_mips = mips;
	s_gl.substrate_array_mip_dirty = false;
	glActiveTexture(GL_TEXTURE0);
}

/* Force driver backend (Mesa/ANGLE GEN12) shader compilation incrementally (1 linked variant per
 * frame after the first rendered frame) into the exact RGBA16F scene_fbo / cloud_fbo formats
 * with a 1x1 viewport right before glClear(), eliminating both monolithic startup freezes
 * and multi-hundred-ms first-draw hitches as Tier B shaders finish compiling. */
static void select_grid_buffers(uint8_t level, int32_t ox, int32_t oy, int32_t span_w, int32_t span_h,
                                GLuint *out_vbo, GLuint *out_ibo, GLsizei *out_indices)
{
	/* Station-aligned terrain mesh LOD:
	 * - 48x48 HI: immediate L0 foreground and curved orbital chunks (L11+ or dist >= 200k)
	 * - 24x24 LO: near-field L1 hills (and close L2, exact 1:2 vertex station alignment with 48x48)
	 * - 16x16 MACRO: wide-zoom L2+ and distant horizon chunks (L3..L10, exact 1:3 station alignment) */
	(void)ox;
	(void)oy;
	(void)span_w;
	(void)span_h;
	if (level == 0u || level >= 11u || s_gl.cur_dist >= 200000.0f) {
		*out_vbo = s_gl.grid_vbo_hi;
		*out_ibo = s_gl.grid_ibo_hi;
		*out_indices = GL_TOTAL_INDICES_HI;
	} else if (level == 1u || (level == 2u && s_gl.cur_dist < 2200.0f)) {
		*out_vbo = s_gl.grid_vbo;
		*out_ibo = s_gl.grid_ibo;
		*out_indices = GL_TOTAL_INDICES;
	} else {
		*out_vbo = s_gl.grid_vbo_macro;
		*out_ibo = s_gl.grid_ibo_macro;
		*out_indices = GL_TOTAL_INDICES_MACRO;
	}
}

static inline uint32_t chunk_cache_hash(uint16_t world, uint8_t level,
                                        int32_t ox, int32_t oy,
                                        int32_t span_w, int32_t span_h)
{
	uint32_t h = ((uint32_t)world << 8) ^ (uint32_t)level;
	h ^= (uint32_t)ox * 0x9E3779B1u;
	h = (h ^ (h >> 16)) * 0x85EBCA6Bu;
	h ^= (uint32_t)oy * 0xC2B2AE35u;
	h = (h ^ (h >> 13)) * 0xC2B2AE35u;
	h ^= ((uint32_t)span_w * 0x27D4EB2Du) ^ ((uint32_t)span_h * 0x165667B1u);
	h ^= h >> 16;
	return h & (CHUNK_CACHE_HASH_SIZE - 1u);
}

static int chunk_hash_lookup(uint16_t world, uint8_t level,
                             int32_t ox, int32_t oy,
                             int32_t span_w, int32_t span_h)
{
	const uint32_t mask = CHUNK_CACHE_HASH_SIZE - 1u;
	uint32_t b = chunk_cache_hash(world, level, ox, oy, span_w, span_h);
	for (uint32_t step = 0; step < CHUNK_CACHE_HASH_SIZE; step++) {
		uint16_t v = s_gl.chunk_hash[b];
		if (v == 0) return -1;
		int idx = (int)v - 1;
		const gl_chunk_tex_t *c = &s_gl.chunk_cache[idx];
		if (c->active && c->world == world && c->level == level &&
		    c->ox == ox && c->oy == oy &&
		    c->span_w == span_w && c->span_h == span_h) {
			return idx;
		}
		b = (b + 1u) & mask;
	}
	return -1;
}

static void chunk_hash_insert(int idx)
{
	const uint32_t mask = CHUNK_CACHE_HASH_SIZE - 1u;
	const gl_chunk_tex_t *c = &s_gl.chunk_cache[idx];
	uint32_t b = chunk_cache_hash(c->world, c->level, c->ox, c->oy, c->span_w, c->span_h);
	for (uint32_t step = 0; step < CHUNK_CACHE_HASH_SIZE; step++) {
		if (s_gl.chunk_hash[b] == 0) {
			s_gl.chunk_hash[b] = (uint16_t)(idx + 1);
			return;
		}
		b = (b + 1u) & mask;
	}
}

static void chunk_hash_remove(int idx)
{
	const uint32_t mask = CHUNK_CACHE_HASH_SIZE - 1u;
	const gl_chunk_tex_t *c = &s_gl.chunk_cache[idx];
	uint16_t target = (uint16_t)(idx + 1);
	uint32_t b = chunk_cache_hash(c->world, c->level, c->ox, c->oy, c->span_w, c->span_h);
	for (uint32_t step = 0; step < CHUNK_CACHE_HASH_SIZE; step++) {
		uint16_t v = s_gl.chunk_hash[b];
		if (v == 0) return;
		if (v == target) break;
		b = (b + 1u) & mask;
	}
	if (s_gl.chunk_hash[b] != target) return;
	uint32_t hole = b;
	uint32_t cur = (hole + 1u) & mask;
	for (;;) {
		uint16_t v = s_gl.chunk_hash[cur];
		if (v == 0) {
			s_gl.chunk_hash[hole] = 0;
			return;
		}
		const gl_chunk_tex_t *e = &s_gl.chunk_cache[(int)v - 1];
		uint32_t home = chunk_cache_hash(e->world, e->level, e->ox, e->oy, e->span_w, e->span_h);
		if (((hole - home) & mask) < ((cur - home) & mask)) {
			s_gl.chunk_hash[hole] = v;
			hole = cur;
		}
		cur = (cur + 1u) & mask;
	}
}

void gl_flush_terrain_queue(void)
{
	uint32_t count = s_gl.terr_draw_count;
	if (count == 0u)
		return;
	if (!s_gl.height_array || !s_gl.substrate_array || !s_gl.terr_inst_vbo) {
		s_gl.terr_draw_count = 0;
		s_gl.terr_body_count = 0;
		return;
	}

	/* Generate hardware mipmaps for substrate_array ONCE per frame after any chunk uploads */
	if (s_gl.substrate_array_mip_dirty) {
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
		glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
		s_gl.substrate_array_mip_dirty = false;
	}

	/* Sort deferred chunks by (body_idx, variant, seabed_st, 3-grid_lod) for minimal draw batches,
	 * and front-to-back by sort_dist within each instanced batch for hardware Early-Z rejection. */
	for (uint32_t i = 1u; i < count; i++) {
		gl_terr_draw_item_t key = s_gl.terr_draw_q[i];
		uint32_t j = i;
		while (j > 0u &&
		       (s_gl.terr_draw_q[j - 1u].sort_key > key.sort_key ||
		        (s_gl.terr_draw_q[j - 1u].sort_key == key.sort_key &&
		         s_gl.terr_draw_q[j - 1u].sort_dist > key.sort_dist))) {
			s_gl.terr_draw_q[j] = s_gl.terr_draw_q[j - 1u];
			j--;
		}
		s_gl.terr_draw_q[j] = key;
	}

	/* Upload all per-chunk 48-byte instance descriptors in ONE buffer write */
	static gl_chunk_inst_t s_terr_inst_scratch[MAX_TERR_DRAW_QUEUE];
	for (uint32_t i = 0u; i < count; i++)
		s_terr_inst_scratch[i] = s_gl.terr_draw_q[i].inst;
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.terr_inst_vbo);
	glBufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(gl_chunk_inst_t), s_terr_inst_scratch);

	glTimerBegin(ND_GPU_PASS_TERRAIN);

	/* Bind shadow/horizon maps and configure stencil state before batching terrain binds + draws */
	gl_bind_csm(-1);
	gl_bind_terr_horizon(-1, 9);
	gl_bind_tree_shadow_read(-1);

	glEnable(GL_CULL_FACE);
	glEnable(GL_STENCIL_TEST);
	glStencilMask(0x09);
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

	int cur_seabed_st = (int)s_gl.terr_draw_q[0].seabed_st;
	glStencilFunc(GL_ALWAYS, cur_seabed_st ? 0x08 : 0x00, 0x09);

	/* Batch the 2 shared GL_TEXTURE_2D_ARRAY pools + detail/noise/global-weather maps into the command ring */
	lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0);
	lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D_ARRAY, s_gl.height_array);
	lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE1);
	lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
	lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 8);
	lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D,
	                        s_gl.cloud_wth_global.valid ? s_gl.cloud_wth_global.tex : 0);
	if (s_gl.terr_detail_tex) {
		lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 10);
		lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D, s_gl.terr_detail_tex);
	}
	if (s_gl.terr_norm_tex) {
		lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 11);
		lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D, s_gl.terr_norm_tex);
	}
	if (s_gl.noise2d_tex) {
		lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 13);
		lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_2D, s_gl.noise2d_tex);
	}
	if (s_gl.noise3d_tex) {
		lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 14);
		lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_3D, s_gl.noise3d_tex);
	}
	if (s_gl.cloud_shape3d_tex) {
		lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0 + 15);
		lam_gl_cmd_bind_texture(&s_gl.cmd_buf, GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
	}
	lam_gl_cmd_active_texture(&s_gl.cmd_buf, GL_TEXTURE0);

	static const GLsizei k_lod_indices[3] = {
		GL_TOTAL_INDICES_MACRO + 4 * GL_GRID_QUADS_MACRO * 6,
		GL_TOTAL_INDICES + 4 * GL_GRID_QUADS_LO * 6,
		GL_TOTAL_INDICES_HI + 4 * GL_GRID_QUADS_HI * 6
	};

	int cur_var = -1;
	int cur_lod = -1;
	int cur_surf_body = -1;
	int var_body_idx[ND_TERR_VAR_COUNT];
	for (int v = 0; v < ND_TERR_VAR_COUNT; v++)
		var_body_idx[v] = -1;
	bool full_wake_valid = false;
	bool used_vao = false;
	float wth_global_valid = s_gl.cloud_wth_global.valid ? 1.0f : 0.0f;

	uint32_t g_start = 0u;
	while (g_start < count) {
		uint16_t sk = s_gl.terr_draw_q[g_start].sort_key;
		uint32_t g_end = g_start + 1u;
		while (g_end < count && s_gl.terr_draw_q[g_end].sort_key == sk)
			g_end++;

		const gl_terr_draw_item_t *head = &s_gl.terr_draw_q[g_start];
		uint8_t var = head->variant;
		uint8_t bidx = head->body_idx;
		uint8_t lod = (head->grid_lod <= 2u) ? head->grid_lod : 0u;
		uint8_t st = head->seabed_st;
		if (var >= ND_TERR_VAR_COUNT || !s_gl.terrain_pipes[var].prog) {
			g_start = g_end;
			continue;
		}
		const gl_terrain_pipe_t *tp = &s_gl.terrain_pipes[var];

		if ((int)bidx != cur_surf_body && bidx < s_gl.terr_body_count && s_gl.surf_ubo) {
			if (cur_surf_body >= 0)
				gl_flush_cmd_ring();
			glBindBuffer(GL_UNIFORM_BUFFER, s_gl.surf_ubo);
			glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(nd_surf_ubo_t),
			                &s_gl.terr_bodies[bidx].surf_ubo);
			glBindBuffer(GL_UNIFORM_BUFFER, 0);
			cur_surf_body = (int)bidx;
		}

		if ((int)st != cur_seabed_st) {
			gl_flush_cmd_ring();
			glStencilFunc(GL_ALWAYS, st ? 0x08 : 0x00, 0x09);
			cur_seabed_st = (int)st;
		}

		if ((int)var != cur_var) {
			lam_gl_cmd_use_program(&s_gl.cmd_buf, tp->prog);
			if (tp->uWthGlobalValid >= 0)
				lam_gl_cmd_uniform1f(&s_gl.cmd_buf, tp->uWthGlobalValid, wth_global_valid);
			cur_var = (int)var;
		}

		if (var == ND_TERR_VAR_FULL && !full_wake_valid) {
			float wake_m[16];
			lam_gl_cmd_uniform4f(&s_gl.cmd_buf, tp->uLambWakeHead,
			                     s_gl.cur_wake_head[0], s_gl.cur_wake_head[1],
			                     s_gl.cur_wake_head[2], s_gl.cur_wake_head[3]);
			memcpy(wake_m, &s_gl.cur_wake_xyt[0], sizeof(wake_m));
			lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, tp->uLambWakeXYT0, GL_FALSE, wake_m);
			memcpy(wake_m, &s_gl.cur_wake_xyt[4], sizeof(wake_m));
			lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, tp->uLambWakeXYT1, GL_FALSE, wake_m);
			memcpy(wake_m, &s_gl.cur_wake_vel[0], sizeof(wake_m));
			lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, tp->uLambWakeVel0, GL_FALSE, wake_m);
			memcpy(wake_m, &s_gl.cur_wake_vel[4], sizeof(wake_m));
			lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, tp->uLambWakeVel1, GL_FALSE, wake_m);
			full_wake_valid = true;
		}

		if (var_body_idx[var] != (int)bidx && bidx < s_gl.terr_body_count) {
			const gl_terr_body_t *b = &s_gl.terr_bodies[bidx];
			lam_gl_cmd_uniform3f(&s_gl.cmd_buf, tp->uPlanetCenter,
			                     b->rel_center[0], b->rel_center[1], b->rel_center[2]);
			lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, tp->uBodyRot, GL_FALSE, b->rot_mat4);
			lam_gl_cmd_uniform2f(&s_gl.cmd_buf, tp->uTorusRadii, b->pdef.major_r, b->pdef.minor_r);
			var_body_idx[var] = (int)bidx;
		}

		size_t base_bytes = (size_t)g_start * sizeof(gl_chunk_inst_t);
		if (s_gl.grid_vao_arr[lod]) {
			if ((int)lod != cur_lod) {
				lam_gl_cmd_bind_vao(&s_gl.cmd_buf, s_gl.grid_vao_arr[lod]);
				lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ARRAY_BUFFER, s_gl.terr_inst_vbo);
				cur_lod = (int)lod;
				used_vao = true;
			}
			for (GLuint a = 0; a < 4; a++) {
				lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 1 + a, 4, GL_FLOAT, GL_FALSE,
				                             sizeof(gl_chunk_inst_t), base_bytes + (size_t)(a * 16));
			}
		} else {
			GLuint vbo = (lod == 0u) ? s_gl.grid_vbo_macro : ((lod == 1u) ? s_gl.grid_vbo : s_gl.grid_vbo_hi);
			GLuint ibo = (lod == 0u) ? s_gl.grid_ibo_macro : ((lod == 1u) ? s_gl.grid_ibo : s_gl.grid_ibo_hi);
			gl_flush_cmd_ring();
			glBindBuffer(GL_ARRAY_BUFFER, vbo);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, 0);
			glVertexAttribDivisor(0, 0);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
			glBindBuffer(GL_ARRAY_BUFFER, s_gl.terr_inst_vbo);
			for (GLuint a = 0; a < 4; a++) {
				glEnableVertexAttribArray(1 + a);
				glVertexAttribPointer(1 + a, 4, GL_FLOAT, GL_FALSE,
				                      sizeof(gl_chunk_inst_t), base_bytes + (size_t)(a * 16));
				glVertexAttribDivisor(1 + a, 1);
			}
			cur_lod = (int)lod;
		}

		GLsizei draw_indices = k_lod_indices[lod];
		uint32_t inst_count = g_end - g_start;
		lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, draw_indices,
		                                   GL_UNSIGNED_SHORT, 0, (GLsizei)inst_count);

		if (s_gl.indirect_cmd_count < ND_GPU_INDIRECT_MAX) {
			nd_gpu_draw_elements_indirect_cmd_t *cmd = &s_gl.indirect_cmds[s_gl.indirect_cmd_count++];
			cmd->count = (uint32_t)draw_indices;
			cmd->instance_count = inst_count;
			cmd->first_index = 0u;
			cmd->base_vertex = 0;
			cmd->base_instance = g_start;
		}

		g_start = g_end;
	}

	if (used_vao) {
		lam_gl_cmd_bind_vao(&s_gl.cmd_buf, 0);
		gl_flush_cmd_ring();
	} else {
		gl_flush_cmd_ring();
		for (GLuint a = 1; a < 5; a++) {
			glVertexAttribDivisor(a, 0);
			glDisableVertexAttribArray(a);
		}
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}

	glDisable(GL_CULL_FACE);
	glDisable(GL_STENCIL_TEST);
	glStencilMask(0xFF);
	glTimerEnd(ND_GPU_PASS_TERRAIN);

	s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;
	s_gl.terr_draw_count = 0;
	s_gl.terr_body_count = 0;
}

void nd_seven_gl_flush_terrain_chunk(uint16_t world, uint8_t level, uint32_t rev,
                                     int32_t ox, int32_t oy, int32_t span_w, int32_t span_h,
                                     const uint32_t *color_rgba, const int32_t *height_i32,
                                     uint32_t chunk_w, uint32_t chunk_h,
                                     uint32_t stage_w, uint32_t stage_h,
                                     float sea_level,
                                     const nd_planet_def_t *pdef)
{
	(void)stage_w; (void)stage_h;
	if (!s_gl.initialized || !s_gl.pipelines_ready) return;
	if (!s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].prog &&
	    !s_gl.terrain_pipes[ND_TERR_VAR_DRY_CSM].prog &&
	    !s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].prog &&
	    !s_gl.terrain_pipes[ND_TERR_VAR_FULL].prog) return;
	s_gl.perf_terrain_chunks++;
	const nd_planet_def_t *eff_pdef = pdef ? pdef : &s_gl.cur_pdef;

	float terrain_sea_lvl = sea_level;
	if (world == s_gl.cur_pdef.world_id && terrain_sea_lvl > -900.0f) {
		if (s_gl.focal_sea_level > -900.0f) {
			s_gl.cur_sea_level = s_gl.focal_sea_level;
		} else {
			bool contains_focal = (s_gl.cur_tx >= (float)ox && s_gl.cur_tx <= (float)(ox + span_w) &&
			                       s_gl.cur_ty >= (float)oy && s_gl.cur_ty <= (float)(oy + span_h));
			if (contains_focal && level == 0) {
				s_gl.cur_sea_level = terrain_sea_lvl;
			} else if (s_gl.cur_sea_level <= -900.0f) {
				s_gl.cur_sea_level = terrain_sea_lvl;
			}
		}
	}

	gl_ensure_chunk_arrays(chunk_w, chunk_h);

	/* O(1) chunk layer lookup in open-addressed hash table; LRU eviction only on miss */
	int slot_idx = chunk_hash_lookup(world, level, ox, oy, span_w, span_h);
	bool was_miss = (slot_idx < 0);
	if (was_miss) {
		if (s_gl.chunk_cache_used < MAX_CHUNK_TEXTURES) {
			slot_idx = (int)(s_gl.chunk_cache_used++);
		} else {
			int oldest_idx = 0;
			uint32_t oldest_touch = 0xFFFFFFFFu;
			for (int i = 0; i < MAX_CHUNK_TEXTURES; i++) {
				if (s_gl.chunk_cache[i].last_touch < oldest_touch) {
					oldest_touch = s_gl.chunk_cache[i].last_touch;
					oldest_idx = i;
				}
			}
			if (s_gl.chunk_cache[oldest_idx].last_touch == s_gl.frame_count && s_gl.terr_draw_count > 0u)
				gl_flush_terrain_queue();
			if (s_gl.chunk_cache[oldest_idx].active)
				chunk_hash_remove(oldest_idx);
			slot_idx = oldest_idx;
		}
	}
	gl_chunk_tex_t *slot = &s_gl.chunk_cache[slot_idx];

	bool needs_upload = (was_miss || !slot->active || slot->rev != rev ||
	                     slot->tex_w != chunk_w || slot->tex_h != chunk_h);

	static float s_chunk_bake_rgba[128 * 128 * 4];
	if (needs_upload) {
		slot->active = 1;
		slot->world = world;
		slot->level = level;
		slot->rev = rev;
		slot->ox = ox;
		slot->oy = oy;
		slot->span_w = span_w;
		slot->span_h = span_h;
		slot->tex_w = chunk_w;
		slot->tex_h = chunk_h;
		slot->has_cpos = 0;
		slot->reveal_start_time = (s_gl.cur_anim_time > 0.0f && !nd_boot_should_bypass_fade(&s_gl.boot))
		                          ? s_gl.cur_anim_time : -10.0f;
		if (was_miss) {
			slot->last_grid_lod = 0xFFu;
			chunk_hash_insert(slot_idx);
		}

		/* Record conservative per-chunk elevation bounds once per upload
		 * so zero-visual-diff terrain shader variants can skip dead water/swash/macro branches. */
		if (height_i32 && chunk_w > 0 && chunk_h > 0) {
			size_t n_px = (size_t)chunk_w * (size_t)chunk_h;
			int32_t mn = height_i32[0];
			int32_t mx = height_i32[0];
			for (size_t i = 1; i < n_px; i++) {
				int32_t h = height_i32[i];
				if (h < mn) mn = h;
				if (h > mx) mx = h;
			}
			slot->min_h_q12_4 = mn;
			slot->max_h_q12_4 = mx;
			{
				float min_z_wu = (float)mn * 0.0625f;
				float max_z_wu = (float)mx * 0.0625f;
				/* Keep base_z_wu = 0 for coastal/lowland chunks so adjacent shoreline chunks
				 * agree bit-exact in RGBA16F (docs/SHORE.md); switch to midpoint baseline above ±2048 wu. */
				slot->base_z_wu = (min_z_wu >= -2048.0f && max_z_wu <= 2048.0f)
				                ? 0.0f
				                : floorf(0.5f * (min_z_wu + max_z_wu) + 0.5f);
			}
		} else {
			slot->min_h_q12_4 = -(32000 << 4);
			slot->max_h_q12_4 =  (32000 << 4);
			slot->base_z_wu = 0.0f;
		}

		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		if (chunk_w <= 128u && chunk_h <= 128u) {
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
			nd_seven_gl_bake_chunk_height_derived_rel(height_i32, chunk_w, chunk_h,
			                                          (float)span_w, (float)span_h,
			                                          slot->base_z_wu,
			                                          s_chunk_bake_rgba);
			glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, slot_idx,
			                (GLsizei)chunk_w, (GLsizei)chunk_h, 1,
			                GL_RGBA, GL_FLOAT, s_chunk_bake_rgba);
		}

		if (color_rgba && chunk_w <= 128u && chunk_h <= 128u) {
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
			glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, slot_idx,
			                (GLsizei)chunk_w, (GLsizei)chunk_h, 1,
			                GL_RGBA, GL_UNSIGNED_BYTE, color_rgba);
			s_gl.substrate_array_mip_dirty = true;
		}
	}
	slot->last_touch = s_gl.frame_count;

	/* Select the leanest zero-visual-diff compiled terrain fragment shader for this chunk.
	 * Torus center cpos is cached on the chunk slot and recomputed only on upload or body motion. */
	float min_z = (float)slot->min_h_q12_4 * 0.0625f;
	float max_z = (float)slot->max_h_q12_4 * 0.0625f;
	/* Anchor wet chunk distance/CSM bounds to the visible photic/water-surface zone so deep-ocean
	 * chunks (-144,000 wu seabed) are not misclassified as distant macro chunks or evicted from CSM. */
	float vis_min_z = (terrain_sea_lvl > -900.0f && min_z < terrain_sea_lvl - 2150.0f)
	                ? (terrain_sea_lvl - 2150.0f) : min_z;
	float vis_max_z = (terrain_sea_lvl > -900.0f && max_z < terrain_sea_lvl)
	                ? terrain_sea_lvl : max_z;
	if (!slot->has_cpos ||
	    slot->cpos_sea_lvl != terrain_sea_lvl ||
	    memcmp(slot->cpos_center, eff_pdef->center, sizeof(slot->cpos_center)) != 0 ||
	    memcmp(slot->cpos_rot, eff_pdef->rot, sizeof(slot->cpos_rot)) != 0) {
		torus_frame_double((double)ox + 0.5 * (double)span_w,
		                   (double)oy + 0.5 * (double)span_h,
		                   0.5 * (double)(vis_min_z + vis_max_z),
		                   eff_pdef, slot->cpos, NULL, NULL, NULL);
		memcpy(slot->cpos_center, eff_pdef->center, sizeof(slot->cpos_center));
		memcpy(slot->cpos_rot, eff_pdef->rot, sizeof(slot->cpos_rot));
		slot->cpos_sea_lvl = terrain_sea_lvl;
		slot->has_cpos = 1;
	}
	float cdx = (float)(slot->cpos[0] - s_gl.cur_origin[0]) - s_gl.cur_eye[0];
	float cdy = (float)(slot->cpos[1] - s_gl.cur_origin[1]) - s_gl.cur_eye[1];
	float cdz = (float)(slot->cpos[2] - s_gl.cur_origin[2]) - s_gl.cur_eye[2];
	float d_ctr = sqrtf(cdx * cdx + cdy * cdy + cdz * cdz);
	float r_chunk = 0.5f * sqrtf((float)span_w * (float)span_w + (float)span_h * (float)span_h)
	                + 0.5f * (vis_max_z - vis_min_z) + 32.0f;
	float min_d = fmaxf(0.0f, d_ctr - r_chunk);
	float max_d = d_ctr + r_chunk;

	bool is_dry = (terrain_sea_lvl <= -900.0f || min_z > terrain_sea_lvl + 16.0f);
	bool is_near = (level == 0 && span_w <= 240 && max_d < 1040.0f);
	bool is_macro = (level >= 2 && min_d > 3860.0f);
	bool csm_safe;
	if (!s_gl.csm_valid) {
		csm_safe = (s_gl.csm_clear_sky && max_d < 180000.0f);
	} else {
		float zk = nd_seven_gl_cloud_deck().z_bot;
		float sun_xy_len = sqrtf(s_gl.cur_sun_dir[0] * s_gl.cur_sun_dir[0] + s_gl.cur_sun_dir[1] * s_gl.cur_sun_dir[1]);
		float sun_px = (sun_xy_len > 0.05f) ? (-s_gl.cur_sun_dir[0] / sun_xy_len) : -0.70710678f;
		float sun_py = (sun_xy_len > 0.05f) ? (-s_gl.cur_sun_dir[1] / sun_xy_len) : -0.70710678f;
		float sun_slope = fminf(2.4f, 1.0f / fmaxf(0.22f, s_gl.cur_sun_dir[2]));
		float dz_lo = fmaxf(0.0f, zk - vis_max_z) * sun_slope + fminf(14000.0f, min_d * 0.045f);
		float dz_hi = fmaxf(0.0f, zk - vis_min_z) * sun_slope + fminf(14000.0f, max_d * 0.045f);
		float px0 = (float)ox + sun_px * dz_lo, px1 = (float)(ox + span_w) + sun_px * dz_lo;
		float px2 = (float)ox + sun_px * dz_hi, px3 = (float)(ox + span_w) + sun_px * dz_hi;
		float py0 = (float)oy + sun_py * dz_lo, py1 = (float)(oy + span_h) + sun_py * dz_lo;
		float py2 = (float)oy + sun_py * dz_hi, py3 = (float)(oy + span_h) + sun_py * dz_hi;
		float rx = fmaxf(fmaxf(fabsf(px0 - s_gl.csm_win.cx), fabsf(px1 - s_gl.csm_win.cx)),
		                 fmaxf(fabsf(px2 - s_gl.csm_win.cx), fabsf(px3 - s_gl.csm_win.cx)));
		float ry = fmaxf(fmaxf(fabsf(py0 - s_gl.csm_win.cy), fabsf(py1 - s_gl.csm_win.cy)),
		                 fmaxf(fabsf(py2 - s_gl.csm_win.cy), fabsf(py3 - s_gl.csm_win.cy)));
		csm_safe = (max_d <= 140000.0f &&
		            rx <= 0.72f * s_gl.csm_win.half &&
		            ry <= 0.72f * s_gl.csm_win.half);
	}

	uint32_t max_water_q = (uint32_t)nd_seven_gl_max_water_queue();
	bool water_eligible = (!is_dry && terrain_sea_lvl > -900.0f && s_gl.water_count < max_water_q);
	bool water_occluded = false;
	if (water_eligible && nd_seven_is_water_occluded_at(ox, oy, span_w, span_h, terrain_sea_lvl, eff_pdef)) {
		water_occluded = true;
		s_gl.water_culled_occ2d++;
	}
	bool split_water_range = (s_gl.scene_ok && s_gl.water_pipe.prog && s_gl.cur_dist <= 5500.0f);
	bool can_split_water = (water_eligible && !water_occluded && split_water_range);
	bool use_seabed_shader = can_split_water;

	int want_var = ND_TERR_VAR_FULL;
	if (is_dry && is_near && csm_safe && s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].prog)
		want_var = ND_TERR_VAR_DRY_NEAR;
	else if (is_macro && min_d > 44500.0f && s_gl.terrain_pipes[ND_TERR_VAR_ORBIT].prog)
		want_var = ND_TERR_VAR_ORBIT;
	else if (is_macro && csm_safe && s_gl.terrain_pipes[ND_TERR_VAR_MACRO].prog)
		want_var = ND_TERR_VAR_MACRO;
	else if (is_macro && s_gl.terrain_pipes[ND_TERR_VAR_MACRO_FAR].prog)
		want_var = ND_TERR_VAR_MACRO_FAR;
	else if (is_dry && csm_safe && s_gl.terrain_pipes[ND_TERR_VAR_DRY_CSM].prog)
		want_var = ND_TERR_VAR_DRY_CSM;
	else if (use_seabed_shader && is_near && csm_safe && s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR].prog) {
		want_var = ND_TERR_VAR_SEABED_NEAR;
		if (can_split_water)
			s_gl.terrain_split_water_pending = true;
	} else if (use_seabed_shader && csm_safe && s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].prog) {
		want_var = ND_TERR_VAR_SEABED_MID;
		if (can_split_water)
			s_gl.terrain_split_water_pending = true;
	}

	/* Graceful Tier A fallback while Tier B FULL / MACRO / MACRO_FAR / ORBIT finish compiling in background */
	if (!s_gl.terrain_pipes[want_var].prog) {
		if (use_seabed_shader && s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].prog) {
			want_var = ND_TERR_VAR_SEABED_MID;
			if (can_split_water)
				s_gl.terrain_split_water_pending = true;
		} else if (use_seabed_shader && s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR].prog) {
			want_var = ND_TERR_VAR_SEABED_NEAR;
			if (can_split_water)
				s_gl.terrain_split_water_pending = true;
		} else if (s_gl.terrain_pipes[ND_TERR_VAR_DRY_CSM].prog) {
			want_var = ND_TERR_VAR_DRY_CSM;
		} else if (s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].prog) {
			want_var = ND_TERR_VAR_DRY_NEAR;
		} else if (s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].prog) {
			want_var = ND_TERR_VAR_SEABED_MID;
			if (can_split_water)
				s_gl.terrain_split_water_pending = true;
		} else {
			return;
		}
	}

	int want_seabed_st = (can_split_water &&
	                      (want_var == ND_TERR_VAR_SEABED_NEAR || want_var == ND_TERR_VAR_SEABED_MID)) ? 1 : 0;

	/* Flush deferred terrain batch before enqueue if queue is full */
	if (s_gl.terr_draw_count >= MAX_TERR_DRAW_QUEUE)
		gl_flush_terrain_queue();

	/* Find or register celestial body transform table entry (computed once per body per pass) */
	int body_idx = -1;
	for (uint32_t bi = 0u; bi < s_gl.terr_body_count; bi++) {
		const gl_terr_body_t *b = &s_gl.terr_bodies[bi];
		if (b->world == world &&
		    b->pdef.major_r == eff_pdef->major_r &&
		    b->pdef.minor_r == eff_pdef->minor_r &&
		    memcmp(b->pdef.center, eff_pdef->center, sizeof(eff_pdef->center)) == 0 &&
		    memcmp(b->pdef.rot, eff_pdef->rot, sizeof(eff_pdef->rot)) == 0) {
			body_idx = (int)bi;
			break;
		}
	}
	if (body_idx < 0) {
		if (s_gl.terr_body_count >= MAX_TERR_BODIES)
			gl_flush_terrain_queue();
		body_idx = (int)(s_gl.terr_body_count++);
		gl_terr_body_t *b = &s_gl.terr_bodies[body_idx];
		b->world = world;
		b->pdef = *eff_pdef;

		double p0_chunk[3];
		torus_frame_double((double)s_gl.cur_tx, (double)s_gl.cur_ty, 0.0, eff_pdef, p0_chunk, NULL, NULL, NULL);
		b->rel_center[0] = (float)(p0_chunk[0] - s_gl.cur_origin[0]);
		b->rel_center[1] = (float)(p0_chunk[1] - s_gl.cur_origin[1]);
		b->rel_center[2] = (float)(p0_chunk[2] - s_gl.cur_origin[2]);
		bool has_rot = (eff_pdef->rot[0] != 0.0f || eff_pdef->rot[4] != 0.0f || eff_pdef->rot[8] != 0.0f);
		float rot_mat4[16] = {
			has_rot ? eff_pdef->rot[0] : 1.0f, has_rot ? eff_pdef->rot[3] : 0.0f, has_rot ? eff_pdef->rot[6] : 0.0f, 0.0f,
			has_rot ? eff_pdef->rot[1] : 0.0f, has_rot ? eff_pdef->rot[4] : 1.0f, has_rot ? eff_pdef->rot[7] : 0.0f, 0.0f,
			has_rot ? eff_pdef->rot[2] : 0.0f, has_rot ? eff_pdef->rot[5] : 0.0f, has_rot ? eff_pdef->rot[8] : 1.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f
		};
		memcpy(b->rot_mat4, rot_mat4, sizeof(rot_mat4));

		/* Pack ONE canonical continuous multi-scale surface descriptor (elev + canopy + rock) for GPU evaluation */
		chaff_surf_t esurf, csurf, rsurf;
		nd_field_get_elev_surf(world, &esurf);
		nd_cover_get_surfs(world, &csurf, &rsurf);
		chaff_surf_pack_ubo(&esurf, &b->surf_ubo.surf);
		chaff_surf_pack_ubo(&csurf, &b->surf_ubo.canopy_surf);
		chaff_surf_pack_ubo(&rsurf, &b->surf_ubo.rock_surf);
		nd_field_get_elev_params(world, NULL,
		                         &b->surf_ubo.uSurfBounds[0],
		                         &b->surf_ubo.uSurfBounds[1]);
		nd_seven_tree_fade_bounds(nd_seven_get_detail_scale(),
		                          &b->surf_ubo.uSurfBounds[2],
		                          &b->surf_ubo.uSurfBounds[3]);
	}
	const float *rel_center = s_gl.terr_bodies[body_idx].rel_center;
	const float *rot_mat4 = s_gl.terr_bodies[body_idx].rot_mat4;

	bool clamp_sea = (!want_seabed_st && !is_dry && terrain_sea_lvl > -900.0f &&
	                  terrain_sea_lvl <= (float)nd_field_water_level(world) + 0.5f);
	float surf_min_z = clamp_sea ? fmaxf(min_z, terrain_sea_lvl) : min_z;
	float surf_max_z = clamp_sea ? fmaxf(max_z, terrain_sea_lvl) : max_z;
	uint8_t grid_lod;
	bool hi_dist = (slot->last_grid_lod == 2u) ? (s_gl.cur_dist >= 185000.0f) : (s_gl.cur_dist >= 200000.0f);
	bool hi_relief = ((surf_max_z - surf_min_z) >= 80.0f);
	bool has_land = (!clamp_sea || surf_max_z > terrain_sea_lvl + 1.0f);
	if (level == 0u || level >= 11u || hi_relief || (hi_dist && has_land))
		grid_lod = 2u; /* 48x48 HI (preserves crisp hill/mountain silhouettes & morphs to 24x24) */
	else
		grid_lod = 1u; /* 24x24 LO (flat ocean & gentle lowland plains; exact 1:2 border alignment) */
	slot->last_grid_lod = grid_lod;

	static const float k_grid_quads_f[3] = {
		(float)GL_GRID_QUADS_MACRO,
		(float)GL_GRID_QUADS_LO,
		(float)GL_GRID_QUADS_HI
	};
	float morph_start = 0.0f;
	float morph_inv_range = 0.0f;
	if (level < 12u && s_gl.lod_px_scale > 0.0f && world == s_gl.cur_pdef.world_id) {
		float sx = (s_gl.lod_torus_sx > 0.05f) ? s_gl.lod_torus_sx : 1.0f;
		float sy = (s_gl.lod_torus_sy > 0.05f) ? s_gl.lod_torus_sy : 1.0f;
		float sp_w = (float)span_w * sx;
		float sp_h = (float)span_h * sy;
		float max_sp = (sp_w > sp_h) ? sp_w : sp_h;
		float split_dist = (2.0f * max_sp) * s_gl.lod_px_scale;
		if (split_dist > 1.0f) {
			morph_start = 0.62f * split_dist;
			morph_inv_range = 1.0f / (0.33f * split_dist);
		}
	}
	float reveal_morph = 0.0f;
	if (s_gl.cur_anim_time > 0.0f && slot->reveal_start_time >= 0.0f) {
		float age = s_gl.cur_anim_time - slot->reveal_start_time;
		if (age >= 0.0f && age < 0.22f) {
			float u = 1.0f - (age / 0.22f);
			reveal_morph = u * u * 0.999f;
		}
	}

	/* Defer terrain draw into instanced batch queue (flushed once in gl_end_terrain_pass) */
	gl_terr_draw_item_t *it = &s_gl.terr_draw_q[s_gl.terr_draw_count++];
	it->inst.orig_span[0]  = (float)ox;
	it->inst.orig_span[1]  = (float)oy;
	it->inst.orig_span[2]  = (float)span_w;
	it->inst.orig_span[3]  = (float)span_h;
	it->inst.rel_layers[0] = (float)((double)ox - (double)s_gl.cur_tx);
	it->inst.rel_layers[1] = (float)((double)oy - (double)s_gl.cur_ty);
	it->inst.rel_layers[2] = (float)slot_idx;
	it->inst.rel_layers[3] = 0.0f;
	it->inst.meta[0]       = terrain_sea_lvl;
	it->inst.meta[1]       = morph_start;
	it->inst.meta[2]       = morph_inv_range;
	it->inst.meta[3]       = k_grid_quads_f[grid_lod] + reveal_morph;
	it->inst.height_z[0]   = slot->base_z_wu;
	it->inst.height_z[1]   = min_z;
	it->inst.height_z[2]   = max_z;
	it->inst.height_z[3]   = clamp_sea ? 1.0f : 0.0f;
	it->sort_dist = d_ctr;
	it->body_idx  = (uint8_t)body_idx;
	it->variant   = (uint8_t)want_var;
	it->grid_lod  = grid_lod;
	it->seabed_st = (uint8_t)want_seabed_st;
	it->sort_key  = (uint16_t)(((uint16_t)body_idx << 8) |
	                           ((uint16_t)want_var << 3) |
	                           ((uint16_t)want_seabed_st << 2) |
	                           (uint16_t)(3u - grid_lod));

	/* Enqueue primary-world near-field chunks (Level <= 1) for depth-only terrain shadow casting
	 * into tree_shadow_fbo so ridges, cliffs, and hills cast directional shadows onto lowlands. */
	if (world == s_gl.cur_pdef.world_id && level <= 1 &&
	    s_gl.tree_shadow_ready && !s_gl.tree_shadow_skip_write && s_gl.terrain_shadow_pipe.prog &&
	    s_gl.cur_dist < 2300.0f && s_gl.terr_shadow_q_count < MAX_TERR_SHADOW_QUEUE) {
		float sh_pad = s_gl.tree_shadow_write_half_xy + (float)span_w;
		float cx = (float)ox + (float)span_w * 0.5f;
		float cy = (float)oy + (float)span_h * 0.5f;
		if (fabsf(cx - s_gl.tree_shadow_write_origin[0]) <= sh_pad &&
		    fabsf(cy - s_gl.tree_shadow_write_origin[1]) <= sh_pad) {
			gl_terr_shadow_chunk_t *sq = &s_gl.terr_shadow_q[s_gl.terr_shadow_q_count++];
			sq->slot_layer = (uint16_t)slot_idx;
			sq->ox = (float)ox;
			sq->oy = (float)oy;
			sq->span_w = (float)span_w;
			sq->span_h = (float)span_h;
			sq->base_z_wu = slot->base_z_wu;
		}
	}

	/* Queue the water surface of this wet chunk for Stage 8 seabed optics & submerged-object pass */
	if (water_eligible && !water_occluded) {
		gl_water_chunk_t *wq = &s_gl.water_queue[s_gl.water_count++];
		wq->ox = ox;
		wq->oy = oy;
		wq->span_w = span_w;
		wq->span_h = span_h;
		wq->level = level;
		wq->has_deep = (want_seabed_st && min_z < terrain_sea_lvl - 120.0f) ? 1u : 0u;
		if (wq->has_deep)
			s_gl.water_deep_pending = true;
		wq->sea_level = terrain_sea_lvl;
		wq->base_z_wu = slot->base_z_wu;
		wq->slot_layer = (uint16_t)slot_idx;
		wq->rel_center[0] = rel_center[0];
		wq->rel_center[1] = rel_center[1];
		wq->rel_center[2] = rel_center[2];
		for (int k = 0; k < 16; k++) wq->rot_mat4[k] = rot_mat4[k];
		wq->major_r = eff_pdef->major_r;
		wq->minor_r = eff_pdef->minor_r;
	}
}

void nd_seven_gl_flush_water(void)
{
	/* Hardware stencil-backed water composite (compatible with 4 B/px GL_R11F_G11F_B10F):
	 * Pass 0 (stencil & 0x09 == 0x08, uWaterMode = 0): SEABED_* terrain chunks needing Stage 8 ocean optics.
	 * Pass 1 (stencil & 0x09 == 0x01, uWaterMode = 1): submerged mesh3d/billboard cores needing refracted absorption.
	 * Pass 2 (stencil & 0x09 == 0x00, uWaterMode = 2, depth write ON): deep-ocean surface chunks whose seabed
	 *        sits kilometers below sea level (outside screen/stencil footprint); dry land is rejected by GL_LEQUAL. */
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.water_pipe.prog || s_gl.water_count == 0 ||
	    (!s_gl.sprites_in_water && !s_gl.terrain_split_water_pending && !s_gl.water_deep_pending) ||
	    !s_gl.scene_ok || s_gl.cur_dist > 5500.0f) {
		s_gl.water_count = 0;
		s_gl.terrain_split_water_pending = false;
		s_gl.water_deep_pending = false;
		return;
	}

	gl_end_terrain_pass();
	gl_resolve_scene(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glTimerBegin(ND_GPU_PASS_WATER);

	glUseProgram(s_gl.water_pipe.prog);
	gl_bind_csm(s_gl.water_pipe.uCloudShadowMap);
	gl_bind_terr_horizon(s_gl.water_pipe.uTerrHorizonMap, 9);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);

	glActiveTexture(GL_TEXTURE0 + 4);
	glBindTexture(GL_TEXTURE_2D, s_gl.res_color_tex);
	glUniform1i(s_gl.water_pipe.uSceneColor, 4);
	glActiveTexture(GL_TEXTURE0 + 5);
	glBindTexture(GL_TEXTURE_2D, s_gl.res_depth_tex);
	glUniform1i(s_gl.water_pipe.uSceneDepth, 5);
	if (s_gl.noise2d_tex) {
		glActiveTexture(GL_TEXTURE0 + 13);
		glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
	}
	if (s_gl.noise3d_tex) {
		glActiveTexture(GL_TEXTURE0 + 14);
		glBindTexture(GL_TEXTURE_3D, s_gl.noise3d_tex);
	}
	glActiveTexture(GL_TEXTURE0);
	glUniform1i(s_gl.water_pipe.uHeightTex, 0);
	glUniform1i(s_gl.water_pipe.uSubstrateTex, 1);
	uint32_t rw = s_gl.render_w ? s_gl.render_w : s_gl.scene_w;
	uint32_t rh = s_gl.render_h ? s_gl.render_h : s_gl.scene_h;
	glUniform2f(s_gl.water_pipe.uViewport, (float)s_gl.scene_w, (float)s_gl.scene_h);
	if (s_gl.water_pipe.uSceneUvScale >= 0) {
		float sx = (s_gl.scene_w > 0) ? ((float)rw / (float)s_gl.scene_w) : 1.0f;
		float sy = (s_gl.scene_h > 0) ? ((float)rh / (float)s_gl.scene_h) : 1.0f;
		glUniform2f(s_gl.water_pipe.uSceneUvScale, sx, sy);
	}
	glUniform2f(s_gl.water_pipe.uNearFar, s_gl.cur_near, s_gl.cur_far);
	glUniform2f(s_gl.water_pipe.uProjScale, s_gl.cur_tan_half * s_gl.cur_aspect, s_gl.cur_tan_half);

	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);
	glEnable(GL_CULL_FACE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
	glEnable(GL_STENCIL_TEST);
	glStencilMask(0);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

	glUniform1f(s_gl.water_pipe.uHeightScale, 1.0f);
	glUniform4f(s_gl.water_pipe.uLambWakeHead,
	            s_gl.cur_wake_head[0], s_gl.cur_wake_head[1],
	            s_gl.cur_wake_head[2], s_gl.cur_wake_head[3]);
	glUniformMatrix4fv(s_gl.water_pipe.uLambWakeXYT0, 1, GL_FALSE, &s_gl.cur_wake_xyt[0][0]);
	glUniformMatrix4fv(s_gl.water_pipe.uLambWakeXYT1, 1, GL_FALSE, &s_gl.cur_wake_xyt[4][0]);
	glUniformMatrix4fv(s_gl.water_pipe.uLambWakeVel0, 1, GL_FALSE, &s_gl.cur_wake_vel[0][0]);
	glUniformMatrix4fv(s_gl.water_pipe.uLambWakeVel1, 1, GL_FALSE, &s_gl.cur_wake_vel[4][0]);
	glEnableVertexAttribArray(0);

	GLuint bound_w_vbo = 0;
	bool has_body = false;
	float last_rel_center[3] = { 0.0f, 0.0f, 0.0f };
	float last_rot[16] = { 0.0f };
	float last_major_r = -1.0f, last_minor_r = -1.0f;
	bool has_sea = false;
	float last_sea_level = 0.0f;
	bool wrote_depth = false;

	for (int pass = 0; pass < 3; pass++) {
		if (pass == 0 && !s_gl.terrain_split_water_pending)
			continue;
		if (pass == 1 && !s_gl.sprites_in_water)
			continue;
		if (pass == 2 && !s_gl.water_deep_pending)
			continue;

		GLint st_ref = (pass == 0) ? 0x08 : ((pass == 1) ? 0x01 : 0x00);
		glStencilFunc(GL_EQUAL, st_ref, 0x09);
		glDepthMask((pass == 2) ? GL_TRUE : GL_FALSE);
		if (pass == 2)
			wrote_depth = true;
		if (s_gl.water_pipe.uWaterMode >= 0)
			glUniform1i(s_gl.water_pipe.uWaterMode, pass);

		for (uint32_t i = 0; i < s_gl.water_count; i++) {
			const gl_water_chunk_t *chk = &s_gl.water_queue[i];
			if (pass == 2 && !chk->has_deep)
				continue;
			GLuint w_vbo = 0, w_ibo = 0;
			GLsizei w_indices = 0;
			select_grid_buffers(chk->level, chk->ox, chk->oy, chk->span_w, chk->span_h, &w_vbo, &w_ibo, &w_indices);

			if (w_vbo != bound_w_vbo) {
				lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ARRAY_BUFFER, w_vbo);
				lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 0, 2, GL_FLOAT, GL_FALSE, 8, 0);
				lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ELEMENT_ARRAY_BUFFER, w_ibo);
				bound_w_vbo = w_vbo;
			}

			if (s_gl.water_pipe.uChunkLayers >= 0)
				lam_gl_cmd_uniform3f(&s_gl.cmd_buf, s_gl.water_pipe.uChunkLayers,
				                     (float)chk->slot_layer, 0.0f, chk->base_z_wu);

			if (!has_body ||
			    chk->rel_center[0] != last_rel_center[0] ||
			    chk->rel_center[1] != last_rel_center[1] ||
			    chk->rel_center[2] != last_rel_center[2] ||
			    chk->major_r != last_major_r || chk->minor_r != last_minor_r ||
			    memcmp(chk->rot_mat4, last_rot, sizeof(last_rot)) != 0) {
				lam_gl_cmd_uniform3f(&s_gl.cmd_buf, s_gl.water_pipe.uPlanetCenter,
				                     chk->rel_center[0], chk->rel_center[1], chk->rel_center[2]);
				lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, s_gl.water_pipe.uBodyRot, GL_FALSE, chk->rot_mat4);
				lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.water_pipe.uTorusRadii, chk->major_r, chk->minor_r);
				memcpy(last_rel_center, chk->rel_center, sizeof(last_rel_center));
				memcpy(last_rot, chk->rot_mat4, sizeof(last_rot));
				last_major_r = chk->major_r;
				last_minor_r = chk->minor_r;
				has_body = true;
			}

			lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.water_pipe.uChunkOrigin, (float)chk->ox, (float)chk->oy);
			lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.water_pipe.uChunkRelOrigin,
			                     (float)((double)chk->ox - (double)s_gl.cur_tx),
			                     (float)((double)chk->oy - (double)s_gl.cur_ty));
			lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.water_pipe.uChunkSpan, (float)chk->span_w, (float)chk->span_h);
			if (!has_sea || chk->sea_level != last_sea_level) {
				lam_gl_cmd_uniform1f(&s_gl.cmd_buf, s_gl.water_pipe.uSeaLevel, chk->sea_level);
				last_sea_level = chk->sea_level;
				has_sea = true;
			}

			lam_gl_cmd_draw_elements(&s_gl.cmd_buf, GL_TRIANGLES, w_indices, GL_UNSIGNED_SHORT, 0);
			if (s_gl.indirect_cmd_count < ND_GPU_INDIRECT_MAX) {
				nd_gpu_draw_elements_indirect_cmd_t *cmd = &s_gl.indirect_cmds[s_gl.indirect_cmd_count++];
				cmd->count = (uint32_t)w_indices;
				cmd->instance_count = 1u;
				cmd->first_index = 0u;
				cmd->base_vertex = 0;
				cmd->base_instance = s_gl.indirect_cmd_count - 1u;
			}
		}
		gl_flush_cmd_ring();
	}
	glTimerEnd(ND_GPU_PASS_WATER);

	glDisable(GL_CULL_FACE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
	glDisable(GL_STENCIL_TEST);
	glStencilMask(0xFF);
	glEnable(GL_BLEND);
	glActiveTexture(GL_TEXTURE0);
	/* Pass 2 writes deep-ocean surface depth; invalidate resolved depth so clouds/post see it. */
	if (wrote_depth)
		s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;
	s_gl.water_count = 0;
	s_gl.terrain_split_water_pending = false;
	s_gl.water_deep_pending = false;
}

void gl_flush_terrain_shadows_to_fbo(void)
{
	if (!s_gl.terrain_shadow_pipe.prog || s_gl.terr_shadow_q_count == 0)
		return;
	gl_end_terrain_pass();
	glUseProgram(s_gl.terrain_shadow_pipe.prog);
	glUniform1f(s_gl.terrain_shadow_pipe.uHeightScale, 1.0f);
	if (s_gl.terrain_shadow_pipe.uTreeShadowWriteOrigin >= 0)
		glUniform3fv(s_gl.terrain_shadow_pipe.uTreeShadowWriteOrigin, 1, s_gl.tree_shadow_write_origin);
	if (s_gl.terrain_shadow_pipe.uTreeShadowWriteVP >= 0)
		glUniformMatrix4fv(s_gl.terrain_shadow_pipe.uTreeShadowWriteVP, 1, GL_FALSE, s_gl.tree_shadow_write_vp);

	glBindBuffer(GL_ARRAY_BUFFER, s_gl.grid_vbo_hi);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.grid_ibo_hi);

	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(2.0f, 3.0f);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
	glUniform1i(s_gl.terrain_shadow_pipe.uHeightTex, 0);

	for (uint32_t i = 0; i < s_gl.terr_shadow_q_count; i++) {
		const gl_terr_shadow_chunk_t *sq = &s_gl.terr_shadow_q[i];
		if (s_gl.terrain_shadow_pipe.uChunkLayer >= 0)
			lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.terrain_shadow_pipe.uChunkLayer,
			                     (float)sq->slot_layer, sq->base_z_wu);
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.terrain_shadow_pipe.uChunkOrigin, sq->ox, sq->oy);
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.terrain_shadow_pipe.uChunkSpan, sq->span_w, sq->span_h);
		lam_gl_cmd_draw_elements(&s_gl.cmd_buf, GL_TRIANGLES, GL_TOTAL_INDICES_HI, GL_UNSIGNED_SHORT, 0);
	}
	gl_flush_cmd_ring();

	glDisable(GL_POLYGON_OFFSET_FILL);
	s_gl.terr_shadow_q_count = 0;
}

