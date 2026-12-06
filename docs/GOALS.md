# Goals — architecture invariants

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `mods/**`, `external/**`, `htdocs/**` · **Owner of:** Core architecture invariants and pre-merge checklists

> What the architecture *wants* to be. Read `docs/OVERVIEW.md` first,
> then this file, then `docs/ARCHITECTURE.md` / `docs/DESIGN.md`.
> Every other doc assumes these invariants.

All architectural boundaries and invariants are actively enforced by CI and `make boundary-check`.

No-JS must always work. hyle stays framework-neutral. Client enhancement
is optional, additive, and framework-paired (bud↔WASM). SSR markup +
the hyle query API are the only cross-framework interface.

## 1. Module encapsulation — maximally independent

### 1.1 The goal

Each `mods/*` is a thin composition layer over the libraries. Modules
know as little about each other as possible. Adding a module, field,
or page does not require editing another module.

`core → common → source → index → {poem,song,gig,grp}` is a
convention, not a monolith. `core` loads only foundations (`common` +
`source`); every other edge is explicit via `xy_load()` in the module's
own `xy_install()` — maximally independent means an explicit DAG, not
zero edges.

### 1.2 Rules

1. **XY is the only cross-`.so` interface.** A module exposes
   capability via two headers (`M-types.h` for shared types, `M.h` for
   unconditional `XY_DECL`s without guard macros; `XY_IMPL` in owner, which
   never includes `M.h`; `ARCHITECTURE.md:§5`). Callers just
   call the function. Never `extern` a cross-`.so` symbol, never
   `#include "*.c"` from another module except the sanctioned
   C-isomorphic case (`CONVENTIONS` / `docs/wasm/WEB_HAL_SPECIFICATION.md`
   `detail.c` including `site_ui.c`) — and even there, keep the
   boundary explicit.
2. **Static by default.** Non-static symbols are `XY_IMPL`'d API or
   documented exceptions (`DESIGN.md:§5`).
3. **Own your `var/<you>`; delegate the rest.** Path helpers live in
   `mods/common/common_storage.c` (`item_path_build_root`,
   `module_path_build`, `build_owner_path`). Route handlers pass module names
   to `with_module_item_access`; they never hardcode `"var/<mod>"` or touch a
   sibling dataset's directory. `source` owns scanning and persistence layout;
   others call it.
4. **All row writes through hyle.** `source_update_item` /
   `source_delete_item` → `hyle_source_put`/`del` so `lemma_dirty`
   stays live. Direct `write_meta_file` /
   `fopen("var/.../owner")` without the hyle path freezes FTS.
5. **Single ownership for cross-cutting concerns.** `auth` owns
   `item_owner_record`/`read`/`check` (`mods/auth/auth.c`), `common_storage`
   owns path building and safe-id checks (`mods/common/common_storage.c:17`
   `is_safe_id`), `source` owns scan/query. Do not reimplement owner
   path, safe-id, or CSRF checks in a second module.
6. **No module hardcodes another's fields.** Each module declares its ordered
   list fields and labels in a framework-neutral `source_list_view_t` beside
   its field table. `list_fill_state` consumes that registration without a
   feature-name switch in index.

### 1.4 Checklist before touching a module

- [ ] New cross-module function? Shared types/constants in `M-types.h`,
       unconditional `XY_DECL` in `M.h`, `XY_IMPL` in owner (which includes
       `M-types.h`, never `M.h`, and zero `*_IMPL` guards).
- [ ] No `#include "*.c"` from another module (except `ux/detail.c`
       including a WASM-safe `site_ui*.c`/`list.c` pair).
- [ ] No `"var/` literal outside `common_storage` / `source` registration; use
       `with_module_item_access`, `item_path_build_root`, or
       `module_path_build`.
- [ ] Writes go through `source_update_item`/`source_delete_item`.
- [ ] Did not add a `switch(module)` in `index`/`common` to handle a
       per-module field.

## 2. External libs — maximally independent

### 2.1 The goal

Libraries are independent, small-surface, and do not know about the
site or each other except documented deps.

```
corm                    bottom leaf
lemma          → corm   fold only
hyle           → lemma+corm (canonical schema, query, FTS)
libhyle-source → hyle+corm+lemma+stele (persistence, store drivers, DSV, JSON)
hyle-bud       → hyle+bud+corm+stele   ONLY bridge that may depend on bud
bud                     pure DOM/JSX/WASM, 5-field UI binder, depends on nothing
libxylem       → corm+stele
axil           → xylem+corm+stele+ssl
site mods      → assemble axil+XY+hyle(+libhyle-source+libhyle-bud)+bud
```

Verify with `grep -r bud external/libhyle/src include/hyle` must be `0`
before every commit (`ARCHITECTURE.md:§2`). `external/libbud/include` and `external/libbud/src`
must contain `0` database/storage includes.

### 2.2 Rules

- `external/libhyle/src` + `include/hyle` contain **no** `bud`/`lx_`/`bud_`
  symbols. `external/libhyle/include/hyle/schema.h` defines canonical data schemas
  (`hyle_schema_desc_t`) independently of any UI renderer.
