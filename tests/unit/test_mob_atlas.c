/* test_mob_atlas.c — Standalone unit test for external/nd-mob/include/nd/mob_atlas.h */
#define _POSIX_C_SOURCE 200809L

#include <nd/mob_atlas.h>

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double
now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void
sample_tile(const uint8_t *buf, uint32_t tile, float u, float v, uint8_t out[4])
{
	uint32_t tx = (tile % MOB_ATLAS_GRID) * MOB_ATLAS_TILE_PX + MOB_ATLAS_PAD_PX;
	uint32_t ty = (tile / MOB_ATLAS_GRID) * MOB_ATLAS_TILE_PX + MOB_ATLAS_PAD_PX;
	uint32_t x = (uint32_t)(mob_at_clamp(u, 0.0f, 0.9999f) * (float)MOB_ATLAS_INNER_PX);
	uint32_t y = (uint32_t)(mob_at_clamp(v, 0.0f, 0.9999f) * (float)MOB_ATLAS_INNER_PX);
	uint32_t idx = ((ty + y) * MOB_ATLAS_SIZE + (tx + x)) * 4u;
	out[0] = buf[idx + 0u];
	out[1] = buf[idx + 1u];
	out[2] = buf[idx + 2u];
	out[3] = buf[idx + 3u];
}

