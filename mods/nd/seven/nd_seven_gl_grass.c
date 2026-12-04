/*
 * nd_seven_gl_grass.c — Thin GPU-only grass tuft mesh, VBO cache & instanced draw pass.
 *
 * Layer 3 backend (Phase 4A): zero world-generation logic (no field sampling,
 * cover evaluation, or room-object expansion). Layer 1 (nd_flora_build_grass_chunk)
 * computes 40-byte nd_grass_tuft_t arrays on CPU; this module only owns the
 * static tuft blade geometry, per-chunk VBO LRU cache, and instanced draw pass.
 */

#include "nd_seven_gl_internal.h"
#include "nd_seven_veg.h"

#include <math.h>
#include <string.h>

typedef struct {
	float pos_h[4];  /* xyz = local tuft pos, w = heightT [0..1] */
	float norm_t[4]; /* xyz = curved normal, w = bladeKind (0=outer, 0.5=inner, 1=clover) */
} gl_grass_vert_t;

void nd_seven_gl_init_grass_mesh(void)
{
	/* 5 gracefully arching tapered 3D grass blades (7 verts, 5 tris each) +
	 * 2 low broad ground-hugging clover leaves (4 verts, 2 tris each) = 43 verts, 29 tris (87 indices). */
	gl_grass_vert_t verts[48];
	uint16_t idx[96];
	int vc = 0, ic = 0;

	static const float b_ang[5]  = { 0.12f, 1.38f, 2.61f, 3.89f, 5.14f };
	static const float b_rad[5]  = { 0.30f, 0.14f, 0.34f, 0.20f, 0.28f };
	static const float b_h[5]    = { 1.00f, 0.84f, 0.94f, 0.74f, 0.88f };
	static const float b_lean[5] = { 0.44f, 0.24f, 0.48f, 0.32f, 0.40f };
	static const float b_w[5]    = { 0.145f, 0.130f, 0.150f, 0.125f, 0.138f };
	static const float b_kind[5] = { 0.0f, 0.5f, 0.0f, 0.5f, 0.0f };
	static const float seg_t[3]  = { 0.0f, 0.36f, 0.72f };
	static const float seg_w[3]  = { 1.0f, 0.76f, 0.42f };

	for (int b = 0; b < 5; b++) {
		float ca = cosf(b_ang[b]), sa = sinf(b_ang[b]);
		float px = -sa, py = ca; /* transverse width axis */
		float rx = ca * b_rad[b], ry = sa * b_rad[b];
		int base = vc;

		for (int s = 0; s < 3; s++) {
			float t = seg_t[s];
			float arch = t * t * b_lean[b];
			float z = t * b_h[b] * (1.0f - 0.14f * t * t);
			float hw = b_w[b] * seg_w[s];
			/* Tangent along blade spine -> outward normal */
			float tx = ca * (2.0f * t * b_lean[b]);
			float ty = sa * (2.0f * t * b_lean[b]);
			float tz = b_h[b] * (1.0f - 0.42f * t * t);
			float nx0 = ca * tz, ny0 = sa * tz, nz0 = -(tx * ca + ty * sa) + 0.55f;
			float nlen = sqrtf(nx0 * nx0 + ny0 * ny0 + nz0 * nz0 + 1e-6f);
			nx0 /= nlen; ny0 /= nlen; nz0 /= nlen;

			for (int side = -1; side <= 1; side += 2) {
				float sf = (float)side;
				gl_grass_vert_t *v = &verts[vc++];
				v->pos_h[0] = rx + ca * arch + px * (hw * sf);
				v->pos_h[1] = ry + sa * arch + py * (hw * sf);
				v->pos_h[2] = z;
				v->pos_h[3] = t * b_h[b];
				/* V-fold normal bevel across blade width catches grazing specular light */
				float bnx = nx0 + px * (0.28f * sf);
				float bny = ny0 + py * (0.28f * sf);
				float bnz = nz0;
				float bl = sqrtf(bnx * bnx + bny * bny + bnz * bnz + 1e-6f);
				v->norm_t[0] = bnx / bl;
				v->norm_t[1] = bny / bl;
				v->norm_t[2] = bnz / bl;
				v->norm_t[3] = b_kind[b];
			}
		}
		/* Pointed tip vertex */
		{
			gl_grass_vert_t *v = &verts[vc++];
			v->pos_h[0] = rx + ca * b_lean[b];
			v->pos_h[1] = ry + sa * b_lean[b];
			v->pos_h[2] = b_h[b] * 0.86f;
			v->pos_h[3] = b_h[b];
			float bnx = ca * 0.45f, bny = sa * 0.45f, bnz = 0.89f;
			float bl = sqrtf(bnx * bnx + bny * bny + bnz * bnz + 1e-6f);
			v->norm_t[0] = bnx / bl;
			v->norm_t[1] = bny / bl;
			v->norm_t[2] = bnz / bl;
			v->norm_t[3] = b_kind[b];
		}

		/* 2 quads (4 tris) + 1 tip cap tri = 5 tris */
		for (int s = 0; s < 2; s++) {
			uint16_t a0 = (uint16_t)(base + s * 2);
			uint16_t a1 = (uint16_t)(a0 + 1);
			uint16_t b0 = (uint16_t)(a0 + 2);
			uint16_t b1 = (uint16_t)(a0 + 3);
			idx[ic++] = a0; idx[ic++] = a1; idx[ic++] = b1;
			idx[ic++] = a0; idx[ic++] = b1; idx[ic++] = b0;
		}
		idx[ic++] = (uint16_t)(base + 4);
		idx[ic++] = (uint16_t)(base + 5);
		idx[ic++] = (uint16_t)(base + 6);
	}

	/* 2 low broad ground-hugging clover / forest-turf leaves */
	static const float c_ang[2] = { 0.82f, 3.96f };
	for (int c = 0; c < 2; c++) {
		float ca = cosf(c_ang[c]), sa = sinf(c_ang[c]);
		float px = -sa, py = ca;
		int base = vc;
		float pts[4][4] = {
			{ ca * 0.08f, sa * 0.08f, 0.10f, 0.14f },
			{ ca * 0.44f - px * 0.34f, sa * 0.44f - py * 0.34f, 0.24f, 0.26f },
			{ ca * 0.44f + px * 0.34f, sa * 0.44f + py * 0.34f, 0.24f, 0.26f },
			{ ca * 0.82f, sa * 0.82f, 0.19f, 0.30f }
		};
		for (int k = 0; k < 4; k++) {
			gl_grass_vert_t *v = &verts[vc++];
			v->pos_h[0] = pts[k][0];
			v->pos_h[1] = pts[k][1];
			v->pos_h[2] = pts[k][2];
			v->pos_h[3] = pts[k][3];
			v->norm_t[0] = ca * 0.22f;
			v->norm_t[1] = sa * 0.22f;
			v->norm_t[2] = 0.975f;
			v->norm_t[3] = 1.0f;
		}
		idx[ic++] = (uint16_t)(base + 0); idx[ic++] = (uint16_t)(base + 1); idx[ic++] = (uint16_t)(base + 2);
		idx[ic++] = (uint16_t)(base + 1); idx[ic++] = (uint16_t)(base + 3); idx[ic++] = (uint16_t)(base + 2);
	}

	s_gl.grass_vbo = glCreateBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, s_gl.grass_vbo);
	glBufferData(GL_ARRAY_BUFFER, verts, (GLsizei)((size_t)vc * sizeof(gl_grass_vert_t)), GL_STATIC_DRAW);

	s_gl.grass_ibo = glCreateBuffer();
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.grass_ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx, (GLsizei)((size_t)ic * sizeof(uint16_t)), GL_STATIC_DRAW);
	s_gl.grass_idx_count = (GLsizei)ic;

	/* Mid-range LOD grass tuft: 3 arched blades (5 verts, 3 tris each), 0 clover = 15 verts, 9 tris (27 indices) */
	{
		gl_grass_vert_t lverts[20];
		uint16_t lidx[32];
		int lvc = 0, lic = 0;
		static const float lb_ang[3]  = { 0.12f, 2.21f, 4.30f };
		static const float lb_rad[3]  = { 0.28f, 0.30f, 0.26f };
		static const float lb_h[3]    = { 1.00f, 0.92f, 0.86f };
		static const float lb_lean[3] = { 0.44f, 0.46f, 0.38f };
		static const float lb_w[3]    = { 0.175f, 0.180f, 0.168f };
		static const float lb_kind[3] = { 0.0f, 0.5f, 0.0f };
		static const float lseg_t[2]  = { 0.0f, 0.48f };
		static const float lseg_w[2]  = { 1.0f, 0.60f };

		for (int b = 0; b < 3; b++) {
			float ca = cosf(lb_ang[b]), sa = sinf(lb_ang[b]);
			float px = -sa, py = ca;
			float rx = ca * lb_rad[b], ry = sa * lb_rad[b];
			int base = lvc;

			for (int s = 0; s < 2; s++) {
				float t = lseg_t[s];
				float arch = t * t * lb_lean[b];
				float z = t * lb_h[b] * (1.0f - 0.14f * t * t);
				float hw = lb_w[b] * lseg_w[s];
				float tx = ca * (2.0f * t * lb_lean[b]);
				float ty = sa * (2.0f * t * lb_lean[b]);
				float tz = lb_h[b] * (1.0f - 0.42f * t * t);
				float nx0 = ca * tz, ny0 = sa * tz, nz0 = -(tx * ca + ty * sa) + 0.55f;
				float nlen = sqrtf(nx0 * nx0 + ny0 * ny0 + nz0 * nz0 + 1e-6f);
				nx0 /= nlen; ny0 /= nlen; nz0 /= nlen;

				for (int side = -1; side <= 1; side += 2) {
					float sf = (float)side;
					gl_grass_vert_t *v = &lverts[lvc++];
					v->pos_h[0] = rx + ca * arch + px * (hw * sf);
					v->pos_h[1] = ry + sa * arch + py * (hw * sf);
					v->pos_h[2] = z;
					v->pos_h[3] = t * lb_h[b];
					float bnx = nx0 + px * (0.28f * sf);
					float bny = ny0 + py * (0.28f * sf);
					float bnz = nz0;
					float bl = sqrtf(bnx * bnx + bny * bny + bnz * bnz + 1e-6f);
					v->norm_t[0] = bnx / bl;
					v->norm_t[1] = bny / bl;
					v->norm_t[2] = bnz / bl;
					v->norm_t[3] = lb_kind[b];
				}
			}
			{
				gl_grass_vert_t *v = &lverts[lvc++];
				v->pos_h[0] = rx + ca * lb_lean[b];
				v->pos_h[1] = ry + sa * lb_lean[b];
				v->pos_h[2] = lb_h[b] * 0.86f;
				v->pos_h[3] = lb_h[b];
				float bnx = ca * 0.45f, bny = sa * 0.45f, bnz = 0.89f;
				float bl = sqrtf(bnx * bnx + bny * bny + bnz * bnz + 1e-6f);
				v->norm_t[0] = bnx / bl;
				v->norm_t[1] = bny / bl;
				v->norm_t[2] = bnz / bl;
				v->norm_t[3] = lb_kind[b];
			}
			uint16_t a0 = (uint16_t)(base + 0);
			uint16_t a1 = (uint16_t)(base + 1);
			uint16_t b0 = (uint16_t)(base + 2);
			uint16_t b1 = (uint16_t)(base + 3);
			lidx[lic++] = a0; lidx[lic++] = a1; lidx[lic++] = b1;
			lidx[lic++] = a0; lidx[lic++] = b1; lidx[lic++] = b0;
			lidx[lic++] = b0; lidx[lic++] = b1; lidx[lic++] = (uint16_t)(base + 4);
		}

		s_gl.grass_vbo_lod = glCreateBuffer();
		glBindBuffer(GL_ARRAY_BUFFER, s_gl.grass_vbo_lod);
		glBufferData(GL_ARRAY_BUFFER, lverts, (GLsizei)((size_t)lvc * sizeof(gl_grass_vert_t)), GL_STATIC_DRAW);

		s_gl.grass_ibo_lod = glCreateBuffer();
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.grass_ibo_lod);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, lidx, (GLsizei)((size_t)lic * sizeof(uint16_t)), GL_STATIC_DRAW);
		s_gl.grass_idx_count_lod = (GLsizei)lic;
	}
}

