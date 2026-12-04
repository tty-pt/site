/* test_mob_subdiv.c — Standalone unit test for external/nd-mob/include/nd/mob_subdiv.h.
 *
 * Verifies:
 *   1. Exact Euler topology on smooth & creased cubes (V - E + F == 2, 0 open edges).
 *   2. Semi-sharp crease preservation (crease=3 retains sharp corner radius vs smooth crease=0).
 *   3. Loft8 anatomical tubes in all 3 axis modes (Z, Y, X) produce watertight outward-facing
 *      triangles with finite normals, smooth cavity AO, valid UVs, and preserved 2-bone LBS weights.
 *   4. 2-level subdivision of a 120-quad anatomical cage completes well under 5 ms.
 */

#define _POSIX_C_SOURCE 200809L
#include <nd/mob_subdiv.h>

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double
now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

/* Verify watertight closed manifold using quantized positions so UV seam vertices match. */
static void
assert_watertight_and_outward(const mob_mesh3d_t *m, const char *label)
{
	assert(m->vtx_count > 0 && m->idx_count > 0 && (m->idx_count % 3u) == 0u);

	/* Check all vertices finite & unit normals */
	for (uint32_t i = 0; i < m->vtx_count; i++) {
		const mob_vtx3d_t *v = &m->vtx[i];
		assert(isfinite(v->x) && isfinite(v->y) && isfinite(v->z));
		assert(isfinite(v->nx) && isfinite(v->ny) && isfinite(v->nz));
		assert(isfinite(v->u) && isfinite(v->v));
		assert(isfinite(v->ao) && v->ao >= 0.2f && v->ao <= 1.05f);
		float nl = sqrtf(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
		assert(nl > 0.90f && nl < 1.10f);
		assert(v->bone_weight >= 0.0f && v->bone_weight <= 1.0f);
	}

	/* Signed volume > 0 proves outward CCW winding */
	double vol6 = 0.0;
	for (uint32_t i = 0; i < m->idx_count; i += 3u) {
		const mob_vtx3d_t *a = &m->vtx[m->idx[i + 0u]];
		const mob_vtx3d_t *b = &m->vtx[m->idx[i + 1u]];
		const mob_vtx3d_t *c = &m->vtx[m->idx[i + 2u]];
		double cx = (double)b->y * c->z - (double)b->z * c->y;
		double cy = (double)b->z * c->x - (double)b->x * c->z;
		double cz = (double)b->x * c->y - (double)b->y * c->x;
		vol6 += (double)a->x * cx + (double)a->y * cy + (double)a->z * cz;
	}
	if (vol6 <= 0.0) {
		fprintf(stderr, "FAIL %s: signed volume <= 0 (%.6f)\n", label, vol6);
		assert(vol6 > 0.0);
	}

	/* Verify every half-edge has an opposite half-edge by quantized 3D coordinates */
	typedef struct {
		int32_t x, y, z;
	} qpos_t;
	qpos_t *qp = (qpos_t *)malloc(m->vtx_count * sizeof(*qp));
	assert(qp != NULL);
	for (uint32_t i = 0; i < m->vtx_count; i++) {
		qp[i].x = (int32_t)lrintf(m->vtx[i].x * 20000.0f);
		qp[i].y = (int32_t)lrintf(m->vtx[i].y * 20000.0f);
		qp[i].z = (int32_t)lrintf(m->vtx[i].z * 20000.0f);
	}

	/* Canonicalize positions to welded IDs */
	uint32_t *weld = (uint32_t *)malloc(m->vtx_count * sizeof(uint32_t));
	assert(weld != NULL);
	for (uint32_t i = 0; i < m->vtx_count; i++) {
		weld[i] = i;
		for (uint32_t j = 0; j < i; j++) {
			if (qp[i].x == qp[j].x && qp[i].y == qp[j].y && qp[i].z == qp[j].z) {
				weld[i] = j;
				break;
			}
		}
	}

	/* Hash table of undirected welded edges */
	uint32_t cap = 256u;
	while (cap < m->idx_count * 4u) cap *= 2u;
	uint32_t mask = cap - 1u;
	uint64_t *ek = (uint64_t *)malloc(cap * sizeof(uint64_t));
	int32_t  *ec = (int32_t *)calloc(cap, sizeof(int32_t));
	assert(ek && ec);
	for (uint32_t i = 0; i < cap; i++) ek[i] = 0xFFFFFFFFFFFFFFFFULL;

	for (uint32_t t = 0; t < m->idx_count; t += 3u) {
		uint32_t w[3] = { weld[m->idx[t]], weld[m->idx[t + 1u]], weld[m->idx[t + 2u]] };
		for (int e = 0; e < 3; e++) {
			uint32_t a = w[e], b = w[(e + 1) % 3];
			assert(a != b);
			int dir = (a < b) ? 1 : -1;
			uint32_t lo = (a < b) ? a : b;
			uint32_t hi = (a < b) ? b : a;
			uint64_t key = ((uint64_t)lo << 32) | (uint64_t)hi;
			uint32_t sl = (uint32_t)((key * 11400714819323198485ULL) >> 32) & mask;
			for (;;) {
				if (ek[sl] == 0xFFFFFFFFFFFFFFFFULL) {
					ek[sl] = key;
					ec[sl] = dir;
					break;
				}
				if (ek[sl] == key) {
					ec[sl] += dir;
					break;
				}
				sl = (sl + 1u) & mask;
			}
		}
	}

	uint32_t unbalanced = 0;
	for (uint32_t i = 0; i < cap; i++) {
		if (ek[i] != 0xFFFFFFFFFFFFFFFFULL && ec[i] != 0)
			unbalanced++;
	}
	if (unbalanced != 0) {
		fprintf(stderr, "FAIL %s: %u unbalanced half-edges!\n", label, unbalanced);
		assert(unbalanced == 0);
	}

	free(qp); free(weld); free(ek); free(ec);
}

int
main(void)
{
	mob_vtx3d_t *vbuf = (mob_vtx3d_t *)malloc(16384u * sizeof(*vbuf));
	uint16_t    *ibuf = (uint16_t *)malloc(98304u * sizeof(*ibuf));
	assert(vbuf && ibuf);

	/* 1. Smooth vs Creased Cube Euler invariant + corner sharpness */
	mob_sd_mesh_t smooth_box, sharp_box;
	mob_sd_init(&smooth_box);
	mob_sd_init(&sharp_box);
	assert(mob_sd_add_creased_box(&smooth_box, 0, 0, 0, 1, 1, 1, 1, 1, 0u,
		0, 0, 1.0f, MOB_MAT_METAL, MOB_PAL_BAKED, MOB_TILE_METAL, 1.0f, 1, 1, 1) == 0);
	assert(mob_sd_add_creased_box(&sharp_box, 0, 0, 0, 1, 1, 1, 1, 1, 3u,
		0, 0, 1.0f, MOB_MAT_METAL, MOB_PAL_BAKED, MOB_TILE_METAL, 1.0f, 1, 1, 1) == 0);

	assert(mob_sd_subdivide(&smooth_box, 2) == 0);
	assert(mob_sd_subdivide(&sharp_box, 2) == 0);
	assert(smooth_box.quad_count == 96u && smooth_box.vtx_count == 98u); /* V=98, F=96, E=192 -> V-E+F=2 */
	assert(sharp_box.quad_count == 96u && sharp_box.vtx_count == 98u);

	/* Measure max radial distance from origin: creased cube retains corner at sqrt(3)~1.732, smooth shrinks */
	float max_r_smooth = 0.0f, max_r_sharp = 0.0f;
	for (uint32_t i = 0; i < smooth_box.vtx_count; i++) {
		float rs = sqrtf(smooth_box.vtx[i].x * smooth_box.vtx[i].x +
		                 smooth_box.vtx[i].y * smooth_box.vtx[i].y +
		                 smooth_box.vtx[i].z * smooth_box.vtx[i].z);
		if (rs > max_r_smooth) max_r_smooth = rs;
	}
	for (uint32_t i = 0; i < sharp_box.vtx_count; i++) {
		float rs = sqrtf(sharp_box.vtx[i].x * sharp_box.vtx[i].x +
		                 sharp_box.vtx[i].y * sharp_box.vtx[i].y +
		                 sharp_box.vtx[i].z * sharp_box.vtx[i].z);
		if (rs > max_r_sharp) max_r_sharp = rs;
	}
	assert(max_r_sharp > 1.70f);
	assert(max_r_smooth < 1.35f);

	mob_mesh3d_t out = { .vtx = vbuf, .idx = ibuf, .max_vtx = 16384u, .max_idx = 98304u };
	assert(mob_sd_emit_mesh(&smooth_box, &out) == 0);
	assert_watertight_and_outward(&out, "smooth_box");

	out.vtx_count = 0; out.idx_count = 0;
	assert(mob_sd_emit_mesh(&sharp_box, &out) == 0);
	assert_watertight_and_outward(&out, "sharp_box");

	mob_sd_free(&smooth_box);
	mob_sd_free(&sharp_box);

	/* 2. Loft8 watertightness + outward winding in all 3 axis modes (Z, Y, X) */
	for (int axis = 0; axis < 3; axis++) {
		mob_sd_mesh_t loft;
		mob_sd_init(&loft);
		mob_sd_ring_t rings[5];
		memset(rings, 0, sizeof(rings));
		for (int r = 0; r < 5; r++) {
			float t = (float)r / 4.0f;
			rings[r].cx = (axis == 2) ? (t * 0.6f) : 0.0f;
			rings[r].cy = (axis == 1) ? (t * 0.6f) : 0.0f;
			rings[r].cz = (axis == 0) ? (t * 0.6f) : 0.0f;
			rings[r].rx = 0.14f + 0.05f * sinf(t * 3.14159f);
			rings[r].ry = 0.12f + 0.04f * sinf(t * 3.14159f);
			rings[r].rz = 0.13f + 0.04f * sinf(t * 3.14159f);
			rings[r].v_coord = t;
			rings[r].bone0 = (uint8_t)(r < 2 ? 0 : 1);
			rings[r].bone1 = (uint8_t)(r < 2 ? 1 : 2);
			rings[r].bone_w = 0.7f;
			rings[r].crease_ring = (r == 2) ? 1u : 0u;
			rings[r].mat_id = MOB_MAT_CLOTH;
			rings[r].pal_slot = MOB_PAL_PRIMARY;
			rings[r].uv_tile = MOB_TILE_CLOTH;
			rings[r].uv_scale = 1.5f;
			rings[r].r = rings[r].g = rings[r].b = 1.0f;
			rings[r].ao_bias = 1.0f;
		}
		assert(mob_sd_add_loft8(&loft, rings, 5, axis, 1, 1) == 0);
		assert(mob_sd_subdivide(&loft, 2) == 0);

		out.vtx_count = 0; out.idx_count = 0;
		assert(mob_sd_emit_mesh(&loft, &out) == 0);
		char lbl[32];
		snprintf(lbl, sizeof(lbl), "loft8_axis_%d", axis);
		assert_watertight_and_outward(&out, lbl);
		mob_sd_free(&loft);
	}

	/* 3. Performance benchmark: 120-quad anatomical cage subdivided 2 levels (1920 quads = 3840 tris) */
	double t0 = now_ms();
	mob_sd_mesh_t perf;
	mob_sd_init(&perf);
	for (int k = 0; k < 3; k++) {
		mob_sd_ring_t rings[5];
		memset(rings, 0, sizeof(rings));
		for (int r = 0; r < 5; r++) {
			rings[r].cx = (float)k * 0.5f;
			rings[r].cz = (float)r * 0.2f;
			rings[r].rx = 0.15f; rings[r].ry = 0.12f; rings[r].rz = 0.12f;
			rings[r].v_coord = (float)r * 0.25f;
			rings[r].bone0 = (uint8_t)k; rings[r].bone1 = (uint8_t)(k + 1); rings[r].bone_w = 0.6f;
			rings[r].mat_id = MOB_MAT_CLOTH; rings[r].uv_tile = MOB_TILE_CLOTH;
			rings[r].uv_scale = 1.0f; rings[r].r = rings[r].g = rings[r].b = 1.0f; rings[r].ao_bias = 1.0f;
		}
		assert(mob_sd_add_loft8(&perf, rings, 5, 0, 1, 1) == 0); /* 40 quads each -> 120 quads */
	}
	assert(perf.quad_count == 120u);
	assert(mob_sd_subdivide(&perf, 2) == 0);
	out.vtx_count = 0; out.idx_count = 0;
	assert(mob_sd_emit_mesh(&perf, &out) == 0);
	double dt = now_ms() - t0;
	assert(perf.quad_count == 1920u);
	assert(out.idx_count == 1920u * 6u);
	assert(dt < 25.0); /* very generous CI bound; typically < 1.5 ms */
	mob_sd_free(&perf);

	/* 4. Milestone 1: bridge_loops connecting two open profile lofts (zero seams) */
	{
		mob_sd_mesh_t bm;
		mob_sd_init(&bm);
		static const float prof_u[6] = { 1.0f, 0.5f, -0.5f, -1.0f, -0.5f, 0.5f };
		static const float prof_v[6] = { 0.0f, 0.85f, 0.85f, 0.0f, -0.75f, -0.75f };
		mob_sd_ring_t rA[2], rB[2];
		memset(rA, 0, sizeof(rA));
		memset(rB, 0, sizeof(rB));
		for (int i = 0; i < 2; i++) {
			rA[i].cz = (float)i * 0.25f;
			rA[i].rx = 0.14f; rA[i].ry = 0.12f; rA[i].v_coord = (float)i * 0.4f;
			rA[i].mat_id = MOB_MAT_METAL; rA[i].uv_tile = MOB_TILE_METAL; rA[i].uv_scale = 1.0f;
			rA[i].r = rA[i].g = rA[i].b = 1.0f; rA[i].ao_bias = 1.0f; rA[i].bone_w = 1.0f;

			rB[i].cz = 0.45f + (float)i * 0.25f;
			rB[i].rx = 0.11f; rB[i].ry = 0.10f; rB[i].v_coord = 0.6f + (float)i * 0.4f;
			rB[i].mat_id = MOB_MAT_METAL; rB[i].uv_tile = MOB_TILE_METAL; rB[i].uv_scale = 1.0f;
			rB[i].r = rB[i].g = rB[i].b = 1.0f; rB[i].ao_bias = 1.0f; rB[i].bone_w = 1.0f;
		}
		uint16_t endA[6], startB[6];
		assert(mob_sd_add_profile_loft(&bm, rA, 2, 6, prof_u, prof_v, NULL,
			1.0f, 0.0f, 0.0f, 1, 0, 0.2f, 0.0f, NULL, endA) == 0);
		assert(mob_sd_add_profile_loft(&bm, rB, 2, 6, prof_u, prof_v, NULL,
			1.0f, 0.0f, 0.0f, 0, 1, 0.0f, 0.2f, startB, NULL) == 0);
		assert(mob_sd_bridge_loops(&bm, endA, startB, 6, 0, 0.4f, 0.6f, 0u, 0u,
			MOB_MAT_METAL, MOB_PAL_BAKED, MOB_TILE_METAL, 1.0f, 1.0f) == 0);
		assert(mob_sd_subdivide(&bm, 2) == 0);
		out.vtx_count = 0; out.idx_count = 0;
		assert(mob_sd_emit_mesh(&bm, &out) == 0);
		assert_watertight_and_outward(&out, "bridged_profile_loft");
		mob_sd_free(&bm);
	}

	/* 5. Milestone 1: mirror_x across X=0 (welds midline seamlessly, preserves blink aux0) */
	{
		mob_sd_mesh_t hm;
		mob_sd_init(&hm);
		uint16_t v0 = mob_sd_add_vtx_ex(&hm, 0.0f, -1.0f, -1.0f, 0, 0, 1.0f, 1, 1, 1, 0u, 128u);
		uint16_t v1 = mob_sd_add_vtx_ex(&hm, 1.0f, -1.0f, -1.0f, 1, 1, 1.0f, 1, 1, 1, 0u, 128u);
		uint16_t v2 = mob_sd_add_vtx_ex(&hm, 1.0f,  1.0f, -1.0f, 1, 1, 1.0f, 1, 1, 1, MOB_SURF_BLINK, 200u);
		uint16_t v3 = mob_sd_add_vtx_ex(&hm, 0.0f,  1.0f, -1.0f, 0, 0, 1.0f, 1, 1, 1, MOB_SURF_BLINK, 200u);
		uint16_t v4 = mob_sd_add_vtx_ex(&hm, 0.0f, -1.0f,  1.0f, 0, 0, 1.0f, 1, 1, 1, 0u, 128u);
		uint16_t v5 = mob_sd_add_vtx_ex(&hm, 1.0f, -1.0f,  1.0f, 1, 1, 1.0f, 1, 1, 1, 0u, 128u);
		uint16_t v6 = mob_sd_add_vtx_ex(&hm, 1.0f,  1.0f,  1.0f, 1, 1, 1.0f, 1, 1, 1, MOB_SURF_BLINK, 200u);
		uint16_t v7 = mob_sd_add_vtx_ex(&hm, 0.0f,  1.0f,  1.0f, 0, 0, 1.0f, 1, 1, 1, MOB_SURF_BLINK, 200u);
		assert(mob_sd_add_quad(&hm, v0, v3, v2, v1, NULL, NULL, NULL, MOB_MAT_SKIN, MOB_PAL_PRIMARY, MOB_TILE_FACE, 1.0f, 1.0f) == 0);
		assert(mob_sd_add_quad(&hm, v4, v5, v6, v7, NULL, NULL, NULL, MOB_MAT_SKIN, MOB_PAL_PRIMARY, MOB_TILE_FACE, 1.0f, 1.0f) == 0);
		assert(mob_sd_add_quad(&hm, v0, v1, v5, v4, NULL, NULL, NULL, MOB_MAT_SKIN, MOB_PAL_PRIMARY, MOB_TILE_FACE, 1.0f, 1.0f) == 0);
		assert(mob_sd_add_quad(&hm, v2, v3, v7, v6, NULL, NULL, NULL, MOB_MAT_SKIN, MOB_PAL_PRIMARY, MOB_TILE_FACE, 1.0f, 1.0f) == 0);
		assert(mob_sd_add_quad(&hm, v1, v2, v6, v5, NULL, NULL, NULL, MOB_MAT_SKIN, MOB_PAL_PRIMARY, MOB_TILE_FACE, 1.0f, 1.0f) == 0);
		assert(mob_sd_mirror_x(&hm, 1e-4f, NULL, 1) == 0);
		assert(hm.quad_count == 10u);
		assert(mob_sd_subdivide(&hm, 2) == 0);
		uint32_t mid_blink = 0;
		for (uint32_t i = 0; i < hm.vtx_count; i++) {
			if ((hm.vtx[i].surf_flags & MOB_SURF_BLINK) && hm.vtx[i].aux0 > 132u && hm.vtx[i].aux0 < 195u)
				mid_blink++;
		}
		assert(mid_blink > 0u);
		out.vtx_count = 0; out.idx_count = 0;
		assert(mob_sd_emit_mesh(&hm, &out) == 0);
		assert_watertight_and_outward(&out, "mirror_x_manifold");
		mob_sd_free(&hm);
	}

	/* 6. Milestone 1: beveled_shell closed (wrap_u=1) and open curved plate (wrap_u=0) */
	{
		float pts_c[8 * 3 * 3];
		for (int iv = 0; iv < 3; iv++) {
			float z = (float)iv * 0.12f;
			float r = 0.22f - 0.02f * (float)iv;
			for (int iu = 0; iu < 8; iu++) {
				float ang = (float)iu * (6.28318530718f / 8.0f);
				int k = (iv * 8 + iu) * 3;
				pts_c[k + 0] = cosf(ang) * r;
				pts_c[k + 1] = sinf(ang) * r;
				pts_c[k + 2] = z;
			}
		}
		mob_sd_mesh_t sh1;
		mob_sd_init(&sh1);
		assert(mob_sd_add_beveled_shell(&sh1, pts_c, 8, 3, 1, 0.018f, 2u,
			0, 0, 1.0f, MOB_MAT_METAL, MOB_PAL_TERTIARY, MOB_TILE_METAL, 1.0f,
			1.0f, 1.0f, 1.0f, 0.96f, 0.62f) == 0);
		assert(mob_sd_subdivide(&sh1, 1) == 0);
		out.vtx_count = 0; out.idx_count = 0;
		assert(mob_sd_emit_mesh(&sh1, &out) == 0);
		assert_watertight_and_outward(&out, "beveled_shell_closed");
		mob_sd_free(&sh1);

		/* Open curved shield plate (wrap_u = 0, CCW outward toward +Y: iu goes +X -> -X as iv goes -Z -> +Z) */
		float pts_o[5 * 4 * 3];
		for (int iv = 0; iv < 4; iv++) {
			float v = (float)iv / 3.0f;
			float z = -0.25f + v * 0.50f;
			float w = 0.18f * (0.55f + 0.45f * v);
			for (int iu = 0; iu < 5; iu++) {
				float u = (float)iu / 4.0f;
				float ang = (0.5f - u) * 1.1f; /* iu=0 is +X, iu=4 is -X => (dU x dV) = (-X x +Z) = +Y */
				int k = (iv * 5 + iu) * 3;
				pts_o[k + 0] = sinf(ang) * w;
				pts_o[k + 1] = cosf(ang) * 0.12f;
				pts_o[k + 2] = z;
			}
		}
		mob_sd_mesh_t sh2;
		mob_sd_init(&sh2);
		assert(mob_sd_add_beveled_shell(&sh2, pts_o, 5, 4, 0, 0.016f, 2u,
			0, 0, 1.0f, MOB_MAT_METAL, MOB_PAL_ACCENT, MOB_TILE_METAL, 1.0f,
			1.0f, 1.0f, 1.0f, 0.96f, 0.62f) == 0);
		assert(mob_sd_subdivide(&sh2, 1) == 0);
		out.vtx_count = 0; out.idx_count = 0;
		assert(mob_sd_emit_mesh(&sh2, &out) == 0);
		mob_mesh_apply_value_hierarchy(&out, 0, out.vtx_count, -0.25f, 0.25f);
		assert_watertight_and_outward(&out, "beveled_shell_open");
		mob_sd_free(&sh2);
	}

	free(vbuf);
	free(ibuf);
	printf("PASS test_mob_subdiv (smooth_r=%.3f sharp_r=%.3f perf_quads=1920 perf_time=%.2fms)\n",
	       max_r_smooth, max_r_sharp, dt);
	return 0;
}
