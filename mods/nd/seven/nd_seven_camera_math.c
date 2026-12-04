/*
 * nd_seven_camera_math.c — Torus Frame, Camera MVP, Reprojection Matrix, Bayer Subpixel & Height Bake.
 */

#include "nd_seven_gl_internal.h"

void torus_frame_double(double wx, double wy, double wz,
                               const nd_planet_def_t *pdef,
                               double out_pos[3],
                               float out_E[3],
                               float out_S[3],
                               float out_N[3])
{
	double R = (pdef && pdef->major_r > 0.0f) ? (double)pdef->major_r : 2000000.0;
	double r0 = (pdef && pdef->minor_r > 0.0f) ? (double)pdef->minor_r : 1335000.0;
	double cx = pdef ? (double)pdef->center[0] : 0.0;
	double cy = pdef ? (double)pdef->center[1] : 0.0;
	double cz = pdef ? (double)pdef->center[2] : 0.0;
	double wdim_x = (double)ND_SEVEN_WORLD_DIM_W;
	double wdim_y = (double)ND_SEVEN_WORLD_DIM_H;

	corolla_surface_t surf = corolla_torus(R, r0);
	/* In corolla_eval_frame, theta = 2*pi*(v - 0.5), so v = (wy / wdim_y) + 0.5
	 * places wy = 0 at the outer equator (theta = 0). */
	double u = wx / wdim_x;
	double v = (wy / wdim_y) + 0.5;
	corolla_frame_t fr = {0};
	corolla_eval_frame(&surf, u, v, wz, &fr);

	bool has_rot = pdef && (pdef->rot[0] != 0.0f || pdef->rot[4] != 0.0f || pdef->rot[8] != 0.0f);
	if (has_rot) {
		double r00 = (double)pdef->rot[0], r01 = (double)pdef->rot[1], r02 = (double)pdef->rot[2];
		double r10 = (double)pdef->rot[3], r11 = (double)pdef->rot[4], r12 = (double)pdef->rot[5];
		double r20 = (double)pdef->rot[6], r21 = (double)pdef->rot[7], r22 = (double)pdef->rot[8];

		double px = fr.pos[0], py = fr.pos[1], pz = fr.pos[2];
		fr.pos[0] = r00 * px + r01 * py + r02 * pz;
		fr.pos[1] = r10 * px + r11 * py + r12 * pz;
		fr.pos[2] = r20 * px + r21 * py + r22 * pz;

		double ux = fr.tan_u[0], uy = fr.tan_u[1], uz = fr.tan_u[2];
		fr.tan_u[0] = r00 * ux + r01 * uy + r02 * uz;
		fr.tan_u[1] = r10 * ux + r11 * uy + r12 * uz;
		fr.tan_u[2] = r20 * ux + r21 * uy + r22 * uz;

		double vx = fr.tan_v[0], vy = fr.tan_v[1], vz = fr.tan_v[2];
		fr.tan_v[0] = r00 * vx + r01 * vy + r02 * vz;
		fr.tan_v[1] = r10 * vx + r11 * vy + r12 * vz;
		fr.tan_v[2] = r20 * vx + r21 * vy + r22 * vz;

		double nx = fr.norm[0], ny = fr.norm[1], nz = fr.norm[2];
		fr.norm[0] = r00 * nx + r01 * ny + r02 * nz;
		fr.norm[1] = r10 * nx + r11 * ny + r12 * nz;
		fr.norm[2] = r20 * nx + r21 * ny + r22 * nz;
	}

	if (out_pos) {
		out_pos[0] = cx + fr.pos[0];
		out_pos[1] = cy + fr.pos[1];
		out_pos[2] = cz + fr.pos[2];
	}
	if (out_E) {
		out_E[0] = (float)fr.tan_u[0];
		out_E[1] = (float)fr.tan_u[1];
		out_E[2] = (float)fr.tan_u[2];
	}
	if (out_S) {
		out_S[0] = (float)fr.tan_v[0];
		out_S[1] = (float)fr.tan_v[1];
		out_S[2] = (float)fr.tan_v[2];
	}
	if (out_N) {
		out_N[0] = (float)fr.norm[0];
		out_N[1] = (float)fr.norm[1];
		out_N[2] = (float)fr.norm[2];
	}
}

