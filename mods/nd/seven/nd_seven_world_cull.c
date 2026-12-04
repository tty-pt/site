/*
 * nd_seven_world_cull.c — Macro Chunk Sampler/Async Bridge, Water/Elevation Helpers, Planetary Orbit & 3D Torus Culling.
 */

#include "nd_seven_internal.h"

ar_system_t *s_seven_chunk_sys = NULL;
stl_wq_t *s_seven_wq = NULL;
static inline float seven_level_step_wu(uint8_t level)
{
	return s_seven_chunk_sys
		? ar_system_level_texel_span(s_seven_chunk_sys, level)
		: ((float)(NDW_TILE_W << (level < 16u ? level : 16u)) / 48.0f);
}

static void seven_macro_chunk_sampler(void *user_ctx, uint16_t world, uint8_t level,
                                     int32_t wx, int32_t wy, ar_sample_t *out)
{
	(void)user_ctx;
	float step_wu = seven_level_step_wu(level);
	nd_field_sample_t fs = nd_field_sample_step_f(world, step_wu, wx, wy);
	nd_comp_pack_field_sample(world, level, wx, wy, nd_field_water_level(world), &fs, out);
}

static void seven_macro_chunk_row_sampler(void *user_ctx, uint16_t world, uint8_t level,
                                          int32_t wy, int32_t ox, int32_t span_w,
                                          uint32_t count, ar_sample_t *out_row)
{
	(void)user_ctx;
	if (!out_row || count == 0)
		return;
	int16_t base_wl = nd_field_water_level(world);
	int32_t gdim = (count > 1u) ? (int32_t)(count - 1u) : 1;
	float step_wu = seven_level_step_wu(level);
	nd_field_sample_t row_fs[64];
	if (count <= 64u) {
		nd_field_sample_row_f(world, step_wu, wy, ox, span_w, count, row_fs);
		for (uint32_t c = 0; c < count; c++) {
			int32_t wx = ox + (int32_t)(((int64_t)c * span_w) / gdim);
			nd_comp_pack_field_sample(world, level, wx, wy, base_wl, &row_fs[c], &out_row[c]);
		}
	} else {
		for (uint32_t c = 0; c < count; c++) {
			int32_t wx = ox + (int32_t)(((int64_t)c * span_w) / gdim);
			nd_field_sample_t fs = nd_field_sample_step_f(world, step_wu, wx, wy);
			nd_comp_pack_field_sample(world, level, wx, wy, base_wl, &fs, &out_row[c]);
		}
	}
}

static void seven_macro_chunk_eval_row4(void *user_ctx, uint16_t world, uint8_t level,
                                        const int32_t wx[4], int32_t wy, ar_sample_t out[4])
{
	(void)user_ctx;
	int16_t base_wl = nd_field_water_level(world);
	float step_wu = seven_level_step_wu(level);
	nd_field_sample_t fs[4];
	nd_field_sample_4x_f(world, step_wu, wx, wy, fs);
	for (int k = 0; k < 4; k++)
		nd_comp_pack_field_sample(world, level, wx[k], wy, base_wl, &fs[k], &out[k]);
}

static uint8_t s_chunk_job_buf[sizeof(nd_job_chunk_out_hdr_t) +
                               64u * 64u * (sizeof(int32_t) + sizeof(uint32_t) + sizeof(ar_sample_t))];

static int32_t seven_ar_async_submit(void *ctx, uint16_t world, uint8_t level,
                                     int32_t ox, int32_t oy, int32_t w, int32_t h,
                                     uint32_t grid_dim, uint32_t default_rgba)
{
	(void)ctx;
	if (grid_dim == 0u || grid_dim > 63u)
		return 0;
	nd_job_chunk_in_t in;
	memset(&in, 0, sizeof(in));
	in.world        = world;
	in.level        = level;
	in.planet_bits  = nd_field_get_planet_bits();
	in.room_w       = nd_field_get_room_w();
	in.room_h       = nd_field_get_room_h();
	in.room_d       = nd_field_get_room_d();
	in.ox           = ox;
	in.oy           = oy;
	in.w            = w;
	in.h            = h;
	in.grid_dim     = grid_dim;
	in.default_rgba = default_rgba;
	size_t out_cap = nd_job_chunk_out_bytes(grid_dim);
	if (out_cap > sizeof(s_chunk_job_buf))
		return 0;
	stl_job_id_t id = stl_job_submit(ND_JOB_TERRAIN_CHUNK, &in, (uint32_t)sizeof(in),
	                                 (uint32_t)out_cap);
	return (int32_t)id;
}

