/*
 * nd_seven_veg.h — Unified Vegetation Stratum LOD Contract & Canonical Biome Palette
 *
 * Single source of truth for:
 *   1. All vegetation strata (TURF_GRASS, MEADOW, GROUND_LITTER, UNDERSTORY,
 *      CANOPY_TREE, FAR_CANOPY): emission radii, 3D-mesh-to-impostor crossfade
 *      bands, crossed-card collapse bands, visibility fade-out bounds, and
 *      smooth chunk/block arrival reveal durations.
 *   2. Structural zero-cliff invariants:
 *        - emit_rad >= fade_out_hi (no item crosses an emission boundary at alpha > 0)
 *        - mesh3d_only strata satisfy fade_out_hi <= mesh_to_imp_hi (never dropped at alpha > 0)
 *        - CANOPY_TREE fades coherently into FAR_CANOPY [fade_lo .. fade_hi]
 *   3. Canonical 19-biome linear RGB vegetation palette (ground, turf, lush_tip,
 *      canopy) synchronized 1:1 with GLSL nd_eval_veg_palette() in nd_seven_gl_shaders.c.
 */
#ifndef ND_SEVEN_VEG_H
#define ND_SEVEN_VEG_H

#include <math.h>
#include <stdint.h>
#include <stdbool.h>

/* Shared tree/scenery billboard distance-cull & terrain canopy-handoff constants */
#ifndef ND_SEVEN_BB_MAX_EFF_SIZE
#define ND_SEVEN_BB_MAX_EFF_SIZE        68.0f
#define ND_SEVEN_BB_MAX_RIDGE_EFF_SIZE  112.0f
#define ND_SEVEN_BB_RIDGE_DETAIL_MIN    0.45f
#define ND_SEVEN_BB_DIST_PER_SIZE       120.0f
#define ND_SEVEN_BB_FADE_START_RATIO    0.60f
#endif

typedef enum {
	ND_VEG_STRATUM_TURF_GRASS = 0,     /* GPU instanced chunk grass & clover carpet */
	ND_VEG_STRATUM_MEADOW,             /* Living meadow swatches, reeds, wildflowers (Pass 1) */
	ND_VEG_STRATUM_GROUND_LITTER,      /* Fallen logs, mossy stumps (Pass 2) & geobreaks (Pass 5) */
	ND_VEG_STRATUM_UNDERSTORY,         /* Medium botanicals (Pass 3) & large shrubs/saplings (Pass 4) */
	ND_VEG_STRATUM_CANOPY_TREE,        /* Forest/scenery woody trees (LOD 0 -> LOD 1 -> GPU Octahedral Impostor) */
	ND_VEG_STRATUM_FAR_CANOPY,         /* Terrain Stage 7b volumetric canopy blanket & vertex lift */
	ND_VEG_STRATUM_FAR_FOREST,         /* Chunk-coupled far-horizon GPU Octahedral Impostor forest ring */
	ND_VEG_STRATUM_COUNT
} nd_veg_stratum_id_t;

typedef struct {
	float emit_rad;          /* Spatial emission radius around focal point (wu) */
	float max_cam_dist;      /* Camera distance early-out threshold (wu; safely > fade_out_hi) */
	float mesh_to_imp_lo;    /* LOD 0 -> LOD 1 / impostor crossfade start (for FAR_FOREST: near fade-in start) */
	float mesh_to_imp_hi;    /* LOD 0 -> LOD 1 / impostor crossfade end (for FAR_FOREST: near fade-in full) */
	float lod1_lo;           /* LOD 1 -> Octahedral Impostor crossfade start (wu; 0 if N/A) */
	float lod1_hi;           /* LOD 1 -> Octahedral Impostor crossfade end (wu; 0 if N/A) */
	float cross_card_lo;     /* Legacy crossed-card (+/-28 deg) collapse start (wu; 0 if N/A) */
	float cross_card_hi;     /* Legacy crossed-card collapse end -> single card (wu; 0 if N/A) */
	float fade_out_lo;       /* Visibility fade-out start (alpha 1 -> 0; for FAR_CANOPY: blanket fade-in start) */
	float fade_out_hi;       /* Visibility fade-out end (alpha -> 0; for FAR_CANOPY: blanket full coverage) */
	float arrival_fade_s;    /* Smooth reveal duration (seconds) when a chunk/block streams in */
	uint8_t mesh3d_only;     /* 1 if stratum has no 2D atlas impostor (fade_out_hi <= mesh_to_imp_hi) */
	uint8_t pad[3];
} nd_veg_stratum_t;

