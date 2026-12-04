#ifndef ND_SEVEN_H
#define ND_SEVEN_H

#include <stdint.h>
#include "nd/bcp.h"
#include <nd/seven-world.h>
#include <ttypt/areole.h>
#include "nd_seven_motion.h"
#include "nd_seven_objects.h"

/*
 * The 3D "seven" stage: the NeverDark map as one continuous, scrolling 3D world
 * with the seven-ways lamb as the player. Pure C, dual-compiled.
 */

/* Feed a key event. Returns 1 if the key drives the lamb (and was consumed). */
int nd_seven_key(const char *key, int down);
void nd_seven_reset_input(void);
void nd_spatial_resolver_invalidate(void);

/*
 * Advance the lamb by dt seconds. Returns the NeverDark move key ('h','j','k',
 * 'l') when the lamb walked into a neighbouring tile, else 0.
 */
int nd_seven_tick(const nd_client_state_t *st, float dt);

/* Render the 3D WebGL world around the lamb for a w x h viewport. */
void nd_seven_render(uint32_t w, uint32_t h, const nd_client_state_t *st);
int nd_seven_shaders_ready(void);
int nd_seven_boot_progress_pct(void);

/* Forget remembered tile glyphs (new session or world). */
void nd_seven_forget(void);
void nd_seven_drain_async(void);

/*
 * The objects Seven places in map tile (col, row) of md, in tile-local units
 * (NDW_TILE_W x NDW_TILE_H), back to front. Same layout the stage draws, so
 * other views (the lamina minimap) can mirror it. Returns the count.
 */
int nd_seven_tile_objects(const nd_map_data_t *md, int col, int row, ndw_obj_t out[NDW_MAX_OBJ]);

/*
 * The border warp grid of the tile at absolute pos (x, y, z, world), memoised
 * (it is a pure function of pos): Seven's ground and the lamina minimap share
 * it, so the biome borders have one shape in both. Never NULL; valid until a
 * later call may evict it.
 */
const ndw_warp_grid_t *nd_seven_warp_grid(const int16_t pos[4]);

void nd_seven_lamb(int *fx, int *fy, int *dir, int *walking);
void nd_seven_set_lamb(int fx, int fy);
void nd_seven_spot(uint32_t ref, int *sx, int *sy);

/* Interaction: detects if the lamb is near an interactable object or entity,
 * returns 1 and formats the command string (e.g. "get stick\n") into out. */
int nd_seven_action(const nd_client_state_t *st, char *out, size_t sz);
int nd_seven_action_execute(const nd_client_state_t *st, char *out, size_t sz);

/* Lamb feet relative to the map's player tile, after adopting the state's
 * current origin (so a map update and the lamb never disagree by a tile). */
void nd_seven_lamb_world(const nd_client_state_t *st, int *fx, int *fy);
void nd_seven_debug(int *pending, int *pos_x, int *pos_y, int *have_room);
int16_t nd_seven_lamb_elevation(const nd_client_state_t *st, int32_t wx, int32_t wy);
int nd_seven_is_universe_owner(const nd_client_state_t *st);

/* Local player avatar form cycle (0 = lamb default, 1..N-1 = character presets) */
int         nd_seven_player_form(void);
int         nd_seven_player_form_count(void);
const char *nd_seven_player_form_name(int form);
void        nd_seven_set_player_form(int form);
int         nd_seven_cycle_player_form(int delta);
void        nd_seven_player_form_metrics(int form, float *cam_lift_wu,
                                         float *light_lift_wu, float *swim_depth_wu);
int         nd_seven_player_is_human(void);
void        nd_seven_set_player_human(int human);
int         nd_seven_toggle_player_form(void);
float       nd_seven_player_age(void);
int         nd_seven_player_age_overridden(void);
void        nd_seven_set_player_age(float age);
float       nd_seven_adjust_player_age(float delta);
const char *nd_seven_player_age_stage_name(float age);

/* Unified multi-scale terrain chunk system */
ar_system_t *nd_seven_get_chunk_sys(void);

