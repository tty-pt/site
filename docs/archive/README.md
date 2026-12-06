# Documentation Archive (`docs/archive/`)

This directory houses completed historical design journals, point-in-time forensic audits, completed release wave plans, and internal tooling specifications. These files are preserved for historical provenance and in-code section citations (such as `ST.md §27`), but are no longer active specifications.

## Contents

### Completed Architecture & Security Journals
- **[`ST.md`](./ST.md)**: Spacetime: worlds, regions, delegation and runtime ND modules (171 KB). Cited in `external/nd-region`, `external/nd-bus`, `external/nd-obj`, `external/nd-session`.
- **[`NO_WIZ.md`](./NO_WIZ.md)**: Dropping `EF_WIZARD` in favor of region ownership. Cited in `external/nd-speech`.
- **[`FIX.md`](./FIX.md)**: Completed security bugfix record for PTY descriptor lifecycle and disconnect hook (2026-10-03).
- **[`SAFE_SH.md`](./SAFE_SH.md)**: Fail-closed terminal access across axil modules (Phase A verified 2026-10-06).

### Historical Audits & Past Release Waves (`docs/archive/audits/`)
- `BUILD_PORTABILITY_AND_ENCAPSULATION_AUDIT.md`: Pre-v1.2.0 linker and search path audit (Nov 2).
- `BUILD_PORTABILITY_AND_ENCAPSULATION_REMEDIATION_ROADMAP.md`: Pre-v1.2.0 remediation roadmap.
- `COMPREHENSIVE_ARCHITECTURAL_AUDIT_AND_NEXT_STEPS.md`: Audit following quests 1xJZan - 1xJngo (Oct 22).
- `NEVERDARK_ARCHITECTURAL_REVIEW.md`: Diff review for commits `bf0ebf2..14da0fa` (Oct 21).
- `NEVERDARK_TENANT_MODULE_ARCHITECTURAL_AUDIT.md`: Audit of 27 tenant modules (Oct 22).
- `RELEASE_PLAN.md` & `RELEASES_PLAN.md`: Release Wave 2026.10 planning documents (landed in v1.2.0/v1.2.1).

### Completed Platform Roadmaps & Recovery Records (`docs/archive/`)
- **[`CODEBASE_IMPROVEMENT_ROADMAP.md`](./CODEBASE_IMPROVEMENT_ROADMAP.md)**: Completed P0–P5 codebase improvement roadmap (asset sync, WASM size/caching, `bud_arena`, Seven extraction, repo hygiene).
- **[`ADVANCED_GIT_RECOVERY.md`](./ADVANCED_GIT_RECOVERY.md)**: Historical `git fsck`/reflog recovery post-mortem & playbook (live skill: `.agents/skills/advanced-git-recovery/SKILL.md`).

### Completed NeverDark Roadmaps & Plans (`docs/archive/neverdark/`)
- **[`ND_PERFORMANCE_ROADMAP.md`](./neverdark/ND_PERFORMANCE_ROADMAP.md)**: Completed P0–P6 performance roadmap & benchmark baseline (canonical arch reference: `docs/neverdark/OPTIMIZATION.md`).
- **[`TERRAIN_ROADMAP.md`](./neverdark/TERRAIN_ROADMAP.md)**: Completed Phases 1–6 3D terrain/cavern foundation; superseded by `docs/neverdark/PHOTOREAL_TERRAIN_ROADMAP.md`.
- **[`ND_INTERACTIVITY_AND_LOD_PLAN.md`](./neverdark/ND_INTERACTIVITY_AND_LOD_PLAN.md)**: Completed Phases 1–4 (`apps/nd-native`, progressive shaders, `s_seven_wq` multithreading, CDLOD geomorphing).
- **[`CREATURE_NEXTGEN_PLAN.md`](./neverdark/CREATURE_NEXTGEN_PLAN.md)**: Completed Phases 1–5 + V2 procedural creatures (`nd-mob` v1.1.0 & `nd-mob-gl` v0.1.0; canonical ref: `docs/neverdark/CREATURES.md`).
- **[`REALISM_MOB.md`](./neverdark/REALISM_MOB.md)**: Completed Pillars A–E procedural realism (volumetric shell fur, anatomy, 2048 PBR atlas, 2-bone slope IK; canonical ref: `docs/neverdark/CREATURES.md`).
- **[`NEXT_GEN_ND_ARCHITECTURE.md`](./neverdark/NEXT_GEN_ND_ARCHITECTURE.md)**: Completed single-socket WS, BCP meta, `nd_scene`, and SSR hydration architecture (`docs/neverdark/ND-VIEWPORTS.md`).

### Completed WASM & Web HAL Plans (`docs/archive/wasm/`)
- **[`WEB_HAL_IMPLEMENTATION_PLAN.md`](./wasm/WEB_HAL_IMPLEMENTATION_PLAN.md)**: Completed Web HAL rollout roadmap (canonical spec: `docs/wasm/WEB_HAL_SPECIFICATION.md`).
- **[`NEXT_GEN_WASM_ARCHITECTURAL_PLAN.md`](./wasm/NEXT_GEN_WASM_ARCHITECTURAL_PLAN.md)**: Completed colocated capability bridges & `libcorm`/`libxylem` WASM adapter plan.

### Intermediate Task Handoffs (`docs/archive/handoffs/`)
- `handoff-field-chunk-architecture.md`: Working notes from procedural field overhaul (Nov 6).
- `handoff-recursive-noise-water.md`: Working notes from procedural worldgen pass (Nov 6).
- `handoff-water-realism.md`: Superseded water-realism task handoff (implemented in `mods/nd/seven/nd_seven_gl_shaders_water.c`; canonical spec: `docs/neverdark/WATER_REQUIREMENTS.md`).
- `water-realism-design.md`: Working design scratchpad for Seven water (Nov 6).


### Archived Root Design & Asset Notes
- **[`GAME_IDEA.md`](./GAME_IDEA.md)**: NeverDark universe & programmable world design notes.
- **[`IMPROVE.md`](./IMPROVE.md)**: Historical terrain, geology, hydrology & biome vegetation specification draft.
- **[`PROMPT.md`](./PROMPT.md)**: Botanical sprite & normal-map generation prompt specification.
- **[`LINKEDIN_POST.txt`](./LINKEDIN_POST.txt)**: Historical social post draft.

### Extension Rebuild & Tooling History
- **`pi-quest/`**: `HIGH_LEVEL.md`, `REBUILD_PLAN.md`, `THIS.md`, `FIX_ORDER.md`, and `issues/` (60 issue specs from early September).
- **`pi-mm/`**: `mm-plan/` (12-phase planning files from September) and `RUNNING.md`.
- **`skills/run-workflow/SKILL.md`**: Relocated non-project harness workflow skill formerly at root `skills/system/run-workflow/SKILL.md` (active project skills live strictly under `.agents/skills/`).
