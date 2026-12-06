# Documentation Hub (`docs/`)

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `docs/**` · **Owner of:** Top-level documentation directory map (Layer 1 router)

Start with [`OVERVIEW.md`](OVERVIEW.md) for a 5-minute orientation. Core web-platform manuals stay at `docs/*.md` for path stability; specialized domains live in four self-contained hubs below, and completed/superseded plans are preserved verbatim under [`archive/`](archive/README.md).

---

## Core Site & Platform Manuals (`docs/*.md`)

| Document | Status | Owner of |
|---|---|---|
| [`OVERVIEW.md`](OVERVIEW.md) | `ACTIVE` | 5-min orientation: stack, framework-pair model, request path, unbreakable rules |
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | `ACTIVE` | Module graph (`mods.load`), load order, XY contract, data invariants |
| [`CONVENTIONS.md`](CONVENTIONS.md) | `ACTIVE` | C style, handlers, form parsing, XY macros, hyle-bud, preprocessor rules |
| [`DESIGN.md`](DESIGN.md) | `ACTIVE` | Component encapsulation & abstraction barriers — read before adding features |
| [`GOALS.md`](GOALS.md) | `ACTIVE` | Core invariants & regression checklists |
| [`BUILD.md`](BUILD.md) | `ACTIVE` | Native & WASI build, chroot, stale headers, Makefile targets |
| [`TESTING.md`](TESTING.md) | `ACTIVE` | Tiered verification gates (Tier 0–3), unit, integration & E2E suites |
| [`REPORT_TEMPLATE.md`](REPORT_TEMPLATE.md) | `ACTIVE` | Mandatory Torvalds Doctrine task completion report |
| [`STYLING.md`](STYLING.md) | `ACTIVE` | CSS design tokens & cache busting |
| [`SCHEMA.md`](SCHEMA.md) | `ACTIVE` | Canonical `hyle_schema_desc_t` data descriptors |
| [`FILTERS.md`](FILTERS.md) | `ACTIVE` | FTS search, filters & schema hints via `libhyle-bud` |
| [`PICKERS.md`](PICKERS.md) | `ACTIVE` | Omni-dropdowns, async option search & No-JS fallbacks |
| [`EXTENSIONS.md`](EXTENSIONS.md) | `ACTIVE` | Pi agent extensions (`pi-mm`, worktrees; retired `pi-quest` note) |
| [`SIBLING_REPOS.md`](SIBLING_REPOS.md) | `ACTIVE` | Sibling repos & external services (`external/axil-nd`, optional `axil-auren`) |

---

## Domain Hubs

| Domain Hub | Active Docs | Focus |
|---|---:|---|
| **[`neverdark/README.md`](neverdark/README.md)** | 20 | NeverDark MUCK engine, Seven 2.5D/3D WebGL renderer, terrain/noise/LOD, water optics, volumetric clouds, occlusion, creatures, viewports & BCP |
| **[`wasm/README.md`](wasm/README.md)** | 5 | Web HAL specification, unified WASM kernel, shared memory, `.cx` reactive UI & colocated Node/WASM adapters |
| **[`release/README.md`](release/README.md)** | 4 | Sovereign 52-repo release pipeline, release execution playbook, CI/NPM & mobile/desktop distribution |
| **[`ai/README.md`](ai/README.md)** | 3 | Local LLM inference (`axil-auren`), semantic/hybrid search (`libsepal`/`liblemma`) & multi-axis memory fusion |

---

## Archive, Future & Root Trackers

- **[`archive/README.md`](archive/README.md)** — Completed roadmaps, superseded handoffs, historical journals (`ST.md`, `NO_WIZ.md`), audits, and retired tooling records preserved verbatim (**zero information loss**).
- **[`future/cx.md`](future/cx.md)** — Exploratory future `.cx` language ideas.
- Root trackers: [`AGENTIC_NAVIGATION.md`](../AGENTIC_NAVIGATION.md) (doc architecture roadmap), [`ROADMAP.md`](../ROADMAP.md) (Hyle cross-framework convergence), [`RELEASES.md`](../RELEASES.md) (live release matrix), [`TERRAIN.md`](../TERRAIN.md) (terrain realism audit).