static int seven_ar_async_poll_copy(void *ctx, int32_t job_id,
                                    int32_t *out_values, uint32_t *out_rgba,
                                    ar_sample_t *out_samples, uint32_t vert_count,
                                    int32_t *out_min_val, int32_t *out_max_val,
                                    uint32_t *out_flags)
{
	(void)ctx;
	if (job_id <= 0)
		return -1;
	stl_job_id_t id = (stl_job_id_t)job_id;
	stl_job_status_t st = stl_job_poll(id);
	if (st == STL_JOB_PENDING)
		return 0;
	if (st != STL_JOB_READY) {
		(void)stl_job_take(id, NULL, 0u);
		return -1;
	}
	int32_t got = stl_job_take(id, s_chunk_job_buf, (uint32_t)sizeof(s_chunk_job_buf));
	if (got < (int32_t)sizeof(nd_job_chunk_out_hdr_t))
		return -1;
	nd_job_chunk_out_hdr_t hdr;
	memcpy(&hdr, s_chunk_job_buf, sizeof(hdr));
	if (hdr.vert_count != vert_count)
		return -1;
	size_t need = sizeof(nd_job_chunk_out_hdr_t)
	            + (size_t)vert_count * (sizeof(int32_t) + sizeof(uint32_t) + sizeof(ar_sample_t));
	if ((size_t)got < need)
		return -1;
	const uint8_t *p = s_chunk_job_buf + sizeof(nd_job_chunk_out_hdr_t);
	size_t vals_sz = (size_t)vert_count * sizeof(int32_t);
	size_t rgba_sz = (size_t)vert_count * sizeof(uint32_t);
	size_t samp_sz = (size_t)vert_count * sizeof(ar_sample_t);
	if (out_values)  memcpy(out_values, p, vals_sz);
	p += vals_sz;
	if (out_rgba)    memcpy(out_rgba, p, rgba_sz);
	p += rgba_sz;
	if (out_samples) memcpy(out_samples, p, samp_sz);
	if (out_min_val) *out_min_val = hdr.min_val;
	if (out_max_val) *out_max_val = hdr.max_val;
	if (out_flags)   *out_flags   = hdr.flags;
	return 1;
}

static void seven_ar_async_discard(void *ctx, int32_t job_id)
{
	(void)ctx;
	if (job_id > 0)
		(void)stl_job_take((stl_job_id_t)job_id, NULL, 0u);
}

void nd_seven_drain_async(void)
{
	if (s_seven_wq)
		stl_wq_drain(s_seven_wq);
	if (s_seven_chunk_sys && (!s_seven_wq || stl_wq_thread_count(s_seven_wq) == 0u)) {
		while (ar_system_poll_async(s_seven_chunk_sys)) {
			if (stl_job_worker_count() == 0) {
				if (stl_job_step(8u) == 0u)
					break;
			} else {
#ifdef __wasm__
				break;
#else
				struct timespec ts = { 0, 500000L };
				nanosleep(&ts, NULL);
#endif
			}
		}
	}
	nd_seven_gl_drain_async();
}

ar_system_t *nd_seven_get_chunk_sys(void)
{
	if (!s_seven_chunk_sys) {
		if (!s_seven_wq)
			s_seven_wq = stl_wq_create("seven", 0, 256);
		ar_config_t cfg;
		memset(&cfg, 0, sizeof(cfg));
		cfg.base_w = NDW_TILE_W;
		cfg.base_h = NDW_TILE_H;
		cfg.grid_dim = 48;
		cfg.sampler = seven_macro_chunk_sampler;
		cfg.row_sampler = seven_macro_chunk_row_sampler;
		cfg.eval_row4 = seven_macro_chunk_eval_row4;
		cfg.max_active = 224;
		cfg.pool_capacity = 1024;
		cfg.max_levels = 17;
		cfg.default_rgba = 0xFF3C804Eu;
		cfg.period_x = (int32_t)ND_SEVEN_WORLD_DIM_W;
		cfg.period_y = (int32_t)ND_SEVEN_WORLD_DIM_H;
		cfg.max_populates_per_frame = 2;
		cfg.wq = s_seven_wq;
		cfg.samples_pool_capacity = 256;
		cfg.samples_max_level = 2;
		cfg.band_limited = true;
		s_seven_chunk_sys = ar_system_create_ex(&cfg);
		if (s_seven_chunk_sys && (!s_seven_wq || stl_wq_thread_count(s_seven_wq) == 0u)) {
			(void)stl_job_init(ND_WORKER_WASM_URL, 4, nd_seven_job_exec);
			ar_async_ops_t aops = {
				.submit    = seven_ar_async_submit,
				.poll_copy = seven_ar_async_poll_copy,
				.discard   = seven_ar_async_discard,
				.ctx       = NULL
			};
			ar_system_set_async_ops(s_seven_chunk_sys, &aops);
		}
		if (s_seven_chunk_sys && nd_seven_perf_get_enabled())
			ar_system_set_timing_enabled(s_seven_chunk_sys, true);
	}
	return s_seven_chunk_sys;
}