/* Camera zoom controls */
void nd_seven_set_zoom(float zoom);
void nd_seven_zoom_to(float zoom);
float nd_seven_get_zoom(void);
float nd_seven_get_zoom_target(void);
void nd_seven_zoom_in(void);
void nd_seven_zoom_out(void);

/* Free 3D orbit camera controls (yaw in [-180..180), pitch in [10..85] deg) */
void  nd_seven_set_cam_angles(float yaw_deg, float pitch_deg);
void  nd_seven_orbit_cam(float dyaw_deg, float dpitch_deg);
void  nd_seven_reset_cam(void);
void  nd_seven_cam_recenter_behind(float lamb_yaw_rad);
void  nd_seven_cam_auto_follow(float lamb_yaw_rad, float strength, float dt);
float nd_seven_cam_target_z_lift(float eff_cam_dist);
float nd_seven_get_yaw_deg(void);
float nd_seven_get_pitch_deg(void);
void  nd_seven_step_cam(float dt);
float nd_seven_clamp_cam_pitch(uint16_t world, float tx, float ty, float tz,
                               float dist, float yaw_deg, float pitch_deg);

/* Close-up Portrait Camera (P hotkey & Character Customizer) */
int   nd_seven_portrait_mode(void);
void  nd_seven_set_portrait_mode(int on, float char_yaw_rad);
int   nd_seven_toggle_portrait_mode(float char_yaw_rad);
void  nd_seven_set_portrait_drawer_open(int open);
void  nd_seven_cam_target_xy_offset(float yaw_deg, float eff_cam_dist,
                                    float *out_dx, float *out_dy);

/* User-adjustable billboard detail / draw distance scale (0.20f .. 2.50f, default 1.0f) */
void nd_seven_set_detail_scale(float scale);
float nd_seven_get_detail_scale(void);
void nd_seven_detail_in(void);
void nd_seven_detail_out(void);

#ifndef ND_SEVEN_DETAIL_MIN
#define ND_SEVEN_DETAIL_MIN         0.20f
#endif
#ifndef ND_SEVEN_DETAIL_MAX
#define ND_SEVEN_DETAIL_MAX         2.50f
#endif
#ifndef ND_SEVEN_DETAIL_STEP
#define ND_SEVEN_DETAIL_STEP        1.25f
#endif

/* Shared tree/scenery billboard distance-cull & terrain canopy-handoff geometry (unified in nd_seven_veg.h) */
#include "nd_seven_veg.h"

static inline float
nd_seven_bb_max_eff_size(float detail_scale)
{
	/* Preserve 0.35x detail cutoff (2,856 < 3,500) while extending ridge silhouettes at >= 0.45x */
	return nd_veg_bb_max_eff_size(detail_scale);
}

static inline void
nd_seven_tree_fade_bounds(float detail_scale, float *out_fade_start, float *out_cull_dist)
{
	nd_veg_stratum_t fc = nd_veg_stratum_scaled(ND_VEG_STRATUM_FAR_CANOPY, detail_scale);
	if (out_fade_start) *out_fade_start = fc.fade_out_lo;
	if (out_cull_dist)  *out_cull_dist  = fc.fade_out_hi;
}

/* Cloud & volumetric shadow quality levels */
#ifndef ND_CLOUD_QUALITY_OFF
#define ND_CLOUD_QUALITY_OFF        0
#define ND_CLOUD_QUALITY_LOW        1
#define ND_CLOUD_QUALITY_MEDIUM     2
#define ND_CLOUD_QUALITY_HIGH       3
#endif

/* Overall graphics quality presets */
#ifndef ND_QUALITY_LOW
#define ND_QUALITY_LOW              0
#define ND_QUALITY_MEDIUM           1
#define ND_QUALITY_HIGH             2
#define ND_QUALITY_CUSTOM           3
#endif

#ifndef ND_SEVEN_RES_MIN
#define ND_SEVEN_RES_MIN            0.25f
#endif
#ifndef ND_SEVEN_RES_MAX
#define ND_SEVEN_RES_MAX            1.00f
#endif
#ifndef ND_SEVEN_RES_STEP
#define ND_SEVEN_RES_STEP           0.05f
#endif

