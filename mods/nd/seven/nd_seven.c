/*
 * nd_seven.c — Seven 2.5D/3D Frame Orchestrator, Macro Backdrop Dispatch, Particles & Perf Telemetry.
 */

#include "nd_seven_internal.h"

static lam_particle_sys_t *s_water_particles = NULL;
static float s_prev_particle_time = 0.0f;
static float s_last_splash_emit_time = 0.0f;
static float s_last_spray_emit_time = 0.0f;
static float s_prev_lamb_wx = 0.0f;
static float s_prev_lamb_wy = 0.0f;
static float s_prev_lamb_vx = 0.0f;
static float s_prev_lamb_vy = 0.0f;
static int   s_prev_lamb_dir = -1;
static int   s_prev_lamb_walking = 0;
static int   s_prev_lamb_in_water = 0;
int   s_prev_player_swimming = 0;
static float seven_particle_surface_z(void *user_ctx, float wx, float wy)
{
	uint16_t world = user_ctx ? *(const uint16_t *)user_ctx : 0;
	int16_t w_lvl = 0;
	float gz = nd_seven_ground_elevation_f((int32_t)wx, (int32_t)wy);
	if (seven_has_water_at(world, (int32_t)wx, (int32_t)wy, &w_lvl) && (float)w_lvl > gz)
		return (float)w_lvl;
	return gz;
}
static const ar_node_t *s_visible_leaves[SEVEN_MAX_VISIBLE_LEAVES];
static size_t s_visible_leaf_count = 0;
typedef struct {
	int32_t  ox, oy, w, h;
	uint8_t  level;
	uint32_t rev;
} seven_leaf_bounds_t;
static seven_leaf_bounds_t s_front_leaf_bounds[SEVEN_MAX_VISIBLE_LEAVES];
static size_t s_front_leaf_count = 0;
static uint32_t s_last_ridge_culled_count = 0;
static uint32_t s_last_alt_planet_chunk_count = 0;
ar_frustum_t s_frame_frustum;
float s_frame_sag_radius = 16000.0f;
int s_frame_frustum_valid = 0;

float s_cam_focal_x = 0.0f;
float s_cam_focal_y = 0.0f;
float s_cam_focal_z = 0.0f;
float s_cam_eye_x = 0.0f;
float s_cam_eye_y = 285.8f;
float s_cam_eye_z = 408.8f;
float s_cam_dist = ND_SEVEN_CAM_DIST;
float s_frame_detail_scale = 1.0f;
float s_frame_anim_time = 0.0f;
uint32_t s_frame_dispatch_count = 0u;

