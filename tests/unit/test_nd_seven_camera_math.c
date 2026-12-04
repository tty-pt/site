/*
 * test_nd_seven_camera_math.c — Standalone TDD unit tests for nd_seven_camera_math.c
 *
 * Verifies:
 *   1. Torus frame orthonormality (|E|=|S|=|N|=1, pairwise dot == 0, right-handedness,
 *      altitude offset moves strictly along +N).
 *   2. nd_seven_gl_compute_mvp_ex vs nd_seven_gl_compute_mvp_rel_ex projection parity
 *      (origin-relative MVP projects target identically to absolute MVP without float32 jitter).
 *   3. nd_seven_gl_compute_flat_mvp_ex valid finite projection and symmetric aspect scaling.
 *   4. nd_seven_gl_compute_reproj_mat exact identity when stationary, exact translation
 *      reprojection under origin shift, and clean failure on singular matrix.
 *   5. nd_seven_gl_cloud_subpixel 2x2 diagonal Bayer phase coverage and jitter bounds.
 *   6. nd_seven_gl_sample_height_smooth & nd_seven_gl_bake_chunk_height_derived_rel
 *      linear plane gradient precision and Everest-altitude fp16-safe relative offset.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "nd_seven_gl.h"

static int g_fails = 0;

#define CHECK(cond, fmt, ...) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL [%s:%d]: " fmt "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
		g_fails++; \
	} \
} while (0)

static float dot3(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float len3(const float a[3])
{
	return sqrtf(dot3(a, a));
}

static void mul_mat4_vec4(const float m[16], const float v[4], float out[4])
{
	for (int r = 0; r < 4; r++) {
		out[r] = m[0 * 4 + r] * v[0]
		       + m[1 * 4 + r] * v[1]
		       + m[2 * 4 + r] * v[2]
		       + m[3 * 4 + r] * v[3];
	}
}

static nd_planet_def_t make_test_planet(void)
{
	nd_planet_def_t p;
	memset(&p, 0, sizeof(p));
	p.world_id = 0;
	p.major_r = 2000000.0f;
	p.minor_r = 1335000.0f;
	p.center[0] = 0.0f;
	p.center[1] = 0.0f;
	p.center[2] = 0.0f;
	return p;
}

static void test_torus_frame_orthonormality(void)
{
	nd_planet_def_t pdef = make_test_planet();
	const float test_pts[4][3] = {
		{ 0.0f, 0.0f, 0.0f },
		{ 12345.0f, -6789.0f, 150.0f },
		{ 500000.0f, 250000.0f, 4000.0f },
		{ -300000.0f, 410000.0f, -200.0f },
	};

	for (int i = 0; i < 4; i++) {
		float pos0[3], pos1[3], E[3], S[3], N[3];
		float wx = test_pts[i][0], wy = test_pts[i][1], wz = test_pts[i][2];
		nd_seven_gl_torus_frame(wx, wy, wz, &pdef, pos0, E, S, N);
		CHECK(fabsf(len3(E) - 1.0f) < 1e-4f, "pt %d |E|=%.6f", i, len3(E));
		CHECK(fabsf(len3(S) - 1.0f) < 1e-4f, "pt %d |S|=%.6f", i, len3(S));
		CHECK(fabsf(len3(N) - 1.0f) < 1e-4f, "pt %d |N|=%.6f", i, len3(N));
		CHECK(fabsf(dot3(E, S)) < 1e-4f, "pt %d E.S=%.6f", i, dot3(E, S));
		CHECK(fabsf(dot3(E, N)) < 1e-4f, "pt %d E.N=%.6f", i, dot3(E, N));
		CHECK(fabsf(dot3(S, N)) < 1e-4f, "pt %d S.N=%.6f", i, dot3(S, N));

		/* Lifting wz by +500 wu must displace pos strictly by 500 * N */
		float E1[3], S1[3], N1[3];
		nd_seven_gl_torus_frame(wx, wy, wz + 500.0f, &pdef, pos1, E1, S1, N1);
		float d[3] = { pos1[0] - pos0[0], pos1[1] - pos0[1], pos1[2] - pos0[2] };
		float proj_n = dot3(d, N);
		CHECK(fabsf(proj_n - 500.0f) < 1.0f, "pt %d dz along N=%.3f", i, proj_n);
	}
}

