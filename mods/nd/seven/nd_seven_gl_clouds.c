/*
 * nd_seven_gl_clouds.c — Local Light Bookkeeping and Fullscreen 3D Volumetric Cloud Pass.
 */

#include "nd_seven_gl_internal.h"
#include <ttypt/stl_job.h>
#include "nd_seven_jobs.h"

void nd_seven_gl_clear_local_lights(void)
{
	s_gl.local_light_count = 0;
}

int nd_seven_gl_add_point_light(float wx, float wy, float wz,
                                float r, float g, float b,
                                float intensity, float range)
{
	if (s_gl.local_light_count >= ND_MAX_TOTAL_LIGHTS || intensity <= 0.001f || range <= 1.0f)
		return -1;
	uint32_t idx = s_gl.local_light_count++;
	nd_cluster_light_t *L = &s_gl.local_lights[idx];
	memset(L, 0, sizeof(*L));
	L->pos_x = wx;
	L->pos_y = wy;
	L->pos_z = wz;
	L->pos_w = 1.0f;
	L->color_r = r;
	L->color_g = g;
	L->color_b = b;
	L->intensity = intensity;
	L->range = range;
	L->type = (float)ND_LIGHT_TYPE_POINT;
	return (int)idx;
}

int nd_seven_gl_add_spot_light(float wx, float wy, float wz,
                               float dx, float dy, float dz,
                               float r, float g, float b,
                               float intensity, float range,
                               float cutoff_deg, float exponent)
{
	if (s_gl.local_light_count >= ND_MAX_TOTAL_LIGHTS || intensity <= 0.001f || range <= 1.0f)
		return -1;
	uint32_t idx = s_gl.local_light_count++;
	nd_cluster_light_t *L = &s_gl.local_lights[idx];
	memset(L, 0, sizeof(*L));
	L->pos_x = wx;
	L->pos_y = wy;
	L->pos_z = wz;
	L->pos_w = 1.0f;
	float dlen = sqrtf(dx * dx + dy * dy + dz * dz);
	if (dlen > 1e-4f) {
		L->dir_x = dx / dlen;
		L->dir_y = dy / dlen;
		L->dir_z = dz / dlen;
	} else {
		L->dir_z = 1.0f;
	}
	L->color_r = r;
	L->color_g = g;
	L->color_b = b;
	L->intensity = intensity;
	L->range = range;
	L->spot_cos_cutoff = cosf(cutoff_deg * (PI_F / 180.0f));
	L->spot_exponent = exponent;
	L->type = (float)ND_LIGHT_TYPE_SPOT;
	return (int)idx;
}

uint32_t nd_seven_gl_get_active_light_count(void)
{
	return s_gl.active_light_count;
}

uint32_t nd_seven_gl_get_active_cluster_count(void)
{
	return s_gl.active_cluster_count;
}

static void gl_update_active_lights(void)
{
	uint32_t count = 0;

	/* Light 0: Primary directional Sun */
	{
		nd_cluster_light_t *sun = &s_gl.active_lights[count++];
		memset(sun, 0, sizeof(*sun));
		sun->dir_x = s_gl.cur_sun_dir[0];
		sun->dir_y = s_gl.cur_sun_dir[1];
		sun->dir_z = s_gl.cur_sun_dir[2];
		sun->color_r = 1.0f;
		sun->color_g = 0.96f;
		sun->color_b = 0.88f;
		sun->intensity = 1.0f;
		sun->type = (float)ND_LIGHT_TYPE_DIRECTIONAL;
	}

	/* Light 1: Secondary directional Moon */
	{
		nd_cluster_light_t *moon = &s_gl.active_lights[count++];
		memset(moon, 0, sizeof(*moon));
		moon->dir_x = s_gl.cur_moon_dir[0];
		moon->dir_y = s_gl.cur_moon_dir[1];
		moon->dir_z = s_gl.cur_moon_dir[2];
		moon->color_r = 0.52f;
		moon->color_g = 0.68f;
		moon->color_b = 0.96f;
		moon->intensity = 0.42f;
		moon->type = (float)ND_LIGHT_TYPE_DIRECTIONAL;
	}

	/* Auto-populate universe-owner glowing Lamb point light if active & within visible range */
	if (s_gl.cur_lamb_light[3] > 0.01f && s_gl.cur_dist < 6000.0f && count < ND_MAX_TOTAL_LIGHTS) {
		nd_cluster_light_t *lamb = &s_gl.active_lights[count++];
		memset(lamb, 0, sizeof(*lamb));
		lamb->pos_x = s_gl.cur_lamb_light[0] - s_gl.cur_tx;
		lamb->pos_y = s_gl.cur_lamb_light[1] - s_gl.cur_ty;
		lamb->pos_z = s_gl.cur_lamb_light[2] + 380.0f;
		lamb->pos_w = 1.0f;
		lamb->color_r = 1.0f;
		lamb->color_g = 0.84f;
		lamb->color_b = 0.46f;
		lamb->intensity = fminf(4.0f, s_gl.cur_lamb_light[3] * 1.45f);
		lamb->range = 1600.0f;
		lamb->type = (float)ND_LIGHT_TYPE_POINT;
	}

	/* Append user/entity local point & spot lights (converted to camera-relative XY) */
	if (s_gl.cur_dist < 6000.0f) {
		for (uint32_t i = 0; i < s_gl.local_light_count && count < ND_MAX_TOTAL_LIGHTS; i++) {
			nd_cluster_light_t L = s_gl.local_lights[i];
			if ((int)(L.type + 0.5f) != ND_LIGHT_TYPE_DIRECTIONAL) {
				L.pos_x -= s_gl.cur_tx;
				L.pos_y -= s_gl.cur_ty;
			}
			if (fabsf(L.pos_x) > 32760.0f || fabsf(L.pos_y) > 32760.0f)
				continue;
			s_gl.active_lights[count++] = L;
		}
	}

	s_gl.active_light_count = count;
	s_gl.active_cluster_count = ND_CLUSTER_TOTAL;
}