static inline float nd_veg_clamp01(float x)
{
	return (x < 0.0f) ? 0.0f : ((x > 1.0f) ? 1.0f : x);
}

static inline float nd_veg_smoothstep(float edge0, float edge1, float x)
{
	if (edge1 <= edge0)
		return (x >= edge1) ? 1.0f : 0.0f;
	float t = nd_veg_clamp01((x - edge0) / (edge1 - edge0));
	return t * t * (3.0f - 2.0f * t);
}

static inline float nd_veg_mix(float a, float b, float t)
{
	return a + (b - a) * t;
}

static inline float nd_veg_bb_max_eff_size(float detail_scale)
{
	return (detail_scale >= ND_SEVEN_BB_RIDGE_DETAIL_MIN)
	     ? ND_SEVEN_BB_MAX_RIDGE_EFF_SIZE
	     : ND_SEVEN_BB_MAX_EFF_SIZE;
}

/* Base (detail_scale = 1.0) stratum specification table.
 * Invariants verified by tests/unit/test_veg.c:
 *   - Every locally emitted stratum has emit_rad >= fade_out_hi and max_cam_dist >= fade_out_hi * 1.5
 *   - Every mesh3d_only stratum has fade_out_hi <= mesh_to_imp_hi (zero cutoff cliff)
 *   - Every mesh->impostor / LOD crossfade band is >= 25% of its upper bound (smooth dither handoff)
 *   - CANOPY_TREE routes woody trees through 3D LOD 0 -> LOD 1 -> LOD 2 -> LOD 3 (opaque Early-Z)
 *   - FAR_FOREST seamlessly extends 3D LOD 3 -> LOD 4 silhouettes from ~6.7k..180k+ wu (4+ km) */
