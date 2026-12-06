# NeverDark & Seven 3D Engine Documentation Hub (`docs/neverdark/`)

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `mods/nd/**`, `external/axil-nd/**`, `external/nd-*`, `external/lib{chaff,areole,corolla,islet,lamina}` · **Owner of:** Canonical index of NeverDark engine, Seven renderer, worldgen, optics, creatures, and protocol docs

For module-level API details, also see [`mods/nd/README.md`](../../mods/nd/README.md) and [`external/axil-nd/README.md`](../../external/axil-nd/README.md).

---

## 1. Active Roadmaps & Open Specs (`PARTIAL`)

| Document | Status | Owner of |
|---|---|---|
| [`PHOTOREAL_TERRAIN_ROADMAP.md`](PHOTOREAL_TERRAIN_ROADMAP.md) | `PARTIAL` | **Active terrain roadmap** — Phases 0–2 complete (`45 wu/m` metric scale, horizon shadows, geological provinces); Phases 3–8 planned (pairs with [`TERRAIN.md`](../../TERRAIN.md)) |
| [`AXIL_ND_MCP_BCP_IMPROVEMENT_SPEC.md`](AXIL_ND_MCP_BCP_IMPROVEMENT_SPEC.md) | `PARTIAL` | MCP/BCP protocol modernization (`ND_BCP_CHANNEL_DEF` & `nd_bcp_reader_t` landed; `ND_BCP_ACTION_INVOKE` pending) |

---

## 2. Canonical Reference (`ACTIVE`)

### Core Engine, Viewports, Persistence & Deployment
| Document | Owner of |
|---|---|
| [`25D.md`](25D.md) | Seven 2.5D/3D continuous heightfield renderer, diorama camera & billboard anchors |
| [`ND-VIEWPORTS.md`](ND-VIEWPORTS.md) | Pluggable viewports: ANSI TTY, 2D Lamina tilemap & 3D WebGL Seven |
| [`ND-PERSISTENCE-LIFECYCLE.md`](ND-PERSISTENCE-LIFECYCLE.md) | Entity mutation lifecycle & `libcorm` DB consistency |
| [`NEVERDARK_FULL_UNIVERSE_DEPLOYMENT.md`](NEVERDARK_FULL_UNIVERSE_DEPLOYMENT.md) | Single-port deployment, universe seeder & E2E harness |
| [`AOT_GAME_CONTENTS_ANALYSIS.md`](AOT_GAME_CONTENTS_ANALYSIS.md) | Ahead-of-Time vs. on-room-entry content materialization trade-offs |
| [`SEVEN_WAYS_COLLISION_ANALYSIS.md`](SEVEN_WAYS_COLLISION_ANALYSIS.md) | 2.5D obstacle modeling & walkability collision analysis |

### Planetary Math, Noise, Terrain & LOD
| Document | Owner of |
|---|---|
| [`WORLD_MATH.md`](WORLD_MATH.md) | `libcorolla` 2-manifolds, 3D Keplerian orbits, insolation, 19-biome climate & hydrology |
| [`RECUR_NOISE.md`](RECUR_NOISE.md) | Recursive integer noise math (`external/libchaff`, formerly `libnoise`) |
| [`MULTI_SCALE_NOISE_AND_GPU_ARCHITECTURE.md`](MULTI_SCALE_NOISE_AND_GPU_ARCHITECTURE.md) | Multi-scale noise, client GPU acceleration & server zero-OpenGL invariant |
| [`LOD_ELEVATION_RECURSIVE_NOISE_ANALYSIS.md`](LOD_ELEVATION_RECURSIVE_NOISE_ANALYSIS.md) | LOD elevation growth & recursive noise octave blending analysis |
| [`ANALYSIS_TERRAIN_CHUNKS_LOD_STRATOSPHERE.md`](ANALYSIS_TERRAIN_CHUNKS_LOD_STRATOSPHERE.md) | Chunk merging, `libareole` quadtree culling & stratosphere camera |

