/*
 * nd_seven_customizer.c — Player Form Creature DNA Presets & Live Character Customizer.
 */

#include "nd_seven_internal.h"

void
seven_build_player_form_dna(int form, uint32_t seed,
                            creature_dna_t *dna, creature_state_t *st_out)
{
	memset(st_out, 0, sizeof(*st_out));
	st_out->age = 0.55f;
	st_out->weight = 0.60f;
	st_out->seed = seed;

	switch (form) {
	case 1: /* Wanderer: balanced warm human, hazel eyes, traveler backpack */
		*dna = creature_dna_human_default(0u);
		dna->arch.biped.weapon_r = 0u;
		dna->arch.biped.weapon_l = 3u;
		dna->arch.biped.face = creature_face_default();
		dna->arch.biped.face.eye_color = 0x5A3A20FFu;
		dna->seed = seed;
		return;
	case 2: /* Knight: strong square jaw, steel-blue eyes, cuirass, helm, crimson cape, sword & shield */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.80f;
		dna->shoulder_width = 0.68f;
		dna->chest_depth = 0.58f;
		dna->joint_thickness = 0.56f;
		dna->arch.biped.torso_v_taper = 0.82f;
		dna->arch.biped.hair_style = 0u;
		dna->arch.biped.garment_top = 2u;
		dna->arch.biped.garment_bottom = 0u;
		dna->arch.biped.headgear = 2u;
		dna->arch.biped.cloak_len = 1u;
		dna->arch.biped.weapon_r = 1u;
		dna->arch.biped.weapon_l = 1u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.82f, .chin_proj = 0.72f, .cheekbone = 0.58f,
			.brow_depth = 0.68f, .nose_length = 0.58f, .nose_width = 0.52f,
			.nose_bridge = 0.62f, .eye_size = 0.48f, .eye_tilt = 0.48f,
			.lip_fullness = 0.46f, .ear_point = 0.0f,
			.eye_color = 0x3A6898FFu, .brow_style = 1u
		};
		dna->palette[0] = 0xE2B492FFu;
		dna->palette[1] = 0x3D2A1EFFu;
		dna->palette[2] = 0x9AA6B4FFu;
		dna->palette[3] = 0x8E2924FFu;
		dna->seed = seed;
		return;
	case 3: /* Archmage: elder sage, aquiline roman nose, full silver beard, indigo robe, hood & crystal staff */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.74f;
		dna->shoulder_width = 0.48f;
		dna->arch.biped.torso_v_taper = 0.45f;
		dna->arch.biped.hair_style = 1u;
		dna->arch.biped.beard_style = 2u;
		dna->arch.biped.garment_top = 0u;
		dna->arch.biped.garment_bottom = 1u;
		dna->arch.biped.headgear = 1u;
		dna->arch.biped.cloak_len = 2u;
		dna->arch.biped.weapon_r = 2u;
		dna->arch.biped.weapon_l = 0u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.36f, .chin_proj = 0.58f, .cheekbone = 0.66f,
			.brow_depth = 0.72f, .nose_length = 0.72f, .nose_width = 0.40f,
			.nose_bridge = 0.82f, .eye_size = 0.46f, .eye_tilt = 0.46f,
			.lip_fullness = 0.38f, .ear_point = 0.0f,
			.eye_color = 0x7882C4FFu, .brow_style = 1u
		};
		dna->palette[0] = 0xE6C2A6FFu;
		dna->palette[1] = 0xD8DCE4FFu;
		dna->palette[2] = 0x3A3F7AFFu;
		dna->palette[3] = 0x242A54FFu;
		dna->seed = seed;
		st_out->age = 0.86f;
		return;
	case 4: /* Elf Ranger: pointed ears, high cheekbones, emerald almond eyes, long golden hair, bow & quiver */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.82f;
		dna->shoulder_width = 0.44f;
		dna->hip_width = 0.42f;
		dna->joint_thickness = 0.38f;
		dna->arch.biped.torso_v_taper = 0.48f;
		dna->arch.biped.hair_length = 0.88f;
		dna->arch.biped.hair_style = 2u;
		dna->arch.biped.garment_top = 1u;
		dna->arch.biped.garment_bottom = 0u;
		dna->arch.biped.headgear = 0u;
		dna->arch.biped.cloak_len = 1u;
		dna->arch.biped.weapon_r = 3u;
		dna->arch.biped.weapon_l = 2u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.22f, .chin_proj = 0.56f, .cheekbone = 0.88f,
			.brow_depth = 0.38f, .nose_length = 0.54f, .nose_width = 0.28f,
			.nose_bridge = 0.52f, .eye_size = 0.74f, .eye_tilt = 0.86f,
			.lip_fullness = 0.62f, .ear_point = 1.00f,
			.eye_color = 0x22A858FFu, .brow_style = 2u
		};
		dna->palette[0] = 0xF2CEB2FFu;
		dna->palette[1] = 0xDFB858FFu;
		dna->palette[2] = 0x3A5E3CFFu;
		dna->palette[3] = 0x2B442EFFu;
		dna->seed = seed;
		st_out->age = 0.50f;
		return;
	case 5: /* Dwarf: heavy jaw, broad nose, bushy brows, bronze helm, cuirass, copper beard, axe & shield */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.34f;
		dna->torso_length = 0.56f;
		dna->shoulder_width = 0.78f;
		dna->hip_width = 0.68f;
		dna->chest_depth = 0.68f;
		dna->head_scale = 0.58f;
		dna->joint_thickness = 0.70f;
		dna->arch.biped.torso_v_taper = 0.72f;
		dna->arch.biped.leg_length = 0.36f;
		dna->arch.biped.hair_style = 1u;
		dna->arch.biped.beard_style = 2u;
		dna->arch.biped.garment_top = 2u;
		dna->arch.biped.garment_bottom = 0u;
		dna->arch.biped.headgear = 2u;
		dna->arch.biped.cloak_len = 0u;
		dna->arch.biped.weapon_r = 4u;
		dna->arch.biped.weapon_l = 1u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.92f, .chin_proj = 0.54f, .cheekbone = 0.48f,
			.brow_depth = 0.86f, .nose_length = 0.54f, .nose_width = 0.88f,
			.nose_bridge = 0.72f, .eye_size = 0.45f, .eye_tilt = 0.45f,
			.lip_fullness = 0.52f, .ear_point = 0.0f,
			.eye_color = 0x8A5220FFu, .brow_style = 1u
		};
		dna->palette[0] = 0xE2AE8AFFu;
		dna->palette[1] = 0xA8421EFFu;
		dna->palette[2] = 0x7A7E86FFu;
		dna->palette[3] = 0x8E6B3EFFu;
		dna->seed = seed;
		st_out->age = 0.62f;
		st_out->weight = 0.78f;
		return;
	case 6: /* Half-Orc: massive jaw, heavy furrowed brow, tapered ears, amber eyes, battleaxe */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.96f;
		dna->shoulder_width = 0.82f;
		dna->chest_depth = 0.66f;
		dna->joint_thickness = 0.74f;
		dna->arch.biped.torso_v_taper = 0.90f;
		dna->arch.biped.hair_style = 0u;
		dna->arch.biped.beard_style = 1u;
		dna->arch.biped.garment_top = 1u;
		dna->arch.biped.garment_bottom = 0u;
		dna->arch.biped.headgear = 0u;
		dna->arch.biped.cloak_len = 0u;
		dna->arch.biped.weapon_r = 4u;
		dna->arch.biped.weapon_l = 0u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.96f, .chin_proj = 0.82f, .cheekbone = 0.74f,
			.brow_depth = 0.96f, .nose_length = 0.40f, .nose_width = 0.86f,
			.nose_bridge = 0.38f, .eye_size = 0.44f, .eye_tilt = 0.62f,
			.lip_fullness = 0.58f, .ear_point = 0.62f,
			.eye_color = 0xD47A18FFu, .brow_style = 3u
		};
		dna->palette[0] = 0x728A56FFu;
		dna->palette[1] = 0x1E1B18FFu;
		dna->palette[2] = 0x6A4228FFu;
		dna->palette[3] = 0x3A322CFFu;
		dna->seed = seed;
		st_out->age = 0.58f;
		st_out->weight = 0.82f;
		return;
	case 7: /* Halfling: cheerful soft round face, button nose, bright eyes, hooded russet tunic, lantern & pack */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.16f;
		dna->head_scale = 0.60f;
		dna->shoulder_width = 0.46f;
		dna->arch.biped.leg_length = 0.42f;
		dna->arch.biped.hair_style = 1u;
		dna->arch.biped.garment_top = 0u;
		dna->arch.biped.garment_bottom = 0u;
		dna->arch.biped.headgear = 1u;
		dna->arch.biped.cloak_len = 1u;
		dna->arch.biped.weapon_r = 5u;
		dna->arch.biped.weapon_l = 3u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.40f, .chin_proj = 0.36f, .cheekbone = 0.62f,
			.brow_depth = 0.24f, .nose_length = 0.32f, .nose_width = 0.48f,
			.nose_bridge = 0.22f, .eye_size = 0.80f, .eye_tilt = 0.56f,
			.lip_fullness = 0.64f, .ear_point = 0.25f,
			.eye_color = 0x6E3E1EFFu, .brow_style = 2u
		};
		dna->palette[0] = 0xE8BC9AFFu;
		dna->palette[1] = 0x6A4326FFu;
		dna->palette[2] = 0x8F4C2EFFu;
		dna->palette[3] = 0x3D5236FFu;
		dna->seed = seed;
		st_out->age = 0.42f;
		return;
	case 8: /* Sovereign: noble aquiline features, sapphire eyes, crown, crimson & gold robe, royal scepter */
		*dna = creature_dna_human_default(0u);
		dna->base_scale = 1.72f;
		dna->shoulder_width = 0.50f;
		dna->arch.biped.hair_style = 3u;
		dna->arch.biped.hair_length = 0.65f;
		dna->arch.biped.garment_top = 0u;
		dna->arch.biped.garment_bottom = 1u;
		dna->arch.biped.headgear = 0u;
		dna->arch.biped.cloak_len = 2u;
		dna->arch.biped.weapon_r = 2u;
		dna->arch.biped.weapon_l = 0u;
		dna->arch.biped.face = (creature_face_genes_t){
			.jaw_width = 0.52f, .chin_proj = 0.62f, .cheekbone = 0.78f,
			.brow_depth = 0.50f, .nose_length = 0.62f, .nose_width = 0.38f,
			.nose_bridge = 0.68f, .eye_size = 0.60f, .eye_tilt = 0.60f,
			.lip_fullness = 0.68f, .ear_point = 0.0f,
			.eye_color = 0x2856A8FFu, .brow_style = 2u
		};
		dna->palette[0] = 0xBC845CFFu;
		dna->palette[1] = 0x241A16FFu;
		dna->palette[2] = 0x9B2834FFu;
		dna->palette[3] = 0xC49B3CFFu;
		dna->seed = seed;
		st_out->age = 0.56f;
		return;
	case 9: /* Horse */
		*dna = creature_dna_for_species(CREATURE_SPECIES_HORSE, seed);
		st_out->age = 0.65f;
		return;
	case 10: /* Owl */
		*dna = creature_dna_for_species(CREATURE_SPECIES_OWL, seed);
		st_out->age = 0.65f;
		return;
	case 11: /* Parrot */
		*dna = creature_dna_for_species(CREATURE_SPECIES_PARROT, seed);
		st_out->age = 0.55f;
		return;
	case 12: /* Timber Wolf */
		*dna = creature_dna_for_species(CREATURE_SPECIES_WOLF, seed);
		st_out->age = 0.60f;
		return;
	case 13: /* Grizzly Bear */
		*dna = creature_dna_for_species(CREATURE_SPECIES_BEAR, seed);
		st_out->age = 0.65f;
		return;
	default:
		*dna = creature_dna_lamb_default(42u);
		st_out->age = 0.15f;
		st_out->weight = 0.65f;
		st_out->seed = 42u;
		return;
	}
}