void nd_seven_gl_flush_clouds(void)
{
	int cq = nd_seven_get_cloud_quality();
	if (!s_gl.initialized || !s_gl.pipelines_ready ||
	    s_gl.cloud_vol_pipe.prog == 0 || cq == ND_CLOUD_QUALITY_OFF)
		return;

	gl_end_terrain_pass();
	gl_update_active_lights();

	bool half_res = (s_gl.scene_ok && s_gl.cloud_hist_fbo[0] != 0 && s_gl.cloud_comp_pipe.prog != 0);
	uint32_t rw = (s_gl.render_w > 0 && s_gl.render_w <= s_gl.scene_w) ? s_gl.render_w : s_gl.scene_w;
	uint32_t rh = (s_gl.render_h > 0 && s_gl.render_h <= s_gl.scene_h) ? s_gl.render_h : s_gl.scene_h;
	uint32_t crw = (s_gl.cloud_rw > 0 && s_gl.cloud_rw <= s_gl.cloud_w) ? s_gl.cloud_rw : s_gl.cloud_w;
	uint32_t crh = (s_gl.cloud_rh > 0 && s_gl.cloud_rh <= s_gl.cloud_h) ? s_gl.cloud_rh : s_gl.cloud_h;
	bool use_temporal = (half_res &&
	                     s_gl.cloud_q_fbo != 0 && s_gl.cloud_hist_fbo[1] != 0 &&
	                     s_gl.cloud_reproj_pipe.prog != 0 &&
	                     crw >= 64u && crh >= 64u);
	uint32_t trw = use_temporal ? (crw & ~1u) : crw;
	uint32_t trh = use_temporal ? (crh & ~1u) : crh;
	uint32_t qrw = use_temporal ? (trw >> 1) : trw;
	uint32_t qrh = use_temporal ? (trh >> 1) : trh;
	int sub_px = 0, sub_py = 0;
	float jx = 0.0f, jy = 0.0f;
	if (use_temporal)
		nd_seven_gl_cloud_subpixel(s_gl.cloud_phase, qrw, qrh, &sub_px, &sub_py, &jx, &jy);
	float suvx = (s_gl.scene_w > 0u) ? ((float)rw / (float)s_gl.scene_w) : 1.0f;
	float suvy = (s_gl.scene_h > 0u) ? ((float)rh / (float)s_gl.scene_h) : 1.0f;

	glTimerBegin(ND_GPU_PASS_CLOUDS);

	/* Single depth-aware fullscreen 3D volumetric raymarch pass:
	 * reads resolved scene depth directly, works continuously from ground level
	 * looking up through clouds all the way to full 3D torus orbit. */
	if (s_gl.scene_ok)
		gl_resolve_scene(GL_DEPTH_BUFFER_BIT);

	lam_gl_cmd_buf_t *cb = &s_gl.cmd_buf;
	if (half_res) {
		glBindFramebuffer(GL_FRAMEBUFFER, use_temporal ? s_gl.cloud_q_fbo : s_gl.cloud_hist_fbo[0]);
		glViewport(0, 0, (GLsizei)qrw, (GLsizei)qrh);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		lam_gl_cmd_disable(cb, GL_BLEND);
	} else {
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		lam_gl_cmd_enable(cb, GL_BLEND);
		lam_gl_cmd_blend_func(cb, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	}

	lam_gl_cmd_disable(cb, GL_STENCIL_TEST);
	lam_gl_cmd_disable(cb, GL_DEPTH_TEST);
	lam_gl_cmd_depth_mask(cb, GL_FALSE);
	lam_gl_cmd_disable(cb, GL_CULL_FACE);

	const gl_cloud_vol_pipe_t *cvp = &s_gl.cloud_vol_pipe;
	lam_gl_cmd_use_program(cb, cvp->prog);

	const gl_cloud_wth_ring_t *r0 = &s_gl.cloud_wth_rings[0];
	const gl_cloud_wth_ring_t *r1 = &s_gl.cloud_wth_rings[1];
	const gl_cloud_wth_ring_t *rg = &s_gl.cloud_wth_global;
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.res_depth_tex);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 7);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, r0->valid ? r0->tex : 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 8);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, r1->valid ? r1->tex : 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 9);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, rg->valid ? rg->tex : 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 13);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.noise2d_tex);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 15);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);

	float eye_local[3] = {
		s_gl.cur_eye[0] * s_gl.cur_E[0] + s_gl.cur_eye[1] * s_gl.cur_E[1] + s_gl.cur_eye[2] * s_gl.cur_E[2],
		s_gl.cur_eye[0] * s_gl.cur_S[0] + s_gl.cur_eye[1] * s_gl.cur_S[1] + s_gl.cur_eye[2] * s_gl.cur_S[2],
		s_gl.cur_eye[0] * s_gl.cur_N[0] + s_gl.cur_eye[1] * s_gl.cur_N[1] + s_gl.cur_eye[2] * s_gl.cur_N[2]
	};

	float major_r = (s_gl.cur_pdef.major_r > 1.0f) ? s_gl.cur_pdef.major_r : 2000000.0f;
	float minor_r = (s_gl.cur_pdef.minor_r > 1.0f) ? s_gl.cur_pdef.minor_r : 1335000.0f;
	float cv0 = s_gl.cur_ref_trig[2];
	float kappa_e = cv0 / fmaxf(1.0f, major_r + minor_r * cv0);
	float kappa_s = 1.0f / fmaxf(1.0f, minor_r);
	float torus_sx = (TWO_PI_F * fmaxf(1.0f, major_r + minor_r * cv0)) / (float)ND_SEVEN_WORLD_DIM_W;
	float torus_sy = (TWO_PI_F * fmaxf(1.0f, minor_r)) / (float)ND_SEVEN_WORLD_DIM_H;
	float inv_torus_sx = 1.0f / fmaxf(0.05f, torus_sx);
	float inv_torus_sy = 1.0f / fmaxf(0.05f, torus_sy);

	/* Evaluate exact synoptic wind direction once per frame (mirrors chaff_eval_synoptic_flow_2d) */
	float t_flow_raw = s_gl.cur_anim_time * 0.005f;
	float t_flow = t_flow_raw - 1024.0f * floorf(t_flow_raw / 1024.0f);
	float psi0_v = 0.0f, psi0_gx = 0.0f, psi0_gy = 0.0f;
	gl_chaff_grad_noise2d(s_gl.cur_tx * 0.00000042f - 0.741f * (t_flow * 0.40f),
	                      s_gl.cur_ty * 0.00000042f + 0.671f * (t_flow * 0.40f),
	                      0x4359434Cu, &psi0_v, &psi0_gx, &psi0_gy);
	float psi1_v = 0.0f, psi1_gx = 0.0f, psi1_gy = 0.0f;
	gl_chaff_grad_noise2d(s_gl.cur_tx * 0.00000180f - psi0_gy * 0.30f - 0.741f * t_flow,
	                      s_gl.cur_ty * 0.00000180f + psi0_gx * 0.30f + 0.671f * t_flow,
	                      0x5354524Du, &psi1_v, &psi1_gx, &psi1_gy);
	float wd_x =  0.741f - psi0_gy * 0.48f - psi1_gy * 0.28f;
	float wd_y = -0.671f + psi0_gx * 0.48f + psi1_gx * 0.28f;
	float wd_inv = 1.0f / sqrtf(wd_x * wd_x + wd_y * wd_y + 1e-6f);
	wd_x *= wd_inv;
	wd_y *= wd_inv;

	bool has_rot = (s_gl.cur_pdef.rot[0] != 0.0f || s_gl.cur_pdef.rot[4] != 0.0f || s_gl.cur_pdef.rot[8] != 0.0f);
	float body_rot[16] = {
		has_rot ? s_gl.cur_pdef.rot[0] : 1.0f, has_rot ? s_gl.cur_pdef.rot[3] : 0.0f, has_rot ? s_gl.cur_pdef.rot[6] : 0.0f, 0.0f,
		has_rot ? s_gl.cur_pdef.rot[1] : 0.0f, has_rot ? s_gl.cur_pdef.rot[4] : 1.0f, has_rot ? s_gl.cur_pdef.rot[7] : 0.0f, 0.0f,
		has_rot ? s_gl.cur_pdef.rot[2] : 0.0f, has_rot ? s_gl.cur_pdef.rot[5] : 0.0f, has_rot ? s_gl.cur_pdef.rot[8] : 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	double dx = (s_gl.cur_origin[0] + (double)s_gl.cur_eye[0]) - s_gl.cur_pdef.center[0];
	double dy = (s_gl.cur_origin[1] + (double)s_gl.cur_eye[1]) - s_gl.cur_pdef.center[1];
	double dz = (s_gl.cur_origin[2] + (double)s_gl.cur_eye[2]) - s_gl.cur_pdef.center[2];
	float torus_eye[3];
	if (has_rot) {
		torus_eye[0] = (float)((double)s_gl.cur_pdef.rot[0] * dx + (double)s_gl.cur_pdef.rot[3] * dy + (double)s_gl.cur_pdef.rot[6] * dz);
		torus_eye[1] = (float)((double)s_gl.cur_pdef.rot[1] * dx + (double)s_gl.cur_pdef.rot[4] * dy + (double)s_gl.cur_pdef.rot[7] * dz);
		torus_eye[2] = (float)((double)s_gl.cur_pdef.rot[2] * dx + (double)s_gl.cur_pdef.rot[5] * dy + (double)s_gl.cur_pdef.rot[8] * dz);
	} else {
		torus_eye[0] = (float)dx;
		torus_eye[1] = (float)dy;
		torus_eye[2] = (float)dz;
	}

	nd_cloud_deck_t deck = nd_seven_gl_cloud_deck();
	float view_steps  = (cq <= ND_CLOUD_QUALITY_LOW) ? 32.0f : ((cq == ND_CLOUD_QUALITY_MEDIUM) ? 48.0f : 64.0f);
	float light_steps = (cq <= ND_CLOUD_QUALITY_LOW) ? 2.0f  : ((cq == ND_CLOUD_QUALITY_MEDIUM) ? 3.0f  : 4.0f);

	if (cvp->uCamFwd >= 0)         lam_gl_cmd_uniform3f(cb, cvp->uCamFwd, s_gl.cur_cam_fwd[0], s_gl.cur_cam_fwd[1], s_gl.cur_cam_fwd[2]);
	if (cvp->uCamRight >= 0)       lam_gl_cmd_uniform3f(cb, cvp->uCamRight, s_gl.cur_cam_right[0], s_gl.cur_cam_right[1], s_gl.cur_cam_right[2]);
	if (cvp->uCamUp >= 0)          lam_gl_cmd_uniform3f(cb, cvp->uCamUp, s_gl.cur_cam_up[0], s_gl.cur_cam_up[1], s_gl.cur_cam_up[2]);
	if (cvp->uTanHalfAspect >= 0)  lam_gl_cmd_uniform2f(cb, cvp->uTanHalfAspect, s_gl.cur_tan_half, s_gl.cur_aspect);
	if (cvp->uNearFar >= 0)        lam_gl_cmd_uniform2f(cb, cvp->uNearFar, s_gl.cur_near, s_gl.cur_far);
	if (cvp->uCloudJitter >= 0)    lam_gl_cmd_uniform2f(cb, cvp->uCloudJitter, jx, jy);
	if (cvp->uEast >= 0)           lam_gl_cmd_uniform3f(cb, cvp->uEast, s_gl.cur_E[0], s_gl.cur_E[1], s_gl.cur_E[2]);
	if (cvp->uSouth >= 0)          lam_gl_cmd_uniform3f(cb, cvp->uSouth, s_gl.cur_S[0], s_gl.cur_S[1], s_gl.cur_S[2]);
	if (cvp->uZenith >= 0)         lam_gl_cmd_uniform3f(cb, cvp->uZenith, s_gl.cur_N[0], s_gl.cur_N[1], s_gl.cur_N[2]);
	if (cvp->uEyeLocal >= 0)       lam_gl_cmd_uniform3f(cb, cvp->uEyeLocal, eye_local[0], eye_local[1], eye_local[2]);
	if (cvp->uRefWorldXY >= 0)     lam_gl_cmd_uniform2f(cb, cvp->uRefWorldXY, s_gl.cur_tx, s_gl.cur_ty);
	if (cvp->uInvTorusScale >= 0)  lam_gl_cmd_uniform2f(cb, cvp->uInvTorusScale, inv_torus_sx, inv_torus_sy);
	if (cvp->uCurvature >= 0)      lam_gl_cmd_uniform2f(cb, cvp->uCurvature, kappa_e, kappa_s);
	if (cvp->uTorusEye >= 0)       lam_gl_cmd_uniform3f(cb, cvp->uTorusEye, torus_eye[0], torus_eye[1], torus_eye[2]);
	if (cvp->uTorusRadii >= 0)     lam_gl_cmd_uniform2f(cb, cvp->uTorusRadii, major_r, minor_r);
	if (cvp->uBodyRot >= 0)        lam_gl_cmd_uniform_mat4(cb, cvp->uBodyRot, GL_FALSE, body_rot);
	if (cvp->uCloudParams >= 0)    lam_gl_cmd_uniform4f(cb, cvp->uCloudParams, deck.z_bot, deck.z_top, view_steps, light_steps);
	if (cvp->uWthNearWin >= 0)     lam_gl_cmd_uniform3f(cb, cvp->uWthNearWin, r0->cx, r0->cy, r0->valid ? r0->half : -1.0f);
	if (cvp->uWthFarWin >= 0)      lam_gl_cmd_uniform3f(cb, cvp->uWthFarWin,  r1->cx, r1->cy, r1->valid ? r1->half : -1.0f);
	if (cvp->uWthGlobalValid >= 0) lam_gl_cmd_uniform1f(cb, cvp->uWthGlobalValid, rg->valid ? 1.0f : 0.0f);
	if (cvp->uCloudWindDir >= 0)   lam_gl_cmd_uniform2f(cb, cvp->uCloudWindDir, wd_x, wd_y);
	if (cvp->uSceneUvScale >= 0)   lam_gl_cmd_uniform2f(cb, cvp->uSceneUvScale, suvx, suvy);
	if (cvp->uSeaLevel >= 0)       lam_gl_cmd_uniform1f(cb, cvp->uSeaLevel, s_gl.cur_base_sea_level);

	lam_gl_cmd_draw_arrays(cb, GL_TRIANGLES, 0, 3);

	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 9);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 8);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 7);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
	lam_gl_cmd_flush(cb);

	if (half_res) {
		GLuint comp_cloud_tex = s_gl.cloud_hist_tex[0];
		float cuvx = (s_gl.cloud_w > 0) ? ((float)trw / (float)s_gl.cloud_w) : 1.0f;
		float cuvy = (s_gl.cloud_h > 0) ? ((float)trh / (float)s_gl.cloud_h) : 1.0f;

		if (use_temporal) {
			int write_idx = s_gl.cloud_hist_idx & 1;
			int read_idx = write_idx ^ 1;
			float reproj_mat[16] = {
				1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1
			};
			bool hist_ok = (s_gl.cloud_hist_valid &&
			                s_gl.cloud_prev_trw == trw && s_gl.cloud_prev_trh == trh &&
			                s_gl.cloud_prev_world_id == s_gl.cur_pdef.world_id &&
			                fabsf(s_gl.cur_anim_time - s_gl.cloud_prev_anim_time) <= 1.0f &&
			                s_gl.cur_dist <= s_gl.cloud_prev_dist * 2.5f &&
			                s_gl.cloud_prev_dist <= s_gl.cur_dist * 2.5f);
			bool cam_stationary = false;
			if (hist_ok) {
				double odx = s_gl.cur_origin[0] - s_gl.cloud_prev_origin[0];
				double ody = s_gl.cur_origin[1] - s_gl.cloud_prev_origin[1];
				double odz = s_gl.cur_origin[2] - s_gl.cloud_prev_origin[2];
				if (odx * odx + ody * ody + odz * odz > 200000.0 * 200000.0) {
					hist_ok = false;
				} else if (!nd_seven_gl_compute_reproj_mat(s_gl.cur_mvp, s_gl.cur_origin,
				                                           s_gl.cloud_prev_mvp, s_gl.cloud_prev_origin,
				                                           reproj_mat)) {
					hist_ok = false;
				} else {
					cam_stationary = (odx == 0.0 && ody == 0.0 && odz == 0.0 &&
					                  memcmp(s_gl.cur_mvp, s_gl.cloud_prev_mvp,
					                         sizeof(s_gl.cur_mvp)) == 0);
				}
			}

			const gl_cloud_reproj_pipe_t *crp = &s_gl.cloud_reproj_pipe;
			float quvx = (s_gl.cloud_qw > 0u) ? ((float)qrw / (float)s_gl.cloud_qw) : 1.0f;
			float quvy = (s_gl.cloud_qh > 0u) ? ((float)qrh / (float)s_gl.cloud_qh) : 1.0f;

			glBindFramebuffer(GL_FRAMEBUFFER, s_gl.cloud_hist_fbo[write_idx]);
			glViewport(0, 0, (GLsizei)trw, (GLsizei)trh);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			lam_gl_cmd_disable(cb, GL_BLEND);
			lam_gl_cmd_use_program(cb, crp->prog);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.res_depth_tex);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 6);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.cloud_q_tex);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 12);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.cloud_hist_tex[read_idx]);
			if (crp->uReprojMat >= 0)
				lam_gl_cmd_uniform_mat4(cb, crp->uReprojMat, GL_FALSE, reproj_mat);
			if (crp->uQuarterUvScale >= 0)
				lam_gl_cmd_uniform2f(cb, crp->uQuarterUvScale, quvx, quvy);
			if (crp->uPrevUvScale >= 0)
				lam_gl_cmd_uniform2f(cb, crp->uPrevUvScale,
				                     hist_ok ? s_gl.cloud_prev_uv_scale[0] : cuvx,
				                     hist_ok ? s_gl.cloud_prev_uv_scale[1] : cuvy);
			if (crp->uSceneUvScale >= 0)
				lam_gl_cmd_uniform2f(cb, crp->uSceneUvScale, suvx, suvy);
			if (crp->uCloudSubpixel >= 0)
				lam_gl_cmd_uniform1i(cb, crp->uCloudSubpixel, sub_px | (sub_py << 1));
			if (crp->uHistoryValid >= 0)
				lam_gl_cmd_uniform1f(cb, crp->uHistoryValid,
				                     !hist_ok ? 0.0f : (cam_stationary ? 1.0f : 2.0f));
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
			lam_gl_cmd_draw_arrays(cb, GL_TRIANGLES, 0, 3);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 12);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 6);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
			lam_gl_cmd_flush(cb);

			comp_cloud_tex = s_gl.cloud_hist_tex[write_idx];
			memcpy(s_gl.cloud_prev_mvp, s_gl.cur_mvp, sizeof(s_gl.cloud_prev_mvp));
			memcpy(s_gl.cloud_prev_origin, s_gl.cur_origin, sizeof(s_gl.cloud_prev_origin));
			s_gl.cloud_prev_uv_scale[0] = cuvx;
			s_gl.cloud_prev_uv_scale[1] = cuvy;
			s_gl.cloud_prev_trw = trw;
			s_gl.cloud_prev_trh = trh;
			s_gl.cloud_prev_anim_time = s_gl.cur_anim_time;
			s_gl.cloud_prev_dist = s_gl.cur_dist;
			s_gl.cloud_prev_world_id = s_gl.cur_pdef.world_id;
			s_gl.cloud_hist_valid = true;
			s_gl.cloud_hist_idx = write_idx ^ 1;
			s_gl.cloud_phase++;
		} else {
			s_gl.cloud_hist_valid = false;
		}

		gl_bind_scene_target();
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		lam_gl_cmd_disable(cb, GL_STENCIL_TEST);
		lam_gl_cmd_disable(cb, GL_DEPTH_TEST);
		lam_gl_cmd_depth_mask(cb, GL_FALSE);
		lam_gl_cmd_enable(cb, GL_BLEND);
		lam_gl_cmd_blend_func(cb, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		lam_gl_cmd_use_program(cb, s_gl.cloud_comp_pipe.prog);
		lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 6);
		lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, comp_cloud_tex);
		if (s_gl.cloud_comp_pipe.uCloudUvScale >= 0)
			lam_gl_cmd_uniform2f(cb, s_gl.cloud_comp_pipe.uCloudUvScale, cuvx, cuvy);
		if (s_gl.cloud_comp_pipe.uSceneUvScale >= 0)
			lam_gl_cmd_uniform2f(cb, s_gl.cloud_comp_pipe.uSceneUvScale, suvx, suvy);
		bool use_bilateral = (s_gl.res_depth_tex != 0);
		if (s_gl.cloud_comp_pipe.uSceneDepthTex >= 0) {
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.res_depth_tex);
		}
		if (s_gl.cloud_comp_pipe.uCloudDepthTex >= 0) {
			lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 11);
			lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, s_gl.res_depth_tex);
		}
		if (s_gl.cloud_comp_pipe.uBilateralActive >= 0)
			lam_gl_cmd_uniform1f(cb, s_gl.cloud_comp_pipe.uBilateralActive, use_bilateral ? 2.0f : 0.0f);
		lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
		lam_gl_cmd_draw_arrays(cb, GL_TRIANGLES, 0, 3);
		lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 11);
		lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
		lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 6);
		lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
		lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 5);
		lam_gl_cmd_bind_texture(cb, GL_TEXTURE_2D, 0);
	} else {
		s_gl.cloud_hist_valid = false;
	}

	lam_gl_cmd_blend_func(cb, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	lam_gl_cmd_enable(cb, GL_DEPTH_TEST);
	lam_gl_cmd_depth_mask(cb, GL_TRUE);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
	lam_gl_cmd_flush(cb);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glTimerEnd(ND_GPU_PASS_CLOUDS);
	s_gl.res_color_valid = false;
}