static void seven_dispatch_macro_backdrop(int w, int h, const nd_client_state_t *st,
                                         float zoom, float eff_cam_dist)
{
	(void)zoom;
	ar_system_t *cs = nd_seven_get_chunk_sys();
	if (!cs) {
		s_visible_leaf_count = 0;
		s_frame_frustum_valid = 0;
		return;
	}

	int64_t lwx = 0, lwy = 0;
	nd_seven_world_pos(st, &lwx, &lwy);
	uint16_t world = (uint16_t)(st ? st->map_data.pos[3] : 0);
	float anim_t = nd_seven_get_anim_time();
	s_frame_anim_time = anim_t;
	s_frame_dispatch_count++;

	nd_planet_def_t cur_pdef;
	nd_seven_eval_planet_at_time(world, world, anim_t, &cur_pdef);
	const nd_planet_def_t *pdef = &cur_pdef;

	float dist = (eff_cam_dist > 1.0f) ? eff_cam_dist : ND_SEVEN_CAM_DIST;
	float lwz_est = nd_seven_ground_elevation_f((int32_t)lwx, (int32_t)lwy);
	int16_t lamb_wl_pre = 0;
	bool has_pre_water = seven_has_water_at(world, (int32_t)lwx, (int32_t)lwy, &lamb_wl_pre);
	float target_z = (has_pre_water && (float)lamb_wl_pre > lwz_est) ? (float)lamb_wl_pre : lwz_est;
	float cam_z_lift = nd_seven_cam_target_z_lift(dist);
	float cam_tz_est = target_z + cam_z_lift;
	float yaw_deg = nd_seven_get_yaw_deg();
	float cam_dx = 0.0f, cam_dy = 0.0f;
	nd_seven_cam_target_xy_offset(yaw_deg, dist, &cam_dx, &cam_dy);
	float cam_tx = (float)lwx + cam_dx;
	float cam_ty = (float)lwy + cam_dy;
	float eff_pitch = nd_seven_eval_effective_pitch(nd_seven_get_pitch_deg(), dist);
	float pitch_deg = nd_seven_clamp_cam_pitch(world, cam_tx, cam_ty, target_z,
	                                           dist, yaw_deg, eff_pitch);
	float yaw_rad = yaw_deg * (3.14159265358979323846f / 180.0f);
	float cos_y = cosf(yaw_rad);
	float sin_y = sinf(yaw_rad);
	float pitch_rad = pitch_deg * (3.14159265358979323846f / 180.0f);
	float cos_p = cosf(pitch_rad);
	float sin_p = sinf(pitch_rad);

	/* Compute origin-relative torus-Jacobian-calibrated tangent-space MVP for near-field scenery
	 * culling so horizontal/vertical frustum bounds match the 3D torus GPU projection at every
	 * latitude (2.0x East-West metric at outer equator, 0.40x at concave inner hub). */
	double theta_cam = 6.28318530717958647692 * ((double)lwy / (double)ND_SEVEN_WORLD_DIM_H);
	float torus_sx = (float)((6.28318530717958647692 * ((double)pdef->major_r + (double)pdef->minor_r * cos(theta_cam))) /
	                         (double)ND_SEVEN_WORLD_DIM_W);
	float torus_sy = (float)((6.28318530717958647692 * (double)pdef->minor_r) / (double)ND_SEVEN_WORLD_DIM_H);
	if (torus_sx < 0.05f) torus_sx = 0.05f;
	if (torus_sy < 0.05f) torus_sy = 0.05f;
	float flat_mvp[16];
	nd_seven_gl_compute_flat_mvp_ex((uint32_t)w, (uint32_t)h, 0.0f, 0.0f, cam_tz_est,
	                                dist, yaw_deg, pitch_deg, ND_SEVEN_CAM_FOV, flat_mvp);
	for (int r = 0; r < 4; r++) {
		flat_mvp[0 + r] *= torus_sx;
		flat_mvp[4 + r] *= torus_sy;
	}
	ar_frustum_from_matrix(&s_frame_frustum, flat_mvp);
	s_frame_frustum_valid = 1;

	/* Compute camera-origin-relative 3D curved-torus camera MVP (matches nd_seven_gl_begin_frame_ex bit-for-bit) */
	float mvp_3d[16], eye_rel[3], eye_abs[3];
	double ref_origin[3];
	nd_seven_gl_compute_mvp_rel_ex((uint32_t)w, (uint32_t)h, cam_tx, cam_ty, cam_tz_est,
	                               dist, yaw_deg, pitch_deg, ND_SEVEN_CAM_FOV,
	                               pdef, mvp_3d, ref_origin, eye_rel, eye_abs);

	float r_planet = pdef->minor_r;
	/* Global analytical Z bounds tightened per patch by nd_field_elevation_bounds & cached node bounds.
	 * On wet planets, water below sea_level - 2150 wu (~48 m) is optically opaque, so capping the
	 * culling AABB bottom at water_level - 2150 wu prevents 144,000 wu abyssal ocean stalks from
	 * bloating coarse quadtree AABBs while keeping the true seabed depth in vertex/water shaders. */
	float base_wl_cull = (float)nd_field_water_level(world);
	float z_min_cull = (base_wl_cull > -900.0f)
	                   ? (base_wl_cull - 2150.0f)
	                   : ((float)nd_field_active_min_elev_wu() - 256.0f);
	float z_max_cull =  nd_field_active_global_max_z();
	float cull_margin = 180.0f;
	s_frame_sag_radius = r_planet;

	s_frame_detail_scale = nd_seven_get_detail_scale();
	nd_seven_alt_profile_t alt_prof;
	nd_seven_eval_alt_profile(dist, s_frame_detail_scale,
	                          nd_seven_get_res_scale(),
	                          nd_seven_get_cloud_quality(), &alt_prof);
	float eff_res = alt_prof.eff_res_scale * nd_seven_get_drs_scale();
	if (eff_res < ND_SEVEN_RES_MIN) eff_res = ND_SEVEN_RES_MIN;
	if (eff_res > ND_SEVEN_RES_MAX) eff_res = ND_SEVEN_RES_MAX;
	nd_seven_gl_set_render_scales(eff_res, alt_prof.eff_cloud_scale);
	float ar_vp_w = fmaxf(1.0f, (float)w * eff_res);
	float ar_vp_h = fmaxf(1.0f, (float)h * eff_res);
	/* Keep angular chunk density invariant above 480p so 720p/1080p/4K viewports
	 * stay within the 224-leaf WebGL2 texture-array ceiling (zero cap-induced yaw flips). */
	float target_quad_px = alt_prof.target_quad_px * fmaxf(1.0f, ar_vp_h / 480.0f);
	float focal_px = (0.5f * ar_vp_h) / tanf(ND_SEVEN_CAM_FOV * 0.5f * (3.14159265358979323846f / 180.0f));
	float split_thresh = target_quad_px * 48.0f;
	float lod_px_scale = (split_thresh > 1e-4f) ? (focal_px / split_thresh) : 0.0f;
	nd_seven_gl_set_lod_morph_params(lod_px_scale, torus_sx, torus_sy);
	size_t max_leaves = SEVEN_MAX_VISIBLE_LEAVES;
	uint8_t min_lvl = alt_prof.min_level;

	seven_bounds_3d_ctx_t primary_bctx;
	memset(&primary_bctx, 0, sizeof(primary_bctx));
	primary_bctx.surf = corolla_torus((double)pdef->major_r, (double)pdef->minor_r);
	for (int i = 0; i < 9; i++)
		primary_bctx.pose.rot[i] = (double)pdef->rot[i];
	primary_bctx.pose.center[0] = (double)pdef->center[0];
	primary_bctx.pose.center[1] = (double)pdef->center[1];
	primary_bctx.pose.center[2] = (double)pdef->center[2];
	primary_bctx.ref_origin[0] = ref_origin[0];
	primary_bctx.ref_origin[1] = ref_origin[1];
	primary_bctx.ref_origin[2] = ref_origin[2];
	primary_bctx.eye_abs[0] = eye_abs[0];
	primary_bctx.eye_abs[1] = eye_abs[1];
	primary_bctx.eye_abs[2] = eye_abs[2];
	primary_bctx.world = world;
	primary_bctx.water_level = base_wl_cull;
	primary_bctx.use_analytical_bounds = true;
	primary_bctx.is_identity_pose = true;
	double min_rock_depth = (base_wl_cull > -900.0f)
	                        ? 2500.0
	                        : (-(double)nd_field_active_min_elev_wu() + 500.0);
	if (min_rock_depth < 2500.0) min_rock_depth = 2500.0;
	if ((double)pdef->major_r > (double)pdef->minor_r + min_rock_depth && (double)pdef->minor_r > min_rock_depth) {
		double u_cam = (double)lwx / (double)ND_SEVEN_WORLD_DIM_W;
		double v_cam = ((double)lwy / (double)ND_SEVEN_WORLD_DIM_H) + 0.5;
		corolla_frame_t cam_fr = {0};
		corolla_eval_frame(&primary_bctx.surf, u_cam, v_cam, 0.0, &cam_fr);
		double cam_p[3], cam_n[3];
		corolla_pose_point_to_inertial(&primary_bctx.pose, cam_fr.pos, cam_p);
		corolla_pose_vec_to_inertial(&primary_bctx.pose, cam_fr.norm, cam_n);
		double r_min_d = (double)pdef->minor_r;
		primary_bctx.tube_center[0] = cam_p[0] - r_min_d * cam_n[0];
		primary_bctx.tube_center[1] = cam_p[1] - r_min_d * cam_n[1];
		primary_bctx.tube_center[2] = cam_p[2] - r_min_d * cam_n[2];
		primary_bctx.tube_r_solid = r_min_d - min_rock_depth;
		primary_bctx.has_tube_occ = true;
	}

	ar_occluder_t *occ = nd_seven_gl_begin_terrain_occluder(mvp_3d, ref_origin, pdef);
	float prim_inner_r = pdef->major_r - pdef->minor_r;
	if (prim_inner_r < 1.0f) prim_inner_r = 1.0f;

	static uint16_t s_last_pop_world = 0xFFFFu;
	static float s_last_pop_dist = 0.0f;
	bool instant_jump = (!nd_seven_gl_curtain_lifted() ||
	                     s_visible_leaf_count == 0 || s_last_pop_world != world ||
	                     s_last_pop_dist <= 1.0f ||
	                     dist > s_last_pop_dist * 2.5f || dist < s_last_pop_dist * 0.4f);
	uint32_t max_pops_query = instant_jump ? 0u : 8u;
	s_last_pop_world = world;
	s_last_pop_dist = dist;

	float lod_anchor_rel[3] = { 0.0f, 0.0f, 0.0f };
	{
		double u_t = (double)cam_tx / (double)ND_SEVEN_WORLD_DIM_W;
		double v_t = ((double)cam_ty / (double)ND_SEVEN_WORLD_DIM_H) + 0.5;
		corolla_frame_t tgt_fr = {0};
		corolla_eval_frame(&primary_bctx.surf, u_t, v_t, (double)cam_tz_est, &tgt_fr);
		double tgt_p[3];
		corolla_pose_point_to_inertial(&primary_bctx.pose, tgt_fr.pos, tgt_p);
		lod_anchor_rel[0] = (float)(tgt_p[0] - ref_origin[0]);
		lod_anchor_rel[1] = (float)(tgt_p[1] - ref_origin[1]);
		lod_anchor_rel[2] = (float)(tgt_p[2] - ref_origin[2]);
	}

	ar_cull_opts_t opts = {
		.z_min = z_min_cull,
		.z_max = z_max_cull,
		.sag_radius = r_planet,
		.focal_x = (float)lwx,
		.focal_y = (float)lwy,
		.focal_z = target_z,
		.bounds_3d_fn = seven_torus_bounds_3d_cb,
		.cull_3d_fn = seven_torus_cull_3d_cb,
		.point_3d_fn = seven_torus_point_3d_cb,
		.bounds_ctx = &primary_bctx,
		.margin = cull_margin,
		.target_quad_px = target_quad_px,
		.viewport_w = ar_vp_w,
		.viewport_h = ar_vp_h,
		.min_level = min_lvl,
		.max_level = 14,
		.view_id = 0,
		.max_populates_per_query = max_pops_query,
		.split_hysteresis = 0.25f,
		.occluder = occ,
		.occluder_z_bias = 1.5f,
		.occluder_texel_bias = 0.0f,
		.occluder_concave_inv_r = 1.0f / prim_inner_r,
		.occluder_box_z_pad = 16.0f,
		.occluder_no_write = false,
		.use_cached_bounds = true,
		.cached_bounds_max_level = 3,
		.cached_bounds_pad = 32.0f,
		.use_lod_anchor = true,
		.lod_anchor_xyz = { lod_anchor_rel[0], lod_anchor_rel[1], lod_anchor_rel[2] },
		.lod_cam_dist = dist
	};

	if ((!s_seven_wq || stl_wq_thread_count(s_seven_wq) == 0u) && stl_job_worker_count() == 0)
		(void)stl_job_step(nd_seven_gl_curtain_lifted() ? 1u : 8u);
	ar_system_begin_frame(cs);
	s_visible_leaf_count = ar_system_query_matrix(cs, world, mvp_3d,
	                                              &opts, s_visible_leaves, max_leaves);
	size_t macro_count = s_visible_leaf_count;
	s_last_ridge_culled_count = occ ? occ->culled_count : 0u;
	nd_seven_gl_end_terrain_occluder(occ != NULL, s_last_ridge_culled_count);

	/* Re-evaluate focal elevation on the newly active View 0 leaves */
	float lwz = nd_seven_ground_elevation_f((int32_t)lwx, (int32_t)lwy);
	float cam_z = (has_pre_water && (float)lamb_wl_pre > lwz) ? (float)lamb_wl_pre : lwz;
	float lamb_light_z = nd_seven_lamb_elevation_f(st, (int32_t)lwx, (int32_t)lwy);
	if (has_pre_water && (float)lamb_wl_pre > lamb_light_z)
		lamb_light_z = (float)lamb_wl_pre;
	float hop_wu = nd_seven_get_hop_z() * 45.0f;

	s_cam_focal_x = (float)lwx;
	s_cam_focal_y = (float)lwy;
	s_cam_focal_z = cam_z;
	s_cam_dist = (dist > 1.0f) ? dist : ND_SEVEN_CAM_DIST;
	s_cam_eye_x = cam_tx + s_cam_dist * cos_p * sin_y;
	s_cam_eye_y = cam_ty + s_cam_dist * cos_p * cos_y;
	s_cam_eye_z = (cam_z + cam_z_lift) + s_cam_dist * sin_p;

	/* Begin 3D WebGL frame in pure C */
	float player_light_lift = 0.0f, player_swim_depth = -0.65f;
	nd_seven_player_form_metrics(nd_seven_player_form(), NULL,
	                             &player_light_lift, &player_swim_depth);
	nd_seven_gl_set_lamb_light((float)lwx, (float)lwy,
	                           lamb_light_z + hop_wu + player_light_lift,
	                           nd_seven_is_universe_owner(st) ? 1.0f : 0.0f);
	nd_seven_gl_begin_frame_ex((uint32_t)w, (uint32_t)h, cam_tx, cam_ty, cam_z + cam_z_lift,
	                           dist, yaw_deg, pitch_deg, ND_SEVEN_CAM_FOV,
	                           anim_t, pdef);

	/* Update lamb wake ribbon & step 3D splash / surf-spray particles */
	{
		int16_t lamb_wl = 0;
		int16_t base_wl = nd_field_water_level(world);
		bool has_loc_water = seven_has_water_at(world, (int32_t)lwx, (int32_t)lwy, &lamb_wl);
		float live_wl = has_loc_water
		                ? nd_seven_gl_eval_shore_swash((float)lwx, (float)lwy, (float)lamb_wl, (float)base_wl,
		                                               lwz, 0.0f, 0.0f, anim_t, pdef, NULL, NULL)
		                : (float)lamb_wl;
		float eff_wl = fmaxf((float)lamb_wl, live_wl);
		bool lamb_in_water = has_loc_water && (lwz < eff_wl + 0.65f);
		bool player_swimming = has_loc_water && (lwz < eff_wl - player_swim_depth);
		nd_seven_set_lamb_in_water(player_swimming ? 1 : 0);
		s_prev_player_swimming = player_swimming ? 1 : 0;
		/* Always lock focal_sea_level to the Lamb's actual local water table (or base sea level on dry land)
		 * so coarse terrain chunks containing distant perched mountain lakes never override billboard uSeaLevel. */
		nd_seven_gl_set_focal_water(lamb_in_water ? eff_wl : (float)base_wl);
		float wake_ground_z = lamb_in_water ? (lwz - ((float)lamb_wl - (float)base_wl)) : (float)base_wl + 10.0f;

		float lamb_render_z = lamb_light_z;
		float waterline_dy = lamb_in_water
		                     ? fmaxf(0.0f, fminf(6.5f, (lamb_render_z + 6.0f) - eff_wl))
		                     : 4.5f;
		float wake_inv_sin = 1.0f / fmaxf(0.18f, sin_p);
		float wake_wx = (float)lwx + (waterline_dy * wake_inv_sin) * sin_y;
		float wake_wy = (float)lwy + (waterline_dy * wake_inv_sin) * cos_y;

		int walking = nd_seven_get_walking();
		int dir = nd_seven_get_dir();
		nd_seven_gl_set_lamb_wake(wake_wx, wake_wy, wake_ground_z,
		                          dir, walking, anim_t);

		if (!s_water_particles)
			s_water_particles = lam_particle_sys_create(512, 42.0f);
		if (s_water_particles) {
			float dt = (s_prev_particle_time > 0.0f && anim_t >= s_prev_particle_time)
			           ? (anim_t - s_prev_particle_time) : 0.033f;
			if (dt > 0.12f || dt <= 0.0005f) dt = 0.016f;
			s_prev_particle_time = anim_t;

			/* 1. Sudden-movement impulse detection for lamb water droplets:
			 * Track velocity and acceleration so droplets burst when there is sudden movement
			 * (water entry, sudden start from standstill, sharp turn/reversal, or acceleration spike). */
			float dx = (s_prev_lamb_dir >= 0) ? ((float)lwx - s_prev_lamb_wx) : 0.0f;
			float dy = (s_prev_lamb_dir >= 0) ? ((float)lwy - s_prev_lamb_wy) : 0.0f;
			float dist_step = sqrtf(dx * dx + dy * dy);
			float cur_vx = (dist_step < 48.0f && dt > 0.001f) ? (dx / dt) : 0.0f;
			float cur_vy = (dist_step < 48.0f && dt > 0.001f) ? (dy / dt) : 0.0f;
			float dvx = cur_vx - s_prev_lamb_vx;
			float dvy = cur_vy - s_prev_lamb_vy;
			float accel = sqrtf(dvx * dvx + dvy * dvy) / fmaxf(dt, 0.012f);

			bool sudden_start = (walking && !s_prev_lamb_walking);
			bool sudden_turn  = (walking && s_prev_lamb_dir >= 0 && dir != s_prev_lamb_dir);
			bool water_entry  = (lamb_in_water && !s_prev_lamb_in_water && walking);
			bool accel_spike  = (walking && accel > 260.0f && dist_step > 0.25f);
			bool sudden_move  = sudden_start || sudden_turn || water_entry || accel_spike;

			s_prev_lamb_wx = (float)lwx;
			s_prev_lamb_wy = (float)lwy;
			s_prev_lamb_vx = cur_vx;
			s_prev_lamb_vy = cur_vy;
			s_prev_lamb_dir = dir;
			s_prev_lamb_walking = walking;
			s_prev_lamb_in_water = lamb_in_water ? 1 : 0;

			if (lamb_in_water && (eff_wl - lwz < 14.0f) && walking && dist < 1800.0f) {
				float min_interval = sudden_move ? 0.018f : 0.140f;
				if (sudden_move || (anim_t - s_last_splash_emit_time >= min_interval || anim_t < s_last_splash_emit_time)) {
					s_last_splash_emit_time = anim_t;
					float dir_vx = (dir == 3) ? 1.0f : (dir == 2 ? -1.0f : 0.0f);
					float dir_vy = (dir == 0) ? 1.0f : (dir == 1 ? -1.0f : 0.0f);
					float impulse_boost = sudden_move ? 1.35f : 0.78f;
					lam_particle_emitter_t em;
					memset(&em, 0, sizeof(em));
					em.x = wake_wx - dir_vx * 1.4f;
					em.y = wake_wy - dir_vy * 1.4f;
					em.z = eff_wl + 0.30f;
					em.spread_x = sudden_move ? 3.4f : 2.2f;
					em.spread_y = sudden_move ? 2.8f : 1.8f;
					em.spread_z = 0.22f;
					em.dir_x = -dir_vx * 0.68f;
					em.dir_y = -dir_vy * 0.68f;
					em.dir_z = sudden_move ? 0.88f : 0.74f;
					em.speed_min = 11.0f * impulse_boost;
					em.speed_max = 22.0f * impulse_boost;
					em.cone_spread = sudden_move ? 0.68f : 0.42f;
					em.size0_min = 0.54f;
					em.size0_max = sudden_move ? 0.88f : 0.74f;
					em.size1_min = 0.34f;
					em.size1_max = 0.56f;
					em.life_min = 0.22f;
					em.life_max = sudden_move ? 0.48f : 0.34f;
					em.drag = 0.95f;
					em.gravity_scale = 1.05f;
					em.restitution = -1.0f;
					em.rgba0 = sudden_move ? 0xFFFFFFC4u : 0xFFFFFF90u;
					em.rgba1 = 0xFFFFFF00u;
					em.count = water_entry ? 22u : (sudden_move ? 16u : 3u);
					em.kind = 1;
					lam_particle_emit(s_water_particles, &em);
				}
			}

			/* 2. Water-body wave-surge spindrift & shoreline wave-impact mist emitter:
			 * Triggered only where there is sudden wave movement (steep breaking crests or surging shore impact). */
			if (dist < 1800.0f && (anim_t - s_last_spray_emit_time >= 0.055f || anim_t < s_last_spray_emit_time)) {
				s_last_spray_emit_time = anim_t;
				uint32_t p_hash = (uint32_t)(anim_t * 53.0f) * 0x9E3779B9u;
				int spawned_batches = 0;
				for (int p_try = 0; p_try < 14 && spawned_batches < 2; p_try++) {
					p_hash ^= p_hash << 13;
					p_hash ^= p_hash >> 17;
					p_hash ^= p_hash << 5;
					int32_t ox = (int32_t)(p_hash & 0x1FFu) - 256;
					int32_t oy = (int32_t)((p_hash >> 9) & 0x1FFu) - 256;
					int32_t sx = (int32_t)lwx + ox;
					int32_t sy = (int32_t)lwy + oy;
					int16_t loc_wl = 0;
					if (!seven_has_water_at(world, sx, sy, &loc_wl))
						continue;
					float gz = nd_seven_ground_elevation_f(sx, sy);
					float depth = (float)loc_wl - gz;
					if (depth < -1.5f)
						continue;
					float w_gx = 0.0f, w_gy = 0.0f, w_crest = 0.0f;
					float w_h = nd_seven_gl_eval_water_waves((float)sx, (float)sy, anim_t, dist, 0.35f, &w_gx, &w_gy, &w_crest);
					float wave_slope = sqrtf(w_gx * w_gx + w_gy * w_gy);
					bool near_shore = (fabsf(depth) <= 2.4f);
					float foam = 0.0f;
					float sw_z = (float)loc_wl + w_h * 0.35f;
					float gx = 0.0f, gy = 0.0f, slope_mag = 0.0f;
					if (near_shore) {
						gx = (nd_seven_ground_elevation_f(sx + 4, sy) - nd_seven_ground_elevation_f(sx - 4, sy)) * 0.125f;
						gy = (nd_seven_ground_elevation_f(sx, sy + 4) - nd_seven_ground_elevation_f(sx, sy - 4)) * 0.125f;
						slope_mag = sqrtf(gx * gx + gy * gy);
						sw_z = nd_seven_gl_eval_shore_swash((float)sx, (float)sy, (float)loc_wl, (float)base_wl,
						                                    gz, gx, gy, anim_t, pdef, NULL, &foam);
					}
					/* Trigger spindrift only on sudden steep wave peaks or strong shore run-up surges */
					bool active_open_wave = (depth > 0.50f) && (w_crest > 0.30f && wave_slope > 0.32f);
					bool active_shore_wave = near_shore && (foam > 0.14f || (slope_mag > 0.08f && w_crest > 0.24f && w_h > 0.24f));
					if (active_open_wave || active_shore_wave) {
						lam_particle_emitter_t em;
						memset(&em, 0, sizeof(em));
						em.x = (float)sx;
						em.y = (float)sy;
						em.z = fmaxf((float)loc_wl, sw_z) + 0.35f;
						em.spread_x = 4.0f;
						em.spread_y = 4.0f;
						em.spread_z = 0.25f;
						if (active_shore_wave && slope_mag > 1e-3f) {
							em.dir_x = (gx / slope_mag) * 0.52f;
							em.dir_y = (gy / slope_mag) * 0.52f;
						} else {
							em.dir_x = 0.52f;
							em.dir_y = -0.45f;
						}
						em.dir_z = 0.85f;
						em.speed_min = 9.0f;
						em.speed_max = 19.0f;
						em.cone_spread = 0.62f;
						em.size0_min = 0.52f;
						em.size0_max = 0.82f;
						em.size1_min = 0.32f;
						em.size1_max = 0.55f;
						em.life_min = 0.22f;
						em.life_max = 0.46f;
						em.drag = 1.15f;
						em.gravity_scale = 0.95f;
						em.restitution = -1.0f;
						em.rgba0 = 0xFFFFFF98u;
						em.rgba1 = 0xFFFFFF00u;
						em.count = active_shore_wave ? 6u : 4u;
						em.kind = 2;
						lam_particle_emit(s_water_particles, &em);
						spawned_batches++;
					}
				}
			}

			lam_particle_step(s_water_particles, dt, 6.5f, -5.5f, 0.0f,
			                  seven_particle_surface_z, &world);
		}
	}

	/* s_visible_leaves is already ordered front-to-back by ar_system_update_view();
	 * copy leaf bounds into s_front_leaf_bounds[] in O(N) for introspection & diagnostics. */
	(void)cos_p;
	if (macro_count >= 1) {
		size_t copy_n = (macro_count <= SEVEN_MAX_VISIBLE_LEAVES) ? macro_count : SEVEN_MAX_VISIBLE_LEAVES;
		for (size_t a = 0; a < copy_n; a++) {
			const ar_node_t *nd = s_visible_leaves[a];
			if (!nd) {
				memset(&s_front_leaf_bounds[a], 0, sizeof(s_front_leaf_bounds[a]));
				continue;
			}
			s_front_leaf_bounds[a].ox = nd->ox;
			s_front_leaf_bounds[a].oy = nd->oy;
			s_front_leaf_bounds[a].w  = nd->w;
			s_front_leaf_bounds[a].h  = nd->h;
			s_front_leaf_bounds[a].level = nd->level;
			s_front_leaf_bounds[a].rev   = nd->rev;
		}
	}

	for (size_t m = 0; m < macro_count; m++) {
		const ar_node_t *node = s_visible_leaves[m];
		if (!node) continue;

		int16_t w_lvl_i = nd_field_water_level(world);
		bool has_water = ((node->flags & 1) != 0 || node->min_val <= ((int32_t)(w_lvl_i + 8) << 4));
		if (node->level <= 2 && (node->flags & 2) != 0 && node->samples &&
		    node->min_val > ((int32_t)(w_lvl_i + 8) << 4)) {
			uint32_t vcnt = node->vert_count;
			int16_t lake_wl = w_lvl_i;
			for (uint32_t vi = 0; vi < vcnt; vi++) {
				if (node->samples[vi].flags & 2) {
					int16_t s_wl = (int16_t)((uint16_t)node->samples[vi].attr[4] |
					                         ((uint16_t)node->samples[vi].attr[5] << 8));
					if (s_wl > lake_wl)
						lake_wl = s_wl;
				}
			}
			if (lake_wl > w_lvl_i) {
				w_lvl_i = lake_wl;
				has_water = true;
			}
		}
		float sea_lvl = has_water ? (float)w_lvl_i : ND_SEVEN_SEA_LEVEL_NONE;
		uint32_t vdim = node->vert_dim;

		nd_seven_gl_flush_terrain_chunk(world, node->level, node->rev,
		                                node->ox, node->oy, node->w, node->h,
		                                node->rgba, node->values,
		                                vdim, vdim,
		                                (uint32_t)w, (uint32_t)h,
		                                sea_lvl, pdef);

		/* Phase 4A: Layer 1 builds grass tufts on CPU on VBO cache miss; Layer 3 only uploads/draws */
		int32_t grass_grid_n = 0;
		if (nd_seven_gl_grass_wants_chunk(world, node->level, node->ox, node->oy,
		                                  node->w, node->h, &grass_grid_n)) {
			if (!nd_seven_gl_queue_cached_grass_chunk(world, node->level, node->rev,
			                                          node->ox, node->oy, node->w, node->h,
			                                          grass_grid_n, sea_lvl, pdef) &&
			    nd_seven_gl_can_build_grass_chunk()) {
				static nd_grass_tuft_t s_grass_build_scratch[ND_GRASS_MAX_TUFTS_PER_CHUNK];
				uint32_t tuft_cnt = nd_flora_build_grass_chunk(
					world, node->ox, node->oy, node->w, node->h,
					grass_grid_n, sea_lvl, node->values, node->rgba,
					vdim, vdim, NULL, 0u,
					s_grass_build_scratch, ND_GRASS_MAX_TUFTS_PER_CHUNK);
				nd_grass_chunk_data_t gdata;
				gdata.world      = world;
				gdata.level      = node->level;
				gdata.pad0       = 0u;
				gdata.rev        = node->rev;
				gdata.ox         = node->ox;
				gdata.oy         = node->oy;
				gdata.span_w     = node->w;
				gdata.span_h     = node->h;
				gdata.grid_n     = grass_grid_n;
				gdata.sea_level  = sea_lvl;
				gdata.tuft_count = tuft_cnt;
				gdata.tufts      = s_grass_build_scratch;
				nd_seven_gl_upload_grass_chunk(&gdata, pdef);
			}
		}
	}
	s_visible_leaf_count = macro_count;
	s_front_leaf_count = (macro_count <= SEVEN_MAX_VISIBLE_LEAVES) ? macro_count : SEVEN_MAX_VISIBLE_LEAVES;
	s_last_alt_planet_chunk_count = 0;

	/* Multi-Planet 3D Manifold Rendering:
	 * Evaluate the companion body's dynamic 3D Keplerian orbit & tilted spin pose at anim_t,
	 * and query libareole in camera-origin-relative space with true 3D curved-torus bounding boxes,
	 * normal-cone horizon culling, and the primary planet's shared 2D Hi-Z occluder (occluder_no_write). */
	{
		uint16_t alt_world = (world == 2) ? 1 : 2;
		nd_planet_def_t alt_pdef;
		nd_seven_eval_planet_at_time(alt_world, world, anim_t, &alt_pdef);

		ar_frustum_t frustum_3d;
		ar_frustum_from_matrix(&frustum_3d, mvp_3d);
		float body_rad = alt_pdef.major_r + alt_pdef.minor_r + 8000.0f;
		float alt_cx = (float)((double)alt_pdef.center[0] - ref_origin[0]);
		float alt_cy = (float)((double)alt_pdef.center[1] - ref_origin[1]);
		float alt_cz = (float)((double)alt_pdef.center[2] - ref_origin[2]);
		if (!nd_seven_is_alt_planet_occluded(eye_abs, dist, (float)lwx, (float)lwy, lwz,
		                                     pdef, &alt_pdef, body_rad) &&
		    ar_frustum_test_box(&frustum_3d,
		                        alt_cx - body_rad,
		                        alt_cy - body_rad,
		                        alt_cz - body_rad,
		                        alt_cx + body_rad,
		                        alt_cy + body_rad,
		                        alt_cz + body_rad)) {
			seven_bounds_3d_ctx_t alt_bctx;
			memset(&alt_bctx, 0, sizeof(alt_bctx));
			alt_bctx.surf = corolla_torus((double)alt_pdef.major_r, (double)alt_pdef.minor_r);
			for (int i = 0; i < 9; i++)
				alt_bctx.pose.rot[i] = (double)alt_pdef.rot[i];
			alt_bctx.pose.center[0] = (double)alt_pdef.center[0];
			alt_bctx.pose.center[1] = (double)alt_pdef.center[1];
			alt_bctx.pose.center[2] = (double)alt_pdef.center[2];
			alt_bctx.ref_origin[0] = ref_origin[0];
			alt_bctx.ref_origin[1] = ref_origin[1];
			alt_bctx.ref_origin[2] = ref_origin[2];
			alt_bctx.eye_abs[0] = eye_abs[0];
			alt_bctx.eye_abs[1] = eye_abs[1];
			alt_bctx.eye_abs[2] = eye_abs[2];
			alt_bctx.world = alt_world;
			alt_bctx.water_level = (float)nd_field_water_level(alt_world);
			alt_bctx.use_analytical_bounds = true;

			float alt_inner_r = alt_pdef.major_r - alt_pdef.minor_r;
			if (alt_inner_r < 1.0f) alt_inner_r = 1.0f;

			ar_cull_opts_t alt_opts = opts;
			alt_opts.view_id = 2;
			alt_opts.min_level = 10;
			alt_opts.max_level = 14;
			alt_opts.bounds_3d_fn = seven_torus_bounds_3d_cb;
			alt_opts.cull_3d_fn = seven_torus_cull_3d_cb;
			alt_opts.point_3d_fn = seven_torus_point_3d_cb;
			alt_opts.bounds_ctx = &alt_bctx;
			alt_opts.occluder = occ;
			alt_opts.occluder_no_write = true;
			alt_opts.occluder_concave_inv_r = 1.0f / alt_inner_r;
			alt_opts.occluder_box_z_pad = 0.0f;
			alt_opts.use_cached_bounds = false;
			alt_opts.use_lod_anchor = false;

			const ar_node_t *alt_visible[32];
			size_t alt_count = ar_system_query_matrix(cs, alt_world, mvp_3d, &alt_opts, alt_visible, 32);
			s_last_alt_planet_chunk_count = (uint32_t)alt_count;
			if (occ)
				s_last_ridge_culled_count = occ->culled_count;
			int16_t alt_wl_i = nd_field_water_level(alt_world);
			for (size_t m = 0; m < alt_count; m++) {
				const ar_node_t *node = alt_visible[m];
				if (!node) continue;
				uint32_t vdim = node->vert_dim;

				nd_seven_gl_flush_terrain_chunk(alt_world, node->level, node->rev,
				                                node->ox, node->oy, node->w, node->h,
				                                node->rgba, node->values,
				                                vdim, vdim,
				                                (uint32_t)w, (uint32_t)h,
				                                (float)alt_wl_i, &alt_pdef);
			}
		}
	}

	/* Sky-after-terrain Early-Z pass: draws only uncovered sky pixels at depth == 1.0 (GL_LEQUAL). */
	nd_seven_gl_flush_sky();

	/* The water queue is flushed after the sprites (nd_seven_render): the water pass composites what stands below the surface */
}
int nd_seven_shaders_ready(void)
{
	return nd_seven_gl_curtain_lifted() ? 1 : 0;
}