- `external/libbud` contains **no** `corm_`/`hyle`/`xy_`/`lemma`/`axil`
  includes (`external/libbud/src/libbud.c` only `bud.h`/`bud_app.h`). `bud_field_desc_t`
  is a pure 5-field UI state binder (`key`, `offset`, `size`, `is_int`, `kind`).
- Only `external/libhyle-bud` may include `bud/bud.h`
  (`external/libhyle-bud/include/hyle-bud/hyle-bud.h`). It links
  `LDLIBS = -lhyle -lhyle-source -lbud -lcorm -lstele` and nothing else.
- `external/libhyle-source` is the standalone persistence engine, linking
  `-lhyle -lcorm -llemma -lstele`.
- `lemma` exposes `lemma_fold` as pure `string.h`/`ctype.h`
  (`external/liblemma/src/token.c:11`); its `liblemma` TU may use `corm`
  but `token.c` does not.
- Site modules that need `hyle-bud` rendering (`gig`, `grp`, `index`)
  declare it explicitly:
  `EXTRA_CFLAGS += -I$(REPO_ROOT)/external/libhyle-bud/include`
  and `EXTRA_LDLIBS += -lhyle-bud`.
  `hyle-bud` is pure `bud` + C (`filter.c`, `table.c` via `hyle-bud-wasm.mk`);
  its use in `mods/*/ux` for filters/tables **is** the sanctioned UX
  bridge (see `CONVENTIONS` WASM purity).
  Note: `grp` uses `hyle-bud` for native SSR only (no `WASM_TARGETS` in its
  Makefile); `index` and `gig` also produce WASM bundles.

## 3. WASM enhancements — easy to code, smart bundling

### 3.1 Easy to code (one renderer, two builds)

Same pattern as `docs/wasm/WEB_HAL_SPECIFICATION.md` and `mods/song/ux/detail.c`
→ `htdocs/song_detail.wasm` and `mods/index/ux/list_fe.c` →
`htdocs/list.wasm`: `fields.h` defines `app_state_t` + `bud_field_desc_t[]`;
one pure renderer `bud_app_render()` over that state wrapped in `#bud-root`
(`#chrome-root` for global); `wasm_init` fills state via `bud_state_apply`;
native handler builds same state from `source`/`corm` and responds via
`site_ui_respond_page`. See `docs/wasm/WEB_HAL_SPECIFICATION.md` for hard constraints.

Hard constraint: a dual-compiled TU must **not** reference `axil`,
`source`, `corm`, `lemma`, or any `XY_DECL`. `hyle-bud` (`hyle_bud_*`) **is**
allowed — it is the filter/table primitive compiled via `HYLE_BUD_WASM_SRC`.
`--allow-undefined` in `build.mk` hides violations as `0x0` at runtime. Keep
native-only data collection in a separate file (`mods/index/index.c`
vs `mods/index/ux/list.c`) so the WASM TU stays pure.

### 3.2 Smart bundling — global vs page-local is automatic

```
global chrome  site_chrome.wasm  ↔  #chrome-root + #chrome-state   (every site_ui_page)
page-local     list.wasm etc.    ↔  #bud-root    + #bud-state      (route opts in)
```

| What | Bundle | Root | State element | When |
|------|--------|------|---------------|------|
| Global nav bar, hide-on-scroll, menu toggle | `htdocs/site_chrome.wasm` | `#chrome-root` | `#chrome-state` | Every `site_ui_page` |
| List filters, song transpose, gig media | `htdocs/list.wasm`, `htdocs/song_detail.wasm`, `htdocs/gig_detail.wasm` | `#bud-root` | `#bud-state` | Route that passes `local_module` |

- `site_ui_page` is responsible for rendering the chrome tree, serializing
  `chrome-state` JSON, emitting `data-modules="site_chrome"` alone or
  `data-modules="site_chrome <local>"`, and loading `stele-client.js`. Route
  code stays `site_ui_respond_page(fd,title,page_state_json,local_module,page_tree)`.
- `htdocs/stele-client.js` handles parallel `fetch` per `data-modules` token,
  per-bridge scoping, `Promise.allSettled`, `event@window`, `window.scrollY`.
- **No-JS stays sticky, not hiding.** Hide-on-scroll is enrichment only.

### 3.3 Build — WASM concerns must not leak into native

- `build.mk` stays reusable: per-module Makefiles declare `WASM_TARGETS`, `<name>-src`, `<name>-cflags` before `include ../../build.mk` (`docs/wasm/WEB_HAL_SPECIFICATION.md`). `WASM_ONLY=1` supported so `mods/site_chrome` has no dummy `.so`.
- WASM-safe vs native-only split holds: `site_ui.c` + `mods/index/ux/list.c` WASM-compilable; `mods/common/list_fill.c` + `mods/source/source.c` native-only. Sanctioned includes limited to pure C-isomorphic `mods/common/ux/site_ui.c`/`mods/index/ux/list.c`.
- Include-source reuse (`detail.c` `#include "../../common/ux/site_ui.c"`) sanctioned for id-alignment and is minimal: `site_ui.c` is the aggregator with native `site_chrome.c`/`site_page.c` under `#ifndef __wasm__`.
- Cache bust is build-owned: `SITE_CSS_V`/`SITE_CLIENT_V` `mods/common/ux/version.gen.h` generated by `scripts/gen-asset-version.sh` via `__has_include` fallback; no hand edit (`BUILD.md`).

