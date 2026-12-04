/*
 * test_veg.c — Standalone unit tests for the unified NeverDark Seven
 * vegetation stratum LOD contract and canonical 19-biome palette (nd_seven_veg.h).
 *
 * Verified invariants:
 *   1. Every stratum across all detail scales [0.25 .. 2.50] satisfies zero-cliff
 *      ordering: fade_out_lo < fade_out_hi <= emit_rad and fade_out_hi < max_cam_dist.
 *   2. Every mesh3d_only stratum satisfies fade_out_hi <= mesh_to_imp_hi so no 3D-only
 *      prop can ever be dropped at alpha > 0 when exiting 3D mesh range.
 *   3. Every mesh->impostor crossfade band is >= 25% of mesh_to_imp_hi (smooth dither).
 *   4. Crossed-card transition monotonically collapses [1 -> 0] over [cross_lo, cross_hi].
 *   5. Fade-out, radial safety taper, arrival reveal, and mesh-keep curves are
 *      strictly continuous, bounded in [0, 1], and monotonic with zero step jumps.
 *   6. Coherent canopy-tree cull size preserves max_eff_size cap (0.35x detail = 68 wu,
 *      1.0x detail = 112 wu) while keeping forest stands cohesive with FAR_CANOPY.
 *   7. All 19 biomes produce valid finite linear RGB palettes with ecological ordering
 *      (boreal darker than savannah, canopy darker than lush_tip, polar brightest ground,
 *      volcanic darkest ground) and exact parity between bio-id and sRGB evaluation.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "nd_seven_veg.h"

static void test_stratum_invariants(void)
{
	static const float dets[] = { 0.20f, 0.28f, 0.35f, 0.45f, 0.72f, 1.00f, 1.25f, 2.00f, 2.50f };
	for (size_t di = 0; di < sizeof(dets) / sizeof(dets[0]); di++) {
		float det = dets[di];
		for (int sid = 0; sid < (int)ND_VEG_STRATUM_COUNT; sid++) {
			nd_veg_stratum_t s = nd_veg_stratum_scaled((nd_veg_stratum_id_t)sid, det);
			assert(s.fade_out_lo > 0.0f);
			assert(s.fade_out_hi > s.fade_out_lo);
			assert(s.emit_rad >= s.fade_out_hi &&
			       "emit_rad must be >= fade_out_hi to prevent radial pop-in cliff");
			assert(s.max_cam_dist > s.fade_out_hi &&
			       "max_cam_dist must exceed fade_out_hi to prevent early-out pop cliff");
			assert(s.arrival_fade_s > 0.10f && s.arrival_fade_s <= 1.0f);

			if (s.mesh_to_imp_hi > 0.0f) {
				float band_ratio = (s.mesh_to_imp_hi - s.mesh_to_imp_lo) / s.mesh_to_imp_hi;
				assert(band_ratio >= 0.25f &&
				       "3D-to-impostor crossfade band must be >= 25% of mesh_to_imp_hi");
				if (s.mesh3d_only) {
					assert(s.fade_out_hi <= s.mesh_to_imp_hi &&
					       "mesh3d_only stratum must finish fading before mesh_to_imp_hi");
				}
			}
		}

		/* CANOPY_TREE and FAR_CANOPY must share exact fade handoff window */
		nd_veg_stratum_t ct = nd_veg_stratum_scaled(ND_VEG_STRATUM_CANOPY_TREE, det);
		nd_veg_stratum_t fc = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_CANOPY, det);
		nd_veg_stratum_t ff = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, det);
		assert(fabsf(ct.fade_out_lo - fc.fade_out_lo) < 1e-3f);
		assert(fabsf(ct.fade_out_hi - fc.fade_out_hi) < 1e-3f);
		assert(ct.lod1_lo > ct.mesh_to_imp_hi && ct.lod1_hi > ct.lod1_lo);
		assert(((ct.lod1_hi - ct.lod1_lo) / ct.lod1_hi) >= 0.30f &&
		       "LOD 1->Impostor crossfade band must be >= 30% for smooth IGN handoff");
		assert(ct.cross_card_lo > ct.mesh_to_imp_hi);
		assert(ct.cross_card_hi > ct.cross_card_lo);
		/* FAR_FOREST fades in as CANOPY_TREE hands off and extends to deep horizon as octahedral impostors */
		assert(ff.mesh_to_imp_lo > 0.0f && ff.mesh_to_imp_hi > ff.mesh_to_imp_lo);
		assert(ff.fade_out_lo > ff.mesh_to_imp_hi && ff.fade_out_hi > ff.fade_out_lo);
	}

	/* Verify 0.35x and 1.00x canonical ridge-detail thresholds match existing contract */
	nd_veg_stratum_t fc_lo = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_CANOPY, 0.35f);
	nd_veg_stratum_t fc_hi = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_CANOPY, 1.00f);
	nd_veg_stratum_t ff_hi = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, 1.00f);
	nd_veg_stratum_t ff_lo = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_FOREST, 0.35f);
	assert(fabsf(fc_lo.fade_out_lo - (120.0f * 0.35f * 68.0f * 0.52f)) < 1e-2f);
	assert(fabsf(fc_lo.fade_out_hi - (120.0f * 0.35f * 68.0f * 0.96f)) < 1e-2f);
	assert(fabsf(fc_hi.fade_out_lo - (120.0f * 1.00f * 112.0f * 0.52f)) < 1e-2f);
	assert(fabsf(fc_hi.fade_out_hi - (120.0f * 1.00f * 112.0f * 0.96f)) < 1e-2f);
	assert(ff_hi.fade_out_hi >= 500000.0f && ff_hi.fade_out_hi <= 560000.0f);
	assert(ff_lo.fade_out_hi >= 270000.0f && ff_lo.fade_out_hi <= 310000.0f);
}

