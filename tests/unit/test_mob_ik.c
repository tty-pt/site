/* test_mob_ik.c — Standalone unit test for external/nd-mob/include/nd/mob_ik.h */
#include <nd/mob_mesh3d.h>
#include <nd/mob_ik.h>

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void
test_2bone_sagittal_accuracy(void)
{
	const float L1 = 0.42f, L2 = 0.40f;
	for (int deg = -35; deg <= 35; deg += 7) {
		float slope = (float)deg * (3.14159265f / 180.0f);
		float target_dy   = 0.14f * sinf(slope);
		float target_down = 0.68f - 0.12f * fabsf(sinf(slope));
		for (int s = 0; s < 2; s++) {
			float bsign = s ? 1.0f : -1.0f;
			float hip_rx = 0.0f, knee_rx = 0.0f;
			mob_ik_solve_2bone_sagittal(L1, L2, target_dy, target_down, bsign, &hip_rx, &knee_rx);
			assert(isfinite(hip_rx) && isfinite(knee_rx));
			float end_dy   = L1 * sinf(hip_rx) + L2 * sinf(hip_rx + knee_rx);
			float end_down = L1 * cosf(hip_rx) + L2 * cosf(hip_rx + knee_rx);
			assert(fabsf(end_dy - target_dy) < 5e-4f);     /* < 0.5 mm */
			assert(fabsf(end_down - target_down) < 5e-4f); /* < 0.5 mm */
		}
	}
	printf("test_2bone_sagittal_accuracy: PASS (<0.5mm error across +-35 deg)\n");
}

static void
test_biped_and_quad_slope_grounding(void)
{
	creature_dna_t hd = creature_dna_human_default(1u);
	creature_state_t st = { .age = 0.55f, .weight = 0.55f, .seed = 1u };
	mob_skel3d_t sk;
	mob_build_biped_skel(&hd, &st, &sk);

	float rx[MOB_MAX_BONES];
	memset(rx, 0, sizeof(rx));
	float root_dz = 0.0f;
	float foot_dz[2] = { +0.18f, -0.06f }; /* left foot uphill +18cm, right downhill -6cm */
	float sw[2]      = { 1.0f, 1.0f };
	mob_ik_apply_biped(&sk, foot_dz, sw, 0.25f, rx, &root_dz);
	assert(fabsf(root_dz - (-0.06f)) < 1e-4f);
	/* Uphill left knee bends more than downhill right knee */
	assert(rx[MOB_BIPED_LEG_L_LO] < rx[MOB_BIPED_LEG_R_LO] - 0.15f);

	creature_dna_t ld = creature_dna_lamb_default(2u);
	mob_build_ungulate_skel(&ld, &st, &sk);
	memset(rx, 0, sizeof(rx));
	root_dz = 0.0f;
	float qdz[4] = { +0.10f, +0.08f, -0.04f, -0.04f };
	float qsw[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	mob_ik_apply_quadruped(&sk, qdz, qsw, rx, &root_dz);
	assert(fabsf(root_dz - (-0.04f)) < 1e-4f);
	/* Front knees bend back (<0), hind hocks bend forward (>0) */
	assert(rx[MOB_BONE_LEG_FL_LO] < -0.10f);
	assert(rx[MOB_BONE_LEG_BL_LO] >  0.02f);

	printf("test_biped_and_quad_slope_grounding: PASS (pelvis drop & uphill knee/hock flex verified)\n");
}

int
main(void)
{
	test_2bone_sagittal_accuracy();
	test_biped_and_quad_slope_grounding();
	return 0;
}
