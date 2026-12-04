/*
 * nd_seven_scene.c — Pure-C Typed Frame Packet Assembly & Deterministic Sorting.
 */
#include "nd_seven_scene.h"
#include <string.h>

void nd_seven_scene_init(nd_seven_scene_t *scene,
                         nd_scene_mesh3d_t *mesh3d_buf, uint32_t mesh3d_cap,
                         nd_flora_inst_t *impostor_buf, uint32_t impostor_cap,
                         nd_mob_actor_in_t *mob_buf, uint32_t mob_cap,
                         nd_scene_sprite_t *sprite_buf, uint32_t sprite_cap,
                         nd_scene_particle_t *particle_buf, uint32_t particle_cap,
                         nd_scene_light_t *light_buf, uint32_t light_cap)
{
	if (!scene) return;
	memset(scene, 0, sizeof(*scene));
	scene->mesh3d        = mesh3d_buf;
	scene->mesh3d_cap    = mesh3d_buf ? mesh3d_cap : 0u;
	scene->impostors     = impostor_buf;
	scene->impostor_cap  = impostor_buf ? impostor_cap : 0u;
	scene->mobs          = mob_buf;
	scene->mob_cap       = mob_buf ? mob_cap : 0u;
	scene->sprites       = sprite_buf;
	scene->sprite_cap    = sprite_buf ? sprite_cap : 0u;
	scene->particles     = particle_buf;
	scene->particle_cap  = particle_buf ? particle_cap : 0u;
	scene->lights        = light_buf;
	scene->light_cap     = light_buf ? light_cap : 0u;
}

void nd_seven_scene_reset(nd_seven_scene_t *scene)
{
	if (!scene) return;
	scene->mesh3d_count      = 0u;
	scene->impostor_count    = 0u;
	scene->grass_chunks      = NULL;
	scene->grass_chunk_count = 0u;
	scene->mob_count         = 0u;
	scene->mob_dt            = 1.0f / 60.0f;
	scene->sprite_count      = 0u;
	scene->particle_count    = 0u;
	scene->light_count       = 0u;
	scene->atlas_rgba        = NULL;
	scene->dropped_mesh3d    = 0u;
	scene->dropped_impostors = 0u;
	scene->dropped_mobs      = 0u;
	scene->dropped_sprites   = 0u;
	scene->dropped_particles = 0u;
	scene->dropped_lights    = 0u;
}

bool nd_seven_scene_add_mesh3d(nd_seven_scene_t *scene, const nd_scene_mesh3d_t *item)
{
	if (!scene || !item || item->mesh_id == 0u)
		return false;
	if (!scene->mesh3d || scene->mesh3d_count >= scene->mesh3d_cap) {
		scene->dropped_mesh3d++;
		return false;
	}
	nd_scene_mesh3d_t m = *item;
	if ((m.flags & ND_SCENE_M3D_HAS_BIOME) && m.biome_id > 18u) {
		m.flags &= (uint8_t)~ND_SCENE_M3D_HAS_BIOME;
		m.biome_id = 0u;
	}
	scene->mesh3d[scene->mesh3d_count++] = m;
	return true;
}

bool nd_seven_scene_add_impostor(nd_seven_scene_t *scene, const nd_flora_inst_t *inst)
{
	if (!scene || !inst)
		return false;
	if (!scene->impostors || scene->impostor_count >= scene->impostor_cap) {
		scene->dropped_impostors++;
		return false;
	}
	scene->impostors[scene->impostor_count++] = *inst;
	return true;
}

bool nd_seven_scene_add_mob(nd_seven_scene_t *scene, const nd_mob_actor_in_t *mob)
{
	if (!scene || !mob)
		return false;
	if (!scene->mobs || scene->mob_count >= scene->mob_cap) {
		scene->dropped_mobs++;
		return false;
	}
	scene->mobs[scene->mob_count++] = *mob;
	return true;
}

bool nd_seven_scene_add_sprite(nd_seven_scene_t *scene, const nd_scene_sprite_t *spr)
{
	if (!scene || !spr)
		return false;
	if (!scene->sprites || scene->sprite_count >= scene->sprite_cap) {
		scene->dropped_sprites++;
		return false;
	}
	nd_scene_sprite_t s = *spr;
	if ((s.flags & ND_SCENE_SPR_HAS_BIOME) && s.biome_id > 18u) {
		s.flags &= (uint8_t)~ND_SCENE_SPR_HAS_BIOME;
		s.biome_id = 0u;
	}
	scene->sprites[scene->sprite_count++] = s;
	return true;
}

bool nd_seven_scene_add_particle(nd_seven_scene_t *scene, const nd_scene_particle_t *pt)
{
	if (!scene || !pt)
		return false;
	if (!scene->particles || scene->particle_count >= scene->particle_cap) {
		scene->dropped_particles++;
		return false;
	}
	scene->particles[scene->particle_count++] = *pt;
	return true;
}