void nd_seven_gl_link_grass_pipe(gl_grass_pipe_t *gp)
{
	if (!gp->prog)
		return;
	if (!glGetProgramParameter(gp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(gp->prog);
		gp->prog = 0;
		return;
	}
	GLuint p = gp->prog;
	gl_bind_frame_ubo_prog(p);
	gp->uChunkOrigin    = glGetUniformLocation(p, "uChunkOrigin", 12);
	gp->uChunkRelOrigin = glGetUniformLocation(p, "uChunkRelOrigin", 15);
	gp->uChunkSpan      = glGetUniformLocation(p, "uChunkSpan", 10);
	gp->uSeaLevel       = glGetUniformLocation(p, "uSeaLevel", 9);
	gp->uGrassFade      = glGetUniformLocation(p, "uGrassFade", 10);
	gp->uPlanetCenter   = glGetUniformLocation(p, "uPlanetCenter", 13);
	gp->uBodyRot        = glGetUniformLocation(p, "uBodyRot", 8);
	gp->uTorusRadii     = glGetUniformLocation(p, "uTorusRadii", 11);
	gp->uCloudShadowMap = glGetUniformLocation(p, "uCloudShadowMap", 15);
	gp->uTerrHorizonMap = glGetUniformLocation(p, "uTerrHorizonMap", 15);
	gp->uTreeShadowTex  = glGetUniformLocation(p, "uTreeShadowTex", 14);
	glUseProgram(p);
	if (gp->uTerrHorizonMap >= 0) glUniform1i(gp->uTerrHorizonMap, 9);
}

static inline int32_t grass_sea_level_q(float sea_level)
{
	return (sea_level > -900.0f) ? (int32_t)floorf(sea_level * 16.0f + 0.5f) : -16000;
}

static void grass_enqueue_slot(const gl_grass_vbo_slot_t *gslot,
                               float sea_level,
                               const nd_planet_def_t *pdef)
{
	if (!gslot || gslot->tuft_count == 0u || !gslot->vbo ||
	    s_gl.grass_q_count >= MAX_GRASS_CHUNKS)
		return;

	const nd_planet_def_t *eff_pdef = pdef ? pdef : &s_gl.cur_pdef;
	float det_scale = nd_seven_get_detail_scale();
	nd_veg_stratum_t grass_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_TURF_GRASS, det_scale);

	double p0_chunk[3];
	torus_frame_double((double)s_gl.cur_tx, (double)s_gl.cur_ty, 0.0, eff_pdef,
	                   p0_chunk, NULL, NULL, NULL);
	bool has_rot = (eff_pdef->rot[0] != 0.0f || eff_pdef->rot[4] != 0.0f || eff_pdef->rot[8] != 0.0f);
	float rot_mat4[16] = {
		has_rot ? eff_pdef->rot[0] : 1.0f, has_rot ? eff_pdef->rot[3] : 0.0f, has_rot ? eff_pdef->rot[6] : 0.0f, 0.0f,
		has_rot ? eff_pdef->rot[1] : 0.0f, has_rot ? eff_pdef->rot[4] : 1.0f, has_rot ? eff_pdef->rot[7] : 0.0f, 0.0f,
		has_rot ? eff_pdef->rot[2] : 0.0f, has_rot ? eff_pdef->rot[5] : 0.0f, has_rot ? eff_pdef->rot[8] : 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	gl_grass_chunk_t *gq = &s_gl.grass_q[s_gl.grass_q_count++];
	gq->tuft_vbo = gslot->vbo;
	gq->tuft_count = gslot->tuft_count;
	gq->ox = gslot->ox;
	gq->oy = gslot->oy;
	gq->span_w = gslot->span_w;
	gq->span_h = gslot->span_h;
	gq->level = gslot->level;
	gq->sea_level = sea_level;
	gq->reveal_alpha = nd_veg_eval_arrival_fade(
		s_gl.cur_anim_time, gslot->reveal_start_t, grass_st.arrival_fade_s);
	gq->center_x = (float)gslot->ox + (float)gslot->span_w * 0.5f;
	gq->center_y = (float)gslot->oy + (float)gslot->span_h * 0.5f;
	gq->rel_center[0] = (float)(p0_chunk[0] - s_gl.cur_origin[0]);
	gq->rel_center[1] = (float)(p0_chunk[1] - s_gl.cur_origin[1]);
	gq->rel_center[2] = (float)(p0_chunk[2] - s_gl.cur_origin[2]);
	memcpy(gq->rot_mat4, rot_mat4, sizeof(rot_mat4));
	gq->major_r = eff_pdef->major_r;
	gq->minor_r = eff_pdef->minor_r;
}

bool nd_seven_gl_grass_wants_chunk(uint16_t world, uint8_t level,
                                   int32_t ox, int32_t oy, int32_t span_w, int32_t span_h,
                                   int32_t *out_grid_n)
{
	if (!s_gl.initialized || !s_gl.pipelines_ready ||
	    world != s_gl.cur_pdef.world_id || level > 1u ||
	    !s_gl.grass_pipe.prog || s_gl.grass_idx_count <= 0 ||
	    s_gl.grass_q_count >= MAX_GRASS_CHUNKS)
		return false;

	float det_scale = nd_seven_get_detail_scale();
	nd_veg_stratum_t grass_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_TURF_GRASS, det_scale);
	if (s_gl.cur_dist >= grass_st.max_cam_dist)
		return false;

	float g_pad = grass_st.emit_rad + (float)span_w * 0.5f;
	float cx = (float)ox + (float)span_w * 0.5f;
	float cy = (float)oy + (float)span_h * 0.5f;
	if (fabsf(cx - s_gl.cur_tx) > g_pad || fabsf(cy - s_gl.cur_ty) > g_pad)
		return false;

	if (out_grid_n) {
		int32_t l0_n = (det_scale < 0.75f) ? 36 : ((det_scale < 0.90f) ? 44 : 54);
		int32_t l1_n = (det_scale < 0.75f) ? 24 : ((det_scale < 0.90f) ? 28 : 34);
		*out_grid_n = (level == 0u) ? l0_n : l1_n;
	}
	return true;
}