## 4. Dev ergonomics — custom SSR + WASM without too much trouble

- **Adding a field:** one row in `fields.h` (`bud_field_desc_t` drives
  `source_def_to_corm`, meta I/O, and `bud_state_apply`).
- **Adding a page WASM:** one `ux/*.c` that includes only WASM-safe
  headers, defines `wasm_init` + `bud_app_render`, plus 3 lines in the
  module `Makefile` (`WASM_TARGETS`, `<name>-src`, `<name>-cflags`).
- **Adding a module:** `source_setup` + `index_open` + optional
  `register_standard_item_handlers` with a struct-of-hooks — null = default.
  `site_ui_page` auto-injects global chrome/state.
- **Helpers:** `site_ui_layout`/`site_ui_page`/`site_ui_respond_page` owning
  `<script id="bud-state">` escape + chrome/state plumbing; handlers supply
  `state_json+module`.

## 5. Guardrails (check before commit — must be 0 / pass)

1. `grep -rn bud external/libhyle/src include/hyle` must be empty
    (`ARCHITECTURE.md:§2`). Only `external/libhyle-bud` may
    mention `bud`.
2. New `WASM` TU: `grep -E 'corm_|source_|axil_|hyle_source|XY_' ux/<your>.c` must be
    empty; `hyle_bud_*` is the only allowed `hyle_*` in UX. Any hit will be
    `--allow-undefined` and crash in the browser only. WASM-safe files are
    `site_ui.c`/`list.c` (+ `hyle-bud` `filter.c`/`table.c`); `list_fill.c`/`source.c` are native-only.
3. New cross-module symbol: `XY_DECL` in `M.h`, `XY_IMPL` in owner,
    shared types in `M-types.h`, no `MODULE_IMPL` guards (`CONVENTIONS:§XY`, `ARCHITECTURE.md:§5`). Never plain `extern`.
4. No `#include "*.c"` across modules except sanctioned pure C-isomorphic `mods/common/ux/site_ui.c|mods/index/ux/list.c` (`scripts/check-module-boundaries.sh:26`). Keep `static` by default.
5. No `"var/` literal outside `common_storage.c` / `source_store_fs.c` + `source_setup` registration; use `with_module_item_access` / `item_path_build_root`.
6. New write path: through `source_update_item`/`source_delete_item` → `hyle put/del` only (`ARCHITECTURE.md:§6`). Direct `fopen("var/...")` freezes FTS.
7. New field: one row in `fields.h`; no `switch(module)` in `index` — declare `source_list_view_t` beside field table.
8. `hyle-bud` is per-module: `EXTRA_CFLAGS += -I$(REPO_ROOT)/external/libhyle-bud/include` + `EXTRA_LDLIBS += -lhyle-bud` in `mods/index,gig,grp/Makefile` only; `hyle-bud-wasm.mk` is single `HYLE_BUD_WASM_SRC` declaration. No global `-I` in `build.mk`.
9. `sh scripts/check-module-boundaries.sh && sh scripts/check-ux-purity.sh && sh scripts/check-wasm-imports.sh` must pass (blocking `make all:boundary-check`).
10. Site-specific surface minimal (blocking): `grep -E '"(poem|song|gig|grp)"' mods/common mods/index --include="*.h" --include="*.c"` must be 0 outside `source_list_view_t` registration — per-module registration keeps `common/index` reusable.
11. Feature placement — consider owning http server: choose owner `HTTP→axil`, `dataset/query/FTS→source→hyle`, `collection/list→index+hyle-bud`, `chrome/forms→common/ux`, `domain→song/gig/grp`. If 2+ callers need it, invent in the library; if handler >30 lines, extend abstraction.
12. Manual verification still required: `make -j4`, restart `axil -C . -p 8080 -d -m mods/core/core`, and check `#bud-root`/`data-bud-id` and `data-wasm-loaded` (`docs/wasm/WEB_HAL_SPECIFICATION.md`).

## 6. How this file relates to the others

- `docs/ARCHITECTURE.md` is the deployment truth (load order `§3`, XY
  contract `§5`, data invariants `§6`). `docs/DESIGN.md` is the philosophy
  (evoke, not reimplement). `GOALS` is the checklist that keeps both
  true.

## 7. Related docs

- `docs/OVERVIEW.md` — orientation + repo layout
- `docs/ARCHITECTURE.md` — load order, XY, framework-pair model
- `docs/DESIGN.md` — encapsulation, minimal caller complexity
- `docs/wasm/WEB_HAL_SPECIFICATION.md` — dual-compile contract, id alignment, and Web HAL bridge
- `docs/BUILD.md` — wasm rebuild trap, stale headers, cache bust

