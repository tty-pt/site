# ALL OF IT — NeverDark Seven Architectural Consolidation & Realism Roadmap

> **Status:** `COMPLETED` — **Phases 1–6 all landed** (`2b74a32`, `dd857ed`, `fd26ea6`, `544847e`, `e5bfc9d`, `tests/e2e/nd-seven-regression.mjs`; baseline commits: site `83e118c`, `external/nd-plant` `2d78286`)  
> **Updated:** `2026-12-06` · **Scope:** `mods/nd/seven/`, `mods/nd/ux/`, `external/nd-plant/`, `htdocs/nd/art/plant/` · **Owner of:** Historical Seven architectural consolidation & realism execution record (retained intact pending user manual validation)  
> **Governing Discipline**: Torvalds Doctrine + `AGENTS.md` Rule 9 (Data Layout First, Single Source of Truth, Surgical Scope, Abstraction-First TDD, Proof Over Confidence).  
> **Cleanup / Deletion Rule**: **DELETE `ALL_OF_IT.md` once all phases (Phases 1–6) are complete AND after the user has completed manual testing and validation.** Do not delete before user sign-off; do not leave it in the repository afterward.

---

## 0. Executive Summary — Why We Are Doing All of It

NeverDark Seven currently spans **52,592 lines of C/headers** across `mods/nd/seven/` and `external/nd-plant/include/nd/`. Over iterative feature sprints, five separate vegetation systems, four spatial caches, three rendering paths, two competing asset readiness loops, and a 2D-sprite transport struct repurposed to carry 3D instanced trees have accreted into an entangled architecture.

The visible symptoms in live WebGL2 captures are **direct consequences of that structural split**, not isolated shader bugs:

1. **Boot & streaming pop-in** (*"trees are not there, and then they start appearing; we need to look, and things are there"*):
   - Rendering unblocks when only 2 of 25 shaders (`sky` + `dry_near`) are compiled; the remaining 23 shaders drip-feed at **1 shader/frame** (`far_tree_pipe` is stage 17).
   - Async assets upload at **1 batch/frame** after skipping frame 0, with horizon rings, noise LUTs, and atlases queued ahead of 8 `mesh3d` batches (**17+ frames** before plant meshes exist).
   - A **flora cache-poisoning bug** commits permanently empty blocks into `s_flora_blk_arena` during those early frames when `nd_seven_mesh3d_slice()` returns empty.
   - Four separate throttled caches (`s_block_bb_cache`, `s_flora_blk_arena`, `grass_cache`, `far_tree_cache`) each stream asynchronously and apply `0.28s–0.45s` arrival fades on top.
2. **Competing sources of truth**:
   - **5 independent vegetation placement systems** (near rooms, mid 8×8 scenery cache, 5 flora passes, GPU grass inside the GL backend, and far forest inside the GL backend) + **2 legacy dead systems** (2D pixel-art crossed-card trees and an uncalled dynamic LRU plant cache).
   - Trees at distance `D` and `D + ε` are literally **different trees** placed by different hash grids, different species pickers, different height formulas, and different shaders.
   - `ndw_tile_objects` is called from **11+ separate sites** with duplicated `s_spots[16][2]` lookup tables (`nd_seven.c` and `nd_seven_objects.c`).
   - `nd_field_sample` / `nd_cover_eval` are called from `nd_seven.c`, `nd_seven_gl.c`, `nd_seven_ground.c`, `nd_seven_jobs.c`, `nd_seven_compute.h`, and GLSL — violating the boundary between world generation and the GPU renderer.
3. **Unrealistic distant LODs & visual artifacts**:
   - `external/nd-plant/include/nd/plant_build_lod2.h` (1,091 L) builds synthetic 5-sided mushroom/umbrella domes on 3-sided sticks for LOD 4/5 — visibly artificial in oblique captures.
   - `far_tree_pipe` (`s_parts_fs_far_tree`) drops leaf textures and mixes `28%–78%` toward flat teal `vegPal.canopy`, creating a harsh color wall against warm textured `mesh3d_pipe`.
   - Foreground `camNearAlpha` + `sightAlpha` screen-door Bayer dithering (`nd_seven_gl_shaders_entities.c:970-999`) produces coarse checkerboards across near trunks and foliage, compounded by stacked mid-range crossfade bands across 6 redundant mesh tiers (551 templates / 722k verts).
4. **Broken separation of concerns & HUD asset drift**:
   - `lam_billboard_gpu_t` (a 2D sprite struct) transports 3D trees, rocks, shrubs, particles, lights, and 2D sprites; `nd_seven_gl_queue_billboards()` reverse-engineers what each item is from `mesh_id` ranges, height, and bit-packed `pad0`.
   - `htdocs/nd/art/plant/` is out of sync with `ND_PLANT_MAX` (**31** active species): **10 active species are completely missing** (including `ceiba_pentandra`, causing the broken `C` fallback icon in the HUD right panel), while **36 directories are stale duplicates/orphans** (`abies alba` vs `abies_alba`, legacy Portuguese names).

### Non-Negotiable End-State Invariants

When **ALL OF IT** is complete, every one of these invariants holds and is enforced by automated unit or WebGL2 harness tests:

1. **Frame-1 Complete Reveal**: The stage stays behind its loading curtain until ALL essential shaders, noise LUTs, foliage atlases, LOD 0–2 meshes, GPU octahedral impostor atlas, initial terrain chunks, and initial visible flora/grass instances are built and uploaded. **Frame 1 shows the complete world: terrain + canopy + understory + grass + horizon + sky + water.**
2. **Zero GL World-Generation**: `nd_seven_gl*.c` NEVER calls `nd_field_sample()`, `nd_cover_eval()`, `ndw_tile_objects()`, or species-picking logic. The GPU renderer consumes typed, immutable scene packets and draws them.
3. **Single Source of Truth for Flora**: One pure-C placement engine (`nd_flora_world`) computes every tree, shrub, understory plant, and meadow/litter swatch deterministically from `(world_id, chunk_xy, stratum)` with a **strict subset hierarchy (`Far ⊂ Mid ⊂ Near`)** and a single server-room override layer. One species table, one placement hash, one height/scale formula.
4. **Photorealistic 3-Tier Plant Pipeline**:
   - **LOD 0** (0–450 wu): Hero 3D mesh (full silhouette, twigs, leaf cards).
   - **LOD 1** (450–1,400 wu): Simplified 3D mesh (~20–30% tris, identical foliage atlas & PBR shader).
   - **LOD 2** (1,400–25,000+ wu): **GPU-baked Octahedral Impostor** rendered from the exact LOD 0 3D tree at startup (~3 ms total for all 31 species), storing Albedo+Alpha + World Normal+AO, lit and fogged by the **exact same lighting/atmosphere shader** as LOD 0/1. Zero synthetic mushroom domes, zero `far_tree_pipe` color seam.
5. **Typed Scene Contract**: 3D instanced meshes, octahedral impostors, GPU grass chunks, 2D sprites, particles, and point lights travel in distinct typed arrays inside `nd_seven_scene_t` — never multiplexed through `lam_billboard_gpu_t`.
6. **100% HUD ↔ 3D Species Parity**: All 31 species in `s_nd_plant_specs` resolve to valid, deterministic thumbnails generated from the same canonical species pipeline (zero HTTP 404s, zero orphan directories).
7. **Abstraction-First TDD (`AGENTS.md` Rule 9)**: Every new pure-C module (`nd_seven_boot`, `nd_flora_world`, `nd_seven_impostor_math`, `nd_seven_scene`) ships with standalone native unit tests passing cleanly **before** being wired into `nd_seven.c` or `nd_seven_gl.c`.
8. **Firefox `shaderWorker` Safety**: Parallel shader boot NEVER calls `glGetProgramParameter(prog, GL_LINK_STATUS)` synchronously after `glLinkProgram`; it always polls `GL_COMPLETION_STATUS_KHR` non-blockingly first.

---

## 1. Complete Audit of Current Technical Debt

### 1.1 Monolith & Line-Count Breakdown (Verified: 52,592 Lines)