static void test_smooth_fade_curves(void)
{
	/* Fade-out curve: 1.0 before lo, strictly non-increasing, 0.0 at/after hi, no cliff > 0.04 per step */
	float prev = 1.0f;
	for (int i = 0; i <= 200; i++) {
		float d = 500.0f + (float)i * 5.0f;
		float a = nd_veg_eval_fade_out(d, 580.0f, 1380.0f);
		assert(a >= 0.0f && a <= 1.0f);
		assert(a <= prev + 1e-6f);
		assert((prev - a) < 0.04f && "Fade curve must have no step discontinuities");
		prev = a;
	}
	assert(fabsf(nd_veg_eval_fade_out(580.0f, 580.0f, 1380.0f) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_fade_out(1380.0f, 580.0f, 1380.0f) - 0.0f) < 1e-6f);

	/* Radial safety taper: 1.0 inside 0.78*rad, smoothly 0.0 at rad */
	assert(fabsf(nd_veg_eval_radial_fade(1000.0f, 1500.0f) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_radial_fade(1500.0f, 1500.0f) - 0.0f) < 1e-6f);
	float mid_r = nd_veg_eval_radial_fade(1500.0f * 0.89f, 1500.0f);
	assert(mid_r > 0.45f && mid_r < 0.55f);

	/* Arrival reveal: skips on cold start (anim <= 0 or start < 0), smoothly ramps [0 -> 1] */
	assert(fabsf(nd_veg_eval_arrival_fade(0.0f, 0.0f, 0.28f) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_arrival_fade(10.0f, -1.0f, 0.28f) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_arrival_fade(10.0f, 10.0f, 0.28f) - 0.0f) < 1e-6f);
	float mid_arr = nd_veg_eval_arrival_fade(10.14f, 10.0f, 0.28f);
	assert(mid_arr > 0.45f && mid_arr < 0.55f);
	assert(fabsf(nd_veg_eval_arrival_fade(10.30f, 10.0f, 0.28f) - 1.0f) < 1e-6f);

	/* Mesh keep & crossed-card collapse curves */
	nd_veg_stratum_t ct = nd_veg_stratum_scaled(ND_VEG_STRATUM_CANOPY_TREE, 1.0f);
	assert(fabsf(nd_veg_eval_mesh_keep(ct.mesh_to_imp_lo, ct.mesh_to_imp_lo, ct.mesh_to_imp_hi) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_mesh_keep(ct.mesh_to_imp_hi, ct.mesh_to_imp_lo, ct.mesh_to_imp_hi) - 0.0f) < 1e-6f);
	float mid_mk = nd_veg_eval_mesh_keep(0.5f * (ct.mesh_to_imp_lo + ct.mesh_to_imp_hi),
	                                     ct.mesh_to_imp_lo, ct.mesh_to_imp_hi);
	assert(mid_mk > 0.45f && mid_mk < 0.55f);

	assert(fabsf(nd_veg_eval_cross_card_weight(ct.cross_card_lo, ct.cross_card_lo, ct.cross_card_hi) - 1.0f) < 1e-6f);
	assert(fabsf(nd_veg_eval_cross_card_weight(ct.cross_card_hi, ct.cross_card_lo, ct.cross_card_hi) - 0.0f) < 1e-6f);
	float mid_cc = nd_veg_eval_cross_card_weight(0.5f * (ct.cross_card_lo + ct.cross_card_hi),
	                                             ct.cross_card_lo, ct.cross_card_hi);
	assert(mid_cc > 0.45f && mid_cc < 0.55f);
}