/* --- tile objects -------------------------------------------------------- */

int nd_seven_tile_objects(const nd_map_data_t *md, int col, int row, ndw_obj_t out[NDW_MAX_OBJ])
{
	ndw_tile_t t;
	int16_t pos[4];

	if (!md || md->width == 0 || md->height == 0 ||
	    col < 0 || row < 0 || col >= md->width || row >= md->height ||
	    col >= ND_MAP_GRID_WIDTH || row >= ND_MAP_GRID_HEIGHT)
		return 0;
	pos[0] = (int16_t)(md->pos[0] + col - md->player_x);
	pos[1] = (int16_t)(md->pos[1] - (row - md->player_y));
	pos[2] = md->pos[2];
	pos[3] = md->pos[3];
	t = nd_seven_convert_tile(&md->tiles[row * md->width + col]);
	return nd_room_tile_objects_cached(&t, pos, 0, out);
}
int seven_has_water_at(uint16_t world, int32_t wx, int32_t wy, int16_t *out_wl)
{
	int16_t base_wl = nd_field_water_level(world);
	int16_t wl = base_wl;
	int has_w = 0;

	ar_system_t *cs = nd_seven_get_chunk_sys();
	if (cs) {
		ar_sample_t s;
		if (ar_probe_view(cs, 0, world, wx, wy, &s)) {
			if (s.flags & 1) {
				has_w = 1;
				int16_t s_wl = (int16_t)((uint16_t)s.attr[4] | ((uint16_t)s.attr[5] << 8));
				if (s_wl > wl)
					wl = s_wl;
			}
		}
	} else {
		nd_field_sample_t fs = nd_field_sample(world, 3, wx, wy);
		wl = fs.water_level;
		has_w = fs.is_water || (wl > base_wl);
	}

	int16_t gz = nd_seven_ground_elevation(wx, wy);
	if (gz < base_wl)
		has_w = 1;

	int ti = ndw_fdiv(wx, NDW_TILE_W);
	int pos_y = -ndw_fdiv(wy, NDW_TILE_H);
	if (ti == -3 && pos_y == 0)
		has_w = 1;

	if (out_wl)
		*out_wl = wl;
	return has_w;
}

int16_t nd_seven_lamb_elevation(const nd_client_state_t *st, int32_t wx, int32_t wy)
{
	(void)st;
	return nd_seven_ground_elevation(wx, wy);
}

float nd_seven_lamb_elevation_f(const nd_client_state_t *st, int32_t wx, int32_t wy)
{
	(void)st;
	return nd_seven_ground_elevation_f(wx, wy);
}

int nd_seven_is_universe_owner(const nd_client_state_t *st)
{
	if (!st)
		return 0;
	if ((st->pres_flags & ND_REGION_UNIVERSE_OWNER) != 0)
		return 1;
	for (size_t i = 0; i < (size_t)st->entity_count && i < sizeof(st->entities) / sizeof(st->entities[0]); i++) {
		if (st->entities[i].ref == st->me && (st->entities[i].flags & ND_EF_UNIVERSE_OWNER) != 0)
			return 1;
	}
	const nd_stats_state_t *ss = (const nd_stats_state_t *)nd_client_ext_get(st, ND_ATTR_EXT_KEY);
	if (ss && ss->attr[ND_ATTR_WIZ] > 0)
		return 1;
	if (st->me == 1 && (st->pres_flags & ND_REGION_LOCKED) == 0)
		return 1;
	return 0;
}

/* Celestial Body Definitions */
static const nd_planet_def_t s_planets[] = {
	{
		.world_id = 0,
		.center = { 0.0f, 0.0f, 0.0f },
		.major_r = 2000000.0f,
		.minor_r = 1335000.0f,
		.rot = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f },
		.axial_tilt_rad = (float)ND_FIELD_WORLD0_AXIAL_TILT,
		.spin_period = ND_ASTRO_SOLAR_DAY_SEC
	},
	{
		.world_id = 1,
		.center = { 0.0f, 0.0f, 0.0f },
		.major_r = 2000000.0f,
		.minor_r = 1335000.0f,
		.rot = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f },
		.axial_tilt_rad = (float)ND_FIELD_WORLD0_AXIAL_TILT,
		.spin_period = ND_ASTRO_SOLAR_DAY_SEC
	},
	{
		.world_id = 2,
		.center = { 4500000.0f, -14000000.0f, -8500000.0f },
		.major_r =  800000.0f,
		.minor_r =  500000.0f,
		.rot = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f },
		.axial_tilt_rad = (float)ND_FIELD_MOON_AXIAL_TILT,
		.spin_period = (float)ND_FIELD_MOON_ORBIT_PERIOD
	},
};