| File | Lines | Current Mixed Responsibilities |
|---|---:|---|
| `mods/nd/seven/nd_seven.c` | 5,884 | Frame loop, terrain dispatch, room entity tracking, 5 flora passes + `s_flora_blk_cache`/`s_flora_blk_arena`, 8×8 scenery block cache (`s_block_bb_cache` + `s_seven_wq`), particles, sorting, perf telemetry |
| `external/nd-plant/include/nd/plant_model.h` | 5,106 | 31 species parametric definitions + procedural builders |
| `mods/nd/seven/nd_seven_gl.c` | 4,433 | GL init/FBOs, 25-shader drip-feed (`gl_queue_next_shader_stage`, call degree 74), async asset upload, terrain chunks, **GPU grass world-gen & cache**, **far-forest world-gen & cache**, water, clouds, post |
| `mods/nd/seven/nd_seven_gl_math.c` | 3,095 | Torus frames, MVP, 2D/3D noise LUT baking, CPU mirrors of GLSL evaluators, tide/swash, lamb wake, temporal reprojection, horizon-ring field sampling |
| `mods/nd/seven/nd_seven_gl_billboard.c` | 2,545 | 2D billboards, crossed-card legacy tree fallback, **all 3D mesh instancing**, tree shadow maps, mob submission, type-guessing from `lam_billboard_gpu_t` |
| `mods/nd/seven/nd_seven_gl_shaders_entities.c` | 2,114 | `bb_pipe`, `mesh3d_pipe`, `mesh3d_opaque_pipe`, `far_tree_pipe`, `grass_pipe`, shadows, mob shader |
| `mods/nd/seven/nd_seven_gl_shaders_terrain.c` | 1,722 | Near/far/horizon terrain shaders + Stage 7b canopy blanket |
| `mods/nd/seven/nd_seven_gl_occ.c` | 1,684 | Hi-Z + 2D software occlusion + horizon occlusion |
| `mods/nd/seven/nd_seven_gl_shaders_clouds.c` | 1,630 | Volumetric cloud raymarch + temporal reprojection |
| `mods/nd/seven/nd_seven_motion.c` | 1,515 | Player/mob kinematics + own `ndw_tile_objects` collision sampling |
| `mods/nd/seven/nd_seven_atlas_draw.c` | 1,488 | Software 2D pixel-art sprite/tree/rock blitter (legacy fallback + software renderer) |
| `mods/nd/seven/nd_seven_gl_shaders.c` | 1,410 | Shared GLSL chunks, `nd_eval_veg_palette()`, lighting, sky, post |
| `external/nd-plant/include/nd/plant_mesh_prim.h` | 1,378 | Branch/leaf/frond/bark mesh primitives |
| `mods/nd/seven/nd_seven_gl_internal.h` | 1,325 | Global GL mega-struct (`gl_state_t`) + queue constants |
| `external/nd-plant/include/nd/plant_foliage_atlas.h` | 1,323 | Procedural leaf-card texture atlas baker |
| `mods/nd/seven/nd_seven_compute.h` | 1,305 | Shared CPU/worker compute kernels |
| `mods/nd/seven/nd_seven_ground.c` | 1,237 | Ground color/biome LUTs (duplicating `nd_seven_veg.h` + GLSL), tile color probes |
| `external/nd-plant/include/nd/plant_build_flora.h` | 1,212 | Understory/herb/fern/flower 3D builders |
| `mods/nd/seven/nd_seven_atlas.c` | 1,186 | RLE-encoded legacy 2D pixel-art sprites (`NDS_TREE_OAK`, etc.) |
| `mods/nd/seven/nd_seven_objects.c` | 1,173 | `ndw_tile_objects()` + duplicated `s_spots[16][2]` |
| `mods/nd/seven/nd_seven_mesh3d.c` | 1,150 | 6-tier mesh template registry (551 templates / 722k verts) + dead dynamic LRU plant cache |
| `external/nd-plant/include/nd/plant_build_lod2.h` | 1,091 | Synthetic 5-sided umbrella/mushroom domes on 3-sided sticks (LOD 4/5) |
| Remaining 11 files (`plant.h`, `plant_build_woody.h`, `nd_seven_veg.h`, etc.) | ~5,523 | Species specs, woody builders, LOD stratum contract, worker jobs, water/cloud glue |

### 1.2 Verified Structural Bugs & Duplications

| # | Defect | Exact Evidence |
|---|---|---|
| B1 | **Fake boot readiness gate** | `nd_seven_gl.c:1595-1791`: `check_pipelines_ready()` flips ready after only `sky` + `dry_near` link; `poll_tier_b_pipelines()` queues 1 shader/frame (max 2 in flight) across 23 stages (`bb_pipe`=3, `mesh3d_pipe`=4, `mesh3d_opaque`=5, `grass`=6, shadows=9–10, `far_tree`=17). |
| B2 | **1-asset/frame upload starvation** | `nd_seven_gl.c:755-1044, 2407-2413`: Frame 0 skips `gl_poll_upload_one_async_asset()` (`!prewarm_frame0_seen`); then uploads 1 item/frame with 2 horizon rings + 3 noise LUTs + 4 atlases ahead of 8 `mesh3d` batches → 17+ frames without plant meshes. |
| B3 | **Flora cache poisoning** | `nd_seven.c:4163-4185, 4608-4610`: While `mesh3d` batches are not yet uploaded, `nd_seven_mesh3d_slice()` returns empty (`mesh_h_wu <= 0.1f`), `eval_cell` returns 0, **`filled \|= bit` is still set**, and empty blocks are committed to `s_flora_blk_arena` (`atlas_ver = 0`), permanently hiding understory plants until evicted. |
| B4 | **5 competing vegetation placement engines** | (1) `seven_emit_near_room_billboards` (`nd_seven.c:3207`), (2) `seven_emit_homogeneous_scenery` (`nd_seven.c:5085` + `s_block_bb_cache`), (3) 5 `flora_emit_pass` caches (`nd_seven.c:4045` + `s_flora_blk_arena`), (4) `gl_grass_get_or_build_chunk` (`nd_seven_gl.c:3813`), (5) `gl_far_tree_get_or_build_chunk` (`nd_seven_gl.c:3137`, dyadic `base_cell=320` + own `gl_far_tree_pick_species`). |
| B5 | **Dead dynamic LRU plant cache** | `nd_seven_mesh3d.c` / `nd_seven_gl.c:1016`: `nd_seven_plant_cache_acquire` has **0 callers**, yet reserves 16 VBO slots and polls every frame. |
| B6 | **Synthetic mushroom distant LODs** | `external/nd-plant/include/nd/plant_build_lod2.h` (1,091 L) builds pentagonal umbrella domes on triangular sticks for LOD 4/5 (`09_z0.026_oblique.png`). |
| B7 | **Far-tree shader color wall** | `nd_seven_gl_shaders_entities.c:2050-2054`: `s_parts_fs_far_tree` drops leaf textures and mixes `28%–78%` toward flat teal `vegPal.canopy`. |
| B8 | **Foreground checkerboard Bayer dithering** | `nd_seven_gl_shaders_entities.c:970-999`: `camNearAlpha` + `sightAlpha` discard 4×4 Bayer patterns across near trunks/canopies (`01_default.png`), plus stacked Bayer crossfades across 6 LOD tiers. |
| B9 | **Duplicated room-object spot tables** | `s_spots[16][2]` is copy-pasted identically in `nd_seven.c:271` and `nd_seven_objects.c:12`; `ndw_tile_objects()` is invoked from 11+ sites across `nd_seven.c`, `nd_seven_objects.c`, `nd_seven_motion.c`. |
| B10 | **Duplicated biome palettes** | Biome ground/canopy colors live in 3 separate places: `nd_seven_ground.c` (`ndw_biome_base_rgb`), `nd_seven_veg.h` (`nd_veg_biome_palette`), and GLSL (`nd_eval_veg_palette` in `nd_seven_gl_shaders.c`). |
| B11 | **Broken HUD plant icons (10/31 missing, 36 orphans)** | `mods/nd/ux/nd_hud_ui.cx.c:272-330` maps `s_nd_plant_specs[i].slug` → `/nd/art/plant/<slug>/<stage>/<var>.png`. 10 of 31 species (`ceiba_pentandra`, `roystonea_regia`, `bambusa_vulgaris`, `cyathea_cooperi`, `heliconia_rostrata`, `adansonia_digitata`, `sequoiadendron_giganteum`, `prunus_serrulata`, `rubus_fruticosus`, `helianthus_annuus`) have no directory in `htdocs/nd/art/plant/` (HTTP 404 → broken letter icon `C`), while 36 stale/duplicate directories sit unused. |

---

## 2. Target Architecture & Clean Module Boundaries

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ LAYER 1: WORLD & ECOLOGY (Pure C, zero GL, zero DOM, deterministic)         │
│                                                                              │
│  external/nd-world (nd_field_sample, nd_cover_eval)                          │
│  external/nd-plant (31 species specs, LOD 0 + LOD 1 builders ONLY, atlas)    │
│  mods/nd/seven/nd_biome_table.h  (single canonical 19-biome C + GLSL table)  │
│  mods/nd/seven/nd_room_objects.c (single canonical ndw_tile_objects + spots) │
│  mods/nd/seven/nd_flora_world.c  (ONE flora placement engine: Far ⊂ Mid ⊂    │
│                                   Near + server room overlay + grass cells)  │
└───────────────────────────────────────┬──────────────────────────────────────┘
                                        │
                                        ▼
┌──────────────────────────────────────────────────────────────────────────────┐
│ LAYER 2: TYPED SCENE & BOOT CONTRACT (Pure C structs, zero GL handles)      │
│                                                                              │
│  mods/nd/seven/nd_seven_boot.h/.c  (Explicit boot state machine & gate)      │
│  mods/nd/seven/nd_seven_scene.h    (Immutable per-frame typed draw packet:   │
│                                     camera, lights, terrain_chunks[],        │
│                                     mesh3d_inst[], impostor_inst[],          │
│                                     grass_chunks[], sprites_2d[],            │
│                                     particles[], mobs[])                     │
│  mods/nd/seven/nd_seven.c          (Thin frame orchestrator: < 1,500 L)      │
└───────────────────────────────────────┬──────────────────────────────────────┘
                                        │
                                        ▼
