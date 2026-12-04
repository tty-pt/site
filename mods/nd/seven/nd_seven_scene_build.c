/*
 * nd_seven_scene_build.c — Near-Room Objects, Entities, Mob Foot IK & Typed Scene Assembly.
 */

#include "nd_seven_internal.h"

static uint8_t entity_atlas_sprite(uint8_t sprite_id)
{
	if (sprite_id > 0 && sprite_id < NDS_COUNT)
		return sprite_id;
	return 0;
}

static void seven_classify_obj_style(const ndw_obj_t *o,
                                     const nd_seven_sprite_rect_t *sr,
                                     uint16_t *out_mesh_id,
                                     uint8_t *out_style,
                                     uint8_t *out_sway_kind,
                                     uint8_t *out_shadow_rx,
                                     uint8_t *out_shadow_ry)
{
	uint16_t mesh_id = 0;
	uint8_t style = ND_BB_STYLE_STANDARD;
	uint8_t sway = ND_SCENE_SWAY_NONE;
	uint8_t srx = 0, sry = 0;

	if (o) {
		mesh_id = nd_seven_obj_mesh3d_id(o);
		bool is_non_trunk_plant =
			(ND_PLANT_UNPACK_PRESENT(o->plant_id) && o->col_mask == ND_PLANT_COL_NONE) ||
			(o->glyph == 'f' || o->glyph == 'F' || o->glyph == 'r' || o->glyph == 'R') ||
			(sr && sr->h <= 30 && o->kind != NDW_K_CACTUS);

		switch (o->kind) {
		case NDW_K_DECID:
		case NDW_K_TALL:
			if (sr && sr->w > 80) {
				uint32_t rx = (uint32_t)(sr->w * 0.16f);
				if (rx > 48u) rx = 48u;
				srx = (uint8_t)rx;
				sry = (uint8_t)(rx * 0.45f > 6.0f ? rx * 0.45f : 6.0f);
			} else {
				srx = (uint8_t)(is_non_trunk_plant ? (o->big ? 8 : 5) : (o->big ? 14 : 10));
				sry = (uint8_t)(is_non_trunk_plant ? 3 : (o->big ? 6 : 4));
			}
			sway = is_non_trunk_plant ? ND_SCENE_SWAY_HERB : ND_SCENE_SWAY_WOODY;
			style = ND_BB_STYLE_FLORA;
			break;
		case NDW_K_FIR:
			srx = (uint8_t)(o->big ? 10 : 7);
			sry = 4;
			style = ND_BB_STYLE_FLORA;
			sway = is_non_trunk_plant ? ND_SCENE_SWAY_HERB : ND_SCENE_SWAY_WOODY;
			break;
		case NDW_K_CACTUS:
			srx = (uint8_t)(o->big ? 9 : 6);
			sry = 4;
			style = ND_BB_STYLE_FLORA;
			sway = ND_SCENE_SWAY_NONE;
			break;
		case NDW_K_STONE:
			srx = 4;
			sry = 2;
			style = ND_BB_STYLE_MINERAL;
			break;
		case NDW_K_ROCK:
			srx = 7;
			sry = 3;
			style = ND_BB_STYLE_MINERAL;
			break;
		case NDW_K_BOULDER:
			if (sr && sr->w > 24) {
				uint32_t rx = (uint32_t)(sr->w * 0.34f);
				if (rx < 11u) rx = 11u;
				if (rx > 22u) rx = 22u;
				srx = (uint8_t)rx;
				sry = (uint8_t)(rx * 0.45f > 5.0f ? rx * 0.45f : 5.0f);
			} else {
				srx = 11;
				sry = 5;
			}
			style = ND_BB_STYLE_MINERAL;
			break;
		default:
			break;
		}
	}

	*out_mesh_id = mesh_id;
	*out_style = style;
	*out_sway_kind = sway;
	*out_shadow_rx = srx;
	*out_shadow_ry = sry;
}

