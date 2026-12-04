/*
 * nd_seven_meadow.c — Living Meadow Ecology, Cover Hints, Trail Weights & Tuft Evaluators.
 */

#include "nd_seven_internal.h"

static inline float meadow_noise_2d(float wx, float wy, float scale, uint32_t seed)
{
	float inv_s = 1.0f / scale;
	float px = wx * inv_s;
	float py = wy * inv_s;
	int32_t ix = (int32_t)floorf(px);
	int32_t iy = (int32_t)floorf(py);
	float fx = px - (float)ix;
	float fy = py - (float)iy;
	float ux = fx * fx * (3.0f - 2.0f * fx);
	float uy = fy * fy * (3.0f - 2.0f * fy);
	float v00 = (float)(meadow_hash32(ix,     iy,     seed) & 0xFFFFu) * (1.0f / 65535.0f);
	float v10 = (float)(meadow_hash32(ix + 1, iy,     seed) & 0xFFFFu) * (1.0f / 65535.0f);
	float v01 = (float)(meadow_hash32(ix,     iy + 1, seed) & 0xFFFFu) * (1.0f / 65535.0f);
	float v11 = (float)(meadow_hash32(ix + 1, iy + 1, seed) & 0xFFFFu) * (1.0f / 65535.0f);
	float a = v00 + (v10 - v00) * ux;
	float b = v01 + (v11 - v01) * ux;
	return a + (b - a) * uy;
}

nd_cover_sample_t
seven_eval_cover_hint(uint16_t world, int32_t wx, int32_t wy,
                      float elev_z, float water_level, float slope_mag,
                      unsigned biome)
{
	const nd_cover_surfs_t *cs = nd_cover_get_surfaces(world);
	chaff_eval_t cn = chaff_surf_eval_i32(&cs->canopy_surf, wx, wy, 0.0f);
	chaff_eval_t rn = chaff_surf_eval_i32(&cs->rock_surf, wx, wy, 0.0f);

	float sea_t = 28.0f;
	float rain_norm = 0.48f;
	if (biome == 8u || biome == 9u || biome == 11u ||
	    biome == 12u || biome == 13u || biome == 16u || biome == 17u) {
		sea_t = (biome == 8u || biome == 9u) ? 24.0f : 32.0f;
		rain_norm = (biome == 13u || biome == 17u) ? 0.85f : 0.72f;
	} else if (biome == 2u || biome == 3u || biome == 4u ||
	           biome == 7u || biome == 10u || biome == 15u) {
		sea_t = (biome == 2u || biome == 3u) ? 14.0f : 22.0f;
		rain_norm = (biome == 7u) ? 0.18f : 0.24f;
	} else if (biome == 6u || biome == 14u) {
		sea_t = 40.0f;
		rain_norm = 0.06f;
	} else if (biome == 5u) {
		sea_t = 26.0f;
		rain_norm = 0.78f;
	}

	float snow_z = nd_field_get_planet_scale().snowline_base_wu;
	if (snow_z < 1550.0f)
		snow_z = 1550.0f;
	float elev_rel = elev_z - water_level;
	float lapse_rel = (elev_rel > 0.0f) ? elev_rel : 0.0f;
	float climate_temp = sea_t - 81.0f * (lapse_rel / snow_z);

	nd_cover_input_t cin;
	cin.elev_above_water = elev_rel;
	cin.slope            = (slope_mag > 0.0f) ? slope_mag : 0.0f;
	cin.convexity        = 0.0f;
	cin.sea_temp         = sea_t;
	cin.climate_temp     = climate_temp;
	cin.rain_norm        = rain_norm;
	cin.snowline_z       = snow_z;
	cin.canopy_noise     = nd_cover_clamp01(0.5f + cn.val);
	cin.rock_noise       = nd_cover_clamp01(0.5f + rn.val);
	cin.bio              = (uint8_t)(biome <= 255u ? biome : 10u);
	return nd_cover_eval(&cin);
}

float nd_seven_eval_grove_ecology(int32_t wx, int32_t wy,
                                  float elev_z, float water_level, float slope_mag,
                                  unsigned biome, float *out_krummholz_scale)
{
	int cur_w = nd_seven_get_world();
	uint16_t world = (cur_w > 0) ? (uint16_t)cur_w : 0u;
	nd_cover_sample_t cov = seven_eval_cover_hint(world, wx, wy, elev_z, water_level, slope_mag, biome);
	if (out_krummholz_scale)
		*out_krummholz_scale = cov.krummholz;
	return cov.canopy;
}