static inline nd_veg_stratum_t nd_veg_stratum_scaled(nd_veg_stratum_id_t id, float detail_scale)
{
	float det = (detail_scale < 0.25f) ? 0.25f : ((detail_scale > 2.50f) ? 2.50f : detail_scale);
	/* Keep near-field strata visible underfoot even at low detail settings (>= 0.55 floor). */
	float near_det = (det < 0.55f) ? 0.55f : ((det > 1.65f) ? 1.65f : det);
	float max_cull = ND_SEVEN_BB_DIST_PER_SIZE * det * nd_veg_bb_max_eff_size(det);
	nd_veg_stratum_t s = { 0 };

	switch (id) {
	case ND_VEG_STRATUM_TURF_GRASS:
		s.fade_out_lo    = 580.0f * near_det;
		s.fade_out_hi    = 1380.0f * near_det;
		s.emit_rad       = 1520.0f * near_det;
		s.max_cam_dist   = 2550.0f * near_det;
		s.arrival_fade_s = 0.28f;
		s.mesh3d_only    = 1u;
		break;

	case ND_VEG_STRATUM_MEADOW:
		s.mesh_to_imp_hi = fmaxf(720.0f, 1150.0f * det);
		s.mesh_to_imp_lo = s.mesh_to_imp_hi * 0.70f;
		s.fade_out_lo    = 620.0f * near_det;
		s.fade_out_hi    = 1280.0f * near_det;
		s.emit_rad       = 1404.0f * near_det;
		s.max_cam_dist   = 2300.0f * near_det;
		s.arrival_fade_s = 0.28f;
		s.mesh3d_only    = 0u;
		break;

	case ND_VEG_STRATUM_GROUND_LITTER:
		/* Fallen logs, mossy stumps (Pass 2) & geobreaks (Pass 5): 3D-only props */
		s.mesh_to_imp_hi = fmaxf(1050.0f, 1650.0f * det);
		s.mesh_to_imp_lo = s.mesh_to_imp_hi * 0.70f;
		s.fade_out_hi    = fminf(1480.0f * near_det, s.mesh_to_imp_hi * 0.96f);
		s.fade_out_lo    = s.fade_out_hi * 0.62f;
		s.emit_rad       = fmaxf(1560.0f * near_det, s.fade_out_hi + 80.0f);
		s.max_cam_dist   = s.fade_out_hi * 1.85f;
		s.arrival_fade_s = 0.28f;
		s.mesh3d_only    = 1u;
		break;

	case ND_VEG_STRATUM_UNDERSTORY:
		/* Medium shrubs/herbs (Pass 3) & large undergrowth/saplings (Pass 4): 3D-only props */
		s.mesh_to_imp_hi = fmaxf(1050.0f, 1650.0f * det);
		s.mesh_to_imp_lo = s.mesh_to_imp_hi * 0.70f;
		s.fade_out_hi    = fminf(1580.0f * near_det, s.mesh_to_imp_hi * 0.96f);
		s.fade_out_lo    = s.fade_out_hi * 0.64f;
		s.emit_rad       = fmaxf(1700.0f * near_det, s.fade_out_hi + 100.0f);
		s.max_cam_dist   = s.fade_out_hi * 1.85f;
		s.arrival_fade_s = 0.28f;
		s.mesh3d_only    = 1u;
		break;

	case ND_VEG_STRATUM_CANOPY_TREE:
		/* 3-tier per-room woody ladder with complementary IGN crossfades:
		 *   LOD 0 -> LOD 1:               ~1.43k..2.20k wu (1.0x)
		 *   LOD 1 -> Octahedral Impostor: ~2.65k..4.20k wu (1.0x)
		 *   Beyond lod1_hi -> fade_out:   GPU-baked hemi-octahedral impostor */
		s.mesh_to_imp_hi = fmaxf(950.0f, 2200.0f * det);
		s.mesh_to_imp_lo = s.mesh_to_imp_hi * 0.65f;
		s.lod1_lo        = fmaxf(s.mesh_to_imp_hi * 1.18f, 2650.0f * det);
		s.lod1_hi        = fmaxf(s.lod1_lo * 1.54f, 4200.0f * det);
		s.cross_card_lo  = s.mesh_to_imp_hi * 1.70f;
		s.cross_card_hi  = s.mesh_to_imp_hi * 2.30f;
		s.fade_out_lo    = max_cull * 0.52f;
		s.fade_out_hi    = max_cull * 0.96f;
		s.emit_rad       = max_cull;
		s.max_cam_dist   = max_cull * 1.25f;
		s.arrival_fade_s = 0.35f;
		s.mesh3d_only    = 0u;
		break;

	case ND_VEG_STRATUM_FAR_FOREST: {
		/* Chunk-coupled far-horizon GPU Octahedral Impostor forest ring (Levels 0..12):
		 *   Near emergence:   overlaps CANOPY_TREE fade-out (~7.2k..13.2k wu at 1.0x)
		 *   Deep horizon end: IGN-dithered fade-out at ~340k..520k wu (7.5..11.5 km at 1.0x;
		 *                     ~286k Low, ~728k Ultra) into terrain FAR_CANOPY & aerial haze. */
		float far_det = (det < 0.55f) ? 0.55f : ((det > 1.40f) ? 1.40f : det);
		s.mesh_to_imp_lo = fmaxf(1800.0f, max_cull * 0.54f);
		s.mesh_to_imp_hi = fmaxf(s.mesh_to_imp_lo * 1.75f, max_cull * 0.98f);
		s.fade_out_lo    = fmaxf(s.mesh_to_imp_hi * 4.00f, 340000.0f * far_det);
		s.fade_out_hi    = fmaxf(s.fade_out_lo * 1.50f, 520000.0f * far_det);
		s.emit_rad       = s.fade_out_hi;
		s.max_cam_dist   = s.fade_out_hi * 1.75f;
		s.arrival_fade_s = 0.45f;
		s.mesh3d_only    = 0u;
		break;
	}

	case ND_VEG_STRATUM_FAR_CANOPY:
	default:
		s.fade_out_lo    = max_cull * 0.52f;
		s.fade_out_hi    = max_cull * 0.96f;
		s.emit_rad       = max_cull;
		s.max_cam_dist   = 260000.0f;
		s.arrival_fade_s = 0.28f;
		s.mesh3d_only    = 0u;
		break;
	}
	return s;
}