const nd_planet_def_t *nd_seven_get_planet(uint16_t world)
{
	for (size_t i = 0; i < sizeof(s_planets) / sizeof(s_planets[0]); i++) {
		if (s_planets[i].world_id == world)
			return &s_planets[i];
	}
	return &s_planets[0];
}

void nd_seven_eval_planet_at_time(uint16_t world, uint16_t observer_world,
                                  float t_sec, nd_planet_def_t *out_pdef)
{
	if (!out_pdef)
		return;
	memset(out_pdef, 0, sizeof(*out_pdef));
	corolla_body_t body, obs_body;
	nd_field_world_body(world, &body);
	nd_field_world_body(observer_world, &obs_body);

	out_pdef->world_id = world;
	out_pdef->major_r = (float)body.surf.r_major;
	out_pdef->minor_r = (float)body.surf.r_minor;
	out_pdef->axial_tilt_rad = (float)body.axial_tilt_rad;
	out_pdef->spin_period = (float)body.spin_period;

	if (world == observer_world) {
		out_pdef->center[0] = 0.0f;
		out_pdef->center[1] = 0.0f;
		out_pdef->center[2] = 0.0f;
		out_pdef->rot[0] = 1.0f; out_pdef->rot[1] = 0.0f; out_pdef->rot[2] = 0.0f;
		out_pdef->rot[3] = 0.0f; out_pdef->rot[4] = 1.0f; out_pdef->rot[5] = 0.0f;
		out_pdef->rot[6] = 0.0f; out_pdef->rot[7] = 0.0f; out_pdef->rot[8] = 1.0f;
		return;
	}

	corolla_pose_t target_pose, obs_pose, rel_pose;
	corolla_eval_body_pose(&body, NULL, (double)t_sec, &target_pose);
	corolla_eval_body_pose(&obs_body, NULL, (double)t_sec, &obs_pose);
	corolla_pose_relative(&obs_pose, NULL, &target_pose, &rel_pose);

	out_pdef->center[0] = (float)rel_pose.center[0];
	out_pdef->center[1] = (float)rel_pose.center[1];
	out_pdef->center[2] = (float)rel_pose.center[2];
	for (int i = 0; i < 9; i++)
		out_pdef->rot[i] = (float)rel_pose.rot[i];
}

#define SEVEN_ELEV_BOUNDS_CACHE_SIZE 2048u
typedef struct {
	int32_t  ox;
	int32_t  oy;
	int32_t  w;
	int32_t  h;
	uint32_t planet_epoch;
	float    z_in_min;
	float    z_in_max;
	float    az0;
	float    az1;
	float    water_level;
	float    r_major;
	float    r_minor;
	double   abs_min[3];
	double   abs_max[3];
	double   abs_center[3];
	float    span_w;
	float    span_h;
	uint16_t world;
	uint8_t  valid;          /* bit 0: az0/az1 valid; bit 1: identity-pose AABB/center/span valid */
	uint8_t  use_analytical;
} seven_elev_bounds_entry_t; /* 2048 entries, L2-resident */
static seven_elev_bounds_entry_t s_elev_bounds_cache[SEVEN_ELEV_BOUNDS_CACHE_SIZE];

