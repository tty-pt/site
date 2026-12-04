/*
 * nd_seven_gl_sprite.c — 2D Atlas Sprites, Particles, World Basis, and Unified Typed Scene Submission.
 *
 * Consumes nd_scene_sprite_t and nd_scene_particle_t directly for GPU rendering, and provides
 * the single Layer 1 -> Layer 3 frame submission entry point nd_seven_gl_submit_scene().
 */

#include "nd_seven_gl_internal.h"

void nd_seven_gl_billboard_basis_ex(float wx, float wy, float wz,
                                    float yaw_deg, float pitch_deg,
                                    const nd_planet_def_t *pdef,
                                    float out_base_pos[3],
                                    float out_right[3],
                                    float out_up[3],
                                    float out_view_dir[3])
{
	float E[3], S[3], N[3];
	nd_seven_gl_torus_frame(wx, wy, wz, pdef, out_base_pos, E, S, N);

	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);

	float horiz[3] = {
		sin_y * E[0] + cos_y * S[0],
		sin_y * E[1] + cos_y * S[1],
		sin_y * E[2] + cos_y * S[2]
	};

	if (out_right) {
		out_right[0] = cos_y * E[0] - sin_y * S[0];
		out_right[1] = cos_y * E[1] - sin_y * S[1];
		out_right[2] = cos_y * E[2] - sin_y * S[2];
	}
	if (out_up) {
		out_up[0] = cos_p * N[0] - sin_p * horiz[0];
		out_up[1] = cos_p * N[1] - sin_p * horiz[1];
		out_up[2] = cos_p * N[2] - sin_p * horiz[2];
	}
	if (out_view_dir) {
		out_view_dir[0] = sin_p * N[0] + cos_p * horiz[0];
		out_view_dir[1] = sin_p * N[1] + cos_p * horiz[1];
		out_view_dir[2] = sin_p * N[2] + cos_p * horiz[2];
	}
}

void nd_seven_gl_billboard_basis(float wx, float wy, float wz,
                                 float pitch_deg,
                                 const nd_planet_def_t *pdef,
                                 float out_base_pos[3],
                                 float out_right[3],
                                 float out_up[3],
                                 float out_view_dir[3])
{
	nd_seven_gl_billboard_basis_ex(wx, wy, wz, 0.0f, pitch_deg, pdef,
	                               out_base_pos, out_right, out_up, out_view_dir);
}