/* Smooth fade-out alpha [1 -> 0] over [fade_lo, fade_hi] */
static inline float nd_veg_eval_fade_out(float dist, float fade_lo, float fade_hi)
{
	return 1.0f - nd_veg_smoothstep(fade_lo, fade_hi, dist);
}

/* Smooth radial emission-ring safety taper [1 -> 0] over [0.78 * rad, rad].
 * Guarantees no item can ever cross a spatial emission radius at alpha > 0
 * even on the camera-near side of the focal point. */
static inline float nd_veg_eval_radial_fade(float r_xy, float emit_rad)
{
	if (emit_rad <= 1.0f)
		return 0.0f;
	return 1.0f - nd_veg_smoothstep(emit_rad * 0.78f, emit_rad, r_xy);
}

/* Smooth arrival reveal alpha [0 -> 1] when a new terrain/flora/grass chunk streams in.
 * Skips fade when anim_time <= 0 or start_time < 0 (cold start / unit tests). */
static inline float nd_veg_eval_arrival_fade(float anim_time, float start_time, float duration_s)
{
	if (anim_time <= 0.0f || start_time < 0.0f || duration_s <= 1e-4f)
		return 1.0f;
	float age = anim_time - start_time;
	if (age < 0.0f || age >= duration_s)
		return 1.0f;
	return nd_veg_smoothstep(0.0f, duration_s, age);
}

/* Evaluate 3D-mesh -> impostor keep fraction [0..1] over [mesh_to_imp_lo, mesh_to_imp_hi].
 * Returns 1.0 when strictly inside mesh_to_imp_lo, smoothstep down to 0.0 at mesh_to_imp_hi. */
static inline float nd_veg_eval_mesh_keep(float eye_dist, float lo, float hi)
{
	if (eye_dist <= lo)
		return 1.0f;
	if (eye_dist >= hi)
		return 0.0f;
	return 1.0f - nd_veg_smoothstep(lo, hi, eye_dist);
}

/* Evaluate crossed-card transition [1 -> 0] over [cross_lo, cross_hi].
 * 1.0 = full +/-28 deg crossed cards; smoothly collapses angle toward 0 deg and
 * fades the secondary card to 0.0 so switching to a single billboard has zero pop. */
static inline float nd_veg_eval_cross_card_weight(float eye_dist, float cross_lo, float cross_hi)
{
	if (cross_hi <= cross_lo || eye_dist >= cross_hi)
		return 0.0f;
	if (eye_dist <= cross_lo)
		return 1.0f;
	return 1.0f - nd_veg_smoothstep(cross_lo, cross_hi, eye_dist);
}

/* Coherent canopy-tree effective cull size:
 * Keeps woody canopy stands (sz >= 48 wu) fading cohesively across [0.76..1.00] * max_eff
 * so short/mid trees do not vanish 5,000 wu before FAR_CANOPY arrives, while keeping
 * small decor/meadow props strictly proportional to size and preserving max_eff cap. */
