/*
 * test_nd_impostor_math.c — Standalone unit tests for pure-C hemi-octahedral impostor math.
 *
 * Verifies:
 *   1. Struct layouts (16B bounds, 32B GPU instance).
 *   2. Encode <-> decode bijection across 1,000+ upper-hemisphere directions (max dot err < 1e-5).
 *   3. Boundary / seam / pole continuity along all 4 edges, 4 corners, and zenith.
 *   4. 3-corner barycentric grid weights (non-negative, sum == 1.0 +/- 1e-6, grid bounds [0..7],
 *      exact corner identity, diagonal continuity).
 *   5. Orthonormal view basis (unit length, mutual orthogonality, right-handedness, zero pole
 *      singularity on all 64 8x8 grid cell directions).
 *   6. Tight bounding sphere & base/top pivot alignment: every vertex projects strictly inside
 *      [-FILL_RATIO, +FILL_RATIO] across all 64 views, and the runtime quad round-trip matches
 *      baked cell UVs for base (0,0,0) and crown top (0,0,mesh_h_wu).
 */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "nd_seven_impostor.h"

static int g_failures = 0;

#define CHECK(cond, fmt, ...) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL [%s:%d]: " fmt "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
		g_failures++; \
	} \
} while (0)

static float
dot3(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void
cross3(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void
test_struct_layouts(void)
{
	CHECK(sizeof(nd_impostor_bounds_t) == 16u,
	      "nd_impostor_bounds_t size=%zu expected 16", sizeof(nd_impostor_bounds_t));
	CHECK(sizeof(nd_impostor_inst_gpu_t) == 32u,
	      "nd_impostor_inst_gpu_t size=%zu expected 32", sizeof(nd_impostor_inst_gpu_t));
	CHECK(ND_IMPOSTOR_MAX_SPECIES >= (unsigned)ND_PLANT_MAX,
	      "atlas slots=%u must cover ND_PLANT_MAX=%u",
	      ND_IMPOSTOR_MAX_SPECIES, (unsigned)ND_PLANT_MAX);
}

static void
test_encode_decode_roundtrip(void)
{
	float max_dot_err = 0.0f;
	int count = 0;
	/* Fibonacci hemisphere + explicit elevation/azimuth sweep (1,200+ directions) */
	for (int e = 0; e <= 20; e++) {
		float elev = (float)e * (1.57079632679f / 20.0f);
		float ce = cosf(elev);
		float se = sinf(elev);
		int az_steps = (e == 20) ? 1 : 60;
		for (int a = 0; a < az_steps; a++) {
			float az = (float)a * (6.28318530718f / (float)az_steps);
			float d[3] = { ce * cosf(az), ce * sinf(az), se };
			float u = -1.0f, v = -1.0f;
			float dec[3] = { 0, 0, 0 };
			nd_oct_encode(d[0], d[1], d[2], &u, &v);
			CHECK(u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f,
			      "uv out of range: (%f, %f)", u, v);
			nd_oct_decode(u, v, dec);
			float dp = dot3(d, dec);
			float err = fabsf(1.0f - dp);
			if (err > max_dot_err) max_dot_err = err;
			CHECK(err < 1e-5f,
			      "round-trip err=%g for dir=(%f,%f,%f) uv=(%f,%f) dec=(%f,%f,%f)",
			      err, d[0], d[1], d[2], u, v, dec[0], dec[1], dec[2]);
			count++;
		}
	}
	CHECK(count > 1000, "expected >1000 directions tested, got %d", count);

	/* Reverse round-trip: grid UV -> dir -> UV */
	for (int iy = 0; iy <= 32; iy++) {
		for (int ix = 0; ix <= 32; ix++) {
			float u = (float)ix / 32.0f;
			float v = (float)iy / 32.0f;
			float d[3], u2 = 0.0f, v2 = 0.0f;
			nd_oct_decode(u, v, d);
			CHECK(d[2] >= -1e-6f, "decoded dir z=%f < 0", d[2]);
			nd_oct_encode(d[0], d[1], d[2], &u2, &v2);
			float du = fabsf(u - u2);
			float dv = fabsf(v - v2);
			CHECK(du < 1e-5f && dv < 1e-5f,
			      "uv round-trip (%f,%f)->(%f,%f) err=(%g,%g)", u, v, u2, v2, du, dv);
		}
	}

	/* Canonical cardinal + zenith anchors */
	float u = 0, v = 0;
	nd_oct_encode(0.0f, 0.0f, 1.0f, &u, &v);
	CHECK(fabsf(u - 0.5f) < 1e-6f && fabsf(v - 0.5f) < 1e-6f,
	      "zenith should map to (0.5,0.5), got (%f,%f)", u, v);
	/* Lower-hemisphere clamping must gracefully project to horizon (z=0) */
	nd_oct_encode(1.0f, 0.0f, -0.5f, &u, &v);
	float dec_h[3];
	nd_oct_decode(u, v, dec_h);
	CHECK(fabsf(dec_h[2]) < 1e-5f && dec_h[0] > 0.999f,
	      "sub-horizon clamp expected (+1,0,0), got (%f,%f,%f)", dec_h[0], dec_h[1], dec_h[2]);

	printf("  [ok] encode/decode bijection (%d hemisphere dirs, max dot err=%.2e)\n",
	       count, max_dot_err);
}

static void
test_barycentric_weights(void)
{
	const uint32_t N = ND_IMPOSTOR_GRID_N;
	for (int iy = 0; iy <= 64; iy++) {
		for (int ix = 0; ix <= 64; ix++) {
			float u = (float)ix / 64.0f;
			float v = (float)iy / 64.0f;
			nd_oct_weights_t w;
			nd_oct_grid_weights(u, v, N, &w);
			float sum = w.w[0] + w.w[1] + w.w[2];
			CHECK(fabsf(sum - 1.0f) < 1e-6f,
			      "weight sum=%f != 1 at (%f,%f)", sum, u, v);
			float rec_u = 0.0f, rec_v = 0.0f;
			for (int k = 0; k < 3; k++) {
				CHECK(w.w[k] >= -1e-7f && w.w[k] <= 1.0f + 1e-7f,
				      "weight[%d]=%f out of [0,1]", k, w.w[k]);
				CHECK(w.cx[k] < N && w.cy[k] < N,
				      "cell (%u,%u) out of [0..%u)", w.cx[k], w.cy[k], N);
				rec_u += w.w[k] * ((float)w.cx[k] / (float)(N - 1u));
				rec_v += w.w[k] * ((float)w.cy[k] / (float)(N - 1u));
			}
			CHECK(fabsf(rec_u - u) < 1e-5f && fabsf(rec_v - v) < 1e-5f,
			      "barycentric reconstruction mismatch (%f,%f) vs (%f,%f)",
			      rec_u, rec_v, u, v);
		}
	}

	/* Exact grid points must yield weight == 1.0 on that exact cell */
	for (uint32_t cy = 0; cy < N; cy++) {
		for (uint32_t cx = 0; cx < N; cx++) {
			float u = (float)cx / (float)(N - 1u);
			float v = (float)cy / (float)(N - 1u);
			nd_oct_weights_t w;
			nd_oct_grid_weights(u, v, N, &w);
			float hit_w = 0.0f;
			for (int k = 0; k < 3; k++) {
				if (w.cx[k] == cx && w.cy[k] == cy)
					hit_w += w.w[k];
			}
			CHECK(fabsf(hit_w - 1.0f) < 1e-6f,
			      "grid node (%u,%u) weight=%f expected 1.0", cx, cy, hit_w);
		}
	}

	/* Continuity across cell diagonal fx == fy */
	for (uint32_t cell = 0; cell < N - 1u; cell++) {
		float base = ((float)cell + 0.5f) / (float)(N - 1u);
		float eps = 1e-4f;
		nd_oct_weights_t wa, wb;
		nd_oct_grid_weights(base + eps, base - eps, N, &wa);
		nd_oct_grid_weights(base - eps, base + eps, N, &wb);
		/* On the diagonal, corner 0 and corner 2 carry ~0.5 each and corner 1 carries ~0 */
		CHECK(fabsf(wa.w[0] - wb.w[0]) < 2e-3f && fabsf(wa.w[2] - wb.w[2]) < 2e-3f,
		      "diagonal discontinuity at cell %u", cell);
	}
	printf("  [ok] 3-corner barycentric grid weights (4,225 UV samples + 64 exact nodes)\n");
}

static void
test_orthonormal_basis(void)
{
	const uint32_t N = ND_IMPOSTOR_GRID_N;
	for (uint32_t cy = 0; cy < N; cy++) {
		for (uint32_t cx = 0; cx < N; cx++) {
			float u = (float)cx / (float)(N - 1u);
			float v = (float)cy / (float)(N - 1u);
			float d[3], r[3], up[3], rxu[3];
			nd_oct_decode(u, v, d);
			/* 8x8 even grid never hits exact zenith pole (0,0,1) */
			CHECK(d[2] < 0.995f, "8x8 cell (%u,%u) too close to zenith pole: dz=%f",
			      cx, cy, d[2]);
			nd_oct_basis(d, r, up);
			CHECK(fabsf(dot3(r, r) - 1.0f) < 1e-5f, "right not unit");
			CHECK(fabsf(dot3(up, up) - 1.0f) < 1e-5f, "up not unit");
			CHECK(fabsf(dot3(r, d)) < 1e-5f, "right not ortho to dir");
			CHECK(fabsf(dot3(up, d)) < 1e-5f, "up not ortho to dir");
			CHECK(fabsf(dot3(r, up)) < 1e-5f, "right not ortho to up");
			cross3(r, up, rxu);
			CHECK(fabsf(dot3(rxu, d) - 1.0f) < 1e-5f,
			      "basis not right-handed at cell (%u,%u)", cx, cy);
		}
	}
	/* Also test exact zenith pole fallback */
	float zen[3] = { 0.0f, 0.0f, 1.0f }, rz[3], uz[3], rxuz[3];
	nd_oct_basis(zen, rz, uz);
	cross3(rz, uz, rxuz);
	CHECK(fabsf(dot3(rxuz, zen) - 1.0f) < 1e-5f, "zenith fallback basis invalid");
	printf("  [ok] orthonormal right-handed view basis (all 64 cells + zenith fallback)\n");
}

static void
test_bounds_and_pivot_projection(void)
{
	/* Construct a realistic asymmetric tree cloud:
	 * root flare at z = -12 wu, trunk up to z = 220 wu, wide crown at z = 140..360 wu (r = 165 wu). */
	nd_mesh3d_vert_t verts[256];
	memset(verts, 0, sizeof(verts));
	uint32_t nv = 0;
	/* Root flare vertices */
	for (int i = 0; i < 8; i++) {
		float ang = (float)i * (6.2831853f / 8.0f);
		verts[nv].pos[0] = 28.0f * cosf(ang);
		verts[nv].pos[1] = 28.0f * sinf(ang);
		verts[nv].pos[2] = -12.0f;
		nv++;
	}
	/* Crown top apex */
	verts[nv].pos[0] = 5.0f;
	verts[nv].pos[1] = -3.0f;
	verts[nv].pos[2] = 360.0f;
	nv++;
	/* Asymmetric crown shell */
	for (int i = 0; i < 120; i++) {
		float t = (float)i / 120.0f;
		float ang = t * 6.2831853f * 7.0f;
		float h = 120.0f + 240.0f * t;
		float r = 165.0f * sinf(t * 3.14159265f) + 12.0f;
		verts[nv].pos[0] = r * cosf(ang) + 18.0f;
		verts[nv].pos[1] = r * sinf(ang) - 9.0f;
		verts[nv].pos[2] = h;
		nv++;
	}

	nd_impostor_bounds_t bounds;
	nd_impostor_compute_bounds(verts, 0u, nv, 360.0f, &bounds);
	CHECK(fabsf(bounds.base_z - (-12.0f)) < 1e-4f, "base_z=%f expected -12", bounds.base_z);
	CHECK(fabsf(bounds.mesh_h_wu - 360.0f) < 1e-4f, "mesh_h_wu=%f expected 360", bounds.mesh_h_wu);
	CHECK(bounds.bound_r >= 186.0f && bounds.bound_r < 300.0f,
	      "bound_r=%f out of expected tight range", bounds.bound_r);

	/* Verify EVERY vertex projects strictly inside [-FILL_RATIO, +FILL_RATIO] across all 64 views */
	float max_abs_xy = 0.0f;
	float max_abs_z  = 0.0f;
	const uint32_t N = ND_IMPOSTOR_GRID_N;
	for (uint32_t cy = 0; cy < N; cy++) {
		for (uint32_t cx = 0; cx < N; cx++) {
			float u = (float)cx / (float)(N - 1u);
			float v = (float)cy / (float)(N - 1u);
			float d[3];
			nd_oct_decode(u, v, d);
			for (uint32_t i = 0; i < nv; i++) {
				float ndc[3];
				nd_impostor_project_point(verts[i].pos, &bounds, d, ndc);
				float ax = fabsf(ndc[0]);
				float ay = fabsf(ndc[1]);
				float az = fabsf(ndc[2]);
				if (ax > max_abs_xy) max_abs_xy = ax;
				if (ay > max_abs_xy) max_abs_xy = ay;
				if (az > max_abs_z)  max_abs_z  = az;
				CHECK(ax <= ND_IMPOSTOR_FILL_RATIO + 1e-4f &&
				      ay <= ND_IMPOSTOR_FILL_RATIO + 1e-4f &&
				      az <= ND_IMPOSTOR_FILL_RATIO + 1e-4f,
				      "vertex %u clipped cell (%u,%u): ndc=(%f,%f,%f) > %f",
				      i, cx, cy, ndc[0], ndc[1], ndc[2], ND_IMPOSTOR_FILL_RATIO);
			}
		}
	}

	/* Verify base-pivot (0,0,0) and crown-top (0,0,mesh_h_wu) alignment between bake and runtime quad:
	 * Viewed horizontally from (0,1,0), up = (0,0,1), so vertical quad coordinate qy maps linearly
	 * to world Z = root_z + (center_z + qy * (bound_r / FILL_RATIO)) * scale. */
	float horiz_dir[3] = { 0.0f, 1.0f, 0.0f };
	float base_pt[3] = { 0.0f, 0.0f, 0.0f };
	float top_pt[3]  = { 0.0f, 0.0f, bounds.mesh_h_wu };
	float ndc_base[3], ndc_top[3];
	nd_impostor_project_point(base_pt, &bounds, horiz_dir, ndc_base);
	nd_impostor_project_point(top_pt,  &bounds, horiz_dir, ndc_top);

	float inst_h = 540.0f; /* 1.5x scaled tree */
	float scale = inst_h / bounds.mesh_h_wu;
	float r_world = (bounds.bound_r / ND_IMPOSTOR_FILL_RATIO) * scale;
	float quad_center_z = bounds.center_z * scale;
	float recon_base_z = quad_center_z + ndc_base[1] * r_world;
	float recon_top_z  = quad_center_z + ndc_top[1]  * r_world;
	CHECK(fabsf(recon_base_z - 0.0f) < 1e-3f,
	      "base pivot drift: reconstructed z=%f expected 0.0", recon_base_z);
	CHECK(fabsf(recon_top_z - inst_h) < 1e-3f,
	      "crown top drift: reconstructed z=%f expected %f", recon_top_z, inst_h);

	printf("  [ok] tight bounds & pivot alignment (max |ndc_xy|=%.4f <= %.2f, base/top drift < 1e-3 wu)\n",
	       max_abs_xy, ND_IMPOSTOR_FILL_RATIO);
}

int
main(void)
{
	printf("=== test_nd_impostor_math ===\n");
	test_struct_layouts();
	test_encode_decode_roundtrip();
	test_barycentric_weights();
	test_orthonormal_basis();
	test_bounds_and_pivot_projection();
	if (g_failures > 0) {
		fprintf(stderr, "FAILED: %d assertions failed\n", g_failures);
		return 1;
	}
	printf("ALL PASS\n");
	return 0;
}