const double *s_bb_ref_origin = NULL;
const nd_planet_def_t *s_bb_ref_pdef = NULL;
float s_bb_tx = 0.0f;
float s_bb_ty = 0.0f;
float s_bb_dist = 0.0f;
float s_bb_ref_trig[4] = { 1.0f, 0.0f, 1.0f, 0.0f };
float s_shadow_sun_dir[3] = { 0.0f, 0.0f, 0.0f };
float s_lamb_shadow_light[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

typedef struct {
	float wx, wy;
	float decay;
	float vnx_reb;
	float vny_reb;
} bb_cached_wake_t;

static bb_cached_wake_t s_bb_wake_cache[16];
static int s_bb_wake_cache_n = 0;
static float s_bb_wake_cache_time = -99999.0f;

void gl_eval_world_basis(float wx, float wy, float wz, float height,
                         uint8_t style, uint8_t sway_kind,
                         const nd_planet_def_t *pdef,
                         const double ref_origin[3],
                         billboard_basis_t *out)
{
	bool fast_rel = (ref_origin != NULL && ref_origin == s_bb_ref_origin &&
	                 pdef != NULL && pdef == s_bb_ref_pdef);
	bool did_fast = false;
	if (fast_rel) {
		float rel_x = wx - s_bb_tx;
		float rel_y = wy - s_bb_ty;
		float du = TWO_PI_F * (rel_x * (1.0f / (float)ND_SEVEN_WORLD_DIM_W));
		float dv = TWO_PI_F * (rel_y * (1.0f / (float)ND_SEVEN_WORLD_DIM_H));
		float dcu, sdu, dcv, sdv;
		if (fabsf(du) <= 0.10f && fabsf(dv) <= 0.10f) {
			float du2 = du * du;
			float dv2 = dv * dv;
			dcu = du2 * (-0.5f + du2 * (1.0f / 24.0f));
			sdu = du * (1.0f - du2 * (1.0f / 6.0f));
			dcv = dv2 * (-0.5f + dv2 * (1.0f / 24.0f));
			sdv = dv * (1.0f - dv2 * (1.0f / 6.0f));
		} else {
			float shdu = sinf(0.5f * du);
			float shdv = sinf(0.5f * dv);
			dcu = -2.0f * shdu * shdu;
			sdu = sinf(du);
			dcv = -2.0f * shdv * shdv;
			sdv = sinf(dv);
		}

		float cu0 = s_bb_ref_trig[0];
		float su0 = s_bb_ref_trig[1];
		float cv0 = s_bb_ref_trig[2];
		float sv0 = s_bb_ref_trig[3];

		float d_cu = cu0 * dcu - su0 * sdu;
		float d_su = su0 * dcu + cu0 * sdu;
		float d_cv = cv0 * dcv - sv0 * sdv;
		float d_sv = sv0 * dcv + cv0 * sdv;

		float cu = cu0 + d_cu;
		float su = su0 + d_su;
		float cv = cv0 + d_cv;
		float sv = sv0 + d_sv;

		float R = (pdef->major_r > 0.0f) ? pdef->major_r : 2000000.0f;
		float r0 = (pdef->minor_r > 0.0f) ? pdef->minor_r : 1335000.0f;
		float r_eff0 = R + r0 * cv0;
		float d_r = r0 * d_cv + wz * cv;

		float px = r_eff0 * d_cu + d_r * cu;
		float py = r_eff0 * d_su + d_r * su;
		float pz = r0 * d_sv + wz * sv;

		float ex = -su, ey = cu, ez = 0.0f;
		float sx = -sv * cu, sy = -sv * su, sz = cv;
		float nx = cv * cu, ny = cv * su, nz = sv;

		if (pdef->rot[0] != 0.0f || pdef->rot[4] != 0.0f || pdef->rot[8] != 0.0f) {
			const float *r = pdef->rot;
			out->base_pos[0] = r[0] * px + r[1] * py + r[2] * pz;
			out->base_pos[1] = r[3] * px + r[4] * py + r[5] * pz;
			out->base_pos[2] = r[6] * px + r[7] * py + r[8] * pz;
			out->E[0] = r[0] * ex + r[1] * ey + r[2] * ez;
			out->E[1] = r[3] * ex + r[4] * ey + r[5] * ez;
			out->E[2] = r[6] * ex + r[7] * ey + r[8] * ez;
			out->S[0] = r[0] * sx + r[1] * sy + r[2] * sz;
			out->S[1] = r[3] * sx + r[4] * sy + r[5] * sz;
			out->S[2] = r[6] * sx + r[7] * sy + r[8] * sz;
			out->N[0] = r[0] * nx + r[1] * ny + r[2] * nz;
			out->N[1] = r[3] * nx + r[4] * ny + r[5] * nz;
			out->N[2] = r[6] * nx + r[7] * ny + r[8] * nz;
		} else {
			out->base_pos[0] = px; out->base_pos[1] = py; out->base_pos[2] = pz;
			out->E[0] = ex; out->E[1] = ey; out->E[2] = ez;
			out->S[0] = sx; out->S[1] = sy; out->S[2] = sz;
			out->N[0] = nx; out->N[1] = ny; out->N[2] = nz;
		}
		did_fast = true;
	}

	if (!did_fast) {
		double pos_d[3];
		torus_frame_double((double)wx, (double)wy, (double)wz, pdef, pos_d, out->E, out->S, out->N);
		out->base_pos[0] = (float)(pos_d[0] - (ref_origin ? ref_origin[0] : 0.0));
		out->base_pos[1] = (float)(pos_d[1] - (ref_origin ? ref_origin[1] : 0.0));
		out->base_pos[2] = (float)(pos_d[2] - (ref_origin ? ref_origin[2] : 0.0));
	}

	out->u_min = 0.0f;
	out->u_max = 1.0f;
	out->v_min = 0.0f;
	out->v_max = 1.0f;
	out->grass_sx = 0.0f;
	out->grass_sy = 0.0f;
	out->grass_dz = 0.0f;
	out->grass_rustle = 0.0f;
	out->flora_sway_scale = 0.0f;

	int is_woody_tree = 0;
	if (style == ND_BB_STYLE_GRASS) {
		out->flora_sway_scale = (height > 0.0f && height < 14.0f)
		                        ? fmaxf(0.36f, height * (1.0f / 14.0f))
		                        : 1.0f;
	} else if (style == ND_BB_STYLE_LEAF_TINT || style == ND_BB_STYLE_FLORA) {
		if (sway_kind == ND_SCENE_SWAY_HERB && height > 0.0f) {
			float h_norm = fminf(1.25f, fmaxf(0.55f, height * (1.0f / 26.0f)));
			out->flora_sway_scale = 0.92f * h_norm;
		} else if (sway_kind == ND_SCENE_SWAY_NONE && height > 0.0f && height <= 30.0f) {
			float size_t = (30.0f - height) * (1.0f / 18.0f);
			if (size_t < 0.0f) size_t = 0.0f;
			if (size_t > 1.0f) size_t = 1.0f;
			out->flora_sway_scale = 0.52f + 0.33f * size_t;
		} else if (sway_kind == ND_SCENE_SWAY_WOODY && height > 0.0f) {
			float h_norm = fminf(1.30f, fmaxf(0.75f, height * (1.0f / 80.0f)));
			out->flora_sway_scale = 1.05f * h_norm;
			is_woody_tree = 1;
		}
	}

	if (fast_rel && out->flora_sway_scale > 0.0f) {
		if (s_bb_dist >= 2400.0f) {
			out->flora_sway_scale = 0.0f;
		} else if (s_bb_dist > 1600.0f) {
			float t_sway = (2400.0f - s_bb_dist) * (1.0f / 800.0f);
			out->flora_sway_scale *= t_sway * t_sway * (3.0f - 2.0f * t_sway);
		}
	}

	if (out->flora_sway_scale > 0.0f) {
		if (!s_view_wind_ready)
			gl_update_view_wind(0.0f, 0.0f, s_grass_anim_time);
		if (is_woody_tree) {
			out->grass_sx = s_view_tree_sx * out->flora_sway_scale;
			out->grass_sy = s_view_tree_sy * out->flora_sway_scale;
			out->grass_dz = 0.0f;
			out->grass_rustle = s_view_tree_rustle;
		} else {
			float sx = s_view_wind_sx;
			float sy = s_view_wind_sy;
			float dz = s_view_wind_dz;
			float rustle = s_view_wind_rustle;

			float dx = wx - s_grass_lamb_pos.x;
			float dy = wy - s_grass_lamb_pos.y;
			float d2 = dx * dx + dy * dy;
			const float R_touch = 11.0f;
			if (d2 < R_touch * R_touch) {
				float dist = sqrtf(d2);
				float t = 1.0f - (dist / R_touch);
				float weight = t * t * (3.0f - 2.0f * t);
				float rx = (dist > 0.25f) ? (dx / dist) : ((((int32_t)wx & 1) != 0) ? 1.0f : -1.0f);
				float ry = (dist > 0.25f) ? (dy / dist) : -0.25f;
				sx += rx * (2.55f * weight);
				sy += ry * (0.85f * weight);
				dz += 2.25f * weight;
				rustle += 0.50f * weight;
				if (dy < 0.5f && sy > 0.35f)
					sy = 0.35f;
			}
			if (d2 < 64.0f * 64.0f) {
				if (s_bb_wake_cache_time != s_grass_anim_time) {
					s_bb_wake_cache_time = s_grass_anim_time;
					s_bb_wake_cache_n = 0;
					int wake_n = 0;
					const nd_grass_wake_step_t *wake = nd_seven_get_wake_steps(&wake_n);
					if (wake && wake_n > 0) {
						const float tau_max = 1.40f;
						for (int i = 0; i < wake_n && s_bb_wake_cache_n < 16; i++) {
							if (!wake[i].valid)
								continue;
							float tau = s_grass_anim_time - wake[i].t_sec;
							if (tau < 0.0f || tau > tau_max)
								continue;
							float decay = expf(-2.2f * tau) * (1.0f - (tau / tau_max));
							float rebound = expf(-1.6f * tau);
							float vlen = sqrtf(wake[i].vx * wake[i].vx + wake[i].vy * wake[i].vy);
							float vnx = (vlen > 1.0f) ? (wake[i].vx / vlen) : 0.0f;
							float vny = (vlen > 1.0f) ? (wake[i].vy / vlen) : 0.0f;
							s_bb_wake_cache[s_bb_wake_cache_n].wx = wake[i].wx;
							s_bb_wake_cache[s_bb_wake_cache_n].wy = wake[i].wy;
							s_bb_wake_cache[s_bb_wake_cache_n].decay = decay;
							s_bb_wake_cache[s_bb_wake_cache_n].vnx_reb = vnx * 0.65f * rebound;
							s_bb_wake_cache[s_bb_wake_cache_n].vny_reb = vny * 0.45f * rebound;
							s_bb_wake_cache_n++;
						}
					}
				}
				const float R_wake = 11.5f;
				for (int i = 0; i < s_bb_wake_cache_n; i++) {
					float wdx = wx - s_bb_wake_cache[i].wx;
					float wdy = wy - s_bb_wake_cache[i].wy;
					float wd2 = wdx * wdx + wdy * wdy;
					if (wd2 >= R_wake * R_wake)
						continue;
					float wdist = sqrtf(wd2);
					float wt = 1.0f - (wdist / R_wake);
					float w_spatial = wt * wt * (3.0f - 2.0f * wt);
					float wrx = (wdist > 0.25f) ? (wdx / wdist) : 1.0f;
					float wry = (wdist > 0.25f) ? (wdy / wdist) : 0.0f;
					float env = w_spatial * s_bb_wake_cache[i].decay;
					sx += (wrx * 1.45f + s_bb_wake_cache[i].vnx_reb) * env;
					sy += (wry * 0.85f + s_bb_wake_cache[i].vny_reb) * env;
					dz += 1.85f * env;
					rustle += 0.40f * env;
				}
			}
			if (sx < -4.2f) sx = -4.2f;
			if (sx >  4.2f) sx =  4.2f;
			if (sy < -3.2f) sy = -3.2f;
			if (sy >  3.2f) sy =  3.2f;
			if (dz <  0.0f) dz =  0.0f;
			if (dz >  3.4f) dz =  3.4f;
			if (rustle > 1.0f) rustle = 1.0f;

			out->grass_sx = sx * out->flora_sway_scale;
			out->grass_sy = sy * out->flora_sway_scale;
			out->grass_dz = dz * ((style == ND_BB_STYLE_GRASS) ? out->flora_sway_scale : (out->flora_sway_scale * 0.45f));
			out->grass_rustle = rustle * fminf(1.0f, out->flora_sway_scale);
		}
	}
}

void nd_seven_gl_unpack_rgba_u32(uint32_t rgba, float out_rgba[4])
{
	out_rgba[0] = (float)((rgba >> 24) & 0xFFu) / 255.0f;
	out_rgba[1] = (float)((rgba >> 16) & 0xFFu) / 255.0f;
	out_rgba[2] = (float)((rgba >>  8) & 0xFFu) / 255.0f;
	out_rgba[3] = (float)( rgba        & 0xFFu) / 255.0f;
}

uint8_t nd_seven_gl_pack_pad0(uint8_t kind_or_zone, unsigned biome, bool can_submerge)
{
	uint8_t bio_slot = (biome <= 18u) ? (uint8_t)(biome + 1u) : 0u;
	return (uint8_t)((kind_or_zone & 3u) | ((bio_slot & 31u) << 2u) | (can_submerge ? 0x80u : 0u));
}

unsigned nd_seven_gl_unpack_pad0_biome(uint8_t pad0, bool *out_has_biome)
{
	uint8_t bio_slot = (pad0 >> 2u) & 31u;
	if (bio_slot == 0u) {
		if (out_has_biome) *out_has_biome = false;
		return 0u;
	}
	if (out_has_biome) *out_has_biome = true;
	return (unsigned)(bio_slot - 1u);
}

bool nd_seven_gl_billboard_is_mesh3d_only(const lam_billboard_gpu_t *b)
{
	if (!b || b->mesh_id == 0)
		return false;
	if (b->mesh_id >= ND_MESH3D_UNDERSTORY_BASE && b->mesh_id < ND_SEVEN_MESH3D_TOTAL)
		return true;
	if (b->v0 == b->v1)
		return true;
	if (b->v0 <= 0.0001f && b->v1 >= 0.9999f && fabsf(b->u1 - b->u0) >= 0.999f)
		return true;
	return false;
}

void nd_seven_gl_eval_mesh3d_anchor(const lam_billboard_gpu_t *b,
                                    float out_grid_pos[3])
{
	bool is_grass = (b->style == ND_BB_STYLE_GRASS);
	float north_shift = (!is_grass && b->anchor_y > 0.0f) ? (b->anchor_y * 0.5f) : 0.0f;
	out_grid_pos[0] = b->x;
	out_grid_pos[1] = b->y - north_shift;
	out_grid_pos[2] = b->z;
}

static void eval_legacy_bb_basis(const lam_billboard_gpu_t *b,
                                 const nd_planet_def_t *pdef,
                                 const double ref_origin[3],
                                 billboard_basis_t *out)
{
	gl_eval_world_basis(b->x, b->y, b->z, b->height, b->style, (uint8_t)(b->pad0 & 0x03u),
	                    pdef, ref_origin, out);
	out->u_min = fminf(b->u0, b->u1);
	out->u_max = fmaxf(b->u0, b->u1);
	out->v_min = fminf(b->v0, b->v1);
	out->v_max = fmaxf(b->v0, b->v1);
}

static inline float legacy_shadow_north_shift(const lam_billboard_gpu_t *b)
{
	return (b->mesh_id > 0 && b->anchor_y > 0.0f) ? (b->anchor_y * 0.5f) : 0.0f;
}

/* Pure-C billboard quad & shadow evaluators (used by standalone unit tests) */
static void eval_billboard_quad_from_basis(const lam_billboard_gpu_t *b,
                                           const billboard_basis_t *basis,
                                           float cos_y, float sin_y,
                                           float cos_p, float sin_p,
                                           nd_seven_gl_bb_vert_t out_verts[6])
{
	const float *E = basis->E;
	const float *S = basis->S;
	const float *N = basis->N;
	const float *base_pos = basis->base_pos;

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
	float up[3] = {
		cos_p * N[0] - sin_p * horiz[0],
		cos_p * N[1] - sin_p * horiz[1],
		cos_p * N[2] - sin_p * horiz[2]
	};

	float half_w = b->width * 0.5f;
	float h = b->height;
	float ay = b->anchor_y;
	float wz_off = b->water_z_off;

	float tint[4];
	nd_seven_gl_unpack_rgba_u32(b->tint_rgba, tint);
	float style_f = (float)b->style + ((b->pad0 & 0x80u) ? 16.0f : 0.0f);

	struct { float dx, dy, u, v, loc_z, qx, qy; } c[4] = {
		{ -half_w, -ay,     b->u0, b->v1, b->z - wz_off,     -1.0f, 0.0f },
		{  half_w, -ay,     b->u1, b->v1, b->z - wz_off,      1.0f, 0.0f },
		{ -half_w, h - ay,  b->u0, b->v0, b->z + h - wz_off, -1.0f, 1.0f },
		{  half_w, h - ay,  b->u1, b->v0, b->z + h - wz_off,  1.0f, 1.0f }
	};
	int idx[6] = { 0, 1, 2, 1, 3, 2 };

	float grass_sx = basis->grass_sx;
	float grass_sy = basis->grass_sy;
	float grass_dz = basis->grass_dz;
	float grass_rustle = basis->grass_rustle;

	if (basis->flora_sway_scale > 0.0f && h > 0.0f) {
		float max_vert_loss = 0.40f * h;
		float horiz_sway = grass_sx * sin_y + grass_sy * cos_y;
		float vert_loss = horiz_sway * sin_p + grass_dz * cos_p;
		if (vert_loss > max_vert_loss && vert_loss > 1e-4f) {
			float keep = max_vert_loss / vert_loss;
			grass_sx *= keep;
			grass_sy *= keep;
			grass_dz *= keep;
		}
	}

	for (int i = 0; i < 6; i++) {
		int k = idx[i];
		float tip_mask = (basis->flora_sway_scale > 0.0f && c[k].qy > 0.5f) ? 1.0f : 0.0f;
		float sx = grass_sx * tip_mask;
		float sy = grass_sy * tip_mask;
		float dz = grass_dz * tip_mask;

		out_verts[i].world_pos[0] = base_pos[0] + c[k].dx * right[0] + c[k].dy * up[0] + sx * E[0] + sy * S[0] - dz * N[0];
		out_verts[i].world_pos[1] = base_pos[1] + c[k].dx * right[1] + c[k].dy * up[1] + sx * E[1] + sy * S[1] - dz * N[1];
		out_verts[i].world_pos[2] = base_pos[2] + c[k].dx * right[2] + c[k].dy * up[2] + sx * E[2] + sy * S[2] - dz * N[2];
		out_verts[i].uv[0] = c[k].u;
		out_verts[i].uv[1] = c[k].v;

		float sheen = (b->style == ND_BB_STYLE_GRASS || (b->pad0 & 0x03u) == 1u) ? (tip_mask * grass_rustle * 0.14f) : 0.0f;
		out_verts[i].tint[0] = fminf(1.0f, tint[0] + sheen);
		out_verts[i].tint[1] = fminf(1.0f, tint[1] + sheen * 1.1f);
		out_verts[i].tint[2] = fminf(1.0f, tint[2] + sheen * 0.5f);
		out_verts[i].tint[3] = tint[3];

		out_verts[i].local_pos[0] = b->x + c[k].dx * cos_y - c[k].dy * sin_p * sin_y + sx;
		out_verts[i].local_pos[1] = b->y - c[k].dx * sin_y - c[k].dy * sin_p * cos_y + sy;
		out_verts[i].local_pos[2] = c[k].loc_z - dz;

		out_verts[i].quad_uv[0] = c[k].qx;
		out_verts[i].quad_uv[1] = c[k].qy;
		out_verts[i].quad_uv[2] = b->z;
		out_verts[i].quad_uv[3] = style_f;

		out_verts[i].sprite_bounds[0] = basis->u_min;
		out_verts[i].sprite_bounds[1] = basis->v_min;
		out_verts[i].sprite_bounds[2] = basis->u_max;
		out_verts[i].sprite_bounds[3] = basis->v_max;
	}
}

void nd_seven_gl_eval_billboard_quad_ex(const lam_billboard_gpu_t *b,
                                        float yaw_deg, float pitch_deg,
                                        const nd_planet_def_t *pdef,
                                        nd_seven_gl_bb_vert_t out_verts[6])
{
	if (!b || !out_verts) return;
	billboard_basis_t basis;
	eval_legacy_bb_basis(b, pdef, NULL, &basis);
	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	eval_billboard_quad_from_basis(b, &basis, cosf(yaw_rad), sinf(yaw_rad), cosf(pitch_rad), sinf(pitch_rad), out_verts);
}

void nd_seven_gl_eval_billboard_quad(const lam_billboard_gpu_t *b,
                                     float pitch_deg,
                                     const nd_planet_def_t *pdef,
                                     nd_seven_gl_bb_vert_t out_verts[6])
{
	nd_seven_gl_eval_billboard_quad_ex(b, 0.0f, pitch_deg, pdef, out_verts);
}

void nd_seven_gl_eval_billboard_shadow_quad(const lam_billboard_gpu_t *b,
                                            const nd_planet_def_t *pdef,
                                            nd_seven_gl_bb_vert_t out_verts[6])
{
	if (!b || !out_verts) return;
	billboard_basis_t basis;
	eval_legacy_bb_basis(b, pdef, NULL, &basis);

	const float *E = basis.E;
	const float *S = basis.S;
	const float *N = basis.N;
	float north_shift = legacy_shadow_north_shift(b);
	float base_pos[3] = {
		basis.base_pos[0] - S[0] * north_shift,
		basis.base_pos[1] - S[1] * north_shift,
		basis.base_pos[2] - S[2] * north_shift
	};
	float bx = b->x;
	float by = b->y - north_shift;

	float rx = (b->shadow_rx > 0) ? (float)b->shadow_rx : fmaxf(2.0f, b->width * 0.34f);
	float ry = (b->shadow_ry > 0) ? (float)b->shadow_ry : fmaxf(1.0f, rx * 0.45f);
	float half_w = fmaxf(rx, b->width * 0.5f);
	float h = fmaxf(ry * 2.0f, b->height);

	float sun_len2 = s_shadow_sun_dir[0] * s_shadow_sun_dir[0] +
	                 s_shadow_sun_dir[1] * s_shadow_sun_dir[1] +
	                 s_shadow_sun_dir[2] * s_shadow_sun_dir[2];
	float sun_e = -0.50f, sun_s = -0.42f, sun_n = 0.76f;
	if (sun_len2 > 1e-4f) {
		float le = s_shadow_sun_dir[0] * E[0] + s_shadow_sun_dir[1] * E[1] + s_shadow_sun_dir[2] * E[2];
		float ls = s_shadow_sun_dir[0] * S[0] + s_shadow_sun_dir[1] * S[1] + s_shadow_sun_dir[2] * S[2];
		float ln = s_shadow_sun_dir[0] * N[0] + s_shadow_sun_dir[1] * N[1] + s_shadow_sun_dir[2] * N[2];
		if (ln > -0.05f) {
			sun_e = -0.46f + 0.18f * le;
			sun_s = -0.40f + 0.18f * ls;
			sun_n = fmaxf(0.42f, 0.65f + 0.25f * ln);
		}
	}

	float cast_scale = 0.74f / sun_n;
	if (cast_scale > 1.65f) cast_scale = 1.65f;
	float cast_dx = -sun_e * h * cast_scale;
	float cast_dy = -sun_s * h * cast_scale;

	float base_pad_y = fminf(ry * 0.55f, 4.5f);
	float lift_z = 0.28f;
	float alpha = (float)(b->tint_rgba & 0xFF) / 255.0f;

	struct { float dx, dy, u, v, qx, qy; } c[4] = {
		{ -half_w,                            -base_pad_y,               b->u0, b->v1, -1.0f, -1.0f },
		{  half_w,                            -base_pad_y,               b->u1, b->v1,  1.0f, -1.0f },
		{ -half_w + cast_dx + basis.grass_sx,  cast_dy + basis.grass_sy, b->u0, b->v0, -1.0f,  1.0f },
		{  half_w + cast_dx + basis.grass_sx,  cast_dy + basis.grass_sy, b->u1, b->v0,  1.0f,  1.0f }
	};
	float c_zn[4];
	for (int k = 0; k < 4; k++)
		c_zn[k] = lift_z + shadow_corner_terrain_dz(bx + c[k].dx, by + c[k].dy, b->z, c[k].dx, c[k].dy);

	int idx[6] = { 0, 1, 2, 1, 3, 2 };
	for (int i = 0; i < 6; i++) {
		int k = idx[i];
		out_verts[i].world_pos[0] = base_pos[0] + c[k].dx * E[0] + c[k].dy * S[0] + c_zn[k] * N[0];
		out_verts[i].world_pos[1] = base_pos[1] + c[k].dx * E[1] + c[k].dy * S[1] + c_zn[k] * N[1];
		out_verts[i].world_pos[2] = base_pos[2] + c[k].dx * E[2] + c[k].dy * S[2] + c_zn[k] * N[2];
		out_verts[i].uv[0] = c[k].u;
		out_verts[i].uv[1] = c[k].v;
		out_verts[i].tint[0] = 0.0f;
		out_verts[i].tint[1] = 0.0f;
		out_verts[i].tint[2] = 0.0f;
		out_verts[i].tint[3] = alpha;
		out_verts[i].local_pos[0] = bx + c[k].dx;
		out_verts[i].local_pos[1] = by + c[k].dy;
		out_verts[i].local_pos[2] = b->z;
		out_verts[i].quad_uv[0] = c[k].qx;
		out_verts[i].quad_uv[1] = c[k].qy;
		out_verts[i].quad_uv[2] = b->z;
		out_verts[i].quad_uv[3] = -1.0f;
		out_verts[i].sprite_bounds[0] = basis.u_min;
		out_verts[i].sprite_bounds[1] = basis.v_min;
		out_verts[i].sprite_bounds[2] = basis.u_max;
		out_verts[i].sprite_bounds[3] = basis.v_max;
	}
}

bool nd_seven_gl_eval_billboard_lamb_shadow_quad(const lam_billboard_gpu_t *b,
                                                 const nd_planet_def_t *pdef,
                                                 nd_seven_gl_bb_vert_t out_verts[6])
{
	if (!b || !out_verts) return false;
	float l_int = s_lamb_shadow_light[3];
	if (l_int <= 0.01f) return false;

	billboard_basis_t basis;
	eval_legacy_bb_basis(b, pdef, NULL, &basis);
	const float *E = basis.E;
	const float *S = basis.S;
	const float *N = basis.N;
	float north_shift = legacy_shadow_north_shift(b);
	float base_pos[3] = {
		basis.base_pos[0] - S[0] * north_shift,
		basis.base_pos[1] - S[1] * north_shift,
		basis.base_pos[2] - S[2] * north_shift
	};
	float bx = b->x;
	float by = b->y - north_shift;

	float dx_l = bx - s_lamb_shadow_light[0];
	float dy_l = by - s_lamb_shadow_light[1];
	float dist2 = dx_l * dx_l + dy_l * dy_l;
	if (dist2 < 4.0f || dist2 > 290.0f * 290.0f) return false;

	float dist = sqrtf(dist2);
	float t_fall = 1.0f - (dist * (1.0f / 290.0f));
	float atten = t_fall * t_fall * (3.0f - 2.0f * t_fall) * l_int;
	float base_alpha = (float)(b->tint_rgba & 0xFF) / 255.0f;
	float alpha = base_alpha * (0.40f + 0.58f * atten) * fminf(1.0f, t_fall * 2.5f);
	if (alpha <= 0.01f) return false;

	float rx = (b->shadow_rx > 0) ? (float)b->shadow_rx : fmaxf(2.0f, b->width * 0.34f);
	float ry = (b->shadow_ry > 0) ? (float)b->shadow_ry : fmaxf(1.0f, rx * 0.45f);
	float half_w = fmaxf(rx, b->width * 0.5f);
	float h = fmaxf(ry * 2.0f, b->height);

	float rad_x = dx_l / dist;
	float rad_y = dy_l / dist;
	float perp_x = -rad_y;
	float perp_y =  rad_x;

	float lamb_h = fmaxf(10.0f, fminf(28.0f, (s_lamb_shadow_light[2] + 12.0f) - b->z));
	float cast_scale = fminf(1.65f, fmaxf(0.58f, (dist * (1.0f / 54.0f)) * (24.0f / (lamb_h + 10.0f))));
	float cast_len = fminf(h * cast_scale, 175.0f);
	float cast_dx = rad_x * cast_len;
	float cast_dy = rad_y * cast_len;
	float sway_dx = basis.grass_sx * 0.55f;
	float sway_dy = basis.grass_sy * 0.55f;
	float top_half_w = half_w * (1.0f + fminf(0.45f, cast_len / fmaxf(26.0f, dist)));
	float base_pad = fminf(ry * 0.55f, 4.5f);
	float lift_z = 0.34f;

	struct { float dx, dy, u, v, qx, qy; } c[4] = {
		{ -half_w * perp_x - base_pad * rad_x,      -half_w * perp_y - base_pad * rad_y,      b->u0, b->v1, -1.0f, -1.0f },
		{  half_w * perp_x - base_pad * rad_x,       half_w * perp_y - base_pad * rad_y,      b->u1, b->v1,  1.0f, -1.0f },
		{ -top_half_w * perp_x + cast_dx + sway_dx, -top_half_w * perp_y + cast_dy + sway_dy, b->u0, b->v0, -1.0f,  1.0f },
		{  top_half_w * perp_x + cast_dx + sway_dx,  top_half_w * perp_y + cast_dy + sway_dy, b->u1, b->v0,  1.0f,  1.0f }
	};
	float c_zn[4];
	for (int k = 0; k < 4; k++)
		c_zn[k] = lift_z + shadow_corner_terrain_dz(bx + c[k].dx, by + c[k].dy, b->z, c[k].dx, c[k].dy);

	int idx[6] = { 0, 1, 2, 1, 3, 2 };
	for (int i = 0; i < 6; i++) {
		int k = idx[i];
		out_verts[i].world_pos[0] = base_pos[0] + c[k].dx * E[0] + c[k].dy * S[0] + c_zn[k] * N[0];
		out_verts[i].world_pos[1] = base_pos[1] + c[k].dx * E[1] + c[k].dy * S[1] + c_zn[k] * N[1];
		out_verts[i].world_pos[2] = base_pos[2] + c[k].dx * E[2] + c[k].dy * S[2] + c_zn[k] * N[2];
		out_verts[i].uv[0] = c[k].u;
		out_verts[i].uv[1] = c[k].v;
		out_verts[i].tint[0] = 0.0f;
		out_verts[i].tint[1] = 0.0f;
		out_verts[i].tint[2] = 0.0f;
		out_verts[i].tint[3] = alpha;
		out_verts[i].local_pos[0] = bx + c[k].dx;
		out_verts[i].local_pos[1] = by + c[k].dy;
		out_verts[i].local_pos[2] = b->z;
		out_verts[i].quad_uv[0] = c[k].qx;
		out_verts[i].quad_uv[1] = c[k].qy;
		out_verts[i].quad_uv[2] = b->z;
		out_verts[i].quad_uv[3] = -2.0f;
		out_verts[i].sprite_bounds[0] = basis.u_min;
		out_verts[i].sprite_bounds[1] = basis.v_min;
		out_verts[i].sprite_bounds[2] = basis.u_max;
		out_verts[i].sprite_bounds[3] = basis.v_max;
	}
	return true;
}

/* =========================================================================
 * GPU 2D Sprite & Particle Instanced Renderer
 * ========================================================================= */

static nd_seven_gl_bb_inst_t s_bb_instances[MAX_BB_INSTANCES];
static nd_seven_gl_bb_inst_t s_bb_other_instances[MAX_BB_INSTANCES];
static uint32_t s_sprite_core_n = 0;
static uint32_t s_sprite_other_n = 0;

static inline void pack_quad_common(float wx, float wy, float wz,
                                    float width, float height, float anchor_y,
                                    float u0, float v0, float u1, float v1,
                                    uint32_t tint_rgba, uint8_t style,
                                    uint8_t sway_kind, uint8_t bio_slot,
                                    bool can_submerge,
                                    const billboard_basis_t *basis,
                                    float cos_y, float sin_y,
                                    float cos_p, float sin_p,
                                    nd_seven_gl_bb_inst_t *out)
{
	const float *E = basis->E;
	const float *S = basis->S;
	const float *N = basis->N;
	const float *base_pos = basis->base_pos;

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
	float up[3] = {
		cos_p * N[0] - sin_p * horiz[0],
		cos_p * N[1] - sin_p * horiz[1],
		cos_p * N[2] - sin_p * horiz[2]
	};

	float half_w = width * 0.5f;
	float h = height;
	float ay = anchor_y;

	float tint[4];
	nd_seven_gl_unpack_rgba_u32(tint_rgba, tint);

	float grass_sx = basis->grass_sx;
	float grass_sy = basis->grass_sy;
	float grass_dz = basis->grass_dz;
	float grass_rustle = basis->grass_rustle;

	if (basis->flora_sway_scale > 0.0f && h > 0.0f) {
		float max_vert_loss = 0.40f * h;
		float horiz_sway = grass_sx * sin_y + grass_sy * cos_y;
		float vert_loss = horiz_sway * sin_p + grass_dz * cos_p;
		if (vert_loss > max_vert_loss && vert_loss > 1e-4f) {
			float keep = max_vert_loss / vert_loss;
			grass_sx *= keep;
			grass_sy *= keep;
			grass_dz *= keep;
		}
	}

	float sx = (basis->flora_sway_scale > 0.0f) ? grass_sx : 0.0f;
	float sy = (basis->flora_sway_scale > 0.0f) ? grass_sy : 0.0f;
	float dz = (basis->flora_sway_scale > 0.0f) ? grass_dz : 0.0f;
	float sway_right = sx * cos_y - sy * sin_y;

	out->pos0[0] = base_pos[0] - half_w * right[0] - ay * up[0];
	out->pos0[1] = base_pos[1] - half_w * right[1] - ay * up[1];
	out->pos0[2] = base_pos[2] - half_w * right[2] - ay * up[2];
	out->pos0[3] = -half_w;

	out->pos1[0] = base_pos[0] + half_w * right[0] - ay * up[0];
	out->pos1[1] = base_pos[1] + half_w * right[1] - ay * up[1];
	out->pos1[2] = base_pos[2] + half_w * right[2] - ay * up[2];
	out->pos1[3] = half_w;

	out->pos2[0] = base_pos[0] - half_w * right[0] + (h - ay) * up[0] + sx * E[0] + sy * S[0] - dz * N[0];
	out->pos2[1] = base_pos[1] - half_w * right[1] + (h - ay) * up[1] + sx * E[1] + sy * S[1] - dz * N[1];
	out->pos2[2] = base_pos[2] - half_w * right[2] + (h - ay) * up[2] + sx * E[2] + sy * S[2] - dz * N[2];
	out->pos2[3] = -half_w + sway_right;

	out->pos3[0] = base_pos[0] + half_w * right[0] + (h - ay) * up[0] + sx * E[0] + sy * S[0] - dz * N[0];
	out->pos3[1] = base_pos[1] + half_w * right[1] + (h - ay) * up[1] + sx * E[1] + sy * S[1] - dz * N[1];
	out->pos3[2] = base_pos[2] + half_w * right[2] + (h - ay) * up[2] + sx * E[2] + sy * S[2] - dz * N[2];
	out->pos3[3] = half_w + sway_right;

	out->uv[0] = u0;
	out->uv[1] = v0;
	out->uv[2] = u1;
	out->uv[3] = v1;

	float sheen = (style == ND_BB_STYLE_GRASS || sway_kind == ND_SCENE_SWAY_HERB) ? (grass_rustle * 0.14f) : 0.0f;
	out->tint[0] = fminf(1.0f, tint[0] + sheen);
	out->tint[1] = fminf(1.0f, tint[1] + sheen * 1.1f);
	out->tint[2] = fminf(1.0f, tint[2] + sheen * 0.5f);
	out->tint[3] = tint[3];

	if (bio_slot > 19u) bio_slot = 0u;
	out->param[0] = wx;
	out->param[1] = wy;
	out->param[2] = wz;
	out->param[3] = (float)style + (can_submerge ? 16.0f : 0.0f) + (float)bio_slot * 1024.0f;
}

static inline void pack_sprite_shadow_quad_instance(const nd_scene_sprite_t *s,
                                                    const billboard_basis_t *basis,
                                                    nd_seven_gl_bb_inst_t *out)
{
	const float *E = basis->E;
	const float *S = basis->S;
	const float *N = basis->N;
	const float *base_pos = basis->base_pos;

	float rx = (s->shadow_rx > 0) ? (float)s->shadow_rx : fmaxf(2.0f, s->width * 0.34f);
	float ry = (s->shadow_ry > 0) ? (float)s->shadow_ry : fmaxf(1.0f, rx * 0.45f);
	float half_w = fmaxf(rx, s->width * 0.5f);
	float h = fmaxf(ry * 2.0f, s->height);

	float sun_len2 = s_shadow_sun_dir[0] * s_shadow_sun_dir[0] +
	                 s_shadow_sun_dir[1] * s_shadow_sun_dir[1] +
	                 s_shadow_sun_dir[2] * s_shadow_sun_dir[2];
	float sun_e = -0.50f, sun_s = -0.42f, sun_n = 0.76f;
	if (sun_len2 > 1e-4f) {
		float le = s_shadow_sun_dir[0] * E[0] + s_shadow_sun_dir[1] * E[1] + s_shadow_sun_dir[2] * E[2];
		float ls = s_shadow_sun_dir[0] * S[0] + s_shadow_sun_dir[1] * S[1] + s_shadow_sun_dir[2] * S[2];
		float ln = s_shadow_sun_dir[0] * N[0] + s_shadow_sun_dir[1] * N[1] + s_shadow_sun_dir[2] * N[2];
		if (ln > -0.05f) {
			sun_e = -0.46f + 0.18f * le;
			sun_s = -0.40f + 0.18f * ls;
			sun_n = fmaxf(0.42f, 0.65f + 0.25f * ln);
		}
	}

	float cast_scale = 0.74f / sun_n;
	if (cast_scale > 1.65f) cast_scale = 1.65f;
	float cast_dx = -sun_e * h * cast_scale;
	float cast_dy = -sun_s * h * cast_scale;
	float base_pad_y = fminf(ry * 0.55f, 4.5f);
	float base_alpha = (float)(s->tint_rgba & 0xFF) / 255.0f;
	float alpha = base_alpha * 0.76f;
	float lift_z = 0.28f;

	float c_dx[4] = { -half_w, half_w, -half_w + cast_dx + basis->grass_sx, half_w + cast_dx + basis->grass_sx };
	float c_dy[4] = { -base_pad_y, -base_pad_y, cast_dy + basis->grass_sy, cast_dy + basis->grass_sy };
	float c_zn[4] = { lift_z, lift_z, lift_z, lift_z };
	float dx_cam = s->wx - s_gl.cur_tx;
	float dy_cam = s->wy - s_gl.cur_ty;
	if (s_gl.cur_dist < 850.0f && (dx_cam * dx_cam + dy_cam * dy_cam) < (850.0f * 850.0f)) {
		for (int k = 0; k < 4; k++)
			c_zn[k] = lift_z + shadow_corner_terrain_dz(s->wx + c_dx[k], s->wy + c_dy[k], s->wz, c_dx[k], c_dy[k]);
	}

	out->pos0[0] = base_pos[0] + c_dx[0] * E[0] + c_dy[0] * S[0] + c_zn[0] * N[0];
	out->pos0[1] = base_pos[1] + c_dx[0] * E[1] + c_dy[0] * S[1] + c_zn[0] * N[1];
	out->pos0[2] = base_pos[2] + c_dx[0] * E[2] + c_dy[0] * S[2] + c_zn[0] * N[2];
	out->pos0[3] = c_dx[0];

	out->pos1[0] = base_pos[0] + c_dx[1] * E[0] + c_dy[1] * S[0] + c_zn[1] * N[0];
	out->pos1[1] = base_pos[1] + c_dx[1] * E[1] + c_dy[1] * S[1] + c_zn[1] * N[1];
	out->pos1[2] = base_pos[2] + c_dx[1] * E[2] + c_dy[1] * S[2] + c_zn[1] * N[2];
	out->pos1[3] = c_dx[1];

	out->pos2[0] = base_pos[0] + c_dx[2] * E[0] + c_dy[2] * S[0] + c_zn[2] * N[0];
	out->pos2[1] = base_pos[1] + c_dx[2] * E[1] + c_dy[2] * S[1] + c_zn[2] * N[1];
	out->pos2[2] = base_pos[2] + c_dx[2] * E[2] + c_dy[2] * S[2] + c_zn[2] * N[2];
	out->pos2[3] = c_dx[2];

	out->pos3[0] = base_pos[0] + c_dx[3] * E[0] + c_dy[3] * S[0] + c_zn[3] * N[0];
	out->pos3[1] = base_pos[1] + c_dx[3] * E[1] + c_dy[3] * S[1] + c_zn[3] * N[1];
	out->pos3[2] = base_pos[2] + c_dx[3] * E[2] + c_dy[3] * S[2] + c_zn[3] * N[2];
	out->pos3[3] = c_dx[3];

	out->uv[0] = s->u0; out->uv[1] = s->v0; out->uv[2] = s->u1; out->uv[3] = s->v1;
	out->tint[0] = 0.0f; out->tint[1] = 0.0f; out->tint[2] = 0.0f; out->tint[3] = alpha;
	out->param[0] = s->wx; out->param[1] = s->wy; out->param[2] = s->wz; out->param[3] = -1.0f;
}

static inline bool pack_sprite_lamb_shadow_quad_instance(const nd_scene_sprite_t *s,
                                                         const billboard_basis_t *basis,
                                                         nd_seven_gl_bb_inst_t *out)
{
	float l_int = s_lamb_shadow_light[3];
	if (l_int <= 0.01f) return false;

	const float *E = basis->E;
	const float *S = basis->S;
	const float *N = basis->N;
	const float *base_pos = basis->base_pos;

	float dx_l = s->wx - s_lamb_shadow_light[0];
	float dy_l = s->wy - s_lamb_shadow_light[1];
	float dist2 = dx_l * dx_l + dy_l * dy_l;
	if (dist2 < 4.0f || dist2 > 290.0f * 290.0f) return false;

	float dist = sqrtf(dist2);
	float t_fall = 1.0f - (dist * (1.0f / 290.0f));
	float atten = t_fall * t_fall * (3.0f - 2.0f * t_fall) * l_int;
	float base_alpha = (float)(s->tint_rgba & 0xFF) / 255.0f;
	float alpha = base_alpha * (0.40f + 0.58f * atten) * fminf(1.0f, t_fall * 2.5f);
	if (alpha <= 0.01f) return false;

	float rx = (s->shadow_rx > 0) ? (float)s->shadow_rx : fmaxf(2.0f, s->width * 0.34f);
	float ry = (s->shadow_ry > 0) ? (float)s->shadow_ry : fmaxf(1.0f, rx * 0.45f);
	float half_w = fmaxf(rx, s->width * 0.5f);
	float h = fmaxf(ry * 2.0f, s->height);

	float rad_x = dx_l / dist;
	float rad_y = dy_l / dist;
	float perp_x = -rad_y;
	float perp_y =  rad_x;

	float lamb_h = fmaxf(10.0f, fminf(28.0f, (s_lamb_shadow_light[2] + 12.0f) - s->wz));
	float cast_scale = fminf(1.65f, fmaxf(0.58f, (dist * (1.0f / 54.0f)) * (24.0f / (lamb_h + 10.0f))));
	float cast_len = fminf(h * cast_scale, 175.0f);
	float cast_dx = rad_x * cast_len;
	float cast_dy = rad_y * cast_len;
	float sway_dx = basis->grass_sx * 0.55f;
	float sway_dy = basis->grass_sy * 0.55f;
	float base_pad = fminf(ry * 0.55f, 4.5f);
	float top_half_w = half_w * (1.0f + fminf(0.45f, cast_len / fmaxf(26.0f, dist)));
	float lift_z = 0.34f;

	float c_dx[4] = {
		-half_w * perp_x - base_pad * rad_x,
		 half_w * perp_x - base_pad * rad_x,
		-top_half_w * perp_x + cast_dx + sway_dx,
		 top_half_w * perp_x + cast_dx + sway_dx
	};
	float c_dy[4] = {
		-half_w * perp_y - base_pad * rad_y,
		 half_w * perp_y - base_pad * rad_y,
		-top_half_w * perp_y + cast_dy + sway_dy,
		 top_half_w * perp_y + cast_dy + sway_dy
	};
	float c_zn[4];
	for (int k = 0; k < 4; k++)
		c_zn[k] = lift_z + shadow_corner_terrain_dz(s->wx + c_dx[k], s->wy + c_dy[k], s->wz, c_dx[k], c_dy[k]);

	out->pos0[0] = base_pos[0] + c_dx[0] * E[0] + c_dy[0] * S[0] + c_zn[0] * N[0];
	out->pos0[1] = base_pos[1] + c_dx[0] * E[1] + c_dy[0] * S[1] + c_zn[0] * N[1];
	out->pos0[2] = base_pos[2] + c_dx[0] * E[2] + c_dy[0] * S[2] + c_zn[0] * N[2];
	out->pos0[3] = c_dx[0];

	out->pos1[0] = base_pos[0] + c_dx[1] * E[0] + c_dy[1] * S[0] + c_zn[1] * N[0];
	out->pos1[1] = base_pos[1] + c_dx[1] * E[1] + c_dy[1] * S[1] + c_zn[1] * N[1];
	out->pos1[2] = base_pos[2] + c_dx[1] * E[2] + c_dy[1] * S[2] + c_zn[1] * N[2];
	out->pos1[3] = c_dx[1];

	out->pos2[0] = base_pos[0] + c_dx[2] * E[0] + c_dy[2] * S[0] + c_zn[2] * N[0];
	out->pos2[1] = base_pos[1] + c_dx[2] * E[1] + c_dy[2] * S[1] + c_zn[2] * N[1];
	out->pos2[2] = base_pos[2] + c_dx[2] * E[2] + c_dy[2] * S[2] + c_zn[2] * N[2];
	out->pos2[3] = c_dx[2];

	out->pos3[0] = base_pos[0] + c_dx[3] * E[0] + c_dy[3] * S[0] + c_zn[3] * N[0];
	out->pos3[1] = base_pos[1] + c_dx[3] * E[1] + c_dy[3] * S[1] + c_zn[3] * N[1];
	out->pos3[2] = base_pos[2] + c_dx[3] * E[2] + c_dy[3] * S[2] + c_zn[3] * N[2];
	out->pos3[3] = c_dx[3];

	out->uv[0] = s->u0; out->uv[1] = s->v0; out->uv[2] = s->u1; out->uv[3] = s->v1;
	out->tint[0] = 0.0f; out->tint[1] = 0.0f; out->tint[2] = 0.0f; out->tint[3] = alpha;
	out->param[0] = s->wx; out->param[1] = s->wy; out->param[2] = s->wz; out->param[3] = -2.0f;
	return true;
}

static void gl_upload_atlas_if_needed(const uint32_t *atlas_rgba)
{
	uint32_t cur_ver = atlas_rgba_version();
	if ((!s_gl.atlas_tex || !s_gl.atlas_norm_tex || s_gl.atlas_ver != cur_ver) && atlas_rgba) {
		const uint32_t *norm_rgba = atlas_norm_rgba();
		bool first_alloc = (!s_gl.atlas_tex || !s_gl.atlas_norm_tex || s_gl.atlas_ver == 0);
		uint16_t dirty_y0 = 0, dirty_h = 0;
		int has_dirty = atlas_take_dirty_rows(&dirty_y0, &dirty_h);

		glActiveTexture(GL_TEXTURE0);
		if (first_alloc || !has_dirty) {
			if (!s_gl.atlas_tex)
				s_gl.atlas_tex = glCreateTexture();
			glBindTexture(GL_TEXTURE_2D, s_gl.atlas_tex);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ND_SEVEN_ATLAS_W, ND_SEVEN_RUNTIME_ATLAS_H, 0,
			             GL_RGBA, GL_UNSIGNED_BYTE, atlas_rgba);

			if (norm_rgba) {
				if (!s_gl.atlas_norm_tex)
					s_gl.atlas_norm_tex = glCreateTexture();
				glBindTexture(GL_TEXTURE_2D, s_gl.atlas_norm_tex);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ND_SEVEN_ATLAS_W, ND_SEVEN_RUNTIME_ATLAS_H, 0,
				             GL_RGBA, GL_UNSIGNED_BYTE, norm_rgba);
			}
		} else {
			glBindTexture(GL_TEXTURE_2D, s_gl.atlas_tex);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)dirty_y0,
			                ND_SEVEN_ATLAS_W, (GLsizei)dirty_h,
			                GL_RGBA, GL_UNSIGNED_BYTE,
			                &atlas_rgba[(size_t)dirty_y0 * ND_SEVEN_ATLAS_W]);
			if (norm_rgba) {
				glBindTexture(GL_TEXTURE_2D, s_gl.atlas_norm_tex);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)dirty_y0,
				                ND_SEVEN_ATLAS_W, (GLsizei)dirty_h,
				                GL_RGBA, GL_UNSIGNED_BYTE,
				                &norm_rgba[(size_t)dirty_y0 * ND_SEVEN_ATLAS_W]);
			}
		}
		s_gl.atlas_ver = cur_ver;
	}
}

