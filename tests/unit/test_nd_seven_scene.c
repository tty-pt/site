#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "nd_seven_scene.h"

static void test_init_reset_and_caps(void)
{
	nd_scene_mesh3d_t   m3d_buf[4];
	nd_flora_inst_t     imp_buf[3];
	nd_mob_actor_in_t   mob_buf[2];
	nd_scene_sprite_t   spr_buf[4];
	nd_scene_particle_t pt_buf[3];
	nd_scene_light_t    lt_buf[2];
	nd_seven_scene_t    sc;

	nd_seven_scene_init(&sc,
	                    m3d_buf, 4u,
	                    imp_buf, 3u,
	                    mob_buf, 2u,
	                    spr_buf, 4u,
	                    pt_buf, 3u,
	                    lt_buf, 2u);

	assert(sc.mesh3d_cap == 4u && sc.mesh3d_count == 0u);
	assert(sc.impostor_cap == 3u && sc.impostor_count == 0u);
	assert(sc.mob_cap == 2u && sc.mob_count == 0u);
	assert(sc.sprite_cap == 4u && sc.sprite_count == 0u);
	assert(sc.particle_cap == 3u && sc.particle_count == 0u);
	assert(sc.light_cap == 2u && sc.light_count == 0u);

	/* Reject invalid mesh_id == 0 without counting as capacity overflow */
	nd_scene_mesh3d_t bad_m = { .wx = 1.0f, .mesh_id = 0u };
	assert(!nd_seven_scene_add_mesh3d(&sc, &bad_m));
	assert(sc.mesh3d_count == 0u);
	assert(sc.dropped_mesh3d == 0u);

	/* Fill mesh3d to capacity and check overflow counter */
	for (uint32_t i = 0; i < 6u; i++) {
		nd_scene_mesh3d_t m = {
			.wx = (float)i * 10.0f,
			.wy = 20.0f,
			.wz = 5.0f,
			.width = 40.0f,
			.height = 120.0f,
			.tint_rgba = 0xFFFFFFFFu,
			.mesh_id = (uint16_t)(10u + i),
			.style = 2u,
			.sway_kind = ND_SCENE_SWAY_WOODY,
			.biome_id = (i == 0u) ? 99u : 10u, /* out-of-range biome sanitized */
			.flags = ND_SCENE_M3D_HAS_BIOME | ND_SCENE_M3D_TALL_TREE
		};
		bool ok = nd_seven_scene_add_mesh3d(&sc, &m);
		assert(ok == (i < 4u));
	}
	assert(sc.mesh3d_count == 4u);
	assert(sc.dropped_mesh3d == 2u);
	/* Biome 99 must have cleared ND_SCENE_M3D_HAS_BIOME */
	assert((sc.mesh3d[0].flags & ND_SCENE_M3D_HAS_BIOME) == 0u);
	assert(sc.mesh3d[0].biome_id == 0u);
	assert((sc.mesh3d[1].flags & ND_SCENE_M3D_HAS_BIOME) != 0u);
	assert(sc.mesh3d[1].biome_id == 10u);

	/* Lights: reject zero-intensity / tiny-radius, cap at 2 */
	nd_scene_light_t bad_l = { .intensity = 0.0f, .radius = 100.0f };
	assert(!nd_seven_scene_add_light(&sc, &bad_l));
	assert(sc.dropped_lights == 0u);
	nd_scene_light_t ok_l = { .wx = 5.0f, .wy = 6.0f, .wz = 10.0f,
	                          .r = 1.0f, .g = 0.9f, .b = 0.7f,
	                          .intensity = 1.25f, .radius = 800.0f };
	assert(nd_seven_scene_add_light(&sc, &ok_l));
	assert(nd_seven_scene_add_light(&sc, &ok_l));
	assert(!nd_seven_scene_add_light(&sc, &ok_l));
	assert(sc.light_count == 2u && sc.dropped_lights == 1u);

	/* Impostors, mobs, particles cap enforcement */
	nd_flora_inst_t fi = { .wx = 100.0f, .wy = 200.0f, .wz = 12.0f, .scale = 180.0f };
	for (int i = 0; i < 4; i++) (void)nd_seven_scene_add_impostor(&sc, &fi);
	assert(sc.impostor_count == 3u && sc.dropped_impostors == 1u);

	nd_mob_actor_in_t mob;
	memset(&mob, 0, sizeof(mob));
	for (int i = 0; i < 3; i++) (void)nd_seven_scene_add_mob(&sc, &mob);
	assert(sc.mob_count == 2u && sc.dropped_mobs == 1u);

	nd_scene_particle_t pt = { .wx = 1.0f, .wy = 2.0f, .wz = 3.0f, .width = 4.0f, .height = 4.0f };
	for (int i = 0; i < 5; i++) (void)nd_seven_scene_add_particle(&sc, &pt);
	assert(sc.particle_count == 3u && sc.dropped_particles == 2u);

	/* Reset clears counts & drops but preserves capacities */
	nd_seven_scene_reset(&sc);
	assert(sc.mesh3d_count == 0u && sc.dropped_mesh3d == 0u && sc.mesh3d_cap == 4u);
	assert(sc.impostor_count == 0u && sc.dropped_impostors == 0u && sc.impostor_cap == 3u);
	assert(sc.light_count == 0u && sc.dropped_lights == 0u && sc.light_cap == 2u);
}