/* =========================================================================
 * Cloud Shadow Map (CSM), Synoptic Weather Rings & Terrain Horizon Targets
 * ========================================================================= */

static bool gl_ensure_csm_target(void)
{
	if (s_gl.csm_fbo) return true;
	if (s_gl.csm_failed) return false;
	glActiveTexture(GL_TEXTURE0);
	s_gl.csm_tex = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D, s_gl.csm_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ND_CSM_RES, ND_CSM_RES, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	s_gl.csm_fbo = glCreateFramebuffer();
	glBindFramebuffer(GL_FRAMEBUFFER, s_gl.csm_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_gl.csm_tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glBindTexture(GL_TEXTURE_2D, 0);
		glDeleteFramebuffer(s_gl.csm_fbo);
		glDeleteTexture(s_gl.csm_tex);
		s_gl.csm_fbo = 0;
		s_gl.csm_tex = 0;
		s_gl.csm_failed = true;
		return false;
	}
	glViewport(0, 0, ND_CSM_RES, ND_CSM_RES);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glBindTexture(GL_TEXTURE_2D, 0);
	gl_bind_scene_target();
	return true;
}

static float gl_wrap1024(float v)
{
	return v - 1024.0f * floorf(v / 1024.0f);
}

static float gl_eval_world_humidity_cpu(float wx, float wy, float sea_wet)
{
	float wc_v = 0.5f, wc_gx = 0.0f, wc_gy = 0.0f;
	gl_chaff_grad_noise2d(wx * 0.000045f, wy * 0.000045f, 0x434C494Du, &wc_v, &wc_gx, &wc_gy);
	float tex_hum = fminf(0.95f, fmaxf(0.08f, 0.50f + 0.28f * (wc_v - 0.5f) + 0.10f * sea_wet));
	float world_h = (float)nd_field_get_planet_scale().world_h_wu;
	float lat_phi = 6.28318530718f * ((64.0f - wy) / world_h);
	float lat_deg = asinf(fminf(1.0f, fabsf(sinf(lat_phi)))) * 57.2957795f;
	float hum = tex_hum
	          - gl_smoothstep01(24.0f, 0.0f, lat_deg) * 0.18f
	          + gl_smoothstep01(18.0f, 0.0f, fabsf(lat_deg - 38.0f)) * 0.12f
	          + gl_smoothstep01(10.0f, 0.0f, fabsf(lat_deg - 58.0f)) * 0.08f;
	return fminf(0.92f, fmaxf(0.06f, hum));
}