static void gl_flush_staged_sprites(const uint32_t *atlas_rgba,
                                    float cos_y, float sin_y,
                                    float cos_p, float sin_p)
{
	uint32_t core_n = s_sprite_core_n;
	uint32_t other_n = s_sprite_other_n;
	s_sprite_core_n = 0;
	s_sprite_other_n = 0;
	if (core_n == 0 && other_n == 0)
		return;

	gl_end_terrain_pass();
	gl_upload_atlas_if_needed(atlas_rgba);

	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;

	glTimerBegin(ND_GPU_PASS_BILLBOARDS);
	glUseProgram(s_gl.bb_pipe.prog);
	glUniform4f(s_gl.bb_pipe.uCamAngles, cos_y, sin_y, cos_p, sin_p);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s_gl.atlas_tex);
	glUniform1i(s_gl.bb_pipe.uAtlasTex, 0);
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, s_gl.atlas_norm_tex);
	glUniform1i(s_gl.bb_pipe.uAtlasNormTex, 2);
	{
		int hiz_lvl = (s_gl.hiz_levels > 2) ? 2 : (s_gl.hiz_levels > 0 ? (s_gl.hiz_levels - 1) : 0);
		GLuint hiz_tex = (s_gl.gpu_hiz_built && hiz_lvl >= 0) ? s_gl.hiz_mip_tex[hiz_lvl] : 0;
		glActiveTexture(GL_TEXTURE0 + 11);
		glBindTexture(GL_TEXTURE_2D, hiz_tex);
		glUniform1i(s_gl.bb_pipe.uHiZTex, 11);
		glUniform1f(s_gl.bb_pipe.uHiZActive, (s_gl.gpu_hiz_built && hiz_tex != 0) ? 1.0f : 0.0f);
		glActiveTexture(GL_TEXTURE0);
	}
	gl_bind_csm(s_gl.bb_pipe.uCloudShadowMap);
	gl_bind_terr_horizon(s_gl.bb_pipe.uTerrHorizonMap, 9);
	gl_bind_tree_shadow_read(s_gl.bb_pipe.uTreeShadowTex);
	gl_restore_noise_lut_units();
	glUniform1f(s_gl.bb_pipe.uSeaLevel, bb_sea_level);

	glBindBuffer(GL_ARRAY_BUFFER, s_gl.bb_vbo);
	for (GLuint a = 0; a < 7; a++) {
		glEnableVertexAttribArray(a);
		glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE, sizeof(nd_seven_gl_bb_inst_t), (size_t)(a * 16));
		glVertexAttribDivisor(a, 1);
	}

	if (core_n > 0) {
		s_gl.perf_bb_count += core_n;
		glBufferSubData(GL_ARRAY_BUFFER, 0, core_n * sizeof(nd_seven_gl_bb_inst_t), s_bb_instances);
		glUniform1i(s_gl.bb_pipe.uPass, 0);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glDisable(GL_BLEND);
		glDepthMask(GL_TRUE);
		glEnable(GL_STENCIL_TEST);
		glStencilMask(0x09);
		glStencilFunc(GL_ALWAYS, 0x01, 0x09);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)core_n);
		glStencilMask(0xFF);
		glDisable(GL_STENCIL_TEST);

		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		glUniform1i(s_gl.bb_pipe.uPass, 1);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)core_n);
		s_gl.res_depth_valid = false;
		s_gl.res_color_valid = false;
		if (s_gl.indirect_cmd_count < ND_GPU_INDIRECT_MAX) {
			nd_gpu_draw_elements_indirect_cmd_t *cmd = &s_gl.indirect_cmds[s_gl.indirect_cmd_count++];
			cmd->count = 4u;
			cmd->instance_count = core_n;
			cmd->first_index = 0u;
			cmd->base_vertex = 0;
			cmd->base_instance = s_gl.indirect_cmd_count - 1u;
		}
	}
	if (other_n > 0) {
		glBufferSubData(GL_ARRAY_BUFFER, 0, other_n * sizeof(nd_seven_gl_bb_inst_t), s_bb_other_instances);
		glUniform1i(s_gl.bb_pipe.uPass, 2);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)other_n);
		s_gl.res_color_valid = false;
		if (s_gl.indirect_cmd_count < ND_GPU_INDIRECT_MAX) {
			nd_gpu_draw_elements_indirect_cmd_t *cmd = &s_gl.indirect_cmds[s_gl.indirect_cmd_count++];
			cmd->count = 4u;
			cmd->instance_count = other_n;
			cmd->first_index = 0u;
			cmd->base_vertex = 0;
			cmd->base_instance = s_gl.indirect_cmd_count - 1u;
		}
	}

	glTimerEnd(ND_GPU_PASS_BILLBOARDS);
	for (GLuint a = 0; a < 7; a++) {
		glVertexAttribDivisor(a, 0);
		if (a > 0) glDisableVertexAttribArray(a);
	}
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
}

