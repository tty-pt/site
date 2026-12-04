#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nd/mob_dna.h>
#include <nd/mob_mesh3d.h>
#include <nd/mob_anim.h>

static void
assert_orthonormal_pose(const mob_pose3d_t *pose, uint8_t expected)
{
	assert(pose->count == expected);
	for (uint8_t b = 0; b < pose->count; b++) {
		const float *m = pose->m[b];
		for (int k = 0; k < 12; k++)
			assert(isfinite(m[k]));
		float r0x = m[0], r0y = m[1], r0z = m[2];
		float r1x = m[4], r1y = m[5], r1z = m[6];
		float r2x = m[8], r2y = m[9], r2z = m[10];
		assert(fabsf(r0x * r0x + r0y * r0y + r0z * r0z - 1.0f) < 1e-4f);
		assert(fabsf(r1x * r1x + r1y * r1y + r1z * r1z - 1.0f) < 1e-4f);
		assert(fabsf(r2x * r2x + r2y * r2y + r2z * r2z - 1.0f) < 1e-4f);
		assert(fabsf(r0x * r1x + r0y * r1y + r0z * r1z) < 1e-4f);
		assert(fabsf(r0x * r2x + r0y * r2y + r0z * r2z) < 1e-4f);
		assert(fabsf(r1x * r2x + r1y * r2y + r1z * r2z) < 1e-4f);
		float det = r0x * (r1y * r2z - r1z * r2y)
		          - r0y * (r1x * r2z - r1z * r2x)
		          + r0z * (r1x * r2y - r1y * r2x);
		assert(fabsf(det - 1.0f) < 1e-4f);
	}
}

static void
test_secondary_spring_bones_and_breathing(void)
{
	assert(MOB_BIPED_BONE_COUNT == 25);
	assert(MOB_UNGULATE_BONE_COUNT == 21);
	assert(MOB_BIPED_BONE_COUNT <= MOB_MAX_BONES);
	assert(MOB_UNGULATE_BONE_COUNT <= MOB_MAX_BONES);

	static mob_vtx3d_t vtx[16384], p0[16384], p1[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	/* Cloaked + bearded + long-haired biped */
	creature_dna_t hero = creature_dna_human_default(77u);
	hero.arch.biped.cloak_len = 2u;
	hero.arch.biped.hair_style = 2u;
	hero.arch.biped.hair_length = 0.9f;
	hero.arch.biped.beard_style = 2u;
	creature_state_t st = { .age = 0.62f, .weight = 0.55f, .seed = 77u };
	mob_build_mesh(&hero, &st, &mesh);

	uint32_t n_cl_mid = 0, n_cl_hem = 0, n_hair_b = 0, n_beard = 0;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_BIPED_CLOAK_MID) n_cl_mid++;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_CLOAK_HEM) n_cl_hem++;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_HAIR_BACK) n_hair_b++;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_BEARD)     n_beard++;
	}
	assert(n_cl_mid >= 16u);
	assert(n_cl_hem >= 16u);
	assert(n_hair_b >= 60u);
	assert(n_beard  >= 60u);

	mob_pose3d_t pose0, pose1;
	mob_anim_params_t ap0 = { .anim_sec = 1.0f, .breath_t = 0.1f };
	mob_anim_params_t ap1 = {
		.anim_sec = 1.0f, .speed_norm = 0.85f, .turn_rate = 1.6f,
		.cloak_pitch = -0.55f, .cloak_roll = -0.28f,
		.hair_pitch  = -0.34f, .hair_roll  = -0.20f,
		.breath_t    = 0.95f
	};
	mob_eval_pose(hero.archetype, &mesh.skel, &ap0, &pose0);
	mob_eval_pose(hero.archetype, &mesh.skel, &ap1, &pose1);
	assert_orthonormal_pose(&pose0, MOB_BIPED_BONE_COUNT);
	assert_orthonormal_pose(&pose1, MOB_BIPED_BONE_COUNT);

	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose0, p0);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose1, p1);
	float max_hem_d = 0.0f, max_hair_d = 0.0f, max_beard_d = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		float d = sqrtf((p1[i].x - p0[i].x) * (p1[i].x - p0[i].x) +
		                (p1[i].y - p0[i].y) * (p1[i].y - p0[i].y) +
		                (p1[i].z - p0[i].z) * (p1[i].z - p0[i].z));
		if (mesh.vtx[i].bone_idx == MOB_BIPED_CLOAK_HEM && d > max_hem_d) max_hem_d = d;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_HAIR_BACK && d > max_hair_d) max_hair_d = d;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_BEARD     && d > max_beard_d) max_beard_d = d;
	}
	assert(max_hem_d   > 0.08f);
	assert(max_hair_d  > 0.02f);
	assert(max_beard_d > 0.01f);

	/* Horse mane + tail tip secondary spring bones */
	creature_dna_t horse = creature_dna_for_species(CREATURE_SPECIES_HORSE, 19u);
	mob_build_mesh(&horse, &st, &mesh);
	uint32_t n_mane = 0, n_tail_tip = 0;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_UNGULATE_MANE)     n_mane++;
		if (mesh.vtx[i].bone_idx == MOB_UNGULATE_TAIL_TIP) n_tail_tip++;
	}
	assert(n_mane >= 60u);
	assert(n_tail_tip >= 60u);
	mob_eval_pose(horse.archetype, &mesh.skel, &ap1, &pose1);
	assert_orthonormal_pose(&pose1, MOB_UNGULATE_BONE_COUNT);

	printf("test_secondary_springs: PASS (hem_d=%.3fm hair_d=%.3fm beard_d=%.3fm mane=%u tail=%u)\n",
	       max_hem_d, max_hair_d, max_beard_d, n_mane, n_tail_tip);
}

