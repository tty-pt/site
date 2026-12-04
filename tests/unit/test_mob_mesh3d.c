#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nd/mob_dna.h>
#include <nd/mob_mesh3d.h>
#include <nd/mob_anim.h>

static uint32_t
quant_vtx_key(const mob_vtx3d_t *v, int32_t *qx, int32_t *qy, int32_t *qz)
{
	*qx = (int32_t)lrintf(v->x * 20000.0f);
	*qy = (int32_t)lrintf(v->y * 20000.0f);
	*qz = (int32_t)lrintf(v->z * 20000.0f);
	uint32_t h = (uint32_t)(*qx) * 73856093u
	           ^ (uint32_t)(*qy) * 19349663u
	           ^ (uint32_t)(*qz) * 83492791u;
	return h ? h : 1u;
}

static void
assert_watertight_and_outward(const mob_mesh3d_t *mesh)
{
	assert(mesh->vtx_count > 100);
	assert(mesh->idx_count > 300);
	assert(mesh->idx_count % 3 == 0);

	/* Check every vertex has finite coords, unit normal, valid AO, UVs, mat_id & bone weights */
	for (uint32_t i = 0; i < mesh->vtx_count; i++) {
		const mob_vtx3d_t *v = &mesh->vtx[i];
		assert(isfinite(v->x) && isfinite(v->y) && isfinite(v->z));
		assert(isfinite(v->nx) && isfinite(v->ny) && isfinite(v->nz));
		assert(isfinite(v->u) && isfinite(v->v));
		float nlen = sqrtf(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
		assert(fabsf(nlen - 1.0f) < 0.02f);
		assert(v->ao >= 0.4f && v->ao <= 1.001f);
		assert(v->bone_idx < mesh->skel.count);
		assert(v->bone_idx2 < mesh->skel.count);
		assert(v->mat_id < MOB_MAT_COUNT);
		assert(v->pal_slot < MOB_PAL_COUNT || v->pal_slot >= MOB_PAL_VENTRAL_BASE);
		assert(v->bone_weight > 0.0f && v->bone_weight <= 1.0f);
		if (v->surf_flags & MOB_SURF_CUTOUT) {
			assert(v->uv_tile == MOB_TILE_HAIR_CARD ||
			       v->uv_tile == MOB_TILE_FEATHER ||
			       v->uv_tile == MOB_TILE_WOOL_CARD);
		}
	}

	/* Map vertices to canonical 3D-welded IDs so UV seams / material splits close cleanly */
	uint32_t vcap = 1u;
	while (vcap < mesh->vtx_count * 4u) vcap <<= 1u;
	uint32_t vmask = vcap - 1u;
	int32_t *vx = (int32_t *)malloc(vcap * sizeof(int32_t));
	int32_t *vy = (int32_t *)malloc(vcap * sizeof(int32_t));
	int32_t *vz = (int32_t *)malloc(vcap * sizeof(int32_t));
	uint32_t *vid = (uint32_t *)calloc(vcap, sizeof(uint32_t));
	uint32_t *canon = (uint32_t *)malloc(mesh->vtx_count * sizeof(uint32_t));
	assert(vx && vy && vz && vid && canon);

	uint32_t next_id = 1u;
	for (uint32_t i = 0; i < mesh->vtx_count; i++) {
		int32_t qx, qy, qz;
		uint32_t slot = quant_vtx_key(&mesh->vtx[i], &qx, &qy, &qz) & vmask;
		while (vid[slot] != 0u && (vx[slot] != qx || vy[slot] != qy || vz[slot] != qz))
			slot = (slot + 1u) & vmask;
		if (vid[slot] == 0u) {
			vx[slot] = qx; vy[slot] = qy; vz[slot] = qz;
			vid[slot] = next_id++;
		}
		canon[i] = vid[slot] - 1u;
	}
	free(vx); free(vy); free(vz); free(vid);

	/* Verify signed volume > 0 (outward CCW winding) & collect solid directed edges */
	double signed_vol6 = 0.0;
	uint32_t *dir_edges = (uint32_t *)malloc(mesh->idx_count * sizeof(uint32_t));
	assert(dir_edges != NULL);
	uint32_t n_edges = 0u;
	for (uint32_t t = 0; t < mesh->idx_count; t += 3) {
		uint16_t ia = mesh->idx[t], ib = mesh->idx[t + 1], ic = mesh->idx[t + 2];
		assert(ia < mesh->vtx_count && ib < mesh->vtx_count && ic < mesh->vtx_count);
		const mob_vtx3d_t *a = &mesh->vtx[ia];
		const mob_vtx3d_t *b = &mesh->vtx[ib];
		const mob_vtx3d_t *c = &mesh->vtx[ic];
		/* Alpha-cutout double-sided cards are thin open ribbons, not closed solid shells */
		if ((a->surf_flags | b->surf_flags | c->surf_flags) & MOB_SURF_CUTOUT)
			continue;
		double cx = (double)b->y * c->z - (double)b->z * c->y;
		double cy = (double)b->z * c->x - (double)b->x * c->z;
		double cz = (double)b->x * c->y - (double)b->y * c->x;
		signed_vol6 += (double)a->x * cx + (double)a->y * cy + (double)a->z * cz;

		uint32_t ca = canon[ia], cb = canon[ib], cc = canon[ic];
		if (ca != cb && cb != cc && cc != ca) {
			dir_edges[n_edges++] = (ca << 16) | cb;
			dir_edges[n_edges++] = (cb << 16) | cc;
			dir_edges[n_edges++] = (cc << 16) | ca;
		}
	}
	free(canon);
	assert(n_edges > 300u);
	assert(signed_vol6 > 0.0);

	/* Watertight manifold check: every solid directed edge (u -> v) must have twin (v -> u) */
	uint32_t hcap = 1u;
	while (hcap < n_edges * 4u) hcap <<= 1u;
	uint32_t *ht = (uint32_t *)calloc(hcap, sizeof(uint32_t));
	assert(ht != NULL);
	uint32_t hmask = hcap - 1u;
	for (uint32_t i = 0; i < n_edges; i++) {
		uint32_t e = dir_edges[i] + 1u;
		uint32_t slot = (e * 2654435761u) & hmask;
		while (ht[slot] != 0u && ht[slot] != e)
			slot = (slot + 1u) & hmask;
		ht[slot] = e;
	}
	uint32_t unmatched = 0;
	for (uint32_t i = 0; i < n_edges; i++) {
		uint32_t u = dir_edges[i] >> 16;
		uint32_t v = dir_edges[i] & 0xFFFFu;
		uint32_t twin = ((v << 16) | u) + 1u;
		uint32_t slot = (twin * 2654435761u) & hmask;
		int found = 0;
		while (ht[slot] != 0u) {
			if (ht[slot] == twin) { found = 1; break; }
			slot = (slot + 1u) & hmask;
		}
		if (!found) unmatched++;
	}
	free(dir_edges);
	free(ht);
	assert(unmatched == 0);
}

static void
assert_pose_orthonormal(const mob_pose3d_t *pose, uint8_t expected_bones)
{
	assert(pose->count == expected_bones);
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
test_lamb_aging_and_mesh(void)
{
	creature_dna_t lamb = creature_dna_lamb_default(42);
	creature_state_t st_young = { .age = 0.05f, .weight = 0.5f, .coat_state = 0, .seed = 1 };
	creature_state_t st_lamb  = { .age = 0.15f, .weight = 0.6f, .coat_state = 0, .seed = 42 };
	creature_state_t st_adult = { .age = 0.60f, .weight = 0.7f, .coat_state = 0, .seed = 1 };

	mob_skel3d_t sk_young, sk_adult;
	mob_build_ungulate_skel(&lamb, &st_young, &sk_young);
	mob_build_ungulate_skel(&lamb, &st_adult, &sk_adult);

	assert(sk_young.count == MOB_UNGULATE_BONE_COUNT);
	assert(sk_adult.count == MOB_UNGULATE_BONE_COUNT);
	assert(sk_adult.bones[MOB_BONE_LEG_FL_UP].hz > sk_young.bones[MOB_BONE_LEG_FL_UP].hz);
	assert(sk_young.bones[MOB_BONE_HORN_L].r0 < 0.001f);
	assert(sk_adult.bones[MOB_BONE_HORN_L].r0 > 0.005f);

	static mob_vtx3d_t vtx[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	/* Test young lamb (canonical ~0.40-0.65 m tall, hooves at z=0, centered XY, all 3 materials present) */
	mob_build_mesh(&lamb, &st_lamb, &mesh);
	assert_watertight_and_outward(&mesh);
	assert(fabsf(mesh.min_z) < 1e-5f);
	assert(mesh.max_z >= 0.40f && mesh.max_z <= 0.65f);
	assert(fabsf(mesh.min_x + mesh.max_x) < 1e-4f);
	assert(fabsf(mesh.min_y + mesh.max_y) < 1e-4f);

	uint32_t mat_counts[MOB_MAT_COUNT] = { 0 };
	uint32_t blended_count = 0;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		mat_counts[mesh.vtx[i].mat_id]++;
		if (mesh.vtx[i].bone_idx != mesh.vtx[i].bone_idx2)
			blended_count++;
	}
	assert(mat_counts[MOB_MAT_WOOL] > 100);
	assert(mat_counts[MOB_MAT_SKIN] > 100);
	assert(mat_counts[MOB_MAT_GLOSS] > 80); /* eyes + catchlights + nose + hooves */
	assert(blended_count > 50);             /* smooth 2-bone joints */

	printf("test_lamb_young_mesh: PASS (vtx=%u idx=%u wool=%u skin=%u gloss=%u blend=%u h=%.3fm)\n",
	       mesh.vtx_count, mesh.idx_count,
	       mat_counts[0], mat_counts[1], mat_counts[2], blended_count, mesh.max_z);

	/* Smooth-coated ungulates (horse/cow/pig) must NOT shade torso as wool */
	creature_dna_t horse = creature_dna_for_species(CREATURE_SPECIES_HORSE, 7);
	mob_build_mesh(&horse, &st_adult, &mesh);
	assert_watertight_and_outward(&mesh);
	uint32_t horse_wool = 0, horse_skin = 0;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].mat_id == MOB_MAT_WOOL) horse_wool++;
		if (mesh.vtx[i].mat_id == MOB_MAT_SKIN) horse_skin++;
	}
	assert(horse_wool == 0);
	assert(horse_skin > 400);
	printf("test_ungulate_generalized: PASS (horse vtx=%u wool=%u skin=%u h=%.3fm)\n",
	       mesh.vtx_count, horse_wool, horse_skin, mesh.max_z);

	/* Rebuild lamb for animation tests */
	mob_build_mesh(&lamb, &st_lamb, &mesh);

	/* Test Phase 4 hierarchical FK & LBS animation across idle, graze, trot, canter, hop, swim, slope */
	static mob_vtx3d_t posed_vtx[16384];
	mob_pose3d_t pose;

	/* Zero-param pose preserves exact identity */
	mob_pose_identity(&pose, mesh.skel.count);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed_vtx);
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		assert(fabsf(posed_vtx[i].x - mesh.vtx[i].x) < 1e-5f);
		assert(fabsf(posed_vtx[i].y - mesh.vtx[i].y) < 1e-5f);
		assert(fabsf(posed_vtx[i].z - mesh.vtx[i].z) < 1e-5f);
	}

	/* Walk/trot: front-left leg swings visibly forward/backward vs bind pose */
	mob_anim_params_t p_trot = {
		.gait_phase = 1.2f, .speed_norm = 0.60f, .turn_rate = 1.5f,
		.anim_sec = 2.0f, .slope_pitch = 0.18f, .slope_roll = -0.10f
	};
	mob_eval_pose(lamb.archetype, &mesh.skel, &p_trot, &pose);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed_vtx);
	float max_leg_disp = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		float nlen = sqrtf(posed_vtx[i].nx * posed_vtx[i].nx +
		                   posed_vtx[i].ny * posed_vtx[i].ny +
		                   posed_vtx[i].nz * posed_vtx[i].nz);
		assert(fabsf(nlen - 1.0f) < 0.02f);
		if (mesh.vtx[i].bone_idx == MOB_BONE_LEG_FL_LO) {
			float dy = fabsf(posed_vtx[i].y - mesh.vtx[i].y);
			if (dy > max_leg_disp) max_leg_disp = dy;
		}
	}
	assert(max_leg_disp > 0.03f);

	/* Hop lifts entire mesh cleanly above ground */
	mob_anim_params_t p_hop = {
		.speed_norm = 0.7f, .hop_z = 0.28f, .hop_vel = 1.4f, .anim_sec = 3.0f
	};
	mob_eval_pose(lamb.archetype, &mesh.skel, &p_hop, &pose);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed_vtx);
	float min_hop_z = 1e9f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (posed_vtx[i].z < min_hop_z) min_hop_z = posed_vtx[i].z;
	}
	assert(min_hop_z > 0.15f);

	/* Idle graze dips snout lower than alert idle */
	mob_anim_params_t p_alert = { .idle_sec = 0.5f, .anim_sec = 1.0f };
	mob_anim_params_t p_graze = { .idle_sec = 6.0f, .anim_sec = 1.0f };
	mob_eval_pose(lamb.archetype, &mesh.skel, &p_alert, &pose);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed_vtx);
	float snout_z_alert = 0.0f;
	uint32_t snout_n = 0;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_BONE_SNOUT) { snout_z_alert += posed_vtx[i].z; snout_n++; }
	}
	snout_z_alert /= (float)snout_n;

	mob_eval_pose(lamb.archetype, &mesh.skel, &p_graze, &pose);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed_vtx);
	float snout_z_graze = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_BONE_SNOUT) snout_z_graze += posed_vtx[i].z;
	}
	snout_z_graze /= (float)snout_n;
	assert(snout_z_graze < snout_z_alert - 0.08f);

	/* Canter & swim poses remain orthonormal with unit normals */
	mob_anim_params_t p_canter = { .gait_phase = 2.4f, .speed_norm = 1.0f, .anim_sec = 4.0f };
	mob_eval_pose(lamb.archetype, &mesh.skel, &p_canter, &pose);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);

	mob_anim_params_t p_swim = { .speed_norm = 0.4f, .in_water = 1, .anim_sec = 5.0f, .interact_t = 0.5f };
	mob_eval_pose(lamb.archetype, &mesh.skel, &p_swim, &pose);
	assert_pose_orthonormal(&pose, MOB_UNGULATE_BONE_COUNT);

	printf("test_lamb_anim: PASS (leg_disp=%.3fm hop_min_z=%.3fm graze_drop=%.3fm)\n",
	       max_leg_disp, min_hop_z, snout_z_alert - snout_z_graze);

	/* Test adult sheep (taller, horns grown, still watertight) */
	mob_build_mesh(&lamb, &st_adult, &mesh);
	assert_watertight_and_outward(&mesh);
	assert(fabsf(mesh.min_z) < 1e-5f);
	assert(mesh.max_z >= 0.65f && mesh.max_z <= 0.98f);
	printf("test_lamb_adult_mesh: PASS (vtx=%u idx=%u h=%.3fm len=%.3fm w=%.3fm)\n",
	       mesh.vtx_count, mesh.idx_count, mesh.max_z,
	       mesh.max_y - mesh.min_y, mesh.max_x - mesh.min_x);
}