int meadow_lookup_rect(int zone, unsigned biome, uint32_t h, nd_seven_sprite_rect_t *out_rect)
{
	if (!out_rect)
		return 0;
	if (zone == ND_MEADOW_REED) {
		int rk = (h & 1u) ? NDB_REED_2 : NDB_REED_1;
		return nd_seven_botanical_rect(rk, out_rect);
	}
	if (zone == ND_MEADOW_WILDFLOWER) {
		if (biome == 3u) {
			/* Alpine meadow: crisp white-pink & golden subalpine blooms */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_PINK : NDS_DECOR_YEL2];
			return 1;
		}
		if (biome == 4u) {
			/* Mediterranean garrigue: warm lavender-pink & sun-gold wild herbs */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_PINK : NDS_DECOR_ORG];
			return 1;
		}
		if (biome == 5u) {
			/* Wetland / fen: marsh marigold yellow blooms */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_YEL : NDS_DECOR_YEL2];
			return 1;
		}
		if (biome == 7u) {
			/* Cool shrubland / steppe: pale yellow & lavender-pink scrub blooms */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_YEL2 : NDS_DECOR_PINK];
			return 1;
		}
		if (biome == 15u) {
			/* Savannah: warm sun-baked golden & amber blooms */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_ORG : NDS_DECOR_YEL];
			return 1;
		}
		if (biome == 8u || biome == 9u || biome == 13u) {
			/* Coniferous, Boreal & Temperate rainforests: delicate woodland blooms */
			*out_rect = nd_seven_sprite_rects[(h & 1u) ? NDS_DECOR_YEL2 : NDS_DECOR_PINK];
			return 1;
		}
		if (biome == 16u) {
			/* Tropical seasonal / monsoon forest: synchronized golden, amber & magenta blooms */
			static const int tsf_flowers[4] = {
				NDS_DECOR_YEL, NDS_DECOR_ORG, NDS_DECOR_ORG, NDS_DECOR_PINK
			};
			*out_rect = nd_seven_sprite_rects[tsf_flowers[h & 3u]];
			return 1;
		}
		if (biome == 17u) {
			/* Tropical rainforest: vibrant orchid-pink & gold blossoms */
			static const int rf_flowers[4] = {
				NDS_DECOR_PINK, NDS_DECOR_PINK, NDS_DECOR_ORG, NDS_DECOR_YEL
			};
			*out_rect = nd_seven_sprite_rects[rf_flowers[h & 3u]];
			return 1;
		}
		static const int flowers[4] = {
			NDS_DECOR_YEL, NDS_DECOR_YEL2, NDS_DECOR_ORG, NDS_DECOR_PINK
		};
		*out_rect = nd_seven_sprite_rects[flowers[h & 3u]];
		return 1;
	}
	if (zone == ND_MEADOW_UNDERSTORY) {
		int uk = (h & 1u) ? NDB_GRASS_TUFT_1 : NDB_GRASS_TUFT_3;
		return nd_seven_botanical_rect(uk, out_rect);
	}
	if (zone == ND_MEADOW_TALL_GRASS) {
		int tk = (h & 1u) ? NDB_TALL_GRASS_2 : NDB_TALL_GRASS_1;
		return nd_seven_botanical_rect(tk, out_rect);
	}
	if (zone == ND_MEADOW_GRASS) {
		return nd_seven_botanical_rect(NDB_GRASS_TUFT_1 + (int)(h % 3u), out_rect);
	}
	return 0;
}