static float gl_eval_synoptic_front_cpu(float wx, float wy, float anim_time, float fw,
                                        float *out_warp_x, float *out_warp_y)
{
	const float prevDirX = 0.741f, prevDirY = -0.671f;
	const float prevPerpX = 0.671f, prevPerpY = 0.741f;
	float tSyn = anim_time * 0.05f;
	float tFlow = gl_wrap1024(tSyn * 0.005f);
	float phase0 = gl_wrap1024(tSyn * 0.004f);
	float phase1 = gl_wrap1024(tSyn * 0.008f);

	float psi0_v = 0.5f, psi0_gx = 0.0f, psi0_gy = 0.0f;
	gl_chaff_grad_noise2d(wx * 0.00000042f - prevDirX * (tFlow * 0.40f),
	                      wy * 0.00000042f - prevDirY * (tFlow * 0.40f),
	                      0x4359434Cu, &psi0_v, &psi0_gx, &psi0_gy);

	float psi1_v = 0.5f, psi1_gx = 0.0f, psi1_gy = 0.0f;
	gl_chaff_grad_noise2d(wx * 0.00000180f - psi0_gy * 0.30f - prevDirX * tFlow,
	                      wy * 0.00000180f + psi0_gx * 0.30f - prevDirY * tFlow,
	                      0x5354524Du, &psi1_v, &psi1_gx, &psi1_gy);

	float warp_x = -psi0_gy * 260000.0f - psi1_gy * 68000.0f;
	float warp_y =  psi0_gx * 260000.0f + psi1_gx * 68000.0f;
	if (out_warp_x) *out_warp_x = warp_x;
	if (out_warp_y) *out_warp_y = warp_y;

	float pDispX = wx + warp_x, pDispY = wy + warp_y;
	float pAlong = pDispX * prevDirX + pDispY * prevDirY;
	float pCross = pDispX * prevPerpX + pDispY * prevPerpY;
	float pZonalX = prevDirX * (pAlong * 0.65f) + prevPerpX * (pCross * 1.55f);
	float pZonalY = prevDirY * (pAlong * 0.65f) + prevPerpY * (pCross * 1.55f);

	float oct0_v = 0.5f, oct0_gx = 0.0f, oct0_gy = 0.0f;
	gl_chaff_grad_noise2d(pZonalX * 0.00000050f - prevDirX * phase0,
	                      pZonalY * 0.00000050f - prevDirY * phase0,
	                      0x434C4430u, &oct0_v, &oct0_gx, &oct0_gy);

	float wOct1 = gl_smoothstep01(0.32f, 0.08f, 0.00000240f * fw);
	float oct1_v = 0.5f, oct1_gx = 0.0f, oct1_gy = 0.0f;
	if (wOct1 > 0.001f) {
		float pRotX =  0.8f * pZonalX + 0.6f * pZonalY;
		float pRotY = -0.6f * pZonalX + 0.8f * pZonalY;
		gl_chaff_grad_noise2d(pRotX * 0.00000240f - prevDirX * phase1,
		                      pRotY * 0.00000240f - prevDirY * phase1,
		                      0x434C4431u, &oct1_v, &oct1_gx, &oct1_gy);
	}

	float r0 = 1.0f - 2.0f * fabsf(oct0_v - 0.5f);
	float r1 = 1.0f - 2.0f * fabsf(oct1_v - 0.5f);
	float front0 = oct0_v + (r0 - 0.68f) * 0.28f;
	float front1 = oct1_v + (r1 - 0.68f) * 0.24f;
	return 0.50f + (front0 - 0.50f) * 0.72f + (front1 - 0.50f) * (0.54f * wOct1) + (psi0_v - 0.50f) * 0.34f;
}