void nd_seven_gl_torus_frame(float wx, float wy, float wz,
                             const nd_planet_def_t *pdef,
                             float out_pos[3],
                             float out_E[3],
                             float out_S[3],
                             float out_N[3])
{
	double pos_d[3];
	torus_frame_double((double)wx, (double)wy, (double)wz, pdef, pos_d, out_E, out_S, out_N);
	if (out_pos) {
		out_pos[0] = (float)pos_d[0];
		out_pos[1] = (float)pos_d[1];
		out_pos[2] = (float)pos_d[2];
	}
}

bool nd_seven_gl_cloud_shell_ray_hit(const float ray_orig[3],
                                     const float ray_dir[3],
                                     float shell_z,
                                     const nd_planet_def_t *pdef,
                                     float *out_wx,
                                     float *out_wy,
                                     float *out_t)
{
	if (!ray_orig || !ray_dir)
		return false;

	double R = (pdef && pdef->major_r > 0.0f) ? (double)pdef->major_r : 2000000.0;
	double r0 = (pdef && pdef->minor_r > 0.0f) ? (double)pdef->minor_r : 1335000.0;
	double cx = pdef ? (double)pdef->center[0] : 0.0;
	double cy = pdef ? (double)pdef->center[1] : 0.0;
	double cz = pdef ? (double)pdef->center[2] : 0.0;
	double ox = (double)ray_orig[0] - cx;
	double oy = (double)ray_orig[1] - cy;
	double oz = (double)ray_orig[2] - cz;
	double dx = (double)ray_dir[0];
	double dy = (double)ray_dir[1];
	double dz = (double)ray_dir[2];

	bool has_rot = pdef && (pdef->rot[0] != 0.0f || pdef->rot[4] != 0.0f || pdef->rot[8] != 0.0f);
	double orig_b[3] = { ox, oy, oz };
	double dir_b[3]  = { dx, dy, dz };
	if (has_rot) {
		/* Transform inertial ray into body frame via transpose of pdef->rot */
		double r00 = (double)pdef->rot[0], r01 = (double)pdef->rot[1], r02 = (double)pdef->rot[2];
		double r10 = (double)pdef->rot[3], r11 = (double)pdef->rot[4], r12 = (double)pdef->rot[5];
		double r20 = (double)pdef->rot[6], r21 = (double)pdef->rot[7], r22 = (double)pdef->rot[8];
		orig_b[0] = r00 * ox + r10 * oy + r20 * oz;
		orig_b[1] = r01 * ox + r11 * oy + r21 * oz;
		orig_b[2] = r02 * ox + r12 * oy + r22 * oz;
		dir_b[0]  = r00 * dx + r10 * dy + r20 * dz;
		dir_b[1]  = r01 * dx + r11 * dy + r21 * dz;
		dir_b[2]  = r02 * dx + r12 * dy + r22 * dz;
	}

	corolla_surface_t surf = corolla_torus(R, r0 + (double)shell_z);
	corolla_hit_t hit = {0};
	if (!corolla_ray_hit(&surf, orig_b, dir_b, 1.0, 200000000.0, &hit) || !hit.hit)
		return false;

	/* Front-hull test: ray must enter the cloud shell from outside (dir . norm < 0) */
	double ndotd = hit.norm[0] * dir_b[0] + hit.norm[1] * dir_b[1] + hit.norm[2] * dir_b[2];
	if (ndotd >= -0.01)
		return false;

	double wdim_x = (double)ND_SEVEN_WORLD_DIM_W;
	double wdim_y = (double)ND_SEVEN_WORLD_DIM_H;
	double v_shift = hit.v - 0.5;
	if (v_shift < 0.0)
		v_shift += 1.0;

	if (out_wx) *out_wx = (float)(hit.u * wdim_x);
	if (out_wy) *out_wy = (float)(v_shift * wdim_y);
	if (out_t)  *out_t  = (float)hit.t;
	return true;
}