┌──────────────────────────────────────────────────────────────────────────────┐
│ LAYER 3: GPU RENDERER (WebGL2 only — ZERO world/ecology/species queries)    │
│                                                                              │
│  mods/nd/seven/nd_seven_gl_core.c     (Context, FBOs, parallel shader boot,  │
│                                        budgeted asset drain, frame driver)   │
│  mods/nd/seven/nd_seven_gl_terrain.c  (Terrain chunks, CSM, water, horizon)  │
│  mods/nd/seven/nd_seven_gl_mesh3d.c   (LOD 0/1 instanced trees/flora/mobs    │
│                                        + tree shadow map)                    │
│  mods/nd/seven/nd_seven_gl_impostor.c (Startup GPU octahedral baker +        │
│                                        unified-lit impostor instanced draw)  │
│  mods/nd/seven/nd_seven_gl_grass.c    (Draws grass VBOs from scene packet)   │
│  mods/nd/seven/nd_seven_gl_sprite.c   (2D sprites, particles, FX only)       │
│  mods/nd/seven/nd_seven_gl_clouds.c   (Volumetric clouds + reprojection)     │
│  mods/nd/seven/nd_seven_gl_occ.c      (Hi-Z + horizon occlusion)             │
└──────────────────────────────────────────────────────────────────────────────┘
```

### Key Architectural Boundary Rules (Enforced by Script/CI)

1. `grep -E 'nd_field_sample|nd_cover_eval|ndw_tile_objects|gl_far_tree_pick' mods/nd/seven/nd_seven_gl*.c` **MUST return 0 matches** after Phase 4.
2. `lam_billboard_gpu_t` is used **ONLY** by 2D sprites/particles (and software 2D fallback); **never** by 3D trees, flora, rocks, or mobs.
3. Every new pure-C abstraction (`nd_seven_boot`, `nd_flora_world`, `nd_seven_impostor_math`, `nd_seven_scene`) compiles natively with `-Wall -Wextra -Werror` and has its own standalone unit test in `tests/unit/` passing before integration.

---

## 3. Core Data Layouts (Define Before Writing Code)

### 3.1 Boot Readiness Gate (`mods/nd/seven/nd_seven_boot.h`)

```c
typedef enum {
	ND_BOOT_SHADERS_ESSENTIAL = 1u << 0, /* sky, terrain, mesh3d, impostor, grass, water, bb, post */
	ND_BOOT_NOISE_LUTS        = 1u << 1, /* 2D + 3D noise + cloud LUTs */
	ND_BOOT_FOLIAGE_ATLAS     = 1u << 2, /* procedural leaf + bark atlases */
	ND_BOOT_MESH3D_LOD01      = 1u << 3, /* all 31 species LOD 0 + LOD 1 + understory meshes */
	ND_BOOT_IMPOSTOR_ATLAS    = 1u << 4, /* GPU-baked 8x8 octahedral albedo+normal atlas */
	ND_BOOT_TERRAIN_INIT      = 1u << 5, /* initial visible near+mid terrain chunks uploaded */
	ND_BOOT_FLORA_INIT        = 1u << 6, /* initial visible flora + grass chunks built */
	ND_BOOT_ALL_REQUIRED      = (1u << 7) - 1u
} nd_boot_flags_t;

typedef struct {
	uint32_t ready_mask;      /* bitmask of completed nd_boot_flags_t */
	uint32_t required_mask;   /* ND_BOOT_ALL_REQUIRED (or reduced for headless/low-tier) */
	uint16_t shaders_pending; /* count of in-flight async KHR_parallel_shader_compile jobs */
	uint16_t assets_pending;  /* remaining worker jobs / upload queue entries */
	uint32_t boot_frame_idx;  /* frames elapsed while curtain is held */
	uint8_t  curtain_lifted;  /* transitions 0 -> 1 ONCE when (ready_mask & required_mask) == required_mask */
	uint8_t  pad[3];
} nd_seven_boot_state_t;
```

**Invariant**: `nd_seven_gl_render_frame()` MUST NOT present the live 3D stage (or drop the boot curtain) until `boot.curtain_lifted == 1`. On the exact frame `curtain_lifted` flips `0 → 1`, `arrival_fade_s` is bypassed (`reveal_alpha = 1.0f` for all initial chunks), so **Frame 1 renders at 100% population with zero pop-in**.

### 3.2 Canonical Flora Instance (`mods/nd/seven/nd_flora_world.h`)

```c
typedef enum {
	ND_FLORA_TIER_FAR_CANOPY = 0, /* 320 wu grid: hero canopy trees (visible 0 .. 25,000 wu) */
	ND_FLORA_TIER_MID_CANOPY = 1, /* 128 wu grid: secondary canopy & sub-canopy (0 .. 4,500 wu) */
	ND_FLORA_TIER_UNDERSTORY = 2, /*  64 wu grid: shrubs, saplings, ferns, rocks (0 .. 900 wu) */
	ND_FLORA_TIER_MEADOW     = 3, /*  32 wu grid: wildflowers, litter, stumps (0 .. 320 wu) */
	ND_FLORA_TIER_COUNT
} nd_flora_tier_t;

/* 32-byte cache-aligned canonical flora placement record (2 per 64B cache line) */
typedef struct {
	float    wx, wy, wz;      /* 12B: authoritative world position (surface-snapped) */
	float    scale;           /*  4B: canonical height/radius scale */
	float    yaw_rad;         /*  4B: deterministic yaw [0, 2pi) */
	uint16_t species_id;      /*  2B: index into s_nd_plant_specs [0..ND_PLANT_MAX-1] or prop ID */
	uint8_t  variant;         /*  1B: deterministic variant 0..3 */
	uint8_t  tier;            /*  1B: nd_flora_tier_t */
	uint8_t  stage;           /*  1B: 0=small, 1=big */
	uint8_t  biome_id;        /*  1B: canonical biome 0..18 */
	uint16_t flags;           /*  2B: ND_FLORA_F_SERVER_ROOM | ND_FLORA_F_ROCK | ND_FLORA_F_DEAD */
	uint32_t seed_hash;       /*  4B: deterministic tint/phase/wind hash */
} nd_flora_inst_t;
_Static_assert(sizeof(nd_flora_inst_t) == 32, "nd_flora_inst_t must be 32 bytes");
```

**Strict Subset Invariant (`Far ⊂ Mid ⊂ Near`)**:
- Every tree generated at `ND_FLORA_TIER_FAR_CANOPY` for world cell `(cx, cy)` exists at the **exact same `(wx, wy, wz, species_id, variant, scale, yaw_rad)`** whether the camera is 10 wu away (rendered as LOD 0 hero mesh), 800 wu away (rendered as LOD 1 simplified mesh), or 8,000 wu away (rendered as LOD 2 octahedral impostor).
- Moving closer **only promotes LOD and adds finer tiers (`MID_CANOPY`, `UNDERSTORY`, `MEADOW`)**; a tree NEVER disappears, teleports, changes species, or switches height across a distance band.
- Server room edits (chopped tree, planted sapling, cleared road, custom room prop) apply as a single deterministic **room-mask + override list** keyed by `(room_x, room_y)` during cell evaluation — guaranteeing server-authoritative gameplay tiles and procedural wilderness agree at every boundary.

### 3.3 GPU-Baked Octahedral Impostor Descriptor (`mods/nd/seven/nd_seven_impostor.h`)

```c
#define ND_IMPOSTOR_GRID_N     8u   /* 8x8 hemi-octahedral view grid = 64 angles per species */
#define ND_IMPOSTOR_CELL_PX   64u   /* 64x64 px per angle -> 512x512 px slice per species */
#define ND_IMPOSTOR_LAYERS    64u   /* TEXTURE_2D_ARRAY: up to 64 species/variant templates */

/* 32-byte per-instance GPU attribute for octahedral impostor draw */
typedef struct {
	float    pos_scale[4];    /* xyz = base world pos (rel to origin), w = height_wu */
	float    yaw_layer_tint[4]; /* x = yaw_rad, y = array_layer_idx, z = packed RGB tint, w = alpha */
} nd_impostor_inst_gpu_t;
_Static_assert(sizeof(nd_impostor_inst_gpu_t) == 32, "nd_impostor_inst_gpu_t must be 32 bytes");
```

- **Two `GL_TEXTURE_2D_ARRAY` targets** (both `512 × 512 × N_layers`, mipmapped with alpha-preserving mip filter):
  1. `impostor_albedo_tex` (`RGBA8`): Premultiplied linear RGB albedo + binary/coverage alpha.
  2. `impostor_normal_ao_tex` (`RGBA8`): Tangent/object-space normal XYZ + baked crown AO in A.
- **Zero offline PNG assets**: Baked directly on the GPU from the actual LOD 0 `mesh3d` templates during boot (~31 species × 1 draw call into an 8×8 viewport grid = **~3 ms total** on WebGL2).
- **Zero visual seam**: The impostor fragment shader uses the **exact same sun/sky/IBL/aerial-perspective GLSL include** as `mesh3d_pipe`, reading per-pixel normal + AO from `impostor_normal_ao_tex` and smoothly blending the 3 nearest octahedral grid cells (`tri-barycentric` interpolation) so there is no popping as the camera orbits.

### 3.4 Typed Per-Frame Scene Packet (`mods/nd/seven/nd_seven_scene.h`)

```c
typedef struct {
	nd_seven_camera_t            cam;
	nd_seven_env_t               env;          /* sun, moon, wind, tide, time, atmosphere */

	/* Typed renderable lists (populated by Layer 1/2, consumed read-only by Layer 3) */
	const nd_mesh3d_draw_t      *mesh3d;       uint32_t mesh3d_count;
	const nd_impostor_inst_gpu_t *impostors;   uint32_t impostor_count;
	const nd_grass_chunk_ref_t  *grass_chunks; uint32_t grass_chunk_count;
	const nd_mob_draw_t         *mobs;         uint32_t mob_count;
	const nd_sprite2d_draw_t    *sprites;      uint32_t sprite_count;
	const nd_particle_draw_t    *particles;    uint32_t particle_count;
	const nd_point_light_t      *lights;       uint32_t light_count;
} nd_seven_scene_t;
```

---

## 4. Phased Execution Plan

Every phase is self-contained, leaves `main` green and shippable, follows **Rule 9 (write and pass unit tests for the new abstraction BEFORE integrating it)**, and deletes the legacy code it replaces in the same phase.

---

### Phase 1 — Boot Readiness Contract, Parallel Essential Shaders & Cache-Poisoning Fix — ✅ DONE (`2b74a32`)
**Goal**: Eliminate *"trees are not there, then they appear"* completely. Frame 1 after the loading curtain lifts shows the full populated world (terrain + trees + understory + grass + sky + water).

> **Completed (`2b74a32`)**: Added pure-C `nd_seven_boot.h/.c` + standalone `tests/unit/test_nd_seven_boot.c`, switched Tier-A essential shaders to parallel non-blocking `KHR_parallel_shader_compile` (`GL_COMPLETION_STATUS_KHR` polling only), replaced 1-asset/frame upload starvation with time-budgeted `gl_drain_async_assets()`, fixed B3 flora cache poisoning, bypassed pre-curtain throttles/fades, and wired live boot progress into `#seven-shader-status`. Verified with Tier 0 + live Chrome WebGL2 Frame-1 capture (`liftedMs: 4584`, 0 page/WebGL errors, 100% Frame-1 population).