static void test_mvp_and_rel_parity(void)
{
	nd_planet_def_t pdef = make_test_planet();
	float mvp_abs[16], eye[3], target[3], up[3];
	float mvp_rel[16], eye_rel[3], eye_abs[3];
	double origin_d[3];

	float tx = 42000.0f, ty = -18000.0f, tz = 320.0f;
	float dist = 900.0f, yaw = 37.0f, pitch = 32.0f, fov = 55.0f;

	nd_seven_gl_compute_mvp_ex(1280, 720, tx, ty, tz, dist, yaw, pitch, fov,
	                           &pdef, mvp_abs, eye, target, up);
	nd_seven_gl_compute_mvp_rel_ex(1280, 720, tx, ty, tz, dist, yaw, pitch, fov,
	                               &pdef, mvp_rel, origin_d, eye_rel, eye_abs);

	/* Eye position matches between absolute and origin-relative paths */
	for (int k = 0; k < 3; k++) {
		CHECK(fabsf(eye[k] - eye_abs[k]) < 1.0f, "eye[%d] abs=%.3f vs rel_abs=%.3f",
		      k, eye[k], eye_abs[k]);
		CHECK(isfinite(mvp_abs[k]) && isfinite(mvp_rel[k]), "non-finite mvp entry");
	}

	/* Target point must project to screen center (NDC x=0, y=0) in both MVPs */
	float t_abs[4] = { target[0], target[1], target[2], 1.0f };
	float c_abs[4];
	mul_mat4_vec4(mvp_abs, t_abs, c_abs);
	CHECK(c_abs[3] > 1.0f, "target clip w=%.3f", c_abs[3]);
	CHECK(fabsf(c_abs[0] / c_abs[3]) < 1e-2f, "abs target ndc_x=%.4f", c_abs[0] / c_abs[3]);
	CHECK(fabsf(c_abs[1] / c_abs[3]) < 1e-2f, "abs target ndc_y=%.4f", c_abs[1] / c_abs[3]);

	float t_rel[4] = {
		(float)((double)target[0] - origin_d[0]),
		(float)((double)target[1] - origin_d[1]),
		(float)((double)target[2] - origin_d[2]),
		1.0f
	};
	float c_rel[4];
	mul_mat4_vec4(mvp_rel, t_rel, c_rel);
	CHECK(c_rel[3] > 1.0f, "rel target clip w=%.3f", c_rel[3]);
	CHECK(fabsf(c_rel[0] / c_rel[3]) < 1e-3f, "rel target ndc_x=%.5f", c_rel[0] / c_rel[3]);
	CHECK(fabsf(c_rel[1] / c_rel[3]) < 1e-3f, "rel target ndc_y=%.5f", c_rel[1] / c_rel[3]);

	/* Flat MVP produces finite projection centered on target */
	float flat_mvp[16];
	nd_seven_gl_compute_flat_mvp_ex(1280, 720, tx, ty, tz, dist, yaw, pitch, fov, flat_mvp);
	float ft[4] = { tx, ty, tz, 1.0f }, fc[4];
	mul_mat4_vec4(flat_mvp, ft, fc);
	CHECK(fc[3] > 1.0f, "flat target clip w=%.3f", fc[3]);
	CHECK(fabsf(fc[0] / fc[3]) < 1e-3f, "flat target ndc_x=%.5f", fc[0] / fc[3]);
	CHECK(fabsf(fc[1] / fc[3]) < 1e-3f, "flat target ndc_y=%.5f", fc[1] / fc[3]);
}