### Water, Shorelines, Clouds, Occlusion, Optimization & Creatures
| Document | Owner of |
|---|---|
| [`WATER_REQUIREMENTS.md`](WATER_REQUIREMENTS.md) | **Authoritative water optics spec** — Beer-Lambert absorption, Fresnel, caustics & refraction |
| [`SHORE.md`](SHORE.md) | Seamless shoreline & continuous bathymetry ("chunks can't disagree" contract) |
| [`GUIDE_BILLBOARD_SHALLOW_WATER_OPTICS.md`](GUIDE_BILLBOARD_SHALLOW_WATER_OPTICS.md) | Shallow water optical extinction calibration for billboards |
| [`VOLUMETRIC_CLOUDS_AND_4D_NOISE.md`](VOLUMETRIC_CLOUDS_AND_4D_NOISE.md) | 4D spatiotemporal noise & wind-coupled 3-deck volumetric clouds |
| [`OCCLUSION.md`](OCCLUSION.md) | 3D planetary, ridge-line, cloud-shell & secondary body occlusion (`nd_seven_gl_occ.c` & `libareole`) |
| [`OPTIMIZATION.md`](OPTIMIZATION.md) | GPU instancing, draw-call collapse & `stl_wq_t` async workqueue architecture |
| [`CREATURES.md`](CREATURES.md) | **Authoritative procedural 3D creature architecture** (`nd-mob` / `nd-mob-gl`) |

---

## 3. Archive / Completed NeverDark Roadmaps & Handoffs

Preserved verbatim under [`docs/archive/`](../archive/README.md) with zero information loss:

| Document | Status | Replaced / Summarized By |
|---|---|---|
| [`archive/neverdark/ND_PERFORMANCE_ROADMAP.md`](../archive/neverdark/ND_PERFORMANCE_ROADMAP.md) | `COMPLETED` | Phases P0–P6 benchmarks & completed perf engineering record (`OPTIMIZATION.md`) |
| [`archive/neverdark/TERRAIN_ROADMAP.md`](../archive/neverdark/TERRAIN_ROADMAP.md) | `SUPERSEDED` | Superseded by [`PHOTOREAL_TERRAIN_ROADMAP.md`](PHOTOREAL_TERRAIN_ROADMAP.md) |
| [`archive/neverdark/ND_INTERACTIVITY_AND_LOD_PLAN.md`](../archive/neverdark/ND_INTERACTIVITY_AND_LOD_PLAN.md) | `COMPLETED` | Phases 1–4 landed (`nd-native`, progressive shaders, `s_seven_wq`, CDLOD geomorphing) |
| [`archive/neverdark/CREATURE_NEXTGEN_PLAN.md`](../archive/neverdark/CREATURE_NEXTGEN_PLAN.md) | `COMPLETED` | All 5 phases + V2 landed in `nd-mob` v1.1.0 & `nd-mob-gl` v0.1.0 ([`CREATURES.md`](CREATURES.md)) |
| [`archive/neverdark/REALISM_MOB.md`](../archive/neverdark/REALISM_MOB.md) | `COMPLETED` | Pillars A–E landed in `nd-mob` v1.1.0 & `nd-mob-gl` v0.1.0 ([`CREATURES.md`](CREATURES.md)) |
| [`archive/neverdark/NEXT_GEN_ND_ARCHITECTURE.md`](../archive/neverdark/NEXT_GEN_ND_ARCHITECTURE.md) | `COMPLETED` | Single-socket WS, BCP meta, `nd_scene`, SSR hydration shipped ([`ND-VIEWPORTS.md`](ND-VIEWPORTS.md)) |
| [`ALL_OF_IT.md`](../../ALL_OF_IT.md) | `COMPLETED` | Seven consolidation & realism Phases 1–6 landed (retained at root pending user manual validation) |
| [`archive/handoffs/handoff-water-realism.md`](../archive/handoffs/handoff-water-realism.md) | `SUPERSEDED` | Superseded by [`WATER_REQUIREMENTS.md`](WATER_REQUIREMENTS.md) |
| [`archive/ST.md`](../archive/ST.md) & [`archive/NO_WIZ.md`](../archive/NO_WIZ.md) | `ARCHIVED` | Historical Spacetime & region-ownership design journals (cited in `external/nd-*`) |
