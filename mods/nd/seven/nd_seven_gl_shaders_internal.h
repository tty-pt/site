/*
 * nd_seven_gl_shaders_internal.h — Shared GLSL 300 es shader chunks and lazy
 * assembler declarations internal to mods/nd/seven/ shader translation units.
 */
#ifndef ND_SEVEN_GL_SHADERS_INTERNAL_H
#define ND_SEVEN_GL_SHADERS_INTERNAL_H

#include "nd_seven_gl_internal.h"

#define ND_SL_STR_(x) #x
#define ND_SL_STR(x) ND_SL_STR_(x)

/* Lazy one-time shader assembler: keeps every shared GLSL chunk in .rodata once
 * instead of duplicating ~140 KB across string literals in nd.wasm / nd.so. */
typedef struct {
	const char *const *parts;
	char *cached;
} nd_glsl_prog_src_t;

const char *nd_glsl_assemble(nd_glsl_prog_src_t *p);
const char *nd_glsl_assemble_with_prefix(const char *const *parts,
                                         const char *prefix,
                                         char **cached);

/* Shared GLSL chunks owned by nd_seven_gl_shaders.c and consumed by
 * domain-split shader units (_terrain.c, _water.c, _clouds.c, _entities.c). */
extern const char nd_glsl_scene_light[];
extern const char nd_glsl_frame_ubo[];
extern const char nd_glsl_srgb_fn[];
extern const char nd_glsl_atmo_fn[];
extern const char nd_glsl_csm_lookup_fn[];
extern const char nd_glsl_terr_horizon_fn[];
extern const char nd_glsl_terr_horizon_vs_fn[];
extern const char nd_glsl_tree_shadow_fn[];
extern const char nd_glsl_valley_fog_fn[];
extern const char nd_glsl_torus_eclipse_fn[];
extern const char nd_glsl_torus_seam_fn[];
extern const char nd_glsl_synoptic_cloud_fn[];
extern const char nd_glsl_chaff_hash[];
extern const char nd_glsl_chaff_grad_noise[];
extern const char nd_glsl_noise_lut_2d_fn[];
extern const char nd_glsl_chaff_flow[];
extern const char nd_glsl_chaff_band[];
extern const char nd_glsl_eval_wind_2arg_fn[];
extern const char nd_glsl_chaff_sample_3d_fn[];
extern const char nd_glsl_water_waves_shared_fn[];
extern const char nd_glsl_shore_swash_and_wake_fn[];
extern const char nd_glsl_biome_fn[];
extern const char nd_glsl_surface_light_fn[];
extern const char nd_glsl_veg_palette_fn[];
extern const char nd_glsl_water_optics_fn[];

#endif /* ND_SEVEN_GL_SHADERS_INTERNAL_H */