static void
test_mobs_dsv_piscine_and_avian(void)
{
	static const char *fish_names[] = {
		"goldfish", "salmon", "tuna", "koifish",
		"dolphin", "shark", "moonfish", "rainbowfish"
	};
	static const char *bird_names[] = {
		"icebird", "parrot", "swallow", "woodpecker", "sparrow", "owl"
	};

	static mob_vtx3d_t vtx[16384], posed[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };
	mob_pose3d_t pose;

	/* Verify all 8 fish species from mobs.dsv */
	for (uint32_t f = 0; f < sizeof(fish_names) / sizeof(fish_names[0]); f++) {
		creature_dna_t dna;
		creature_state_t st;
		int matched = creature_dna_from_name(fish_names[f], 100u + f, &dna, &st);
		assert(matched == 1);
		assert(dna.archetype == CREATURE_ARCH_PISCINE);

		mob_build_mesh(&dna, &st, &mesh);
		assert_watertight_and_outward(&mesh);
		assert(mesh.skel.count == MOB_PISCINE_BONE_COUNT);
		assert(fabsf(mesh.min_z) < 1e-5f);
		assert(fabsf(mesh.min_x + mesh.max_x) < 1e-4f);
		assert(fabsf(mesh.min_y + mesh.max_y) < 1e-4f);

		mob_anim_params_t swim = { .speed_norm = 0.75f, .turn_rate = 0.8f, .anim_sec = 0.42f, .in_water = 1 };
		mob_eval_pose(dna.archetype, &mesh.skel, &swim, &pose);
		assert_pose_orthonormal(&pose, MOB_PISCINE_BONE_COUNT);
		mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed);

		/* Tail caudal fin must show clear lateral S-wave displacement */
		float max_tail_dx = 0.0f;
		for (uint32_t i = 0; i < mesh.vtx_count; i++) {
			if (mesh.vtx[i].bone_idx == MOB_FISH_CAUDAL_UP) {
				float dx = fabsf(posed[i].x - mesh.vtx[i].x);
				if (dx > max_tail_dx) max_tail_dx = dx;
			}
		}
		assert(max_tail_dx > 0.01f);
	}
	printf("test_piscine_all_8_species: PASS (watertight + S-wave swim verified)\n");

	/* Verify all 6 bird species from mobs.dsv */
	for (uint32_t b = 0; b < sizeof(bird_names) / sizeof(bird_names[0]); b++) {
		creature_dna_t dna;
		creature_state_t st;
		int matched = creature_dna_from_name(bird_names[b], 200u + b, &dna, &st);
		assert(matched == 1);
		assert(dna.archetype == CREATURE_ARCH_AVIAN);

		mob_build_mesh(&dna, &st, &mesh);
		assert_watertight_and_outward(&mesh);
		assert(mesh.skel.count == MOB_AVIAN_BONE_COUNT);
		assert(fabsf(mesh.min_z) < 1e-5f);
		assert(fabsf(mesh.min_x + mesh.max_x) < 1e-4f);

		/* Airborne wingbeat vs perched wing fold */
		mob_anim_params_t fly = { .speed_norm = 0.85f, .hop_z = 0.6f, .anim_sec = 0.20f };
		mob_eval_pose(dna.archetype, &mesh.skel, &fly, &pose);
		assert_pose_orthonormal(&pose, MOB_AVIAN_BONE_COUNT);
		mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed);
		float fly_span_x = 0.0f;
		for (uint32_t i = 0; i < mesh.vtx_count; i++) {
			if (fabsf(posed[i].x) > fly_span_x) fly_span_x = fabsf(posed[i].x);
		}

		mob_anim_params_t perch = { .speed_norm = 0.0f, .hop_z = 0.0f, .anim_sec = 1.0f };
		mob_eval_pose(dna.archetype, &mesh.skel, &perch, &pose);
		assert_pose_orthonormal(&pose, MOB_AVIAN_BONE_COUNT);
		mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed);
		float perch_span_x = 0.0f;
		for (uint32_t i = 0; i < mesh.vtx_count; i++) {
			if (fabsf(posed[i].x) > perch_span_x) perch_span_x = fabsf(posed[i].x);
		}
		assert(perch_span_x < fly_span_x * 0.72f);
	}
	/* Verify piscine & avian meshes are 100% live-palette-driven (VBO identical across palettes) */
	{
		static mob_vtx3d_t vtx_a[16384], vtx_b[16384];
		static uint16_t idx_a[98304], idx_b[98304];
		mob_mesh3d_t ma = { .vtx = vtx_a, .idx = idx_a, .max_vtx = 16384, .max_idx = 98304 };
		mob_mesh3d_t mb = { .vtx = vtx_b, .idx = idx_b, .max_vtx = 16384, .max_idx = 98304 };
		const char *pair[2] = { "salmon", "parrot" };
		for (int k = 0; k < 2; k++) {
			creature_dna_t d0, d1;
			creature_state_t s0;
			assert(creature_dna_from_name(pair[k], 500u + (uint32_t)k, &d0, &s0) == 1);
			d1 = d0;
			d1.palette[0] = 0x112233FFu;
			d1.palette[1] = 0x445566FFu;
			d1.palette[2] = 0x778899FFu;
			d1.palette[3] = 0xAABBCCFFu;
			mob_build_mesh(&d0, &s0, &ma);
			mob_build_mesh(&d1, &s0, &mb);
			assert(ma.vtx_count == mb.vtx_count && ma.idx_count == mb.idx_count);
			assert(memcmp(ma.vtx, mb.vtx, ma.vtx_count * sizeof(mob_vtx3d_t)) == 0);
			uint32_t ventral_n = 0;
			for (uint32_t i = 0; i < ma.vtx_count; i++) {
				if (ma.vtx[i].pal_slot >= MOB_PAL_VENTRAL_BASE) ventral_n++;
			}
			assert(ventral_n > 20);
		}
	}
	printf("test_avian_all_6_species: PASS (watertight + flight flap & perched fold verified)\n");
}