/* --- Live local-player Character Customizer state --- */

creature_dna_t   s_custom_dna;
creature_state_t s_custom_state;
int              s_custom_active = 0;
int              s_custom_preset_form = -1;
static uint32_t         s_custom_rand_seq = 1u;

int nd_seven_customizer_is_active(void)
{
	return (s_custom_active && s_custom_preset_form == nd_seven_player_form()) ? 1 : 0;
}

void nd_seven_customizer_ensure_init(void)
{
	int cur = nd_seven_player_form();
	if (!s_custom_active || s_custom_preset_form != cur) {
		seven_build_player_form_dna(cur, 42u, &s_custom_dna, &s_custom_state);
		if (nd_seven_player_age_overridden())
			s_custom_state.age = nd_seven_player_age();
		s_custom_preset_form = cur;
	}
}

const creature_dna_t *nd_seven_customizer_dna(void)
{
	nd_seven_customizer_ensure_init();
	return &s_custom_dna;
}

const creature_state_t *nd_seven_customizer_state(void)
{
	nd_seven_customizer_ensure_init();
	return &s_custom_state;
}

creature_dna_t *nd_seven_customizer_dna_mut(void)
{
	nd_seven_customizer_ensure_init();
	s_custom_active = 1;
	return &s_custom_dna;
}