void seven_torus_bounds_3d_cb(void *bounds_ctx, float ox, float oy, float w, float h,
                                     float z_min, float z_max,
                                     float out_min[3], float out_max[3],
                                     float out_center[3],
                                     float *out_span_w, float *out_span_h)
{
	const seven_bounds_3d_ctx_t *ctx = (const seven_bounds_3d_ctx_t *)bounds_ctx;
	int32_t iox = (int32_t)floorf(ox);
	int32_t ioy = (int32_t)floorf(oy);
	int32_t iw  = (int32_t)ceilf(w);
	int32_t ih  = (int32_t)ceilf(h);
	uint32_t epoch = nd_field_get_planet_epoch();
	uint32_t hkey = ((uint32_t)iox * 2654435761u) ^
	                ((uint32_t)ioy * 2246822519u) ^
	                ((uint32_t)iw  * 3266489917u) ^
	                ((uint32_t)ih  * 668265263u)  ^
	                ((uint32_t)ctx->world * 374761393u);
	hkey ^= hkey >> 16;
	seven_elev_bounds_entry_t *ent = &s_elev_bounds_cache[hkey & (SEVEN_ELEV_BOUNDS_CACHE_SIZE - 1u)];
	bool key_match = ((ent->valid & 1u) != 0u &&
	                  ent->ox == iox && ent->oy == ioy &&
	                  ent->w == iw && ent->h == ih &&
	                  ent->world == ctx->world &&
	                  ent->planet_epoch == epoch);
	bool int_rect = ((float)iox == ox && (float)ioy == oy && (float)iw == w && (float)ih == h);
	uint8_t want_ana = ctx->use_analytical_bounds ? 1u : 0u;
	float rmaj_f = (float)ctx->surf.r_major;
	float rmin_f = (float)ctx->surf.r_minor;

	/* Fast path: identity-pose primary planet AABB/center/span hit -> 9 subtractions, zero trig */
	if (ctx->is_identity_pose && int_rect && key_match &&
	    (ent->valid & 2u) != 0u &&
	    ent->use_analytical == want_ana &&
	    ent->z_in_min == z_min && ent->z_in_max == z_max &&
	    ent->water_level == ctx->water_level &&
	    ent->r_major == rmaj_f && ent->r_minor == rmin_f) {
		if (out_min) {
			out_min[0] = (float)(ent->abs_min[0] - ctx->ref_origin[0]);
			out_min[1] = (float)(ent->abs_min[1] - ctx->ref_origin[1]);
			out_min[2] = (float)(ent->abs_min[2] - ctx->ref_origin[2]);
		}
		if (out_max) {
			out_max[0] = (float)(ent->abs_max[0] - ctx->ref_origin[0]);
			out_max[1] = (float)(ent->abs_max[1] - ctx->ref_origin[1]);
			out_max[2] = (float)(ent->abs_max[2] - ctx->ref_origin[2]);
		}
		if (out_center) {
			out_center[0] = (float)(ent->abs_center[0] - ctx->ref_origin[0]);
			out_center[1] = (float)(ent->abs_center[1] - ctx->ref_origin[1]);
			out_center[2] = (float)(ent->abs_center[2] - ctx->ref_origin[2]);
		}
		if (out_span_w) *out_span_w = ent->span_w;
		if (out_span_h) *out_span_h = ent->span_h;
		return;
	}

	float z0 = z_min, z1 = z_max;
	if (ctx->use_analytical_bounds) {
		float az0, az1;
		if (key_match) {
			az0 = ent->az0;
			az1 = ent->az1;
		} else {
			az0 = -2150.0f;
			az1 = nd_field_active_global_max_z();
			nd_field_elevation_bounds(ctx->world, iox, ioy, iw, ih, &az0, &az1);
			ent->ox = iox;
			ent->oy = ioy;
			ent->w = iw;
			ent->h = ih;
			ent->planet_epoch = epoch;
			ent->az0 = az0;
			ent->az1 = az1;
			ent->world = ctx->world;
			ent->valid = 1u;
		}
		if (az0 > z0) z0 = az0;
		if (az1 < z1) z1 = az1;
	}
	/* Preserve ocean / sea surface within the bounding volume so water chunks are never clipped */
	if (z0 <= ctx->water_level + 8.0f && z1 < ctx->water_level + 8.0f)
		z1 = ctx->water_level + 8.0f;
	if (z0 > z1)
		z0 = z1;

	double u0 = (double)ox / (double)ND_SEVEN_WORLD_DIM_W;
	double du = (double)w / (double)ND_SEVEN_WORLD_DIM_W;
	double v0 = ((double)oy / (double)ND_SEVEN_WORLD_DIM_H) + 0.5;
	double dv = (double)h / (double)ND_SEVEN_WORLD_DIM_H;

	double R_maj = ctx->surf.r_major;
	double r_min = ctx->surf.r_minor;
	double theta_mid = COROLLA_TWO_PI * (v0 + 0.5 * dv - 0.5);
	double r_ring = R_maj + r_min * cos(theta_mid);
	float span_w_f = (float)(COROLLA_TWO_PI * r_ring * fabs(du));
	float span_h_f = (float)(COROLLA_TWO_PI * r_min * fabs(dv));

	if (ctx->is_identity_pose && int_rect) {
		double abs_min[3], abs_max[3];
		corolla_patch_aabb(&ctx->surf, &ctx->pose, NULL, u0, v0, du, dv,
		                   (double)z0, (double)z1, abs_min, abs_max);
		double u_mid = u0 + 0.5 * du;
		double v_mid = v0 + 0.5 * dv;
		double h_mid = 0.5 * ((double)z0 + (double)z1);
		corolla_frame_t fr = {0};
		corolla_eval_frame(&ctx->surf, u_mid, v_mid, h_mid, &fr);

		ent->ox = iox;
		ent->oy = ioy;
		ent->w = iw;
		ent->h = ih;
		ent->planet_epoch = epoch;
		ent->world = ctx->world;
		ent->z_in_min = z_min;
		ent->z_in_max = z_max;
		ent->water_level = ctx->water_level;
		ent->r_major = rmaj_f;
		ent->r_minor = rmin_f;
		ent->use_analytical = want_ana;
		for (int k = 0; k < 3; k++) {
			ent->abs_min[k] = abs_min[k];
			ent->abs_max[k] = abs_max[k];
			ent->abs_center[k] = fr.pos[k];
		}
		ent->span_w = span_w_f;
		ent->span_h = span_h_f;
		ent->valid = (uint8_t)((ctx->use_analytical_bounds ? 1u : (ent->valid & 1u)) | 2u);

		if (out_min) {
			out_min[0] = (float)(abs_min[0] - ctx->ref_origin[0]);
			out_min[1] = (float)(abs_min[1] - ctx->ref_origin[1]);
			out_min[2] = (float)(abs_min[2] - ctx->ref_origin[2]);
		}
		if (out_max) {
			out_max[0] = (float)(abs_max[0] - ctx->ref_origin[0]);
			out_max[1] = (float)(abs_max[1] - ctx->ref_origin[1]);
			out_max[2] = (float)(abs_max[2] - ctx->ref_origin[2]);
		}
		if (out_center) {
			out_center[0] = (float)(fr.pos[0] - ctx->ref_origin[0]);
			out_center[1] = (float)(fr.pos[1] - ctx->ref_origin[1]);
			out_center[2] = (float)(fr.pos[2] - ctx->ref_origin[2]);
		}
		if (out_span_w) *out_span_w = span_w_f;
		if (out_span_h) *out_span_h = span_h_f;
		return;
	}

	double bmin[3], bmax[3];
	corolla_patch_aabb(&ctx->surf, &ctx->pose, ctx->ref_origin, u0, v0, du, dv,
	                   (double)z0, (double)z1, bmin, bmax);
	if (out_min) {
		out_min[0] = (float)bmin[0];
		out_min[1] = (float)bmin[1];
		out_min[2] = (float)bmin[2];
	}
	if (out_max) {
		out_max[0] = (float)bmax[0];
		out_max[1] = (float)bmax[1];
		out_max[2] = (float)bmax[2];
	}
	if (out_center) {
		double u_mid = u0 + 0.5 * du;
		double v_mid = v0 + 0.5 * dv;
		double h_mid = 0.5 * ((double)z0 + (double)z1);
		corolla_frame_t fr = {0};
		corolla_eval_frame(&ctx->surf, u_mid, v_mid, h_mid, &fr);
		double p_world[3];
		corolla_pose_point_to_inertial(&ctx->pose, fr.pos, p_world);
		out_center[0] = (float)(p_world[0] - ctx->ref_origin[0]);
		out_center[1] = (float)(p_world[1] - ctx->ref_origin[1]);
		out_center[2] = (float)(p_world[2] - ctx->ref_origin[2]);
	}
	if (out_span_w) *out_span_w = span_w_f;
	if (out_span_h) *out_span_h = span_h_f;
}