static void
test_biped_human_and_dna_resolution(void)
{
	static mob_vtx3d_t vtx[16384], posed[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };
	mob_pose3d_t pose;

	/* 1. Default human: watertight, outward CCW, grounded, ~1.55-1.95 m tall, 21 bones */
	creature_dna_t h0 = creature_dna_human_default(101u);
	creature_state_t st = { .age = 0.55f, .weight = 0.50f, .coat_state = 0, .seed = 101u };
	assert(h0.archetype == CREATURE_ARCH_BIPED);
	assert(h0.species == CREATURE_SPECIES_HUMAN);

	mob_build_mesh(&h0, &st, &mesh);
	assert_watertight_and_outward(&mesh);
	assert(mesh.skel.count == MOB_BIPED_BONE_COUNT);
	assert(fabsf(mesh.min_z) < 1e-5f);
	assert(mesh.max_z >= 1.50f && mesh.max_z <= 1.98f);
	assert(fabsf(mesh.min_x + mesh.max_x) < 1e-4f);
	assert(fabsf(mesh.min_y + mesh.max_y) < 1e-4f);

	uint32_t mats[MOB_MAT_COUNT] = { 0 };
	uint32_t pal_used[MOB_PAL_COUNT] = { 0 };
	uint32_t cutout_hair = 0u;
	uint32_t body_skin_tiles = 0u;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		mats[mesh.vtx[i].mat_id]++;
		pal_used[mesh.vtx[i].pal_slot]++;
		if (mesh.vtx[i].uv_tile == MOB_TILE_SKIN)
			body_skin_tiles++;
		if (mesh.vtx[i].bone_idx >= MOB_BIPED_CLAVICLE_L && mesh.vtx[i].bone_idx <= MOB_BIPED_HAND_R)
			assert(mesh.vtx[i].uv_tile != MOB_TILE_FACE);
		if ((mesh.vtx[i].surf_flags & (MOB_SURF_CUTOUT | MOB_SURF_ANISO_V)) ==
		    (MOB_SURF_CUTOUT | MOB_SURF_ANISO_V) &&
		    mesh.vtx[i].uv_tile == MOB_TILE_HAIR_CARD) {
			cutout_hair++;
		}
	}
	assert(body_skin_tiles > 40u);
	assert(mats[MOB_MAT_SKIN] > 60);
	assert(mats[MOB_MAT_HAIR] > 20);
	assert(cutout_hair >= 120u);
	assert(mats[MOB_MAT_CLOTH] > 60);
	assert(mats[MOB_MAT_LEATHER] > 20);
	assert(mats[MOB_MAT_GLOSS] > 16);
	assert(pal_used[MOB_PAL_PRIMARY] > 40);
	assert(pal_used[MOB_PAL_SECONDARY] > 20);
	assert(pal_used[MOB_PAL_ACCENT] > 40);

	/* 2. Armored + cloaked + bearded + helmeted variant: METAL material present, watertight,
	 *    and vertical capsule lateral basis keeps chest & cloak wider along X than deep along Y */
	creature_dna_t knight = h0;
	knight.arch.biped.garment_top    = 2; /* armor cuirass */
	knight.arch.biped.garment_bottom = 1; /* robe/skirt */
	knight.arch.biped.headgear       = 2; /* helm */
	knight.arch.biped.beard_style    = 2; /* full beard */
	knight.arch.biped.cloak_len      = 2; /* long cloak */
	mob_build_mesh(&knight, &st, &mesh);
	assert_watertight_and_outward(&mesh);
	uint32_t metal_n = 0;
	float ch_x0 = 1e9f, ch_x1 = -1e9f, ch_y0 = 1e9f, ch_y1 = -1e9f;
	float cl_x0 = 1e9f, cl_x1 = -1e9f, cl_y0 = 1e9f, cl_y1 = -1e9f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		const mob_vtx3d_t *v = &mesh.vtx[i];
		if (v->mat_id == MOB_MAT_METAL) metal_n++;
		if (v->bone_idx == MOB_BIPED_CHEST) {
			if (v->x < ch_x0) ch_x0 = v->x;
			if (v->x > ch_x1) ch_x1 = v->x;
			if (v->y < ch_y0) ch_y0 = v->y;
			if (v->y > ch_y1) ch_y1 = v->y;
		} else if (v->bone_idx == MOB_BIPED_CLOAK) {
			if (v->x < cl_x0) cl_x0 = v->x;
			if (v->x > cl_x1) cl_x1 = v->x;
			if (v->y < cl_y0) cl_y0 = v->y;
			if (v->y > cl_y1) cl_y1 = v->y;
		}
	}
	assert(metal_n > 60);
	assert((ch_x1 - ch_x0) > (ch_y1 - ch_y0) * 1.25f);
	assert((cl_x1 - cl_x0) > (cl_y1 - cl_y0) * 2.00f);

	/* 3. Structural geom_hash: invariant to palette & seed, sensitive to geometry changes;
	 *    different non-zero seeds produce diverse human palettes automatically */
	creature_dna_t h1 = creature_dna_human_default(9999u);
	assert(creature_dna_geom_hash(&h0, &st) == creature_dna_geom_hash(&h1, &st));
	assert(h0.palette[0] != h1.palette[0] || h0.palette[2] != h1.palette[2]);
	assert(creature_dna_geom_hash(&h0, &st) != creature_dna_geom_hash(&knight, &st));

	/* 4. Non-fragile entity resolution: player named "Sparrow" must NOT turn into a bird */
	creature_dna_t rdna;
	creature_state_t rst;
	int matched_sparrow_player = creature_dna_resolve_entity("", "Sparrow", 1, 77u, &rdna, &rst);
	assert(matched_sparrow_player == 0);
	assert(rdna.species != CREATURE_SPECIES_SPARROW);
	assert(rdna.archetype != CREATURE_ARCH_AVIAN);

	/* Explicit art token overrides name for any actor (including players) */
	int matched_human_art = creature_dna_resolve_entity("entity/human/1.jpeg", "Sparrow", 1, 77u, &rdna, &rst);
	assert(matched_human_art == 1);
	assert(rdna.species == CREATURE_SPECIES_HUMAN);
	assert(rdna.archetype == CREATURE_ARCH_BIPED);

	int matched_shark_art = creature_dna_resolve_entity("entity/shark/2.png", "Bob", 1, 88u, &rdna, &rst);
	assert(matched_shark_art == 1);
	assert(rdna.species == CREATURE_SPECIES_SHARK);
	assert(rdna.archetype == CREATURE_ARCH_PISCINE);

	/* Non-player NPC with empty art still resolves cleanly by species name */
	int matched_owl_npc = creature_dna_resolve_entity("", "Owl", 0, 55u, &rdna, &rst);
	assert(matched_owl_npc == 1);
	assert(rdna.species == CREATURE_SPECIES_OWL);
	assert(rdna.archetype == CREATURE_ARCH_AVIAN);

	/* 5. Biped FK poses across all locomotion & action states */
	mob_build_mesh(&h0, &st, &mesh);

	mob_anim_params_t p_walk = {
		.gait_phase = 1.1f, .speed_norm = 0.55f, .turn_rate = 0.8f,
		.anim_sec = 1.5f, .look_yaw = 0.35f, .look_pitch = -0.15f
	};
	mob_eval_pose(h0.archetype, &mesh.skel, &p_walk, &pose);
	assert_pose_orthonormal(&pose, MOB_BIPED_BONE_COUNT);
	mob_skin_mesh(mesh.vtx, mesh.vtx_count, &pose, posed);

	float max_leg_dy = 0.0f, max_arm_dy = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		float dy = fabsf(posed[i].y - mesh.vtx[i].y);
		if (mesh.vtx[i].bone_idx == MOB_BIPED_LEG_L_LO && dy > max_leg_dy) max_leg_dy = dy;
		if (mesh.vtx[i].bone_idx == MOB_BIPED_ARM_R_LO && dy > max_arm_dy) max_arm_dy = dy;
	}
	assert(max_leg_dy > 0.08f);
	assert(max_arm_dy > 0.04f);

	/* Right-hand swing displaces hand socket strongly */
	mob_anim_params_t p_swing = {
		.anim_sec = 2.0f, .action_id = MOB_ACT_SWING, .action_phase = 0.32f
	};
	mob_eval_pose(h0.archetype, &mesh.skel, &p_swing, &pose);
	assert_pose_orthonormal(&pose, MOB_BIPED_BONE_COUNT);
	const mob_bone_t *hr = &mesh.skel.bones[MOB_BIPED_HAND_R];
	const float *hm = pose.m[MOB_BIPED_HAND_R];
	float hx = hm[0] * hr->tx + hm[1] * hr->ty + hm[2]  * hr->tz + hm[3];
	float hy = hm[4] * hr->tx + hm[5] * hr->ty + hm[6]  * hr->tz + hm[7];
	float hz = hm[8] * hr->tx + hm[9] * hr->ty + hm[10] * hr->tz + hm[11];
	float hand_disp = sqrtf((hx - hr->tx) * (hx - hr->tx) +
	                        (hy - hr->ty) * (hy - hr->ty) +
	                        (hz - hr->tz) * (hz - hr->tz));
	assert(hand_disp > 0.35f);

	/* Verify all other biped modes remain strictly SO(3) orthonormal */
	static const mob_anim_params_t modes[] = {
		{ .speed_norm = 1.0f, .gait_phase = 2.1f, .anim_sec = 3.0f }, /* sprint */
		{ .speed_norm = 0.6f, .hop_z = 0.4f, .hop_vel = 2.2f, .anim_sec = 3.1f }, /* jump */
		{ .speed_norm = 0.4f, .in_water = 1, .anim_sec = 4.0f }, /* swim */
		{ .anim_sec = 5.0f, .action_id = MOB_ACT_USE,    .action_phase = 0.5f },
		{ .anim_sec = 5.1f, .action_id = MOB_ACT_SIT,    .action_phase = 0.5f },
		{ .anim_sec = 5.2f, .action_id = MOB_ACT_CROUCH, .action_phase = 0.5f },
		{ .anim_sec = 5.3f, .action_id = MOB_ACT_EMOTE,  .action_phase = 0.5f },
		{ .anim_sec = 5.4f, .action_id = MOB_ACT_DOWNED, .action_phase = 0.5f }
	};
	for (uint32_t k = 0; k < sizeof(modes) / sizeof(modes[0]); k++) {
		mob_eval_pose(h0.archetype, &mesh.skel, &modes[k], &pose);
		assert_pose_orthonormal(&pose, MOB_BIPED_BONE_COUNT);
	}

	printf("test_biped_human: PASS (vtx=%u idx=%u h=%.3fm metal=%u leg_dy=%.3fm arm_dy=%.3fm swing=%.3fm)\n",
	       mesh.vtx_count, mesh.idx_count, mesh.max_z, metal_n, max_leg_dy, max_arm_dy, hand_disp);
}