void nd_seven_gl_compute_mvp_ex(uint32_t vp_w, uint32_t vp_h,
                                float tx, float ty, float tz,
                                float dist, float yaw_deg, float pitch_deg, float fov_deg,
                                const nd_planet_def_t *pdef,
                                float out_mvp[16],
                                float out_eye[3],
                                float out_target[3],
                                float out_up[3])
{
	float target[3], E[3], S[3], N[3];
	nd_seven_gl_torus_frame(tx, ty, tz, pdef, target, E, S, N);

	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);
	float d = (dist > 1.0f) ? dist : ND_SEVEN_CAM_DIST;

	float horiz[3] = {
		sin_y * E[0] + cos_y * S[0],
		sin_y * E[1] + cos_y * S[1],
		sin_y * E[2] + cos_y * S[2]
	};

	float eye[3] = {
		target[0] + d * (cos_p * horiz[0] + sin_p * N[0]),
		target[1] + d * (cos_p * horiz[1] + sin_p * N[1]),
		target[2] + d * (cos_p * horiz[2] + sin_p * N[2])
	};
	float up[3] = {
		-sin_p * horiz[0] + cos_p * N[0],
		-sin_p * horiz[1] + cos_p * N[1],
		-sin_p * horiz[2] + cos_p * N[2]
	};

	if (out_eye) { out_eye[0] = eye[0]; out_eye[1] = eye[1]; out_eye[2] = eye[2]; }
	if (out_target) { out_target[0] = target[0]; out_target[1] = target[1]; out_target[2] = target[2]; }
	if (out_up) { out_up[0] = up[0]; out_up[1] = up[1]; out_up[2] = up[2]; }

	if (out_mvp) {
		float modelview[16], proj[16];
		ar_mat4_lookat_lh(modelview, eye, target, up);

		float fov_rad = fov_deg * (PI_F / 180.0f);
		float aspect = (vp_h > 0) ? ((float)vp_w / (float)vp_h) : 1.333333f;
		float near_z = (d * 0.005f > 2.0f) ? (d * 0.005f) : 2.0f;
		float far_z = (d * 20.0f > 80000000.0f) ? (d * 20.0f) : 80000000.0f;

		ar_mat4_perspective(proj, fov_rad, aspect, near_z, far_z);
		ar_mat4_multiply(out_mvp, proj, modelview);
	}
}

void nd_seven_gl_compute_mvp(uint32_t vp_w, uint32_t vp_h,
                             float tx, float ty, float tz,
                             float dist, float pitch_deg, float fov_deg,
                             const nd_planet_def_t *pdef,
                             float out_mvp[16],
                             float out_eye[3],
                             float out_target[3],
                             float out_up[3])
{
	nd_seven_gl_compute_mvp_ex(vp_w, vp_h, tx, ty, tz, dist, 0.0f, pitch_deg, fov_deg,
	                           pdef, out_mvp, out_eye, out_target, out_up);
}

void nd_seven_gl_compute_mvp_rel_ex(uint32_t vp_w, uint32_t vp_h,
                                    float tx, float ty, float tz,
                                    float dist, float yaw_deg, float pitch_deg, float fov_deg,
                                    const nd_planet_def_t *pdef,
                                    float out_mvp[16],
                                    double out_origin_d[3],
                                    float out_eye_rel[3],
                                    float out_eye_abs[3])
{
	double origin_d[3];
	float E[3], S[3], N[3];
	torus_frame_double((double)tx, (double)ty, 0.0, pdef, origin_d, E, S, N);

	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);
	float d = (dist > 1.0f) ? dist : ND_SEVEN_CAM_DIST;

	float horiz[3] = {
		sin_y * E[0] + cos_y * S[0],
		sin_y * E[1] + cos_y * S[1],
		sin_y * E[2] + cos_y * S[2]
	};
	float target_rel[3] = {
		tz * N[0],
		tz * N[1],
		tz * N[2]
	};
	float view_to_eye[3] = {
		cos_p * horiz[0] + sin_p * N[0],
		cos_p * horiz[1] + sin_p * N[1],
		cos_p * horiz[2] + sin_p * N[2]
	};
	float eye_rel[3] = {
		target_rel[0] + d * view_to_eye[0],
		target_rel[1] + d * view_to_eye[1],
		target_rel[2] + d * view_to_eye[2]
	};
	float up[3] = {
		-sin_p * horiz[0] + cos_p * N[0],
		-sin_p * horiz[1] + cos_p * N[1],
		-sin_p * horiz[2] + cos_p * N[2]
	};

	if (out_origin_d) {
		out_origin_d[0] = origin_d[0];
		out_origin_d[1] = origin_d[1];
		out_origin_d[2] = origin_d[2];
	}
	if (out_eye_rel) {
		out_eye_rel[0] = eye_rel[0];
		out_eye_rel[1] = eye_rel[1];
		out_eye_rel[2] = eye_rel[2];
	}
	if (out_eye_abs) {
		out_eye_abs[0] = (float)(origin_d[0] + (double)eye_rel[0]);
		out_eye_abs[1] = (float)(origin_d[1] + (double)eye_rel[1]);
		out_eye_abs[2] = (float)(origin_d[2] + (double)eye_rel[2]);
	}

	if (out_mvp) {
		float modelview[16], proj[16];
		ar_mat4_lookat_lh(modelview, eye_rel, target_rel, up);

		float fov_rad = fov_deg * (PI_F / 180.0f);
		float aspect = (vp_h > 0) ? ((float)vp_w / (float)vp_h) : 1.333333f;
		float near_z = (d * 0.005f > 2.0f) ? (d * 0.005f) : 2.0f;
		float far_z = (d * 20.0f > 80000000.0f) ? (d * 20.0f) : 80000000.0f;

		ar_mat4_perspective(proj, fov_rad, aspect, near_z, far_z);
		ar_mat4_multiply(out_mvp, proj, modelview);
	}
}

