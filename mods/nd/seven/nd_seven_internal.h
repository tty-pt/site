#ifndef ND_SEVEN_INTERNAL_H
#define ND_SEVEN_INTERNAL_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <string.h>
#include <math.h>
#include <time.h>
#include <ttypt/lam.h>
#include <ttypt/areole.h>
#include <nd/seven-world.h>
#include <nd/field.h>
#include <nd/cover.h>
#include <nd/attr-bcp.h>
#include <ttypt/stl_job.h>
#include <ttypt/webgl.h>

#include "nd_seven.h"
#include "nd_seven_scene.h"
#include "nd_seven_atlas_draw.h"
#include "nd_seven_ground.h"
#include "nd_seven_motion.h"
#include "nd_seven_objects.h"
#include "nd_room_objects.h"
#include "nd_seven_gl.h"
#include "nd_flora_world.h"
#include "nd_seven_boot.h"
#include "nd_seven_jobs.h"
#include "nd_seven_customizer.h"

/* Shared frame constants */
#define SEVEN_MAX_VISIBLE_LEAVES     224
#define MAX_DRAW                     512
#define ALL_GPU_MAX_DRAW             24576
#define SCENERY_RAD_MAX_ROOMS        96
#define SEVEN_BB_MAX_EFF_SIZE        ND_SEVEN_BB_MAX_EFF_SIZE
#define SEVEN_BB_MAX_RIDGE_EFF_SIZE  ND_SEVEN_BB_MAX_RIDGE_EFF_SIZE
#define SEVEN_BB_DIST_PER_SIZE       ND_SEVEN_BB_DIST_PER_SIZE
#define SEVEN_BB_FADE_START_RATIO    ND_SEVEN_BB_FADE_START_RATIO

enum { D_OBJ, D_ENTITY, D_LOCAL_PLAYER };

typedef struct {
	corolla_surface_t surf;
	corolla_pose_t    pose;
	double            ref_origin[3];
	double            tube_center[3];
	double            tube_r_solid;
	float             eye_abs[3];
	uint16_t          world;
	float             water_level;
	bool              use_analytical_bounds;
	bool              has_tube_occ;
	bool              is_identity_pose;
} seven_bounds_3d_ctx_t;

typedef struct {
	int32_t wx, wy;        /* world position */
	int16_t wz;            /* ground elevation (block units) */
	float z_f;             /* continuous sub-pixel elevation */
	uint8_t what;
	ndw_obj_t obj;         /* D_OBJ */
	char ch;               /* D_ENTITY */
	uint8_t fg;
	uint8_t sprite_id;
	uint8_t flip;
	uint16_t entity_flags;
	uint32_t entity_ref;
	char name[32];
} drawable_3d_t;

typedef struct {
	const nd_client_state_t *st;
	float eff_cam_dist;
	float max_eff_sz;
	float max_scenery_cull;
	float cam_cy;
	float cam_sy;
	int obj_i0, obj_i1;
	int obj_j0, obj_j1;
	int eff_lamb_row;
	drawable_3d_t *dr;
	nd_seven_scene_t *scene;
} seven_frame_ctx_t;

/* Shared frame camera / frustum state (defined in nd_seven.c) */
extern ar_frustum_t s_frame_frustum;
extern float        s_frame_sag_radius;
extern int          s_frame_frustum_valid;
extern float        s_cam_focal_x;
extern float        s_cam_focal_y;
extern float        s_cam_focal_z;
extern float        s_cam_eye_x;
extern float        s_cam_eye_y;
extern float        s_cam_eye_z;
extern float        s_cam_dist;
extern float        s_frame_detail_scale;
extern float        s_frame_anim_time;
extern uint32_t     s_frame_dispatch_count;
extern int          s_prev_player_swimming;

/* Shared inline frustum & distance-fade helpers */
static inline bool seven_test_frustum_xy(float min_x, float min_y, float max_x, float max_y,
                                         float fx, float fy, float base_z_min, float base_z_max)
{
	if (!s_frame_frustum_valid)
		return true;
	float dx0 = min_x - fx, dx1 = max_x - fx;
	float dy0 = min_y - fy, dy1 = max_y - fy;
	float mx = (dx0 * dx0 > dx1 * dx1) ? (dx0 * dx0) : (dx1 * dx1);
	float my = (dy0 * dy0 > dy1 * dy1) ? (dy0 * dy0) : (dy1 * dy1);
	float r2_max = mx + my;
	float sag = r2_max * (1.0f / 2000000.0f);
	return ar_frustum_test_box(&s_frame_frustum,
	                           dx0, dy0, base_z_min - sag - 256.0f,
	                           dx1, dy1, base_z_max + 720.0f);
}