#### 1.1 Data & Architecture Changes
1. **Create `mods/nd/seven/nd_seven_boot.h` & `mods/nd/seven/nd_seven_boot.c`**:
   - Pure-C state machine owning `nd_seven_boot_state_t` (`nd_boot_init`, `nd_boot_mark_ready`, `nd_boot_is_curtain_lifted`, `nd_boot_progress_pct`).
   - Computes deterministic progress `[0..100]` for the existing WASM/HTML loading overlay without exposing GL internals.
2. **Parallel Non-Blocking Essential Shader Kickoff** (`mods/nd/seven/nd_seven_gl.c`):
   - Replace the 1-shader/frame `poll_tier_b_pipelines()` drip-feed with **two explicit tiers**:
     - **Tier A (Essential — kicked off simultaneously in parallel at init)**: `sky`, `dry_near`, `dry_far`, `mesh3d`, `mesh3d_opaque`, `impostor` (initially `far_tree` until Phase 3 replaces it), `grass`, `water`, `bb`, `post`.
     - **Tier B (Deferred polish — compiled after curtain lift)**: shadows (`csm`, `tree_shadow`), `clouds`, `hiz`, optional debug passes.
   - **CRITICAL Firefox `shaderWorker` rule**: Call `glCompileShader` + `glLinkProgram` for all Tier A programs in a single init burst so the browser's `KHR_parallel_shader_compile` thread pool compiles them in parallel, then poll `GL_COMPLETION_STATUS_KHR` each boot tick before touching `GL_LINK_STATUS`. Never call `glGetProgramParameter(GL_LINK_STATUS)` synchronously.
3. **Time-Budgeted Asset Drain (Not 1-Per-Frame)** (`mods/nd/seven/nd_seven_gl.c`):
   - Remove the `!prewarm_frame0_seen` skip on frame 0.
   - Replace `gl_poll_upload_one_async_asset()` with `gl_drain_async_assets(double budget_ms)`: while `!boot.curtain_lifted`, drain with a generous budget (e.g. `12 ms/frame`) prioritizing `mesh3d` batches + foliage atlas + noise LUTs ahead of horizon rings; once live, cap at `2 ms/frame` to maintain 60 FPS.
4. **Fix Flora Cache Poisoning Immediately** (`mods/nd/seven/nd_seven.c`):
   - Guard `flora_emit_pass` (and any `s_flora_blk_arena` / `s_block_bb_cache` insertion) on `nd_seven_mesh3d_is_ready()`.
   - NEVER set `filled |= bit` or commit a block into `s_flora_blk_arena` while `mesh3d` slices are unloaded or `atlas_ver == 0`.
5. **Initial Visible Chunk Pre-Warm Before Curtain Lift**:
   - While `!boot.curtain_lifted`, run terrain + flora + grass chunk builders for the initial camera frustum with an elevated per-tick work cap (no 12-chunk or 16-block artificial throttle during boot) and set `arrival_fade = 1.0f` for pre-curtain chunks.
   - Expose `nd_seven_boot_progress()` to `mods/nd/ux/` so the loading bar reflects real readiness and lifts cleanly on Frame 1.

#### 1.2 Standalone Unit Tests (Write & Pass FIRST — Rule 9)
- `tests/unit/test_nd_seven_boot.c` + `tests/unit/run-test-nd-seven-boot.sh`:
  - Verifies `curtain_lifted` stays `0` when any required bit in `ND_BOOT_ALL_REQUIRED` is missing.
  - Verifies `curtain_lifted` flips `0 → 1` monotonically once all required bits are set, and never reverts.
  - Verifies progress percentage is strictly monotonic `[0..100]`.
  - Verifies flora cache refuses to mark `filled |= bit` when `mesh3d_ready == false` (regression test for B3).

#### 1.3 Verification Gate
- Tier 0: `make -C mods/nd`, `make test-mod MOD=nd`, `make site-wasm`, `sh scripts/check-module-boundaries.sh`, `sh scripts/check-wasm-imports.sh`.
- Live WebGL2 capture: Assert **Frame 1 immediately after curtain lift** has non-zero `mesh3d_draws`, non-zero `flora_draws`, non-zero `grass_draws`, and zero empty-world frames in a 0s / 0.5s / 2.0s screenshot burst.

---

### Phase 2 — Single Canonical Flora Placement Engine (`nd_flora_world`) — ✅ DONE
**Goal**: Collapse **5 competing vegetation systems + 2 dead legacy systems** into **ONE deterministic pure-C placement engine** with strict subset invariance (`Far ⊂ Mid ⊂ Near`).

> **Completed**: Implemented pure-C `mods/nd/seven/nd_flora_world.h/.c` (32-byte `nd_flora_inst_t`, unified 2 MB spatial chunk LRU cache, canonical 4-tier `FAR_CANOPY`/`MID_CANOPY`/`UNDERSTORY`/`MEADOW` placement + server room override masking + `ND_JOB_FLORA_CHUNK` worker parity), wired `nd_seven.c` and thin GPU-only `nd_seven_gl_submit_far_trees` / `nd_seven_gl_flush_far_trees` (with dedicated `far_tree_vao`, stationary upload skip, and `lam_gl_cmd_*` command-ring batching), and deleted all 5 legacy flora engines + dead `nd_seven_plant_cache_*` (freeing 11.7 MB GPU VBO/IBO) + crossed-card `±28°` tree fallback (~2,926 lines deleted across existing files; deletion grep = 0 matches). Verified with `run-test-nd-flora-world.sh`, `run-test-nd-worker-parity.sh` (native + WASM), `run-test-seven-gl-ffi.sh` (`calls/chunk=3.44 < 3.5`), `run-test-seven-render.sh` (all sections pass), `run-test-nd-seven-boot.sh`, `run-test-torus-planetary-renderer.sh`, `run-test-seven-stage-html.sh`, `run-test-veg.sh`, `run-nd-plant-model.sh`, `run-test-seven-world.sh`, `run-test-ground-zoom-lod.sh`, `make test-mod MOD=nd`, all boundary/WASM/JS/encapsulation checks, and live Chrome WebGL2 captures (near meadow, walk stability, mid canopy, high-altitude culling; `nd_worker.wasm?v=flora1` HTTP 200; 0 page/WebGL errors).

#### 2.1 Data & Architecture Changes
1. **Create `mods/nd/seven/nd_flora_world.h` & `mods/nd/seven/nd_flora_world.c`**:
   - Owns ONE unified spatial chunk cache (ring-indexed LRU over `(world_id, tier, cell_x, cell_y)`), backed by a single flat slab of `nd_flora_inst_t` (32 bytes each).
   - Evaluates `nd_field_sample()` + `nd_cover_eval()` + canonical species selection (`nd_flora_pick_species(biome, elev, moisture, slope, hash)`) in ONE place.
   - Implements the 4 nested strata (`FAR_CANOPY`, `MID_CANOPY`, `UNDERSTORY`, `MEADOW`) using hierarchical cell grids where:
     - `FAR_CANOPY` cell size = 320 wu (visible to horizon).
     - `MID_CANOPY` cell size = 128 wu (visible to 4,500 wu), deterministic Poisson-jittered with exclusion check against `FAR_CANOPY` crowns.
     - `UNDERSTORY` cell size = 64 wu (visible to 900 wu).
     - `MEADOW` cell size = 32 wu (visible to 320 wu).
   - **Server Room Overlay**: Accepts a small array of loaded `nd_room_override_t` records (current room + 8 neighbors) that mask/replace procedural placements inside authoritative gameplay tiles using canonical `ndw_tile_objects()`.
   - Runs cleanly on worker threads (`nd_seven_jobs.c`) with zero GL dependencies.
2. **Delete Competing Systems & Dead Weight**:
   - **DELETE** `gl_far_tree_get_or_build_chunk()`, `gl_far_tree_pick_species()`, and `far_tree_cache` from `mods/nd/seven/nd_seven_gl.c` (~650 L removed).
   - **DELETE** `s_block_bb_cache`, `s_block_bb_arena`, `seven_emit_homogeneous_scenery()` from `mods/nd/seven/nd_seven.c` (~900 L removed).
   - **DELETE** the 5 separate `flora_emit_pass` loops and `s_flora_blk_cache`/`s_flora_blk_arena` from `mods/nd/seven/nd_seven.c` (~1,100 L removed).
   - **DELETE** dead dynamic LRU plant cache (`nd_seven_plant_cache_acquire`, 16 unused VBO slots, per-frame poll in `nd_seven_gl.c:1016` and `nd_seven_mesh3d.c`) (~250 L removed).
   - **DELETE** crossed-card ±28° legacy 2D pixel-art tree fallback from `nd_seven_gl_billboard.c` (~350 L removed).

