/*
 * test_nd_biome_table.c — Standalone unit test for canonical 19-biome C + GLSL table.
 *
 * Verifies:
 *   1. All 19 biomes (0..18) have valid contiguous IDs, names, and in-range RGBs.
 *   2. C table and expanded GLSL `ND_BIOME_GLSL_KBIO_ENTRIES` parse to the exact same
 *      19 RGB triplets and produce an identical FNV-1a hash.
 *   3. `nd_biome_ground_rgb_u32()` preserves biome 0 water cyan and matches veg_rgb 1:1
 *      for all terrestrial biomes (1..18).
 *   4. All evaluated linear-RGB vegetation palettes (ground/turf/lush_tip/canopy) across
 *      all 19 biomes are finite and strictly within [0.0, 1.5].
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "nd_biome_table.h"
#include "nd_seven_veg.h"

static int fail(const char *msg)
{
	fprintf(stderr, "FAIL: %s\n", msg);
	return 1;
}

int main(void)
{
	/* 1. Contiguous IDs, non-empty names, ground vs veg invariant */
	for (unsigned i = 0; i < ND_BIOME_COUNT; i++) {
		const nd_biome_desc_t *b = &k_nd_biome_table[i];
		if (b->id != i)
			return fail("biome id mismatch");
		if (!b->name || !b->name[0])
			return fail("empty biome name");
		uint32_t g32 = nd_biome_ground_rgb_u32(i);
		uint8_t gr = (uint8_t)(g32 & 0xFFu);
		uint8_t gg = (uint8_t)((g32 >> 8) & 0xFFu);
		uint8_t gb = (uint8_t)((g32 >> 16) & 0xFFu);
		uint8_t ga = (uint8_t)((g32 >> 24) & 0xFFu);
		if (ga != 0xFFu)
			return fail("ground alpha != 0xFF");
		if (gr != b->ground_rgb[0] || gg != b->ground_rgb[1] || gb != b->ground_rgb[2])
			return fail("ground_rgb_u32 packing mismatch");
		if (i == 0u) {
			if (gr != 64 || gg != 156 || gb != 196)
				return fail("biome 0 water ground RGB drifted");
			if (b->veg_rgb[0] != 106 || b->veg_rgb[1] != 148 || b->veg_rgb[2] != 72)
				return fail("biome 0 veg fallback RGB drifted");
		} else {
			if (b->ground_rgb[0] != b->veg_rgb[0] ||
			    b->ground_rgb[1] != b->veg_rgb[1] ||
			    b->ground_rgb[2] != b->veg_rgb[2])
				return fail("terrestrial biome ground_rgb != veg_rgb");
		}
	}
	if (nd_biome_ground_rgb_u32(99u) != 0u)
		return fail("out-of-range biome ground_rgb_u32 should be 0");

	/* 2. Parse GLSL ND_BIOME_GLSL_KBIO_ENTRIES and prove bit-exact C <-> GLSL parity */
	static const char k_glsl_entries[] = ND_BIOME_GLSL_KBIO_ENTRIES;
	const char *p = k_glsl_entries;
	uint32_t glsl_hash = 2166136261u;
	for (unsigned i = 0; i < ND_BIOME_COUNT; i++) {
		double r = -1.0, g = -1.0, b = -1.0;
		int consumed = 0;
		if (sscanf(p, "vec3(%lf,%lf,%lf)%n", &r, &g, &b, &consumed) != 3 || consumed <= 0)
			return fail("failed to parse GLSL vec3 entry");
		p += consumed;
		if (i + 1u < ND_BIOME_COUNT) {
			if (*p != ',')
				return fail("missing comma in GLSL kBio entries");
			p++;
		}
		int ri = (int)llround(r);
		int gi = (int)llround(g);
		int bi = (int)llround(b);
		if (ri < 0 || ri > 255 || gi < 0 || gi > 255 || bi < 0 || bi > 255)
			return fail("GLSL vec3 channel out of [0..255]");
		const uint8_t *cv = nd_biome_veg_srgb_u8(i);
		if (ri != (int)cv[0] || gi != (int)cv[1] || bi != (int)cv[2])
			return fail("C <-> GLSL biome RGB mismatch");
		glsl_hash = (glsl_hash ^ (uint8_t)i) * 16777619u;
		glsl_hash = (glsl_hash ^ (uint8_t)ri) * 16777619u;
		glsl_hash = (glsl_hash ^ (uint8_t)gi) * 16777619u;
		glsl_hash = (glsl_hash ^ (uint8_t)bi) * 16777619u;
	}
	if (*p != '\0')
		return fail("unexpected trailing characters in GLSL kBio entries");
	uint32_t c_hash = nd_biome_table_hash();
	if (glsl_hash != c_hash)
		return fail("C <-> GLSL biome table hash mismatch");

	/* 3. Verify all 19 evaluated linear-RGB palettes are finite and in-range */
	for (unsigned i = 0; i < ND_BIOME_COUNT; i++) {
		nd_veg_palette_t pal;
		nd_veg_palette_for_biome(i, &pal);
		const float *vecs[4] = { pal.ground, pal.turf, pal.lush_tip, pal.canopy };
		for (int v = 0; v < 4; v++) {
			for (int c = 0; c < 3; c++) {
				float x = vecs[v][c];
				if (!isfinite(x) || x < 0.0f || x > 1.5f)
					return fail("palette linear RGB out of [0, 1.5]");
			}
		}
	}

	printf("test_nd_biome_table: ALL PASS (19/19 biomes, C==GLSL hash=0x%08x)\n", c_hash);
	return 0;
}
