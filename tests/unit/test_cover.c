#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <nd/cover.h>
#include <nd/plant.h>
#include <nd/stone.h>
#include <nd/seven-world.h>

static nd_cover_input_t make_base_input(void)
{
	nd_cover_input_t in;
	memset(&in, 0, sizeof(in));
	in.elev_above_water = 400.0f;
	in.slope            = 0.04f;
	in.convexity        = 0.0f;
	in.sea_temp         = 45.0f;
	in.climate_temp     = 44.0f;
	in.rain_norm        = 0.65f;
	in.snowline_z       = 94500.0f;
	in.canopy_noise     = 0.70f;
	in.rock_noise       = 0.50f;
	in.bio              = BIOME_TEMPERATE_SEASONAL_FOREST;
	return in;
}

static void assert_in_01(float v, const char *name)
{
	if (!(v >= 0.0f && v <= 1.0f)) {
		fprintf(stderr, "FAIL: %s = %.6f out of [0,1]\n", name, (double)v);
		exit(1);
	}
}

int main(void)
{
	/* 1. Underwater invariant */
	{
		nd_cover_input_t in = make_base_input();
		in.elev_above_water = -120.0f;
		nd_cover_sample_t s = nd_cover_eval(&in);
		assert(s.canopy == 0.0f);
		assert(s.understory == 0.0f);
		assert(s.forest_floor == 0.0f);
		assert(s.talus == 0.0f);
		assert(s.outcrop == 0.0f);
		assert(s.cobble == 0.0f);

		/* Shallow nearshore seabed carries modest cobble bar */
		in.elev_above_water = -2.0f;
		in.rock_noise = 0.85f;
		s = nd_cover_eval(&in);
		assert(s.canopy == 0.0f && s.understory == 0.0f);
		assert(s.cobble > 0.25f && s.rockiness > 0.20f);
		printf("PASS: Underwater & shallow cobble invariants\n");
	}

	/* 2. Light competition invariant: canopy up => understory down, forest_floor up */
	{
		float prev_can = -1.0f, prev_und = 2.0f, prev_flr = -1.0f;
		for (int i = 0; i <= 10; i++) {
			nd_cover_input_t in = make_base_input();
			in.canopy_noise = (float)i * 0.1f;
			nd_cover_sample_t s = nd_cover_eval(&in);
			assert_in_01(s.canopy, "canopy");
			assert_in_01(s.understory, "understory");
			assert_in_01(s.forest_floor, "forest_floor");
			assert(s.canopy >= prev_can - 1e-6f);
			assert(s.understory <= prev_und + 1e-6f);
			assert(s.forest_floor >= prev_flr - 1e-6f);
			prev_can = s.canopy;
			prev_und = s.understory;
			prev_flr = s.forest_floor;
		}
		/* Open glade vs closed forest stand contrast */
		nd_cover_input_t glade = make_base_input();
		glade.canopy_noise = 0.08f;
		nd_cover_sample_t sg = nd_cover_eval(&glade);
		nd_cover_input_t woods = make_base_input();
		woods.canopy_noise = 0.85f;
		nd_cover_sample_t sw = nd_cover_eval(&woods);
		assert(sg.canopy < 0.05f && sg.understory > 0.90f && sg.forest_floor < 0.05f);
		assert(sw.canopy > 0.90f && sw.understory < 0.20f && sw.forest_floor > 0.90f);
		printf("PASS: Light competition invariant (glade: can=%.2f und=%.2f flr=%.2f | woods: can=%.2f und=%.2f flr=%.2f)\n",
		       (double)sg.canopy, (double)sg.understory, (double)sg.forest_floor,
		       (double)sw.canopy, (double)sw.understory, (double)sw.forest_floor);
	}

	/* 3. Geomorphic mineral separation: flat meadow vs talus toe vs convex ridge vs rocky shore */
	{
		/* Flat deep-soil meadow: zero unnatural lawn boulders */
		nd_cover_input_t flat = make_base_input();
		flat.slope = 0.03f;
		flat.convexity = 0.0f;
		flat.rock_noise = 0.95f; /* even max noise shouldn't spawn flat-lawn boulders */
		nd_cover_sample_t sf = nd_cover_eval(&flat);
		assert(sf.talus == 0.0f && sf.outcrop == 0.0f && sf.cobble == 0.0f && sf.rockiness == 0.0f);

		/* Concave foot-of-slope talus apron */
		nd_cover_input_t tal = make_base_input();
		tal.slope = 0.42f;
		tal.convexity = -0.60f;
		tal.rock_noise = 0.75f;
		nd_cover_sample_t st = nd_cover_eval(&tal);
		assert(st.talus > 0.55f && st.rockiness >= st.talus);
		assert(st.understory < 0.15f); /* scree suppresses grass */

		/* Convex rocky ridge outcrop */
		nd_cover_input_t ridge = make_base_input();
		ridge.slope = 0.28f;
		ridge.convexity = 0.65f;
		ridge.rock_noise = 0.75f;
		nd_cover_sample_t sr = nd_cover_eval(&ridge);
		assert(sr.outcrop > 0.60f && sr.rockiness >= sr.outcrop);

		/* Rocky shoreline cobble bar */
		nd_cover_input_t shore = make_base_input();
		shore.elev_above_water = 2.5f;
		shore.slope = 0.12f;
		shore.rock_noise = 0.78f;
		nd_cover_sample_t sh = nd_cover_eval(&shore);
		assert(sh.cobble > 0.70f && sh.rockiness > 0.55f);

		/* Volcanic province has strong bedrock exposure even on mild slope */
		nd_cover_input_t volc = make_base_input();
		volc.bio = BIOME_VOLCANIC;
		volc.slope = 0.08f;
		volc.rock_noise = 0.80f;
		nd_cover_sample_t sv = nd_cover_eval(&volc);
		assert(sv.outcrop > 0.50f && sv.canopy < 0.10f && sv.understory < 0.05f);
		printf("PASS: Geomorphic mineral separation (flat=%.2f talus=%.2f ridge=%.2f shore=%.2f volc=%.2f)\n",
		       (double)sf.rockiness, (double)st.talus, (double)sr.outcrop,
		       (double)sh.cobble, (double)sv.outcrop);
	}

	/* 4. Climate treeline, desert aridity, and alpine krummholz */
	{
		nd_cover_input_t arid = make_base_input();
		arid.rain_norm = 0.05f;
		arid.canopy_noise = 0.95f;
		nd_cover_sample_t sa = nd_cover_eval(&arid);
		assert(sa.canopy == 0.0f && sa.understory == 0.0f);

		/* Subalpine timberline tapers canopy and stunts krummholz */
		nd_cover_input_t sub = make_base_input();
		sub.elev_above_water = sub.snowline_z * 0.70f;
		sub.climate_temp = -10.0f;
		nd_cover_sample_t ss = nd_cover_eval(&sub);
		assert(ss.canopy > 0.05f && ss.canopy < 0.55f);
		assert(ss.krummholz >= 0.35f && ss.krummholz < 0.85f);

		/* High alpine summit above snowline: zero trees, strong outcrop */
		nd_cover_input_t peak = make_base_input();
		peak.elev_above_water = peak.snowline_z * 1.10f;
		peak.climate_temp = -45.0f;
		peak.rock_noise = 0.80f;
		nd_cover_sample_t sp = nd_cover_eval(&peak);
		assert(sp.canopy == 0.0f && sp.understory == 0.0f && sp.outcrop > 0.40f);
		printf("PASS: Climate treeline, aridity & krummholz tapering\n");
	}

	/* 5. Planetary chaff_surf torus periodicity & packing across planet_bits = 16, 18, 20, 22, 23 */
	{
		static const uint8_t bits_list[5] = { 16u, 18u, 20u, 22u, 23u };
		for (int bi = 0; bi < 5; bi++) {
			uint8_t b = bits_list[bi];
			nd_field_set_planet_bits(b);
			int32_t world_w = (int32_t)(5u << (21u + (unsigned)(b - 16u)));
			int32_t world_h = (int32_t)(4u << (21u + (unsigned)(b - 16u)));
			const nd_cover_surfs_t *cs = nd_cover_get_surfaces(0u);
			assert(cs->valid == 1u);

			/* Exact torus periodicity for both canopy_surf and rock_surf */
			int32_t xs[3] = { 12345, -77777, 1000003 };
			int32_t ys[3] = { -54321, 88888, -2000007 };
			for (int k = 0; k < 3; k++) {
				chaff_eval_t c0 = chaff_surf_eval_i32(&cs->canopy_surf, xs[k], ys[k], 0.0f);
				chaff_eval_t cx = chaff_surf_eval_i32(&cs->canopy_surf, xs[k] + world_w, ys[k], 0.0f);
				chaff_eval_t cy = chaff_surf_eval_i32(&cs->canopy_surf, xs[k], ys[k] + world_h, 0.0f);
				assert(fabsf(c0.val - cx.val) < 1e-5f);
				assert(fabsf(c0.val - cy.val) < 1e-5f);

				chaff_eval_t r0 = chaff_surf_eval_i32(&cs->rock_surf, xs[k], ys[k], 0.0f);
				chaff_eval_t rx = chaff_surf_eval_i32(&cs->rock_surf, xs[k] + world_w, ys[k], 0.0f);
				chaff_eval_t ry = chaff_surf_eval_i32(&cs->rock_surf, xs[k], ys[k] + world_h, 0.0f);
				assert(fabsf(r0.val - rx.val) < 1e-5f);
				assert(fabsf(r0.val - ry.val) < 1e-5f);
			}
		}
		nd_field_set_planet_bits(16u);

		/* Full end-to-end nd_cover_sample + packed round-trip */
		nd_cover_sample_t sc = nd_cover_sample(0u, 32000, -48000, 0.0f);
		assert_in_01(sc.canopy, "sc.canopy");
		assert_in_01(sc.understory, "sc.understory");
		assert_in_01(sc.forest_floor, "sc.forest_floor");
		assert_in_01(sc.rockiness, "sc.rockiness");
		assert(sc.krummholz >= 0.35f && sc.krummholz <= 1.0f);

		nd_cover_packed_t pk = nd_cover_pack(&sc);
		assert(fabsf((float)pk.canopy_u8 / 255.0f - sc.canopy) <= (0.5f / 255.0f + 1e-5f));
		assert(fabsf((float)pk.rock_u8 / 255.0f - sc.rockiness) <= (0.5f / 255.0f + 1e-5f));
		assert(fabsf((float)pk.talus_u8 / 255.0f - sc.talus) <= (0.5f / 255.0f + 1e-5f));
		assert(fabsf((float)pk.cobble_u8 / 255.0f - sc.cobble) <= (0.5f / 255.0f + 1e-5f));
		printf("PASS: Torus periodicity (b=16..23) & 4-byte packed round-trip verified\n");

		/* 5b. All-zoom non-flatline invariant: canopy_surf must keep strong spatial contrast
		 *     from walking scale (step=0) through orbital macro chunks (step=130,000 wu). */
		{
			static const float steps[5] = { 0.0f, 500.0f, 4000.0f, 32000.0f, 130000.0f };
			const nd_cover_surfs_t *cs = nd_cover_get_surfaces(0u);
			float stds[5];
			for (int si = 0; si < 5; si++) {
				double sum = 0.0, sum2 = 0.0;
				float mn = 10.0f, mx = -10.0f;
				int n = 0;
				for (int gy = 0; gy < 16; gy++) {
					for (int gx = 0; gx < 16; gx++) {
						int32_t wx = gx * 417313 + 11111;
						int32_t wy = gy * 389177 + 22222;
						chaff_eval_t e = chaff_surf_eval_i32(&cs->canopy_surf, wx, wy, steps[si]);
						float v = nd_cover_clamp01(0.5f + e.val);
						if (v < mn) mn = v;
						if (v > mx) mx = v;
						sum += (double)v;
						sum2 += (double)v * (double)v;
						n++;
					}
				}
				double mean = sum / (double)n;
				double var = (sum2 / (double)n) - mean * mean;
				stds[si] = (float)sqrt(var > 0.0 ? var : 0.0);
				assert(stds[si] >= 0.08f);
				assert((mx - mn) >= 0.30f);
			}
			printf("PASS: All-zoom canopy_surf non-flatline verified (std: 0=%.3f 500=%.3f 4k=%.3f 32k=%.3f 130k=%.3f)\n",
			       (double)stds[0], (double)stds[1], (double)stds[2], (double)stds[3], (double)stds[4]);
		}
	}

	/* 6. Phase 2: Geomorphic stone placement contrast (nd_stone_eval_cover) */
	{
		int flat_rooms = 0, flat_boulders = 0;
		int talus_rooms = 0, talus_boulders = 0, talus_clusters = 0;
		int cobble_rooms = 0, cobble_boulders = 0, cobble_stones = 0;

		for (uint32_t i = 0; i < 1000u; i++) {
			uint32_t he = 0x80000000u | ((i * 2654435761u + 17u) & 0x7FFFFFFFu);
			uint32_t w  = (i * 2246822519u + 31u) & 0x3FFFFFFFu;
			uint32_t tm = i * 3266489917u + 73u;
			stone_tile_t sd;
			int cnt;

			/* Flat deep-soil meadow: near-zero rocks, zero monolith boulders */
			nd_stone_eval_cover(&sd, he, w, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 0u, 0u, 0u, NULL);
			cnt = 0;
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_stone_slot_glyph(&sd, s, &g, &fg)) {
					cnt++;
					if (g == 'O') flat_boulders++;
				}
			}
			if (cnt > 0) flat_rooms++;

			/* Steep concave talus apron: abundant rocks, boulders & multi-slot clusters */
			nd_stone_eval_cover(&sd, he, w, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 210u, 185u, 0u, NULL);
			cnt = 0;
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_stone_slot_glyph(&sd, s, &g, &fg)) {
					cnt++;
					if (g == 'O') talus_boulders++;
				}
			}
			if (cnt > 0) talus_rooms++;
			if (cnt >= 2) talus_clusters++;

			/* Rocky riparian cobble bar: pebbles/rocks, zero monolith boulders */
			nd_stone_eval_cover(&sd, he, w, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 180u, 0u, 210u, NULL);
			cnt = 0;
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_stone_slot_glyph(&sd, s, &g, &fg)) {
					cnt++;
					if (g == 'O') cobble_boulders++;
					if (g == '*' || g == 'o') cobble_stones++;
				}
			}
			if (cnt > 0) cobble_rooms++;
		}
		assert(flat_rooms <= 20 && flat_boulders == 0);
		assert(talus_rooms >= 450 && talus_boulders >= 100 && talus_clusters >= 450);
		assert(cobble_rooms >= 300 && cobble_stones >= 300 && cobble_boulders == 0);
		printf("PASS: nd_stone_eval_cover geomorphic contrast (flat=%d/1000 O=%d | talus=%d/1000 O=%d cl=%d | cobble=%d/1000 O=%d)\n",
		       flat_rooms, flat_boulders, talus_rooms, talus_boulders, talus_clusters,
		       cobble_rooms, cobble_boulders);
	}

	/* 7. Phase 2: Canopy-driven flora & light-competition contrast (nd_plant_eval_cover) */
	{
		int glade_trees = 0, glade_herbs = 0;
		int woods_trees = 0, woods_herbs = 0;
		int scree_herbs = 0;

		for (uint32_t i = 0; i < 600u; i++) {
			uint32_t he = 0x80000000u | ((i * 2654435761u + 101u) & 0x7FFFFFFFu);
			uint32_t w  = (i * 2246822519u + 211u) & 0x3FFFFFFFu;
			uint32_t tm = i * 3266489917u + 307u;
			plant_tile_t pd;

			/* Sunlit glade (canopy=0, rock=0): zero overstory trees, herbs allowed */
			nd_plant_eval_cover(&pd, he, w, 0u, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 48, 360u, 0u, 0u, NULL);
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_plant_slot_glyph(&pd, s, &g, &fg)) {
					unsigned pid = pd.id[s];
					if (pid < ND_PLANT_MAX && s_nd_plant_specs[pid].crown_w > 0u)
						glade_trees++;
					else
						glade_herbs++;
				}
			}

			/* Closed canopy stand (canopy=230, rock=0): abundant overstory trees */
			nd_plant_eval_cover(&pd, he, w, 0u, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 48, 360u, 230u, 0u, NULL);
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_plant_slot_glyph(&pd, s, &g, &fg)) {
					unsigned pid = pd.id[s];
					if (pid < ND_PLANT_MAX && s_nd_plant_specs[pid].crown_w > 0u)
						woods_trees++;
					else
						woods_herbs++;
				}
			}

			/* Heavy talus scree (canopy=0, rock=220): suppresses ground herbs */
			nd_plant_eval_cover(&pd, he, w, 0u, BIOME_TEMPERATE_SEASONAL_FOREST, tm, 48, 360u, 0u, 220u, NULL);
			for (unsigned s = 0; s < 3u; s++) {
				uint8_t g = 0, fg = 0;
				if (nd_plant_slot_glyph(&pd, s, &g, &fg))
					scree_herbs++;
			}
		}
		assert(glade_trees == 0);
		assert(woods_trees >= 350);
		assert(woods_herbs < glade_herbs);
		assert(scree_herbs < glade_herbs);
		printf("PASS: nd_plant_eval_cover canopy & scree contrast (glade T=%d h=%d | woods T=%d h=%d | scree h=%d)\n",
		       glade_trees, glade_herbs, woods_trees, woods_herbs, scree_herbs);
	}

	/* 8. Phase 2: Virgin tile synthesis parity & mineral clustering */
	{
		ndw_tile_t mt;
		memset(&mt, 0, sizeof(mt));
		mt.biome = BIOME_TEMPERATE_SEASONAL_FOREST;
		mt.exits = NDW_EXIT_N | NDW_EXIT_S | NDW_EXIT_E | NDW_EXIT_W;
		mt.glyph[0] = 'O';
		mt.glyph[1] = '*';
		mt.glyph[2] = 'o';
		ndw_rect_t clear = { NDW_CLEAR_X0, NDW_CLEAR_Y0, NDW_CLEAR_X1, NDW_CLEAR_Y1 };
		int clustered_hits = 0;
		for (int k = 0; k < 40; k++) {
			int16_t p[4] = { (int16_t)(k * 17 - 300), (int16_t)(k * 13 + 90), 0, 0 };
			ndw_obj_t obs[NDW_MAX_OBJ];
			int n = ndw_tile_objects(&mt, p, 0, obs);
			assert(n == 3);
			int bx = -1, by = -1, sx = -1, sy = -1;
			for (int i = 0; i < n; i++) {
				ndw_rect_t ri = ndw_obj_rect(&obs[i]);
				assert(!ndw_rect_hit(&ri, &clear));
				if (obs[i].kind == NDW_K_BOULDER) { bx = obs[i].x; by = obs[i].y; }
				if (obs[i].kind == NDW_K_STONE)   { sx = obs[i].x; sy = obs[i].y; }
				for (int j = i + 1; j < n; j++) {
					if (obs[i].hw && obs[j].hw) {
						ndw_rect_t rj = ndw_obj_rect(&obs[j]);
						assert(!ndw_rect_hit(&ri, &rj));
					}
				}
			}
			int dx = sx - bx, dy = sy - by;
			if (dx * dx + dy * dy <= 42 * 42)
				clustered_hits++;
		}
		assert(clustered_hits >= 25);
		printf("PASS: Mineral clustering around primary boulder verified (%d/40 tiles within 42u, NDW_CLEAR intact)\n",
		       clustered_hits);
	}

	printf("=== ALL ND COVER FIELD TESTS PASSED ===\n");
	return 0;
}