#### 2.2 Standalone Unit Tests (Write & Pass FIRST — Rule 9)
- `tests/unit/test_nd_flora_world.c` + `tests/unit/run-test-nd-flora-world.sh`:
  - **Determinism**: Querying `(world, tier, cx, cy)` twice produces bit-identical `nd_flora_inst_t` arrays.
  - **Strict Subset Invariance (`Far ⊂ Mid ⊂ Near`)**: Every instance in `FAR_CANOPY` within a region appears at the exact same `(wx, wy, wz, species_id, variant, scale, yaw_rad)` regardless of query camera distance (`50 wu`, `800 wu`, `6000 wu`).
  - **Room Override Coherence**: A server room override cleanly suppresses/replaces procedural instances within that room's bounds without altering neighboring cells.
  - **Water & Steep-Cliff Rejection**: Zero trees placed underwater (`wz <= water_level`) or on vertical cliffs.
  - **Worker Parity**: Evaluating cells on worker job vs main thread yields bit-identical output.

#### 2.3 Verification Gate
- Tier 0: `make -C mods/nd`, `make test-mod MOD=nd`, `tests/unit/run-test-nd-flora-world.sh`, `tests/unit/run-test-nd-worker-parity.sh`, `make site-wasm`.
- Live WebGL2 capture: Walk/zoom smoothly from `100 wu` to `6,000 wu` — verify zero trees teleporting, switching species, or popping at the mid→far boundary.

---

### Phase 3 — Realistic 3-Tier Plant Pipeline & GPU-Baked Octahedral Impostors — ✅ DONE (`fd26ea6`, `external/nd-plant@bb08da1`)
**Goal**: Replace synthetic pentagonal mushroom domes (`plant_build_lod2.h`) and the flat-teal `far_tree_pipe` seam with **photorealistic GPU-baked octahedral impostors** rendered from the actual LOD 0 3D trees, and eliminate coarse foreground Bayer checkerboards.

#### 3.1 Data & Architecture Changes
1. **Collapse 6 Redundant Mesh Tiers → 2 Real 3D Tiers (+ GPU Impostor = 3 Tiers Total)** (`external/nd-plant/`, `mods/nd/seven/nd_seven_mesh3d.c`):
   - **LOD 0 (0–450 wu)**: Hero 3D mesh (full branch architecture + leaf cards).
   - **LOD 1 (450–1,400 wu)**: Simplified 3D mesh (~25% triangle count, preserving exact crown silhouette, trunk taper, and leaf-card atlas UVs).
   - **DELETE** `external/nd-plant/include/nd/plant_build_lod2.h` (1,091 L of synthetic 5-sided umbrella domes / 3-sided sticks).
   - **DELETE** LOD 2/3/4/5 proxy mesh tables from `nd_seven_mesh3d.c` (cuts mesh template memory and worker bake time by **~60%** — from 551 templates / 722k verts down to ~180 templates / ~280k verts).
2. **Create `mods/nd/seven/nd_seven_impostor.h` & `mods/nd/seven/nd_seven_impostor_math.c`** (pure C math):
   - Hemi-octahedral projection `nd_oct_encode(dir)` / `nd_oct_decode(uv)` + 3-corner barycentric weights for smooth angle blending.
   - Bounding sphere / pivot offset calculation so impostor quads align pixel-for-pixel with LOD 0/1 base pivot and crown height.
3. **Create `mods/nd/seven/nd_seven_gl_impostor.c`** (GPU baker + instanced renderer):
   - At boot (once `ND_BOOT_MESH3D_LOD01` finishes), renders each of the 31 species' LOD 0 meshes from an `8 × 8` hemi-octahedral camera grid into two `GL_TEXTURE_2D_ARRAY` textures (`512 × 512 × 32`):
     - MRT 0: Linear RGBA albedo + alpha coverage.
     - MRT 1: Object-space normal XYZ + crown AO.
   - Total GPU bake cost: ~31 species × 1 batched pass ≈ **~3 ms**; total VRAM: **~32 MB** (or ~8 MB at 32px/cell on Low preset).
   - Draws all distant flora (`1,250 wu .. 25,000+ wu`) via a **single `glDrawElementsInstanced` call** using `nd_impostor_inst_gpu_t` (32 bytes/tree), sampling the shared lighting, sun shadow/horizon-occlusion, and aerial perspective GLSL functions identical to `mesh3d_pipe`.
   - **DELETE** `far_tree_pipe` (`s_parts_vs_far_tree`, `s_parts_fs_far_tree`) from `nd_seven_gl_shaders_entities.c` and `nd_seven_gl.c`.
4. **Fix Foreground & Crossfade Bayer Dithering** (`mods/nd/seven/nd_seven_gl_shaders_entities.c`):
   - Replace the harsh `4×4` Bayer screen-door checkerboard on `camNearAlpha` / `sightAlpha` with:
     - Soft blue-noise / interleaved-gradient noise (IGN) dither combined with `GL_SAMPLE_ALPHA_TO_COVERAGE` when MSAA is active, AND tighten `camNearAlpha` radius so only geometry literally clipping the camera lens (`< 18 wu`) fades instead of chewing checkerboards out of trees 40–100 wu away.
   - With only 2 transitions (`LOD 0 → LOD 1` at 450 wu and `LOD 1 → Octahedral Impostor` at 1,350 wu), use narrow, matched-silhouette IGN transitions (zero triple-stacked Bayer bands).

#### 3.2 Standalone Unit Tests (Write & Pass FIRST — Rule 9)
- `tests/unit/test_nd_impostor_math.c` + `tests/unit/run-test-nd-impostor-math.sh`:
  - Round-trip accuracy of `nd_oct_decode(nd_oct_encode(v))` for 1,000 unit hemisphere directions (`max dot error < 1e-5`).
  - Continuity across all 4 octahedral fold boundaries (no seam flip).
  - Barycentric triangle weights sum to `1.0 ± 1e-6`, all weights `>= 0`, and stay within `[0..N-1]` grid bounds.
  - Pivot/height projection parity: impostor quad bottom-center matches LOD 0 base `(0,0,0)` and top matches `mesh_h_wu`.
- Update `external/nd-plant` + `tests/unit/run-test-nd-worker-parity.sh` for the streamlined 2-tier 3D mesh set.

#### 3.3 Verification Gate
- Tier 0: `make -C mods/nd`, `make test-mod MOD=nd`, `tests/unit/run-test-nd-impostor-math.sh`, `tests/unit/run-test-nd-worker-parity.sh`, `make site-wasm`.
- Live WebGL2 captures (matching `after_v4/` and `after_far_v4/` camera presets):
  - `01_default.png`: Zero foreground checkerboard dithering on trunks/foliage.
  - `09_z0.026_oblique.png` & horizon captures: Real branching/leafy tree silhouettes out to the horizon; zero mushroom domes; zero teal color wall between mid and far forest.

---

### Phase 4 — Unified Grass, Biome Table, Room Objects & HUD Species Art Parity — ✅ DONE
**Goal**: Eliminate every remaining duplicated source of truth across grass, biomes, room objects, and HUD entity icons.

> **Completed**:
> - **4A (Unified GPU Grass Extraction)**: Implemented pure-C `nd_flora_build_grass_chunk()` + 40-byte `nd_grass_tuft_t` (`_Static_assert == 40`) in `mods/nd/seven/nd_flora_world.h/.c` honoring terrain/biome/room-override masks; moved GPU-only VBO upload & instanced draw into `mods/nd/seven/nd_seven_gl_grass.c`; removed `gl_grass_get_or_build_chunk()` and all `nd_field_sample` / `nd_cover_eval` / `ndw_tile_objects` calls from `mods/nd/seven/nd_seven_gl*.c` (0 code matches).
> - **4B (Single Canonical 19-Biome Table)**: Created X-macro table `mods/nd/seven/nd_biome_table.h` generating C (`nd_seven_ground.c`, `nd_seven_veg.h`) and GLSL (`nd_seven_gl_shaders.c` `nd_eval_veg_palette`) palettes from one source; verified C==GLSL hash parity via `tests/unit/run-test-nd-biome-table.sh` + `glslangValidator`.
> - **4C (Single Room Objects & `s_spots`)**: Created `mods/nd/seven/nd_room_objects.h/.c` owning the sole `s_spots[16][2]` table and cached `ndw_tile_objects()` lookup across `nd_seven.c`, `nd_seven_objects.c`, `nd_seven_motion.c`, and `nd_flora_world.c`; verified via `tests/unit/run-test-nd-room-objects.sh`.
> - **4D (100% HUD Plant-Icon Parity)**: Built pure-C deterministic baker `tools/bake-plant-icons.c` + `make plant-art` rendering 248 crisp 136×136 RGBA PNGs (`31/31` canonical species × `{small,big}` × `{1..4}.png`) from `s_nd_plant_specs`, pruned all 36 orphan/space-named directories from `external/nd-plant/art/plant/`, `external/axil-nd/art/plant/`, and `htdocs/nd/art/plant/`, and verified via `tests/unit/run-test-nd-plant-art-parity.sh`.

