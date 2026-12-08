# AGENTS.md — documentation index

Pure-C music site (poem, song, gig, grp) on the axil HTTP library, the
libxylem XY module system, the hyle data engine, and the bud HTML builder. SSR-first with
progressive WASM enhancement; no Rust/Dioxus/Deno in the request path.

**Read the relevant doc below before touching code.** Start with
`docs/OVERVIEW.md` — read it first, always.

```bash
make
./start.sh          # singular turnkey runner: auto-seeds universe.db, sets paths, runs on :8080
make watch          # auto-rebuild + restart on :8080
```

---

## ⚡ CONSTITUTION (10 Rules — Non-Negotiable)

**Every task. No exceptions. Output the Report Template (`docs/REPORT_TEMPLATE.md`) before claiming done.**

1. **Data layout first** — Define the struct/invariant before writing code.
2. **Surgical scope only** — Touch only what the task requires. No drive-by refactors.
3. **Tier 0 must pass** — Run targeted build/test for changed scope; report exit codes.
4. **git diff --stat clean** — Only intended changes. No debug artifacts.
5. **Read torvalds-doctrine skill** — Before any non-trivial code/design/review task.
6. **Proof over confidence** — Show actual command output, not claims.
7. **No userspace breaks** — Existing behavior > your theory of cleanliness.
8. **Simplicity first** — Dumbest code that's obviously right. No speculative abstractions.
9. **Hardware truth** — Respect cache lines, branches, memory locality.
10. **Pre-commit runs Tier 0** — `git commit` auto-verifies; fix or `git commit --no-verify`.

### Mandatory Completion Report
**Before saying "done", output `docs/REPORT_TEMPLATE.md` filled with actual command results.**
Incomplete report = task not complete.

---

## Guidelines — read this, 2 minutes

1. **UX is pure & isomorphic.** `mods/*/ux` compiles twice: native `.so`
   for SSR and `htdocs/*.wasm` for the browser. One `bud_app_render(state)`
   + `bud-state` JSON + `#bud-root` / `#chrome-root` wrapper. Allowed:
   `bud.h` / `bud_jsx.h` / `bud_app.h` + `hyle-bud/hyle-bud.h` + `<ttypt/stele_wasm.h>` + pure C.
   The isomorphic WASM boundary is governed by `<ttypt/stele_wasm.h>` (which transitively
   includes `<ttypt/iso.h>` for `ISO_EXPORT` / `ISO_IMPORT`). Interactive UX modules register
   via `STL_WASM_MODULE(...)` and invalidate slots via `stl_slot_invalidate()`. Standalone libraries
   (`libbud`, `libpitch`) include only `<ttypt/iso.h>` with zero UI substrate dependencies.
   Forbidden in UX: `XY_`/`xy_`/`corm_`/`source_`/`axil_`/`lemma_`/
   `hyle_source_`/`var/` literals. Sanctioned `#include "*.c"` only
   `site_ui.c|list.c` (`scripts/check-module-boundaries.sh`).
   Check `grep -E 'corm_|source_|axil_|hyle_source|XY_' mods/*/ux/*.c` must
   be 0 and `sh scripts/check-wasm-imports.sh` must pass.
   Note: `mods/site_chrome/ux` is WASM-only (`WASM_ONLY=1`) — not a native module.

2. **UX avoids compile-time branching.** No `#if`/`#ifdef` for nodes.
   Branch on runtime `state`. Allowed only: `#ifndef *_C` guards,
   `__attribute__((import_module("env")…))` host imports,
   `site_ui.c:#ifndef __wasm__` aggregator,
   `site_page.c:#if __has_include` fallback (id-drift prevention).

3. **XY is the only cross-.so boundary.** Unconditional `XY_DECL` in caller header,
   `XY_IMPL` in owner, no X_IMPL guards — two-header rule (`M-types.h` for shared types,
   `M.h` for caller `XY_DECL`s; implementer includes `M-types.h` and never `M.h`),
   `static` by default, never `extern` or cross-module `#include "*.c"`.
   Declare deps via `xy_load()` in `xy_install()` — modules are reusable;
   maximally independent = explicit DAG, not zero edges
   (`poem→index`, `song→index+mpfd`, `grp→index+mpfd+song`,
   `gig→index+mpfd+song+source+grp`; `core` loads `i18n+common+source`, then `mods.load`).
   See `ARCHITECTURE §5`, `CONVENTIONS`.