void gl_reset_billboard_frame_state(void)
{
	s_sprite_core_n = 0;
	s_sprite_other_n = 0;
	gl_mesh3d_reset_frame_state();
}

void nd_seven_gl_submit_sprites(const nd_scene_sprite_t *sprites, uint32_t sprite_count,
                                const nd_scene_particle_t *particles, uint32_t particle_count,
                                const uint32_t *atlas_rgba)
{
	if ((!sprites || sprite_count == 0) && (!particles || particle_count == 0))
		return;
	if (!s_gl.initialized || !s_gl.pipelines_ready || !s_gl.bb_pipe.prog)
		return;

	float cos_y = s_gl.cur_cos_y;
	float sin_y = s_gl.cur_sin_y;
	float cos_p = s_gl.cur_cos_p;
	float sin_p = s_gl.cur_sin_p;
	if (cos_y * cos_y + sin_y * sin_y < 0.01f) {
		float pitch_rad = ((s_gl.cur_pitch_deg > 1.0f) ? s_gl.cur_pitch_deg : 55.0f) * (PI_F / 180.0f);
		float yaw_rad = s_gl.cur_yaw_deg * (PI_F / 180.0f);
		cos_y = cosf(yaw_rad);
		sin_y = sinf(yaw_rad);
		cos_p = cosf(pitch_rad);
		sin_p = sinf(pitch_rad);
	}

	float det_scale = nd_seven_get_detail_scale();
	bool emit_shadows = (s_gl.cur_dist < 5000.0f * det_scale);
	bool emit_grass_shadows = (s_gl.cur_dist < 1800.0f * det_scale);
	bool emit_lamb_shadows = (s_lamb_shadow_light[3] > 0.01f && s_gl.cur_dist < 3800.0f * det_scale);
	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;

	for (uint32_t i = 0; i < sprite_count; i++) {
		const nd_scene_sprite_t *s = &sprites[i];
		bool is_glow = (s->style == ND_BB_STYLE_GLOW) || ((s->flags & ND_SCENE_SPR_GLOW) != 0u);
		bool is_grass = (s->style == ND_BB_STYLE_GRASS);
		bool want_shadow = false;
		bool want_lamb_shadow = false;

		if (!is_glow && (s->tint_rgba & 0xFFu) >= 90u) {
			if (is_grass)
				want_shadow = emit_grass_shadows && (s->width >= 4.0f && s->height >= 4.0f);
			else
				want_shadow = emit_shadows && (s->width >= 8.0f && s->height >= 8.0f);
		}
		if (want_shadow && emit_lamb_shadows) {
			float dx_l = s->wx - s_lamb_shadow_light[0];
			float dy_l = s->wy - s_lamb_shadow_light[1];
			float d2_l = dx_l * dx_l + dy_l * dy_l;
			want_lamb_shadow = (d2_l >= 4.0f && d2_l <= 290.0f * 290.0f);
		}

		uint32_t need_core = is_glow ? 0u : 1u;
		uint32_t need_other = (is_glow ? 1u : 0u) + (want_shadow ? 1u : 0u) + (want_lamb_shadow ? 1u : 0u);
		if (s_sprite_core_n + need_core > MAX_BB_INSTANCES ||
		    s_sprite_other_n + need_other > MAX_BB_INSTANCES) {
			gl_flush_staged_sprites(atlas_rgba, cos_y, sin_y, cos_p, sin_p);
		}

		billboard_basis_t basis;
		gl_eval_world_basis(s->wx, s->wy, s->wz, s->height, s->style, s->sway_kind,
		                    &s_gl.cur_pdef, s_gl.cur_origin, &basis);
		if (want_shadow)
			pack_sprite_shadow_quad_instance(s, &basis, &s_bb_other_instances[s_sprite_other_n++]);
		if (want_lamb_shadow) {
			if (pack_sprite_lamb_shadow_quad_instance(s, &basis, &s_bb_other_instances[s_sprite_other_n]))
				s_sprite_other_n++;
		}

		uint8_t bio_slot = ((s->flags & ND_SCENE_SPR_HAS_BIOME) && s->biome_id <= 18u)
		                   ? (uint8_t)(s->biome_id + 1u) : 0u;
		bool can_sub = (s->flags & ND_SCENE_SPR_CAN_SUBMERGE) != 0u;
		nd_seven_gl_bb_inst_t *dst = is_glow
			? &s_bb_other_instances[s_sprite_other_n++]
			: &s_bb_instances[s_sprite_core_n++];
		pack_quad_common(s->wx, s->wy, s->wz, s->width, s->height, s->anchor_y,
		                 s->u0, s->v0, s->u1, s->v1, s->tint_rgba, s->style,
		                 s->sway_kind, bio_slot, can_sub,
		                 &basis, cos_y, sin_y, cos_p, sin_p, dst);

		if (can_sub &&
		    (s->style == ND_BB_STYLE_STANDARD || s->style == ND_BB_STYLE_MINERAL) &&
		    bb_sea_level > -900.0f && (s->wz - s->water_z_off) < bb_sea_level + 0.15f) {
			s_gl.sprites_in_water = true;
		}
	}

	for (uint32_t i = 0; i < particle_count; i++) {
		const nd_scene_particle_t *p = &particles[i];
		if (s_sprite_other_n + 1u > MAX_BB_INSTANCES)
			gl_flush_staged_sprites(atlas_rgba, cos_y, sin_y, cos_p, sin_p);
		billboard_basis_t basis;
		gl_eval_world_basis(p->wx, p->wy, p->wz, p->height, ND_BB_STYLE_PARTICLE, ND_SCENE_SWAY_NONE,
		                    &s_gl.cur_pdef, s_gl.cur_origin, &basis);
		pack_quad_common(p->wx, p->wy, p->wz, p->width, p->height, p->height * 0.5f,
		                 p->u0, p->v0, p->u1, p->v1, p->tint_rgba, ND_BB_STYLE_PARTICLE,
		                 ND_SCENE_SWAY_NONE, 0u, false,
		                 &basis, cos_y, sin_y, cos_p, sin_p,
		                 &s_bb_other_instances[s_sprite_other_n++]);
	}

	gl_flush_staged_sprites(atlas_rgba, cos_y, sin_y, cos_p, sin_p);
}