#### 4.1 Data & Architecture Changes
1. **Move GPU Grass Generation Out of `nd_seven_gl.c`** → `mods/nd/seven/nd_flora_world.c` + `mods/nd/seven/nd_seven_gl_grass.c`:
   - `nd_flora_world` produces compact CPU grass-chunk vertex buffers (`nd_grass_chunk_data_t`) using the same terrain/biome/room-clearing mask as trees/understory (so grass respects roads, buildings, and server rooms identically).
   - `nd_seven_gl_grass.c` strictly uploads and draws `nd_grass_chunk_data_t` VBOs — **zero** `nd_field_sample` or `nd_cover_eval` calls in GL.
2. **Single Canonical 19-Biome Table** (`mods/nd/seven/nd_biome_table.h`):
   - Define the 19-biome palette (`ground`, `turf`, `lush_tip`, `canopy`, `soil`, `rock_tint`, `water_tint`) ONCE as an X-macro / data table in `nd_biome_table.h`.
   - Generate both the C lookup array (replacing `ndw_biome_base_rgb` in `nd_seven_ground.c` and `nd_veg_biome_palette` in `nd_seven_veg.h`) and the GLSL uniform/constant block (`nd_eval_veg_palette` in `nd_seven_gl_shaders.c`) from that single header.
3. **Deduplicate `ndw_tile_objects()` & `s_spots[16][2]`** (`mods/nd/seven/nd_seven_objects.c`):
   - Remove the duplicate `s_spots[16][2]` from `nd_seven.c:271` (single copy in `nd_seven_objects.c`).
   - Cache the evaluated `ndw_tile_objs_t` per loaded room tile once per room update instead of re-invoking `ndw_tile_objects()` across 11 separate call sites in `nd_seven.c`, `nd_seven_objects.c`, and `nd_seven_motion.c`.
4. **Fix HUD Entity Plant Art (100% Parity with `ND_PLANT_MAX`)**:
   - Build a deterministic CLI/build target (`tools/bake-plant-icons` or `make plant-art`) that renders clean front-view thumbnails directly from `external/nd-plant` (`s_nd_plant_specs[0..ND_PLANT_MAX-1]`) for all **31** species × `{small, big}` × `{1..4}` into `htdocs/nd/art/plant/<slug>/`.
   - Prune the **36 stale/duplicate directories** (`abies alba`, legacy Portuguese names, etc.) from `htdocs/nd/art/plant/`.
   - Add a fast unit check (`tests/unit/run-test-nd-plant-art-parity.sh`) asserting that every `s_nd_plant_specs[i].slug` has valid PNGs on disk and zero broken links (eliminating the broken `C` fallback icon for `ceiba pentandra` and the other 9 missing species).

#### 4.2 Standalone Unit Tests (Write & Pass FIRST — Rule 9)
- `tests/unit/test_nd_biome_table.c`: Validates all 19 biomes have in-range linear RGB values and C/GLSL table hash parity.
- `tests/unit/test_nd_room_objects.c`: Validates single canonical `s_spots` layout and room-object cache parity with collision (`nd_seven_motion.c`) and flora exclusion (`nd_flora_world.c`).
- `tests/unit/run-test-nd-plant-art-parity.sh`: Verifies 31/31 species in `s_nd_plant_specs` have existing non-empty `small/1..4.png` and `big/1..4.png` in `htdocs/nd/art/plant/` and zero space-named duplicates.
- Boundary check: `grep -rnE 'nd_field_sample|nd_cover_eval|ndw_tile_objects' mods/nd/seven/nd_seven_gl*.c` returns **0**.

#### 4.3 Verification Gate
- Tier 0: `make -C mods/nd`, `make test-mod MOD=nd`, `make site-wasm`, `sh scripts/check-module-boundaries.sh`, `sh scripts/check-wasm-imports.sh`, plus all 3 new unit tests above.
- Live WebGL2 capture: Inspect HUD right panel (`01_default.png`) — `ceiba pentandra` and all other species render crisp matching plant icons with zero HTTP 404s in browser console.

---

### Phase 5 — Typed Frame Packet (`nd_seven_scene.h`) & God-File Decomposition — ✅ DONE (`e5bfc9d`)
**Goal**: Break up the remaining 4,000–5,800 line god files, stop abusing `lam_billboard_gpu_t` as a universal transport, and split `nd_seven_gl_math.c` cleanly by domain.

> **Completed (`e5bfc9d`)**:
> - **5A (Typed Frame Packet)**: Created pure-C `mods/nd/seven/nd_seven_scene.h/.c` defining `nd_seven_scene_t` with distinct typed spans (`mesh3d[]`, `impostors[]`, `mobs[]`, `sprites[]`, `particles[]`, `lights[]`), budget caps, drop counters, and deterministic sprite/particle Ciura sort; verified standalone via `tests/unit/run-test-nd-seven-scene.sh`. Replaced legacy multi-call billboard queueing with `nd_seven_gl_submit_scene(const nd_seven_scene_t *)`.
> - **5B (Split `nd_seven_gl_billboard.c`)**: Deleted `nd_seven_gl_billboard.c` (2,545 L) and split into pure typed `nd_seven_gl_mesh3d.c` (1,147 L, zero `lam_billboard_gpu_t` / `pad0`) and `nd_seven_gl_sprite.c` (1,264 L, 2D sprites/particles + unified scene dispatcher).
> - **5C (Split `nd_seven_gl_math.c`)**: Deleted `nd_seven_gl_math.c` (3,095 L) and split into 4 domain units: `nd_seven_camera_math.c` (677 L), `nd_seven_noise_lut.c` (450 L), `nd_seven_horizon.c` (581 L), and `nd_seven_env_eval.c` (1,405 L); verified standalone via `tests/unit/run-test-nd-seven-camera-math.sh`.
> - **5D (Split `nd_seven_gl.c` & Trim `nd_seven_gl_occ.c`)**: Deleted `nd_seven_gl.c` (3,365 L) and split into `nd_seven_gl_core.c` (1,364 L), `nd_seven_gl_pipes.c` (958 L), and `nd_seven_gl_terrain.c` (1,052 L); moved CSM/weather-rings/horizon GPU targets from `nd_seven_gl_occ.c` (1,685 L → 1,068 L) into `nd_seven_gl_clouds.c` (1,076 L).
> - **5E (Trim `nd_seven.c` & Skip 2D Atlas Bake for 3D Meshes)**: Trimmed `nd_seven.c` (4,328 L → 941 L) by extracting `nd_seven_internal.h`, `nd_seven_world_cull.c` (753 L), `nd_seven_customizer.c` (338 L), `nd_seven_meadow.c` (651 L), `nd_seven_scene_build.c` (825 L), and `nd_seven_flora_emit.c` (649 L); gated 2D atlas software rasterization (`nd_seven_obj_rect` / `nd_seven_plant_has_normal`) out of the WebGL2 3D mesh path.
> - **5F (Permanent Architecture Guard)**: Added `scripts/check-seven-architecture.sh` wired into `Makefile` (`boundary-check`) and wired both new TDD suites into `GRAPHICS_UNIT_SCRIPTS`, enforcing 0 world-gen calls in `nd_seven_gl*.c`, async `GL_COMPLETION_STATUS_KHR` linking, 0 dead legacy refs, pure `nd_seven_gl_mesh3d.c`, and a 1,600-line ceiling on all non-shader `.c` files (current max: `nd_seven_motion.c` at 1,516 L).

#### 5.1 Data & Architecture Changes
1. **Introduce `mods/nd/seven/nd_seven_scene.h`**:
   - Define `nd_seven_scene_t` with distinct typed arrays (`mesh3d[]`, `impostors[]`, `grass_chunks[]`, `mobs[]`, `sprites[]`, `particles[]`, `lights[]`).
   - Replace `nd_seven_gl_queue_billboards(const lam_billboard_gpu_t *, ...)` for 3D geometry with `nd_seven_gl_submit_scene(const nd_seven_scene_t *)`.
   - Delete all `mesh_id`-range guessing and `pad0` bit-unpacking dispatch logic from `nd_seven_gl_billboard.c`.
2. **Decompose God Files into Single-Responsibility Units** (target: every `.c` file `< 1,600` lines):
   - Split `mods/nd/seven/nd_seven_gl_billboard.c` (2,545 L) →
     - `nd_seven_gl_mesh3d.c` (1,147 L: LOD 0/1 instanced draw + tree shadow pass + mobs)
     - `nd_seven_gl_sprite.c` (1,264 L: 2D sprites & particles + scene dispatch)
   - Split `mods/nd/seven/nd_seven_gl.c` (4,433 L → 3,365 L after Phases 2 & 4) →
     - `nd_seven_gl_core.c` (1,364 L: context, UBO, static grids, async asset drain, sky/frame lifecycle)
     - `nd_seven_gl_pipes.c` (958 L: parallel shader compile, linkers, pipeline prewarm)
     - `nd_seven_gl_terrain.c` (1,052 L: terrain chunk VBO/tex cache, water, terrain shadows)
   - Split `mods/nd/seven/nd_seven_gl_math.c` (3,095 L) →
     - `nd_seven_camera_math.c` (677 L: torus frame, MVP, temporal reprojection, height bake)
     - `nd_seven_noise_lut.c` (450 L: 2D/3D Perlin/Worley LUT bakers)
     - `nd_seven_horizon.c` (581 L: horizon ring sampling & sky visibility)
     - `nd_seven_env_eval.c` (1,405 L: celestial dirs, tide/swash, lamb wake, CPU shader-parity evaluators)
   - Trim `mods/nd/seven/nd_seven_gl_occ.c` (1,685 L → 1,068 L, moving CSM/weather-rings/horizon GPU targets into `nd_seven_gl_clouds.c`, 1,076 L).
   - Trim `mods/nd/seven/nd_seven.c` (5,884 L → 941 L via `nd_seven_world_cull.c`, `nd_seven_customizer.c`, `nd_seven_meadow.c`, `nd_seven_scene_build.c`, `nd_seven_flora_emit.c`).
