/*
 * nd_seven_impostor.h — Hemi-Octahedral Botanical Impostor Math & GPU Pipeline.
 *
 * Pure-C octahedral math lives in nd_seven_impostor_math.c (zero GL dependencies,
 * standalone unit tested). GPU atlas baking and instanced rendering live in
 * nd_seven_gl_impostor.c.
 *
 * Atlas packing (zero extra WebGL2 FFI extensions — plain GL_TEXTURE_2D):
 *   - 8x4 species tiles (32 slots >= ND_PLANT_MAX = 31)
 *   - 8x8 hemi-octahedral views per species (64 views)
 *   - High/Med/Ultra: 64 px/cell -> 512x512/species -> 4096x2048 RGBA8 (max mip 4)
 *   - Low:            32 px/cell -> 256x256/species -> 2048x1024 RGBA8 (max mip 3)
 *   - Two textures:
 *       1) Albedo + Alpha (premultiplied sqrt-encoded RGB, A in [0..1])
 *       2) Object-space Normal + AO (RGB = N*0.5 + 0.5, A = AO)
 */

#ifndef ND_SEVEN_IMPOSTOR_H
#define ND_SEVEN_IMPOSTOR_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <nd/plant.h>
#include <nd/plant_mesh_prim.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ND_IMPOSTOR_GRID_N       8u
#define ND_IMPOSTOR_VIEWS        (ND_IMPOSTOR_GRID_N * ND_IMPOSTOR_GRID_N)
#define ND_IMPOSTOR_TILE_COLS    8u
#define ND_IMPOSTOR_TILE_ROWS    4u
#define ND_IMPOSTOR_MAX_SPECIES  (ND_IMPOSTOR_TILE_COLS * ND_IMPOSTOR_TILE_ROWS)
#define ND_IMPOSTOR_CELL_PX_HI   64u
#define ND_IMPOSTOR_CELL_PX_LO   32u
#define ND_IMPOSTOR_FILL_RATIO   0.94f

/* 16 bytes (vec4-aligned): maps 1:1 to uniform vec4 uImpBounds[32]. */
typedef struct {
	float center_z;   /* Object-space Z of tight bounding sphere center (mesh wu) */
	float bound_r;    /* Tight bounding sphere radius around (0,0,center_z) (mesh wu) */
	float mesh_h_wu;  /* Canonical mesh height for instance scale = height_wu / mesh_h_wu */
	float base_z;     /* Lowest vertex Z in mesh wu (root flare / pivot check) */
} nd_impostor_bounds_t;

/* 32 bytes (2 vec4 instance attributes): compact GPU instance for both mid & far passes. */
typedef struct {
	float wx;        /* a_inst0.x: continuous world X (wu) */
	float wy;        /* a_inst0.y: continuous world Y (wu) */
	float wz;        /* a_inst0.z: terrain ground elevation Z (wu) */
	float height;    /* a_inst0.w: target world height (wu) */
	float yaw;       /* a_inst1.x: instance yaw (radians) */
	float sp;        /* a_inst1.y: species index [0..ND_PLANT_MAX-1] */
	float alpha;     /* a_inst1.z: >0 = fade/opacity (keep ign < a); <0 = complement (keep ign >= 1-|a|) */
	float var_hash;  /* a_inst1.w: deterministic per-instance variation scalar [0..1] */
} nd_impostor_inst_gpu_t;

/* 3-corner barycentric lookup in the NxN hemi-octahedral grid. */
typedef struct {
	uint8_t cx[3];
	uint8_t cy[3];
	float   w[3];
} nd_oct_weights_t;

/* Pure-C hemi-octahedral bijection (nd_seven_impostor_math.c):
 * Right-handed local frame (+X East, +Y South, +Z Up), upper hemisphere (dz >= 0). */
void nd_oct_encode(float dx, float dy, float dz, float *out_u, float *out_v);
void nd_oct_decode(float u, float v, float out_dir[3]);

/* Orthonormal view basis for a direction pointing from tree center toward camera. */
void nd_oct_basis(const float dir[3], float out_right[3], float out_up[3]);

/* 3-corner barycentric interpolation weights on a grid_n x grid_n cell grid. */
void nd_oct_grid_weights(float u, float v, uint32_t grid_n, nd_oct_weights_t *out);

/* Compute tight symmetric bounding sphere around (0, 0, center_z) from a mesh slice. */
void nd_impostor_compute_bounds(const nd_mesh3d_vert_t *verts,
                                uint32_t first_vert,
                                uint32_t vert_count,
                                float mesh_h_wu,
                                nd_impostor_bounds_t *out_bounds);

/* Orthographic cell projection matching the GPU bake vertex shader (for CPU parity tests). */
void nd_impostor_project_point(const float pos[3],
                               const nd_impostor_bounds_t *bounds,
                               const float view_dir[3],
                               float out_ndc[3]);

#ifdef __cplusplus
}
#endif

#endif /* ND_SEVEN_IMPOSTOR_H */
