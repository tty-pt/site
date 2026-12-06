# Agentic Navigation & Documentation Architecture Roadmap

> **Status:** `COMPLETED` (All 4 passes complete `2026-12-06`; kept as canonical navigation contract)
> **Updated:** `2026-12-06` · **Scope:** `AGENTS.md`, `docs/**`, `mods/*/README.md`, `.agents/skills/**`, `scripts/check-docs.sh`, `Makefile`, `.pi/extensions/pi-mm/` · **Owner of:** Canonical documentation layout, zero-information-loss rules, and multi-pass optimization roadmap

---

## 1. Non-Negotiable Invariants

Every documentation change in this repository (and in any optional private workspace mounted at `.business/`) MUST obey four invariants:

1. **Zero Information Loss.**
   - Never delete technical rationale, design trade-offs, benchmarks, mathematical derivations, post-mortems, or operational lore.
   - Superseded analyses, completed roadmaps, and historical handoffs remain intact on disk — tagged via front-headers (`COMPLETED`, `SUPERSEDED -> <path>`, `ARCHIVED`) and (in Pass 2/3) moved into archive directories with hub pointers.
   - De-duplication means **one canonical owner per fact + cross-links**, never stripping unique detail.
2. **Code-Verified Truth.**
   - Documented state drifts during active development. Before updating a doc, stamping a status header, or summarizing a subsystem, **verify claims against the live implementation** (`Makefile`, `mods.load`, C sources, headers, scripts, and tests).
   - When an older document contradicts live code, correct active manuals directly and annotate historical specs/handoffs with their verified status rather than leaving silent traps.
3. **Strict Public/Private Boundary.**
   - Public `site` documentation and tooling (`AGENTIC_NAVIGATION.md`, `AGENTS.md`, `docs/**`, `scripts/check-docs.sh`) must never embed private `.business/` notes, secrets, or internal codenames.
   - When `.business/` is checked out, verify with `sh .business/scripts/check-no-internal-names.sh --all`.
4. **Mechanically Enforced Hygiene.**
   - Documentation invariants are enforced by `sh scripts/check-docs.sh` (<1s, zero network, zero daemons) so drift is caught immediately instead of accumulating silently.

---

## 2. Measured Baseline (`2026-12-06`)

Audit conducted prior to Pass 1:

| Scope | Files (`.md`) | Lines | Size | Est. Tokens |
|---|---:|---:|---:|---:|
| Public `site` root (`AGENTS.md`, `README.md`, `ROADMAP.md`, `ALL_OF_IT.md`, `RELEASES.md`, `CHANGELOG.md`, `TERRAIN.md`) | 7 | 2,360 | 289.0 KB | ~74k |
| Public `site` active `docs/*.md` *(flat, 0 domain folders)* | 57 | 11,328 | 807.2 KB | ~207k |
| Public `site` `docs/archive/` + `docs/future/` | 97 | 16,479 | 1,064.7 KB | ~273k |
| Public `site` `mods/`, `.agents/skills/`, `skills/`, `lib/`, `apps/`, `tests/` | 31 | 2,619 | 107.7 KB | ~28k |
| Public `external/*` (53 dirs, depth <= 2) | 165 | 21,124 | 1,105.9 KB | ~283k |
| *(Optional private workspace, when mounted)* | *(160)* | *(24,853)* | *(2,349.0 KB)* | *(~601k)* |

### Seven Verified Failure Modes Addressed by This Roadmap
1. **Flat `docs/` accretion & `AGENTS.md` prompt-tax:** 57 flat files in `docs/` (28 NeverDark/Seven docs = 65% of `docs/` volume); 35% of `AGENTS.md` (~1,323 tokens) is a 57-row flat table paid on every agent turn.
2. **Competing / overlapping roadmaps:** Multiple overlapping plans per domain (e.g., 13 terrain/noise/LOD docs, 4 water docs, 3 creature docs, 8 WASM/Web HAL/CX docs, 6 release/distribution docs) with no single declared authority.
3. **Missing lifecycle metadata:** Only 10/57 (18%) `docs/*.md` files had a `Status:` / `Date:` header in lines 1–15, forcing agents to read 30–80 KB files to learn whether a doc is current or historical.
4. **Code-vs-doc drift & broken links:** Verified mismatches in `docs/TESTING.md` (`make test` rule contradiction, nonexistent `make matrix-tests`), `docs/LOCAL_LLM.md` (purged `/v1/classify`, stale script path, retired `pi-quest`), `docs/OVERVIEW.md` / `docs/ARCHITECTURE.md` / `AGENTS.md` (`mods/redir` removed, `mods/forge` + `mods/resume` missing, `core.c` loads `i18n`+`common`+`source`, full `mods.load` omitted), `docs/SIBLING_REPOS.md` (`~/axil-nd` moved to `external/axil-nd`), `docs/RECUR_NOISE.md` (missing H1, `external/libnoise` renamed to `external/libchaff`), `docs/handoff-water-realism.md` (already implemented), missing `mods/resume/README.md`, and broken relative markdown links.
5. **`pi-mm` blind spot for Markdown:** `.pi/extensions/pi-mm/src/code/payload_codec.ts` excludes `.md` from `CODE_EXTENSIONS`, so `memory_recall` cannot directly index or return Markdown sections.
6. **Mixed-layer monoliths:** Large docs (38–105 KB) interleave stable architecture reference, live checklists, and completed logs.
7. **No mechanical doc gate:** No automated check verified links, headers, module READMEs, or stale build targets.

