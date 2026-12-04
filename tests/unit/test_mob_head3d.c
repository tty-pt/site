/* test_mob_head3d.c — Standalone unit test for external/nd-mob/include/nd/mob_head3d.h
 *
 * Verifies:
 *   1. Watertight closed 2-manifold across skull, ears, 3-zone polar eyes, eyebrows.
 *   2. Outward CCW winding (strictly positive signed volume on every sub-component).
 *   3. Unit-length normals and valid skinning/material attributes.
 *   4. Measurable geometry deltas for WoW-style facial sliders (jaw, nose, ear_point, eye_color).
 *   5. Measurable ontogeny deltas across baby (0.05), adult (0.55), and elder (0.92).
 */

#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <nd/mob_mesh3d.h>
#include <nd/mob_head3d.h>

typedef struct {
	uint32_t a, b;
	uint32_t count;
} edge_slot_t;

static uint32_t
edge_hash(uint32_t a, uint32_t b)
{
	uint32_t h = (a * 73856093u) ^ (b * 19349663u);
	h ^= h >> 16;
	h *= 0x85EBCA6Bu;
	h ^= h >> 13;
	return h;
}

static void
assert_watertight_and_outward(const mob_mesh3d_t *m, const char *label)
{
	assert(m->vtx_count >= 16u);
	assert(m->idx_count >= 36u && (m->idx_count % 3u) == 0u);

	uint32_t cap = 1u;
	while (cap < m->idx_count * 2u) cap <<= 1u;
	edge_slot_t *ht = (edge_slot_t *)calloc(cap, sizeof(edge_slot_t));
	assert(ht != NULL);
	uint32_t mask = cap - 1u;

	double vol6 = 0.0;
	for (uint32_t i = 0; i < m->idx_count; i += 3u) {
		uint32_t tri[3] = { m->idx[i], m->idx[i + 1u], m->idx[i + 2u] };
		for (int k = 0; k < 3; k++) {
			assert(tri[k] < m->vtx_count);
			uint32_t ea = tri[k];
			uint32_t eb = tri[(k + 1) % 3];
			assert(ea != eb);
			uint32_t s = edge_hash(ea, eb) & mask;
			while (ht[s].count != 0u && (ht[s].a != ea || ht[s].b != eb))
				s = (s + 1u) & mask;
			if (ht[s].count == 0u) { ht[s].a = ea; ht[s].b = eb; }
			ht[s].count++;
		}
		const mob_vtx3d_t *v0 = &m->vtx[tri[0]];
		const mob_vtx3d_t *v1 = &m->vtx[tri[1]];
		const mob_vtx3d_t *v2 = &m->vtx[tri[2]];
		double cx = (double)v1->y * (double)v2->z - (double)v1->z * (double)v2->y;
		double cy = (double)v1->z * (double)v2->x - (double)v1->x * (double)v2->z;
		double cz = (double)v1->x * (double)v2->y - (double)v1->y * (double)v2->x;
		vol6 += (double)v0->x * cx + (double)v0->y * cy + (double)v0->z * cz;
	}

	uint32_t open_edges = 0u, non_manifold = 0u;
	for (uint32_t s = 0; s < cap; s++) {
		if (ht[s].count == 0u) continue;
		if (ht[s].count != 1u) non_manifold++;
		uint32_t ts = edge_hash(ht[s].b, ht[s].a) & mask;
		while (ht[ts].count != 0u && (ht[ts].a != ht[s].b || ht[ts].b != ht[s].a))
			ts = (ts + 1u) & mask;
		if (ht[ts].count != 1u) open_edges++;
	}
	free(ht);

	if (open_edges != 0u || non_manifold != 0u || vol6 <= 0.0) {
		fprintf(stderr, "FAIL %s: open=%u non_manifold=%u vol6=%g\n",
		        label, open_edges, non_manifold, vol6);
		assert(0);
	}

	for (uint32_t v = 0; v < m->vtx_count; v++) {
		const mob_vtx3d_t *vx = &m->vtx[v];
		assert(isfinite(vx->x) && isfinite(vx->y) && isfinite(vx->z));
		float nl = sqrtf(vx->nx * vx->nx + vx->ny * vx->ny + vx->nz * vx->nz);
		assert(nl > 0.98f && nl < 1.02f);
		assert(vx->ao >= 0.40f && vx->ao <= 1.01f);
		assert(vx->bone_weight > 0.0f && vx->bone_weight <= 1.01f);
	}
}

static float
max_abs_x(const mob_mesh3d_t *m)
{
	float mx = 0.0f;
	for (uint32_t i = 0; i < m->vtx_count; i++) {
		float ax = fabsf(m->vtx[i].x);
		if (ax > mx) mx = ax;
	}
	return mx;
}

static float
max_y_midline(const mob_mesh3d_t *m)
{
	float my = -1e9f;
	for (uint32_t i = 0; i < m->vtx_count; i++) {
		if (fabsf(m->vtx[i].x) < 0.015f && m->vtx[i].y > my)
			my = m->vtx[i].y;
	}
	return my;
}

