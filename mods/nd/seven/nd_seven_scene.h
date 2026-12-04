#ifndef ND_SEVEN_SCENE_H
#define ND_SEVEN_SCENE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nd_flora_world.h"
#include <nd/mob-gl-types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Typed Seven Frame Packet (Layer 1 -> Layer 3)
 *
 * Replaces the legacy universal lam_billboard_gpu_t multiplex and pad0
 * bit-packing hacks with explicit, cache-aligned POD spans for each
 * rendering domain:
 *   - mesh3d[]       : 3D procedural meshes (flora, rocks, props, buildings)
 *   - impostors[]    : Far-horizon canonical flora impostor rings
 *   - grass_chunks[] : Pre-built Layer-1 grass chunk buffers
 *   - mobs[]         : 3D procedural mob actors
 *   - sprites[]      : Genuine 2D atlas sprites & markers (sorted back-to-front)
 *   - particles[]    : Volumetric water-spray / mist / ambient particles
 *   - lights[]       : Dynamic local point lights
 * ========================================================================= */

/* Wind sway profile for flora/grass (replaces legacy pad0 bits 0..1) */
typedef enum {
	ND_SCENE_SWAY_NONE  = 0u,
	ND_SCENE_SWAY_HERB  = 1u, /* Herbaceous / stem / fern sway + rustle sheen */
	ND_SCENE_SWAY_WOODY = 2u  /* Stiff woody trunk/crown sway */
} nd_scene_sway_kind_t;

/* Explicit flags for 3D mesh instances */
#define ND_SCENE_M3D_FLIP_X        (1u << 0)
#define ND_SCENE_M3D_CAN_SUBMERGE  (1u << 1)
#define ND_SCENE_M3D_TALL_TREE     (1u << 2) /* Eligible for 3-tier woody LOD0->LOD1->Impostor */
#define ND_SCENE_M3D_UNDERSTORY    (1u << 3) /* Uses understory stratum fade distances */
#define ND_SCENE_M3D_HAS_BIOME     (1u << 4) /* biome_id is valid (0..18) */
#define ND_SCENE_M3D_CAST_SHADOW   (1u << 5) /* Eligible for 3D tree-shadow pass */

/* Explicit flags for 2D atlas sprites */
#define ND_SCENE_SPR_CAN_SUBMERGE  (1u << 0)
#define ND_SCENE_SPR_HAS_BIOME     (1u << 1)
#define ND_SCENE_SPR_GLOW          (1u << 2)

/* 3D procedural mesh instance (40 bytes, naturally aligned) */
typedef struct {
	float    wx, wy, wz;     /* Canonical ground/anchor world position (wu) */
	float    width, height;  /* Target world dimensions (wu) */
	float    anchor_y;       /* Optional north shift (wu); 0 for flora/rocks */
	uint32_t tint_rgba;      /* Canonical 0xRRGGBBAA color */
	uint16_t mesh_id;        /* Valid 3D template ID (> 0) */
	uint8_t  style;          /* ND_BB_STYLE_* shading hint */
	uint8_t  sway_kind;      /* nd_scene_sway_kind_t */
	uint8_t  biome_id;       /* 0..18 when ND_SCENE_M3D_HAS_BIOME is set */
	uint8_t  flags;          /* ND_SCENE_M3D_* */
	uint16_t pad0;
} nd_scene_mesh3d_t;

_Static_assert(sizeof(nd_scene_mesh3d_t) == 36, "nd_scene_mesh3d_t must stay compact (36 bytes)");

/* Genuine 2D atlas sprite instance (56 bytes, naturally aligned) */
typedef struct {
	float    wx, wy, wz;
	float    width, height;
	float    anchor_y;
	float    water_z_off;
	float    u0, v0, u1, v1;
	uint32_t tint_rgba;
	uint8_t  style;          /* ND_BB_STYLE_* (never PARTICLE) */
	uint8_t  sway_kind;      /* nd_scene_sway_kind_t */
	uint8_t  biome_id;       /* 0..18 when ND_SCENE_SPR_HAS_BIOME is set */
	uint8_t  flags;          /* ND_SCENE_SPR_* */
	uint8_t  shadow_rx;      /* 3D ground contact shadow X radius (0 = auto) */
	uint8_t  shadow_ry;      /* 3D ground contact shadow Y radius (0 = auto) */
	uint16_t sort_id;        /* Deterministic tie-breaker for sprite sorting */
} nd_scene_sprite_t;

_Static_assert(sizeof(nd_scene_sprite_t) == 56, "nd_scene_sprite_t must stay compact (56 bytes)");

