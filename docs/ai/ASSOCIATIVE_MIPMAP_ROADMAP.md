# Associative Memory Mipmap Roadmap

## 1. Problem Statement

Current persistent memory retrieval (`pi-mm` / Memory Mipmaps) relies primarily on direct query matching (lexical + semantic) at turn time. This creates two structural failure modes:

1. **Cold-Start Blindness:** A new session does not automatically know which active decisions, ongoing topics, or key personal/project facts exist unless the user explicitly asks about them using the right keywords.
2. **Missing Associative Recall ("Christmas Tree" Activation):** Human memory is associative. Remembering a person's spouse, a parish, or a subsystem immediately activates the connected person, decision, or constraint. Flat top-K retrieval returns isolated hits and misses 1-hop or 2-hop neighbors whose text does not overlap with the prompt.
3. **Context Pollution:** Stale test entries or low-salience observations can occupy scarce prompt slots while high-salience decisions stay buried.

---

## 2. Target Architecture

Combine **hierarchical compression (Mipmaps)** with **spreading-activation graph traversal**:

- **Root Mipmap (L0 Atlas — Always Loaded at Session Start):**
  A compact, token-budgeted map (~300–500 tokens) of active domains, key people/entities, and open decisions/anchors. Each entry carries only a short title, domain tag, salience score, and ref ID. Every new session starts oriented without guessing what to query.
- **Entity & Concept Graph (Associative Links):**
  Memories are linked to normalized entities (people, projects, subsystems, files, topics) and to each other via typed, weighted edges (`MENTIONS`, `RELATED_TO`, `DECIDES`, `SUPERSEDES`, `CO_RETRIEVED`).
- **Spreading Activation Recall (1–2 Hops):**
  When a query matches seed memories or entities, activation spreads across outgoing edges with exponential decay (`score_hop = parent_score * edge_weight * decay_factor`). Neighboring memories above threshold are fused into the recall result and ranked alongside direct hits.
- **On-Demand Mipmap Zoom (L1 -> L2 -> Raw):**
  Only activated branches expand from L0 summary -> L1 distilled findings -> L2 full evidence/source turns, keeping token usage tight.

---

## 3. Data Layout First

Minimal, cache-friendly schema additions to the memory store:

```c
typedef enum {
	MM_EDGE_MENTIONS = 1,      /* memory -> entity */
	MM_EDGE_RELATED = 2,       /* memory <-> memory or entity <-> entity */
	MM_EDGE_DECIDES = 3,       /* decision -> topic/subsystem */
	MM_EDGE_SUPERSEDES = 4,    /* newer memory -> older memory */
	MM_EDGE_CO_RETRIEVED = 5   /* Hebbian reinforcement on joint recall */
} mm_edge_kind_t;

typedef struct {
	uint64_t id;
	uint8_t  kind;             /* person, project, subsystem, file, topic */
	char     canonical[96];    /* normalized canonical name */
	uint32_t mention_count;
	uint64_t last_seen_ts;
} mm_entity_t;

typedef struct {
	uint64_t src_id;
	uint64_t dst_id;
	uint8_t  src_type;         /* 0 = memory ref, 1 = entity */
	uint8_t  dst_type;
	uint8_t  kind;             /* mm_edge_kind_t */
	float    weight;           /* [0.0, 1.0], reinforced on co-access */
	uint64_t updated_ts;
} mm_edge_t;

typedef struct {
	uint64_t ref_id;
	uint8_t  mip_level;        /* 0 = L0 atlas line, 1 = distilled, 2 = full */
	float    salience;         /* anchor + recency + confirmation - decay */
	uint8_t  pinned;           /* explicit operator anchor */
	char     headline[120];
} mm_atlas_entry_t;
```

---

## 4. Implementation Phases

### Phase 1 — Root Mipmap (L0 Atlas) & Hygiene
- **Goal:** Every new session starts with a clean, high-signal map of active knowledge.
- **Deliverables:**
  - Add `mm_atlas_build(budget_tokens)` returning top-N active anchors, decisions, and domain clusters (title + ref ID + 1-line summary).
  - Filter out unconfirmed test/probe entries and superseded/obsolete refs from session-start and per-turn context injection.
  - Add automatic salience decay for unaccessed non-pinned memories, with a review/archive path.
- **Verification:** Unit tests verifying deterministic budget enforcement, exclusion of obsolete/test refs, and < 5 ms cold-start query latency.

### Phase 2 — Entity Extraction & Explicit Edge Storage
- **Goal:** Build the associative graph incrementally on every `record` and `review`.
- **Deliverables:**
  - Implement lightweight deterministic entity extraction (people, subsystems, file paths, tags, explicit `[[entity]]` or `tags` fields) without requiring an external LLM call on the hot path.
  - Persist `mm_entity_t` and `mm_edge_t` tables in the memory store with indexed adjacency lookups (`src_id`, `dst_id`).
  - Backfill edges for existing memories via an idempotent migration command.
- **Verification:** Standalone unit tests for entity normalization, edge upsert/deduplication, and backfill idempotency.

### Phase 3 — Spreading-Activation Recall (1–2 Hops)
- **Goal:** Recalling one node lights up its associative neighborhood.
- **Deliverables:**
  - Extend `recall` with a bounded breadth-first spreading-activation pass (default `max_hops = 2`, `decay = 0.55`, `max_neighbors = 16`).
  - Fuse direct lexical/semantic scores with graph activation scores using Reciprocal Rank Fusion (RRF) or weighted max-pooling.
  - Add Hebbian reinforcement: when two memories are jointly retrieved and marked helpful/confirmed, increment their `MM_EDGE_CO_RETRIEVED` weight (clamped to `1.0`).
  - Expose graph hop provenance in recall output (e.g. `via entity: <name> (hop 1)`).
- **Verification:** Associative recall test suite: query Entity A (e.g. spouse/parish/subsystem) -> assert Memory B (connected only via Entity A, zero keyword overlap) ranks in top 5.

### Phase 4 — Hierarchical Mipmap Zoom & Consolidation
- **Goal:** Smoothly zoom from broad context to deep detail without blowing up context windows.
- **Deliverables:**
  - Automatically maintain L0 (1-line headline), L1 (distilled findings), and L2 (full record + linked sessions) representations.
  - Periodically cluster dense subgraphs into higher-level domain summary nodes (true mipmap pyramid) so the L0 Atlas stays compact as total memory grows into the thousands.
  - Support `recall zoom:<ref>` and `recall neighbors:<ref>` for explicit graph walking.
- **Verification:** Scaling benchmark at 10k memories / 50k edges confirming sub-20 ms recall and stable L0 Atlas token size.

### Phase 5 — Epistemic Lifecycle & Operator Controls
- **Goal:** Keep the graph trustworthy over months and years.
- **Deliverables:**
  - Propagate `supersede` and `contradict` reviews along `MM_EDGE_SUPERSEDES` edges so outdated branches dim automatically while replacements inherit relevant entity links.
  - Add CLI / voice commands to pin, unpin, link, or inspect associative clusters.
- **Verification:** End-to-end regression suite covering supersede propagation, conflict dimming, and zero-regression on existing `pi-mm` tests.

---

## 5. Success Metrics

- **Cold-start orientation:** New session recognizes active decisions and domains on turn 1 with <= 400 tokens of L0 Atlas overhead.
- **Associative hit rate:** >= 85% recall@5 on 1-hop and 2-hop zero-keyword-overlap association benchmarks.
- **Latency:** < 20 ms P99 for hybrid lexical + semantic + 2-hop spreading activation on 10k memories.
- **Signal-to-noise:** 0 obsolete or test-probe entries in session-start context.