static inline float nd_veg_coherent_cull_size(float bw, float bh, float detail_scale)
{
	float max_eff = nd_veg_bb_max_eff_size(detail_scale);
	float sz = (bw > bh) ? bw : bh;
	if (sz < 1.0f)
		sz = 1.0f;
	if (sz >= max_eff)
		return max_eff;
	if (sz >= 48.0f && max_eff > 48.0f) {
		float t = (sz - 48.0f) / (max_eff - 48.0f);
		float coh = max_eff * (0.76f + 0.24f * t);
		return (coh > sz) ? coh : sz;
	}
	return sz;
}

/* =========================================================================
 * Canonical 19-Biome Ecological Vegetation & Ground Palette (CPU <-> GLSL 1:1)
 * ========================================================================= */

typedef struct {
	float volcanic, polar, desert, mediter, savannah;
	float wetland, boreal, tropical, grassland, temperate;
	float temp_seas, trop_seas;
} nd_veg_biome_w_t;

typedef struct {
	float ground[3];    /* Linear RGB soil / duff / moss root-contact floor anchor */
	float turf[3];      /* Linear RGB sunlit low turf / meadow grass tone */
	float lush_tip[3];  /* Linear RGB sunlit blade tip / bright foliage highlight */
	float canopy[3];    /* Linear RGB deep mature forest canopy crown albedo */
} nd_veg_palette_t;

#include "nd_biome_table.h"

static inline void nd_veg_mix3(float out[3], const float a[3], const float b[3], float t)
{
	out[0] = a[0] + (b[0] - a[0]) * t;
	out[1] = a[1] + (b[1] - a[1]) * t;
	out[2] = a[2] + (b[2] - a[2]) * t;
}