bool nd_seven_gl_queue_cached_grass_chunk(uint16_t world, uint8_t level, uint32_t rev,
                                          int32_t ox, int32_t oy, int32_t span_w, int32_t span_h,
                                          int32_t grid_n, float sea_level,
                                          const nd_planet_def_t *pdef)
{
	int32_t sea_q = grass_sea_level_q(sea_level);
	for (int i = 0; i < MAX_GRASS_VBO_CACHE; i++) {
		gl_grass_vbo_slot_t *s = &s_gl.grass_cache[i];
		if (s->active &&
		    s->world == world && s->level == level && s->rev == rev &&
		    s->ox == ox && s->oy == oy &&
		    s->span_w == span_w && s->span_h == span_h &&
		    s->grid_n == grid_n && s->sea_level_q == sea_q) {
			s->last_touch = s_gl.frame_count;
			grass_enqueue_slot(s, sea_level, pdef);
			return true;
		}
	}
	return false;
}

bool nd_seven_gl_can_build_grass_chunk(void)
{
	if (nd_boot_is_curtain_lifted(&s_gl.boot) &&
	    !s_gl.grass_preset_changed && s_gl.grass_builds_this_frame >= 4u)
		return false;
	return true;
}

void nd_seven_gl_upload_grass_chunk(const nd_grass_chunk_data_t *data,
                                    const nd_planet_def_t *pdef)
{
	if (!data || !s_gl.initialized || !s_gl.pipelines_ready)
		return;

	int32_t sea_q = grass_sea_level_q(data->sea_level);
	int free_idx = -1;
	int oldest_idx = 0;
	uint32_t oldest_touch = 0xFFFFFFFFu;
	for (int i = 0; i < MAX_GRASS_VBO_CACHE; i++) {
		gl_grass_vbo_slot_t *s = &s_gl.grass_cache[i];
		if (s->active &&
		    s->world == data->world && s->level == data->level && s->rev == data->rev &&
		    s->ox == data->ox && s->oy == data->oy &&
		    s->span_w == data->span_w && s->span_h == data->span_h &&
		    s->grid_n == data->grid_n && s->sea_level_q == sea_q) {
			s->last_touch = s_gl.frame_count;
			grass_enqueue_slot(s, data->sea_level, pdef);
			return;
		}
		if (!s->active && free_idx < 0)
			free_idx = i;
		if (s->last_touch < oldest_touch) {
			oldest_touch = s->last_touch;
			oldest_idx = i;
		}
	}

	s_gl.grass_builds_this_frame++;
	gl_grass_vbo_slot_t *slot = &s_gl.grass_cache[(free_idx >= 0) ? free_idx : oldest_idx];
	uint32_t count = data->tuft_count;
	if (count > MAX_GRASS_TUFTS_PER_CHUNK)
		count = MAX_GRASS_TUFTS_PER_CHUNK;

	if (count > 0u && data->tufts) {
		gl_flush_cmd_ring();
		if (!slot->vbo)
			slot->vbo = glCreateBuffer();
		glBindBuffer(GL_ARRAY_BUFFER, slot->vbo);
		if (!slot->vbo_allocated) {
			glBufferData(GL_ARRAY_BUFFER, NULL,
			             (GLsizei)(MAX_GRASS_TUFTS_PER_CHUNK * sizeof(gl_grass_tuft_t)),
			             GL_STATIC_DRAW);
			slot->vbo_allocated = true;
		}
		glBufferSubData(GL_ARRAY_BUFFER, 0,
		                (GLsizei)(count * sizeof(gl_grass_tuft_t)),
		                data->tufts);
	}

	slot->active = 1;
	slot->world = data->world;
	slot->level = data->level;
	slot->rev = data->rev;
	slot->ox = data->ox;
	slot->oy = data->oy;
	slot->span_w = data->span_w;
	slot->span_h = data->span_h;
	slot->grid_n = data->grid_n;
	slot->sea_level_q = sea_q;
	slot->tuft_count = count;
	slot->reveal_start_t = (s_gl.cur_anim_time > 0.0f && !nd_boot_should_bypass_fade(&s_gl.boot))
	                     ? s_gl.cur_anim_time : -10.0f;
	slot->last_touch = s_gl.frame_count;

	grass_enqueue_slot(slot, data->sea_level, pdef);
}

