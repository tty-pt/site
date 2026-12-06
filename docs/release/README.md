# Release, CI & Distribution Hub (`docs/release/`)

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `RELEASES.md`, `scripts/release-*.sh`, `scripts/release-dag.tsv`, `external/*/npm/**`, `~/ci/` · **Owner of:** Canonical index of ecosystem release engineering, sovereign publishing, CI/NPM, and mobile/desktop distribution docs

For the live version matrix across all repositories, see [`RELEASES.md`](../../RELEASES.md).

---

## 1. Canonical Operational Playbook (`ACTIVE`)

| Document | Owner of |
|---|---|
| [`RELEASE_EXECUTION_STRATEGY.md`](RELEASE_EXECUTION_STRATEGY.md) | Topological dependency layers, pre-flight gates, SemVer tagging & step-by-step ecosystem release playbook |

---

## 2. Active Roadmaps (`PARTIAL`)

| Document | Status | Owner of |
|---|---|---|
| [`RELEASE_PIPELINE_ROADMAP.md`](RELEASE_PIPELINE_ROADMAP.md) | `PARTIAL` | Sovereign 52-repo release pipeline (`bark publish --open`, `release-wave.sh`, ABI isolation, wave batching & Authenticode) |
| [`CI_NPM_DISTRIBUTION.md`](CI_NPM_DISTRIBUTION.md) | `PARTIAL` | CI automation (`~/ci`) & universal C/WASM package distribution via `@tty-pt/*` NPM tarballs |
| [`MOBILE_DISTRIBUTION_ROADMAP.md`](MOBILE_DISTRIBUTION_ROADMAP.md) | `PARTIAL` | Offline-first Android, iOS & desktop cross-compilation (`XY_STATIC_MOD` landed; packaging active) |

---

## 3. Historical Release Records

- [`archive/audits/RELEASE_PLAN.md`](../archive/audits/RELEASE_PLAN.md) & [`archive/audits/RELEASES_PLAN.md`](../archive/audits/RELEASES_PLAN.md) — Release Wave 2026.10 planning records (`v1.2.0`/`v1.2.1`).