3. **Retire Unused 2D Pixel-Art Tree Sprites on WebGL2 Path**:
   - Skipped CPU 2D atlas software rasterization (`nd_seven_obj_rect` / `nd_seven_plant_has_normal`) whenever an object resolves to a 3D mesh template (`nd_seven_obj_mesh3d_id() != ND_MESH3D_NONE`), keeping 2D software fallback & unit-test entrypoints intact.

#### 5.2 Standalone Unit Tests (Write & Pass FIRST — Rule 9)
- `tests/unit/test_nd_seven_scene.c`: Validates scene packet assembly, zero `lam_billboard_gpu_t` leakage for 3D items, deterministic sort order, and budget caps.
- `tests/unit/test_nd_seven_camera_math.c`: Validates torus-frame / MVP / reprojection / Bayer subpixel / Everest relative height-bake invariants across split math units.
- Permanent architecture guard in `scripts/check-seven-architecture.sh` wired into `Makefile` `boundary-check`:
  - Zero `nd_field_sample` / `nd_cover_eval` / `ndw_tile_objects` in `nd_seven_gl*.c`.
  - Zero synchronous `glGetProgramParameter(..., GL_LINK_STATUS)` without prior `GL_COMPLETION_STATUS_KHR` check.
  - Zero references to deleted legacy files/symbols (`plant_build_lod2.h`, `far_tree_pipe`, `nd_seven_plant_cache_acquire`, etc.).
  - Zero `lam_billboard_gpu_t` / `pad0` in `nd_seven_gl_mesh3d.c`.
  - All non-shader `.c` files in `mods/nd/seven/` `<= 1,600` lines.

#### 5.3 Verification Gate
- Tier 0 + Tier 1: `make test-fast`, `make -C mods/nd`, `make test-mod MOD=nd`, `make site-wasm`, `sh scripts/check-seven-architecture.sh`.

---

### Phase 6 — Automated Hardware WebGL2 Visual, Boot & Performance Regression Gate — ✅ DONE
**Goal**: Lock in every architectural win permanently so regressions in boot pop-in, LOD seams, draw calls, or shader stalls can never silently creep back in.

> **Completed**:
> - **Engine Read-Only Telemetry & Deterministic Freeze**: Added `nd_seven_gl_telemetry_t` (`nd_seven_gl.h`, `nd_seven_gl_{core,mesh3d,impostor,grass,occ,pipes}.c`), `nd_seven_get_telemetry()`, deterministic `freeze_time` (`nd_seven_motion.{h,c}` + `nd_seven_scene_build.c` frozen `mob_dt`), pure-C UX telemetry attribute exposure (`mods/nd/nd.c`, `mods/nd/ux/{nd_ui_internal.h,nd_state_io.c,nd_ui.c,nd_shell_ui.cx,.cx.c}`, zero site-specific JS), and standalone TDD unit suite `tests/unit/test_nd_seven_telemetry.c` + `run-test-nd-seven-telemetry.sh` (wired into `GRAPHICS_UNIT_SCRIPTS`).
> - **Real Boot-Speed & Zero-Pop-In Engine Wins Caught & Fixed by the Gate**:
>   - Deferred non-critical Tier-B worker jobs (`ND_JOB_CLOUD_SHAPE3D_LUT` + `16× ND_JOB_MOB_ATLAS_TILE`) to `gl_submit_post_boot_jobs()` post-curtain and scheduled Frame-1 boot jobs Longest-Processing-Time-First (`gl_submit_boot_jobs`: foliage/bark/grass/terrain atlases → noise LUTs → 8 small mesh3d batches), eliminating the ~430 ms foliage-atlas tail straggler and cutting boot from `6,813 ms` → **`756.6 ms`** (`1,041.4 ms` even on empty-profile driver warmup).
>   - Added view-cone-culled progressive synchronous prewarm (`seven_prewarm_terrain_boot` in `nd_seven.c`) + gated `ND_BOOT_TERRAIN_INIT` on zero `AR_NODE_FLAG_DEFERRED` near leaves, lifting Frame 1 vs `t = 2,000 ms` SSIM from `96.12%` → **`99.641%`** (zero pop-in).
>   - Exported `AXIL_ND_ART` in `start.sh` and `scripts/run-with-server.sh`.
> - **Automated Hardware WebGL2 Regression Gate (`tests/e2e/nd-seven-regression.mjs` + `make test-seven-regression`)**: Spawns an isolated ephemeral `axil` server on a free port with a temp DB copy, auto-detects hardware WebGL2 (`ANGLE Intel Mesa ADL GT2, OpenGL 4.6, KHR_parallel_shader_compile`), isolates `localStorage`/`sessionStorage` per tab, and verifies all 3 gates:
>   - **Gate 1 (Boot & Zero Pop-In)**: `boot_ms = 756.6 ms` (`nav→curtain = 936 ms`), `curtain = 1`, `terr = 16`, `m3d = 509`, `imp = 7,624`, `grass = 16`, **`SSIM = 99.641%`** (`veg-band = 99.614%`), `31/31` plant icons HTTP 200, `0` HTTP 404s, `0` console/page/WebGL errors.
>   - **Gate 2 (6-Viewpoint Multi-Altitude LOD Seam Suite)**: 6/6 PASS (`01_default`, `02_low_oblique` `lod0→1=19.9 / lod1→2=12.7`, `03_mid_oblique` `lod0→1=33.1 / lod1→2=26.7`, `04_high_altitude`, `05_shoreline`, `06_sunset_backlight`).
>   - **Gate 3 (Performance & Draw-Call Budgets)**: `boot = 756.6 ms < 1,500 ms`, `median_frame = 13.34 ms < 16.6 ms`, `median_raf = 16.66 ms` (60 FPS), `veg_passes = 4/6`, `imp_draws = 1/2`.

#### 6.1 Harness & Assertions (`tests/e2e/nd-seven-regression.mjs` / existing Playwright harness)
1. **Frame-1 Boot Completeness Test**:
   - Capture the **very first rendered frame** after curtain lift (`t = 0 ms`) and again at `t = 2,000 ms`.
   - Assert via readback telemetry + image diff:
     - `boot.curtain_lifted == 1`
     - `mesh3d_instances > 0`, `impostor_instances > 0`, `grass_chunks > 0`, `terrain_chunks > 0` on Frame 1.
     - Structural image similarity between Frame 1 and `t = 2,000 ms` (with paused wind/camera) is **> 99%** (proving zero post-reveal tree pop-in!).
   - Assert **zero HTTP 404s** (verifies all HUD entity icons and assets load cleanly).
   - Assert **zero WebGL console errors/warnings**.
2. **Multi-Altitude LOD Seam Suite**:
   - Capture standardized camera viewpoints: ground (`01_default`), low oblique, mid oblique (`09_z0.026_oblique`), high altitude, shoreline, and sunset backlight.
   - Measure color delta across LOD 0 → LOD 1 → LOD 2 (impostor) bands to catch any future shading/fog divergence.
3. **Performance & Memory Budget Gates**:
   - Steady-state frame time `< 16.6 ms` (60 FPS target on desktop GPU).
   - Total vegetation draw calls: `<= 6` (LOD 0 opaque + alpha, LOD 1 opaque + alpha, Impostor single instanced pass, Grass instanced pass).
   - Cold boot-to-curtain-lift time: `< 1,500 ms` (parallel shader compile + budgeted worker drain + ~3 ms GPU impostor bake).

---

## 5. Explicit Deletion Ledger

Code we are **explicitly deleting** (not commenting out, not hiding behind `#ifdef`):