void seven_torus_point_3d_cb(void *bounds_ctx, float wx, float wy, float wz,
                                    float out_xyz[3])
{
	const seven_bounds_3d_ctx_t *ctx = (const seven_bounds_3d_ctx_t *)bounds_ctx;
	double u = (double)wx / (double)ND_SEVEN_WORLD_DIM_W;
	double v = ((double)wy / (double)ND_SEVEN_WORLD_DIM_H) + 0.5;
	corolla_frame_t fr = {0};
	corolla_eval_frame(&ctx->surf, u, v, (double)wz, &fr);
	double p_world[3];
	corolla_pose_point_to_inertial(&ctx->pose, fr.pos, p_world);
	out_xyz[0] = (float)(p_world[0] - ctx->ref_origin[0]);
	out_xyz[1] = (float)(p_world[1] - ctx->ref_origin[1]);
	out_xyz[2] = (float)(p_world[2] - ctx->ref_origin[2]);
}

/* Planetary Normal-Cone / Horizon Limb Culling Callback:
 * Rejects manifold quadtree nodes whose entire surface normal cone faces away from the camera eye
 * (beyond the planetary horizon limb or on the far side of the torus), accounting for normal
 * curvature alpha, finite patch parallax asin(r_patch / vlen), and analytical mountain limb dip. */
