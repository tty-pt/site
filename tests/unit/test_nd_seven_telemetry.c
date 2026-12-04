#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <nd/bcp-types.h>
#include <nd/seven-world.h>
#include "nd_seven.h"
#include "nd_seven_gl.h"
#include "nd_seven_ground.h"
#include "nd_seven_motion.h"

static nd_client_state_t s_st;

static void setup_forest_map(int x, int y, int biome)
{
	nd_seven_forget();
	memset(&s_st, 0, sizeof(s_st));
	strcpy(s_st.preferred_driver, "lamina-seven");
	s_st.map_data.width = s_st.map_data.height = 7;
	s_st.map_data.player_x = s_st.map_data.player_y = 3;
	s_st.map_data.pos[0] = (int16_t)x;
	s_st.map_data.pos[1] = (int16_t)y;
	for (int i = 0; i < 49; i++) {
		nd_map_tile_t *t = &s_st.map_data.tiles[i];
		t->bio_idx = (uint8_t)biome;
		t->exits = 0x1B;
		t->fg_l = t->fg = t->fg_r = 10;
	}
	s_st.map_data.tiles[3 * 7 + 3].flags = ND_MAP_FLAG_PLAYER;
	s_st.map_data.tiles[3 * 7 + 3].symbol = '!';
	nd_seven_set_lamb(NDW_CENTER_X, NDW_CENTER_Y);
	nd_seven_sync_origin(&s_st);
}

int main(void)
{
	setup_forest_map(10, 10, 10);
	nd_seven_apply_quality_preset(ND_QUALITY_HIGH);
	nd_seven_set_zoom(1.0f);
	nd_seven_set_cam_angles(0.0f, 35.0f);

	/* 1. Animation time freeze determinism */
	assert(nd_seven_is_anim_time_frozen() == 0);
	nd_seven_set_anim_time_freeze(1, 123.5f);
	assert(nd_seven_is_anim_time_frozen() == 1);
	assert(fabsf(nd_seven_get_anim_time() - 123.5f) < 1e-4f);

	nd_seven_step_anim(30u);
	assert(fabsf(nd_seven_get_anim_time() - 123.5f) < 1e-4f);

	for (int i = 0; i < 10; i++)
		(void)nd_seven_tick(&s_st, 0.016f);
	assert(fabsf(nd_seven_get_anim_time() - 123.5f) < 1e-4f);

	/* Unfreeze must resume clock progression */
	nd_seven_set_anim_time_freeze(0, 0.0f);
	assert(nd_seven_is_anim_time_frozen() == 0);
	float t_before = nd_seven_get_anim_time();
	(void)nd_seven_tick(&s_st, 0.016f);
	assert(nd_seven_get_anim_time() > t_before);

	/* Re-freeze at midday for deterministic render test */
	nd_seven_set_anim_time_freeze(1, 0.0f);

	/* 2. Render through hidden tree-shadow warmup (<= 2 frames) to Reveal Frame 1 */
	nd_seven_gl_telemetry_t tel;
	for (int f = 0; f < 2; f++) {
		nd_seven_render(1280, 720, &s_st);
		nd_seven_gl_get_telemetry(&tel);
		if (tel.curtain_lifted == 1u)
			break;
	}

	assert(tel.curtain_lifted == 1u);
	assert(tel.boot_pct == 100u);
	assert(tel.post_curtain_frames == 1u);
	assert(tel.frame_count >= 1u);
	assert(tel.terrain_chunks > 0u);
	assert(tel.veg_passes <= 6u);
	assert(tel.impostor_draws <= 2u);
	assert(tel.last_frame_ms >= 0.0f);
	assert(tel.boot_ms >= 0.0f);

	/* 3. Render next frame and confirm counters reset per frame (non-monotonic accumulation) */
	uint32_t f1 = tel.frame_count;
	uint32_t p1 = tel.post_curtain_frames;
	nd_seven_render(1280, 720, &s_st);
	nd_seven_gl_telemetry_t tel2;
	nd_seven_gl_get_telemetry(&tel2);

	assert(tel2.frame_count == f1 + 1u);
	assert(tel2.post_curtain_frames == p1 + 1u);
	assert(tel2.terrain_chunks > 0u);
	assert(tel2.veg_passes <= 6u);
	assert(tel2.impostor_draws <= 2u);

	/* 4. Direct timing setter sanity */
	nd_seven_gl_record_frame_timing(4.25f, 312.5f);
	nd_seven_gl_get_telemetry(&tel2);
	assert(fabsf(tel2.last_frame_ms - 4.25f) < 1e-4f);
	assert(fabsf(tel2.boot_ms - 312.5f) < 1e-4f);

	printf("test_nd_seven_telemetry: ALL PASS (f=%u post=%u terr=%u m3d=%u imp=%u grass=%u passes=%u imp_draws=%u)\n",
	       tel.frame_count, tel.post_curtain_frames, tel.terrain_chunks,
	       tel.mesh3d_instances, tel.impostor_instances, tel.grass_chunks,
	       tel.veg_passes, tel.impostor_draws);
	return 0;
}