static void
test_universal_ontogeny_and_faces(void)
{
	static mob_vtx3d_t vtx[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	/* 1. Human 5-stage ontogeny: Baby -> Child -> Youth -> Adult -> Elder */
	creature_dna_t bearded = creature_dna_human_default(303u);
	bearded.arch.biped.beard_style = 2;
	bearded.arch.biped.hair_style  = 0; /* bald except brows + beard */

	static const float ages[5] = { 0.05f, 0.22f, 0.42f, 0.58f, 0.90f };
	float heights[5] = { 0 };
	float head_ratios[5] = { 0 };
	float head_y[5] = { 0 };
	uint32_t hair_vtx[5] = { 0 };
	uint32_t hashes[5] = { 0 };

	for (int s = 0; s < 5; s++) {
		creature_state_t st = { .age = ages[s], .weight = 0.50f, .coat_state = 0, .seed = 303u };
		assert(creature_age_bucket(ages[s]) == (uint8_t)s);
		hashes[s] = creature_dna_geom_hash(&bearded, &st);
		mob_build_mesh(&bearded, &st, &mesh);
		assert_watertight_and_outward(&mesh);
		assert(fabsf(mesh.min_z) < 1e-5f);
		heights[s] = mesh.max_z;
		const mob_bone_t *hb = &mesh.skel.bones[MOB_BIPED_HEAD];
		head_ratios[s] = (hb->tz - hb->hz) / heights[s];
		head_y[s] = hb->hy;
		for (uint32_t i = 0; i < mesh.vtx_count; i++) {
			if (mesh.vtx[i].mat_id == MOB_MAT_HAIR) hair_vtx[s]++;
		}
	}
	/* All 5 age stages produce distinct geometry hashes */
	for (int a = 0; a < 5; a++)
		for (int b = a + 1; b < 5; b++)
			assert(hashes[a] != hashes[b]);
	/* Monotonic growth Baby < Child < Youth < Adult, slight elder compression */
	assert(heights[0] < heights[1] && heights[1] < heights[2] && heights[2] < heights[3]);
	assert(heights[0] < heights[3] * 0.68f);
	/* Baby head-to-body ratio is markedly larger than adult */
	assert(head_ratios[0] > head_ratios[3] * 1.35f);
	/* Adult grows full beard; baby has only eyebrows (no beard) */
	assert(hair_vtx[3] > hair_vtx[0] + 100u);
	/* Elder develops forward kyphosis head posture vs adult */
	assert(head_y[4] > head_y[3] + 0.01f);

	/* 2. WoW-style facial variation: elf ears + wide jaw vs default */
	creature_dna_t base_face = creature_dna_human_default(404u);
	creature_dna_t elf_face  = base_face;
	elf_face.arch.biped.face.ear_point = 1.0f;
	elf_face.arch.biped.face.jaw_width = 0.95f;
	creature_state_t st_ad = { .age = 0.55f, .weight = 0.50f, .seed = 404u };
	assert(creature_dna_geom_hash(&base_face, &st_ad) != creature_dna_geom_hash(&elf_face, &st_ad));
	mob_build_mesh(&base_face, &st_ad, &mesh);
	assert_watertight_and_outward(&mesh);
	float base_head_x = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_BIPED_HEAD && fabsf(mesh.vtx[i].x) > base_head_x)
			base_head_x = fabsf(mesh.vtx[i].x);
	}
	mob_build_mesh(&elf_face, &st_ad, &mesh);
	assert_watertight_and_outward(&mesh);
	float elf_head_x = 0.0f;
	for (uint32_t i = 0; i < mesh.vtx_count; i++) {
		if (mesh.vtx[i].bone_idx == MOB_BIPED_HEAD && fabsf(mesh.vtx[i].x) > elf_head_x)
			elf_head_x = fabsf(mesh.vtx[i].x);
	}
	assert(elf_head_x > base_head_x + 0.015f);

	/* 3. Universal baby -> adult -> elder across horse, salmon, owl */
	static const uint8_t sp_list[3] = {
		CREATURE_SPECIES_HORSE, CREATURE_SPECIES_SALMON, CREATURE_SPECIES_OWL
	};
	for (int k = 0; k < 3; k++) {
		creature_dna_t dna = creature_dna_for_species(sp_list[k], 700u + (uint32_t)k);
		creature_state_t sb = { .age = 0.05f, .weight = 0.5f, .seed = 1u };
		creature_state_t sa = { .age = 0.58f, .weight = 0.5f, .seed = 1u };
		creature_state_t se = { .age = 0.92f, .weight = 0.5f, .seed = 1u };
		mob_build_mesh(&dna, &sb, &mesh);
		assert_watertight_and_outward(&mesh);
		float hb_z = mesh.max_z;
		mob_build_mesh(&dna, &sa, &mesh);
		assert_watertight_and_outward(&mesh);
		float ha_z = mesh.max_z;
		mob_build_mesh(&dna, &se, &mesh);
		assert_watertight_and_outward(&mesh);
		assert(hb_z < ha_z * 0.85f);
	}

	printf("test_universal_ontogeny_and_faces: PASS (human h=[%.2f,%.2f,%.2f,%.2f,%.2f] head_r=%.2f->%.2f ear_x=%.3f->%.3f)\n",
	       heights[0], heights[1], heights[2], heights[3], heights[4],
	       head_ratios[0], head_ratios[3], base_head_x, elf_head_x);
}

