/*
 * nd_biome_table.h — Single Canonical 19-Biome Table for NeverDark Seven (C + GLSL).
 *
 * Pure C99 header, zero GL dependencies, zero duplicated numbers.
 * One X-macro (`ND_BIOME_TABLE`) generates:
 *   1. C substrate ground RGB lookup (`nd_biome_ground_rgb_u32`, used by nd_seven_ground.c)
 *   2. C vegetation sRGB anchor lookup (`nd_biome_veg_srgb_u8`, used by nd_seven_veg.h)
 *   3. GLSL `kBio[19]` vec3 initializer (`ND_BIOME_GLSL_KBIO_ENTRIES`, used by nd_seven_gl_shaders.c)
 *   4. Shared linear-RGB ecological palette anchors (C + GLSL 1:1 parity)
 */

#ifndef ND_BIOME_TABLE_H
#define ND_BIOME_TABLE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ND_BIOME_COUNT 19u

/*
 * Canonical 19-biome table:
 *   X(id, name, gR, gG, gB, vR, vG, vB, comma)
 *
 *   gR,gG,gB : terrain substrate base sRGB (uSubstrateTex / ndw_biome_base_rgb)
 *   vR,vG,vB : vegetation palette anchor sRGB (biome 0 Water falls back to temperate
 *              meadow so shoreline flora never inherits cyan water RGB; biomes 1..18
 *              match gR,gG,gB 1:1).
 */
#define ND_BIOME_TABLE(X) \
	X( 0, "Water",                     64, 156, 196, 106, 148,  72, ",") \
	X( 1, "Permanent Ice",            244, 249, 255, 244, 249, 255, ",") \
	X( 2, "Tundra",                   134, 140, 126, 134, 140, 126, ",") \
	X( 3, "Alpine Meadow",             88, 148, 106,  88, 148, 106, ",") \
	X( 4, "Mediterranean",            178, 132,  86, 178, 132,  86, ",") \
	X( 5, "Wetland",                   58, 108,  94,  58, 108,  94, ",") \
	X( 6, "Cold Desert",              176, 162, 132, 176, 162, 132, ",") \
	X( 7, "Shrubland",                148, 136,  88, 148, 136,  88, ",") \
	X( 8, "Coniferous Forest",         64, 108,  78,  64, 108,  78, ",") \
	X( 9, "Boreal Forest",             58,  94,  76,  58,  94,  76, ",") \
	X(10, "Temperate Grassland",      106, 148,  72, 106, 148,  72, ",") \
	X(11, "Woodland",                  92, 136,  74,  92, 136,  74, ",") \
	X(12, "Temperate Seasonal",       116, 134,  68, 116, 134,  68, ",") \
	X(13, "Temperate Rainforest",      52, 112,  68,  52, 112,  68, ",") \
	X(14, "Subtropical Desert",       218, 184, 126, 218, 184, 126, ",") \
	X(15, "Tropical Savannah",        198, 152,  72, 198, 152,  72, ",") \
	X(16, "Tropical Seasonal",        142, 140,  68, 142, 140,  68, ",") \
	X(17, "Tropical Rainforest",       46, 114,  52,  46, 114,  52, ",") \
	X(18, "Volcanic",                  54,  48,  52,  54,  48,  52, "")

typedef struct {
	uint8_t     id;
	uint8_t     ground_rgb[3]; /* Terrain substrate sRGB [0..255] */
	uint8_t     veg_rgb[3];    /* Vegetation anchor sRGB [0..255] */
	uint8_t     pad;
	const char *name;
} nd_biome_desc_t;

#define ND_BIOME_C_ROW_(id, name, gR, gG, gB, vR, vG, vB, comma) \
	{ (uint8_t)(id), { (uint8_t)(gR), (uint8_t)(gG), (uint8_t)(gB) }, \
	  { (uint8_t)(vR), (uint8_t)(vG), (uint8_t)(vB) }, 0u, (name) },

static const nd_biome_desc_t k_nd_biome_table[ND_BIOME_COUNT] = {
	ND_BIOME_TABLE(ND_BIOME_C_ROW_)
};

#undef ND_BIOME_C_ROW_

/* GLSL kBio[19] string-literal entries expanded directly from ND_BIOME_TABLE */
#define ND_BIOME_GLSL_STR_(x) #x
#define ND_BIOME_GLSL_ROW_(id, name, gR, gG, gB, vR, vG, vB, comma) \
	"vec3(" ND_BIOME_GLSL_STR_(vR) ".0," ND_BIOME_GLSL_STR_(vG) ".0," ND_BIOME_GLSL_STR_(vB) ".0)" comma
#define ND_BIOME_GLSL_KBIO_ENTRIES ND_BIOME_TABLE(ND_BIOME_GLSL_ROW_)

/* Packed ABGR32 (matching RGB(r,g,b) in nd_seven_ground.h) for biome id 0..18 */
static inline uint32_t nd_biome_ground_rgb_u32(unsigned biome)
{
	if (biome >= ND_BIOME_COUNT)
		return 0u;
	const nd_biome_desc_t *b = &k_nd_biome_table[biome];
	return 0xFF000000u |
	       (uint32_t)b->ground_rgb[0] |
	       ((uint32_t)b->ground_rgb[1] << 8) |
	       ((uint32_t)b->ground_rgb[2] << 16);
}

static inline const uint8_t *nd_biome_veg_srgb_u8(unsigned biome)
{
	if (biome >= ND_BIOME_COUNT)
		biome = 10u; /* Temperate Grassland safe fallback */
	return k_nd_biome_table[biome].veg_rgb;
}

