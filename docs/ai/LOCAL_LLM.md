# LOCAL_LLM.md — Local Inference & Semantic Search with Axil-Auren

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `.business/axil-auren` (optional), `.pi/extensions/pi-mm/` · **Owner of:** Local `axil-auren` HTTP endpoints (`/v1/models`, `/v1/embeddings`, `/v1/chat/completions`, `/v1/systemone`, `/v1/collections/*`) and `pi-mm` semantic decision surfaces

Turnkey local LLM inference, OpenAI-compatible streaming chat, dense vector embeddings,
and fast in-memory System One decisions running as an Axil service (`libaxil-auren.so`).

---

## 1. Quickstart

Start the local `axil-auren` engine on port 4242 (when the optional proprietary submodule `.business/axil-auren` is checked out):

```bash
./.business/axil-auren/scripts/auren-server
```

Test the live API endpoints (verified against `axil-auren/src/`):

```bash
# Check loaded models:
curl -s http://127.0.0.1:4242/v1/models

# Unified System One choice gating (<15ms, 0 decode tokens):
curl -s -X POST http://127.0.0.1:4242/v1/systemone \
  -H "Content-Type: application/json" \
  -d '{"prompt":"Is this statement about programming? Statement: I wrote a C struct.\nAnswer [yes/no]:","choices":["yes","no"]}'

# Unified System One nearest-exemplar matching (<20ms, zero float vectors over TCP):
curl -s -X POST http://127.0.0.1:4242/v1/systemone \
  -H "Content-Type: application/json" \
  -d '{"text":"Fix typo in README","exemplars":{"trivial":"fix spelling","complex":"refactor allocator"}}'

# Dense vector embeddings:
curl -s -X POST http://127.0.0.1:4242/v1/embeddings \
  -H "Content-Type: application/json" \
  -d '{"model":"bge-base","input":"Semantic search with Axil"}'
```

---

## 2. In-Memory Semantic Classification (`POST /v1/systemone`)

`pi-mm` uses `POST /v1/systemone` (and its alias `POST /api/v1/systemone/`) for fast in-memory semantic decisions.
Instead of streaming 500 KB float vector arrays across loopback TCP and computing cosines in client scripts:
- Clients send probe text + exemplar label strings (or categorical choices).
- `axil-auren` embeds inputs in C using the configured embed model (`QLLM_CAP_EMBED`, e.g. `bge-base`) and caches exemplar vectors in-memory.
- SIMD unit-vector dot products compute label affinities and runner-up margins.
- Returns compact JSON (~150 bytes) in ~10–20ms with zero persistent disk mutations or cleanup required.

> *Historical note:* Earlier versions exposed separate `POST /v1/classify` and `POST /v1/systemzero` routes; both were purged and unified into `POST /v1/systemone` (see §4).

---

## 3. Persistent Multi-Tenant Collections (`/v1/collections/*`)

`axil-auren` supports multi-tenant persistent semantic indexing powered by `libsepal` and `libcorm` (mounted under both `/v1/collections/...` and `/api/v1/collections/...`):
- `POST   /v1/collections/{name}/documents`: Ingests and persists document text and vectors into `{name}.corm` and `{name}.sepal`.
- `GET    /v1/collections/{name}/search?q=...&limit=10`: Returns ranked results with scores.
- `DELETE /v1/collections/{name}/documents/{id}`: Deletes document records and vectors.
- Strict isolation: collection names are validated to prevent directory traversal, and tenant vector spaces are strictly partitioned.

---

## 4. Unified System 1 Decision Endpoint (`POST /v1/systemone`)

`axil-auren` serves **`POST /v1/systemone`** (and `/api/v1/systemone/`) as the default System 1 decision engine across the pure-C stack. Unlike generative chat completions, `systemone` operates in a **single forward pass with 0 generated decode tokens** (~5–15 ms latency, 0% JSON parse errors).

It unifies:
1. **Choice Gating**: direct logit/embedding evaluation for binary / categorical choices (e.g. `["yes", "no"]`).
2. **Nearest-Exemplar Matching**: in-memory SIMD cosine similarity over cached vector embeddings.
3. **Structured Question Evaluation**: Jev-compatible question schema for conversational memory classification.

Legacy endpoints (`/v1/classify` and `/v1/systemzero`) have been completely purged in favor of this single, clean cognitive endpoint.

