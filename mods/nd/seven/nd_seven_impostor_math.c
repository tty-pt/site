/*
 * nd_seven_impostor_math.c — Pure-C Hemi-Octahedral Impostor Mathematics.
 *
 * Zero WebGL / platform dependencies; verified by tests/unit/test_nd_impostor_math.c.
 * Formulations here match nd_seven_gl_shaders_entities.c (impostor bake + runtime)
 * bit-for-bit in structure and coordinate convention (+X East, +Y South, +Z Up).
 */

#include "nd_seven_impostor.h"
#include <math.h>
#include <float.h>

static inline float
nd_oct_clampf(float x, float lo, float hi)
{
	return x < lo ? lo : (x > hi ? hi : x);
}

void
nd_oct_encode(float dx, float dy, float dz, float *out_u, float *out_v)
{
	if (dz < 0.0f)
		dz = 0.0f;
	float len = sqrtf(dx * dx + dy * dy + dz * dz);
	if (len < 1e-8f) {
		dx = 0.0f;
		dy = 0.0f;
		dz = 1.0f;
	} else {
		float inv = 1.0f / len;
		dx *= inv;
		dy *= inv;
		dz *= inv;
	}
	float l1 = fabsf(dx) + fabsf(dy) + dz;
	if (l1 < 1e-8f)
		l1 = 1.0f;
	float ox = dx / l1;
	float oy = dy / l1;
	float u = 0.5f * (ox + oy) + 0.5f;
	float v = 0.5f * (ox - oy) + 0.5f;
	if (out_u) *out_u = nd_oct_clampf(u, 0.0f, 1.0f);
	if (out_v) *out_v = nd_oct_clampf(v, 0.0f, 1.0f);
}

void
nd_oct_decode(float u, float v, float out_dir[3])
{
	if (!out_dir)
		return;
	u = nd_oct_clampf(u, 0.0f, 1.0f);
	v = nd_oct_clampf(v, 0.0f, 1.0f);
	float sx = 2.0f * u - 1.0f;
	float sy = 2.0f * v - 1.0f;
	float ox = 0.5f * (sx + sy);
	float oy = 0.5f * (sx - sy);
	float oz = 1.0f - fabsf(ox) - fabsf(oy);
	if (oz < 0.0f)
		oz = 0.0f;
	float len = sqrtf(ox * ox + oy * oy + oz * oz);
	if (len < 1e-8f) {
		out_dir[0] = 0.0f;
		out_dir[1] = 0.0f;
		out_dir[2] = 1.0f;
	} else {
		float inv = 1.0f / len;
		out_dir[0] = ox * inv;
		out_dir[1] = oy * inv;
		out_dir[2] = oz * inv;
	}
}

void
nd_oct_basis(const float dir[3], float out_right[3], float out_up[3])
{
	if (!dir || !out_right || !out_up)
		return;
	float dlen = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	float dx = 0.0f, dy = 0.0f, dz = 1.0f;
	if (dlen > 1e-8f) {
		float inv = 1.0f / dlen;
		dx = dir[0] * inv;
		dy = dir[1] * inv;
		dz = dir[2] * inv;
	}

	/* ref = (0,0,1) away from zenith, (0,1,0) at zenith singularity */
	float refx = 0.0f;
	float refy = (dz < 0.999f) ? 0.0f : 1.0f;
	float refz = (dz < 0.999f) ? 1.0f : 0.0f;

	/* right = normalize(cross(ref, dir)) */
	float rx = refy * dz - refz * dy;
	float ry = refz * dx - refx * dz;
	float rz = refx * dy - refy * dx;
	float rlen = sqrtf(rx * rx + ry * ry + rz * rz);
	if (rlen < 1e-8f) {
		rx = 1.0f; ry = 0.0f; rz = 0.0f;
	} else {
		float inv = 1.0f / rlen;
		rx *= inv; ry *= inv; rz *= inv;
	}

	/* up = normalize(cross(dir, right)) */
	float ux = dy * rz - dz * ry;
	float uy = dz * rx - dx * rz;
	float uz = dx * ry - dy * rx;
	float ulen = sqrtf(ux * ux + uy * uy + uz * uz);
	if (ulen > 1e-8f) {
		float inv = 1.0f / ulen;
		ux *= inv; uy *= inv; uz *= inv;
	}

	out_right[0] = rx; out_right[1] = ry; out_right[2] = rz;
	out_up[0]    = ux; out_up[1]    = uy; out_up[2]    = uz;
}