static inline void nd_biome_veg_srgb_f32(unsigned biome, float out[3])
{
	const uint8_t *c = nd_biome_veg_srgb_u8(biome);
	out[0] = (float)c[0] * (1.0f / 255.0f);
	out[1] = (float)c[1] * (1.0f / 255.0f);
	out[2] = (float)c[2] * (1.0f / 255.0f);
}

/* Deterministic FNV-1a hash of the canonical 19-biome C table */
static inline uint32_t nd_biome_table_hash(void)
{
	uint32_t h = 2166136261u;
	for (unsigned i = 0; i < ND_BIOME_COUNT; i++) {
		const nd_biome_desc_t *b = &k_nd_biome_table[i];
		h = (h ^ b->id) * 16777619u;
		for (int c = 0; c < 3; c++)
			h = (h ^ b->veg_rgb[c]) * 16777619u;
	}
	return h;
}

/* Canonical linear-RGB ecological palette anchors (shared C + GLSL) */
#define ND_PAL_STR0_(x) #x
#define ND_PAL_STR_(x) ND_PAL_STR0_(x)
#define ND_PAL_VEC3_GLSL(r, g, b) "vec3(" ND_PAL_STR_(r) "," ND_PAL_STR_(g) "," ND_PAL_STR_(b) ")"
#define ND_PAL_ARR_C(r, g, b) { r##f, g##f, b##f }

#define ND_PAL_G_BOREAL_R 0.078
#define ND_PAL_G_BOREAL_G 0.088
#define ND_PAL_G_BOREAL_B 0.036
#define ND_PAL_G_TROP_R   0.064
#define ND_PAL_G_TROP_G   0.104
#define ND_PAL_G_TROP_B   0.026
#define ND_PAL_G_WET_R    0.056
#define ND_PAL_G_WET_G    0.132
#define ND_PAL_G_WET_B    0.052
#define ND_PAL_G_MED_R    0.195
#define ND_PAL_G_MED_G    0.122
#define ND_PAL_G_MED_B    0.042
#define ND_PAL_G_SAV_R    0.295
#define ND_PAL_G_SAV_G    0.158
#define ND_PAL_G_SAV_B    0.046
#define ND_PAL_G_TSEAS_R  0.145
#define ND_PAL_G_TSEAS_G  0.128
#define ND_PAL_G_TSEAS_B  0.038
#define ND_PAL_G_TRSEAS_R 0.124
#define ND_PAL_G_TRSEAS_G 0.156
#define ND_PAL_G_TRSEAS_B 0.040
#define ND_PAL_G_DES_R    0.485
#define ND_PAL_G_DES_G    0.345
#define ND_PAL_G_DES_B    0.165
#define ND_PAL_G_POLAR_R  0.718
#define ND_PAL_G_POLAR_G  0.793
#define ND_PAL_G_POLAR_B  0.914
#define ND_PAL_G_VOLC_R   0.032
#define ND_PAL_G_VOLC_G   0.029
#define ND_PAL_G_VOLC_B   0.039

#define ND_PAL_T_BOREAL_R 0.068
#define ND_PAL_T_BOREAL_G 0.132
#define ND_PAL_T_BOREAL_B 0.044
#define ND_PAL_T_TROP_R   0.048
#define ND_PAL_T_TROP_G   0.184
#define ND_PAL_T_TROP_B   0.032
#define ND_PAL_T_WET_R    0.064
#define ND_PAL_T_WET_G    0.188
#define ND_PAL_T_WET_B    0.060
#define ND_PAL_T_MED_R    0.125
#define ND_PAL_T_MED_G    0.162
#define ND_PAL_T_MED_B    0.044
#define ND_PAL_T_SAV_R    0.255
#define ND_PAL_T_SAV_G    0.210
#define ND_PAL_T_SAV_B    0.056
#define ND_PAL_T_TRSEAS_R 0.162
#define ND_PAL_T_TRSEAS_G 0.215
#define ND_PAL_T_TRSEAS_B 0.048

#define ND_PAL_L_SAV_R    0.320
#define ND_PAL_L_SAV_G    0.275
#define ND_PAL_L_SAV_B    0.064
#define ND_PAL_L_TROP_R   0.072
#define ND_PAL_L_TROP_G   0.268
#define ND_PAL_L_TROP_B   0.034

#define ND_PAL_C_BASE_R   0.034
#define ND_PAL_C_BASE_G   0.112
#define ND_PAL_C_BASE_B   0.024
#define ND_PAL_C_BOREAL_R 0.018
#define ND_PAL_C_BOREAL_G 0.066
#define ND_PAL_C_BOREAL_B 0.034
#define ND_PAL_C_TROP_R   0.020
#define ND_PAL_C_TROP_G   0.102
#define ND_PAL_C_TROP_B   0.020
#define ND_PAL_C_WET_R    0.024
#define ND_PAL_C_WET_G    0.092
#define ND_PAL_C_WET_B    0.032
#define ND_PAL_C_TSEAS_R  0.056
#define ND_PAL_C_TSEAS_G  0.108
#define ND_PAL_C_TSEAS_B  0.024
#define ND_PAL_C_WARM_R   0.066
#define ND_PAL_C_WARM_G   0.122
#define ND_PAL_C_WARM_B   0.026

#ifdef __cplusplus
}
#endif

#endif /* ND_BIOME_TABLE_H */
