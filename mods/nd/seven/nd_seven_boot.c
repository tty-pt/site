#include "nd_seven_boot.h"
#include <string.h>

static uint8_t boot_compute_raw_pct(const nd_seven_boot_state_t *st)
{
	if (!st)
		return 0u;
	if (st->curtain_lifted)
		return 100u;

	uint32_t pct = 0u;
	if (st->shaders_total > 0u) {
		uint32_t sr = (st->shaders_ready > st->shaders_total)
			? st->shaders_total : st->shaders_ready;
		pct += (45u * sr) / (uint32_t)st->shaders_total;
	} else if ((st->ready_mask & ND_BOOT_SHADERS_ESSENTIAL) != 0u) {
		pct += 45u;
	}

	if (st->assets_total > 0u) {
		uint32_t ar = (st->assets_ready > st->assets_total)
			? st->assets_total : st->assets_ready;
		pct += (45u * ar) / (uint32_t)st->assets_total;
	} else {
		uint32_t asset_bits = st->required_mask &
			(ND_BOOT_NOISE_LUTS | ND_BOOT_FOLIAGE_ATLAS |
			 ND_BOOT_MESH3D_LOD01 | ND_BOOT_IMPOSTOR_ATLAS);
		if (asset_bits != 0u && (st->ready_mask & asset_bits) == asset_bits)
			pct += 45u;
	}

	if ((st->ready_mask & ND_BOOT_TERRAIN_INIT) != 0u)
		pct += 5u;
	if ((st->ready_mask & ND_BOOT_FLORA_INIT) != 0u)
		pct += 4u;

	if (pct > 99u)
		pct = 99u;
	return (uint8_t)pct;
}

static void boot_update_pct(nd_seven_boot_state_t *st)
{
	if (!st)
		return;
	uint8_t p = boot_compute_raw_pct(st);
	if (p > st->max_pct)
		st->max_pct = p;
}

void nd_boot_init(nd_seven_boot_state_t *st, uint32_t required_mask)
{
	if (!st)
		return;
	memset(st, 0, sizeof(*st));
	st->required_mask = required_mask;
}

void nd_boot_set_counts(nd_seven_boot_state_t *st,
                        uint16_t shaders_ready, uint16_t shaders_total,
                        uint16_t assets_ready, uint16_t assets_total)
{
	if (!st)
		return;
	if (shaders_total > 0u && shaders_ready > shaders_total)
		shaders_ready = shaders_total;
	if (assets_total > 0u && assets_ready > assets_total)
		assets_ready = assets_total;
	st->shaders_ready = shaders_ready;
	st->shaders_total = shaders_total;
	st->assets_ready  = assets_ready;
	st->assets_total  = assets_total;
	boot_update_pct(st);
}

void nd_boot_mark_ready(nd_seven_boot_state_t *st, uint32_t flags)
{
	if (!st)
		return;
	st->ready_mask |= flags;
	boot_update_pct(st);
}

bool nd_boot_tick(nd_seven_boot_state_t *st)
{
	if (!st)
		return false;
	if (!st->curtain_lifted) {
		if ((st->ready_mask & st->required_mask) == st->required_mask) {
			st->curtain_lifted = 1u;
			st->boot_frame_idx = 1u;
			st->max_pct        = 100u;
		} else {
			boot_update_pct(st);
		}
	} else {
		if (st->boot_frame_idx < UINT32_MAX)
			st->boot_frame_idx++;
	}
	return st->curtain_lifted != 0u;
}

bool nd_boot_pre_scene_ready(const nd_seven_boot_state_t *st)
{
	if (!st)
		return false;
	uint32_t req = st->required_mask & ND_BOOT_PRE_SCENE_MASK;
	return (st->ready_mask & req) == req;
}

bool nd_boot_is_curtain_lifted(const nd_seven_boot_state_t *st)
{
	return st != NULL && st->curtain_lifted != 0u;
}

bool nd_boot_should_bypass_fade(const nd_seven_boot_state_t *st)
{
	if (!st)
		return false;
	return (!st->curtain_lifted) || (st->boot_frame_idx <= 1u);
}

uint8_t nd_boot_progress_pct(const nd_seven_boot_state_t *st)
{
	if (!st)
		return 0u;
	if (st->curtain_lifted)
		return 100u;
	uint8_t raw = boot_compute_raw_pct(st);
	return (raw > st->max_pct) ? raw : st->max_pct;
}