void nd_seven_gl_submit_scene(const nd_seven_scene_t *scene)
{
	if (!scene)
		return;
	if (!s_gl.initialized || !s_gl.pipelines_ready)
		return;

	/* 1. Register dynamic local point lights */
	for (uint32_t i = 0; i < scene->light_count && s_gl.local_light_count < ND_MAX_TOTAL_LIGHTS; i++) {
		const nd_scene_light_t *lt = &scene->lights[i];
		float dx_l = lt->wx - s_gl.cur_lamb_light[0];
		float dy_l = lt->wy - s_gl.cur_lamb_light[1];
		if (s_gl.cur_lamb_light[3] <= 0.01f || (dx_l * dx_l + dy_l * dy_l) > 16.0f) {
			(void)nd_seven_gl_add_point_light(lt->wx, lt->wy, lt->wz,
			                                  lt->r, lt->g, lt->b,
			                                  lt->intensity, lt->radius);
		}
	}

	/* 2. Sync 3D mob actors */
	nd_seven_gl_submit_mob_actors(scene->mobs, scene->mob_count, scene->mob_dt);

	/* 3. Queue canonical far-horizon impostor rings */
	nd_seven_gl_submit_far_trees(scene->impostors, scene->impostor_count);

	/* 4. Flush depth-writing instanced grass chunks */
	nd_seven_gl_flush_grass();

	/* 5. End terrain pass & build GPU Hi-Z pyramid once before geometry batches */
	uint32_t total_items = scene->mesh3d_count + scene->sprite_count + scene->particle_count;
	gl_end_terrain_pass();
	if (total_items > 0 && !s_gl.gpu_hiz_built && s_gl.scene_ok && s_gl.hiz_valid &&
	    !(total_items <= 2u && s_gl.cur_dist > 2500.0f)) {
		(void)gl_build_hiz_pyramid();
	}

	/* 6. Submit & flush typed 3D meshes (Pass A shadow + Pass B + Pass C1/C2 + mid impostor queue) */
	if (scene->mesh3d_count > 0)
		nd_seven_gl_submit_mesh3d(scene->mesh3d, scene->mesh3d_count);
	nd_seven_gl_flush_mesh3d();

	/* 7. Flush unified octahedral impostors (mid + far single instanced pass) */
	if (s_gl.impostor_mid_count > 0u || (!s_gl.impostor_far_flushed && s_gl.impostor_far_count > 0u))
		nd_seven_gl_flush_mid_impostors();

	/* 8. Submit & flush 2D sprites + particles (atlas uploaded only if sprites/particles exist) */
	if (scene->sprite_count > 0 || scene->particle_count > 0) {
		s_gl.perf_bb_flushes++;
		nd_seven_gl_submit_sprites(scene->sprites, scene->sprite_count,
		                           scene->particles, scene->particle_count,
		                           scene->atlas_rgba);
	}

	/* 9. Finish 3D mob color/fur pass & fallback shadow passes, plus any remaining far impostors */
	float bb_sea_level = (s_gl.focal_sea_level > -900.0f) ? s_gl.focal_sea_level : s_gl.cur_sea_level;
	gl_finish_mobs_and_shadows(bb_sea_level);
	nd_seven_gl_flush_far_trees();
}