bool gl_eval_synoptic_is_clear_sky_cpu(float wx, float wy, float anim_time,
                                              float sea_wet, float fw,
                                              bool want_cirrus, float margin)
{
	float humidity = gl_eval_world_humidity_cpu(wx, wy, sea_wet);
	float warp_x = 0.0f, warp_y = 0.0f;
	float syn_front = gl_eval_synoptic_front_cpu(wx, wy, anim_time, fw, &warp_x, &warp_y);
	float thresh = 0.555f - 0.105f * humidity;
	if (want_cirrus && (syn_front + 0.118f + margin) > (0.56f - 0.08f * humidity))
		return false;

	float wReg2 = gl_smoothstep01(0.26f, 0.07f, 0.00001150f * fw);
	float wReg3 = gl_smoothstep01(0.24f, 0.06f, 0.00005500f * fw);
	if (syn_front + 0.116f * wReg2 + 0.070f * wReg3 + margin <= thresh)
		return true;

	if (wReg2 > 0.001f) {
		float phase2 = gl_wrap1024(anim_time * 0.05f * 0.015f);
		float p2x =  0.28f * wx + 0.96f * wy + warp_x * 0.14f;
		float p2y = -0.96f * wx + 0.28f * wy + warp_y * 0.14f;
		float oct2_v = 0.5f, oct2_gx = 0.0f, oct2_gy = 0.0f;
		gl_chaff_grad_noise2d(p2x * 0.00001150f - 0.741f * phase2,
		                      p2y * 0.00001150f + 0.671f * phase2,
		                      0x434C4432u, &oct2_v, &oct2_gx, &oct2_gy);
		float r2 = 1.0f - 2.0f * fabsf(oct2_v - 0.5f);
		syn_front += ((oct2_v - 0.50f) + (r2 - 0.68f) * 0.25f) * 0.20f * wReg2;
	}
	return (syn_front + 0.070f * wReg3 + margin) <= thresh;
}

/* Sun-Pyramid Cloud Shadow Map:
 * Forms the pyramid with apex at the sun and base covering the visible ground frustum around (tx, ty, tz),
 * intersects that pyramid with the cloud slice zk = 920 at (pyr_cx, pyr_cy), and:
 * 1) Pre-culls the entire CSM pass on the CPU when the Sun-Pyramid slice intersects 100% clear sky (~65-75% of planet),
 *    setting csm_clear_sky = true (uCsm.z = -1) so terrain/water/clouds skip all shadow texture fetches and procedural noise.
 * 2) Otherwise renders the 128x128 R8 map centered directly on the Sun-Pyramid cloud-deck intersection. */