void nd_seven_gl_compute_flat_mvp_ex(uint32_t vp_w, uint32_t vp_h,
                                     float tx, float ty, float tz,
                                     float dist, float yaw_deg, float pitch_deg, float fov_deg,
                                     float out_mvp[16])
{
	float yaw_rad = yaw_deg * (PI_F / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (PI_F / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);
	float d = (dist > 1.0f) ? dist : ND_SEVEN_CAM_DIST;

	float hx = sin_y;
	float hy = cos_y;
	float eye[3] = { tx + d * cos_p * hx, ty + d * cos_p * hy, tz + d * sin_p };
	float target[3] = { tx, ty, tz };
	float up[3] = { -sin_p * hx, -sin_p * hy, cos_p };

	float modelview[16], proj[16];
	ar_mat4_lookat_lh(modelview, eye, target, up);

	float fov_rad = fov_deg * (PI_F / 180.0f);
	float aspect = (vp_h > 0) ? ((float)vp_w / (float)vp_h) : 1.333333f;
	float near_z = (d * 0.005f > 2.0f) ? (d * 0.005f) : 2.0f;
	float far_z = (d * 25.0f > 40000.0f) ? (d * 25.0f) : 40000.0f;

	ar_mat4_perspective(proj, fov_rad, aspect, near_z, far_z);
	ar_mat4_multiply(out_mvp, proj, modelview);
}

void nd_seven_gl_compute_flat_mvp(uint32_t vp_w, uint32_t vp_h,
                                  float tx, float ty, float tz,
                                  float dist, float pitch_deg, float fov_deg,
                                  float out_mvp[16])
{
	nd_seven_gl_compute_flat_mvp_ex(vp_w, vp_h, tx, ty, tz, dist, 0.0f, pitch_deg, fov_deg, out_mvp);
}


static inline float get_h32(const int32_t *buf, int px, int py, int w, int h)
{
	if (px < 0) px = 0;
	if (px >= w) px = w - 1;
	if (py < 0) py = 0;
	if (py >= h) py = h - 1;
	return (float)buf[py * w + px];
}

float nd_seven_gl_sample_height_smooth(const int32_t *height_i32,
                                       uint32_t tex_w, uint32_t tex_h,
                                       float u, float v,
                                       float span_x, float span_y,
                                       float *out_grad_x, float *out_grad_y)
{
	if (!height_i32 || tex_w < 2 || tex_h < 2) return 0.0f;

	float max_xf = (float)(tex_w - 1);
	float max_yf = (float)(tex_h - 1);

	float uc = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
	float vc = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);

	float px = uc * max_xf;
	float py = vc * max_yf;

	int ix = (int)floorf(px);
	int iy = (int)floorf(py);

	float fx = px - (float)ix;
	float fy = py - (float)iy;

	int w = (int)tex_w;
	int h = (int)tex_h;

	float wx[4] = {
		fx * (-0.5f + fx * (1.0f - 0.5f * fx)),
		1.0f + fx * fx * (-2.5f + 1.5f * fx),
		fx * (0.5f + fx * (2.0f - 1.5f * fx)),
		fx * fx * (-0.5f + 0.5f * fx)
	};
	float wy[4] = {
		fy * (-0.5f + fy * (1.0f - 0.5f * fy)),
		1.0f + fy * fy * (-2.5f + 1.5f * fy),
		fy * (0.5f + fy * (2.0f - 1.5f * fy)),
		fy * fy * (-0.5f + 0.5f * fy)
	};
	float dwx[4] = {
		-0.5f + fx * (2.0f - 1.5f * fx),
		fx * (-5.0f + 4.5f * fx),
		0.5f + fx * (4.0f - 4.5f * fx),
		fx * (-1.0f + 1.5f * fx)
	};
	float dwy[4] = {
		-0.5f + fy * (2.0f - 1.5f * fy),
		fy * (-5.0f + 4.5f * fy),
		0.5f + fy * (4.0f - 4.5f * fy),
		fy * (-1.0f + 1.5f * fy)
	};

	float h_bicubic = 0.0f;
	float gx_bicubic = 0.0f;
	float gy_bicubic = 0.0f;

	for (int j = 0; j < 4; j++) {
		float row_h = 0.0f;
		float row_dx = 0.0f;
		int cy = iy + j - 1;
		for (int i = 0; i < 4; i++) {
			int cx = ix + i - 1;
			float val = get_h32(height_i32, cx, cy, w, h);
			row_h += val * wx[i];
			row_dx += val * dwx[i];
		}
		h_bicubic += row_h * wy[j];
		gx_bicubic += row_dx * wy[j];
		gy_bicubic += row_h * dwy[j];
	}

	float border_x = fminf(px, max_xf - px);
	float border_y = fminf(py, max_yf - py);
	float border_dist = fminf(border_x, border_y);
	float border_blend = border_dist < 0.0f ? 0.0f : (border_dist > 1.0f ? 1.0f : border_dist);

	float h00 = get_h32(height_i32, ix,     iy,     w, h);
	float h10 = get_h32(height_i32, ix + 1, iy,     w, h);
	float h01 = get_h32(height_i32, ix,     iy + 1, w, h);
	float h11 = get_h32(height_i32, ix + 1, iy + 1, w, h);

	float b0 = h00 + (h10 - h00) * fx;
	float b1 = h01 + (h11 - h01) * fx;
	float h_linear = b0 + (b1 - b0) * fy;

	float raw_h = h_linear + (h_bicubic - h_linear) * border_blend;

	if (out_grad_x || out_grad_y) {
		float dx_linear = (h10 - h00) + ((h11 - h01) - (h10 - h00)) * fy;
		float dy_linear = (h01 - h00) + ((h11 - h10) - (h01 - h00)) * fx;
		float final_gx = dx_linear + (gx_bicubic - dx_linear) * border_blend;
		float final_gy = dy_linear + (gy_bicubic - dy_linear) * border_blend;
		if (out_grad_x) *out_grad_x = final_gx * (max_xf / (span_x > 0.0f ? span_x : 160.0f));
		if (out_grad_y) *out_grad_y = final_gy * (max_yf / (span_y > 0.0f ? span_y : 128.0f));
	}

	return raw_h * 0.0625f;
}