bool seven_torus_cull_3d_cb(void *bounds_ctx, float ox, float oy, float w, float h,
                                   float z_min, float z_max,
                                   const float center_xyz[3], float span_w, float span_h)
{
	(void)center_xyz;
	const seven_bounds_3d_ctx_t *ctx = (const seven_bounds_3d_ctx_t *)bounds_ctx;
	if (!ctx)
		return true;

	double du = fabs((double)w / (double)ND_SEVEN_WORLD_DIM_W);
	double dv = fabs((double)h / (double)ND_SEVEN_WORLD_DIM_H);
	/* Maximum angular half-angle of normal variation across the patch [u0..u0+du, v0..v0+dv]:
	 * On a torus, normal depends on phi = 2*pi*u and theta = 2*pi*v, so max normal angle from center is pi*sqrt(du^2 + dv^2). */
	float alpha = (float)(3.14159265358979323846 * sqrt(du * du + dv * dv));
	if (alpha >= 1.15f)
		return true; /* Allow very coarse planetary root quadrants to subdivide first */

	double u_mid = ((double)ox + 0.5 * (double)w) / (double)ND_SEVEN_WORLD_DIM_W;
	double v_mid = (((double)oy + 0.5 * (double)h) / (double)ND_SEVEN_WORLD_DIM_H) + 0.5;
	double h_mid = 0.5 * ((double)z_min + (double)z_max);

	corolla_frame_t fr = {0};
	corolla_eval_frame(&ctx->surf, u_mid, v_mid, h_mid, &fr);

	double p_world[3], n_world[3];
	corolla_pose_point_to_inertial(&ctx->pose, fr.pos, p_world);
	corolla_pose_vec_to_inertial(&ctx->pose, fr.norm, n_world);

	double vx = (double)ctx->eye_abs[0] - p_world[0];
	double vy = (double)ctx->eye_abs[1] - p_world[1];
	double vz = (double)ctx->eye_abs[2] - p_world[2];
	double vlen = sqrt(vx * vx + vy * vy + vz * vz);
	double r_patch = 0.5 * sqrt((double)span_w * (double)span_w + (double)span_h * (double)span_h) +
	                 0.5 * fabs((double)(z_max - z_min)) + 64.0;
	if (vlen <= r_patch * 1.15)
		return true; /* Eye is inside or adjacent to patch bounding sphere: never horizon-cull */

	/* Exact inscribed solid-rock tube-ball eclipse test:
	 * The ball B(tube_center, r_min - 2500) centered on the torus core ring directly beneath the
	 * camera lies 100% inside solid planetary rock at every latitude (outer, polar, and concave inner)
	 * whenever R > r + 2500. Any patch whose bounding sphere lies inside its shadow cone is invisible. */
	if (ctx->has_tube_occ && ctx->tube_r_solid > 1.0) {
		double ux = ctx->tube_center[0] - (double)ctx->eye_abs[0];
		double uy = ctx->tube_center[1] - (double)ctx->eye_abs[1];
		double uz = ctx->tube_center[2] - (double)ctx->eye_abs[2];
		double dc = sqrt(ux * ux + uy * uy + uz * uz);
		double sag_pad = (1.0 - cos(0.5 * (double)alpha)) * (ctx->surf.r_major + ctx->surf.r_minor);
		double r_occ_patch = r_patch * 1.05 + sag_pad;
		if (dc > ctx->tube_r_solid && vlen > dc && vlen > r_occ_patch * 1.05) {
			double ratio = ctx->tube_r_solid / dc;
			double d_tang = dc * (1.0 - ratio * ratio);
			double cos_gamma = -(vx * ux + vy * uy + vz * uz) / (vlen * dc);
			if (cos_gamma > 0.0 && (vlen * cos_gamma - r_occ_patch) > d_tang) {
				double theta_occ = asin(ratio);
				double sin_p = r_occ_patch / vlen;
				if (sin_p < 1.0) {
					double theta_p = asin(sin_p);
					if (theta_occ > theta_p + 0.01 &&
					    cos_gamma > cos(theta_occ - theta_p - 0.01)) {
						return false;
					}
				}
			}
		}
	}

	/* Planetary horizon limb / back-hemisphere normal-cone test:
	 * Anchor the sightline vector at the solid-rock datum h_base = min(z_min, -2500) rather than
	 * h_mid so a tall mountain rising above a low-altitude camera (z_eye < h_mid) never yields a
	 * negative normal dot product that gets misclassified as being over the curved planetary limb. */
	double r_min = (ctx->surf.r_minor > 1.0) ? ctx->surf.r_minor : 1335000.0;
	double h_base = ((double)z_min < -2500.0) ? (double)z_min : -2500.0;
	double dh_base = h_base - h_mid;
	double bx = vx - dh_base * n_world[0];
	double by = vy - dh_base * n_world[1];
	double bz = vz - dh_base * n_world[2];
	double blen = sqrt(bx * bx + by * by + bz * bz);
	if (blen <= r_patch * 1.15)
		return true;
	double dot_vn = (bx * n_world[0] + by * n_world[1] + bz * n_world[2]) / blen;
	double r_base = (r_min + h_base > 1.0) ? (r_min + h_base) : 1.0;
	double h_above = ((double)z_max > h_base) ? ((double)z_max - h_base) : 0.0;
	float limb_dip = (h_above > 0.0) ? acosf(fminf(1.0f, (float)(r_base / (r_base + h_above)))) : 0.0f;
	float max_ang = alpha + limb_dip + 0.03f;
	if (max_ang >= 1.55f)
		return true;
	return dot_vn >= (double)(-sinf(max_ang));
}