void gl_render_cloud_shadow_map(void)
{
	s_gl.csm_valid = false;
	s_gl.csm_clear_sky = false;
	int cq = nd_seven_get_cloud_quality();
	if (cq <= ND_CLOUD_QUALITY_LOW) {
		s_gl.csm_clear_sky = true;
		return;
	}
	if (!s_gl.csm_pipe.prog || s_gl.cur_dist > 180000.0f)
		return;

	float sun_xy_len = sqrtf(s_gl.cur_sun_dir[0] * s_gl.cur_sun_dir[0] + s_gl.cur_sun_dir[1] * s_gl.cur_sun_dir[1]);
	float sun_px = (sun_xy_len > 0.05f) ? (-s_gl.cur_sun_dir[0] / sun_xy_len) : -0.70710678f;
	float sun_py = (sun_xy_len > 0.05f) ? (-s_gl.cur_sun_dir[1] / sun_xy_len) : -0.70710678f;
	float orbit_off = fminf(14000.0f, fmaxf(0.0f, s_gl.cur_dist * 0.045f));
	nd_cloud_deck_t deck = nd_seven_gl_cloud_deck();
	float zk = deck.z_bot;
	float sun_slope = fminf(2.4f, 1.0f / fmaxf(0.22f, s_gl.cur_sun_dir[2]));
	float dz_ref = fmaxf(0.0f, zk - fmaxf(0.0f, s_gl.cur_tz)) * sun_slope + orbit_off;
	float pyr_cx = s_gl.cur_tx + sun_px * dz_ref;
	float pyr_cy = s_gl.cur_ty + sun_py * dz_ref;

	if (!nd_seven_gl_csm_window(s_gl.cur_dist, pyr_cx, pyr_cy, &s_gl.csm_win))
		return;

	float sea_wet = (s_gl.cur_sea_level > -900.0f) ? 1.0f : 0.0f;
	float fw_csm = (2.0f * s_gl.csm_win.half) / (float)ND_CSM_RES;
	float pyr_half = fminf(s_gl.csm_win.half, fmaxf(1200.0f, s_gl.cur_dist * 1.8f + 800.0f));
	bool pyr_clear = true;
	for (int gy = -1; gy <= 1 && pyr_clear; gy++) {
		float sy = pyr_cy + (float)gy * pyr_half;
		for (int gx = -1; gx <= 1; gx++) {
			float sx = pyr_cx + (float)gx * pyr_half;
			if (!gl_eval_synoptic_is_clear_sky_cpu(sx, sy, s_gl.cur_anim_time, sea_wet, fw_csm, false, 0.028f)) {
				pyr_clear = false;
				break;
			}
		}
	}
	if (pyr_clear) {
		s_gl.csm_clear_sky = true;
		return;
	}

	if (!gl_ensure_csm_target()) return;
	float csm_cache_dt = (cq == ND_CLOUD_QUALITY_MEDIUM) ? 0.35f : 0.10f;
	if (s_gl.csm_has_cache &&
	    s_gl.csm_rendered_win.cx == s_gl.csm_win.cx &&
	    s_gl.csm_rendered_win.cy == s_gl.csm_win.cy &&
	    s_gl.csm_rendered_win.half == s_gl.csm_win.half &&
	    s_gl.csm_rendered_wet == sea_wet &&
	    fabsf(s_gl.cur_anim_time - s_gl.csm_rendered_time) < csm_cache_dt) {
		s_gl.csm_valid = true;
		return;
	}

	/* --- RENDER CURRENT CSM --- */
	gl_end_terrain_pass();
	glTimerBegin(ND_GPU_PASS_CSM);
	glBindFramebuffer(GL_FRAMEBUFFER, s_gl.csm_fbo);
	glViewport(0, 0, ND_CSM_RES, ND_CSM_RES);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	lam_gl_cmd_buf_t *cb = &s_gl.cmd_buf;
	lam_gl_cmd_disable(cb, GL_DEPTH_TEST);
	lam_gl_cmd_disable(cb, GL_BLEND);
	lam_gl_cmd_use_program(cb, s_gl.csm_pipe.prog);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0 + 15);
	lam_gl_cmd_bind_texture(cb, GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
	lam_gl_cmd_active_texture(cb, GL_TEXTURE0);
	lam_gl_cmd_uniform3f(cb, s_gl.csm_pipe.uCsm, s_gl.csm_win.cx, s_gl.csm_win.cy, s_gl.csm_win.half);
	lam_gl_cmd_uniform1f(cb, s_gl.csm_pipe.uAnimTime, s_gl.cur_anim_time);
	lam_gl_cmd_uniform1f(cb, s_gl.csm_pipe.uSeaWet, sea_wet);
	if (s_gl.csm_pipe.uDeckSpan >= 0)
		lam_gl_cmd_uniform1f(cb, s_gl.csm_pipe.uDeckSpan, deck.thickness);
	lam_gl_cmd_draw_arrays(cb, GL_TRIANGLES, 0, 3);
	lam_gl_cmd_flush(cb);
	glTimerEnd(ND_GPU_PASS_CSM);

	gl_bind_scene_target();
	glEnable(GL_DEPTH_TEST);
	s_gl.csm_rendered_win = s_gl.csm_win;
	s_gl.csm_rendered_time = s_gl.cur_anim_time;
	s_gl.csm_rendered_wet = sea_wet;
	s_gl.csm_has_cache = true;
	s_gl.csm_valid = true;
}

