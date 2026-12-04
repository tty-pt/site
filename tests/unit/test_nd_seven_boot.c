#include <assert.h>
#include <stdio.h>
#include "nd_seven_boot.h"

static void test_curtain_requires_all_bits(void)
{
	nd_seven_boot_state_t st;
	nd_boot_init(&st, ND_BOOT_REQUIRED_PHASE1);

	assert(!nd_boot_is_curtain_lifted(&st));
	assert(!nd_boot_pre_scene_ready(&st));
	assert(nd_boot_should_bypass_fade(&st));
	assert(nd_boot_progress_pct(&st) == 0u);
	assert(!nd_boot_tick(&st));
	assert(!nd_boot_is_curtain_lifted(&st));

	/* Setting every required bit EXCEPT one must keep curtain down */
	const uint32_t req_bits[] = {
		ND_BOOT_SHADERS_ESSENTIAL,
		ND_BOOT_NOISE_LUTS,
		ND_BOOT_FOLIAGE_ATLAS,
		ND_BOOT_MESH3D_LOD01,
		ND_BOOT_TERRAIN_INIT,
		ND_BOOT_FLORA_INIT,
	};
	for (size_t omit = 0; omit < sizeof(req_bits) / sizeof(req_bits[0]); omit++) {
		nd_boot_init(&st, ND_BOOT_REQUIRED_PHASE1);
		uint32_t mask = ND_BOOT_REQUIRED_PHASE1 & ~req_bits[omit];
		nd_boot_mark_ready(&st, mask);
		assert(!nd_boot_tick(&st));
		assert(!nd_boot_is_curtain_lifted(&st));
		assert(nd_boot_progress_pct(&st) < 100u);
		assert(nd_boot_should_bypass_fade(&st));
	}

	/* Setting all required Phase 1 bits (without optional Phase 3 impostor) lifts curtain */
	nd_boot_init(&st, ND_BOOT_REQUIRED_PHASE1);
	nd_boot_mark_ready(&st, ND_BOOT_SHADERS_ESSENTIAL | ND_BOOT_NOISE_LUTS |
	                        ND_BOOT_FOLIAGE_ATLAS | ND_BOOT_MESH3D_LOD01);
	assert(nd_boot_pre_scene_ready(&st));
	assert(!nd_boot_tick(&st));
	assert(!nd_boot_is_curtain_lifted(&st));

	nd_boot_mark_ready(&st, ND_BOOT_TERRAIN_INIT | ND_BOOT_FLORA_INIT);
	assert(nd_boot_tick(&st));
	assert(nd_boot_is_curtain_lifted(&st));
	assert(st.boot_frame_idx == 1u);
	assert(nd_boot_progress_pct(&st) == 100u);

	/* Fade bypass is true on reveal Frame 1, then false on live Frame 2+ */
	assert(nd_boot_should_bypass_fade(&st));
	assert(nd_boot_tick(&st));
	assert(nd_boot_is_curtain_lifted(&st));
	assert(st.boot_frame_idx == 2u);
	assert(!nd_boot_should_bypass_fade(&st));
	assert(nd_boot_progress_pct(&st) == 100u);

	/* Curtain lift is monotonic: clearing ready_mask externally cannot drop curtain */
	st.ready_mask = 0u;
	assert(nd_boot_tick(&st));
	assert(nd_boot_is_curtain_lifted(&st));
	assert(nd_boot_progress_pct(&st) == 100u);
}

static void test_progress_monotonic_and_bounded(void)
{
	nd_seven_boot_state_t st;
	nd_boot_init(&st, ND_BOOT_REQUIRED_PHASE1);

	uint8_t prev = nd_boot_progress_pct(&st);
	assert(prev == 0u);

	for (uint16_t s = 0u; s <= 10u; s++) {
		for (uint16_t a = 0u; a <= 14u; a++) {
			nd_boot_set_counts(&st, s, 10u, a, 14u);
			uint8_t cur = nd_boot_progress_pct(&st);
			assert(cur >= prev);
			assert(cur <= 99u);
			prev = cur;
		}
	}

	/* Even if counts jitter downward transiently, progress never regresses */
	nd_boot_set_counts(&st, 2u, 10u, 1u, 14u);
	assert(nd_boot_progress_pct(&st) == prev);

	nd_boot_mark_ready(&st, ND_BOOT_TERRAIN_INIT);
	uint8_t after_terr = nd_boot_progress_pct(&st);
	assert(after_terr >= prev && after_terr <= 99u);

	nd_boot_mark_ready(&st, ND_BOOT_REQUIRED_PHASE1);
	assert(nd_boot_tick(&st));
	assert(nd_boot_progress_pct(&st) == 100u);
}

static void test_phase3_impostor_requirement(void)
{
	nd_seven_boot_state_t st;
	nd_boot_init(&st, ND_BOOT_ALL_REQUIRED);

	nd_boot_mark_ready(&st, ND_BOOT_REQUIRED_PHASE1);
	assert(!nd_boot_pre_scene_ready(&st));
	assert(!nd_boot_tick(&st));
	assert(!nd_boot_is_curtain_lifted(&st));

	nd_boot_mark_ready(&st, ND_BOOT_IMPOSTOR_ATLAS);
	assert(nd_boot_pre_scene_ready(&st));
	assert(nd_boot_tick(&st));
	assert(nd_boot_is_curtain_lifted(&st));
}

static void test_flora_cache_poisoning_guard(void)
{
	/* B3 invariant: never populate/commit flora block caches while mesh3d is unready */
	assert(!nd_boot_flora_cache_can_fill(false));
	assert(nd_boot_flora_cache_can_fill(true));
}

static void test_null_safety(void)
{
	nd_boot_init(NULL, ND_BOOT_REQUIRED_PHASE1);
	nd_boot_set_counts(NULL, 1u, 10u, 1u, 14u);
	nd_boot_mark_ready(NULL, ND_BOOT_SHADERS_ESSENTIAL);
	assert(!nd_boot_tick(NULL));
	assert(!nd_boot_pre_scene_ready(NULL));
	assert(!nd_boot_is_curtain_lifted(NULL));
	assert(!nd_boot_should_bypass_fade(NULL));
	assert(nd_boot_progress_pct(NULL) == 0u);
}

int main(void)
{
	test_curtain_requires_all_bits();
	test_progress_monotonic_and_bounded();
	test_phase3_impostor_requirement();
	test_flora_cache_poisoning_guard();
	test_null_safety();
	printf("PASS: test_nd_seven_boot (all boot state machine & B3 guard invariants verified)\n");
	return 0;
}