static void
test_carnivore_all_4_species(void)
{
	static mob_vtx3d_t vtx[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	static const char *const names[4] = { "Timber Wolf", "Red Fox", "Grizzly Bear", "Wild Cat" };
	static const uint8_t sps[4] = {
		CREATURE_SPECIES_WOLF, CREATURE_SPECIES_FOX, CREATURE_SPECIES_BEAR, CREATURE_SPECIES_CAT
	};
	for (int i = 0; i < 4; i++) {
		creature_dna_t d;
		creature_state_t st;
		assert(creature_dna_from_name(names[i], 300u + (uint32_t)i, &d, &st) == 1);
		assert(d.archetype == CREATURE_ARCH_QUAD_CARNIVORE);
		assert(d.species == sps[i]);

		mob_build_mesh(&d, &st, &mesh);
		assert_watertight_and_outward(&mesh);
		assert(mesh.vtx_count > 1500u && mesh.vtx_count < 14000u);
		assert(fabsf(mesh.min_z) < 1e-5f);
		/* Zero horns on carnivores */
		assert(mesh.skel.bones[MOB_BONE_HORN_L].r0 == 0.0f);
		/* Digitigrade hock sweep on wolf/fox/cat */
		if (d.species != CREATURE_SPECIES_BEAR) {
			assert(mesh.skel.bones[MOB_BONE_LEG_BL_LO].hy < mesh.skel.bones[MOB_BONE_LEG_BL_UP].hy - 0.02f);
		}
		if (d.coat_density > 0.62f) {
			uint32_t fur_v = 0u;
			for (uint32_t vi = 0; vi < mesh.vtx_count; vi++) {
				if (mesh.vtx[vi].surf_flags & MOB_SURF_FUR_SHELL) fur_v++;
			}
			assert(fur_v > 200u);
		}
	}
	printf("test_carnivore_all_4_species: PASS (wolf/fox/bear/cat watertight + paws + digitigrade + fur shells)\n");
}

static void
test_mob_metric_scales_all_species(void)
{
	static mob_vtx3d_t vtx[16384];
	static uint16_t idx[98304];
	mob_mesh3d_t mesh = { .vtx = vtx, .idx = idx, .max_vtx = 16384, .max_idx = 98304 };

	/* Anchor reference: Adult Human ~1.69 m */
	creature_dna_t hd = creature_dna_for_species(CREATURE_SPECIES_HUMAN, 42u);
	creature_state_t hst = { .age = 0.60f, .weight = 0.60f, .coat_state = 0, .seed = 42u };
	mob_build_mesh(&hd, &hst, &mesh);
	float human_h = mesh.max_z - mesh.min_z;
	assert(human_h >= 1.55f && human_h <= 1.85f);

	static const struct {
		const char *label;
		uint8_t     sp;
		float       age;
		float       min_m;
		float       max_m;
		int         axis; /* 0 = height (Z), 1 = length (Y), 2 = wingspan (X) */
	} checks[] = {
		{ "Lamb",        CREATURE_SPECIES_LAMB,        0.15f, 0.35f, 0.55f, 0 },
		{ "Sheep",       CREATURE_SPECIES_SHEEP,       0.65f, 0.72f, 1.05f, 0 },
		{ "Pig",         CREATURE_SPECIES_PIG,         0.55f, 0.58f, 0.85f, 0 },
		{ "Cow",         CREATURE_SPECIES_COW,         0.65f, 1.30f, 1.75f, 0 },
		{ "Horse",       CREATURE_SPECIES_HORSE,       0.65f, 1.85f, 2.45f, 0 },
		{ "Wolf",        CREATURE_SPECIES_WOLF,        0.60f, 0.70f, 0.98f, 0 },
		{ "Bear",        CREATURE_SPECIES_BEAR,        0.65f, 1.10f, 1.42f, 0 },
		{ "Fox",         CREATURE_SPECIES_FOX,         0.55f, 0.35f, 0.52f, 0 },
		{ "Cat",         CREATURE_SPECIES_CAT,         0.55f, 0.22f, 0.36f, 0 },
		{ "Sparrow",     CREATURE_SPECIES_SPARROW,     0.50f, 0.16f, 0.30f, 2 },
		{ "Swallow",     CREATURE_SPECIES_SWALLOW,     0.55f, 0.26f, 0.42f, 2 },
		{ "Woodpecker",  CREATURE_SPECIES_WOODPECKER,  0.55f, 0.30f, 0.48f, 2 },
		{ "Parrot",      CREATURE_SPECIES_PARROT,      0.55f, 0.45f, 0.75f, 2 },
		{ "Owl",         CREATURE_SPECIES_OWL,         0.65f, 0.85f, 1.35f, 2 },
		{ "Goldfish",    CREATURE_SPECIES_GOLDFISH,    0.55f, 0.10f, 0.22f, 1 },
		{ "Rainbowfish", CREATURE_SPECIES_RAINBOWFISH, 0.55f, 0.09f, 0.21f, 1 },
		{ "Salmon",      CREATURE_SPECIES_SALMON,      0.60f, 0.65f, 1.10f, 1 },
		{ "Shark",       CREATURE_SPECIES_SHARK,       0.70f, 2.50f, 4.50f, 1 },
	};

	for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++) {
		creature_dna_t d = creature_dna_for_species(checks[i].sp, 100u + (uint32_t)i);
		creature_state_t st = { .age = checks[i].age, .weight = 0.60f, .coat_state = 0, .seed = 100u + (uint32_t)i };
		mob_build_mesh(&d, &st, &mesh);
		float m = (checks[i].axis == 0) ? (mesh.max_z - mesh.min_z)
		        : ((checks[i].axis == 1) ? (mesh.max_y - mesh.min_y)
		                                 : (mesh.max_x - mesh.min_x));
		if (m < checks[i].min_m || m > checks[i].max_m) {
			fprintf(stderr, "FAIL metric scale %s: got %.3f m, expected [%.3f, %.3f] m\n",
			        checks[i].label, m, checks[i].min_m, checks[i].max_m);
			assert(0);
		}
	}

	/* Verify Panther resolves to big-cat stature (> 2x housecat) */
	creature_dna_t cat_d, pan_d;
	creature_state_t cat_s, pan_s;
	assert(creature_dna_from_name("Wild Cat", 77u, &cat_d, &cat_s) == 1);
	assert(creature_dna_from_name("Black Panther", 77u, &pan_d, &pan_s) == 1);
	mob_build_mesh(&cat_d, &cat_s, &mesh);
	float cat_h = mesh.max_z - mesh.min_z;
	mob_build_mesh(&pan_d, &pan_s, &mesh);
	float pan_h = mesh.max_z - mesh.min_z;
	assert(pan_h > cat_h * 2.0f && pan_h >= 0.62f && pan_h <= 0.90f);

	printf("test_mob_metric_scales_all_species: PASS (human=%.2fm, cat=%.2fm, panther=%.2fm, 18 species calibrated)\n",
	       human_h, cat_h, pan_h);
}

int
main(void)
{
	test_lamb_aging_and_mesh();
	test_mobs_dsv_piscine_and_avian();
	test_biped_human_and_dna_resolution();
	test_universal_ontogeny_and_faces();
	test_carnivore_all_4_species();
	test_mob_metric_scales_all_species();
	return 0;
}