/* User-adjustable render resolution scale (0.25f .. 1.00f, default 1.00f) */
void nd_seven_set_res_scale(float scale);
float nd_seven_get_res_scale(void);
void nd_seven_res_in(void);
void nd_seven_res_out(void);
void nd_seven_scaled_dims(uint32_t w, uint32_t h, uint32_t *out_w, uint32_t *out_h);

/* Configurable cloud quality (ND_CLOUD_QUALITY_OFF .. ND_CLOUD_QUALITY_HIGH), MSAA (0/1), and FPS cap (0/30/60) */
void nd_seven_set_cloud_quality(int quality);
int nd_seven_get_cloud_quality(void);
void nd_seven_cycle_cloud_quality(void);

void nd_seven_set_msaa(int enabled);
int nd_seven_get_msaa(void);
void nd_seven_set_msaa_samples(int samples);
int nd_seven_get_msaa_samples(void);
void nd_seven_toggle_msaa(void);
void nd_seven_cycle_msaa(void);

void nd_seven_set_fps_cap(int fps);
int nd_seven_get_fps_cap(void);
void nd_seven_cycle_fps_cap(void);

void nd_seven_apply_quality_preset(int preset);
int nd_seven_get_quality_preset(void);
void nd_seven_cycle_quality_preset(void);

/* Closed-loop Dynamic Resolution Scaling (DRS, opt-in default 0) */
void nd_seven_set_drs(int enabled);
int nd_seven_get_drs(void);
void nd_seven_toggle_drs(void);
float nd_seven_get_drs_scale(void);

/* Diorama 2.5D & camera rendering constants (zero magic numbers) */
#define ND_SEVEN_SCALE              2
#ifndef ND_SEVEN_ZOOM_MIN
#define ND_SEVEN_ZOOM_MIN           0.00001f /* 100,000x deep space sector overview */
#endif
#ifndef ND_SEVEN_ZOOM_MAX
#define ND_SEVEN_ZOOM_MAX           8.0f     /* 8x magnification (inspection scale) */
#endif
#ifndef ND_SEVEN_ZOOM_STEP
#define ND_SEVEN_ZOOM_STEP          1.15f    /* Exponential step factor per key press */
#endif
#ifndef ND_SEVEN_DIORAMA_PITCH
#define ND_SEVEN_DIORAMA_PITCH      55.0f
#endif
#ifndef ND_SEVEN_ZELDA_PITCH
#define ND_SEVEN_ZELDA_PITCH        35.0f
#endif
#ifndef ND_SEVEN_ZELDA_ZOOM
#define ND_SEVEN_ZELDA_ZOOM         1.65f
#endif
#define ND_SEVEN_CAM_DIST           280.0f
#define ND_SEVEN_CAM_YAW            0.0f
#define ND_SEVEN_CAM_FOV            45.0f
#define ND_SEVEN_ANIM_TIME_FACTOR   0.05f
#define ND_SEVEN_SEA_LEVEL_NONE     (-999.0f)
#define ND_SEVEN_WATER_MAX_DEPTH    32

/* Planetary Torus Geometry & Celestial Sector Definitions: 2^16 x 2^16 rooms */
#define ND_SEVEN_WORLD_ROOMS_W      65536
#define ND_SEVEN_WORLD_ROOMS_H      65536
#define ND_SEVEN_WORLD_DIM_W        ((float)(ND_SEVEN_WORLD_ROOMS_W * NDW_TILE_W)) /* 10485760.0f */
#define ND_SEVEN_WORLD_DIM_H        ((float)(ND_SEVEN_WORLD_ROOMS_H * NDW_TILE_H)) /* 8388608.0f */

typedef struct {
	uint16_t world_id;
	float center[3];
	float major_r;
	float minor_r;
	float rot[9];
	float axial_tilt_rad;
	float spin_period;
} nd_planet_def_t;

const nd_planet_def_t *nd_seven_get_planet(uint16_t world);
void nd_seven_eval_planet_at_time(uint16_t world, uint16_t observer_world,
                                  float t_sec, nd_planet_def_t *out_pdef);