4. **hyle stays neutral; SSR is the contract.** `external/libhyle` owns
   canonical data schemas (`hyle_schema_desc_t`) without any DOM concepts;
   `external/libbud` is a pure 5-field UI binder (`bud_field_desc_t`) and VDOM
   diff engine (`bud_vdom_diff`) without any database, storage, or runtime reactor
   concepts. `external/libhyle-source` owns
   persistence and storage drivers (`hyle_source_store_ops_t`). `libhyle-bud`
   is the ONLY bud-dependent bridge and **is** used in UX for filters/tables
   (`index`/`gig`/`grp`). SSR emits plain HTML + `data-*` hooks;
   `data-bud-*`/patch ops are additive.

5. **Data invariants.** All row writes via `source_update_item` /
   `source_delete_item` → `hyle put/del` (FTS), never direct `var/`;
   search accent-sensitive `pão≠pao` (no TRANSLIT, only `axil_slugify`);
   No-JS must always work.

6. **No Site-Specific JavaScript.** JavaScript (`htdocs/*.js`) must remain
   strictly generic library infrastructure (`hyle` slot transport, `bud` hydration).
   Zero domain-specific identifiers, URLs, module names (`song`, `gig`, `poem`, `grp`),
   or custom client logic in JS. All rich client behaviors belong in isomorphic
   WASM (`mods/*/ux/*.c`). Enforced via `scripts/check-no-site-specific-js.sh`.

7. **Multi-Agent Worktree & `pi-mm` Memory Coordination (`pi-quest` Deactivated).**
   - `pi-quest` is deactivated; do NOT invoke `quest_*` tools or write `.pi/quest/` files. Track multi-step session tasks with `todo` and persist cross-session engineering lore with `pi-mm` (`memory_recall`, `memory_record`, `memory_review`).
   - **Cross-Agent & Worktree Discovery**: Before starting non-trivial mutations or restarting host-wide daemons (`axil` on `:8080`, `jarvisd`, `axil-auren`), check active worktrees and live swarm attention leases via `sh scripts/worktree.sh status` or `memory_recall({ scope: "session", session: "parallel", query: "<topic>" })`.
   - **Worktree Provisioning**: When creating or switching into a git worktree (`/worktree`, `subagent({ worktree: true })`, or `sh scripts/worktree.sh create <branch>`), always run `sh scripts/worktree.sh init` (links core `external/*` submodules zero-network and stages `node_modules/@tty-pt/*` headers; pass `--all` to also link multi-GB optional sibling repos like `axil-auren` / `libjarvis`).
   - **Standing Operational Memory**: Persist newly discovered build/daemon/environment traps immediately with `memory_record({ ..., standing: true })` and resolve `[STALE_SUSPECT]` epistemic drift alerts with `memory_review`. See `.agents/skills/worktree-and-memory/SKILL.md`.

8. **Targeted Verification Hierarchy & Quality Gates.**
   - **Scope-Calibrated Actions First**: When code changes, perform ONLY the targeted rebuild and test actions corresponding to the modified files. Never run `make test` for single-module, UI, or client asset fixes.
   - **Tiered Verification Hierarchy**:
     - **Tier 0 (Targeted Module / UX / Asset)**:
       - *Server-Side C Module* (`mods/<M>/*.c`, `include/*.h`): `make -C mods/<M>` (or `make mods`), then `make test-mod MOD=<M>` (or `(cd mods/<M> && ./test.sh)`).
       - *Client-Side Isomorphic UX* (`mods/<M>/ux/*.c`): dual-compile with `make -C mods/<M>` (SSR) and `make site-wasm` (browser WASM), then verify with `sh scripts/check-module-boundaries.sh` and `sh scripts/check-wasm-imports.sh`.
       - *Client Scripts / WebGL Bridge* (`htdocs/*.js`, `external/liblamina/`): sync to `htdocs/`, then `sh scripts/check-no-site-specific-js.sh` and targeted unit check (e.g. `sh tests/unit/run-test-lamina-bridge.sh`).
       - *Core C Libraries* (`external/lib<L>/`): `make <L>-lib`, then `tests/unit/run-<L>-*.sh` or `make standalone-unit-tests`.
       - *Memory Extension* (`.pi/extensions/pi-mm/`): `npm --prefix .pi/extensions/pi-mm test`.
     - **Tier 1 (Fast Repo Suite)**: `make test-fast` (runs boundary check, C unit tests, and standalone unit tests in < 3 seconds without spawning background daemons or Deno E2E).
     - **Tier 2 (Integration Suite)**: `make test-integration` (runs pages tests, server daemon tests, and WASM package suites).
     - **Tier 3 (Monolithic Suite)**: `make test` (RESERVED ONLY for cross-cutting core architectural changes affecting the HTTP server daemon, TCP socket pipeline, or primary data engine storage).
   - **Final Quality Gates**: Target builds complete with zero compiler errors, code contains zero debug artifacts (no temp logs or leftover debug code), and the relevant targeted test commands pass cleanly with exit code 0.