---

## 3. Target Architecture: 3-Layer Mipmap Navigation

```text
Layer 0 — Slim Entry Routers (AGENTS.md)
  │   Constitution + core invariants + 6–8 domain hub pointers (~35% smaller)
  ▼
Layer 1 — Domain Hubs (docs/<domain>/README.md)
  │   One-page map per domain separating:
  │     [Canonical Reference]  [Active Roadmap]  [Archive / Historical]
  ▼
Layer 2 — Uniformly Tagged Docs (docs/**/*.md + mods/*/README.md)
  │   Standard 2-line header in lines 1–6 (Status, Updated, Scope, Owner of)
  │   Readable in <100 tokens before deciding whether to open the full body
  ▼
Layer 3 — Automated Gates & Indexed Retrieval
      • scripts/check-docs.sh (Tier 0/1 mechanical hygiene gate)
      • pi-mm Markdown H1/H2 section indexing (Pass 4)
```

### Standard Front-Header Schema (All Active `docs/**/*.md`)
Right below the `# H1` title:
```markdown
> **Status:** `ACTIVE` | `PARTIAL` | `COMPLETED` | `SUPERSEDED -> <path>` | `DRAFT` | `ARCHIVED`
> **Updated:** `YYYY-MM-DD` · **Scope:** `<paths/modules>` · **Owner of:** `<1-line canonical truth>`
```

Status vocabulary:
- `ACTIVE` — Authoritative live reference or operational playbook verified against code.
- `PARTIAL` — Active roadmap/plan with some phases landed and others still open (details in file).
- `COMPLETED` — All phases landed; kept intact as historical record & measurement baseline.
- `SUPERSEDED -> <path>` — Replaced by a newer canonical doc; kept intact for historical rationale/math.
- `DRAFT` — Exploratory design or proposal not yet ratified.
- `ARCHIVED` — Point-in-time snapshot, audit, or retired workflow preserved for history.

---

## 4. Four-Pass Execution Roadmap

### Pass 1 — Code-Verified Accuracy, Lifecycle Headers & Mechanical Gate *(Zero File Moves)*
**Status:** **COMPLETE (`2026-12-06`)**
- [x] Record roadmap & invariants in `AGENTIC_NAVIGATION.md`.
- [x] Fix every code-verified factual contradiction & broken link in core entry docs (`AGENTS.md`, `README.md`, `.agents/skills/worktree-and-memory/SKILL.md`, `docs/OVERVIEW.md`, `docs/ARCHITECTURE.md`, `docs/BUILD.md`, `docs/TESTING.md`, `docs/LOCAL_LLM.md`, `docs/SIBLING_REPOS.md`, `docs/RECUR_NOISE.md`, `docs/handoff-water-realism.md`).
- [x] Create code-verified `mods/resume/README.md` so every git-tracked `mods/*/` module has a `README.md`.
- [x] Stamp uniform `Status` / `Updated` / `Scope` / `Owner of` front-headers across all 57 `docs/*.md` files with **zero prose deletion**.
- [x] Fix verified private-workspace index/link gaps (when `.business/` is present) strictly inside `.business/`.
- [x] Add `scripts/check-docs.sh` and verify exit code `0`.

**Gate:** `sh scripts/check-docs.sh` (exit `0`) + `sh .business/scripts/check-no-internal-names.sh --all` (when `.business/` is present, exit `0`).

---