uint32_t meadow_biome_tint(unsigned biome, int zone, uint32_t h, uint8_t alpha)
{
	(void)zone;
	uint32_t rgb = 0xFAFFF400u;
	uint32_t idx = h & 3u;
	if (biome == 2u) {
		/* Tundra: frosted sage, lichen & russet sedge */
		static const uint32_t tundra_tints[4] = {
			0xB8BEAA00u, 0xC4B89E00u, 0xAEB6A400u, 0xBAB49C00u
		};
		rgb = tundra_tints[idx];
	} else if (biome == 3u) {
		/* Alpine meadow: rich subalpine olive-emerald turf */
		static const uint32_t alpine_tints[4] = {
			0x8EB87800u, 0x84AE7000u, 0x98C08000u, 0x7CA66A00u
		};
		rgb = alpine_tints[idx];
	} else if (biome == 4u) {
		/* Mediterranean garrigue: warm olive-sage & sun-cured thyme */
		static const uint32_t med_tints[4] = {
			0xB89E6A00u, 0xAE966400u, 0xC2A67000u, 0xA48E5E00u
		};
		rgb = med_tints[idx];
	} else if (biome == 5u) {
		/* Wetland / fen: deep lush marsh sedge & olive-moss */
		static const uint32_t wetland_tints[4] = {
			0x628E5C00u, 0x5A845600u, 0x6A986400u, 0x527A4E00u
		};
		rgb = wetland_tints[idx];
	} else if (biome == 6u || biome == 14u) {
		/* Cold desert (6) & Desert (14): parched straw, weathered sage & dry bunchgrass */
		static const uint32_t desert_tints[4] = {
			0xC8AC7400u, 0xBEA46E00u, 0xD0B47C00u, 0xB49C6800u
		};
		rgb = desert_tints[idx];
	} else if (biome == 7u) {
		/* Cool shrubland: dusty sagebrush-grey, cool olive-ochre & dry steppe bunchgrass */
		static const uint32_t shrub_tints[4] = {
			0xA6A07A00u, 0xB0A27600u, 0x9C987400u, 0xAA9A7000u
		};
		rgb = shrub_tints[idx];
	} else if (biome == 15u) {
		/* Savannah: sun-cured golden-ochre & warm straw */
		static const uint32_t savanna_tints[4] = {
			0xD4A25800u, 0xCA985200u, 0xDCAA6000u, 0xC08E4A00u
		};
		rgb = savanna_tints[idx];
	} else if (biome == 8u || biome == 9u) {
		/* Coniferous & Boreal forest: deep spruce moss & warm olive-pine */
		static const uint32_t boreal_tints[4] = {
			0x607E4E00u, 0x58764800u, 0x6A885600u, 0x526E4400u
		};
		rgb = boreal_tints[idx];
	} else if (biome == 11u) {
		/* Open Woodland: rich sunlit clover & grounded olive-emerald */
		static const uint32_t woodland_tints[4] = {
			0x7E9C5400u, 0x86A05200u, 0x76944E00u, 0x8EA25000u
		};
		rgb = woodland_tints[idx];
	} else if (biome == 12u) {
		/* Temperate seasonal forest: warm olive-moss & russet leaf-litter accents */
		static const uint32_t temp_seasonal_tints[4] = {
			0x989A5C00u, 0xA4905600u, 0x8E945800u, 0xAA885000u
		};
		rgb = temp_seasonal_tints[idx];
	} else if (biome == 13u) {
		/* Temperate rainforest: deep misty Pacific-Northwest fern & moss-olive */
		static const uint32_t temp_rf_tints[4] = {
			0x64925400u, 0x5C884C00u, 0x6E9C5C00u, 0x547E4600u
		};
		rgb = temp_rf_tints[idx];
	} else if (biome == 16u) {
		/* Tropical seasonal / monsoon forest: grounded olive-emerald & warm dry-season ochre */
		static const uint32_t monsoon_tints[4] = {
			0x86944C00u, 0x948E4800u, 0x7A904A00u, 0x9C864400u
		};
		rgb = monsoon_tints[idx];
	} else if (biome == 17u) {
		/* Tropical rainforest: deep saturated equatorial jungle chlorophyll */
		static const uint32_t jungle_tints[4] = {
			0x60984800u, 0x588E4200u, 0x6AA25000u, 0x52843E00u
		};
		rgb = jungle_tints[idx];
	} else {
		/* Temperate grassland (10) & default: grounded sunlit meadow olive-green */
		static const uint32_t meadow_tints[4] = {
			0x88A45600u, 0x7E9A5000u, 0x92AC5E00u, 0x76904800u
		};
		rgb = meadow_tints[idx];
	}

	if (zone == ND_MEADOW_UNDERSTORY) {
		uint32_t r = (((rgb >> 24) & 0xFFu) * 218u) >> 8u;
		uint32_t g = (((rgb >> 16) & 0xFFu) * 228u) >> 8u;
		uint32_t b = (((rgb >>  8) & 0xFFu) * 214u) >> 8u;
		rgb = (r << 24) | (g << 16) | (b << 8);
	}
	return rgb | (uint32_t)alpha;
}