9. **Abstraction-First Test-Driven Development & Integration Sequencing.**
   Always implement with tests for each individual abstraction (e.g. `libislet`, `libareole`). Test each abstraction thoroughly with standalone unit suites as its part is completed, then code the integration across consuming modules (e.g. `Seven`, `Lamina`), then test the full end-to-end integration. Never integrate unverified abstractions or attempt monolithic cross-module wiring before unit verification.

## Sibling Repositories & External Services

Operational guides, build steps, and test instructions for sibling ports and auxiliary services (`axil-nd`, `axil-auren`, and `axil-resume-search`) are maintained in `docs/SIBLING_REPOS.md`.

### Optional Private Workspace (`.business/`)

`.business/` is an optional private submodule (`update = none` in `.gitmodules`) present only on authorized maintainer machines.

- **If `.business/AGENTS.md` exists**, read it before touching any file under `.business/` — it documents private submodules, build/install/test targets, day-2 production runbooks, and confidentiality boundaries.
- **Tooling integration**: When `.business/` is checked out, `pi-mm` (`memory_recall` code index and nested `diff`) and `scripts/worktree.sh` automatically discover it; when absent, all public `site` tooling works unchanged.
- **Public/Private Boundary**: Never copy private `.business/` notes, secrets, or internal codenames into public `site` files or public commit messages. If `.business/scripts/check-no-internal-names.sh` is present, run `sh .business/scripts/check-no-internal-names.sh --all` before committing.

## Topic index

Full directory map: [`docs/README.md`](docs/README.md).

### Core Platform Manuals (`docs/*.md`)
| Topic | Read |
|-------|------|
| 5-min orientation: stack, framework-pair model, request path, unbreakable rules | `docs/OVERVIEW.md` |
| Module graph, load order, XY contract, data invariants | `docs/ARCHITECTURE.md` |
| Encapsulation & abstractions — read before adding a feature | `docs/DESIGN.md` |
| C style, handlers, form parsing, XY, hyle-bud, preprocessor | `docs/CONVENTIONS.md` |
| Invariants & checklists | `docs/GOALS.md` |
| Build, WASM rebuild, stale headers, chroot | `docs/BUILD.md` |
| Tests & Tier 0–3 quality gates | `docs/TESTING.md` |
| Styling, filters, schema & pickers | `docs/STYLING.md` · `docs/FILTERS.md` · `docs/SCHEMA.md` · `docs/PICKERS.md` |
| Pi extensions & sibling repositories | `docs/EXTENSIONS.md` · `docs/SIBLING_REPOS.md` |

### Domain Hubs & Trackers (Layer 1 — 1 hop to every specialized spec)
| Domain | Hub / Entry | Scope |
|--------|-------------|-------|
| **NeverDark & Seven 3D** | `docs/neverdark/README.md` | 20 active docs: 2.5D/3D Seven, terrain/noise/LOD, water optics, clouds, occlusion, creatures, viewports, BCP & `PHOTOREAL_TERRAIN_ROADMAP.md` |
| **WASM, Web HAL & `.cx`** | `docs/wasm/README.md` | 5 active docs: Web HAL spec, shared memory, unified WASM kernel, `.cx` reactive UI & colocated Node/WASM adapters |
| **Release, CI & Mobile** | `docs/release/README.md` | 4 active docs + `RELEASES.md`: sovereign release pipeline, execution playbook, CI/NPM & mobile/desktop distribution |
| **AI, Local LLM & Memory** | `docs/ai/README.md` | 3 active docs: `axil-auren` local LLM, semantic/hybrid search (`libsepal`/`liblemma`) & multi-axis memory fusion |
| **Archive (Zero Loss)** | `docs/archive/README.md` | Completed roadmaps (`ND_PERFORMANCE_ROADMAP`, `CODEBASE_IMPROVEMENT_ROADMAP`, creature/terrain/WASM plans), superseded handoffs & journals (`ST.md`) |
| **Active Plans (SSOT)** | `docs/plans.tsv` · `scripts/plans.sh` | Single source of truth for remaining unimplemented plans; run `plans [code\|ops\|qa\|p1\|<area>]`, `plans done <id>`, `plans check` |
| **Root Contract** | `AGENTIC_NAVIGATION.md` | 4-pass doc navigation architecture (`AGENTIC_NAVIGATION.md`) |