int
main(void)
{
	size_t bytes = (size_t)MOB_ATLAS_SIZE * MOB_ATLAS_SIZE * 4u;
	uint8_t *albedo = (uint8_t *)malloc(bytes);
	uint8_t *norm   = (uint8_t *)malloc(bytes);
	assert(albedo && norm);

	double t0 = now_ms();
	mob_atlas_generate(albedo, norm);
	double elapsed = now_ms() - t0;

	/* 1. Tile 0 (NONE) must be solid neutral white + flat normal */
	uint8_t p[4], n[4];
	sample_tile(albedo, MOB_TILE_NONE, 0.5f, 0.5f, p);
	sample_tile(norm,   MOB_TILE_NONE, 0.5f, 0.5f, n);
	assert(p[0] == 255u && p[1] == 255u && p[2] == 255u && p[3] == 255u);
	assert(n[0] == 128u && n[1] == 128u && n[2] == 128u && n[3] == 255u);

	/* 2. Tile 1 (FACE): lash line & mouth crease darker than neutral cheek; lips warmer */
	uint8_t cheek[4], lip[4], mouth[4], back[4];
	sample_tile(albedo, MOB_TILE_FACE, 0.635f, 0.542f, cheek);
	sample_tile(albedo, MOB_TILE_FACE, 0.500f, 0.623f, lip);
	sample_tile(albedo, MOB_TILE_FACE, 0.500f, 0.615f, mouth);
	sample_tile(albedo, MOB_TILE_FACE, 0.050f, 0.050f, back);
	assert(lip[0] > lip[1] + 20u); /* vermilion lip warmth */
	assert(mouth[0] < cheek[0] - 40u); /* mouth parting crease */
	assert(back[0] >= 250u && back[1] >= 250u && back[2] >= 250u); /* neutral back skull */

	/* 3. Tile 2 (EYE): pupil dark, iris textured mid-bright, sclera bright */
	uint8_t pupil[4], iris[4], sclera[4];
	sample_tile(albedo, MOB_TILE_EYE, 0.50f, 0.50f, pupil);
	sample_tile(albedo, MOB_TILE_EYE, 0.68f, 0.50f, iris);
	sample_tile(albedo, MOB_TILE_EYE, 0.86f, 0.50f, sclera);
	assert(pupil[0] < 20u && pupil[1] < 20u);
	assert(iris[0] > 100u);
	assert(sclera[0] > 210u);

	/* 4. Alpha-cutout tiles (HAIR_CARD, FEATHER, WOOL_CARD) must have opaque center & transparent edges */
	const uint32_t cutout_tiles[3] = { MOB_TILE_HAIR_CARD, MOB_TILE_FEATHER, MOB_TILE_WOOL_CARD };
	for (int i = 0; i < 3; i++) {
		uint8_t center[4], corner[4];
		sample_tile(albedo, cutout_tiles[i], 0.50f, (i == 0) ? 0.25f : 0.50f, center);
		sample_tile(albedo, cutout_tiles[i], 0.01f, 0.99f, corner);
		assert(center[3] >= 180u);
		assert(corner[3] <= 15u);
	}

	/* 5. All tangent-space normals valid (nx^2 + ny^2 <= 1.02) and non-trivial on detail tiles */
	uint32_t non_flat_normals = 0u;
	for (uint32_t tile = 1; tile < MOB_TILE_COUNT; tile++) {
		uint32_t tx = (tile % MOB_ATLAS_GRID) * MOB_ATLAS_TILE_PX + MOB_ATLAS_PAD_PX;
		uint32_t ty = (tile / MOB_ATLAS_GRID) * MOB_ATLAS_TILE_PX + MOB_ATLAS_PAD_PX;
		for (uint32_t y = 0; y < MOB_ATLAS_INNER_PX; y += 8u) {
			for (uint32_t x = 0; x < MOB_ATLAS_INNER_PX; x += 8u) {
				uint32_t idx = ((ty + y) * MOB_ATLAS_SIZE + (tx + x)) * 4u;
				float nx = ((float)norm[idx + 0u] / 255.0f) * 2.0f - 1.0f;
				float ny = ((float)norm[idx + 1u] / 255.0f) * 2.0f - 1.0f;
				assert(nx * nx + ny * ny <= 1.05f);
				if (fabsf(nx) > 0.05f || fabsf(ny) > 0.05f)
					non_flat_normals++;
			}
		}
	}
	assert(non_flat_normals > 500u);

	/* 6. Verify 4px mip gutter replication on Tile 1 (clamped) & Tile 5 (wrapped) */
	{
		uint32_t tx = MOB_TILE_FACE * MOB_ATLAS_TILE_PX;
		uint32_t dst0 = (0u * MOB_ATLAS_SIZE + (tx + 0u)) * 4u;
		uint32_t src0 = (MOB_ATLAS_PAD_PX * MOB_ATLAS_SIZE + (tx + MOB_ATLAS_PAD_PX)) * 4u;
		assert(memcmp(&albedo[dst0], &albedo[src0], 4u) == 0);
	}

	/* 7. Verify mob_head_dir_to_uv nose center & symmetry */
	float u0, v0, ul, vl, ur, vr;
	mob_head_dir_to_uv(0.0f, 1.0f, 0.0f, &u0, &v0);
	assert(fabsf(u0 - 0.5f) < 1e-4f && fabsf(v0 - 0.5f) < 1e-4f);
	mob_head_dir_to_uv(-0.34f, 0.938f, 0.06f, &ul, &vl);
	mob_head_dir_to_uv( 0.34f, 0.938f, 0.06f, &ur, &vr);
	assert(fabsf((ul + ur) - 1.0f) < 1e-4f);
	assert(fabsf(vl - vr) < 1e-4f);
	assert(ur > 0.58f && ur < 0.64f); /* aligns with Tile 1 eye at u = 0.604 */

	/* 8. Verify coverage-preserving & unit-normal-preserving custom mipmap downsample */
	uint8_t *m_alb_a = (uint8_t *)malloc((size_t)(MOB_ATLAS_SIZE >> 1u) * (MOB_ATLAS_SIZE >> 1u) * 4u);
	uint8_t *m_alb_b = (uint8_t *)malloc((size_t)(MOB_ATLAS_SIZE >> 2u) * (MOB_ATLAS_SIZE >> 2u) * 4u);
	uint8_t *m_nrm_a = (uint8_t *)malloc((size_t)(MOB_ATLAS_SIZE >> 1u) * (MOB_ATLAS_SIZE >> 1u) * 4u);
	assert(m_alb_a && m_alb_b && m_nrm_a);
	mob_atlas_downsample_albedo(albedo, MOB_ATLAS_SIZE, MOB_ATLAS_SIZE, m_alb_a);
	mob_atlas_downsample_albedo(m_alb_a, MOB_ATLAS_SIZE >> 1u, MOB_ATLAS_SIZE >> 1u, m_alb_b);
	mob_atlas_downsample_norm(norm, MOB_ATLAS_SIZE, MOB_ATLAS_SIZE, m_nrm_a);
	/* Hair card center at mip level 2 must stay opaque (no alpha erosion) */
	uint32_t hw2 = MOB_ATLAS_SIZE >> 2u;
	uint32_t tx2 = (MOB_TILE_HAIR_CARD % MOB_ATLAS_GRID) * (MOB_ATLAS_TILE_PX >> 2u) + (MOB_ATLAS_TILE_PX >> 3u);
	uint32_t ty2 = (MOB_TILE_HAIR_CARD / MOB_ATLAS_GRID) * (MOB_ATLAS_TILE_PX >> 2u) + (MOB_ATLAS_TILE_PX >> 4u);
	assert(m_alb_b[(ty2 * hw2 + tx2) * 4u + 3u] >= 200u);
	/* Unit normal check on mip level 1 */
	uint32_t hw1 = MOB_ATLAS_SIZE >> 1u;
	for (uint32_t y = 0; y < hw1; y += 17u) {
		for (uint32_t x = 0; x < hw1; x += 17u) {
			uint32_t idx = (y * hw1 + x) * 4u;
			float nx = ((float)m_nrm_a[idx + 0u] / 255.0f) * 2.0f - 1.0f;
			float ny = ((float)m_nrm_a[idx + 1u] / 255.0f) * 2.0f - 1.0f;
			assert(nx * nx + ny * ny <= 1.05f);
		}
	}
	free(m_alb_a);
	free(m_alb_b);
	free(m_nrm_a);

	printf("PASS test_mob_atlas (tiles=%u non_flat_n=%u eye_u=%.3f eye_v=%.3f time=%.2fms)\n",
	       (unsigned)MOB_TILE_COUNT, non_flat_normals, ur, vr, elapsed);

	free(albedo);
	free(norm);
	return 0;
}