/* Multi-scale scenery billboard & 3D occlusion diagnostics (for unit verification) */
uint32_t nd_seven_last_mid_billboard_count(void);
int nd_seven_last_mid_billboard(uint32_t idx, float *x, float *y, float *z, float *w, float *h);
uint32_t nd_seven_last_visible_leaf_count(void);
uint32_t nd_seven_last_ridge_culled_count(void);
uint32_t nd_seven_last_alt_planet_chunk_count(void);
int nd_seven_last_visible_leaf_bounds(uint32_t idx, int32_t *ox, int32_t *oy, int32_t *w, int32_t *h);
int nd_seven_is_alt_planet_occluded(const float eye_3d[3], float dist,
                                    float lwx, float lwy, float lwz,
                                    const nd_planet_def_t *prim_pdef,
                                    const nd_planet_def_t *alt_pdef,
                                    float alt_body_rad);

/* Ridge occlusion query for water queue gating: returns 1 if the water chunk at
 * (ox, oy, span_w, span_h) would be fully occluded by the current ridge buffer. */
int nd_seven_is_water_ridge_occluded(int32_t ox, int32_t oy, int32_t span_w, int32_t span_h,
                                     const float flat_mvp[16], float lwx, float lwy, float r_planet);

/* Occlusion stats for HUD/debugging */
void nd_seven_gl_get_occlusion_stats(uint32_t *out_water_culled,
                                     uint32_t *out_cloud_culled,
                                     uint32_t *out_billboard_culled,
                                     uint32_t *out_water_queued,
                                     uint32_t *out_cloud_queued);

/* Botanical Micro-Ecology & Living Meadow Classifier:
 * Evaluates deterministic multi-octave noise + land-coupled botanical placement for (wx, wy).
 * Returns 1 if a meadow swatch/reed/flower is placed and populates out_zone, out_scale, and out_flip.
 * Returns 0 when submerged (elev_z <= water_level), on barren substrates, steep cliffs, or inside tree trunks. */
enum {
	ND_MEADOW_NONE       = 0,
	ND_MEADOW_REED       = 1,
	ND_MEADOW_WILDFLOWER = 2,
	ND_MEADOW_GRASS      = 3,
	ND_MEADOW_UNDERSTORY = 4,
	ND_MEADOW_TALL_GRASS = 5
};

int nd_seven_eval_meadow_area(int32_t wx, int32_t wy,
                              float elev_z, float water_level, float slope_mag,
                              unsigned biome, float near_tree_dist_sq,
                              int *out_zone, float *out_scale, int *out_flip);

int nd_seven_eval_meadow_tuft(int32_t wx, int32_t wy,
                              float elev_z, float water_level,
                              unsigned biome, float near_tree_dist_sq,
                              int *out_zone, int *out_flip);

int nd_seven_eval_meadow_lamb_occlusion(float wx_f, float wy_f,
                                        float lwx_f, float lwy_f,
                                        float *io_sort_y, float *io_scale);

/* Compute metric world-unit dimensions for an object with continuous woody-tree stature */
void nd_seven_calc_obj_dims(const ndw_obj_t *o, float sr_w, float sr_h,
                            float *out_w, float *out_h, float *out_ay);

/* Macro grove/glade ecology & alpine/slope krummholz dwarfing:
 * Returns grove density [0..1] (0 = sunlit open glade, 1 = shaded woodland grove) and
 * outputs krummholz stature multiplier [0.35..1.0] (dwarfed on high ridges & steep slopes). */
float nd_seven_eval_grove_ecology(int32_t wx, int32_t wy,
                                  float elev_z, float water_level, float slope_mag,
                                  unsigned biome, float *out_krummholz_scale);

/* Winding footpath / game-trail weight [0..1] synchronized with GPU ND_GLSL_TRAIL_FN.
 * Returns 1.0 in compacted trail core, tapering cleanly across trail shoulders to 0.0. */
float nd_seven_eval_trail_weight(float wx, float wy, float slope_mag);