void nd_seven_calc_obj_dims(const ndw_obj_t *o, float sr_w, float sr_h,
                            float *out_w, float *out_h, float *out_ay)
{
	float w = sr_w;
	float h = sr_h;
	float ay = o ? (float)ndw_obj_anchor_y(o, (int)sr_h) : 2.0f;
	if (o && h > 1.0f) {
		int is_plant = 0;
		unsigned sp_idx = 10u;
		unsigned is_big = o->big ? 1u : 0u;
		unsigned var_idx = (unsigned)(o->variant & 3u);
		if (ND_PLANT_UNPACK_PRESENT(o->plant_id)) {
			sp_idx = ND_PLANT_UNPACK_IDX(o->plant_id);
			is_big = ND_PLANT_UNPACK_BIG(o->plant_id);
			var_idx = (ND_PLANT_UNPACK_VAR(o->plant_id) - 1u) & 3u;
			nd_m3d_plant_metric_dims(sp_idx, is_big, &w, &h, &ay);
			is_plant = 1;
		} else if (o->kind == NDW_K_DECID || o->kind == NDW_K_TALL ||
		           o->kind == NDW_K_FIR || o->kind == NDW_K_CACTUS) {
			sp_idx = (o->kind == NDW_K_FIR) ? 1u :
			         ((o->kind == NDW_K_TALL) ? 2u :
			         ((o->kind == NDW_K_CACTUS) ? 6u : 10u));
			nd_m3d_plant_metric_dims(sp_idx, is_big, &w, &h, &ay);
			is_plant = 1;
		} else if (o->kind == NDW_K_STONE || o->kind == NDW_K_ROCK || o->kind == NDW_K_BOULDER) {
			nd_m3d_stone_metric_dims(o->kind, o->variant, &w, &h, &ay);
		}
		if (is_plant) {
			/* Deterministic per-instance biological age & isotropic stature variation
			 * coupled 1-to-1 with the 5-stage ontogeny 3D mesh template (zero anisotropic stretch). */
			uint32_t ph = ((uint32_t)o->x * 0x9E3779B1u) ^ ((uint32_t)o->y * 0x85EBCA77u) ^
			              ((uint32_t)o->plant_id * 0xC2B2AE3Du) ^ ((uint32_t)o->variant * 0x27D4EB2Fu);
			ph ^= ph >> 16;
			ph *= 0x7FEB352Du;
			ph ^= ph >> 15;
			float u01 = (float)(ph & 0xFFFFu) * (1.0f / 65535.0f);
			float v01 = (float)((ph >> 16) & 0xFFFFu) * (1.0f / 65535.0f);
			const PlantSpeciesMeta *meta = (sp_idx < ND_PLANT_MAX) ? plant_species_meta_get(sp_idx) : NULL;
			if (meta && meta->is_woody_tree &&
			    s_nd_plant_specs[sp_idx].big_col > 0u &&
			    s_nd_plant_specs[sp_idx].genes.big_h >= 180u) {
				float big_w = (float)s_nd_plant_specs[sp_idx].genes.big_w;
				float big_h = (float)s_nd_plant_specs[sp_idx].genes.big_h;
				float slot_age = nd_seven_plant_slot_age(sp_idx, is_big, var_idx);
				float age_norm = fmaxf(0.06f, fminf(0.98f, slot_age + (u01 - 0.5f) * 0.10f));
				plant_ontogeny_t onto = plant_eval_ontogeny(age_norm, meta->arch_class);
				float iso_var = 0.94f + 0.12f * v01;
				w = big_w * onto.crown_w_scale * iso_var;
				h = big_h * onto.height_scale * iso_var;
				float min_h = is_big ? fminf(240.0f, big_h * 0.56f) : 120.0f;
				if (h < min_h) {
					float lift = min_h / fmaxf(1.0f, h);
					w *= lift;
					h = min_h;
				}
				ay = fmaxf(1.5f, fminf(10.0f, h * 0.06f));
			} else {
				float iso = 0.88f + 0.24f * u01;
				w *= iso;
				h *= iso;
			}
		}
	}
	if (out_w)  *out_w  = w;
	if (out_h)  *out_h  = h;
	if (out_ay) *out_ay = ay;
}

static void seven_calc_obj_billboard_dims(const ndw_obj_t *o,
                                          const nd_seven_sprite_rect_t *sr,
                                          float *out_w, float *out_h, float *out_ay)
{
	float sr_w = sr ? (float)sr->w : 32.0f;
	float sr_h = sr ? (float)sr->h : 32.0f;
	nd_seven_calc_obj_dims(o, sr_w, sr_h, out_w, out_h, out_ay);
}
static const nd_entity_desc_t *
nd_seven_find_entity(const nd_client_state_t *st, uint32_t ref)
{
	if (!st || ref == 0)
		return NULL;
	for (size_t i = 0; i < (size_t)st->entity_count && i < sizeof(st->entities) / sizeof(st->entities[0]); i++) {
		if (st->entities[i].ref == ref)
			return &st->entities[i];
	}
	return NULL;
}

static void
seven_fill_actor_foot_ik(const nd_client_state_t *st, nd_mob_actor_in_t *ma)
{
	if (!st || !ma) return;
	if ((ma->flags & (ND_MOB_ACT_IN_WATER | ND_MOB_ACT_AIRBORNE)) != 0u) return;
	if (ma->dna.archetype == CREATURE_ARCH_PISCINE ||
	    ma->dna.archetype == CREATURE_ARCH_AVIAN)
		return;
	float sc = (ma->scale_wu_per_m > 1.0f) ? ma->scale_wu_per_m : 45.0f;
	float bs = (ma->dna.base_scale > 0.1f) ? ma->dna.base_scale : 1.0f;
	float cy = cosf(ma->yaw_rad), sy = sinf(ma->yaw_rad);
	int n_feet = (ma->dna.archetype == CREATURE_ARCH_BIPED) ? 2 : 4;
	float fx[4], fy[4];
	if (n_feet == 2) {
		fx[0] = -0.11f; fy[0] = 0.0f;
		fx[1] =  0.11f; fy[1] = 0.0f;
		fx[2] = fx[3] = fy[2] = fy[3] = 0.0f;
	} else {
		float sx = 0.14f * bs;
		float sy_f = 0.34f * bs;
		fx[0] = -sx; fy[0] =  sy_f;
		fx[1] =  sx; fy[1] =  sy_f;
		fx[2] = -sx; fy[2] = -sy_f;
		fx[3] =  sx; fy[3] = -sy_f;
	}
	for (int k = 0; k < n_feet; k++) {
		float rx = cy * fx[k] - sy * fy[k];
		float ry = sy * fx[k] + cy * fy[k];
		int32_t wx = (int32_t)lrintf(ma->world_x + rx * sc);
		int32_t wy = (int32_t)lrintf(ma->world_y + ry * sc);
		float fz = nd_seven_lamb_elevation_f(st, wx, wy);
		float dz = (fz - ma->world_z) / sc;
		if (dz < -0.45f) dz = -0.45f;
		if (dz >  0.45f) dz =  0.45f;
		ma->foot_dz[k] = dz;
	}
	ma->ik_active = 1u;
}

