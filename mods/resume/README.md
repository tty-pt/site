# `mods/resume` — Isomorphic Semantic & Lexical Resume Search Demo

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `mods/resume/**` · **Owner of:** `/resume` isomorphic SSR + WASM candidate search module

## Purpose

`mods/resume` mounts the `/resume` (and `/resume/`) showcase page on the main site: a pure-C isomorphic SSR + WASM interactive candidate search UI supporting **Hybrid**, **Semantic**, and **Lexical** ranking modes, minimum experience filtering, and browser-local custom resume entries (with full No-JS GET query-string parity).

## Architecture & Files

- [`resume.c`](resume.c) — Native Axil/XY module (`xy_load("./mods/common/common")`). Handles `GET:/resume` and `GET:/resume/`, parses `QUERY_STRING` via `resume_apply_qs()`, serializes `bud-state` JSON via `resume_state_to_json()`, and renders the initial `#bud-root` tree with `resume_ui_render()` inside a `bud_arena`.
- [`ux/resume_core.h`](ux/resume_core.h) / [`ux/resume_core.c`](ux/resume_core.c) — Pure-C domain model (`resume_ctx_t`, `resume_entry_t`, `resume_hit_t`, `RESUME_MAX_ENTRIES=24`, `RESUME_VEC_DIM=64`), default seeded profiles (`resume_ctx_seed_defaults`), hybrid/semantic/lexical scoring (`resume_search_run`), query-string parsing (`resume_apply_qs`), and JSON round-trip (`resume_state_to_json` / `resume_state_from_json`).
- [`ux/resume_ui.h`](ux/resume_ui.h) / [`ux/resume_ui.c`](ux/resume_ui.c) — Pure-C isomorphic Bud view renderer shared verbatim by native SSR and browser WASM.
- [`ux/resume_fe.c`](ux/resume_fe.c) — WASM frontend module entry compiled into `htdocs/resume.wasm` alongside `mods/common/site_wasm_app.c`.
- [`htdocs/resume.css`](htdocs/resume.css) — Module stylesheet served at `/resume.css`.
- [`Makefile`](Makefile) — Dual-compiles `resume.so` (native SSR) and `$(WASM_PATH)/resume.wasm` (WASM) via `../../build.mk`.

## Build & Tier 0 Verification

```sh
make -C mods/resume
(cd mods/resume && ./test.sh)
```

`test.sh` compiles and runs a standalone C unit + SSR hydration test covering hybrid search, semantic concept matching, experience filtering, custom entry insertion via query string, JSON round-trip, and `#bud-root` / `data-slot` / `data-action` / `data-bud-on` SSR markup invariants.

> Note: The full PDF ingestion & `axil-auren` vector-backed service (`axil-resume-search`) is a separate proprietary Axil module documented in [`docs/SIBLING_REPOS.md`](../../docs/SIBLING_REPOS.md).