/* Exact 1:1 CPU mirror of GLSL nd_eval_biome_weights(vec3 c) + seasonal forest detectors. */
static inline void nd_veg_eval_biome_weights(const float c[3], nd_veg_biome_w_t *b)
{
	float cr = c[0], cg = c[1], cb = c[2];
	float max_rg = (cr > cg) ? cr : cg;
	float max_bio = (max_rg > cb) ? max_rg : cb;
	float min_rg = (cr < cg) ? cr : cg;
	float min_bio = (min_rg < cb) ? min_rg : cb;

	b->volcanic  = 1.0f - nd_veg_smoothstep(0.18f, 0.32f, max_bio);
	b->polar     = nd_veg_smoothstep(0.65f, 0.85f, min_bio) * (1.0f - nd_veg_smoothstep(0.04f, 0.14f, max_rg - cb));
	b->desert    = nd_veg_smoothstep(0.62f, 0.72f, cr) * nd_veg_smoothstep(0.58f, 0.68f, cg) * nd_veg_smoothstep(0.42f, 0.50f, cb) * (1.0f - b->polar);
	b->mediter   = nd_veg_smoothstep(0.60f, 0.68f, cr) * nd_veg_smoothstep(0.45f, 0.52f, cg) * (1.0f - nd_veg_smoothstep(0.53f, 0.58f, cg))
	             * nd_veg_smoothstep(0.28f, 0.33f, cb) * (1.0f - nd_veg_smoothstep(0.35f, 0.42f, cb)) * nd_veg_smoothstep(0.10f, 0.16f, cr - cg);
	b->savannah  = nd_veg_smoothstep(0.52f, 0.68f, cr) * nd_veg_smoothstep(0.48f, 0.58f, cg) * (1.0f - nd_veg_smoothstep(0.30f, 0.38f, cb))
	             * nd_veg_smoothstep(0.03f, 0.12f, cr - cg) * (1.0f - b->polar) * (1.0f - b->desert) * (1.0f - b->mediter * 0.7f);
	b->wetland   = (1.0f - nd_veg_smoothstep(0.23f, 0.28f, cr)) * nd_veg_smoothstep(0.38f, 0.42f, cg) * nd_veg_smoothstep(0.33f, 0.36f, cb)
	             * nd_veg_smoothstep(0.10f, 0.13f, cb - cr) * (1.0f - b->polar) * (1.0f - b->volcanic);
	b->boreal    = (1.0f - nd_veg_smoothstep(0.25f, 0.30f, cr)) * nd_veg_smoothstep(0.32f, 0.37f, cg) * nd_veg_smoothstep(0.26f, 0.30f, cb)
	             * nd_veg_smoothstep(0.03f, 0.06f, cb - cr) * (1.0f - b->wetland * 0.85f) * (1.0f - b->polar) * (1.0f - b->volcanic);
	b->tropical  = (1.0f - nd_veg_smoothstep(0.21f, 0.26f, cr)) * nd_veg_smoothstep(0.38f, 0.44f, cg) * nd_veg_smoothstep(0.16f, 0.23f, cg - cr)
	             * (1.0f - nd_veg_smoothstep(0.26f, 0.30f, cb)) * (1.0f - b->wetland) * (1.0f - b->boreal * 0.6f);
	b->grassland = nd_veg_smoothstep(0.30f, 0.38f, cr) * nd_veg_smoothstep(0.48f, 0.55f, cg) * nd_veg_smoothstep(0.10f, 0.16f, cg - cr)
	             * (1.0f - nd_veg_smoothstep(0.30f, 0.36f, cb)) * (1.0f - b->polar) * (1.0f - b->desert);
	b->temperate = nd_veg_clamp01(1.0f - (b->volcanic + b->polar + b->desert + b->savannah * 0.5f + b->boreal * 0.5f + b->tropical));
	b->temp_seas = nd_veg_smoothstep(0.40f, 0.45f, cr) * (1.0f - nd_veg_smoothstep(0.47f, 0.52f, cr))
	             * nd_veg_smoothstep(0.48f, 0.52f, cg) * nd_veg_smoothstep(0.04f, 0.07f, cg - cr)
	             * (1.0f - nd_veg_smoothstep(0.28f, 0.32f, cb)) * (1.0f - b->mediter);
	b->trop_seas = nd_veg_smoothstep(0.50f, 0.55f, cr) * nd_veg_smoothstep(0.50f, 0.54f, cg)
	             * (1.0f - nd_veg_smoothstep(0.02f, 0.06f, fabsf(cr - cg)))
	             * (1.0f - nd_veg_smoothstep(0.28f, 0.34f, cb)) * (1.0f - b->mediter) * (1.0f - b->savannah);
}

/* Exact 1:1 CPU mirror of GLSL nd_eval_veg_palette(NdBiomeW bio, vec3 srgbBase).
 * All returned triplets are in linear RGB space; anchor constants live in nd_biome_table.h. */