static void
test_held_props_all_variants(void)
{
	static mob_vtx3d_t vtx[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	creature_dna_t base = creature_dna_human_default(11u);
	creature_state_t st = { .age = 0.55f, .weight = 0.55f, .seed = 11u };
	mob_build_mesh(&base, &st, &mesh);
	uint32_t base_vtx = mesh.vtx_count;
	uint32_t base_hash = creature_dna_geom_hash(&base, &st);

	for (uint8_t wr = 1u; wr <= 5u; wr++) {
		creature_dna_t d = base;
		d.arch.biped.weapon_r = wr;
		assert(creature_dna_geom_hash(&d, &st) != base_hash);
		mob_build_mesh(&d, &st, &mesh);
		assert(mesh.vtx_count > base_vtx + 40u);
		for (uint32_t i = 0; i < mesh.vtx_count; i++) {
			assert(isfinite(mesh.vtx[i].x) && isfinite(mesh.vtx[i].y) && isfinite(mesh.vtx[i].z));
			assert(mesh.vtx[i].bone_idx < MOB_BIPED_BONE_COUNT);
			assert(mesh.vtx[i].pal_slot < MOB_PAL_COUNT);
		}
	}

	for (uint8_t wl = 1u; wl <= 4u; wl++) {
		creature_dna_t d = base;
		d.arch.biped.weapon_l = wl;
		assert(creature_dna_geom_hash(&d, &st) != base_hash);
		mob_build_mesh(&d, &st, &mesh);
		assert(mesh.vtx_count > base_vtx + 30u);
	}

	printf("test_held_props_all_variants: PASS (base_vtx=%u, 5 right-hand + 4 left/back props verified)\n",
	       base_vtx);
}

static void
test_spring_stability_300_frames(void)
{
	/* Verify 2nd-order damped spring converges cleanly over 300 frames at 60 Hz */
	float val = 0.0f, vel = 0.0f;
	float dt = 1.0f / 60.0f;
	for (int f = 0; f < 300; f++) {
		float target = (f < 150) ? -0.48f : 0.0f;
		int steps = 2;
		float h = dt / (float)steps;
		for (int s = 0; s < steps; s++) {
			float acc = 42.0f * (target - val) - 8.5f * vel;
			vel += acc * h;
			val += vel * h;
			if (val < -0.85f) { val = -0.85f; if (vel < 0.0f) vel = 0.0f; }
			if (val >  0.45f) { val =  0.45f; if (vel > 0.0f) vel = 0.0f; }
		}
		assert(isfinite(val) && isfinite(vel));
		assert(val >= -0.85f && val <= 0.45f);
	}
	assert(fabsf(val) < 0.02f);
	assert(fabsf(vel) < 0.05f);
	printf("test_spring_stability_300_frames: PASS (settled val=%.5f vel=%.5f)\n", val, vel);
}

static void
test_contrapposto_and_weapon_stances(void)
{
	creature_dna_t d = creature_dna_human_default(17u);
	creature_state_t st = { .age = 0.50f, .weight = 0.55f, .seed = 17u };
	mob_skel3d_t sk;
	mob_build_biped_skel(&d, &st, &sk);

	mob_anim_params_t p_idle;
	memset(&p_idle, 0, sizeof(p_idle));
	p_idle.speed_norm = 0.0f;
	p_idle.breath_t = 0.5f;

	mob_pose3d_t pose_bare, pose_armed;
	mob_eval_biped_pose(&sk, &p_idle, &pose_bare);

	/* Contrapposto: left and right knees should be asymmetric at idle */
	float l_knee_y = pose_bare.m[MOB_BIPED_LEG_L_LO][7];
	float r_knee_y = pose_bare.m[MOB_BIPED_LEG_R_LO][7];
	assert(fabsf(l_knee_y - r_knee_y) > 0.02f);

	/* Sword + shield ready stance lifts right and left forearms relative to bare idle */
	p_idle.weapon_r = 1u;
	p_idle.weapon_l = 1u;
	mob_eval_biped_pose(&sk, &p_idle, &pose_armed);

	float hr_x = sk.bones[MOB_BIPED_HAND_R].tx;
	float hr_y = sk.bones[MOB_BIPED_HAND_R].ty;
	float hr_z = sk.bones[MOB_BIPED_HAND_R].tz;
	float bare_hy = pose_bare.m[MOB_BIPED_HAND_R][4]*hr_x + pose_bare.m[MOB_BIPED_HAND_R][5]*hr_y + pose_bare.m[MOB_BIPED_HAND_R][6]*hr_z + pose_bare.m[MOB_BIPED_HAND_R][7];
	float arm_hy  = pose_armed.m[MOB_BIPED_HAND_R][4]*hr_x + pose_armed.m[MOB_BIPED_HAND_R][5]*hr_y + pose_armed.m[MOB_BIPED_HAND_R][6]*hr_z + pose_armed.m[MOB_BIPED_HAND_R][7];
	assert(arm_hy > bare_hy + 0.05f);

	float hl_x = sk.bones[MOB_BIPED_HAND_L].tx;
	float hl_y = sk.bones[MOB_BIPED_HAND_L].ty;
	float hl_z = sk.bones[MOB_BIPED_HAND_L].tz;
	float bare_lhy = pose_bare.m[MOB_BIPED_HAND_L][4]*hl_x + pose_bare.m[MOB_BIPED_HAND_L][5]*hl_y + pose_bare.m[MOB_BIPED_HAND_L][6]*hl_z + pose_bare.m[MOB_BIPED_HAND_L][7];
	float arm_lhy  = pose_armed.m[MOB_BIPED_HAND_L][4]*hl_x + pose_armed.m[MOB_BIPED_HAND_L][5]*hl_y + pose_armed.m[MOB_BIPED_HAND_L][6]*hl_z + pose_armed.m[MOB_BIPED_HAND_L][7];
	assert(arm_lhy > bare_lhy + 0.08f);

	printf("test_contrapposto_and_weapon_stances: PASS (r_hand_fwd=%.3f->%.3f l_shield_fwd=%.3f->%.3f)\n",
	       bare_hy, arm_hy, bare_lhy, arm_lhy);
}

int
main(void)
{
	test_secondary_spring_bones_and_breathing();
	test_held_props_all_variants();
	test_spring_stability_300_frames();
	test_contrapposto_and_weapon_stances();
	printf("PASS test_mob_anim_live\n");
	return 0;
}