creature_state_t *nd_seven_customizer_state_mut(void)
{
	nd_seven_customizer_ensure_init();
	s_custom_active = 1;
	return &s_custom_state;
}

void nd_seven_customizer_select_preset(int form)
{
	nd_seven_set_player_form(form);
	int wrapped = nd_seven_player_form();
	seven_build_player_form_dna(wrapped, 42u, &s_custom_dna, &s_custom_state);
	nd_seven_set_player_age(-1.0f);
	s_custom_preset_form = wrapped;
	s_custom_active = 1;
}

void nd_seven_customizer_reset_preset(void)
{
	int cur = nd_seven_player_form();
	seven_build_player_form_dna(cur, 42u, &s_custom_dna, &s_custom_state);
	nd_seven_set_player_age(-1.0f);
	s_custom_preset_form = cur;
	s_custom_active = 1;
}

void nd_seven_customizer_randomize_face(void)
{
	nd_seven_customizer_ensure_init();
	if (s_custom_dna.archetype != CREATURE_ARCH_BIPED)
		nd_seven_customizer_select_preset(1);
	s_custom_rand_seq++;
	uint32_t seed = ndw_mix(s_custom_dna.seed ^ (s_custom_rand_seq * 0x9E3779B1u));
	s_custom_dna.arch.biped.face = creature_face_from_seed(seed);
	s_custom_active = 1;
}

void nd_seven_customizer_mark_dirty(void)
{
	s_custom_preset_form = nd_seven_player_form();
	s_custom_active = 1;
}