/* Particle quad instance (44 bytes, naturally aligned) */
typedef struct {
	float    wx, wy, wz;
	float    width, height;
	float    u0, v0, u1, v1;
	uint32_t tint_rgba;
	uint8_t  kind;           /* Particle subtype (spray, mist, ember, etc.) */
	uint8_t  pad[3];
} nd_scene_particle_t;

_Static_assert(sizeof(nd_scene_particle_t) == 44, "nd_scene_particle_t must stay compact (44 bytes)");

/* Dynamic local point light (32 bytes, naturally aligned) */
typedef struct {
	float wx, wy, wz;
	float r, g, b;
	float intensity;
	float radius;
} nd_scene_light_t;

_Static_assert(sizeof(nd_scene_light_t) == 32, "nd_scene_light_t must stay compact (32 bytes)");

/* Complete typed frame packet passed from Layer 1 (nd_seven) -> Layer 3 (GL) */
typedef struct {
	nd_scene_mesh3d_t   *mesh3d;
	uint32_t             mesh3d_count;
	uint32_t             mesh3d_cap;

	nd_flora_inst_t     *impostors;
	uint32_t             impostor_count;
	uint32_t             impostor_cap;

	const nd_grass_chunk_data_t * const *grass_chunks;
	uint32_t             grass_chunk_count;

	nd_mob_actor_in_t   *mobs;
	uint32_t             mob_count;
	uint32_t             mob_cap;
	float                mob_dt;

	nd_scene_sprite_t   *sprites;
	uint32_t             sprite_count;
	uint32_t             sprite_cap;

	nd_scene_particle_t *particles;
	uint32_t             particle_count;
	uint32_t             particle_cap;

	nd_scene_light_t    *lights;
	uint32_t             light_count;
	uint32_t             light_cap;

	const uint32_t      *atlas_rgba;

	/* Overflow telemetry (zero silent drops) */
	uint32_t             dropped_mesh3d;
	uint32_t             dropped_impostors;
	uint32_t             dropped_mobs;
	uint32_t             dropped_sprites;
	uint32_t             dropped_particles;
	uint32_t             dropped_lights;
} nd_seven_scene_t;

/* Initialize scene packet with caller-owned backing buffers (zero heap alloc). */
void nd_seven_scene_init(nd_seven_scene_t *scene,
                         nd_scene_mesh3d_t *mesh3d_buf, uint32_t mesh3d_cap,
                         nd_flora_inst_t *impostor_buf, uint32_t impostor_cap,
                         nd_mob_actor_in_t *mob_buf, uint32_t mob_cap,
                         nd_scene_sprite_t *sprite_buf, uint32_t sprite_cap,
                         nd_scene_particle_t *particle_buf, uint32_t particle_cap,
                         nd_scene_light_t *light_buf, uint32_t light_cap);

/* Reset all per-frame counts and drop counters (keeps buffer bindings). */
void nd_seven_scene_reset(nd_seven_scene_t *scene);

/* Typed append helpers (enforce budget caps & invariants; return true if accepted). */
bool nd_seven_scene_add_mesh3d(nd_seven_scene_t *scene, const nd_scene_mesh3d_t *item);
bool nd_seven_scene_add_impostor(nd_seven_scene_t *scene, const nd_flora_inst_t *inst);
bool nd_seven_scene_add_mob(nd_seven_scene_t *scene, const nd_mob_actor_in_t *mob);
bool nd_seven_scene_add_sprite(nd_seven_scene_t *scene, const nd_scene_sprite_t *spr);
bool nd_seven_scene_add_particle(nd_seven_scene_t *scene, const nd_scene_particle_t *pt);
bool nd_seven_scene_add_light(nd_seven_scene_t *scene, const nd_scene_light_t *light);

/* Deterministically sort sprites back-to-front along camera view axis (cos_y, sin_y)
 * relative to (cam_tx, cam_ty), breaking ties strictly by (wx, wy, wz, sort_id).
 * Never touches scene->mesh3d (3D meshes are depth-tested and bucketed by mesh_id). */
void nd_seven_scene_sort_sprites(nd_seven_scene_t *scene,
                                 float cam_tx, float cam_ty,
                                 float cos_y, float sin_y);

/* Deterministically sort particles back-to-front along camera view axis. */
void nd_seven_scene_sort_particles(nd_seven_scene_t *scene,
                                   float cam_tx, float cam_ty,
                                   float cos_y, float sin_y);

#ifdef __cplusplus
}
#endif

#endif /* ND_SEVEN_SCENE_H */