void nd_seven_gl_flush_grass(void)
{
	float det_scale = nd_seven_get_detail_scale();
	nd_veg_stratum_t grass_st = nd_veg_stratum_scaled(ND_VEG_STRATUM_TURF_GRASS, det_scale);
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.grass_pipe.prog ||
	    s_gl.grass_q_count == 0 || s_gl.grass_idx_count <= 0 || s_gl.cur_dist >= grass_st.max_cam_dist) {
		s_gl.grass_q_count = 0;
		return;
	}

	int quality = nd_seven_get_quality_preset();
	bool has_lod = (s_gl.grass_vbo_lod != 0 && s_gl.grass_ibo_lod != 0 && s_gl.grass_idx_count_lod > 0);

	gl_end_terrain_pass();
	glTimerBegin(ND_GPU_PASS_GRASS);
	glUseProgram(s_gl.grass_pipe.prog);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	glDisable(GL_CULL_FACE);
	glEnable(GL_STENCIL_TEST);
	glStencilMask(0x09);
	glStencilFunc(GL_ALWAYS, 0x00, 0x09);
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	gl_bind_csm(s_gl.grass_pipe.uCloudShadowMap);
	gl_bind_terr_horizon(s_gl.grass_pipe.uTerrHorizonMap, 9);
	gl_bind_tree_shadow_read(s_gl.grass_pipe.uTreeShadowTex);
	if (s_gl.noise2d_tex) {
		glActiveTexture(GL_TEXTURE0 + 13);
		glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex);
		glActiveTexture(GL_TEXTURE0);
	}

	glEnableVertexAttribArray(0);
	glVertexAttribDivisor(0, 0);
	glEnableVertexAttribArray(1);
	glVertexAttribDivisor(1, 0);
	glEnableVertexAttribArray(2);
	glVertexAttribDivisor(2, 1);
	glEnableVertexAttribArray(3);
	glVertexAttribDivisor(3, 1);
	glEnableVertexAttribArray(4);
	glVertexAttribDivisor(4, 1);
	glEnableVertexAttribArray(5);
	glVertexAttribDivisor(5, 1);

	int bound_lod = -1;
	uint32_t drawn_grass = 0u;
	GLsizei active_idx_count = s_gl.grass_idx_count;
	for (uint32_t i = 0; i < s_gl.grass_q_count; i++) {
		const gl_grass_chunk_t *gq = &s_gl.grass_q[i];
		if (!gq->tuft_vbo || gq->tuft_count == 0)
			continue;

		float dx = gq->center_x - s_gl.cur_tx;
		float dy = gq->center_y - s_gl.cur_ty;
		int want_lod = (has_lod && (quality == ND_QUALITY_LOW || (dx * dx + dy * dy) > (220.0f * 220.0f))) ? 1 : 0;
		if (want_lod != bound_lod) {
			GLuint mvbo = want_lod ? s_gl.grass_vbo_lod : s_gl.grass_vbo;
			GLuint mibo = want_lod ? s_gl.grass_ibo_lod : s_gl.grass_ibo;
			active_idx_count = want_lod ? s_gl.grass_idx_count_lod : s_gl.grass_idx_count;
			lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ARRAY_BUFFER, mvbo);
			lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 0, 4, GL_FLOAT, GL_FALSE, sizeof(gl_grass_vert_t), 0);
			lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 1, 4, GL_FLOAT, GL_FALSE, sizeof(gl_grass_vert_t), 16);
			lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ELEMENT_ARRAY_BUFFER, mibo);
			bound_lod = want_lod;
		}

		lam_gl_cmd_bind_buffer(&s_gl.cmd_buf, GL_ARRAY_BUFFER, gq->tuft_vbo);
		lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 2, 4, GL_FLOAT, GL_FALSE, sizeof(gl_grass_tuft_t), 0);
		lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 3, 4, GL_FLOAT, GL_FALSE, sizeof(gl_grass_tuft_t), 16);
		lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(gl_grass_tuft_t), 32);
		lam_gl_cmd_vertex_attrib_ptr(&s_gl.cmd_buf, 5, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(gl_grass_tuft_t), 36);

		lam_gl_cmd_uniform3f(&s_gl.cmd_buf, s_gl.grass_pipe.uPlanetCenter,
		                     gq->rel_center[0], gq->rel_center[1], gq->rel_center[2]);
		lam_gl_cmd_uniform_mat4(&s_gl.cmd_buf, s_gl.grass_pipe.uBodyRot, GL_FALSE, gq->rot_mat4);
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.grass_pipe.uTorusRadii, gq->major_r, gq->minor_r);
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.grass_pipe.uChunkOrigin, (float)gq->ox, (float)gq->oy);
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.grass_pipe.uChunkRelOrigin,
		                     (float)((double)gq->ox - (double)s_gl.cur_tx),
		                     (float)((double)gq->oy - (double)s_gl.cur_ty));
		lam_gl_cmd_uniform2f(&s_gl.cmd_buf, s_gl.grass_pipe.uChunkSpan, (float)gq->span_w, (float)gq->span_h);
		lam_gl_cmd_uniform1f(&s_gl.cmd_buf, s_gl.grass_pipe.uSeaLevel, gq->sea_level);
		lam_gl_cmd_uniform3f(&s_gl.cmd_buf, s_gl.grass_pipe.uGrassFade,
		                     grass_st.fade_out_lo, grass_st.fade_out_hi, gq->reveal_alpha);

		lam_gl_cmd_draw_elements_instanced(&s_gl.cmd_buf, GL_TRIANGLES, active_idx_count, GL_UNSIGNED_SHORT, 0,
		                                   (GLsizei)gq->tuft_count);
		drawn_grass++;
	}
	if (drawn_grass > 0u) {
		s_gl.perf_grass_chunks += drawn_grass;
		s_gl.perf_grass_draws += drawn_grass;
		s_gl.perf_veg_passes++;
	}
	gl_flush_cmd_ring();
	glTimerEnd(ND_GPU_PASS_GRASS);

	glStencilMask(0xFF);
	glDisable(GL_STENCIL_TEST);
	glVertexAttribDivisor(2, 0);
	glVertexAttribDivisor(3, 0);
	glVertexAttribDivisor(4, 0);
	glVertexAttribDivisor(5, 0);
	glDisableVertexAttribArray(5);
	glDisableVertexAttribArray(4);
	glDisableVertexAttribArray(3);
	glDisableVertexAttribArray(2);
	glDisableVertexAttribArray(1);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	glActiveTexture(GL_TEXTURE0);
	s_gl.res_depth_valid = false;
	s_gl.res_color_valid = false;
	s_gl.grass_q_count = 0;
}