/* Viewport LOD & Macro Chunk Thresholds (zero magic numbers) */
#define ND_SEVEN_STRATOSPHERE_ZOOM_THRESHOLD 0.25f  /* Camera zoom threshold below which macro quadtree LOD activates */
#define ND_SEVEN_FOCAL_WINDOW_RADIUS_ROOMS   3      /* 7x7 focal room grid radius around the player (-3..+3) */
#define ND_SEVEN_MACRO_LOD_MAX_DETAIL        3      /* Highest detail continuous LOD tier */
#define ND_SEVEN_MACRO_LOD_MID_LEVEL_CUTOFF  3      /* Quadtree level where mid-frequency LOD engages */
#define ND_SEVEN_MACRO_LOD_COARSE_LEVEL_CUTOFF 6    /* Quadtree level where coarse macro noise engages */
#define ND_SEVEN_BLEND_MAX_WEIGHT            128    /* Fixed-point blend weight denominator (0..128) */
#define ND_SEVEN_MAX_COLOR_CHANNEL           255    /* 8-bit color channel maximum value */

/* Frame-phase CPU profiler (zero overhead when disabled; updated in-place per frame) */
typedef struct {
	uint32_t enabled;
	uint32_t frame_count;
	float total_ms;
	float sync_ms;
	float macro_backdrop_ms;
	float near_room_ms;
	float botanical_ms;
	float sort_batch_ms;
	float scenery_ms;
	float grass_water_clouds_ms;
	float end_frame_ms;
	uint32_t terrain_chunks;
	uint32_t flora_probes;
	uint32_t bb_flushes;
	uint32_t mesh3d_count;
	uint32_t bb_count;
	uint32_t water_queued;
	uint32_t cloud_queued;
	uint32_t ar_populates;
	uint32_t ar_active_chunks;
	uint32_t ar_nodes_visited;
	uint32_t ar_nodes_frustum_culled;
	uint32_t ar_nodes_occ_culled;
	uint32_t ar_leaves_emitted;
	uint32_t ar_evictions;
	uint32_t ar_probe_calls;
	uint32_t ar_probe_avg_steps_x100;
	float ar_update_ms;
	float ar_populate_ms;
	float ar_occ_ms;
} nd_seven_perf_t;

void nd_seven_perf_set_enabled(int enabled);
int  nd_seven_perf_get_enabled(void);
const nd_seven_perf_t *nd_seven_perf_last(void);
void nd_seven_perf_reset(void);

/* Phase 6: Read-only per-frame render & boot telemetry snapshot (zero hot-path overhead) */
typedef struct {
	uint32_t frame_count;         /* Total 3D frames begun */
	uint32_t post_curtain_frames; /* 0 while booting; 1 on Frame 1 when curtain lifts */
	uint32_t boot_mask;           /* nd_seven_boot_state_t.ready_mask */
	uint32_t terrain_chunks;      /* Terrain chunks drawn this frame */
	uint32_t mesh3d_instances;    /* 3D mesh instances drawn this frame */
	uint32_t impostor_instances;  /* Octahedral impostor instances drawn (mid + far) */
	uint32_t grass_chunks;        /* Grass chunks drawn this frame */
	uint32_t sprite_instances;    /* 2D sprite instances drawn this frame */
	uint32_t mesh3d_draws;        /* 3D mesh instanced draw calls (opaque + alpha) */
	uint32_t impostor_draws;      /* Octahedral impostor draw calls (0..2) */
	uint32_t grass_draws;         /* Grass chunk instanced draw calls */
	uint32_t veg_passes;          /* Active vegetation shader passes (m3d opaque/alpha, impostor, grass) */
	uint8_t  curtain_lifted;      /* 1 once curtain lifted */
	uint8_t  boot_pct;            /* 0..100 boot readiness percentage */
	uint8_t  tier_b_done;         /* 1 once all Tier-B shaders linked */
	uint8_t  pad0;
	float    last_frame_ms;       /* Last rendered frame wall-clock submit time (ms) */
	float    boot_ms;             /* Wall-clock ms from first boot step to curtain lift */
} nd_seven_gl_telemetry_t;

void nd_seven_get_telemetry(nd_seven_gl_telemetry_t *out);

#endif /* ND_SEVEN_H */