float nd_seven_gl_eval_water_radius(const int32_t *height_i32,
                                    uint32_t tex_w, uint32_t tex_h,
                                    float u, float v,
                                    float span_x, float span_y,
                                    float r0, float sea_level,
                                    float *out_wz, float *out_water_depth)
{
	float wz = nd_seven_gl_sample_height_smooth(height_i32, tex_w, tex_h, u, v, span_x, span_y, NULL, NULL);
	float depth = sea_level - wz;

	if (out_wz) *out_wz = wz;
	if (out_water_depth) *out_water_depth = depth;

	if (depth <= 0.0f) {
		return r0 + fminf(wz, sea_level) - 2.0f;
	} else {
		return r0 + sea_level;
	}
}

static inline float chunk_h_extrap(const int32_t *h, int32_t x, int32_t y,
                                   int32_t w, int32_t h_dim)
{
	int32_t cx = (x < 0) ? 0 : ((x >= w) ? (w - 1) : x);
	int32_t cy = (y < 0) ? 0 : ((y >= h_dim) ? (h_dim - 1) : y);
	float hc = (float)h[(size_t)cy * (size_t)w + (size_t)cx];
	if (cx == x && cy == y)
		return hc;
	int32_t sx = (cx > x) ? 1 : ((cx < x) ? -1 : 0);
	int32_t sy = (cy > y) ? 1 : ((cy < y) ? -1 : 0);
	int32_t ix = cx + sx;
	int32_t iy = cy + sy;
	if (ix < 0) ix = 0; else if (ix >= w) ix = w - 1;
	if (iy < 0) iy = 0; else if (iy >= h_dim) iy = h_dim - 1;
	float hin = (float)h[(size_t)iy * (size_t)w + (size_t)ix];
	return 2.0f * hc - hin;
}