static bool gl_ensure_cloud_wth_targets(void)
{
	if (s_gl.cloud_wth_rings[0].fbo && s_gl.cloud_wth_rings[1].fbo && s_gl.cloud_wth_global.fbo)
		return true;
	if (s_gl.cloud_wth_failed)
		return false;

	glActiveTexture(GL_TEXTURE0);
	for (int r = 0; r < ND_CLOUD_WTH_RINGS + 1; r++) {
		bool is_global = (r == ND_CLOUD_WTH_RINGS);
		gl_cloud_wth_ring_t *ring = is_global ? &s_gl.cloud_wth_global : &s_gl.cloud_wth_rings[r];
		GLsizei res = is_global ? ND_CLOUD_WTH_GLOBAL_RES : ND_CLOUD_WTH_RES;
		ring->tex = glCreateTexture();
		glBindTexture(GL_TEXTURE_2D, ring->tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, is_global ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, is_global ? GL_REPEAT : GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, is_global ? GL_REPEAT : GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, res, res,
		             0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		ring->fbo = glCreateFramebuffer();
		glBindFramebuffer(GL_FRAMEBUFFER, ring->fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ring->tex, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glBindTexture(GL_TEXTURE_2D, 0);
			for (int k = 0; k <= r; k++) {
				gl_cloud_wth_ring_t *kr = (k == ND_CLOUD_WTH_RINGS) ? &s_gl.cloud_wth_global : &s_gl.cloud_wth_rings[k];
				if (kr->fbo) {
					glDeleteFramebuffer(kr->fbo);
					kr->fbo = 0;
				}
				if (kr->tex) {
					glDeleteTexture(kr->tex);
					kr->tex = 0;
				}
				kr->valid = false;
			}
			s_gl.cloud_wth_failed = true;
			gl_bind_scene_target();
			return false;
		}
		glViewport(0, 0, res, res);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glClearColor(0.0f, 0.42f, 0.0f, 0.5f);
		glClear(GL_COLOR_BUFFER_BIT);
		if (is_global) {
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			glGenerateMipmap(GL_TEXTURE_2D);
		}
		ring->valid = false;
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	gl_bind_scene_target();
	return true;
}

/* 3-ring GPU cloud weather cache (decoupled from camera yaw/pitch/zoom):
 * Ring 0: +/-65,536 wu (256x256, 512 wu/texel, fw=128) snapped to 8 texels (4,096 wu).
 * Ring 1: +/-393,216 wu (256x256, 3,072 wu/texel, fw=384) snapped to 8 texels (24,576 wu).
 * Ring 2 (global): full planet (10.48M x 8.39M, 1024x1024 GL_REPEAT mipmapped, fw=1530), 2.0s cadence. */
void gl_render_cloud_weather_rings(void)
{
	int cq = nd_seven_get_cloud_quality();
	if (cq == ND_CLOUD_QUALITY_OFF || !s_gl.cloud_wth_pipe.prog)
		return;
	if (!gl_ensure_cloud_wth_targets())
		return;

	static const float k_half[ND_CLOUD_WTH_RINGS] = { ND_CLOUD_WTH_HALF_0, ND_CLOUD_WTH_HALF_1 };
	static const float k_fw[ND_CLOUD_WTH_RINGS]   = { 128.0f, 384.0f };
	float sea_wet = (s_gl.cur_base_sea_level > -900.0f) ? 1.0f : 0.0f;
	float deck_span = nd_seven_gl_cloud_deck().thickness;

	bool need[ND_CLOUD_WTH_RINGS] = { false, false };
	float target_cx[ND_CLOUD_WTH_RINGS];
	float target_cy[ND_CLOUD_WTH_RINGS];
	bool any = false;

	for (int r = 0; r < ND_CLOUD_WTH_RINGS; r++) {
		float half = k_half[r];
		float snap = 8.0f * ((2.0f * half) / (float)ND_CLOUD_WTH_RES);
		float cx = floorf(s_gl.cur_tx / snap + 0.5f) * snap;
		float cy = floorf(s_gl.cur_ty / snap + 0.5f) * snap;
		target_cx[r] = cx;
		target_cy[r] = cy;

		const gl_cloud_wth_ring_t *ring = &s_gl.cloud_wth_rings[r];
		if (!ring->valid ||
		    ring->cx != cx || ring->cy != cy ||
		    ring->half != half ||
		    ring->rendered_wet != sea_wet ||
		    ring->rendered_span != deck_span ||
		    fabsf(s_gl.cur_anim_time - ring->rendered_time) >= 0.40f) {
			need[r] = true;
			any = true;
		}
	}

	const gl_cloud_wth_ring_t *gring = &s_gl.cloud_wth_global;
	bool need_global = (!gring->valid ||
	                    gring->rendered_wet != sea_wet ||
	                    gring->rendered_span != deck_span ||
	                    fabsf(s_gl.cur_anim_time - gring->rendered_time) >= 2.0f);
	if (need_global)
		any = true;
	if (!any)
		return;

	gl_end_terrain_pass();
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glUseProgram(s_gl.cloud_wth_pipe.prog);
	if (s_gl.cloud_wth_pipe.uAnimTime >= 0)
		glUniform1f(s_gl.cloud_wth_pipe.uAnimTime, s_gl.cur_anim_time);
	if (s_gl.cloud_wth_pipe.uSeaWet >= 0)
		glUniform1f(s_gl.cloud_wth_pipe.uSeaWet, sea_wet);
	if (s_gl.cloud_wth_pipe.uDeckSpan >= 0)
		glUniform1f(s_gl.cloud_wth_pipe.uDeckSpan, deck_span);

	if (need[0] || need[1]) {
		glViewport(0, 0, ND_CLOUD_WTH_RES, ND_CLOUD_WTH_RES);
		for (int r = 0; r < ND_CLOUD_WTH_RINGS; r++) {
			if (!need[r])
				continue;
			gl_cloud_wth_ring_t *ring = &s_gl.cloud_wth_rings[r];
			glBindFramebuffer(GL_FRAMEBUFFER, ring->fbo);
			if (s_gl.cloud_wth_pipe.uWthWin >= 0)
				glUniform4f(s_gl.cloud_wth_pipe.uWthWin, target_cx[r], target_cy[r], k_half[r], k_half[r]);
			if (s_gl.cloud_wth_pipe.uWthFw >= 0)
				glUniform1f(s_gl.cloud_wth_pipe.uWthFw, k_fw[r]);
			glDrawArrays(GL_TRIANGLES, 0, 3);

			ring->cx = target_cx[r];
			ring->cy = target_cy[r];
			ring->half = k_half[r];
			ring->rendered_time = s_gl.cur_anim_time;
			ring->rendered_wet = sea_wet;
			ring->rendered_span = deck_span;
			ring->valid = true;
		}
	}

	if (need_global) {
		gl_cloud_wth_ring_t *g = &s_gl.cloud_wth_global;
		float half_x = 0.5f * (float)ND_SEVEN_WORLD_DIM_W;
		float half_y = 0.5f * (float)ND_SEVEN_WORLD_DIM_H;
		glViewport(0, 0, ND_CLOUD_WTH_GLOBAL_RES, ND_CLOUD_WTH_GLOBAL_RES);
		glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
		if (s_gl.cloud_wth_pipe.uWthWin >= 0)
			glUniform4f(s_gl.cloud_wth_pipe.uWthWin, half_x, half_y, half_x, half_y);
		if (s_gl.cloud_wth_pipe.uWthFw >= 0)
			glUniform1f(s_gl.cloud_wth_pipe.uWthFw, 1530.0f);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, g->tex);
		glGenerateMipmap(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, 0);

		g->cx = half_x;
		g->cy = half_y;
		g->half = half_x;
		g->rendered_time = s_gl.cur_anim_time;
		g->rendered_wet = sea_wet;
		g->rendered_span = deck_span;
		g->valid = true;
	}

	gl_bind_scene_target();
	glEnable(GL_DEPTH_TEST);
}

/* Bind the cloud-shadow map (texture unit 7); uCsm window/clear-sky flag lives in NdFrameUBO. */
void gl_bind_csm(GLint loc_tex)
{
	glActiveTexture(GL_TEXTURE0 + 7);
	glBindTexture(GL_TEXTURE_2D, s_gl.csm_valid ? s_gl.csm_tex : 0);
	if (loc_tex >= 0)
		glUniform1i(loc_tex, 7);
	glActiveTexture(GL_TEXTURE0);
}

/* Phase 1: World-scale 2-cascade terrain horizon shadow + sky-AO atlas (256x128 GL_RGBA16F).
 * Left tile [0..127] = Near Cascade, right tile [128..255] = Far Cascade.
 * Allocated ONCE via glTexImage2D and updated strictly via dirty-gated glTexSubImage2D (0 FFI calls in steady state). */
static bool gl_ensure_terr_horizon_target(void)
{
	if (s_gl.terr_horizon_tex)
		return true;
	if (s_gl.terr_horizon_failed)
		return false;
	s_gl.terr_horizon_tex = glCreateTexture();
	if (!s_gl.terr_horizon_tex) {
		s_gl.terr_horizon_failed = true;
		return false;
	}
	glActiveTexture(GL_TEXTURE0 + 9);
	glBindTexture(GL_TEXTURE_2D, s_gl.terr_horizon_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F,
	             ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RINGS, ND_TERR_HORIZ_RES,
	             0, GL_RGBA, GL_FLOAT, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	return true;
}

bool gl_submit_horizon_ring_if_needed(int r)
{
	if (r < 0 || r >= ND_TERR_HORIZ_RINGS || !s_gl.horizon_have_req)
		return false;
	if (s_gl.horizon_in_flight[r])
		return false;
	if (r == 0 && !s_gl.terr_horizon_rings[1].valid)
		return false;

	nd_seven_horizon_ring_t *ring = &s_gl.terr_horizon_rings[r];
	uint16_t world_id = s_gl.horizon_last_world;
	uint32_t epoch    = nd_field_get_planet_epoch();
	float sea_level   = s_gl.horizon_last_sea;
	float rcx         = s_gl.horizon_last_cx[r];
	float rcy         = s_gl.horizon_last_cy[r];
	float rhalf       = s_gl.horizon_last_half[r];
	const float *sun_local = s_gl.horizon_last_sun;

	bool need_height = (!ring->height_valid ||
	                    ring->world_id != world_id ||
	                    ring->planet_epoch != epoch ||
	                    ring->sea_level != sea_level ||
	                    ring->cx != rcx ||
	                    ring->cy != rcy ||
	                    ring->half_wu != rhalf);

	bool was_night = (ring->sun_local[2] <= -0.10f);
	bool is_night  = (sun_local[2] <= -0.10f);
	float sdot = ring->sun_local[0] * sun_local[0]
	           + ring->sun_local[1] * sun_local[1]
	           + ring->sun_local[2] * sun_local[2];
	bool need_sweep = (need_height || !ring->valid ||
	                   (r == 0 && s_gl.terr_horizon_near_reseed) ||
	                   (was_night != is_night) ||
	                   (!is_night && sdot < 0.99985f));
	if (!need_sweep)
		return false;

	bool send_prev = (!need_height && ring->height_valid);
	bool send_far  = (r == 0 && s_gl.terr_horizon_rings[1].valid);
	size_t in_len  = sizeof(nd_job_horizon_in_hdr_t)
	               + (send_prev ? sizeof(nd_seven_horizon_ring_t) : 0u)
	               + (send_far  ? sizeof(nd_seven_horizon_ring_t) : 0u);
	uint8_t *in_buf = (uint8_t *)malloc(in_len);
	if (!in_buf)
		return false;

	nd_job_horizon_in_hdr_t hdr;
	memset(&hdr, 0, sizeof(hdr));
	hdr.world_id      = world_id;
	hdr.planet_bits   = nd_field_get_planet_bits();
	hdr.ring_idx      = (uint8_t)r;
	hdr.need_height   = need_height ? 1u : 0u;
	hdr.has_prev_ring = send_prev ? 1u : 0u;
	hdr.has_far_seed  = send_far ? 1u : 0u;
	hdr.room_w        = nd_field_get_room_w();
	hdr.room_h        = nd_field_get_room_h();
	hdr.room_d        = nd_field_get_room_d();
	hdr.sea_level     = sea_level;
	hdr.cx            = rcx;
	hdr.cy            = rcy;
	hdr.half_wu       = rhalf;
	hdr.sun_local[0]  = sun_local[0];
	hdr.sun_local[1]  = sun_local[1];
	hdr.sun_local[2]  = sun_local[2];

	uint8_t *p = in_buf;
	memcpy(p, &hdr, sizeof(hdr));
	p += sizeof(hdr);
	if (send_prev) {
		memcpy(p, ring, sizeof(nd_seven_horizon_ring_t));
		p += sizeof(nd_seven_horizon_ring_t);
	}
	if (send_far) {
		memcpy(p, &s_gl.terr_horizon_rings[1], sizeof(nd_seven_horizon_ring_t));
		p += sizeof(nd_seven_horizon_ring_t);
	}

	int32_t jid = stl_job_submit(ND_JOB_HORIZON_RING, in_buf, (uint32_t)in_len,
	                             (uint32_t)sizeof(nd_job_horizon_out_t));
	free(in_buf);
	if (jid <= 0)
		return false;

	s_gl.job_horizon[r]          = jid;
	s_gl.horizon_in_flight[r]    = 1u;
	s_gl.horizon_submit_epoch[r] = epoch;
	return true;
}

void gl_update_terr_horizon_map(float tx, float ty,
                                const float E[3], const float S[3], const float N[3])
{
	float cx[ND_TERR_HORIZ_RINGS];
	float cy[ND_TERR_HORIZ_RINGS];
	float half[ND_TERR_HORIZ_RINGS];
	if (!nd_seven_gl_horizon_windows(s_gl.cur_dist, tx, ty, cx, cy, half)) {
		s_gl.terr_horizon_valid = false;
		s_gl.horizon_have_req = false;
		return;
	}
	if (!gl_ensure_terr_horizon_target()) {
		s_gl.terr_horizon_valid = false;
		return;
	}

	/* Local (East, South, Up) sun vector matching s_fs_terrain L_day */
	float se = s_gl.cur_sun_dir[0] * E[0] + s_gl.cur_sun_dir[1] * E[1] + s_gl.cur_sun_dir[2] * E[2];
	float ss = s_gl.cur_sun_dir[0] * S[0] + s_gl.cur_sun_dir[1] * S[1] + s_gl.cur_sun_dir[2] * S[2];
	float sn = s_gl.cur_sun_dir[0] * N[0] + s_gl.cur_sun_dir[1] * N[1] + s_gl.cur_sun_dir[2] * N[2];
	float sun_local[3];
	if (sn > -0.08f) {
		float lz = (sn > 0.12f) ? sn : 0.12f;
		float inv_len = 1.0f / sqrtf(se * se + ss * ss + lz * lz + 1e-12f);
		sun_local[0] = se * inv_len;
		sun_local[1] = ss * inv_len;
		sun_local[2] = lz * inv_len;
	} else {
		sun_local[0] = 0.0f;
		sun_local[1] = 0.0f;
		sun_local[2] = -1.0f;
	}

	for (int r = 0; r < ND_TERR_HORIZ_RINGS; r++) {
		s_gl.horizon_last_cx[r]   = cx[r];
		s_gl.horizon_last_cy[r]   = cy[r];
		s_gl.horizon_last_half[r] = half[r];
	}
	s_gl.horizon_last_sun[0] = sun_local[0];
	s_gl.horizon_last_sun[1] = sun_local[1];
	s_gl.horizon_last_sun[2] = sun_local[2];
	s_gl.horizon_last_world  = s_gl.cur_pdef.world_id;
	s_gl.horizon_last_sea    = s_gl.cur_base_sea_level;
	s_gl.horizon_have_req    = true;

	/* Submit Far Cascade (r = 1) first so Near Cascade (r = 0) seeds its sunward border from it.
	 * At most 1 horizon ring job submitted per frame; completed rings upload in gl_poll_upload_one_async_asset(). */
	for (int r = ND_TERR_HORIZ_RINGS - 1; r >= 0; r--) {
		if (gl_submit_horizon_ring_if_needed(r))
			break;
	}

	s_gl.terr_horizon_valid = (s_gl.terr_horizon_rings[0].valid && s_gl.terr_horizon_rings[1].valid);
}

void gl_bind_terr_horizon(GLint loc_tex, int unit)
{
	glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
	glBindTexture(GL_TEXTURE_2D, (s_gl.terr_horizon_valid && s_gl.terr_horizon_tex)
	                             ? s_gl.terr_horizon_tex : 0);
	if (loc_tex >= 0)
		glUniform1i(loc_tex, unit);
	glActiveTexture(GL_TEXTURE0);
}

float nd_seven_gl_cloud_shadow_from_density(float density, float frag_z)
{
	nd_cloud_deck_t deck = nd_seven_gl_cloud_deck();
	float hi = deck.z_top;
	float lo = deck.z_bot * 0.85f;
	if (frag_z >= hi) return 0.0f;
	float slice_fade = gl_smoothstep01(hi, lo, frag_z);
	float s = gl_smoothstep01(0.05f, 0.66f, density * slice_fade);
	return s > 0.95f ? 0.95f : s;
}

float nd_seven_gl_scene_light(float cloud_shadow, float diffuse)
{
	float sun_trans = 1.0f - (float)ND_CLOUD_SHADOW_DIRECT_LOSS * cloud_shadow;
	float amb_trans = 1.0f - (float)ND_CLOUD_SHADOW_AMBIENT_LOSS * cloud_shadow;
	return 0.45f * amb_trans + 0.55f * diffuse * sun_trans;
}