/* Fast O(1) planetary occlusion check for the companion planet (alt_world):
 * 1. When near the primary planet's surface (dist < 40,000), if the entire bounding sphere
 *    of alt_world lies below the local ground horizon tangent plane, it is occluded by the ground under our feet.
 * 2. When in orbit, if the primary planet's solid torus body blocks the entire sight cone to alt_world, it is eclipsed. */
int nd_seven_is_alt_planet_occluded(const float eye_3d[3], float dist,
                                    float lwx, float lwy, float lwz,
                                    const nd_planet_def_t *prim_pdef,
                                    const nd_planet_def_t *alt_pdef,
                                    float alt_body_rad)
{
	if (!eye_3d || !prim_pdef || !alt_pdef)
		return 0;

	float dx = alt_pdef->center[0] - eye_3d[0];
	float dy = alt_pdef->center[1] - eye_3d[1];
	float dz = alt_pdef->center[2] - eye_3d[2];
	float d_alt = sqrtf(dx * dx + dy * dy + dz * dz);
	if (d_alt <= alt_body_rad + 1.0f)
		return 0;

	if (dist < 40000.0f) {
		float pos[3], N[3];
		nd_seven_gl_torus_frame(lwx, lwy, lwz, prim_pdef, pos, NULL, NULL, N);
		/* Horizon dip angle below local tangent plane at altitude h = max(0, dist):
		 * sin(dip) ~ sqrt(2*h / r_min). Below local horizon + dip, the ground occludes the sky. */
		float h_eye = fmaxf(0.0f, (eye_3d[0] - pos[0]) * N[0] +
		                          (eye_3d[1] - pos[1]) * N[1] +
		                          (eye_3d[2] - pos[2]) * N[2]);
		float r_min = (prim_pdef->minor_r > 1.0f) ? prim_pdef->minor_r : 1335000.0f;
		float sin_dip = sqrtf(fminf(0.25f, (2.0f * h_eye) / r_min)) + 0.03f;
		float elev_dot = dx * N[0] + dy * N[1] + dz * N[2];
		if (elev_dot < -alt_body_rad - d_alt * sin_dip)
			return 1;
	}

	/* Orbital solid-body eclipse check against the primary planet's solid torus core:
	 * Because the torus SDF has Lipschitz constant 1, if any point Q(t) along the centerline ray
	 * from eye_3d to alt_pdef->center satisfies sdf_torus(Q(t)) < -(t / d_alt) * alt_body_rad,
	 * the entire cone subtended by alt_world lies strictly inside the primary planet's solid tube. */
	float R_maj = (prim_pdef->major_r > 1.0f) ? prim_pdef->major_r : 2000000.0f;
	float r_solid = ((prim_pdef->minor_r > 1.0f) ? prim_pdef->minor_r : 1335000.0f) - 2500.0f;
	float R_outer = R_maj + r_solid;
	float ux = dx / d_alt, uy = dy / d_alt, uz = dz / d_alt;
	float p0x = eye_3d[0] - prim_pdef->center[0];
	float p0y = eye_3d[1] - prim_pdef->center[1];
	float p0z = eye_3d[2] - prim_pdef->center[2];
	float t_close = -(p0x * ux + p0y * uy + p0z * uz);
	float t_min = fmaxf(1000.0f, t_close - R_outer);
	float t_max = fminf(d_alt - alt_body_rad, t_close + R_outer);
	if (t_max > t_min) {
		bool has_rot = (prim_pdef->rot[0] != 0.0f || prim_pdef->rot[4] != 0.0f || prim_pdef->rot[8] != 0.0f);
		for (int s = 0; s <= 16; s++) {
			float t = t_min + ((float)s / 16.0f) * (t_max - t_min);
			float qx = p0x + t * ux;
			float qy = p0y + t * uy;
			float qz = p0z + t * uz;
			float lx = qx, ly = qy, lz = qz;
			if (has_rot) {
				lx = prim_pdef->rot[0] * qx + prim_pdef->rot[3] * qy + prim_pdef->rot[6] * qz;
				ly = prim_pdef->rot[1] * qx + prim_pdef->rot[4] * qy + prim_pdef->rot[7] * qz;
				lz = prim_pdef->rot[2] * qx + prim_pdef->rot[5] * qy + prim_pdef->rot[8] * qz;
			}
			float rho = sqrtf(lx * lx + ly * ly);
			float dr = rho - R_maj;
			float sdf = sqrtf(dr * dr + lz * lz) - r_solid;
			float cone_r = (t / d_alt) * alt_body_rad;
			if (sdf < -cone_r)
				return 1;
		}
	}

	return 0;
}