### Pass 2 — Public `docs/` Domain Taxonomy, Hubs & Lossless Archival
**Status:** **COMPLETE (`2026-12-06`)**
- [x] Kept the 14 core site manuals (`OVERVIEW.md`, `ARCHITECTURE.md`, `CONVENTIONS.md`, `DESIGN.md`, `GOALS.md`, `BUILD.md`, `TESTING.md`, `REPORT_TEMPLATE.md`, `STYLING.md`, `SCHEMA.md`, `FILTERS.md`, `PICKERS.md`, `EXTENSIONS.md`, `SIBLING_REPOS.md`) at `docs/*.md` for 100% path stability across Constitution, skills, and hooks; grouped specialized domains into `docs/neverdark/` (20), `docs/wasm/` (5), `docs/release/` (4), and `docs/ai/` (3).
- [x] Created 1-page `README.md` hubs (`docs/README.md` + `docs/{neverdark,wasm,release,ai}/README.md`) clearly separating **Canonical Reference**, **Active Roadmaps**, and **Archive / Historical**.
- [x] Code-verified all remaining roadmaps/plans and moved 11 `COMPLETED`/`SUPERSEDED`/`ARCHIVED` docs verbatim (~206 KB, **zero prose lost**) into `docs/archive/` (`CODEBASE_IMPROVEMENT_ROADMAP`, `ADVANCED_GIT_RECOVERY`, `handoffs/handoff-water-realism`, `neverdark/{ND_PERFORMANCE_ROADMAP,TERRAIN_ROADMAP,ND_INTERACTIVITY_AND_LOD_PLAN,CREATURE_NEXTGEN_PLAN,REALISM_MOB,NEXT_GEN_ND_ARCHITECTURE}`, `wasm/{NEXT_GEN_WASM_ARCHITECTURAL_PLAN,WEB_HAL_IMPLEMENTATION_PLAN}`), updating `docs/archive/README.md` and every internal link/reference.
- [x] Slimmed `AGENTS.md` Topic Index from 57 flat rows to core manuals + 4 domain hubs + archive + root roadmaps.
- [x] Extended `scripts/check-docs.sh` to enforce domain hub `README.md` presence and verified with `sh scripts/check-docs.sh` + `make test-fast`.

---

### Pass 3 — Single-Owner Tracker De-Duplication (Public Root & Optional `.business/`)
**Status:** **COMPLETE (`2026-12-06`)**
- [x] Audited and stamped uniform `Status` / `Updated` / `Scope` / `Owner of` headers on public root monoliths (`ALL_OF_IT.md` corrected from `Next: Phase 6` → `COMPLETED` verified against `tests/e2e/nd-seven-regression.mjs` and linked from `docs/neverdark/README.md`, `TERRAIN.md`, `RELEASES.md`, `ROADMAP.md`) with **zero prose deleted**.
- [x] In optional `.business/` (kept strictly inside `.business/`): codified a Single-Owner Authority Matrix across operational trackers, live state, finance ledgers, legal dossiers, and strategy docs; stamped uniform `Status` / `Owner of` headers; and moved landed historical plans verbatim into `.business/docs/archive/` with zero information loss.
- [x] Relocated stray non-project root skill (`skills/system/run-workflow/SKILL.md`) verbatim into `docs/archive/skills/run-workflow/SKILL.md` so active project skills live strictly under `.agents/skills/`, and enforced both root-monolith headers and absence of stray root `skills/` in `scripts/check-docs.sh`.

---

### Pass 4 — `pi-mm` Markdown Section Indexing (`scope: "docs"`) & CI Gate Wiring
**Status:** **COMPLETE (`2026-12-06`)**
- [x] Extended `.pi/extensions/pi-mm` (`src/code/markdown_scanner.ts`, `payload_codec.ts`, `scanner.ts`, `store.ts`, `graph.ts`, `recall.ts`, `manager.ts`, `tools/recall.ts`) to deterministically parse `.md` H1/H2 sections (plus adaptive H3 splitting for `>= 60`-line H2s, fenced-code `#` immunity, and front-header `Status:` / `Owner of:` extraction), skipping `archive/`, `CHANGELOG.md`, and `external/**/*.md` while indexing active `docs/`, root `*.md`, `mods/*/README.md`, and `.agents/skills/*/SKILL.md`.
- [x] Exposed `scope: "docs"` (plus `kind: "DocSection"` and `scope: "docs", overview: true`) in `memory_recall` returning exact `file.md:startLine-endLine` slices via hybrid lexical (`liblemma`) + semantic (`libsepal`) + heading/status ranking while keeping `scope: "code"`, `overview`, `trace`, and `diff` 100% isolated from Markdown sections.
- [x] Wired `sh scripts/check-docs.sh` into `Makefile`'s `boundary-check` target (enforced automatically by `make test-fast` and `make test`).
- [x] Verified with standalone unit + integration suite (`tests/docs_indexing_and_recall.test.ts`), full `npm --prefix .pi/extensions/pi-mm test`, `sh scripts/check-docs.sh`, and `make test-fast`.