void nd_seven_gl_bake_chunk_height_derived_rel(const int32_t *height_i32,
                                               uint32_t tex_w, uint32_t tex_h,
                                               float span_x, float span_y,
                                               float base_z_wu,
                                               float *out_rgba)
{
	if (!out_rgba || tex_w == 0u || tex_h == 0u)
		return;
	size_t n = (size_t)tex_w * (size_t)tex_h;
	if (!height_i32) {
		memset(out_rgba, 0, n * 4u * sizeof(float));
		return;
	}
	int32_t iw = (int32_t)tex_w;
	int32_t ih = (int32_t)tex_h;
	float max_x = (tex_w > 1u) ? (float)(tex_w - 1u) : 1.0f;
	float max_y = (tex_h > 1u) ? (float)(tex_h - 1u) : 1.0f;
	float t2w_x = max_x / fmaxf(1.0f, span_x);
	float t2w_y = max_y / fmaxf(1.0f, span_y);
	float gx_scale = 0.5f * 0.0625f * t2w_x;
	float gy_scale = 0.5f * 0.0625f * t2w_y;
	float lap_scale = 0.16f * (t2w_x + t2w_y);
	double base_z_d = (double)base_z_wu;

	for (int32_t y = 0; y < ih; y++) {
		int32_t y_m = y - 1;
		int32_t y_p = y + 1;
		bool y_interior = (y > 0 && y < ih - 1);
		const int32_t *row_c = height_i32 + (size_t)y * (size_t)iw;
		const int32_t *row_m = y_interior ? (row_c - iw) : NULL;
		const int32_t *row_p = y_interior ? (row_c + iw) : NULL;
		float *dst = out_rgba + (size_t)y * (size_t)iw * 4u;
		for (int32_t x = 0; x < iw; x++) {
			float hc = (float)row_c[x];
			float hl, hr, hd, hu;
			if (y_interior && x > 0 && x < iw - 1) {
				hl = (float)row_c[x - 1];
				hr = (float)row_c[x + 1];
				hd = (float)row_m[x];
				hu = (float)row_p[x];
			} else {
				hl = chunk_h_extrap(height_i32, x - 1, y, iw, ih);
				hr = chunk_h_extrap(height_i32, x + 1, y, iw, ih);
				hd = chunk_h_extrap(height_i32, x, y_m, iw, ih);
				hu = chunk_h_extrap(height_i32, x, y_p, iw, ih);
			}
			dst[0] = (float)((double)row_c[x] * 0.0625 - base_z_d);
			dst[1] = (hr - hl) * gx_scale;
			dst[2] = (hu - hd) * gy_scale;
			dst[3] = (hl + hr + hd + hu - 4.0f * hc) * lap_scale;
			dst += 4;
		}
	}
}

void nd_seven_gl_bake_chunk_height_derived(const int32_t *height_i32,
                                           uint32_t tex_w, uint32_t tex_h,
                                           float span_x, float span_y,
                                           float *out_rgba)
{
	nd_seven_gl_bake_chunk_height_derived_rel(height_i32, tex_w, tex_h,
	                                          span_x, span_y, 0.0f, out_rgba);
}

void nd_seven_gl_cloud_subpixel(uint32_t phase, uint32_t qrw, uint32_t qrh,
                                int *out_px, int *out_py,
                                float *out_jx, float *out_jy)
{
	/* Diagonal 2x2 Bayer sequence spreads samples maximally over every 2-frame window */
	static const int k_px[4] = { 0, 1, 1, 0 };
	static const int k_py[4] = { 0, 1, 0, 1 };
	uint32_t idx = phase & 3u;
	int px = k_px[idx];
	int py = k_py[idx];
	if (out_px) *out_px = px;
	if (out_py) *out_py = py;
	if (out_jx) *out_jx = (qrw > 0u) ? ((0.5f - (float)px) / (float)qrw) : 0.0f;
	if (out_jy) *out_jy = (qrh > 0u) ? ((0.5f - (float)py) / (float)qrh) : 0.0f;
}