int nd_seven_boot_progress_pct(void)
{
	return (int)nd_seven_gl_boot_progress_pct();
}

void nd_seven_get_telemetry(nd_seven_gl_telemetry_t *out)
{
	nd_seven_gl_get_telemetry(out);
}
static void
seven_emit_particles_and_sort_batch(seven_frame_ctx_t *ctx)
{
	const float eff_cam_dist = ctx->eff_cam_dist;
	nd_seven_scene_t *scene = ctx->scene;

	/* Append active 3D water splash & surf-spray particles into scene->particles[] */
	if (s_water_particles && eff_cam_dist < 1800.0f && scene->particle_count < scene->particle_cap) {
		lam_particle_draw_t p_draw[256];
		size_t max_p = scene->particle_cap - scene->particle_count;
		if (max_p > 256) max_p = 256;
		size_t n_p = lam_particle_gather(s_water_particles, p_draw, max_p);
		for (size_t pi = 0; pi < n_p; pi++) {
			uint32_t p_alpha = p_draw[pi].rgba & 0xFFu;
			uint8_t p_seed = p_draw[pi].pad[0];
			uint32_t rgb_mask;
			if ((p_seed & 7u) <= 2u) {
				rgb_mask = 0xFFFFFF00u;
			} else if ((p_seed & 7u) <= 4u) {
				rgb_mask = 0xEAF8FF00u;
			} else if ((p_seed & 7u) <= 6u) {
				rgb_mask = 0xA4ECFF00u;
			} else {
				rgb_mask = 0x64B8F600u;
			}
			nd_scene_particle_t pt = {
				.wx = p_draw[pi].x,
				.wy = p_draw[pi].y,
				.wz = p_draw[pi].z,
				.width = p_draw[pi].size,
				.height = p_draw[pi].size * 1.15f,
				.u0 = 0.0f, .v0 = 0.0f, .u1 = 1.0f, .v1 = 1.0f,
				.tint_rgba = rgb_mask | p_alpha,
				.kind = p_draw[pi].kind,
			};
			(void)nd_seven_scene_add_particle(scene, &pt);
		}
	}

	/* Sort only genuine 2D sprites and particles back-to-front (zero 3D mesh sorting) */
	float cam_yaw_rad = nd_seven_get_yaw_deg() * (3.14159265358979323846f / 180.0f);
	float cam_cy = cosf(cam_yaw_rad);
	float cam_sy = sinf(cam_yaw_rad);
	nd_seven_scene_sort_sprites(scene, 0.0f, 0.0f, cam_cy, cam_sy);
	nd_seven_scene_sort_particles(scene, 0.0f, 0.0f, cam_cy, cam_sy);

	ctx->cam_cy = cam_cy;
	ctx->cam_sy = cam_sy;
}
static nd_seven_perf_t s_perf = {0};