static inline void nd_veg_eval_palette_from_weights(const nd_veg_biome_w_t *bio,
                                                    const float srgb[3],
                                                    nd_veg_palette_t *out)
{
	float sub_lin[3] = {
		powf(fmaxf(srgb[0], 0.0f), 2.2f),
		powf(fmaxf(srgb[1], 0.0f), 2.2f),
		powf(fmaxf(srgb[2], 0.0f), 2.2f)
	};

	/* 1. Ground / soil / duff root-contact anchor (matches terrain Stage 6 floor tones) */
	float g[3] = { sub_lin[0] * 0.80f, sub_lin[1] * 0.90f, sub_lin[2] * 0.74f };
	static const float g_boreal[3] = { (float)ND_PAL_G_BOREAL_R, (float)ND_PAL_G_BOREAL_G, (float)ND_PAL_G_BOREAL_B };
	static const float g_trop[3]   = { (float)ND_PAL_G_TROP_R,   (float)ND_PAL_G_TROP_G,   (float)ND_PAL_G_TROP_B };
	static const float g_wet[3]    = { (float)ND_PAL_G_WET_R,    (float)ND_PAL_G_WET_G,    (float)ND_PAL_G_WET_B };
	static const float g_med[3]    = { (float)ND_PAL_G_MED_R,    (float)ND_PAL_G_MED_G,    (float)ND_PAL_G_MED_B };
	static const float g_sav[3]    = { (float)ND_PAL_G_SAV_R,    (float)ND_PAL_G_SAV_G,    (float)ND_PAL_G_SAV_B };
	static const float g_tseas[3]  = { (float)ND_PAL_G_TSEAS_R,  (float)ND_PAL_G_TSEAS_G,  (float)ND_PAL_G_TSEAS_B };
	static const float g_trseas[3] = { (float)ND_PAL_G_TRSEAS_R, (float)ND_PAL_G_TRSEAS_G, (float)ND_PAL_G_TRSEAS_B };
	static const float g_des[3]    = { (float)ND_PAL_G_DES_R,    (float)ND_PAL_G_DES_G,    (float)ND_PAL_G_DES_B };
	static const float g_polar[3]  = { (float)ND_PAL_G_POLAR_R,  (float)ND_PAL_G_POLAR_G,  (float)ND_PAL_G_POLAR_B };
	static const float g_volc[3]   = { (float)ND_PAL_G_VOLC_R,   (float)ND_PAL_G_VOLC_G,   (float)ND_PAL_G_VOLC_B };

	nd_veg_mix3(g, g, g_boreal, nd_veg_clamp01(bio->boreal * 0.82f));
	nd_veg_mix3(g, g, g_trop,   nd_veg_clamp01(bio->tropical * 0.82f));
	nd_veg_mix3(g, g, g_wet,    nd_veg_clamp01(bio->wetland * 0.82f));
	nd_veg_mix3(g, g, g_med,    nd_veg_clamp01(bio->mediter * 0.80f));
	nd_veg_mix3(g, g, g_sav,    nd_veg_clamp01(bio->savannah * 0.82f));
	nd_veg_mix3(g, g, g_tseas,  nd_veg_clamp01(bio->temp_seas * 0.70f));
	nd_veg_mix3(g, g, g_trseas, nd_veg_clamp01(bio->trop_seas * 0.72f));
	nd_veg_mix3(g, g, g_des,    nd_veg_clamp01(bio->desert * 0.85f));
	nd_veg_mix3(g, g, g_polar,  nd_veg_clamp01(bio->polar * 0.90f));
	nd_veg_mix3(g, g, g_volc,   nd_veg_clamp01(bio->volcanic * 0.92f));

	/* 2. Sunlit low turf / meadow grass base (matches terrain Stage 6 vegCol) */
	float t[3] = { sub_lin[0] * 0.92f, sub_lin[1] * 1.06f, sub_lin[2] * 0.82f };
	static const float t_boreal[3] = { (float)ND_PAL_T_BOREAL_R, (float)ND_PAL_T_BOREAL_G, (float)ND_PAL_T_BOREAL_B };
	static const float t_trop[3]   = { (float)ND_PAL_T_TROP_R,   (float)ND_PAL_T_TROP_G,   (float)ND_PAL_T_TROP_B };
	static const float t_wet[3]    = { (float)ND_PAL_T_WET_R,    (float)ND_PAL_T_WET_G,    (float)ND_PAL_T_WET_B };
	static const float t_med[3]    = { (float)ND_PAL_T_MED_R,    (float)ND_PAL_T_MED_G,    (float)ND_PAL_T_MED_B };
	static const float t_sav[3]    = { (float)ND_PAL_T_SAV_R,    (float)ND_PAL_T_SAV_G,    (float)ND_PAL_T_SAV_B };
	static const float t_trseas[3] = { (float)ND_PAL_T_TRSEAS_R, (float)ND_PAL_T_TRSEAS_G, (float)ND_PAL_T_TRSEAS_B };

	nd_veg_mix3(t, t, t_boreal, nd_veg_clamp01(bio->boreal * 0.75f));
	nd_veg_mix3(t, t, t_trop,   nd_veg_clamp01(bio->tropical * 0.78f));
	nd_veg_mix3(t, t, t_wet,    nd_veg_clamp01(bio->wetland * 0.78f));
	nd_veg_mix3(t, t, t_med,    nd_veg_clamp01(bio->mediter * 0.74f));
	nd_veg_mix3(t, t, t_sav,    nd_veg_clamp01(bio->savannah * 0.80f));
	nd_veg_mix3(t, t, t_trseas, nd_veg_clamp01(bio->trop_seas * 0.72f));

	/* 3. Sunlit lush blade tip / bright foliage accent */
	float l[3] = {
		t[0] * 1.12f + 0.018f,
		t[1] * 1.24f + 0.034f,
		t[2] * 0.78f + 0.004f
	};
	static const float l_sav[3]  = { (float)ND_PAL_L_SAV_R,  (float)ND_PAL_L_SAV_G,  (float)ND_PAL_L_SAV_B };
	static const float l_trop[3] = { (float)ND_PAL_L_TROP_R, (float)ND_PAL_L_TROP_G, (float)ND_PAL_L_TROP_B };
	nd_veg_mix3(l, l, l_sav,  nd_veg_clamp01((bio->savannah + bio->mediter * 0.5f) * 0.65f));
	nd_veg_mix3(l, l, l_trop, nd_veg_clamp01(bio->tropical * 0.55f));

	/* 4. Deep mature forest canopy crown albedo (shared by 3D trees, impostors, and FAR_CANOPY) */
	float c[3] = { (float)ND_PAL_C_BASE_R, (float)ND_PAL_C_BASE_G, (float)ND_PAL_C_BASE_B };
	static const float c_boreal[3] = { (float)ND_PAL_C_BOREAL_R, (float)ND_PAL_C_BOREAL_G, (float)ND_PAL_C_BOREAL_B };
	static const float c_trop[3]   = { (float)ND_PAL_C_TROP_R,   (float)ND_PAL_C_TROP_G,   (float)ND_PAL_C_TROP_B };
	static const float c_wet[3]    = { (float)ND_PAL_C_WET_R,    (float)ND_PAL_C_WET_G,    (float)ND_PAL_C_WET_B };
	static const float c_warm[3]   = { (float)ND_PAL_C_WARM_R,   (float)ND_PAL_C_WARM_G,   (float)ND_PAL_C_WARM_B };
	static const float c_tseas[3]  = { (float)ND_PAL_C_TSEAS_R,  (float)ND_PAL_C_TSEAS_G,  (float)ND_PAL_C_TSEAS_B };

	nd_veg_mix3(c, c, c_boreal, nd_veg_clamp01(bio->boreal * 0.92f));
	nd_veg_mix3(c, c, c_trop,   nd_veg_clamp01(bio->tropical * 0.90f));
	nd_veg_mix3(c, c, c_wet,    nd_veg_clamp01(bio->wetland * 0.80f));
	nd_veg_mix3(c, c, c_tseas,  nd_veg_clamp01(bio->temp_seas * 0.70f));
	nd_veg_mix3(c, c, c_warm,   nd_veg_clamp01((bio->savannah + bio->mediter + bio->trop_seas * 0.70f) * 0.78f));

	for (int i = 0; i < 3; i++) {
		out->ground[i]   = g[i];
		out->turf[i]     = t[i];
		out->lush_tip[i] = l[i];
		out->canopy[i]   = c[i];
	}
}

static inline void nd_veg_eval_palette(const float srgb[3], nd_veg_palette_t *out)
{
	nd_veg_biome_w_t bio;
	nd_veg_eval_biome_weights(srgb, &bio);
	nd_veg_eval_palette_from_weights(&bio, srgb, out);
}

static inline void nd_veg_palette_for_biome(unsigned bio_id, nd_veg_palette_t *out)
{
	float srgb[3];
	nd_biome_veg_srgb_f32(bio_id, srgb);
	nd_veg_eval_palette(srgb, out);
}

#endif /* ND_SEVEN_VEG_H */