---

## 5. Semantic Classification Decision Surfaces & Audit (`pi-mm` & Historical `pi-quest`)

> **Lifecycle note:** `pi-quest` was retired and removed in Phase 5 of `docs/archive/CODEBASE_IMPROVEMENT_ROADMAP.md`. Its rows below are preserved as historical latency & design reference; only the `pi-mm` surfaces remain active.

### Classification Surfaces
`pi-mm` leverages `POST /v1/systemone` for fast, zero-disk, SIMD-accelerated decisions:

| Surface | Extension | Status | Role | Kinds / Labels | Measured Latency |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Conversational Capture** | `pi-mm` | Active | Write-path: decides if a conversational statement is worth storing | `remember` vs `skip` | ~15 ms |
| **Recall Intent** | `pi-mm` | Active | Read-path: detects if user prompt queries past decisions or lore | `recall_past` vs `standalone` | ~17 ms |
| **Local Abstraction Synthesis** | `pi-mm` | Active | Zero-config chat synthesis for L2 invariants and L3 principles (`/v1/chat/completions`) | `smollm` chat completion | ~300 ms |
| **Quest Creation Intent** | `pi-quest` | *(Retired)* | Determined if user input requested a substantive software engineering task | `quest` vs `conversation` | ~18 ms |
| **Quest Difficulty Tiering** | `pi-quest` | *(Retired)* | Automatically tiered incoming quests into execution complexity | `trivial`, `standard`, `complex` | ~18 ms |
| **Quest Kind Gating** | `pi-quest` | *(Retired)* | Distinguished analytical research tasks from code implementation tasks | `standard` vs `analysis` | ~16 ms |
| **Operator Steering Triage** | `pi-quest` | *(Retired)* | Classified mid-flight user steering during quest execution | `advance`, `abort`, `constraint`, `subquest_*`, `handoff`, `refinement` | ~15 ms |
| **Plan Step Quality** | `pi-quest` | *(Retired)* | Verified implementation plan steps against verification exemplars | `verify`, `edit`, `investigate`, etc. | ~16 ms |

### Audited Candidate Surfaces (Implementation Roadmap & Live Metrics)

The following decision points were audited as prime candidates for `POST /v1/systemone` (items 1, 2, and 5 apply to active `pi-mm`; items 3–4 are preserved historical notes from `pi-quest`):

1. **Standing Directives & Operational Invariants (`isStandingDirective`)** — *`pi-mm` (Tier 1, Highest ROI)*:
   - Replaces English-only regex `/(?:always\s+remember|never\s+use|our\s+rule\s+is|standing\s+rule|invariant:)/i` with `["standing_directive", "transient_task"]`.
   - Empirically verified on live `axil-auren`: catches natural English (*"Make sure we never write raw SQL in handlers"*, similarity 0.937, margin +0.349) and Portuguese (*"Regra aqui: em todo arquivo novo, use a licença BSD-2-Clause"*, similarity 0.809) with zero false positives on transient tasks.
2. **Open-Ended Overview vs. Targeted Recall (`isDirectMemoryQuestion`)** — *`pi-mm` (Tier 1, High ROI)*:
   - Replaces fragile regex with `["overview_query", "specific_query"]`.
   - Accurately routes open-ended synthesis requests to multi-resolution timeline mipmaps rather than running empty lexical keyword scans.
3. **Fine-Grained Quest Kinds (`classifyQuestKind`)** — *`pi-quest` (Retired — historical audit note)*:
   - Expanded binary `standard`/`analysis` to `["feature", "bugfix", "refactor", "docs", "analysis"]`.
   - Dynamically tailored verification requirements (e.g. bugfixes require regression test commands; docs quests do not require binary test receipts).
4. **Mid-Quest Tangent Triage (`triageInQuestRequest`)** — *`pi-quest` (Retired — historical audit note)*:
   - Classified non-sigil remarks during an active quest into `["in_scope_refinement", "tangent_subquest", "unrelated_query"]` to prevent plan bloat.
5. **Consolidation Candidate Pruning (`consolidate`)** — *`pi-mm` (Tier 3, Token Optimization)*:
   - Pre-filters candidate episode clusters (`"generalizable_invariant"` vs `"narrow_bugfix"`) to prune dead ends before spending tokens on generative synthesis.