void
seven_emit_near_room_billboards(seven_frame_ctx_t *ctx)
{
	const nd_client_state_t *st = ctx->st;
	const float eff_cam_dist = ctx->eff_cam_dist;
	const float max_scenery_cull = ctx->max_scenery_cull;
	const int obj_i0 = ctx->obj_i0, obj_i1 = ctx->obj_i1;
	const int obj_j0 = ctx->obj_j0, obj_j1 = ctx->obj_j1;
	const int eff_lamb_row = ctx->eff_lamb_row;
	drawable_3d_t *dr = ctx->dr;
	nd_seven_scene_t *scene = ctx->scene;
	static float s_prev_mob_time = 0.0f;
	uint32_t mob_ik_count = 0;
	uint16_t sprite_seq = 0;

	for (int tj = obj_j0; tj <= obj_j1; tj++) {
		int n = 0;

		if (max_scenery_cull > 1.0f) {
			for (int ti = obj_i0; ti <= obj_i1 && n < MAX_DRAW - NDW_MAX_OBJ; ti++) {
				nd_spatial_tile_t sp;
				if (!nd_spatial_tile_resolve(st, ti, tj, &sp))
					continue;

				for (int k = 0; k < sp.obj_count && n < MAX_DRAW; k++) {
					if (sp.objs[k].harvested)
						continue;

					int32_t base_wx = (int32_t)sp.pos[0] * NDW_TILE_W;
					int32_t base_wy = -(int32_t)sp.pos[1] * NDW_TILE_H;

					if (sp.objs[k].is_entity) {
						dr[n].what = D_ENTITY;
						dr[n].ch = (char)sp.objs[k].glyph;
						dr[n].fg = sp.objs[k].fg;
						dr[n].wx = base_wx + sp.objs[k].x;
						dr[n].wy = base_wy + sp.objs[k].y;
						int32_t elev_q = nd_seven_ground_elevation_q12_4(dr[n].wx, dr[n].wy);
						dr[n].wz = nd_field_elevation_to_block(elev_q);
						dr[n].z_f = (float)elev_q / 16.0f;
						dr[n].flip = sp.objs[k].flip;
						dr[n].sprite_id = entity_atlas_sprite(sp.objs[k].sprite_id);
						dr[n].entity_flags = sp.objs[k].entity_flags;
						dr[n].entity_ref = sp.objs[k].entity_ref;
						snprintf(dr[n].name, sizeof(dr[n].name), "%s", sp.objs[k].name);
						n++;
					} else {
						dr[n].what = D_OBJ;
						dr[n].obj.x = sp.objs[k].x;
						dr[n].obj.y = sp.objs[k].y;
						dr[n].obj.kind = sp.objs[k].kind;
						dr[n].obj.variant = sp.objs[k].variant;
						dr[n].obj.slot_id = sp.objs[k].slot_id;
						dr[n].obj.hw = sp.objs[k].hw ? sp.objs[k].hw : (uint8_t)(sp.objs[k].kind == NDW_K_ROCK ? 6 : sp.objs[k].kind == NDW_K_BOULDER ? 10 : 0);
						dr[n].obj.hh = sp.objs[k].hh;
						dr[n].obj.anchor_y = sp.objs[k].anchor_y;
						dr[n].obj.plant_id = sp.objs[k].plant_id;
						dr[n].obj.col_mask = sp.objs[k].col_mask;
						dr[n].obj.glyph = sp.objs[k].glyph;
						dr[n].obj.fg = sp.objs[k].fg;
						dr[n].obj.big = sp.objs[k].big;
						dr[n].wx = base_wx + sp.objs[k].x;
						dr[n].wy = base_wy + sp.objs[k].y;
						int32_t elev_q = nd_seven_ground_elevation_q12_4(dr[n].wx, dr[n].wy);
						dr[n].wz = nd_field_elevation_to_block(elev_q);
						dr[n].z_f = (float)elev_q / 16.0f;
						dr[n].sprite_id = 0;
						dr[n].flip = 0;
						dr[n].entity_flags = 0;
						dr[n].entity_ref = 0;
						snprintf(dr[n].name, sizeof(dr[n].name), "%s", sp.objs[k].name);
						n++;
					}
				}
			}
		}
		if (tj == eff_lamb_row && n < MAX_DRAW) {
			int64_t lwx = 0, lwy = 0;
			nd_seven_world_pos(st, &lwx, &lwy);
			dr[n].what = D_LOCAL_PLAYER;
			dr[n].wx = (int32_t)lwx;
			dr[n].wy = (int32_t)lwy;
			float lamb_f = nd_seven_lamb_elevation_f(st, (int32_t)lwx, (int32_t)lwy);
			dr[n].wz = (int16_t)lamb_f;
			dr[n].z_f = lamb_f;
			dr[n].entity_flags = 0;
			dr[n].entity_ref = st ? st->me : 0u;
			dr[n].name[0] = '\0';
			n++;
		}

		for (int a = 0; a < n; a++) {
			int has_sprite = 0;
			int entity_spr = 0;
			int obj_flip = 0;
			nd_seven_sprite_rect_t obj_sr = { 0, 0, 0, 0 };
			float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
			float bw = 0.0f, bh = 0.0f;
			float bay = 0.0f, bwz_off = 0.0f;

			if (dr[a].what == D_LOCAL_PLAYER) {
				if (scene->mob_count < scene->mob_cap) {
					uint16_t world_id = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
					int16_t lamb_wl = 0;
					bool has_w = (seven_has_water_at(world_id, dr[a].wx, dr[a].wy, &lamb_wl) != 0);
					bool owner_glows = (nd_seven_is_universe_owner(st) != 0);
					const nd_entity_desc_t *me_ent = st ? nd_seven_find_entity(st, st->me) : NULL;
					uint32_t me_seed = (st && st->me) ? st->me : 42u;
					nd_mob_actor_in_t ma;
					memset(&ma, 0, sizeof(ma));
					ma.ref = (st && st->me) ? (uint64_t)st->me : 0ull;
					int pform = nd_seven_player_form();
					int use_custom = (s_custom_active && s_custom_preset_form == pform) ? 1 : 0;
					if (use_custom) {
						ma.dna = s_custom_dna;
						ma.state = s_custom_state;
					} else if (pform > 0) {
						seven_build_player_form_dna(pform, me_seed, &ma.dna, &ma.state);
					} else if (!creature_dna_resolve_entity(me_ent ? me_ent->art : NULL,
					                                        me_ent ? me_ent->name : NULL,
					                                        1, me_seed, &ma.dna, &ma.state)) {
						ma.dna = creature_dna_lamb_default(42u);
						ma.state.age = 0.15f;
						ma.state.weight = 0.65f;
						ma.state.coat_state = 0;
						ma.state.seed = 42u;
					}
					if (nd_seven_player_age_overridden())
						ma.state.age = nd_seven_player_age();
					ma.world_x = (float)dr[a].wx;
					ma.world_y = (float)dr[a].wy;
					ma.world_z = dr[a].z_f;
					ma.yaw_rad = nd_seven_get_lamb_yaw_rad();
					ma.scale_wu_per_m = 45.0f;
					ma.water_z = has_w ? (float)lamb_wl : -1000.0f;
					ma.alpha = 1.0f;
					ma.flags = ND_MOB_ACT_LOCAL_PLAYER | ND_MOB_ACT_HAS_ANIM_PARAMS |
					           (use_custom ? ND_MOB_ACT_CUSTOM_PREVIEW : 0u) |
					           (owner_glows ? ND_MOB_ACT_OWNER_GLOW : 0u) |
					           (s_prev_player_swimming ? ND_MOB_ACT_IN_WATER : 0u);
					seven_fill_actor_foot_ik(st, &ma);
					(void)nd_seven_scene_add_mob(scene, &ma);
				}
				continue;
			} else if (dr[a].what == D_ENTITY) {
				uint32_t seed = dr[a].entity_ref
				              ? dr[a].entity_ref
				              : (uint32_t)((uint32_t)dr[a].wx * 0x9E3779B1u ^ (uint32_t)dr[a].wy * 0x85EBCA77u);
				const nd_entity_desc_t *ent_desc = nd_seven_find_entity(st, dr[a].entity_ref);
				bool is_player_ent = (dr[a].entity_flags & ND_EF_PLAYER) != 0u;
				bool is_creature_ent = (dr[a].entity_flags & ND_EF_CREATURE) != 0u;
				creature_dna_t ent_dna;
				creature_state_t ent_st;
				int matched_species = creature_dna_resolve_entity(
					ent_desc ? ent_desc->art : NULL,
					dr[a].name, is_player_ent ? 1 : 0,
					seed, &ent_dna, &ent_st);
				if ((matched_species || is_player_ent || is_creature_ent) &&
				    scene->mob_count < scene->mob_cap) {
					if (!matched_species) {
						ent_dna = creature_dna_lamb_default(seed);
						memset(&ent_st, 0, sizeof(ent_st));
						ent_st.age = is_player_ent ? 0.15f : 0.60f;
						ent_st.weight = 0.65f;
						ent_st.seed = seed;
					}
					uint16_t world_id = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
					int16_t true_wl = 0;
					bool has_w = (seven_has_water_at(world_id, dr[a].wx, dr[a].wy, &true_wl) != 0);
					nd_mob_actor_in_t ma;
					memset(&ma, 0, sizeof(ma));
					ma.ref = dr[a].entity_ref
					       ? (uint64_t)dr[a].entity_ref
					       : (((uint64_t)(uint32_t)dr[a].wx << 32) | (uint64_t)(uint32_t)dr[a].wy | 1ull);
					ma.dna = ent_dna;
					ma.state = ent_st;
					ma.world_x = (float)dr[a].wx;
					ma.world_y = (float)dr[a].wy;
					ma.world_z = dr[a].z_f;
					ma.yaw_rad = dr[a].flip ? -1.5707963f : 1.5707963f;
					ma.scale_wu_per_m = 45.0f;
					ma.water_z = has_w ? (float)true_wl : -1000.0f;
					ma.alpha = 1.0f;
					if ((dr[a].entity_flags & ND_EF_UNIVERSE_OWNER) != 0u)
						ma.flags |= ND_MOB_ACT_OWNER_GLOW;
					if (ent_dna.archetype == CREATURE_ARCH_PISCINE) {
						ma.flags |= ND_MOB_ACT_IN_WATER;
						if (has_w) {
							float water_depth = (float)true_wl - dr[a].z_f;
							float fish_half_h = fmaxf(3.0f, fminf(36.0f,
								ent_dna.base_scale * 45.0f * (0.18f + 0.16f * ent_dna.arch.piscine.body_depth)));
							float min_z = dr[a].z_f + fish_half_h;
							float max_z = (float)true_wl - fish_half_h;
							if (min_z >= max_z) {
								ma.world_z = dr[a].z_f + water_depth * 0.5f;
							} else {
								float depth_band = fmaxf(fish_half_h, fminf(48.0f, water_depth * 0.45f));
								float target_z = (float)true_wl - depth_band;
								if (target_z < min_z) target_z = min_z;
								if (target_z > max_z) target_z = max_z;
								ma.world_z = target_z;
							}
						}
					} else if (ent_dna.archetype == CREATURE_ARCH_AVIAN) {
						float base_z = (has_w && (float)true_wl > dr[a].z_f) ? (float)true_wl : dr[a].z_f;
						float min_alt = (ent_dna.base_scale < 0.30f) ? 125.0f : 185.0f;
						float alt_span = (ent_dna.base_scale < 0.30f) ? 90.0f : 155.0f;
						float hover_h = min_alt + alt_span * (float)(seed & 7u) * (1.0f / 7.0f)
						              + 14.0f * sinf(s_frame_anim_time * 1.4f + (float)(seed & 255u) * 0.05f);
						ma.world_z = base_z + hover_h;
						ma.flags |= ND_MOB_ACT_AIRBORNE;
					} else if (has_w && dr[a].z_f < (float)true_wl - 0.15f) {
						ma.flags |= ND_MOB_ACT_IN_WATER;
					}
					if (mob_ik_count < 16u) {
						seven_fill_actor_foot_ik(st, &ma);
						if (ma.ik_active) mob_ik_count++;
					}
					(void)nd_seven_scene_add_mob(scene, &ma);
					continue;
				}
				int sprite = 0;
				if (dr[a].sprite_id) {
					sprite = dr[a].sprite_id;
				} else if (strstr(dr[a].name, "stone") || strstr(dr[a].name, "Stone") ||
				           dr[a].ch == '*' || dr[a].ch == 'o') {
					sprite = NDS_STONE_FLAT;
				} else {
					sprite = NDS_STONE_TINY;
				}
				entity_spr = sprite;
				const nd_seven_sprite_rect_t *sr = &nd_seven_sprite_rects[sprite];
				bw = (float)sr->w;
				bh = (float)sr->h;
				int off_y = (sr->h <= 24) ? (sr->h - (NDW_CELL_PX / 2)) : 6;
				if (off_y < 0) off_y = 0;
				if (off_y > sr->h - 4) off_y = sr->h - 4;
				bay = (float)off_y;
				bwz_off = bay;
				u0 = (float)sr->x / (float)ND_SEVEN_ATLAS_W;
				v0 = (float)sr->y / (float)ND_SEVEN_RUNTIME_ATLAS_H;
				u1 = (float)(sr->x + sr->w) / (float)ND_SEVEN_ATLAS_W;
				v1 = (float)(sr->y + sr->h) / (float)ND_SEVEN_RUNTIME_ATLAS_H;
				has_sprite = 1;
			} else if (dr[a].what == D_OBJ) {
				if (dr[a].obj.kind >= NDW_K_DECID && dr[a].obj.kind <= NDW_K_CACTUS) {
					uint16_t world = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
					int16_t w_level = 0;
					if (seven_has_water_at(world, dr[a].wx, dr[a].wy, &w_level) && dr[a].wz <= w_level)
						continue; /* Anti-submersion: omit trees/flora in water */
				}
				nd_seven_sprite_rect_t sr_val = { 0, 0, 32, 32 };
				if (nd_seven_obj_mesh3d_id(&dr[a].obj) != ND_MESH3D_NONE) {
					/* 3D plant/tree/rock/stone renders via mesh3d instancing; skip 2D atlas software bake */
					has_sprite = 1;
				} else if (nd_seven_obj_rect(&dr[a].obj, &sr_val)) {
					has_sprite = 1;
				} else {
					int sprite = 0;
					if (strstr(dr[a].name, "stone") || strstr(dr[a].name, "Stone") || dr[a].obj.kind == NDW_K_STONE)
						sprite = NDS_STONE_FLAT;
					else if (dr[a].obj.glyph)
						sprite = NDS_STONE_TINY;
					if (sprite > 0 && sprite < NDS_COUNT) {
						sr_val = nd_seven_sprite_rects[sprite];
						has_sprite = 1;
					}
				}
				if (has_sprite) {
					obj_sr = sr_val;
					seven_calc_obj_billboard_dims(&dr[a].obj, &sr_val, &bw, &bh, &bay);
					if (dr[a].obj.kind == NDW_K_DECID || dr[a].obj.kind == NDW_K_TALL || dr[a].obj.kind == NDW_K_FIR) {
						int32_t eq0 = nd_seven_ground_elevation_q12_4(dr[a].wx, dr[a].wy);
						int32_t eqx = nd_seven_ground_elevation_q12_4(dr[a].wx + 8, dr[a].wy);
						int32_t eqy = nd_seven_ground_elevation_q12_4(dr[a].wx, dr[a].wy + 8);
						float dz_dx = (float)(eqx - eq0) * (1.0f / 128.0f);
						float dz_dy = (float)(eqy - eq0) * (1.0f / 128.0f);
						float slope_m = sqrtf(dz_dx * dz_dx + dz_dy * dz_dy);
						uint16_t d_world = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
						int16_t d_wl = nd_field_water_level(d_world);
						seven_has_water_at(d_world, dr[a].wx, dr[a].wy, &d_wl);
						int d_ti = ndw_fdiv(dr[a].wx, NDW_TILE_W) - (st ? (int)st->map_data.pos[0] : 0);
						int d_tj = (st ? (int)st->map_data.pos[1] : 0) - (-ndw_fdiv(dr[a].wy, NDW_TILE_H));
						unsigned d_bio = 10u;
						ndw_tile_t d_mt;
						int16_t d_mpos[4];
						if (nd_seven_tile_at(st, d_ti, d_tj, &d_mt, d_mpos))
							d_bio = d_mt.biome;
						float krumm = 1.0f;
						float grove = nd_seven_eval_grove_ecology(dr[a].wx, dr[a].wy, dr[a].z_f, (float)d_wl, slope_m, d_bio, &krumm);
						float eco_sc = krumm * (0.86f + 0.26f * grove);
						bw  *= eco_sc;
						bh  *= eco_sc;
						bay *= eco_sc;
					}
					bwz_off = bay;
					obj_flip = (dr[a].obj.variant >> 2) & 1;
					if (obj_flip) {
						u0 = (float)(sr_val.x + sr_val.w) / (float)ND_SEVEN_ATLAS_W;
						u1 = (float)sr_val.x / (float)ND_SEVEN_ATLAS_W;
					} else {
						u0 = (float)sr_val.x / (float)ND_SEVEN_ATLAS_W;
						u1 = (float)(sr_val.x + sr_val.w) / (float)ND_SEVEN_ATLAS_W;
					}
					v0 = (float)sr_val.y / (float)ND_SEVEN_RUNTIME_ATLAS_H;
					v1 = (float)(sr_val.y + sr_val.h) / (float)ND_SEVEN_RUNTIME_ATLAS_H;
				}
			}

			if (has_sprite) {
				float alt_fade_b = seven_eval_billboard_alpha((float)dr[a].wx, (float)dr[a].wy, dr[a].z_f, bw, bh);
				uint32_t tint_b = seven_pack_white_alpha(alt_fade_b);
				if (tint_b == 0)
					continue;

				float emit_z = dr[a].z_f;
				uint16_t mesh_id = 0;
				uint8_t style = ND_BB_STYLE_STANDARD;
				uint8_t sway_kind = ND_SCENE_SWAY_NONE;
				uint8_t shadow_rx = 0, shadow_ry = 0;
				bool can_submerge = false;
				bool has_bio = false;
				uint8_t bio_id = 10u;

				if (dr[a].what == D_OBJ) {
					seven_classify_obj_style(&dr[a].obj, &obj_sr, &mesh_id, &style, &sway_kind, &shadow_rx, &shadow_ry);
					if (dr[a].obj.kind == NDW_K_STONE || dr[a].obj.kind == NDW_K_ROCK ||
					    dr[a].obj.kind == NDW_K_BOULDER) {
						int32_t mq0 = nd_seven_ground_elevation_q12_4(dr[a].wx, dr[a].wy);
						int32_t mqx = nd_seven_ground_elevation_q12_4(dr[a].wx + 8, dr[a].wy);
						int32_t mqy = nd_seven_ground_elevation_q12_4(dr[a].wx, dr[a].wy + 8);
						float mdx = (float)(mqx - mq0) * (1.0f / 128.0f);
						float mdy = (float)(mqy - mq0) * (1.0f / 128.0f);
						float mslp = sqrtf(mdx * mdx + mdy * mdy);
						if (mslp > 1.0f) mslp = 1.0f;
						float embed = bh * (0.18f + 0.12f * mslp);
						if (embed > bh * 0.30f) embed = bh * 0.30f;
						emit_z = dr[a].z_f - embed;
					}
					if (style == ND_BB_STYLE_STANDARD || style == ND_BB_STYLE_MINERAL) {
						uint16_t world_id = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
						int16_t true_wl = 0;
						if (seven_has_water_at(world_id, dr[a].wx, dr[a].wy, &true_wl) &&
						    dr[a].z_f < (float)true_wl - 0.05f)
							can_submerge = true;
					}
				} else {
					mesh_id = nd_seven_entity_mesh3d_id(entity_spr);
					if (entity_spr >= NDS_ROCK_TAN_BIG && entity_spr <= NDS_STONE_TINY) {
						style = ND_BB_STYLE_MINERAL;
					} else if (entity_spr >= NDS_DECOR_YEL && entity_spr <= NDS_DECOR_PINK) {
						style = ND_BB_STYLE_GRASS;
						sway_kind = ND_SCENE_SWAY_HERB;
					} else if (entity_spr >= NDS_TREE_OAK && entity_spr <= NDS_BUSH_TEAL) {
						style = ND_BB_STYLE_FLORA;
						sway_kind = (bh <= 30.0f) ? ND_SCENE_SWAY_HERB : ND_SCENE_SWAY_WOODY;
					} else {
						style = ND_BB_STYLE_STANDARD;
					}
					if (style == ND_BB_STYLE_STANDARD || style == ND_BB_STYLE_MINERAL) {
						uint16_t world_id = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
						int16_t true_wl = 0;
						if (seven_has_water_at(world_id, dr[a].wx, dr[a].wy, &true_wl) &&
						    dr[a].z_f < (float)true_wl - 0.05f)
							can_submerge = true;
					}
					shadow_rx = (uint8_t)(bw * 0.34f > 4.0f ? bw * 0.34f : 4.0f);
					shadow_ry = (uint8_t)(shadow_rx * 0.45f > 2.0f ? shadow_rx * 0.45f : 2.0f);
				}

				/* Resolve biome for anchor collars and flora shading before emitting primary */
				bool is_anchor_candidate = (dr[a].what == D_OBJ && eff_cam_dist < 2100.0f &&
				                            (dr[a].obj.kind == NDW_K_DECID || dr[a].obj.kind == NDW_K_TALL ||
				                             dr[a].obj.kind == NDW_K_FIR || dr[a].obj.kind == NDW_K_ROCK ||
				                             dr[a].obj.kind == NDW_K_BOULDER));
				unsigned c_bio = 10u;
				if (is_anchor_candidate) {
					int c_ti = ndw_fdiv(dr[a].wx, NDW_TILE_W) - (st ? (int)st->map_data.pos[0] : 0);
					int c_tj = (st ? (int)st->map_data.pos[1] : 0) - (-ndw_fdiv(dr[a].wy, NDW_TILE_H));
					c_bio = (dr[a].obj.col_mask < 19u) ? (unsigned)dr[a].obj.col_mask : 10u;
					ndw_tile_t c_mt;
					int16_t c_mpos[4];
					if (nd_seven_tile_at(st, c_ti, c_tj, &c_mt, c_mpos))
						c_bio = c_mt.biome;
					if (style == ND_BB_STYLE_FLORA && c_bio <= 18u) {
						has_bio = true;
						bio_id = (uint8_t)c_bio;
					}
				}

				if (mesh_id != ND_MESH3D_NONE && mesh_id < ND_SEVEN_MESH3D_ALLOC_TOTAL) {
					bool is_under_id = (mesh_id >= ND_MESH3D_UNDERSTORY_BASE && mesh_id < ND_MESH3D_TOTAL);
					bool is_tall = (style != ND_BB_STYLE_GRASS) &&
					               (bh >= 90.0f || (is_under_id && bh >= 64.0f)) &&
					               (mesh_id >= ND_MESH3D_PLANT_BASE && mesh_id < ND_MESH3D_TOTAL);
					nd_scene_mesh3d_t m = {
						.wx = (float)dr[a].wx,
						.wy = (float)dr[a].wy,
						.wz = emit_z,
						.width = bw,
						.height = bh,
						.anchor_y = bay,
						.tint_rgba = tint_b,
						.mesh_id = mesh_id,
						.style = style,
						.sway_kind = sway_kind,
						.biome_id = bio_id,
						.flags = (uint8_t)((obj_flip ? ND_SCENE_M3D_FLIP_X : 0u) |
						                   (can_submerge ? ND_SCENE_M3D_CAN_SUBMERGE : 0u) |
						                   (is_tall ? ND_SCENE_M3D_TALL_TREE : 0u) |
						                   (is_under_id ? ND_SCENE_M3D_UNDERSTORY : 0u) |
						                   (has_bio ? ND_SCENE_M3D_HAS_BIOME : 0u) |
						                   ND_SCENE_M3D_CAST_SHADOW),
					};
					(void)nd_seven_scene_add_mesh3d(scene, &m);
				} else {
					nd_scene_sprite_t sp_item = {
						.wx = (float)dr[a].wx,
						.wy = (float)dr[a].wy,
						.wz = emit_z,
						.width = bw,
						.height = bh,
						.anchor_y = bay,
						.water_z_off = bwz_off,
						.u0 = u0, .v0 = v0, .u1 = u1, .v1 = v1,
						.tint_rgba = tint_b,
						.style = style,
						.sway_kind = sway_kind,
						.biome_id = bio_id,
						.flags = (uint8_t)((can_submerge ? ND_SCENE_SPR_CAN_SUBMERGE : 0u) |
						                   (has_bio ? ND_SCENE_SPR_HAS_BIOME : 0u)),
						.shadow_rx = shadow_rx,
						.shadow_ry = shadow_ry,
						.sort_id = sprite_seq++,
					};
					(void)nd_seven_scene_add_sprite(scene, &sp_item);
				}

				/* Deterministic Trunk & Boulder Anchor Collars + 3D Tree Root Buttress Mounds */
				if (is_anchor_candidate && scene->mesh3d_count + 4u < scene->mesh3d_cap) {
					bool is_tree_anchor = (dr[a].obj.kind == NDW_K_DECID ||
					                       dr[a].obj.kind == NDW_K_TALL ||
					                       dr[a].obj.kind == NDW_K_FIR);
					uint32_t ch = meadow_hash32(dr[a].wx, dr[a].wy, 0x434F4C4Cu ^ (uint32_t)dr[a].obj.variant);
					uint16_t c_world = (st && st->map_data.width > 0) ? (uint16_t)st->map_data.pos[3] : 0;
					int64_t clwx = 0, clwy = 0;
					nd_seven_world_pos(st, &clwx, &clwy);
					int barren_bio = (c_bio == 0u || c_bio == 1u || c_bio == 6u || c_bio == 14u || c_bio == 18u);

					if (is_tree_anchor && !barren_bio) {
						if (bh >= 180.0f) {
							float tree_ref = fminf(1.25f, fmaxf(0.42f, bh / 420.0f));
							float bang = ((float)((ch >> 5u) & 255u) / 255.0f) * 6.2831853f;
							float brad = (2.5f + ((float)((ch >> 13u) & 7u) / 7.0f) * 3.5f) * tree_ref;
							int32_t bwx = dr[a].wx + (int32_t)(cosf(bang) * brad);
							int32_t bwy = dr[a].wy + (int32_t)(sinf(bang) * brad);
							float bz_f = nd_seven_ground_elevation_f(bwx, bwy);
							int16_t b_wl = nd_field_water_level(c_world);
							seven_has_water_at(c_world, bwx, bwy, &b_wl);
							uint16_t b_mid = (uint16_t)(ND_MESH3D_GEOBREAK_BASE + (ch & 1u));
							const nd_mesh3d_slice_t *b_sl = nd_seven_mesh3d_slice(b_mid);
							if (bz_f > (float)b_wl + 0.3f && b_sl && b_sl->mesh_h_wu > 0.1f) {
								float b_sc = (0.68f + 0.32f * ((float)((ch >> 17u) & 15u) / 15.0f)) * tree_ref;
								float bbw = b_sl->mesh_w_wu * b_sc;
								float bbh = b_sl->mesh_h_wu * b_sc * 0.85f;
								float ba = seven_eval_billboard_alpha((float)bwx, (float)bwy, bz_f, bbw, bbh);
								uint32_t ba_pack = seven_pack_white_alpha(ba);
								if (ba_pack != 0) {
									int bflip = (int)((ch >> 21u) & 1u);
									nd_scene_mesh3d_t bm = {
										.wx = (float)bwx, .wy = (float)bwy, .wz = bz_f,
										.width = bbw, .height = bbh, .anchor_y = 0.0f,
										.tint_rgba = 0xE8EDE000u | (ba_pack & 0xFFu),
										.mesh_id = b_mid,
										.style = ND_BB_STYLE_STANDARD,
										.sway_kind = ND_SCENE_SWAY_NONE,
										.biome_id = (uint8_t)(c_bio <= 18u ? c_bio : 10u),
										.flags = (uint8_t)((bflip ? ND_SCENE_M3D_FLIP_X : 0u) |
										                   ND_SCENE_M3D_UNDERSTORY |
										                   (c_bio <= 18u ? ND_SCENE_M3D_HAS_BIOME : 0u)),
									};
									(void)nd_seven_scene_add_mesh3d(scene, &bm);
								}
							}
						}

						if ((ch % 100u) < 35u) {
							uint32_t ch_i = ch ^ 0x9E3779B1u;
							float ang = ((float)(ch_i & 255u) / 255.0f) * 6.2831853f;
							float rad = 13.0f + ((float)((ch_i >> 8u) & 15u) / 15.0f) * 8.0f;
							int32_t cwx = dr[a].wx + (int32_t)(cosf(ang) * rad);
							int32_t cwy = dr[a].wy + (int32_t)(sinf(ang) * rad);
							float ldx = (float)(cwx - (int32_t)clwx);
							float ldy = (float)(cwy - (int32_t)clwy);
							if (ldx * ldx + ldy * ldy >= 256.0f) {
								float cz_f = nd_seven_ground_elevation_f(cwx, cwy);
								int16_t c_wl = nd_field_water_level(c_world);
								seven_has_water_at(c_world, cwx, cwy, &c_wl);
								if (cz_f > (float)c_wl + 0.4f) {
									nd_cover_sample_t c_cov = seven_eval_cover_hint(c_world, cwx, cwy, cz_f, (float)c_wl, 0.08f, c_bio);
									uint16_t c_mid;
									if (c_cov.forest_floor > 0.30f) {
										c_mid = ((ch_i >> 16u) & 1u)
											? (uint16_t)(ND_MESH3D_UNDERSTORY_BASE + 2u)
											: (uint16_t)(ND_MESH3D_SHRUB_BASE + 6u + ((ch_i >> 1u) & 1u));
									} else {
										c_mid = nd_seven_shrub_mesh3d_id(c_bio, ch_i >> 12u);
										if (c_mid >= ND_MESH3D_SHRUB_BASE + 8u)
											c_mid = (uint16_t)(ND_MESH3D_SHRUB_BASE + 6u + ((ch_i >> 1u) & 1u));
									}
									const nd_mesh3d_slice_t *c_sl = nd_seven_mesh3d_slice(c_mid);
									if (c_sl) {
										float c_sc = 0.60f + 0.24f * ((float)((ch_i >> 20u) & 15u) / 15.0f);
										float cbw = c_sl->mesh_w_wu * c_sc;
										float cbh = c_sl->mesh_h_wu * c_sc;
										float ca = seven_eval_billboard_alpha((float)cwx, (float)cwy, cz_f, cbw, cbh);
										uint32_t ca_pack = seven_pack_white_alpha(ca);
										if (ca_pack != 0) {
											int cflip = (int)((ch_i >> 24u) & 1u);
											nd_scene_mesh3d_t cm = {
												.wx = (float)cwx, .wy = (float)cwy, .wz = cz_f,
												.width = cbw, .height = cbh, .anchor_y = 0.0f,
												.tint_rgba = 0xF0F4E800u | (ca_pack & 0xFFu),
												.mesh_id = c_mid,
												.style = ND_BB_STYLE_FLORA,
												.sway_kind = ND_SCENE_SWAY_HERB,
												.biome_id = (uint8_t)(c_bio <= 18u ? c_bio : 10u),
												.flags = (uint8_t)((cflip ? ND_SCENE_M3D_FLIP_X : 0u) |
												                   ND_SCENE_M3D_UNDERSTORY |
												                   (cbh >= 64.0f ? ND_SCENE_M3D_TALL_TREE : 0u) |
												                   (c_bio <= 18u ? ND_SCENE_M3D_HAS_BIOME : 0u)),
											};
											(void)nd_seven_scene_add_mesh3d(scene, &cm);
										}
									}
								}
							}
						}
					} else if (!is_tree_anchor && (ch % 100u) < 75u) {
						int n_stones = ((ch >> 3u) & 1u) ? 2 : 1;
						for (int si = 0; si < n_stones; si++) {
							uint32_t ch_i = ch ^ ((uint32_t)(si + 1) * 0x9E3779B1u);
							float ang = ((float)(ch_i & 255u) / 255.0f) * 6.2831853f;
							float rad = 9.0f + ((float)((ch_i >> 8u) & 15u) / 15.0f) * 9.0f;
							int32_t cwx = dr[a].wx + (int32_t)(cosf(ang) * rad);
							int32_t cwy = dr[a].wy + (int32_t)(sinf(ang) * rad);
							float ldx = (float)(cwx - (int32_t)clwx);
							float ldy = (float)(cwy - (int32_t)clwy);
							if (ldx * ldx + ldy * ldy < 144.0f)
								continue;
							float cz_f = nd_seven_ground_elevation_f(cwx, cwy);
							int16_t c_wl = nd_field_water_level(c_world);
							seven_has_water_at(c_world, cwx, cwy, &c_wl);
							if (cz_f <= (float)c_wl - 1.5f)
								continue;

							ndw_obj_t comp_obj;
							memset(&comp_obj, 0, sizeof(comp_obj));
							comp_obj.kind = NDW_K_STONE;
							comp_obj.col_mask = (uint8_t)(c_bio < 19u ? c_bio : 10u);
							comp_obj.variant = (uint8_t)((ch_i >> 12u) & 31u);
							uint16_t c_mid = nd_seven_stone_mesh3d_id(&comp_obj);
							const nd_mesh3d_slice_t *c_sl = nd_seven_mesh3d_slice(c_mid);
							if (!c_sl || c_sl->mesh_h_wu <= 0.1f)
								continue;
							float c_sc = 0.50f + 0.40f * ((float)((ch_i >> 20u) & 15u) / 15.0f);
							float cbw = c_sl->mesh_w_wu * c_sc;
							float cbh = c_sl->mesh_h_wu * c_sc;
							float ca = seven_eval_billboard_alpha((float)cwx, (float)cwy, cz_f, cbw, cbh);
							uint32_t ca_pack = seven_pack_white_alpha(ca);
							if (ca_pack == 0)
								continue;
							int cflip = (int)((ch_i >> 24u) & 1u);
							nd_scene_mesh3d_t cm = {
								.wx = (float)cwx, .wy = (float)cwy, .wz = cz_f - cbh * 0.24f,
								.width = cbw, .height = cbh, .anchor_y = 0.0f,
								.tint_rgba = 0xF2F0EC00u | (ca_pack & 0xFFu),
								.mesh_id = c_mid,
								.style = ND_BB_STYLE_MINERAL,
								.sway_kind = ND_SCENE_SWAY_NONE,
								.biome_id = (uint8_t)(c_bio <= 18u ? c_bio : 10u),
								.flags = (uint8_t)((cflip ? ND_SCENE_M3D_FLIP_X : 0u) |
								                   (cz_f < (float)c_wl - 0.05f ? ND_SCENE_M3D_CAN_SUBMERGE : 0u) |
								                   (c_bio <= 18u ? ND_SCENE_M3D_HAS_BIOME : 0u)),
							};
							(void)nd_seven_scene_add_mesh3d(scene, &cm);
						}
					}
				}
			}
		}
	}

	float mob_dt = 0.0f;
	if (!nd_seven_is_anim_time_frozen()) {
		mob_dt = 1.0f / 60.0f;
		if (s_prev_mob_time > 0.0f && s_frame_anim_time > s_prev_mob_time) {
			mob_dt = s_frame_anim_time - s_prev_mob_time;
			if (mob_dt < 0.001f) mob_dt = 0.001f;
			if (mob_dt > 0.1f) mob_dt = 0.1f;
		}
	}
	s_prev_mob_time = s_frame_anim_time;
	scene->mob_dt = mob_dt;
}