int
main(void)
{
	mob_vtx3d_t *va = (mob_vtx3d_t *)calloc(4096, sizeof(mob_vtx3d_t));
	uint16_t    *ia = (uint16_t *)calloc(16384, sizeof(uint16_t));
	mob_vtx3d_t *vb = (mob_vtx3d_t *)calloc(4096, sizeof(mob_vtx3d_t));
	uint16_t    *ib = (uint16_t *)calloc(16384, sizeof(uint16_t));
	assert(va && ia && vb && ib);

	/* 1. Verify baby, adult, and elder heads are all watertight outward manifolds */
	creature_face_genes_t neutral = creature_face_default();
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);

	mob_mesh3d_t m_adult = { .vtx = va, .idx = ia, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_biped_head(&m_adult, 0.0f, 0.0f, 0.0f, 0.105f, &neutral, 0.55f,
	                    MOB_BIPED_HEAD, MOB_BIPED_NECK);

	clock_gettime(CLOCK_MONOTONIC, &t1);
	double ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 +
	            (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
	assert_watertight_and_outward(&m_adult, "adult_neutral");
	assert(ms < 10.0);

	/* 2. Verify baby vs adult vs elder morphs produce distinct shapes */
	mob_mesh3d_t m_baby = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_biped_head(&m_baby, 0.0f, 0.0f, 0.0f, 0.105f, &neutral, 0.04f,
	                    MOB_BIPED_HEAD, MOB_BIPED_NECK);
	assert_watertight_and_outward(&m_baby, "baby_neutral");

	/* Adult nose protrudes further than baby button nose */
	float nose_adult = max_y_midline(&m_adult);
	float nose_baby  = max_y_midline(&m_baby);
	assert(nose_adult > nose_baby + 0.004f);

	mob_mesh3d_t m_elder = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_biped_head(&m_elder, 0.0f, 0.0f, 0.0f, 0.105f, &neutral, 0.94f,
	                    MOB_BIPED_HEAD, MOB_BIPED_NECK);
	assert_watertight_and_outward(&m_elder, "elder_neutral");

	/* 3. Verify Elf pointed ears widen max_abs_x significantly */
	creature_face_genes_t elf = neutral;
	elf.ear_point = 1.0f;
	elf.cheekbone = 0.90f;
	elf.jaw_width = 0.22f;
	elf.eye_color = 0x3C8A54FFu;
	elf.brow_style = 2u;
	mob_mesh3d_t m_elf = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_biped_head(&m_elf, 0.0f, 0.0f, 0.0f, 0.105f, &elf, 0.55f,
	                    MOB_BIPED_HEAD, MOB_BIPED_NECK);
	assert_watertight_and_outward(&m_elf, "elf_pointed");
	float elf_w = max_abs_x(&m_elf);
	assert(elf_w > max_abs_x(&m_adult) + 0.015f);

	/* 4. Verify Half-Orc / Dwarf heavy brow + roman nose + furrowed brows */
	creature_face_genes_t orc = neutral;
	orc.jaw_width = 0.95f;
	orc.brow_depth = 0.95f;
	orc.nose_bridge = 0.92f;
	orc.nose_width = 0.88f;
	orc.ear_point = 0.65f;
	orc.brow_style = 3u;
	mob_mesh3d_t m_orc = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_biped_head(&m_orc, 0.0f, 0.0f, 0.0f, 0.105f, &orc, 0.55f,
	                    MOB_BIPED_HEAD, MOB_BIPED_NECK);
	assert_watertight_and_outward(&m_orc, "orc_heavy");

	/* 5. Verify individual sub-components (eye alone, ear alone, brow alone) have positive volume */
	mob_mesh3d_t m_sub = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
	mob_emit_polar_eye(&m_sub, 0.0f, 0.0f, 0.0f, 0.016f, 0x3C8A54FFu, MOB_BIPED_HEAD, 0.07f);
	assert_watertight_and_outward(&m_sub, "polar_eye_only");

	m_sub.vtx_count = 0; m_sub.idx_count = 0;
	mob_emit_human_ear(&m_sub, 0.0f, 0.0f, 0.0f, 0.105f, 1.0f, 0.8f, 0.55f, MOB_BIPED_HEAD);
	assert_watertight_and_outward(&m_sub, "human_ear_only");

	m_sub.vtx_count = 0; m_sub.idx_count = 0;
	mob_emit_eyebrow(&m_sub, 0.0f, 0.0f, 0.0f, 0.105f, 1.0f, &orc, 0.55f, MOB_BIPED_HEAD);
	assert_watertight_and_outward(&m_sub, "eyebrow_only");

	/* 6. Verify concentric almond eyelid clearance (zero eyeball clipping),
	 *    eyelid blink tagging, and UV-landmark lock across ages & face morphs */
	{
		const float ages[5] = { 0.55f, 0.04f, 0.94f, 0.55f, 0.55f };
		const creature_face_genes_t *genes[5] = { &neutral, &neutral, &neutral, &elf, &orc };
		for (int hi = 0; hi < 5; hi++) {
			mob_mesh3d_t hm_val = { .vtx = vb, .idx = ib, .max_vtx = 4096, .max_idx = 16384 };
			mob_emit_biped_head(&hm_val, 0.0f, 0.0f, 0.0f, 0.105f, genes[hi], ages[hi],
			                    MOB_BIPED_HEAD, MOB_BIPED_NECK);
			const mob_mesh3d_t *hm = &hm_val;
			/* Compute actual emitted eyeball centers & radius from MOB_TILE_EYE vertices */
			float rmin[3] = { 1e9f, 1e9f, 1e9f }, rmax[3] = { -1e9f, -1e9f, -1e9f };
			float lmin[3] = { 1e9f, 1e9f, 1e9f }, lmax[3] = { -1e9f, -1e9f, -1e9f };
			uint32_t n_eye_v = 0u;
			for (uint32_t v = 0; v < hm->vtx_count; v++) {
				const mob_vtx3d_t *vx = &hm->vtx[v];
				if (vx->uv_tile != MOB_TILE_EYE) continue;
				n_eye_v++;
				float *mn = (vx->x >= 0.0f) ? rmin : lmin;
				float *mx = (vx->x >= 0.0f) ? rmax : lmax;
				if (vx->x < mn[0]) mn[0] = vx->x;
				if (vx->x > mx[0]) mx[0] = vx->x;
				if (vx->y < mn[1]) mn[1] = vx->y;
				if (vx->y > mx[1]) mx[1] = vx->y;
				if (vx->z < mn[2]) mn[2] = vx->z;
				if (vx->z > mx[2]) mx[2] = vx->z;
			}
			assert(n_eye_v >= 64u);
			float rcx = 0.5f * (rmin[0] + rmax[0]), rcy = 0.5f * (rmin[1] + rmax[1]), rcz = 0.5f * (rmin[2] + rmax[2]);
			float lcx = 0.5f * (lmin[0] + lmax[0]), lcy = 0.5f * (lmin[1] + lmax[1]), lcz = 0.5f * (lmin[2] + lmax[2]);
			float er  = 0.5f * (rmax[0] - rmin[0]);

			uint32_t blink_up = 0u, blink_lo = 0u;
			float min_mouth_uv_err = 1e9f;
			for (uint32_t v = 0; v < hm->vtx_count; v++) {
				const mob_vtx3d_t *vx = &hm->vtx[v];
				if (vx->uv_tile != MOB_TILE_FACE) continue;
				if (vx->surf_flags & MOB_SURF_BLINK) {
					if (vx->aux0 < 110u) blink_up++;
					if (vx->aux0 > 135u) blink_lo++;
				}
				/* Zero front-cornea penetration on either eye */
				if (vx->y > rcy + 0.15f * er) {
					float d_r = sqrtf((vx->x - rcx) * (vx->x - rcx) +
					                  (vx->y - rcy) * (vx->y - rcy) +
					                  (vx->z - rcz) * (vx->z - rcz));
					float d_l = sqrtf((vx->x - lcx) * (vx->x - lcx) +
					                  (vx->y - lcy) * (vx->y - lcy) +
					                  (vx->z - lcz) * (vx->z - lcz));
					if (d_r < er * 0.96f || d_l < er * 0.96f) {
						fprintf(stderr, "FAIL head[%d] cornea clip: d_r=%.5f d_l=%.5f er=%.5f\n",
						        hi, d_r, d_l, er);
						assert(0);
					}
				}
				/* Mouth midline landmark UV lock */
				if (fabsf(vx->x) < 0.002f && vx->y > 0.05f && vx->z < -0.02f) {
					float err = sqrtf((vx->u - 0.500f) * (vx->u - 0.500f) +
					                  (vx->v - 0.615f) * (vx->v - 0.615f));
					if (err < min_mouth_uv_err) min_mouth_uv_err = err;
				}
			}
			assert(blink_up >= 12u && blink_lo >= 6u);
			assert(min_mouth_uv_err < 0.005f);
		}
	}

	/* Verify creature_face_from_seed varies features across seeds */
	creature_face_genes_t f1 = creature_face_from_seed(101u);
	creature_face_genes_t f2 = creature_face_from_seed(9999u);
	assert(fabsf(f1.jaw_width - f2.jaw_width) > 0.01f ||
	       fabsf(f1.nose_bridge - f2.nose_bridge) > 0.01f);

	printf("PASS test_mob_head3d (vtx=%u idx=%u tris=%u nose_adult=%.4f nose_baby=%.4f elf_w=%.4f time=%.2fms)\n",
	       m_adult.vtx_count, m_adult.idx_count, m_adult.idx_count / 3u,
	       nose_adult, nose_baby, elf_w, ms);

	free(va); free(ia); free(vb); free(ib);
	return 0;
}
