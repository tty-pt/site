#ifndef ND_SEVEN_BOOT_H
#define ND_SEVEN_BOOT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
	ND_BOOT_SHADERS_ESSENTIAL = 1u << 0, /* Tier-A essential shaders linked */
	ND_BOOT_NOISE_LUTS        = 1u << 1, /* noise2d + noise3d LUTs uploaded */
	ND_BOOT_FOLIAGE_ATLAS     = 1u << 2, /* terrain, bark, grass, foliage atlases uploaded */
	ND_BOOT_MESH3D_LOD01      = 1u << 3, /* all 8 mesh3d template batches committed + uploaded */
	ND_BOOT_IMPOSTOR_ATLAS    = 1u << 4, /* octahedral impostor atlas (enabled in Phase 3) */
	ND_BOOT_TERRAIN_INIT      = 1u << 5, /* initial visible terrain leaves uploaded */
	ND_BOOT_FLORA_INIT        = 1u << 6, /* initial visible flora/scenery/grass/far-tree warmed */
	ND_BOOT_ALL_REQUIRED      = (1u << 7) - 1u,
	ND_BOOT_REQUIRED_PHASE1   = (ND_BOOT_ALL_REQUIRED & ~ND_BOOT_IMPOSTOR_ATLAS)
} nd_boot_flags_t;

/* Subsystems required before executing the pre-curtain scene build frame */
#define ND_BOOT_PRE_SCENE_MASK \
	(ND_BOOT_SHADERS_ESSENTIAL | ND_BOOT_NOISE_LUTS | ND_BOOT_FOLIAGE_ATLAS | \
	 ND_BOOT_MESH3D_LOD01 | ND_BOOT_IMPOSTOR_ATLAS)

typedef struct {
	uint32_t ready_mask;      /* bitmask of completed nd_boot_flags_t */
	uint32_t required_mask;   /* required bits before lifting curtain */
	uint16_t shaders_ready;   /* essential shaders linked so far */
	uint16_t shaders_total;   /* total essential shaders */
	uint16_t assets_ready;    /* essential boot assets uploaded so far */
	uint16_t assets_total;    /* total essential boot assets */
	uint32_t boot_frame_idx;  /* 0 pre-curtain, 1 reveal frame, 2+ live frames */
	uint8_t  curtain_lifted;  /* 0 while curtain visible, 1 once ready (monotonic) */
	uint8_t  max_pct;         /* monotonic progress percentage watermark [0..100] */
	uint8_t  pad[2];
} nd_seven_boot_state_t;

void nd_boot_init(nd_seven_boot_state_t *st, uint32_t required_mask);

void nd_boot_set_counts(nd_seven_boot_state_t *st,
                        uint16_t shaders_ready, uint16_t shaders_total,
                        uint16_t assets_ready, uint16_t assets_total);

void nd_boot_mark_ready(nd_seven_boot_state_t *st, uint32_t flags);

/* Advance one frame/tick. Flips curtain_lifted 0->1 monotonically once all
 * required_mask bits are set. Returns true once the curtain is lifted. */
bool nd_boot_tick(nd_seven_boot_state_t *st);

/* True when all required pre-scene bits (shaders + LUTs + atlases + mesh3d
 * [+ impostor when required]) are ready so the initial scene can be built. */
bool nd_boot_pre_scene_ready(const nd_seven_boot_state_t *st);

bool nd_boot_is_curtain_lifted(const nd_seven_boot_state_t *st);

/* True during pre-curtain pre-warm and on Frame 1 reveal so initial visible
 * terrain/flora/grass/far-tree chunks appear immediately at full opacity. */
bool nd_boot_should_bypass_fade(const nd_seven_boot_state_t *st);

/* Monotonic progress percentage in [0..99] before lift, 100 after lift. */
uint8_t nd_boot_progress_pct(const nd_seven_boot_state_t *st);

/* B3 cache-poisoning invariant: flora block caches may only evaluate/commit
 * cells once 3D mesh templates are fully committed. */
static inline bool nd_boot_flora_cache_can_fill(bool mesh3d_ready)
{
	return mesh3d_ready;
}

#endif /* ND_SEVEN_BOOT_H */