/* Position-invariant ground-cover painter's order helper:
 * Never culls (returns 1) and never shrinks (*io_scale unchanged) grass tufts near the Lamb.
 * Instead, ground-rooted tufts use a constant position-invariant painter's sort offset (-8.5f,
 * matching the 9px hoof-to-center offset LAMB_FOOT_Y - LAMB_AY = 25 - 16) so tufts rooted north
 * of the Lamb's hooves sort behind the Lamb without ever jumping or shrinking as the Lamb walks,
 * while 3D vertex trampling flattens blades directly underfoot. */
int nd_seven_eval_meadow_lamb_occlusion(float wx_f, float wy_f,
                                        float lwx_f, float lwy_f,
                                        float *io_sort_y, float *io_scale)
{
	(void)wx_f;
	(void)lwx_f;
	(void)lwy_f;
	(void)io_scale;
	if (io_sort_y)
		*io_sort_y = wy_f;
	return 1;
}

static inline float seven_smoothstep(float e0, float e1, float x)
{
	float t = (x - e0) / (e1 - e0);
	if (t < 0.0f) t = 0.0f;
	if (t > 1.0f) t = 1.0f;
	return t * t * (3.0f - 2.0f * t);
}

float nd_seven_eval_trail_weight(float wx, float wy, float slope_mag)
{
	if (slope_mag >= 0.40f)
		return 0.0f;
	float u1 = wx * 0.0042f + wy * 0.0029f
	         + 0.85f * sinf(wy * 0.0061f - wx * 0.0033f)
	         + 0.40f * cosf(wx * 0.0117f + wy * 0.0089f);
	float u2 = wx * -0.0031f + wy * 0.0046f
	         + 0.80f * sinf(wx * 0.0057f + wy * 0.0037f)
	         + 0.38f * cosf(wy * 0.0109f - wx * 0.0083f);
	float d1 = fabsf(sinf(u1));
	float d2 = fabsf(sinf(u2));
	float g1 = seven_smoothstep(0.15f, 0.55f, sinf(wx * 0.0011f - wy * 0.0014f + 0.6f));
	float g2 = seven_smoothstep(0.20f, 0.60f, cosf(wx * 0.0013f + wy * 0.0009f - 0.4f));
	float t1 = (1.0f - seven_smoothstep(0.038f, 0.095f, d1)) * g1;
	float t2 = (1.0f - seven_smoothstep(0.035f, 0.088f, d2)) * g2;
	float t = (t1 > t2) ? t1 : t2;
	if (t > 1.0f) t = 1.0f;
	return t * (1.0f - seven_smoothstep(0.20f, 0.40f, slope_mag));
}