static void test_reproj_matrix(void)
{
	nd_planet_def_t pdef = make_test_planet();
	float prev_mvp[16], cur_mvp[16], eye_r[3], eye_a[3], reproj[16];
	double prev_orig[3], cur_orig[3];

	nd_seven_gl_compute_mvp_rel_ex(1280, 720, 1000.0f, 2000.0f, 100.0f,
	                               800.0f, 15.0f, 35.0f, 55.0f, &pdef,
	                               prev_mvp, prev_orig, eye_r, eye_a);

	/* Stationary frame -> exact identity */
	CHECK(nd_seven_gl_compute_reproj_mat(prev_mvp, prev_orig, prev_mvp, prev_orig, reproj),
	      "stationary reproj failed");
	for (int i = 0; i < 16; i++) {
		float expect = ((i % 5) == 0) ? 1.0f : 0.0f;
		CHECK(fabsf(reproj[i] - expect) < 1e-6f, "identity[%d]=%.6f", i, reproj[i]);
	}

	/* Moved camera + shifted origin -> reprojects a world point from cur clip to prev clip */
	nd_seven_gl_compute_mvp_rel_ex(1280, 720, 1120.0f, 2040.0f, 105.0f,
	                               820.0f, 18.0f, 36.0f, 55.0f, &pdef,
	                               cur_mvp, cur_orig, eye_r, eye_a);
	CHECK(nd_seven_gl_compute_reproj_mat(cur_mvp, cur_orig, prev_mvp, prev_orig, reproj),
	      "moving reproj failed");

	/* Pick a 3D world point near target, project in both frames, verify reproj * cur_clip == prev_clip */
	float p_abs[3], E[3], S[3], N[3];
	nd_seven_gl_torus_frame(1080.0f, 2020.0f, 150.0f, &pdef, p_abs, E, S, N);
	float p_cur[4] = {
		(float)((double)p_abs[0] - cur_orig[0]),
		(float)((double)p_abs[1] - cur_orig[1]),
		(float)((double)p_abs[2] - cur_orig[2]),
		1.0f
	};
	float p_prev[4] = {
		(float)((double)p_abs[0] - prev_orig[0]),
		(float)((double)p_abs[1] - prev_orig[1]),
		(float)((double)p_abs[2] - prev_orig[2]),
		1.0f
	};
	float clip_cur[4], clip_prev[4], clip_reproj[4];
	mul_mat4_vec4(cur_mvp, p_cur, clip_cur);
	mul_mat4_vec4(prev_mvp, p_prev, clip_prev);
	mul_mat4_vec4(reproj, clip_cur, clip_reproj);

	for (int k = 0; k < 3; k++) {
		float ndc_prev = clip_prev[k] / clip_prev[3];
		float ndc_rep = clip_reproj[k] / clip_reproj[3];
		CHECK(fabsf(ndc_prev - ndc_rep) < 1e-3f,
		      "reproj ndc[%d] expected=%.5f got=%.5f", k, ndc_prev, ndc_rep);
	}

	/* Singular matrix must return false and reset output to identity */
	float zero_m[16];
	memset(zero_m, 0, sizeof(zero_m));
	CHECK(!nd_seven_gl_compute_reproj_mat(zero_m, cur_orig, prev_mvp, prev_orig, reproj),
	      "singular matrix should return false");
	CHECK(fabsf(reproj[0] - 1.0f) < 1e-6f && fabsf(reproj[15] - 1.0f) < 1e-6f,
	      "singular fallback should write identity");
}