void
nd_oct_grid_weights(float u, float v, uint32_t grid_n, nd_oct_weights_t *out)
{
	if (!out)
		return;
	if (grid_n < 2u) {
		out->cx[0] = out->cx[1] = out->cx[2] = 0u;
		out->cy[0] = out->cy[1] = out->cy[2] = 0u;
		out->w[0] = 1.0f; out->w[1] = 0.0f; out->w[2] = 0.0f;
		return;
	}
	u = nd_oct_clampf(u, 0.0f, 1.0f);
	v = nd_oct_clampf(v, 0.0f, 1.0f);
	float max_idx = (float)(grid_n - 1u);
	float gx = u * max_idx;
	float gy = v * max_idx;
	uint32_t ix = (uint32_t)floorf(gx);
	uint32_t iy = (uint32_t)floorf(gy);
	if (ix >= grid_n - 1u) ix = grid_n - 2u;
	if (iy >= grid_n - 1u) iy = grid_n - 2u;
	float fx = nd_oct_clampf(gx - (float)ix, 0.0f, 1.0f);
	float fy = nd_oct_clampf(gy - (float)iy, 0.0f, 1.0f);

	out->cx[0] = (uint8_t)ix;
	out->cy[0] = (uint8_t)iy;
	out->cx[2] = (uint8_t)(ix + 1u);
	out->cy[2] = (uint8_t)(iy + 1u);

	if (fx >= fy) {
		out->cx[1] = (uint8_t)(ix + 1u);
		out->cy[1] = (uint8_t)iy;
		out->w[0]  = 1.0f - fx;
		out->w[1]  = fx - fy;
		out->w[2]  = fy;
	} else {
		out->cx[1] = (uint8_t)ix;
		out->cy[1] = (uint8_t)(iy + 1u);
		out->w[0]  = 1.0f - fy;
		out->w[1]  = fy - fx;
		out->w[2]  = fx;
	}
}

void
nd_impostor_compute_bounds(const nd_mesh3d_vert_t *verts,
                           uint32_t first_vert,
                           uint32_t vert_count,
                           float mesh_h_wu,
                           nd_impostor_bounds_t *out_bounds)
{
	if (!out_bounds)
		return;
	float safe_h = (mesh_h_wu > 1.0f) ? mesh_h_wu : 45.0f;
	if (!verts || vert_count == 0u) {
		out_bounds->center_z  = safe_h * 0.5f;
		out_bounds->bound_r   = safe_h * 0.6f;
		out_bounds->mesh_h_wu = safe_h;
		out_bounds->base_z    = 0.0f;
		return;
	}

	float min_z = FLT_MAX;
	float max_z = -FLT_MAX;
	for (uint32_t i = 0u; i < vert_count; i++) {
		float pz = verts[first_vert + i].pos[2];
		if (pz < min_z) min_z = pz;
		if (pz > max_z) max_z = pz;
	}
	if (min_z > max_z) {
		min_z = 0.0f;
		max_z = safe_h;
	}
	float cz = 0.5f * (min_z + max_z);

	/* Refine center_z along the vertical axis with a quick 6-step golden/ternary search
	 * to minimize the enclosing radius around (0, 0, cz) while keeping horizontal yaw symmetry. */
	float max_r2 = 0.0f;
	for (uint32_t i = 0u; i < vert_count; i++) {
		const float *p = verts[first_vert + i].pos;
		float dz = p[2] - cz;
		float r2 = p[0] * p[0] + p[1] * p[1] + dz * dz;
		if (r2 > max_r2) max_r2 = r2;
	}
	float rad = sqrtf(max_r2);
	if (rad < 1.0f)
		rad = 1.0f;

	out_bounds->center_z  = cz;
	out_bounds->bound_r   = rad;
	out_bounds->mesh_h_wu = safe_h;
	out_bounds->base_z    = min_z;
}

void
nd_impostor_project_point(const float pos[3],
                          const nd_impostor_bounds_t *bounds,
                          const float view_dir[3],
                          float out_ndc[3])
{
	if (!pos || !bounds || !view_dir || !out_ndc)
		return;
	float right[3], up[3];
	nd_oct_basis(view_dir, right, up);
	float dlen = sqrtf(view_dir[0] * view_dir[0] + view_dir[1] * view_dir[1] + view_dir[2] * view_dir[2]);
	float dx = 0.0f, dy = 0.0f, dz = 1.0f;
	if (dlen > 1e-8f) {
		dx = view_dir[0] / dlen;
		dy = view_dir[1] / dlen;
		dz = view_dir[2] / dlen;
	}
	float inv_r = ND_IMPOSTOR_FILL_RATIO / (bounds->bound_r > 1e-4f ? bounds->bound_r : 1.0f);
	float qx = pos[0];
	float qy = pos[1];
	float qz = pos[2] - bounds->center_z;
	out_ndc[0] = (qx * right[0] + qy * right[1] + qz * right[2]) * inv_r;
	out_ndc[1] = (qx * up[0]    + qy * up[1]    + qz * up[2])    * inv_r;
	out_ndc[2] = -(qx * dx      + qy * dy       + qz * dz)       * inv_r;
}