int nd_seven_eval_meadow_area(int32_t wx, int32_t wy,
                              float elev_z, float water_level, float slope_mag,
                              unsigned biome, float near_tree_dist_sq,
                              int *out_zone, float *out_scale, int *out_flip)
{
	if (out_zone) *out_zone = ND_MEADOW_NONE;
	if (out_scale) *out_scale = 1.0f;
	if (out_flip) *out_flip = 0;

	/* 1. Strict anti-submersion: never spawn meadow flora in or under water */
	float elev_above_water = elev_z - water_level;
	if (elev_above_water <= 0.10f)
		return 0;

	/* 2. Substrate check: vegetated grass/forest/savanna biomes (or tundra sedge), or sparse arid bunchgrass */
	ndw_ground_t g = ndw_biome_style(biome);
	int is_arid = (g.kind == NDW_G_SAND || biome == 6u || biome == 14u);
	if (g.kind != NDW_G_GRASS && g.kind != NDW_G_TUNDRA && !is_arid)
		return 0;

	/* 3. Suppress flora on sheer cliff faces or directly inside a large tree trunk (r < 9 units) */
	if (slope_mag >= 0.58f)
		return 0;
	if (near_tree_dist_sq >= 0.0f && near_tree_dist_sq < 81.0f)
		return 0;

	uint32_t h = meadow_hash32(wx, wy, 0x4D454144u);
	if (out_flip)
		*out_flip = (int)((h >> 7u) & 1u);

	float slope_pen = 0.0f;
	if (slope_mag > 0.20f) {
		slope_pen = (slope_mag - 0.20f) * 1.80f;
		if (slope_pen > 0.70f)
			slope_pen = 0.70f;
	}

	float wx_f = (float)wx;
	float wy_f = (float)wy;

	/* 4. Littoral shoreline reed & cattail stands (0.10 < Z - W < 1.45 on gentle banks, or < 1.85 in wetlands) */
	float reed_ceil = (biome == 5u) ? 1.85f : 1.45f;
	if (elev_above_water < reed_ceil && g.kind == NDW_G_GRASS && slope_mag < 0.24f) {
		float reed_macro = meadow_noise_2d(wx_f, wy_f, 96.0f, 0x52454544u);
		float reed_fine  = meadow_noise_2d(wx_f, wy_f, 28.0f, 0x52454545u);
		float shore_prox = 1.0f - (elev_above_water * (1.0f / reed_ceil));
		float reed_env   = 0.58f * reed_macro + 0.27f * reed_fine + 0.22f * shore_prox - slope_pen;
		float reed_thresh = (biome == 5u) ? 0.36f : 0.42f;
		if (reed_env > reed_thresh) {
			float rt = (reed_env - reed_thresh) * (1.0f / 0.55f);
			if (rt > 1.0f) rt = 1.0f;
			if (out_zone) *out_zone = ND_MEADOW_REED;
			if (out_scale) *out_scale = 0.48f + 0.16f * rt;
			return 1;
		}
		if (biome != 5u)
			return 0;
	}

	/* Synchronized winding footpath/trail breakup: clear beaten dirt track core, lush edge shoulders */
	float trail_w = (elev_above_water > 1.2f) ? nd_seven_eval_trail_weight(wx_f, wy_f, slope_mag) : 0.0f;
	if (trail_w > 0.42f)
		return 0;
	int on_trail_shoulder = (trail_w > 0.08f);

	/* 5. Tree canopy drip-line understory (81 <= d^2 < 576, i.e. 9..24 units from trunk) */
	float grove_val = nd_seven_eval_grove_ecology(wx, wy, elev_z, water_level, slope_mag, biome, NULL);
	if (near_tree_dist_sq >= 81.0f && near_tree_dist_sq < 576.0f) {
		if (is_arid && elev_above_water > 1.85f)
			return 0;
		float u_macro = meadow_noise_2d(wx_f, wy_f, 48.0f, 0x554E4452u);
		float u_fine  = meadow_noise_2d(wx_f, wy_f, 20.0f, 0x554E4432u);
		float u_env   = 0.62f * u_macro + 0.38f * u_fine + (grove_val - 0.45f) * 0.14f - slope_pen;
		float u_thresh = is_arid ? 0.52f : 0.34f;
		if (u_env > u_thresh) {
			if (out_zone) *out_zone = ND_MEADOW_UNDERSTORY;
			if (out_scale) *out_scale = (is_arid ? 0.28f : 0.38f) + 0.14f * u_env;
			return 1;
		}
		return 0;
	}

	/* 6. Domain-warped multi-octave meadow noise + land moisture/topography coupling */
	float warp_x = (meadow_noise_2d(wx_f, wy_f, 96.0f, 0x57415250u) - 0.5f) * 44.0f;
	float warp_y = (meadow_noise_2d(wx_f, wy_f, 96.0f, 0x57415251u) - 0.5f) * 44.0f;

	float n_macro = meadow_noise_2d(wx_f + warp_x, wy_f + warp_y, 176.0f, 0x464C4F52u);
	float n_meso  = meadow_noise_2d(wx_f - warp_y * 0.5f, wy_f + warp_x * 0.5f, 64.0f, 0x4D454132u);
	float n_fine  = meadow_noise_2d(wx_f, wy_f, 24.0f, 0x4D454133u);
	float n_clump = meadow_noise_2d(wx_f, wy_f, 42.0f, 0x434C4D50u);
	float noise_env = 0.50f * n_macro + 0.30f * n_meso + 0.12f * n_fine + 0.08f * n_clump;

	/* Fertile moist lowland basins & gentle plains boost meadow formation */
	float moist_t = 1.0f - ((elev_above_water - 1.85f) * (1.0f / 14.15f));
	if (moist_t < 0.0f) moist_t = 0.0f;
	if (moist_t > 1.0f) moist_t = 1.0f;
	float flat_factor = 1.0f - (slope_mag * 2.5f);
	if (flat_factor < 0.25f) flat_factor = 0.25f;
	float moisture_bonus = 0.16f * moist_t * flat_factor;

	/* High dry wind-swept ridges thin out meadow coverage */
	float ridge_pen = 0.0f;
	if (elev_above_water > 22.0f) {
		ridge_pen = (elev_above_water - 22.0f) * (0.35f / 18.0f);
		if (ridge_pen > 0.35f)
			ridge_pen = 0.35f;
	}

	/* Biome-coupled fertility multiplier & structural profile */
	float bio_mult = 1.0f;
	float base_sc  = 0.40f;
	float span_sc  = 0.22f;
	if (is_arid) {
		/* Deserts (6, 14): sparse xerophytic bunchgrass restricted to low oasis margins */
		bio_mult = 0.52f;
		base_sc  = 0.26f;
		span_sc  = 0.12f;
	} else if (g.kind == NDW_G_TUNDRA) {
		/* Tundra (2): sparse rocky/mossy hardy sedge */
		bio_mult = 0.54f;
		base_sc  = 0.28f;
		span_sc  = 0.14f;
	} else if (biome == 3u) {
		/* Alpine meadow (3): crisp, flower-dotted short subalpine turf */
		bio_mult = 0.96f;
		base_sc  = 0.35f;
		span_sc  = 0.16f;
	} else if (biome == 4u) {
		/* Mediterranean garrigue (4): warm aromatic herb & scrub tufts */
		bio_mult = 0.88f;
		base_sc  = 0.37f;
		span_sc  = 0.18f;
	} else if (biome == 5u) {
		/* Wetland / fen (5): dense waterlogged marsh sedge & rushes */
		bio_mult = 1.12f;
		base_sc  = 0.43f;
		span_sc  = 0.22f;
	} else if (biome == 7u) {
		/* Cool shrubland (7): compact, wind-hardy sagebrush & steppe bunchgrass */
		bio_mult = 0.68f;
		base_sc  = 0.32f;
		span_sc  = 0.16f;
	} else if (biome == 15u) {
		/* Savannah (15): sun-baked tall golden C4 grass stands */
		bio_mult = 0.94f;
		base_sc  = 0.42f;
		span_sc  = 0.24f;
	} else if (biome == 8u || biome == 9u) {
		/* Coniferous (8) & Boreal (9) forests: mossy forest-floor turf & ferns */
		bio_mult = 0.72f;
		base_sc  = 0.34f;
		span_sc  = 0.14f;
	} else if (biome == 13u) {
		/* Temperate rainforest (13): lush fern & mossy old-growth floor */
		bio_mult = 1.10f;
		base_sc  = 0.40f;
		span_sc  = 0.18f;
	} else if (biome == 16u) {
		/* Tropical seasonal / monsoon forest (16): sunlit tangled bamboo & tall monsoon grass */
		bio_mult = 1.12f;
		base_sc  = 0.44f;
		span_sc  = 0.24f;
	} else if (biome == 17u) {
		/* Tropical rainforest (17): dense equatorial jungle groundcover */
		bio_mult = 1.16f;
		base_sc  = 0.44f;
		span_sc  = 0.22f;
	}

	int is_woodland = (biome == 8u || biome == 9u || biome == 11u || biome == 12u ||
	                   biome == 13u || biome == 16u || biome == 17u);
	float duff_glade = (is_woodland && !is_arid && grove_val > 0.72f)
	                 ? (grove_val - 0.72f) * 0.24f
	                 : 0.0f;

	float fertility = bio_mult * (noise_env + moisture_bonus - ridge_pen - slope_pen - duff_glade);
	if (on_trail_shoulder && !is_arid && g.kind != NDW_G_TUNDRA)
		fertility += 0.04f;

	/* Lowered bare-ground cutoff (0.18) builds a lush interlocking groundcover carpet in fertile biomes */
	if (is_arid) {
		/* Arid clumping: suppress grass tufts on open desert sand dunes; allow only near oasis water */
		if (elev_above_water > 1.35f || fertility <= 0.40f || ((h >> 12u) & 7u) > 0u)
			return 0;
	} else if (fertility <= 0.18f) {
		return 0;
	}

	float thresh = is_arid ? 0.40f : 0.18f;
	float core_t = (fertility - thresh) * (1.0f / 0.52f);
	if (core_t < 0.0f)
		core_t = 0.0f;
	if (core_t > 1.0f)
		core_t = 1.0f;

	/* Natural outer meadow margin breakups so patches fray organically while keeping dense cores full */
	if (!is_arid && core_t < 0.14f && ((h >> 14u) & 3u) == 0u)
		return 0;

	float sc = base_sc + span_sc * core_t + ((float)(int32_t)(h & 7u) - 3.5f) * 0.008f;
	if (on_trail_shoulder && !is_arid && g.kind != NDW_G_TUNDRA) {
		float shoulder_t = (trail_w - 0.08f) * (1.0f / 0.34f);
		if (shoulder_t > 1.0f) shoulder_t = 1.0f;
		sc += 0.035f * shoulder_t;
		if (sc > 0.695f) sc = 0.695f;
	}
	if (out_scale)
		*out_scale = sc;

	if (is_arid) {
		/* Arid bunchgrass & sparse dry seed plumes */
		if (core_t > 0.65f && ((h >> 10u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
		} else {
			if (out_zone) *out_zone = ND_MEADOW_GRASS;
		}
		return 1;
	}

	if (g.kind == NDW_G_TUNDRA) {
		/* Tundra has hardy low sedge only — no summer wildflowers or tall seed-plumes */
		if (out_zone) *out_zone = ND_MEADOW_GRASS;
		return 1;
	}

	float flower_env = meadow_noise_2d(wx_f + 113.0f, wy_f - 79.0f, 52.0f, 0x424C4F4Du) +
	                   (0.50f - grove_val) * 0.14f;
	if (biome == 3u) {
		/* Alpine Meadow: rich high-country wildflower carpet with crisp short turf */
		if (core_t > 0.18f && flower_env > 0.48f && ((h >> 8u) & 3u) <= 1u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (out_zone) *out_zone = ND_MEADOW_GRASS;
		return 1;
	} else if (biome == 5u) {
		/* Wetland: inland cattail reed stands restricted to low waterlogged flats */
		if (elev_above_water < 1.35f && slope_mag < 0.22f && core_t > 0.32f && ((h >> 9u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_REED;
			return 1;
		}
		if (core_t > 0.28f && flower_env > 0.58f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.40f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 8u || biome == 9u) {
		/* Boreal / Coniferous: rare forest blooms & mostly short moss/turf */
		if (core_t > 0.45f && flower_env > 0.66f && ((h >> 8u) & 7u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.68f && ((h >> 10u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 7u) {
		/* Cool shrubland: sparse dry steppe seed-plumes & hardy scrub blooms */
		if (core_t > 0.36f && flower_env > 0.62f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.52f && ((h >> 10u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 15u) {
		/* Savannah: abundant tall golden seed-plume grass & warm blooms */
		if (core_t > 0.30f && flower_env > 0.60f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.26f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 13u) {
		/* Temperate rainforest: fern/moss floor with delicate woodland blooms */
		if (core_t > 0.34f && flower_env > 0.60f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.50f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 16u) {
		/* Tropical seasonal forest: sunlit monsoon tall-grass/bamboo thickets & seasonal blooms */
		if (core_t > 0.20f && flower_env > 0.50f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.24f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else if (biome == 17u) {
		/* Tropical rainforest: rich tropical blooms & dense tall jungle grass */
		if (core_t > 0.22f && flower_env > 0.52f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.36f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	} else {
		/* Temperate Grassland (10), Woodland (11), Seasonal Forest (12) */
		if (core_t > 0.25f && flower_env > 0.56f && ((h >> 8u) & 3u) == 0u) {
			if (out_zone) *out_zone = ND_MEADOW_WILDFLOWER;
			return 1;
		}
		if (core_t > 0.46f && ((h >> 10u) & 3u) != 0u) {
			if (out_zone) *out_zone = ND_MEADOW_TALL_GRASS;
			return 1;
		}
	}

	if (out_zone) *out_zone = ND_MEADOW_GRASS;
	return 1;
}

int nd_seven_eval_meadow_tuft(int32_t wx, int32_t wy,
                              float elev_z, float water_level,
                              unsigned biome, float near_tree_dist_sq,
                              int *out_zone, int *out_flip)
{
	int z = ND_MEADOW_NONE;
	if (!nd_seven_eval_meadow_area(wx, wy, elev_z, water_level, 0.0f,
	                               biome, near_tree_dist_sq, &z, NULL, out_flip)) {
		if (out_zone) *out_zone = ND_MEADOW_NONE;
		return 0;
	}
	if (z == ND_MEADOW_TALL_GRASS)
		z = ND_MEADOW_GRASS;
	if (out_zone)
		*out_zone = z;
	return 1;
}