static inline int seven_test_frustum_xy_state(float min_x, float min_y, float max_x, float max_y,
                                              float fx, float fy, float base_z_min, float base_z_max)
{
	if (!s_frame_frustum_valid)
		return 2;
	float dx0 = min_x - fx, dx1 = max_x - fx;
	float dy0 = min_y - fy, dy1 = max_y - fy;
	float mx = (dx0 * dx0 > dx1 * dx1) ? (dx0 * dx0) : (dx1 * dx1);
	float my = (dy0 * dy0 > dy1 * dy1) ? (dy0 * dy0) : (dy1 * dy1);
	float r2_max = mx + my;
	float sag = r2_max * (1.0f / 2000000.0f);
	float min_z = base_z_min - sag - 256.0f;
	float max_z = base_z_max + 720.0f;
	int all_inside = 1;
	for (int i = 0; i < 6; i++) {
		float a = s_frame_frustum.planes[i][0];
		float b = s_frame_frustum.planes[i][1];
		float c = s_frame_frustum.planes[i][2];
		float d = s_frame_frustum.planes[i][3];
		float px = (a > 0.0f) ? dx1 : dx0;
		float py = (b > 0.0f) ? dy1 : dy0;
		float pz = (c > 0.0f) ? max_z : min_z;
		if (a * px + b * py + c * pz + d < 0.0f)
			return 0;
		if (all_inside) {
			float nx = (a > 0.0f) ? dx0 : dx1;
			float ny = (b > 0.0f) ? dy0 : dy1;
			float nz = (c > 0.0f) ? min_z : max_z;
			if (a * nx + b * ny + c * nz + d < 0.0f)
				all_inside = 0;
		}
	}
	return all_inside ? 2 : 1;
}

static inline float seven_max_eff_bb_size(void)
{
	return nd_seven_bb_max_eff_size(s_frame_detail_scale);
}

static inline float seven_billboard_cull_dist(float bw, float bh)
{
	float sz = nd_veg_coherent_cull_size(bw, bh, s_frame_detail_scale);
	return SEVEN_BB_DIST_PER_SIZE * s_frame_detail_scale * sz;
}

static inline float seven_eval_bubble_dist2_from_eye(float wx, float wy, float wz_mid)
{
	float vx = wx - s_cam_eye_x;
	float vy = wy - s_cam_eye_y;
	float vz = wz_mid - s_cam_eye_z;
	return vx * vx + vy * vy + vz * vz;
}

static inline float seven_eval_billboard_alpha(float wx, float wy, float wz,
                                               float bw, float bh)
{
	float cull_d = seven_billboard_cull_dist(bw, bh);
	if (cull_d <= 1.0f)
		return 0.0f;
	float d2 = seven_eval_bubble_dist2_from_eye(wx, wy, wz + 0.5f * bh);
	if (d2 >= cull_d * cull_d)
		return 0.0f;
	float start_d = cull_d * SEVEN_BB_FADE_START_RATIO;
	if (d2 <= start_d * start_d)
		return 1.0f;
	float d = sqrtf(d2);
	float t = (d - start_d) / (cull_d - start_d);
	return 1.0f - t * t * (3.0f - 2.0f * t);
}

static inline uint32_t seven_pack_white_alpha(float alpha)
{
	int a = (int)(alpha * 255.0f + 0.5f);
	if (a <= 0)
		return 0;
	if (a >= 255)
		return 0xFFFFFFFFu;
	return 0xFFFFFF00u | (uint32_t)a;
}

static inline uint32_t meadow_hash32(int32_t x, int32_t y, uint32_t seed)
{
	uint32_t h = seed ^ ((uint32_t)x * 0x9E3779B1u) ^ ((uint32_t)y * 0x85EBCA77u);
	return ndw_mix(h);
}

/* nd_seven_world_cull.c */
extern ar_system_t *s_seven_chunk_sys;
extern stl_wq_t    *s_seven_wq;
int   seven_has_water_at(uint16_t world, int32_t wx, int32_t wy, int16_t *out_wl);
float nd_seven_lamb_elevation_f(const nd_client_state_t *st, int32_t wx, int32_t wy);
void  seven_torus_bounds_3d_cb(void *bounds_ctx, float ox, float oy, float w, float h,
                               float z_min, float z_max,
                               float out_min[3], float out_max[3],
                               float out_center[3],
                               float *out_span_w, float *out_span_h);
void  seven_torus_point_3d_cb(void *bounds_ctx, float wx, float wy, float wz,
                              float out_pt[3]);
bool  seven_torus_cull_3d_cb(void *bounds_ctx, float ox, float oy, float w, float h,
                             float z_min, float z_max,
                             const float center_xyz[3], float span_w, float span_h);

/* nd_seven_customizer.c */
extern creature_dna_t   s_custom_dna;
extern creature_state_t s_custom_state;
extern int              s_custom_active;
extern int              s_custom_preset_form;
void seven_build_player_form_dna(int form, uint32_t seed,
                                 creature_dna_t *dna, creature_state_t *st_out);

/* nd_seven_meadow.c */
nd_cover_sample_t seven_eval_cover_hint(uint16_t world, int32_t wx, int32_t wy,
                                        float elev_z, float water_level, float slope_mag,
                                        unsigned biome);
int      meadow_lookup_rect(int zone, unsigned biome, uint32_t h, nd_seven_sprite_rect_t *out_rect);
uint32_t meadow_biome_tint(unsigned biome, int zone, uint32_t h, uint8_t alpha);

/* nd_seven_scene_build.c */
void seven_emit_near_room_billboards(seven_frame_ctx_t *ctx);

/* nd_seven_flora_emit.c */
void seven_emit_flora_detail(seven_frame_ctx_t *ctx);
void seven_emit_flora_canopy_and_horizon(seven_frame_ctx_t *ctx);

#endif /* ND_SEVEN_INTERNAL_H */