static double seven_perf_now_ms(void)
{
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0.0;
	return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

void nd_seven_perf_set_enabled(int enabled)
{
	s_perf.enabled = enabled ? 1u : 0u;
	nd_seven_ground_perf_set(enabled ? 1 : 0);
	if (s_seven_chunk_sys)
		ar_system_set_timing_enabled(s_seven_chunk_sys, enabled != 0);
}

int nd_seven_perf_get_enabled(void)
{
	return (int)s_perf.enabled;
}

const nd_seven_perf_t *nd_seven_perf_last(void)
{
	return &s_perf;
}

void nd_seven_perf_reset(void)
{
	uint32_t en = s_perf.enabled;
	memset(&s_perf, 0, sizeof(s_perf));
	s_perf.enabled = en;
	(void)nd_seven_ground_perf_take_probes();
}

#define SCENE_MAX_MESH3D     131072u
#define SCENE_MAX_SPRITES    16384u
#define SCENE_MAX_PARTICLES  1024u
#define SCENE_MAX_LIGHTS     64u

static void seven_prewarm_terrain_boot(int w, int h, const nd_client_state_t *st)
{
	typedef struct {
		uint8_t level;
		int32_t ox;
		int32_t oy;
		int64_t dist2;
	} prewarm_tile_t;

	static uint32_t       s_prewarm_ticks = 0u;
	static uint16_t       s_prewarm_world = 0xFFFFu;
	static int64_t        s_prewarm_lwx = 0, s_prewarm_lwy = 0;
	static prewarm_tile_t s_prewarm_list[34];
	static uint32_t       s_prewarm_count = 0u;
	static uint32_t       s_prewarm_idx = 0u;

	(void)w;
	(void)h;

	/* Let tick 0 flush async GL shader compiles and Web Worker boot jobs first. */
	if (s_prewarm_ticks++ == 0u)
		return;

	ar_system_t *cs = nd_seven_get_chunk_sys();
	if (!cs)
		return;

	float zoom = nd_seven_get_zoom();
	float dist = ND_SEVEN_CAM_DIST / fmaxf(ND_SEVEN_ZOOM_MIN, zoom);
	nd_seven_alt_profile_t alt_prof;
	nd_seven_eval_alt_profile(dist, nd_seven_get_detail_scale(),
	                          nd_seven_get_res_scale(),
	                          nd_seven_get_cloud_quality(), &alt_prof);
	if (alt_prof.min_level > 1u)
		return;

	int64_t lwx = 0, lwy = 0;
	nd_seven_world_pos(st, &lwx, &lwy);
	uint16_t world = (uint16_t)(st ? st->map_data.pos[3] : 0);

	if (s_prewarm_world != world || s_prewarm_lwx != lwx || s_prewarm_lwy != lwy) {
		float yaw_rad = nd_seven_get_yaw_deg() * (3.14159265358979323846f / 180.0f);
		float sin_y = sinf(yaw_rad);
		float cos_y = cosf(yaw_rad);
		float fwd_x = -sin_y;
		float fwd_y = -cos_y;
		float right_x = cos_y;
		float right_y = -sin_y;
		float eye_x = (float)lwx + dist * 0.91f * sin_y;
		float eye_y = (float)lwy + dist * 0.91f * cos_y;
		uint32_t cnt = 0u;

		/* Level 0: view-cone culled near tiles ahead of the eye */
		int32_t fx0 = (int32_t)lroundf((float)lwx - dist * 0.55f * sin_y);
		int32_t fy0 = (int32_t)lroundf((float)lwy - dist * 0.55f * cos_y);
		int32_t c0x = ndw_fdiv(fx0, NDW_TILE_W);
		int32_t c0y = ndw_fdiv(fy0, NDW_TILE_H);
		float rad0 = 0.72f * (float)NDW_TILE_W;
		float max_fwd0 = dist * 2.1f + rad0;
		for (int dy = -2; dy <= 2; dy++) {
			for (int dx = -2; dx <= 2; dx++) {
				int32_t ox = (c0x + dx) * NDW_TILE_W;
				int32_t oy = (c0y + dy) * NDW_TILE_H;
				float tcx = (float)ox + 0.5f * (float)NDW_TILE_W;
				float tcy = (float)oy + 0.5f * (float)NDW_TILE_H;
				float vx = tcx - eye_x;
				float vy = tcy - eye_y;
				float fwd = vx * fwd_x + vy * fwd_y;
				float lat = fabsf(vx * right_x + vy * right_y);
				if (fwd < -rad0 || fwd > max_fwd0 || lat > fmaxf(0.0f, fwd) * 0.78f + rad0)
					continue;
				int64_t ddx = (int64_t)(ox + (NDW_TILE_W >> 1)) - lwx;
				int64_t ddy = (int64_t)(oy + (NDW_TILE_H >> 1)) - lwy;
				s_prewarm_list[cnt++] = (prewarm_tile_t){
					.level = 0u, .ox = ox, .oy = oy,
					.dist2 = ddx * ddx + ddy * ddy
				};
			}
		}
		for (uint32_t a = 1u; a < cnt; a++) {
			prewarm_tile_t key = s_prewarm_list[a];
			uint32_t b = a;
			while (b > 0u && s_prewarm_list[b - 1u].dist2 > key.dist2) {
				s_prewarm_list[b] = s_prewarm_list[b - 1u];
				b--;
			}
			s_prewarm_list[b] = key;
		}

		/* Level 1: view-cone culled mid-near tiles beyond level 0 */
		uint32_t l1_start = cnt;
		int32_t l1_w = NDW_TILE_W << 1;
		int32_t l1_h = NDW_TILE_H << 1;
		int32_t fx1 = (int32_t)lroundf((float)lwx - dist * 1.45f * sin_y);
		int32_t fy1 = (int32_t)lroundf((float)lwy - dist * 1.45f * cos_y);
		int32_t c1x = ndw_fdiv(fx1, l1_w);
		int32_t c1y = ndw_fdiv(fy1, l1_h);
		float rad1 = 0.72f * (float)l1_w;
		float min_fwd1 = dist * 1.2f - rad1;
		float max_fwd1 = dist * 4.2f + rad1;
		for (int dy = -1; dy <= 1; dy++) {
			for (int dx = -1; dx <= 1; dx++) {
				int32_t ox = (c1x + dx) * l1_w;
				int32_t oy = (c1y + dy) * l1_h;
				float tcx = (float)ox + 0.5f * (float)l1_w;
				float tcy = (float)oy + 0.5f * (float)l1_h;
				float vx = tcx - eye_x;
				float vy = tcy - eye_y;
				float fwd = vx * fwd_x + vy * fwd_y;
				float lat = fabsf(vx * right_x + vy * right_y);
				if (fwd < min_fwd1 || fwd > max_fwd1 || lat > fmaxf(0.0f, fwd) * 0.78f + rad1)
					continue;
				int64_t ddx = (int64_t)(ox + (l1_w >> 1)) - lwx;
				int64_t ddy = (int64_t)(oy + (l1_h >> 1)) - lwy;
				s_prewarm_list[cnt++] = (prewarm_tile_t){
					.level = 1u, .ox = ox, .oy = oy,
					.dist2 = ddx * ddx + ddy * ddy
				};
			}
		}
		for (uint32_t a = l1_start + 1u; a < cnt; a++) {
			prewarm_tile_t key = s_prewarm_list[a];
			uint32_t b = a;
			while (b > l1_start && s_prewarm_list[b - 1u].dist2 > key.dist2) {
				s_prewarm_list[b] = s_prewarm_list[b - 1u];
				b--;
			}
			s_prewarm_list[b] = key;
		}

		s_prewarm_world = world;
		s_prewarm_lwx = lwx;
		s_prewarm_lwy = lwy;
		s_prewarm_count = cnt;
		s_prewarm_idx = 0u;
	}

	if (s_prewarm_idx >= s_prewarm_count)
		return;

	/* Populate at most 1 uncached in-frustum tile synchronously per boot tick
	 * so every rAF tick stays under 16ms and pumps Web Worker + GL shader events
	 * with minimal CPU contention, while keeping zero AR_NODE_FLAG_DEFERRED. */
	ar_system_begin_frame(cs);
	while (s_prewarm_idx < s_prewarm_count) {
		const prewarm_tile_t *t = &s_prewarm_list[s_prewarm_idx++];
		const ar_node_t *ex = ar_system_find(cs, world, t->level, t->ox, t->oy);
		if (ex && (ex->flags & AR_NODE_FLAG_DEFERRED) == 0u)
			continue;
		(void)ar_system_ensure(cs, world, t->level, t->ox, t->oy);
		break;
	}
}

void nd_seven_render(uint32_t wu, uint32_t hu, const nd_client_state_t *st)
{
	int w = (int)wu, h = (int)hu;
	static drawable_3d_t       dr[MAX_DRAW];
	static nd_scene_mesh3d_t   s_scene_mesh3d[SCENE_MAX_MESH3D];
	static nd_mob_actor_in_t   s_scene_mobs[ND_MOB_GL_MAX_ACTORS];
	static nd_scene_sprite_t   s_scene_sprites[SCENE_MAX_SPRITES];
	static nd_scene_particle_t s_scene_particles[SCENE_MAX_PARTICLES];
	static nd_scene_light_t    s_scene_lights[SCENE_MAX_LIGHTS];

	if (w <= 0 || h <= 0)
		return;

	static double s_boot_t0_ms = -1.0;
	static double s_boot_elapsed_ms = -1.0;
	double frame_t0 = seven_perf_now_ms();
	if (s_boot_t0_ms < 0.0)
		s_boot_t0_ms = frame_t0;

	int perf_on = (s_perf.enabled != 0u);
	double t0 = frame_t0, t_sync = 0.0, t_macro = 0.0, t_near = 0.0;
	double t_bot = 0.0, t_sort = 0.0, t_scen = 0.0, t_gwc = 0.0, t_end = 0.0;
	size_t ar_pop_before = 0;
	if (perf_on) {
		(void)nd_seven_ground_perf_take_probes();
		if (s_seven_chunk_sys) {
			ar_stats_t as;
			ar_system_get_stats(s_seven_chunk_sys, &as);
			ar_pop_before = as.sampler_invocations_total;
			ar_system_reset_frame_metrics(s_seven_chunk_sys);
		}
	}

	nd_seven_sync_origin(st);
	if (perf_on)
		t_sync = seven_perf_now_ms();

	if (!nd_seven_gl_boot_step()) {
		seven_prewarm_terrain_boot(w, h, st);
		glViewport(0, 0, (GLsizei)w, (GLsizei)h);
		glClearColor(0.039f, 0.039f, 0.047f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		return;
	}

	atlas_load();

	float zoom = nd_seven_get_zoom();
	float eff_cam_dist = ND_SEVEN_CAM_DIST / zoom;

	/* Continuous 3D Terrain: Dispatch multi-scale leaf chunks from libareole (view_id = 0) */
	seven_dispatch_macro_backdrop(w, h, st, zoom, eff_cam_dist);
	if (perf_on)
		t_macro = seven_perf_now_ms();

	int map_w = (st && st->map_data.width > 0) ? (int)st->map_data.width : 7;
	int map_h = (st && st->map_data.height > 0) ? (int)st->map_data.height : 7;
	int px = st ? (int)st->map_data.player_x : 3;
	int py = st ? (int)st->map_data.player_y : 3;

	int obj_j0 = -py;
	int obj_j1 = map_h - 1 - py;
	int eff_lamb_row = ndw_fdiv(nd_seven_get_ly(), NDW_TILE_H);
	if (eff_lamb_row < obj_j0) eff_lamb_row = obj_j0;
	if (eff_lamb_row > obj_j1) eff_lamb_row = obj_j1;

	nd_seven_scene_t scene;
	nd_seven_scene_init(&scene,
	                    s_scene_mesh3d, SCENE_MAX_MESH3D,
	                    NULL, 0u,
	                    s_scene_mobs, ND_MOB_GL_MAX_ACTORS,
	                    s_scene_sprites, SCENE_MAX_SPRITES,
	                    s_scene_particles, SCENE_MAX_PARTICLES,
	                    s_scene_lights, SCENE_MAX_LIGHTS);

	float max_eff_sz = seven_max_eff_bb_size();
	seven_frame_ctx_t ctx = {
		.st = st,
		.eff_cam_dist = eff_cam_dist,
		.max_eff_sz = max_eff_sz,
		.max_scenery_cull = seven_billboard_cull_dist(max_eff_sz, max_eff_sz),
		.obj_i0 = -px,
		.obj_i1 = map_w - 1 - px,
		.obj_j0 = obj_j0,
		.obj_j1 = obj_j1,
		.eff_lamb_row = eff_lamb_row,
		.dr = dr,
		.scene = &scene,
	};

	seven_emit_near_room_billboards(&ctx);
	if (perf_on)
		t_near = seven_perf_now_ms();

	seven_emit_flora_detail(&ctx);
	if (perf_on)
		t_bot = seven_perf_now_ms();

	seven_emit_particles_and_sort_batch(&ctx);
	if (perf_on)
		t_sort = seven_perf_now_ms();

	seven_emit_flora_canopy_and_horizon(&ctx);
	if (perf_on)
		t_scen = seven_perf_now_ms();

	/* Water pass over seabed & submerged objects, clouds, and present */
	nd_seven_gl_flush_water();
	nd_seven_gl_flush_clouds();
	if (perf_on)
		t_gwc = seven_perf_now_ms();

	nd_seven_gl_end_frame();
	bool near_terr_ready = (s_visible_leaf_count > 0u || !s_seven_chunk_sys);
	if (near_terr_ready && s_seven_chunk_sys) {
		for (size_t li = 0; li < s_visible_leaf_count; li++) {
			const ar_node_t *ln = s_visible_leaves[li];
			if (ln && ln->level <= 1u && (ln->flags & AR_NODE_FLAG_DEFERRED) != 0u) {
				near_terr_ready = false;
				break;
			}
		}
	}
	nd_seven_gl_boot_mark_scene_ready(near_terr_ready,
	                                  nd_seven_mesh3d_is_ready());
	t_end = seven_perf_now_ms();
	if (s_boot_elapsed_ms < 0.0 && nd_seven_gl_curtain_lifted())
		s_boot_elapsed_ms = t_end - s_boot_t0_ms;
	nd_seven_gl_record_frame_timing((float)(t_end - frame_t0),
	                                (s_boot_elapsed_ms >= 0.0) ? (float)s_boot_elapsed_ms : -1.0f);
	if (perf_on) {
		s_perf.frame_count++;
		s_perf.total_ms              = (float)(t_end - t0);
		s_perf.sync_ms               = (float)(t_sync - t0);
		s_perf.macro_backdrop_ms     = (float)(t_macro - t_sync);
		s_perf.near_room_ms          = (float)(t_near - t_macro);
		s_perf.botanical_ms          = (float)(t_bot - t_near);
		s_perf.sort_batch_ms         = (float)(t_sort - t_bot);
		s_perf.scenery_ms            = (float)(t_scen - t_sort);
		s_perf.grass_water_clouds_ms = (float)(t_gwc - t_scen);
		s_perf.end_frame_ms          = (float)(t_end - t_gwc);
		s_perf.flora_probes          = nd_seven_ground_perf_take_probes();
		nd_seven_gl_get_perf_counters(&s_perf.terrain_chunks,
		                              &s_perf.bb_flushes,
		                              &s_perf.mesh3d_count,
		                              &s_perf.bb_count);
		nd_seven_gl_get_occlusion_stats(NULL, NULL, NULL,
		                                &s_perf.water_queued,
		                                &s_perf.cloud_queued);
		if (s_seven_chunk_sys) {
			ar_stats_t as;
			ar_metrics_t am;
			ar_system_get_stats(s_seven_chunk_sys, &as);
			ar_system_get_metrics(s_seven_chunk_sys, &am);
			s_perf.ar_populates = (as.sampler_invocations_total >= ar_pop_before)
				? (uint32_t)(as.sampler_invocations_total - ar_pop_before) : 0u;
			s_perf.ar_active_chunks = (uint32_t)as.active_chunks_last_frame;
			s_perf.ar_nodes_visited = am.frame_cands_evaluated;
			s_perf.ar_nodes_frustum_culled = am.frame_frustum_culled;
			s_perf.ar_nodes_occ_culled = am.frame_occ_culled;
			s_perf.ar_leaves_emitted = (uint32_t)s_visible_leaf_count;
			s_perf.ar_evictions = am.frame_evictions;
			s_perf.ar_probe_calls = am.frame_probes;
			s_perf.ar_probe_avg_steps_x100 = (am.frame_map_lookups > 0u)
				? (uint32_t)(((uint64_t)am.frame_map_probe_steps * 100ULL) / (uint64_t)am.frame_map_lookups) : 0u;
			s_perf.ar_update_ms = (float)am.us_query_total * 0.001f;
			s_perf.ar_populate_ms = (float)am.us_populate * 0.001f;
			s_perf.ar_occ_ms = (float)(am.us_occ_raster + am.us_occ_test) * 0.001f;
		} else {
			s_perf.ar_populates = 0u;
			s_perf.ar_active_chunks = 0u;
			s_perf.ar_nodes_visited = 0u;
			s_perf.ar_nodes_frustum_culled = 0u;
			s_perf.ar_nodes_occ_culled = 0u;
			s_perf.ar_leaves_emitted = 0u;
			s_perf.ar_evictions = 0u;
			s_perf.ar_probe_calls = 0u;
			s_perf.ar_probe_avg_steps_x100 = 0u;
			s_perf.ar_update_ms = 0.0f;
			s_perf.ar_populate_ms = 0.0f;
			s_perf.ar_occ_ms = 0.0f;
		}
	}
}

uint32_t nd_seven_last_visible_leaf_count(void)
{
	return (uint32_t)s_front_leaf_count;
}

uint32_t nd_seven_last_ridge_culled_count(void)
{
	return s_last_ridge_culled_count;
}

uint32_t nd_seven_last_alt_planet_chunk_count(void)
{
	return s_last_alt_planet_chunk_count;
}

int nd_seven_last_visible_leaf_bounds(uint32_t idx, int32_t *ox, int32_t *oy, int32_t *w, int32_t *h)
{
	if (idx >= s_front_leaf_count)
		return 0;
	if (ox) *ox = s_front_leaf_bounds[idx].ox;
	if (oy) *oy = s_front_leaf_bounds[idx].oy;
	if (w)  *w  = s_front_leaf_bounds[idx].w;
	if (h)  *h  = s_front_leaf_bounds[idx].h;
	return 1;
}