static void test_coherent_canopy_cull(void)
{
	/* Small props stay proportional to size */
	assert(fabsf(nd_veg_coherent_cull_size(12.0f, 18.0f, 1.0f) - 18.0f) < 1e-5f);
	/* Canopy trees (56..220 wu) stay cohesive in [0.76..1.00] * max_eff and never exceed max_eff */
	float s56 = nd_veg_coherent_cull_size(40.0f, 56.0f, 1.0f);
	float s96 = nd_veg_coherent_cull_size(60.0f, 96.0f, 1.0f);
	float s220 = nd_veg_coherent_cull_size(120.0f, 220.0f, 1.0f);
	assert(s56 >= 112.0f * 0.76f - 1e-3f && s56 < s96);
	assert(s96 < s220);
	assert(fabsf(s220 - 112.0f) < 1e-5f);
	/* Low detail cap preserved */
	assert(nd_veg_coherent_cull_size(40.0f, 56.0f, 0.35f) <= 68.0f + 1e-5f);
	assert(fabsf(nd_veg_coherent_cull_size(120.0f, 220.0f, 0.35f) - 68.0f) < 1e-5f);
}

static void test_canonical_biome_palette(void)
{
	for (unsigned b = 0; b < 19u; b++) {
		nd_veg_palette_t p1, p2;
		nd_veg_palette_for_biome(b, &p1);

		float srgb[3];
		nd_biome_veg_srgb_f32(b, srgb);
		nd_veg_eval_palette(srgb, &p2);

		for (int c = 0; c < 3; c++) {
			assert(isfinite(p1.ground[c]) && p1.ground[c] >= 0.0f && p1.ground[c] <= 1.2f);
			assert(isfinite(p1.turf[c]) && p1.turf[c] >= 0.0f && p1.turf[c] <= 1.2f);
			assert(isfinite(p1.lush_tip[c]) && p1.lush_tip[c] >= 0.0f && p1.lush_tip[c] <= 1.5f);
			assert(isfinite(p1.canopy[c]) && p1.canopy[c] >= 0.0f && p1.canopy[c] <= 1.0f);
			assert(fabsf(p1.ground[c] - p2.ground[c]) < 1e-6f);
			assert(fabsf(p1.turf[c] - p2.turf[c]) < 1e-6f);
			assert(fabsf(p1.lush_tip[c] - p2.lush_tip[c]) < 1e-6f);
			assert(fabsf(p1.canopy[c] - p2.canopy[c]) < 1e-6f);
		}
	}

	/* Ecological ordering checks */
	nd_veg_palette_t p_ice, p_boreal, p_sav, p_trop, p_volc, p_wood;
	nd_veg_palette_for_biome(1u, &p_ice);
	nd_veg_palette_for_biome(9u, &p_boreal);
	nd_veg_palette_for_biome(15u, &p_sav);
	nd_veg_palette_for_biome(17u, &p_trop);
	nd_veg_palette_for_biome(18u, &p_volc);
	nd_veg_palette_for_biome(11u, &p_wood);

	/* Polar ground brightest, volcanic darkest */
	assert(p_ice.ground[0] > 0.65f && p_ice.ground[2] > 0.80f);
	assert(p_volc.ground[0] < 0.05f && p_volc.ground[1] < 0.05f);
	/* Boreal spruce canopy is cooler & darker green than warm savannah canopy */
	assert(p_boreal.canopy[1] < p_sav.canopy[1]);
	assert(p_boreal.canopy[0] < p_sav.canopy[0]);
	/* Tropical canopy is green-dominant; woodland canopy is darker than sunlit lush tips */
	assert(p_trop.canopy[1] > p_trop.canopy[0] * 2.5f);
	assert(p_wood.canopy[1] < p_wood.lush_tip[1]);
}

int main(void)
{
	test_stratum_invariants();
	test_smooth_fade_curves();
	test_coherent_canopy_cull();
	test_canonical_biome_palette();
	printf("test_veg: ALL PASS\n");
	return 0;
}