static bool gl_invert_mat4_d(const double m[16], double inv_out[16])
{
	/* Column-major 4x4 Gauss-Jordan inversion with partial pivoting */
	double aug[4][8];
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			aug[r][c] = m[c * 4 + r];
			aug[r][c + 4] = (r == c) ? 1.0 : 0.0;
		}
	}
	for (int col = 0; col < 4; col++) {
		int piv = col;
		double best = fabs(aug[col][col]);
		for (int r = col + 1; r < 4; r++) {
			double v = fabs(aug[r][col]);
			if (v > best) {
				best = v;
				piv = r;
			}
		}
		if (best < 1e-24 || !isfinite(best))
			return false;
		if (piv != col) {
			for (int j = 0; j < 8; j++) {
				double tmp = aug[col][j];
				aug[col][j] = aug[piv][j];
				aug[piv][j] = tmp;
			}
		}
		double inv_p = 1.0 / aug[col][col];
		for (int j = 0; j < 8; j++)
			aug[col][j] *= inv_p;
		for (int r = 0; r < 4; r++) {
			if (r == col)
				continue;
			double f = aug[r][col];
			if (f == 0.0)
				continue;
			for (int j = 0; j < 8; j++)
				aug[r][j] -= f * aug[col][j];
		}
	}
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			double v = aug[r][c + 4];
			if (!isfinite(v))
				return false;
			inv_out[c * 4 + r] = v;
		}
	}
	return true;
}

static void gl_mul_mat4_d(const double a[16], const double b[16], double out[16])
{
	for (int c = 0; c < 4; c++) {
		for (int r = 0; r < 4; r++) {
			out[c * 4 + r] =
				a[0 * 4 + r] * b[c * 4 + 0] +
				a[1 * 4 + r] * b[c * 4 + 1] +
				a[2 * 4 + r] * b[c * 4 + 2] +
				a[3 * 4 + r] * b[c * 4 + 3];
		}
	}
}

bool nd_seven_gl_compute_reproj_mat(const float cur_mvp[16], const double cur_origin[3],
                                    const float prev_mvp[16], const double prev_origin[3],
                                    float out_reproj[16])
{
	if (!cur_mvp || !prev_mvp || !out_reproj)
		return false;

	/* Fast exact identity path when camera and origin are completely stationary */
	double dx = (cur_origin && prev_origin) ? (cur_origin[0] - prev_origin[0]) : 0.0;
	double dy = (cur_origin && prev_origin) ? (cur_origin[1] - prev_origin[1]) : 0.0;
	double dz = (cur_origin && prev_origin) ? (cur_origin[2] - prev_origin[2]) : 0.0;
	if (dx == 0.0 && dy == 0.0 && dz == 0.0 &&
	    memcmp(cur_mvp, prev_mvp, 16 * sizeof(float)) == 0) {
		for (int i = 0; i < 16; i++)
			out_reproj[i] = ((i % 5) == 0) ? 1.0f : 0.0f;
		return true;
	}

	double cur_d[16], prev_d[16], inv_cur[16], trans[16], tmp[16], reproj_d[16];
	for (int i = 0; i < 16; i++) {
		cur_d[i] = (double)cur_mvp[i];
		prev_d[i] = (double)prev_mvp[i];
		trans[i] = ((i % 5) == 0) ? 1.0 : 0.0;
	}
	trans[12] = dx;
	trans[13] = dy;
	trans[14] = dz;

	if (!gl_invert_mat4_d(cur_d, inv_cur)) {
		for (int i = 0; i < 16; i++)
			out_reproj[i] = ((i % 5) == 0) ? 1.0f : 0.0f;
		return false;
	}
	gl_mul_mat4_d(prev_d, trans, tmp);
	gl_mul_mat4_d(tmp, inv_cur, reproj_d);
	for (int i = 0; i < 16; i++) {
		if (!isfinite(reproj_d[i])) {
			for (int j = 0; j < 16; j++)
				out_reproj[j] = ((j % 5) == 0) ? 1.0f : 0.0f;
			return false;
		}
		out_reproj[i] = (float)reproj_d[i];
	}
	return true;
}