static void test_deterministic_sprite_and_particle_sort(void)
{
	nd_scene_mesh3d_t   m3d_buf[2];
	nd_scene_sprite_t   spr_buf[8];
	nd_scene_particle_t pt_buf[6];
	nd_seven_scene_t    sc;

	nd_seven_scene_init(&sc, m3d_buf, 2u, NULL, 0u, NULL, 0u, spr_buf, 8u, pt_buf, 6u, NULL, 0u);

	/* Add 3D meshes in unsorted order — sprite sort must NEVER reorder mesh3d[] */
	nd_scene_mesh3d_t m0 = { .wx = 500.0f, .wy = 500.0f, .mesh_id = 42u };
	nd_scene_mesh3d_t m1 = { .wx = -500.0f, .wy = -500.0f, .mesh_id = 7u };
	assert(nd_seven_scene_add_mesh3d(&sc, &m0));
	assert(nd_seven_scene_add_mesh3d(&sc, &m1));

	/* Add sprites with deliberate equal-depth ties to verify deterministic tie-break */
	nd_scene_sprite_t s_in[6] = {
		{ .wx = 10.0f, .wy = 50.0f, .wz = 0.0f, .sort_id = 3u },
		{ .wx = 10.0f, .wy = 20.0f, .wz = 0.0f, .sort_id = 9u },
		{ .wx = 10.0f, .wy = 20.0f, .wz = 0.0f, .sort_id = 2u },
		{ .wx = 5.0f,  .wy = 20.0f, .wz = 0.0f, .sort_id = 5u },
		{ .wx = 10.0f, .wy = 20.0f, .wz = 0.0f, .style = 5u, .sort_id = 8u }, /* grass bias -8.5 */
		{ .wx = 10.0f, .wy = -10.0f, .wz = 0.0f, .sort_id = 1u },
	};
	for (int i = 0; i < 6; i++)
		assert(nd_seven_scene_add_sprite(&sc, &s_in[i]));

	/* Camera looking North (yaw = 0 -> cos_y = 1, sin_y = 0) */
	nd_seven_scene_sort_sprites(&sc, 0.0f, 0.0f, 1.0f, 0.0f);

	/* Expected order:
	 *   0: wy=-10 (key=-10) sort_id=1
	 *   1: wy=20, style=5 (key=11.5) sort_id=8
	 *   2: wy=20, wx=5 (key=20) sort_id=5
	 *   3: wy=20, wx=10, sort_id=2
	 *   4: wy=20, wx=10, sort_id=9
	 *   5: wy=50 (key=50) sort_id=3 */
	assert(sc.sprites[0].sort_id == 1u);
	assert(sc.sprites[1].sort_id == 8u);
	assert(sc.sprites[2].sort_id == 5u);
	assert(sc.sprites[3].sort_id == 2u);
	assert(sc.sprites[4].sort_id == 9u);
	assert(sc.sprites[5].sort_id == 3u);

	/* mesh3d[] untouched */
	assert(sc.mesh3d[0].mesh_id == 42u);
	assert(sc.mesh3d[1].mesh_id == 7u);

	/* Particles sorted along rotated camera yaw (yaw = 90 deg -> cos_y = 0, sin_y = 1) */
	nd_scene_particle_t p_in[4] = {
		{ .wx = 30.0f, .wy = 0.0f, .wz = 1.0f },
		{ .wx = -5.0f, .wy = 0.0f, .wz = 1.0f },
		{ .wx = 10.0f, .wy = 0.0f, .wz = 2.0f },
		{ .wx = 10.0f, .wy = 0.0f, .wz = 0.5f },
	};
	for (int i = 0; i < 4; i++)
		assert(nd_seven_scene_add_particle(&sc, &p_in[i]));
	nd_seven_scene_sort_particles(&sc, 0.0f, 0.0f, 0.0f, 1.0f);
	assert(sc.particles[0].wx == -5.0f);
	assert(sc.particles[1].wx == 10.0f && sc.particles[1].wz == 0.5f);
	assert(sc.particles[2].wx == 10.0f && sc.particles[2].wz == 2.0f);
	assert(sc.particles[3].wx == 30.0f);
}

int main(void)
{
	test_init_reset_and_caps();
	test_deterministic_sprite_and_particle_sort();
	printf("test_nd_seven_scene: ALL PASS (caps, sanitization, deterministic sort, zero mesh3d leakage)\n");
	return 0;
}