| Target | Location | Est. Lines Removed | Replaced By | Status |
|---|---|---:|---|---|
| Synthetic pentagonal mushroom LOD builder | `external/nd-plant/include/nd/plant_build_lod2.h` | -1,091 | Phase 3 GPU Octahedral Impostors | ✅ DONE (Phase 3) |
| LOD 2/3/4/5 proxy mesh tables & builders | `mods/nd/seven/nd_seven_mesh3d.c`, `plant_build_woody.h` | -600 | LOD 0 + LOD 1 + GPU Impostors | ✅ DONE (Phase 3) |
| `gl_far_tree_get_or_build_chunk` / `far_tree_cache` / `gl_far_tree_pick_species` | `mods/nd/seven/nd_seven_gl.c`, `nd_seven_gl_internal.h` | -650 | `nd_flora_world` + thin `nd_seven_gl_submit_far_trees` | ✅ DONE (Phase 2) |
| `far_tree_pipe` shader (`s_parts_vs/fs_far_tree`) | `nd_seven_gl.c`, `nd_seven_gl_shaders_entities.c` | -300 | `nd_seven_gl_impostor.c` | ✅ DONE (Phase 3) |
| 8×8 scenery cache (`s_block_bb_cache` + `seven_emit_homogeneous_scenery`) | `mods/nd/seven/nd_seven.c` | -900 | `nd_flora_world` (`FAR_CANOPY` + `MID_CANOPY`) | ✅ DONE (Phase 2) |
| 5 duplicate flora passes (`s_flora_blk_cache`/`s_flora_blk_arena`) | `mods/nd/seven/nd_seven.c` | -1,100 | `nd_flora_world` (`UNDERSTORY` + `MEADOW`) | ✅ DONE (Phase 2) |
| Dead dynamic LRU plant cache (`nd_seven_plant_cache_acquire`, 11.7 MB VBO/IBO) | `nd_seven_atlas_draw.c`, `nd_seven_mesh3d.h`, `nd_seven_gl.c`, `nd_seven_jobs.c` | -250 | Static LOD 0/1 atlas + GPU Impostor | ✅ DONE (Phase 2) |
| Crossed-card ±28° legacy 2D tree fallback | `mods/nd/seven/nd_seven_gl_billboard.c` | -64 | Always-ready LOD 0/1 + Impostors | ✅ DONE (Phase 2) |
| 1-shader/frame drip-feed (`poll_tier_b_pipelines` for essential pipes) | `mods/nd/seven/nd_seven_gl.c` | -250 | Parallel Tier-A `KHR_parallel_shader_compile` boot | ✅ DONE (Phase 1) |
| Duplicated `s_spots[16][2]` & scattered biome RGB switches | `nd_seven.c`, `nd_seven_ground.c`, `nd_seven_veg.h`, `nd_seven_gl_shaders.c` | -400 | `nd_room_objects.c` + `nd_biome_table.h` | ✅ DONE (Phase 4) |
| 36 orphan / duplicate plant icon directories | `external/nd-plant/art/plant/*`, `htdocs/nd/art/plant/*` | -36 dirs | Canonical 31-species `tools/bake-plant-icons.c` (`make plant-art`) | ✅ DONE (Phase 4) |
| Monolithic god files (`nd_seven_gl.c`, `nd_seven_gl_billboard.c`, `nd_seven_gl_math.c`) & `lam_billboard_gpu_t` 3D multiplexing | `mods/nd/seven/` | 3 monoliths deleted | `nd_seven_scene.h/.c` + 13 focused `< 1,520 L` domain units | ✅ DONE (Phase 5) |

**Net Projection**: Even after adding `nd_seven_boot`, `nd_flora_world`, `nd_seven_gl_impostor`, `nd_seven_scene`, and standalone unit tests, total `mods/nd/seven/` + `external/nd-plant/` code drops by **~4,000–6,000 net lines** while eliminating every multi-source-of-truth bug and cutting mesh/shader memory in half.

---

## 6. Success Metrics Summary

| Metric | Baseline (`83e118c`) | Final Measured (Post Phase 6, Hardware Intel ADL GT2) | Target |
|---|---|---|---|
| Frame-1 trees visible on curtain lift | **0%** (17+ frames drip-feed + cache poisoning) | **100%** — **`99.641%` SSIM** (Frame 1 vs `t = 2,000 ms`, `m3d=509`, `imp=7,624`, `grass=16`, `terr=16`) | **100%** (`> 99%` SSIM) |
| Cold boot-to-curtain-lift time | Unbounded drip-feed (`> 6,800 ms`) | **`756.6 ms`** warm GPU cache (`936 ms` nav→curtain; `1,041.4 ms` empty-profile warmup) | **`< 1,500 ms`** |
| Steady-state frame time & draw calls | Unbudgeted | **`13.34 ms`** median CPU+GL (`16.66 ms` rAF / 60 FPS), **`veg_passes = 4/6`**, **`imp_draws = 1/2`** | **`< 16.6 ms`**, `<= 6` veg, `<= 2` imp |
| Independent vegetation placement engines | **5 active + 2 dead** | **1** (`nd_flora_world` including grass, ✅ Phase 2 + Phase 4A) | **1** (`nd_flora_world`, `Far ⊂ Mid ⊂ Near`) |
| `nd_field_sample` / `nd_cover_eval` / `ndw_tile_objects` in GL backend | Scattered across grass, far-trees, horizon | **0** code calls in `nd_seven_gl*.c` (✅ Phase 2 + Phase 4A + Phase 5F guard) | **0** (strict Layer 1 vs Layer 3 boundary) |
| Plant LOD tiers & template count | 6 mesh tiers (551 templates / 722k verts) + mushroom domes | **2 real 3D mesh tiers (LOD 0 + LOD 1, 0 mushroom domes) + 1 GPU Octahedral Impostor** (✅ Phase 3) | **2 mesh tiers + 1 GPU Octahedral Impostor** |
| Mid → Far lighting/color seam | Flat teal `far_tree_pipe` vs textured `mesh3d_pipe` | **0** — unified `impostor_pipe` (`02_low_oblique dRGB = 19.9 / 12.7`, `03_mid_oblique = 33.1 / 26.7`) | **0** (shared PBR + atmosphere shader) |
| Foreground trunk/foliage Bayer checkerboard | Visible in `01_default.png` | **0** — IGN dither + tightened `camNearAlpha < 36 wu` & `sightAlpha < 18 wu` (✅ Phase 3) | **0** (tight lens fade + IGN) |
| HUD plant icon coverage (`ND_PLANT_MAX = 31`) | 21/31 present, **10 missing (404)**, 36 orphans | **31/31 (100%)**, 248 deterministic PNGs, **0 orphans, 0 HTTP 404s** (✅ Phase 4D + Gate 1) | **31/31 (100%)**, 0 orphans, 0 404s |
| Largest non-shader `.c` file in `mods/nd/seven/` | `5,884 L` (`nd_seven.c`), `4,433 L` (`nd_seven_gl.c`) | **`1,516 L`** (`nd_seven_motion.c`; `nd_seven.c` **1,115 L**, all non-shader units `<= 1,600 L`) | **`<= 1,600 L`** per file (enforced by CI guard) |
| Automated standalone unit + hardware E2E gates | Partial (`worker_parity`, `seven_render`) | `test_nd_seven_boot`, `test_nd_flora_world`, `test_nd_impostor_math`, `test_nd_biome_table`, `test_nd_room_objects`, `run-test-nd-plant-art-parity`, `test_nd_seven_scene`, `test_nd_seven_camera_math`, `test_nd_seven_telemetry`, **`make test-seven-regression`** | **Every abstraction unit-tested + hardware WebGL2 gate** |

---

## 7. Recommended Execution Order & Next Step

Execute strictly in sequence **Phase 1 → Phase 2 → Phase 3 → Phase 4 → Phase 5 → Phase 6**. Each phase directly unblocks and simplifies the next:

- ✅ **Phase 1 (`2b74a32`)** — DONE: Instant full-world Frame 1 + parallel Tier-A shaders + B3 cache-poisoning fix.
- ✅ **Phase 2 (`dd857ed`)** — DONE: Single canonical `nd_flora_world` placement engine with strict `Far ⊂ Mid ⊂ Near` invariance, `ND_JOB_FLORA_CHUNK` worker parity, and deletion of 5 legacy flora systems + dead plant cache + crossed-card fallback.
- ✅ **Phase 3 (`fd26ea6`, `external/nd-plant@bb08da1`)** — DONE: Deleted `plant_build_lod2.h` (-1,091 L) and LOD 2..5 proxy meshes, deleted `far_tree_pipe`, added pure-C octahedral math (`nd_seven_impostor_math.c` + `test_nd_impostor_math`), unified GPU-baked hemi-octahedral impostors (`nd_seven_gl_impostor.c`, single mid+far pass gated behind `ND_BOOT_IMPOSTOR_ATLAS`), and replaced 4×4 Bayer dithering with IGN + tightened foreground cutaways.
- ✅ **Phase 4 (`544847e`, `external/nd-plant@0ff9659`)** — DONE: Extracted GPU grass generation into `nd_flora_world.c` + thin GPU `nd_seven_gl_grass.c` (0 world-gen calls in `nd_seven_gl*.c`), unified 19-biome C/GLSL palette into `nd_biome_table.h`, deduplicated `s_spots[16][2]` + cached `ndw_tile_objects()` into `nd_room_objects.c`, and achieved 31/31 (100%, 0 orphans) HUD plant-icon parity via `tools/bake-plant-icons.c` (`make plant-art`).
- ✅ **Phase 5 (`e5bfc9d`)** — DONE: Typed `nd_seven_scene_t` frame packet + `nd_seven_gl_submit_scene()`, zero `lam_billboard_gpu_t`/`pad0` in `nd_seven_gl_mesh3d.c`, full god-file decomposition (`nd_seven_gl.c`, `nd_seven_gl_billboard.c`, `nd_seven_gl_math.c` deleted; `nd_seven.c` trimmed to 941 L; all 32 non-shader `.c` files `<= 1,516 L`), 2D atlas bake skipped for 3D meshes, standalone TDD suites `test_nd_seven_scene` + `test_nd_seven_camera_math`, and permanent `scripts/check-seven-architecture.sh` CI guard.
- ✅ **Phase 6** — DONE: Read-only engine telemetry (`nd_seven_gl_telemetry_t`, `test_nd_seven_telemetry`), deterministic `freeze_time`, LPT boot job scheduling + view-cone near-terrain prewarm (`756.6 ms` warm boot, `99.641%` Frame-1 SSIM, `13.34 ms` median frame / 60 FPS), and permanent automated hardware WebGL2 regression gate (`tests/e2e/nd-seven-regression.mjs` + `make test-seven-regression`).
- ➡️ **Final Cleanup (Pending User Manual Sign-Off)**: Retained `ALL_OF_IT.md` until the user manually tests `/nd?stage=seven` in the browser and confirms validation, then delete `ALL_OF_IT.md` from the repository.