bool nd_seven_scene_add_light(nd_seven_scene_t *scene, const nd_scene_light_t *light)
{
	if (!scene || !light || light->intensity <= 0.001f || light->radius <= 1.0f)
		return false;
	if (!scene->lights || scene->light_count >= scene->light_cap) {
		scene->dropped_lights++;
		return false;
	}
	scene->lights[scene->light_count++] = *light;
	return true;
}

static inline float sprite_depth_key(const nd_scene_sprite_t *s,
                                     float cam_tx, float cam_ty,
                                     float cos_y, float sin_y)
{
	float rx = s->wx - cam_tx;
	float ry = s->wy - cam_ty;
	/* Grass-style 2D tufts sort slightly behind standing entities at equal Y */
	float bias = (s->style == 5u) ? -8.5f : 0.0f;
	return rx * sin_y + ry * cos_y + bias;
}

static inline bool sprite_less(const nd_scene_sprite_t *a, const nd_scene_sprite_t *b,
                               float cam_tx, float cam_ty, float cos_y, float sin_y)
{
	float ka = sprite_depth_key(a, cam_tx, cam_ty, cos_y, sin_y);
	float kb = sprite_depth_key(b, cam_tx, cam_ty, cos_y, sin_y);
	if (ka != kb) return ka < kb;
	if (a->wx != b->wx) return a->wx < b->wx;
	if (a->wy != b->wy) return a->wy < b->wy;
	if (a->wz != b->wz) return a->wz < b->wz;
	return a->sort_id < b->sort_id;
}

void nd_seven_scene_sort_sprites(nd_seven_scene_t *scene,
                                 float cam_tx, float cam_ty,
                                 float cos_y, float sin_y)
{
	if (!scene || !scene->sprites || scene->sprite_count <= 1u)
		return;
	uint32_t n = scene->sprite_count;
	nd_scene_sprite_t *arr = scene->sprites;

	/* Shell sort with Ciura gaps: in-place, zero scratch, fast for N <= 4096 */
	static const uint32_t gaps[] = { 701u, 301u, 132u, 57u, 23u, 10u, 4u, 1u };
	for (size_t gi = 0; gi < sizeof(gaps) / sizeof(gaps[0]); gi++) {
		uint32_t gap = gaps[gi];
		if (gap >= n) continue;
		for (uint32_t i = gap; i < n; i++) {
			nd_scene_sprite_t tmp = arr[i];
			uint32_t j = i;
			while (j >= gap && sprite_less(&tmp, &arr[j - gap], cam_tx, cam_ty, cos_y, sin_y)) {
				arr[j] = arr[j - gap];
				j -= gap;
			}
			arr[j] = tmp;
		}
	}
}

static inline float particle_depth_key(const nd_scene_particle_t *p,
                                       float cam_tx, float cam_ty,
                                       float cos_y, float sin_y)
{
	return (p->wx - cam_tx) * sin_y + (p->wy - cam_ty) * cos_y + 14.0f;
}

static inline bool particle_less(const nd_scene_particle_t *a, const nd_scene_particle_t *b,
                                 float cam_tx, float cam_ty, float cos_y, float sin_y)
{
	float ka = particle_depth_key(a, cam_tx, cam_ty, cos_y, sin_y);
	float kb = particle_depth_key(b, cam_tx, cam_ty, cos_y, sin_y);
	if (ka != kb) return ka < kb;
	if (a->wx != b->wx) return a->wx < b->wx;
	if (a->wy != b->wy) return a->wy < b->wy;
	return a->wz < b->wz;
}

void nd_seven_scene_sort_particles(nd_seven_scene_t *scene,
                                   float cam_tx, float cam_ty,
                                   float cos_y, float sin_y)
{
	if (!scene || !scene->particles || scene->particle_count <= 1u)
		return;
	uint32_t n = scene->particle_count;
	nd_scene_particle_t *arr = scene->particles;

	static const uint32_t gaps[] = { 701u, 301u, 132u, 57u, 23u, 10u, 4u, 1u };
	for (size_t gi = 0; gi < sizeof(gaps) / sizeof(gaps[0]); gi++) {
		uint32_t gap = gaps[gi];
		if (gap >= n) continue;
		for (uint32_t i = gap; i < n; i++) {
			nd_scene_particle_t tmp = arr[i];
			uint32_t j = i;
			while (j >= gap && particle_less(&tmp, &arr[j - gap], cam_tx, cam_ty, cos_y, sin_y)) {
				arr[j] = arr[j - gap];
				j -= gap;
			}
			arr[j] = tmp;
		}
	}
}