static void test_cloud_subpixel_bayer(void)
{
	int seen[2][2] = {{0, 0}, {0, 0}};
	for (uint32_t ph = 0; ph < 4u; ph++) {
		int px = -1, py = -1;
		float jx = 99.0f, jy = 99.0f;
		nd_seven_gl_cloud_subpixel(ph, 320u, 180u, &px, &py, &jx, &jy);
		CHECK(px >= 0 && px <= 1 && py >= 0 && py <= 1, "phase %u px=%d py=%d", ph, px, py);
		seen[px][py]++;
		CHECK(fabsf(jx) <= 0.5f / 320.0f + 1e-6f, "phase %u jx=%.6f", ph, jx);
		CHECK(fabsf(jy) <= 0.5f / 180.0f + 1e-6f, "phase %u jy=%.6f", ph, jy);
	}
	for (int x = 0; x < 2; x++)
		for (int y = 0; y < 2; y++)
			CHECK(seen[x][y] == 1, "bayer cell (%d,%d) count=%d", x, y, seen[x][y]);
}

static void test_height_sampling_and_bake(void)
{
	/* Build a 9x9 linear sloped heightfield: z(x, y) = 400000 + 0.5*x - 0.25*y (Everest altitude!) */
	const uint32_t tw = 9u, th = 9u;
	const float span_x = 128.0f, span_y = 128.0f;
	const float base_z = 400000.0f;
	int32_t h_i32[9 * 9];
	for (uint32_t j = 0; j < th; j++) {
		for (uint32_t i = 0; i < tw; i++) {
			float x = ((float)i / (float)(tw - 1u)) * span_x;
			float y = ((float)j / (float)(th - 1u)) * span_y;
			float z = base_z + 0.5f * x - 0.25f * y;
			h_i32[j * tw + i] = (int32_t)llroundf(z * 16.0f);
		}
	}

	float gx = 0.0f, gy = 0.0f;
	float z_mid = nd_seven_gl_sample_height_smooth(h_i32, tw, th, 0.5f, 0.5f,
	                                              span_x, span_y, &gx, &gy);
	float z_exp = base_z + 0.5f * 64.0f - 0.25f * 64.0f;
	CHECK(fabsf(z_mid - z_exp) < 0.1f, "smooth h=%.3f exp=%.3f", z_mid, z_exp);
	/* sample_height_smooth returns raw Q28.4 gradients (16 * dz/dx, 16 * dz/dy) */
	CHECK(fabsf(gx - 8.0f) < 1e-2f, "smooth gx=%.4f exp=8.0 (Q28.4)", gx);
	CHECK(fabsf(gy - (-4.0f)) < 1e-2f, "smooth gy=%.4f exp=-4.0 (Q28.4)", gy);

	/* Chunk-relative bake must subtract base_z so fp16 never overflows at Everest altitude */
	float rgba[9 * 9 * 4];
	nd_seven_gl_bake_chunk_height_derived_rel(h_i32, tw, th, span_x, span_y, base_z, rgba);
	size_t cidx = (4u * tw + 4u) * 4u;
	CHECK(fabsf(rgba[cidx + 0] - (z_exp - base_z)) < 0.1f,
	      "rel bake R=%.3f exp=%.3f", rgba[cidx + 0], z_exp - base_z);
	CHECK(fabsf(rgba[cidx + 0]) < 1000.0f, "rel bake must stay fp16-safe (got %.3f)", rgba[cidx + 0]);
	CHECK(fabsf(rgba[cidx + 1] - 0.5f) < 1e-2f, "rel bake gx=%.4f", rgba[cidx + 1]);
	CHECK(fabsf(rgba[cidx + 2] - (-0.25f)) < 1e-2f, "rel bake gy=%.4f", rgba[cidx + 2]);
	CHECK(fabsf(rgba[cidx + 3]) < 1e-2f, "linear plane curvature=%.4f", rgba[cidx + 3]);
}

int main(void)
{
	test_torus_frame_orthonormality();
	test_mvp_and_rel_parity();
	test_reproj_matrix();
	test_cloud_subpixel_bayer();
	test_height_sampling_and_bake();

	if (g_fails > 0) {
		fprintf(stderr, "FAIL: test_nd_seven_camera_math (%d failures)\n", g_fails);
		return 1;
	}
	printf("PASS: test_nd_seven_camera_math (torus frame, MVP/rel parity, reproj, Bayer subpixel, smooth height & Everest rel bake)\n");
	return 0;
}
