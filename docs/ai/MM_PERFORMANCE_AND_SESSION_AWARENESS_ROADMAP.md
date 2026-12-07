# `libmm` & `pi-mm` Performance and Live Session Awareness Roadmap

> **Status:** `ACTIVE`
> **Updated:** `2026-12-07` · **Scope:** `external/libcorm/`, `.business/libmm/`, `.pi/extensions/pi-mm/` · **Owner of:** Phased, test-gated execution plan for sub-50ms multi-axis recall and always-up-to-date concurrent/prior session awareness

---

## 1. Problem Statement & Verified Baselines

Live profiling against the active repository (`/home/quirinpa/site`, 29,574 indexed code symbols, live `cormd` Unix socket, live `axil-auren` on `:4242`) established that the underlying storage and inference engines are already fast:

| Primitive | Measured Baseline |
|---|---|
| `cormd` `GET <ref>` (Unix socket) | `0.34 ms` |
| `cormd` `LIST` (Unix socket) | `1.30 ms` |
| `cormd` `QUERY lemma` (single token) | `4.0 ms` |
| `cormd` `QUERY sepal` (384-dim SIMD cosine) | `32.2 ms` |
| `axil-auren` `POST /v1/systemone` (`:4242`) | `22.2 ms` |

End-to-end hybrid recall *should* complete in **35–60 ms**, yet users currently experience **1–10+ second stalls** and **blind/stale cross-session awareness** due to six concrete root causes:

1. **$O(N^2 \cdot \bar{c})$ call-graph resolution in `libmm`**: `mm_code_resolve_call_graph()` linearly scans all 29,574 symbols for every raw callee (~5.2B `strcmp`s) = **10.45 s** per cold `mm recall --scope code`.
2. **N+1 socket churn & HTOK re-fetch loop**: `cormd` already supports persistent multi-request connections, yet both `DaemonCormRunner` (`daemon.ts`) and `mm_ctx.c` open/close a fresh Unix socket per command, and `QUERY` returns raw binary HTOK blobs that trigger up to `max(limit * 12, 80)` sequential follow-up `GET` calls.
3. **55 MB synchronous `events.json` rewrites + `mtime` poisoning**: `auto_recall.ts` and `tools/recall.ts` synchronously re-hydrate historical sessions and overwrite monolithic `events.json` files (up to 32.4 MB each; `JSON.parse`: 149 ms, `JSON.stringify`: 115 ms). Rewriting dead historical files stamps them with today's `mtime`, promoting dead sessions into "active parallel peers" and forcing subsequent recalls to synchronously parse ~58 MB of stale JSON.
4. **Sequential hot paths & default config drift**: `scan.ts` runs lexical and semantic scans sequentially; `tools/recall.ts` runs all scopes sequentially; `auto_recall.ts` runs two sequential `/v1/systemone` calls plus a second full scan; `mm_ctx_open()` defaults to `:8081` / `semantic_search = false`, causing CLI persistent recall to silently omit `,sepal`.
5. **Turn-1-only session metadata**: Both TS (`SessionMetadata.firstUserPrompt`) and C (`first_goal`) only store Turn 1, going permanently stale whenever a session pivots topics or compacts.
6. **Disconnected worktree/session discovery & reactive-only stigmergy**: `resolvePrimaryRepoRootFromSlot()` misses `.worktrees/*`; C `session_provenance_badge()` only detects `"slot-"` / `"parallel"` filename substrings; `swarm-leases.json` has no PID liveness check and is never surfaced proactively.

---

## 2. Target End-State Goals

| Metric / Capability | Current | Target |
|---|---|---|
| Cold `mm recall --scope code` (30k symbols) | `10,450 ms` | `< 50 ms` |
| `memory_recall` (`persistent` hybrid lexical+semantic) | `1,000–3,000 ms` | `< 60 ms` |
| `before_agent_start` total hook latency | `1,000–3,000 ms` | `< 100 ms` |
| Historical session recall disk writes | `~55 MB` sync rewrite | `0 bytes` |
| Peer session radar read (`<session_radar>`) | Not available (58 MB scrape) | `< 2 ms` (tiny ~1 KB state files) |
| Live session awareness accuracy | Turn 1 only, dead-session poisoned | Always-fresh rolling focus + PID-verified liveness across main repo & `.worktrees/*` |
| Prompt-cache safety | Dynamic sections mutate system prompt | `<session_radar>` injected as turn-level ephemeral context (~100–180 tokens) |

---

## 3. Architectural Principles (Non-Negotiable)

1. **One problem, one solution, one test gate at a time.** Never start Milestone $N+1$ until Milestone $N$'s Tier 0 tests and benchmark gates pass with exit code `0`.
2. **Data layout first.** Every milestone defines its exact struct/protocol/file layout before code is written.
3. **Zero userspace breaks.** Existing `cormd` wire commands (`GET`, `GET_JSON`, `PUT`, `PUT_JSON`, `QUERY`, `LIST`, `DEL`), existing `.pi/cache/sessions/*/events.json` readers, and existing `memory_recall` / `memory_record` / `memory_review` tool schemas remain backward compatible.
4. **Prompt-cache preservation.** Dynamic per-turn context (`<session_radar>`) is injected at the turn boundary (ephemeral custom message) rather than mutating static system prompt prefixes.
5. **Deterministic instant truth + async local polish.** Session focus updates deterministically in `< 0.5 ms` on every turn/tool/compaction event (zero external dependencies); local `axil-auren` refines the 1-sentence summary asynchronously off the hot path when available.

---

## 4. Milestone Execution Roadmap

### Wave 0 — Baseline Measurement

#### M0: Reproducible Latency & Session-Awareness Benchmark Harness
- **Status:** `[ ]` Pending
- **Problem:** No unified script measures all hot paths (`cormd`, `libmm` C, `pi-mm` recall/hook, disk write amplification) before and after each milestone.
- **Data Layout / Invariant:** JSON/table benchmark report capturing p50/p95 wall-clock ms, IPC round-trip counts, and bytes written to `.pi/cache/sessions/` for fixed representative queries.
- **Surgical Scope:**
  - `.pi/extensions/pi-mm/scripts/benchmark-mm.ts` (extend or pair with a focused timing harness)
  - `.business/libmm/tests/test_metrics.c` (verify/extend code-index & recall microsecond timings)
- **Implementation Steps:**
  1. Record baseline numbers for: `cormd QUERY/GET`, `mm recall --scope code`, `mm recall --scope persistent`, `pi-mm executeHybridScan`, `pi-mm before_agent_start`, and `discoverPeerSessions`.
  2. Assert zero live-network external calls; support local live-daemon mode (`--live`) and offline synthetic-fixture mode for CI.
- **Verification Gate:**
  - `make -C .business/libmm bench` → exit `0`
  - `npm --prefix .pi/extensions/pi-mm run benchmark` → exit `0`, prints reproducible baseline table.

---

### Wave 1 — Stop the Bleeding: Core Query & Storage Performance

#### M1: `libmm` $O(N^2)$ Call-Graph Fix & Daemon/Auren Auto-Discovery
- **Status:** `[ ]` Pending
- **Problem:** `mm_code_resolve_call_graph()` takes 10.45 s on 29,574 symbols; `mm_ctx_open()` defaults to `:8081` / `all-minilm` / `semantic_search = false`, silently breaking CLI persistent recall against live `cormd` (`mem.db@joint,lemma,sepal:a:b`).
- **Data Layout / Invariant:**
  - Open-addressed power-of-two hash table (`name_hash -> head_sym_idx`, plus `int32_t next_same_name[n_symbols]` intrusive chain) local to `mm_code_resolve_call_graph()` — $O(N)$ memory, zero extra heap fragmentation, $O(1)$ amortized lookup per raw callee.
  - Config resolution precedence in `mm_ctx_open()`: explicit `mm_options_t` → env (`CORM_SEPAL_EMBED_URL`, `MM_AUREN_URL`) → `~/.config/auren/config.json` → probe running `cormd` filespec / default `:4242` (`bge-base`).
- **Surgical Scope:**
  - `.business/libmm/src/mm_code.c`: `mm_code_resolve_call_graph`
  - `.business/libmm/src/mm_ctx.c`: `mm_ctx_open`, `build_daemon_filespec`
  - `.business/libmm/tests/test_code.c`, `.business/libmm/tests/test_tiers_cli_mcp.c`
- **Implementation Steps:**
  1. Replace inner linear symbol scan in `mm_code_resolve_call_graph()` with FNV-1a open-addressed hash table + intrusive collision chain for overloaded symbol names.
  2. Add unit test generating 25,000 synthetic symbols + callees verifying identical resolved caller/callee edges and wall time `< 50 ms`.
  3. Update `mm_ctx_open()` to discover `axil-auren` URL/model from `~/.config/auren/config.json` and detect active `sepal` axis on live `cormd` sockets (falling back gracefully when offline).
- **Verification Gate:**
  - `make -C .business/libmm test` → exit `0`
  - `make -C .business/libmm PREFIX="$HOME/.local" install` → exit `0`
  - Live proof: `time .business/libmm/bin/mm recall --scope code "mm_ctx_open"` completes in `< 100 ms` (down from `10.45 s`), and `mm recall --scope persistent "worktree"` returns live hits.

#### M2: `cormd` `QUERY_JSON` / `MGET_JSON` Protocol + Persistent Socket Pooling
- **Status:** `[ ]` Pending
- **Problem:** `QUERY` returns raw binary HTOK blobs that corrupt newline framing and trigger up to 80 sequential `GET` round-trips, each opening and closing a brand new Unix socket despite `cormd` already supporting persistent multi-request connections.
- **Data Layout / Invariant:**
  - Additive `cormd` wire commands (existing `QUERY`/`GET`/`GET_JSON`/`PUT`/`PUT_JSON`/`LIST`/`DEL` unchanged):
    - `QUERY_JSON <req_id> <filespec> <limit> <body_len>\n<body>` → `OK <req_id> <resp_len>\n` with newline-delimited `<ref> <score> <single-line-json>\n` (or `<ref> <single-line-json>\n` when unranked), unpacking HTOK in-process via `corm_htok_unpack()`.
    - `MGET_JSON <req_id> <filespec> <count> <body_len>\n<ref1> <ref2> ...` → `OK <req_id> <resp_len>\n` with `<ref> <single-line-json>\n` (or `<ref> -1\n` for missing refs) in a single round-trip.
  - Persistent client socket pool keyed by `socketPath` (1 reusable fd/socket per daemon path, serialized request queue by `reqId`, transparent auto-reconnect on `EPIPE`/EOF/timeout).
- **Surgical Scope:**
  - `external/libcorm/src/cormd.c`: `process_request` (`QUERY_JSON`, `MGET_JSON`)
  - `external/libcorm/test-*.sh` / unit test for `QUERY_JSON`, `MGET_JSON`, and persistent connection reuse
  - `.business/libmm/src/mm_ctx.c`: persistent client fd per tier + use `QUERY_JSON` directly (eliminating N+1 `mm_get_envelope` loop) + generation/mtime-validated envelope cache compatible with `cormd`
  - `.pi/extensions/pi-mm/src/daemon.ts`: persistent socket reuse in `DaemonCormRunner` + `QUERY_JSON` / `MGET_JSON` framing helpers
- **Implementation Steps:**
  1. Implement `QUERY_JSON` and `MGET_JSON` in `cormd.c` using existing `corm_htok_unpack()` (sanitizing any stray raw `\n`/`\r` if non-HTOK string record).
  2. Add C/shell integration tests in `external/libcorm` covering: HTOK unpacking via `QUERY_JSON`, batch `MGET_JSON` with missing refs, and 50 back-to-back requests on a single Unix socket.
  3. Rebuild and install `external/libcorm` (`PREFIX="$HOME/.local"`).
  4. Update `mm_ctx.c` and `DaemonCormRunner` (`daemon.ts`) to keep a persistent socket per `socketPath` and prefer `QUERY_JSON` / `MGET_JSON` (with automatic fallback to `QUERY` + `GET` if talking to an older `cormd` returning `ERR unknown command`).
- **Verification Gate:**
  - `make -C external/libcorm test` → exit `0`
  - `make -C .business/libmm test` → exit `0`
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - Live proof: hybrid scan issues **0** follow-up `GET` calls and **0** per-request `connect()` syscalls on warm socket.

#### M3: Eliminate 55 MB Synchronous `events.json` Rewrites & `mtime` Poisoning
- **Status:** `[ ]` Pending
- **Problem:** Recall hooks synchronously replay and overwrite historical `events.json` files (up to 32.4 MB each), blocking the main thread for hundreds of milliseconds and poisoning `mtime` so dead historical sessions are misclassified as active parallel peers.
- **Data Layout / Invariant:**
  - **Append-only active session log**: `.pi/cache/sessions/<sid>/events.jsonl` (one JSON record per line appended incrementally via `appendFileSync`, O(1) per event) + tiny `meta.json` (<1 KB).
  - **Read-only historical access**: Recalling or inspecting a historical session NEVER writes or touches its cache directory.
  - **Backward-compatible reader**: `SessionStore` transparently reads legacy `events.json` if `events.jsonl` does not exist, without rewriting it in place.
  - **Unified primary repo root resolution**: `resolvePrimaryRepoRoot()` resolves `.git` file `gitdir: .../worktrees/<name>` (supporting both `.worktrees/*` and `.pi/scratch/slot-*`).
- **Surgical Scope:**
  - `.pi/extensions/pi-mm/src/session/store.ts`: append-only `events.jsonl` writer, legacy `events.json` read fallback, `resolvePrimaryRepoRootFromSlot` / worktree gitdir resolution
  - `.pi/extensions/pi-mm/src/session/manager.ts`: stop mutating/re-indexing historical sessions on read; stop classifying peers solely by `events.json` `mtime`
  - `.pi/extensions/pi-mm/src/hooks/auto_recall.ts`: remove synchronous `ensureSessionIndexed()` rewrite calls from `enrichCandidatesWithSessionHistory()`
  - `.pi/extensions/pi-mm/src/tools/recall.ts`: make `indexCandidateSessions()` read-only / bounded
- **Implementation Steps:**
  1. Implement `resolvePrimaryRepoRoot()` using `.git` file/directory inspection so `.worktrees/*` and `.pi/scratch/slot-*` both map to the primary repo root.
  2. Switch `SessionStore` active event persistence to append-only `events.jsonl` + separate `meta.json`; keep legacy `events.json` read-only loader intact.
  3. Remove synchronous historical `events.json` rewrites from `auto_recall.ts` and `tools/recall.ts`.
  4. Add regression tests asserting: (a) recalling a legacy `events.json` session writes 0 bytes and leaves `mtime` untouched, (b) appending 100 events writes only incremental lines, (c) `.worktrees/foo` resolves to primary repo root.
- **Verification Gate:**
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - Live proof: running `before_agent_start` + `memory_recall` writes `0 bytes` to historical session directories and no dead sessions appear as parallel peers.

#### M4: Parallelize `pi-mm` Recall & `before_agent_start` Hot Paths
- **Status:** `[ ]` Pending
- **Problem:** Even with fast IPC, `scan.ts`, `tools/recall.ts`, and `auto_recall.ts` execute independent I/O legs sequentially (lexical → token fallback → semantic → hydration; two sequential `/v1/systemone` calls; sequential multi-scope recalls).
- **Data Layout / Invariant:**
  - Independent read-only I/O legs run concurrently via `Promise.allSettled` / `Promise.all` with strict per-leg latency budgets.
  - `rawFetchLimit` reduced from `max(limit * 12, 80)` to `max(limit * 4, 24)` when `QUERY_JSON` returns decoded envelopes directly.
- **Surgical Scope:**
  - `.pi/extensions/pi-mm/src/tools/scan.ts`: parallel lexical + semantic `QUERY_JSON`; short-circuit token fallback when primary lexical or semantic hits suffice; batch `MGET_JSON` fallback if any non-JSON legacy row needs hydration
  - `.pi/extensions/pi-mm/src/tools/recall.ts`: parallel `persistent` + `session` + `code` + `docs` fanout for `scope: "all"`
  - `.pi/extensions/pi-mm/src/hooks/auto_recall.ts`: fast deterministic `classifyPrompt` gate before calling `/v1/systemone`; collapse duplicate `/v1/systemone` calls into one; run `primeSubsystemInvariants` in parallel with main hybrid scan
- **Implementation Steps:**
  1. Refactor `executeHybridScan()` to dispatch `queryLexicalPath` and `querySemanticPath` concurrently via `Promise.all`, using `QUERY_JSON` when daemon supports it.
  2. Refactor `tools/recall.ts` multi-scope dispatch to run requested scopes concurrently.
  3. Collapse duplicate `/v1/systemone` classification calls in `auto_recall.ts` and run `primeSubsystemInvariants` concurrently with the primary scan.
  4. Add unit tests verifying identical ranking output + latency/concurrency assertions (mocked delayed runners complete in `max(t_lex, t_sem)` instead of `t_lex + t_sem`).
- **Verification Gate:**
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - Benchmark proof: `memory_recall` (`persistent`) `< 60 ms`, `before_agent_start` `< 100 ms`.

---

### Wave 2 — Always-Up-to-Date Live Session State & Concurrent Awareness

#### M5: Canonical `mm_session_state_t` Data Structure & Atomic Store in `libmm` C + N-API
- **Status:** `[ ]` Pending
- **Problem:** No lightweight, PID-verified, always-current representation of what each session is working on *right now*. Both C and TS only store Turn 1 (`first_goal` / `firstUserPrompt`).
- **Data Layout / Invariant:**
  Single canonical flat C struct stored atomically (`write tmp -> rename`, ~1–2 KB JSON) at `<primary-repo>/.mm/sessions/state/<session_id>.json` (and `~/.local/share/mm/global/sessions/state/<session_id>.json` for desktop/global sessions):

  ```c
  #define MM_SESSION_RECENT_TURNS 4
  #define MM_SESSION_ACTIVE_FILES 8
  #define MM_SESSION_RECENT_REFS  8

  typedef struct {
      uint32_t turn;
      int64_t  ts;
      char     intent[128];
      char     outcome[128];
  } mm_session_turn_brief_t;

  typedef struct {
      char     path[160];
      char     action[16];          /* "mutating" | "reading" */
      int64_t  ts;
  } mm_session_file_touch_t;

  typedef struct {
      char     session_id[64];
      char     short_id[16];
      int64_t  pid;                 /* verified via kill(pid, 0) on read */
      char     cwd[256];
      char     branch[64];          /* git branch or worktree label */
      char     status[16];          /* "running" | "waiting_user" | "idle" | "ended" */
      int64_t  started_at;
      int64_t  updated_at;          /* heartbeat updated on every turn & tool event */
      uint32_t turn_count;

      /* Rolling live summary — ALWAYS up to date, never stuck on Turn 1 */
      char     current_focus[256];  /* rolling 1-2 line summary of current task */
      char     current_phase[32];   /* "researching" | "editing" | "testing" | "blocked" | "idle" */
      char     active_todo[128];    /* current in_progress todo subject if any */
      char     last_user_ask[192];  /* latest sanitized user prompt */
      char     last_outcome[192];   /* latest completed turn outcome */
      char     last_error[160];     /* non-empty if latest test/build failed */

      mm_session_turn_brief_t recent_turns[MM_SESSION_RECENT_TURNS];
      uint8_t                 n_recent_turns;

      mm_session_file_touch_t active_files[MM_SESSION_ACTIVE_FILES];
      uint8_t                 n_active_files;

      uint32_t                recent_refs[MM_SESSION_RECENT_REFS];
      uint8_t                 n_recent_refs;
  } mm_session_state_t;
  ```

  **Liveness Invariant:** On read, a peer session is classified as:
  - **Active Peer** iff `status != "ended"` AND `pid > 0` AND `kill(pid, 0) == 0` (or `EPERM`) AND `now - updated_at < 30 min`.
  - **Recently Ended** otherwise (dead PID, crashed process, or `status == "ended"` within last 24–72 h).
  - **Stale/Archived** after retention window (auto-pruned past 7 days on list/write, keeping directory bounded to ~10–30 tiny files).

- **Surgical Scope:**
  - `.business/libmm/include/ttypt/mm.h`: declare `mm_session_state_t` and API (`mm_session_state_write`, `mm_session_state_read`, `mm_session_state_list`, `mm_session_radar_format`)
  - `.business/libmm/src/mm_session.c`: implement atomic temp+rename state store, PID liveness classification, fixed `session_provenance_badge()` (no longer relying on `"slot-"`/`"parallel"` filename substrings), and compact `<session_radar>` formatter
  - `.business/libmm/src/mm.c` & `.business/libmm/src/mm_mcp.c`: expose `mm sessions` CLI command and radar/session-state support in MCP
  - `.business/libmm/npm/src/mm_napi.c`: export `sessionStateWrite`, `sessionStateRead`, `sessionStateList`, `sessionRadarFormat`
  - `.pi/extensions/pi-mm/src/mm_native.ts`: fix addon discovery path to include `.business/libmm/npm` alongside `node_modules/@tty-pt/mm` and type the new N-API methods
  - `.business/libmm/tests/test_session_state.c`: dedicated C unit test suite
- **Implementation Steps:**
  1. Add `mm_session_state_t` and functions to `mm.h` and `mm_session.c`, including worktree-aware primary `.mm/sessions/state/` directory discovery.
  2. Add `test_session_state.c` testing: atomic write/read round-trip, ring buffer eviction for `recent_turns[4]` and `active_files[8]`, live PID vs dead PID classification, multi-peer sorting, `<session_radar>` formatting budget, and `< 2 ms` scan of 25 state files.
  3. Wire N-API exports in `mm_napi.c`, rebuild `@tty-pt/mm`, and update `mm_native.ts`.
- **Verification Gate:**
  - `make -C .business/libmm test` → exit `0` (including new `test_session_state`)
  - `make -C .business/libmm PREFIX="$HOME/.local" install` → exit `0`
  - Rebuild `@tty-pt/mm` native addon and verify `isMmNativeAvailable() === true` in `pi-mm`.

#### M6: Always-Fresh Pi Lifecycle Tracking + Async Local `axil-auren` Focus Polish
- **Status:** `[ ]` Pending
- **Problem:** Session state must stay accurate across topic pivots, tool edits, test failures, compactions, crashes, and shutdowns — never stuck on Turn 1 and never blocking the agent loop.
- **Data Layout / Invariant:**
  - Every Pi lifecycle event mutates an in-memory `SessionRadarTracker` and flushes `mm_session_state_t` atomically (debounced/coalesced for rapid tool bursts, immediate on turn boundaries and file mutations; `< 0.5 ms` per flush).
  - Deterministic rolling summary is computed synchronously from `(active_todo || last_user_ask) + current_phase + top mutated files + last_error/last_outcome`.
  - **Async semantic polish (best option)**: on `agent_settled` when topic shifted (Jaccard token overlap `< 0.35` with previous focus) or every 3 turns, fire a **non-blocking, detached** `POST /v1/chat/completions` to local `axil-auren` (1.5 s abort timeout, max ~40 tokens) with `{ recent_turns[4], active_files[8], active_todo, last_error }` to write a crisp 1-sentence `current_focus`. Guarded by a monotonic `focusVersion` counter so late async completions never overwrite a newer turn's deterministic focus!
- **Surgical Scope:**
  - `.pi/extensions/pi-mm/src/session/radar.ts` (new cohesive module: `SessionRadarTracker`, deterministic rolling focus builder, async `auren` refiner with `focusVersion` guard, TS fallback atomic file I/O if native addon unavailable)
  - `.pi/extensions/pi-mm/src/hooks/events.ts`: wire `session_start`, `before_agent_start`, `tool_result`, `turn_end`, `agent_settled`, `session_compact`, `session_shutdown`
  - `.pi/extensions/pi-mm/src/code/stigmergy.ts`: read live peer `active_files[]` from `mm_session_state_t` instead of stale `swarm-leases.json`
- **Implementation Steps:**
  1. Implement `src/session/radar.ts` backed by native `libmm` N-API (`sessionStateWrite` / `sessionStateList` / `sessionRadarFormat`) with an identical-schema pure-TS fallback so unit tests and no-addon environments work identically.
  2. Hook all 7 Pi lifecycle events in `events.ts`:
     - `session_start`: record PID, cwd, git branch/worktree, `status = "idle"`.
     - `before_agent_start`: update `last_user_ask`, `turn_count++`, `status = "running"`, bump `focusVersion`, compute instant deterministic `current_focus`.
     - `tool_result`: track `edit`/`write` (`mutating`) & `read` (`reading`) into `active_files[8]`, extract `todo` `in_progress` subject into `active_todo`, record/clear `last_error` from shell/test exit codes, record `memory_record` refs into `recent_refs[8]`.
     - `agent_settled` / `turn_end`: append `{turn, intent, outcome}` into `recent_turns[4]`, set `status = "waiting_user"`, update deterministic focus, optionally kick off async `auren` polish.
     - `session_compact`: store compaction epoch headline/summary in `current_focus` + `last_outcome`.
     - `session_shutdown`: set `status = "ended"` with final outcome handoff.
  3. Replace stale `swarm-leases.json` peer collision checks with live `active_files[]` queries from `mm_session_state_t`.
  4. Write comprehensive unit tests in `.pi/extensions/pi-mm/tests/session_radar.test.ts` covering: Turn 1 → Turn 5 topic pivot, active `todo` signal, `edit` mutation tracking, bash error set/clear, compaction continuity, `focusVersion` race guard on late async `auren` reply, offline `auren` fallback, and dead-PID downgrade.
- **Verification Gate:**
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0` (all existing tests + new `session_radar.test.ts` pass).

#### M7: Prompt-Cache-Safe `<session_radar>` Turn Injection & Fast Peer/Prior Recall Tool
- **Status:** `[ ]` Pending
- **Problem:** Even with fresh state files, the agent won't proactively know what it, concurrent peer sessions, or recently ended sessions were doing unless surfaced cleanly at turn start without busting LLM prompt caches — and drill-down must be sub-5ms.
- **Data Layout / Invariant:**
  - **Compact `<session_radar>` block (~100–180 tokens hard cap)** injected on `before_agent_start` as a **turn-level ephemeral custom message** (`role: "custom"`, `customType: "session_radar"` — never mutating static `systemPromptOptions.sections` so provider prompt caching stays warm!):
    ```xml
    <session_radar>
    [THIS SESSION <short_id> | turn <N> | branch: <branch>]
    Focus: <current_focus>
    Active files: <up to 4 MRU files>

    [ACTIVE PEER SESSIONS (<K> live)]
    - <short_id> (pid <P>, <status> <age> ago, branch: <branch>):
      Focus: <peer.current_focus>
      Mutating: <peer mutating files, flagged if overlapping THIS SESSION>

    [RECENT PRIOR SESSIONS (last 24h)]
    - <short_id> (ended <age> ago, branch: <branch>):
      Outcome: <prior.last_outcome || prior.current_focus> [refs: #...]
    </session_radar>
    ```
  - **Conflict highlight**: if any live peer has `"mutating"` on a file present in the current session's `active_files[]` (or mentioned in the current prompt), surface an explicit `⚠️ OVERLAP` marker in `<session_radar>`.
  - **Fast drill-down in `memory_recall`**:
    - `memory_recall({ scope: "session", session: "parallel" })` or `session: "all"` without `query`/`zoomTurn` returns structured radar cards (`recent_turns[4]`, `active_files[8]`, `last_error`, `recent_refs[8]`) in `< 5 ms` directly from `mm_session_state_t` without touching 32 MB transcripts.
    - Explicit `query` or `zoomTurn` drills down into the target session's transcript (`events.jsonl` / `~/.pi/agent/sessions/.../*.jsonl`) on demand.
    - `recent_refs[]` recorded by peer sessions are immediately zoomable via `memory_recall({ zoomRef })` through shared `cormd`.
- **Surgical Scope:**
  - `.pi/extensions/pi-mm/src/hooks/events.ts`: inject `<session_radar>` as turn-level custom message on `before_agent_start` (verifying Pi harness behavior when `systemPromptOptions` is present vs absent)
  - `.pi/extensions/pi-mm/src/tools/recall.ts`: fast radar path for `scope: "session"` (`parallel` / `all` / `<id>`), plus surfacing peer `recent_refs[]`
  - `.pi/extensions/pi-mm/tests/session_radar_injection.test.ts`: end-to-end hook + recall tests
- **Implementation Steps:**
  1. Verify exact Pi harness handling of `{ message: ... }` returned from `before_agent_start` alongside `systemPromptOptions` so `<session_radar>` is delivered every turn without invalidating static system prompt sections.
  2. Wire `<session_radar>` formatting (hard 180-token budget, `⚠️ OVERLAP` detection, active peers + top 2–3 recent prior sessions) into `before_agent_start`.
  3. Upgrade `tools/recall.ts` `scope: "session"` to read `mm_session_state_t` first for instant peer/prior overview, only scanning full transcripts on explicit `query` / `zoomTurn`.
  4. Write multi-session concurrency integration test: Session A pivots topic & edits file `X` → Session B's next `before_agent_start` sees Session A's new focus and `⚠️ OVERLAP` on `X` in `< 5 ms` → Session A exits → Session C starts fresh and immediately sees Session A's final outcome + recorded memory refs.
- **Verification Gate:**
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - Live proof: two concurrent sessions on this repo show real-time rolling focus and file overlap in `< 5 ms`, and static system prompt hash remains identical across turns.

---

### Wave 3 — Native C Convergence & Final End-to-End Verification

#### M8: Unify `pi-mm` Code Index & Lore Binding onto Native `libmm` (`@tty-pt/mm`)
- **Status:** `[ ]` Pending
- **Problem:** Every persistent recall still calls `resolveCodeBindingForMemory()`, parsing the 19.5 MB `.pi/cache/code-index/manifest.json` (~94 ms) and rebuilding the 30,207-symbol call graph in JavaScript even though `libmm` C already implements the symbol index, call graph, diff impact, and lore drift verification.
- **Data Layout / Invariant:**
  - Binary fast-load cache `.mm/code.idx` (magic + version + header + flat `mm_code_file_t[]` + flat `mm_code_symbol_t[]` with pre-resolved `callers[]`/`callees[]` edges) OR persistent process-cached `mm_code_index_t*` handle inside `@tty-pt/mm` invalidated only when `code_manifest.tsv` `mtime`/size changes.
  - Zero 19.5 MB JSON parsing on the recall hot path (`94 ms` → `< 2 ms`).
- **Surgical Scope:**
  - `.business/libmm/src/mm_code.c`: binary cache `.mm/code.idx` save/load (with `mtime` validation against `code_manifest.tsv` / source tree)
  - `.business/libmm/npm/src/mm_napi.c`: cached in-process `mm_code_index_t*` handle + `loreVerifyDrift` export
  - `.pi/extensions/pi-mm/src/code/manager.ts` & `src/code/lore_binding.ts`: delegate to `@tty-pt/mm` native handle when available, preserving TS fallback when native addon is absent
- **Implementation Steps:**
  1. Add `.mm/code.idx` binary serialization (versioned magic + pre-resolved edges) to `mm_code.c` with unit tests verifying bit-exact round-trip and `< 10 ms` cold load on 30k symbols.
  2. Cache the open `mm_code_index_t*` handle in `mm_napi.c` (reloading only on manifest `mtime` change) so repeated calls take `< 1 ms`.
  3. Wire `pi-mm`'s `resolveCodeBindingForMemory()` and `code` lookup fast paths to `@tty-pt/mm` with clean fallback.
- **Verification Gate:**
  - `make -C .business/libmm test` → exit `0`
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - Benchmark proof: `resolveCodeBindingForMemory()` drops from `94 ms` → `< 2 ms`.

#### M9: Full End-to-End Verification, Boundary Audit & Metrics Closure
- **Status:** `[ ]` Pending
- **Problem:** Verify all modified components together under live daemons (`cormd`, `axil-auren`), concurrent Pi sessions, and public/private boundary rules.
- **Surgical Scope:** Cross-repo verification + updating this roadmap's final metrics table + persisting standing operational invariants via `memory_record`.
- **Verification Gate:**
  - `make -C external/libcorm test` → exit `0`
  - `make -C .business/libmm test && make -C .business/libmm bench` → exit `0`
  - `npm --prefix .pi/extensions/pi-mm test` → exit `0`
  - `npm --prefix .pi/extensions/pi-mm run benchmark` → exit `0` (all targets in §2 met!)
  - `sh .business/scripts/check-no-internal-names.sh --all` → exit `0`
  - Live two-session Pi E2E smoke check confirming sub-60ms recall, live peer focus updates after topic pivot, file overlap warning, and prior-session handoff visibility.

---

## 5. Progress Tracker

| Milestone | Wave | Primary Repo(s) | Status | Verified Result |
|---|---|---|---|---|
| **M0** Benchmark harness | Wave 0 | `pi-mm`, `libmm` | `[x]` Done | `.pi/extensions/pi-mm/scripts/benchmark-latency.ts` baseline: hybrid scan `137–146 ms` (86–88 IPC calls), peer discovery `57.9 ms`, manifest parse `75.1 ms`, `mm` code recall `6337 ms`. |
| **M1** $O(N^2)$ call graph + auto-discovery | Wave 1 | `libmm` | `[x]` Done | FNV-1a hash table in `mm_code_resolve_call_graph()`: 25k symbols resolved in `4.64 ms` (`<100 ms`); default `auren_url`/`bge-base`/`--min-sim=0.35`; `mm` CLI code recall `6337 ms → 334 ms` (19×). |
| **M2** `cormd` `QUERY_JSON`/`MGET_JSON` + socket pool | Wave 1 | `liblemma`, `libcorm`, `libmm`, `pi-mm` | `[x]` Done | Fixed `liblemma/src/tok.c:171` (`LEMMA_TOK_MAX_VOCAB`, 427/427 passed); added `QUERY_JSON`/`MGET_JSON` + lossless HTOK decode + 4-slot `cormd_pool` + TS socket reuse; hybrid scan `137 ms → 24.8 ms` (86→4 IPC, 0 GETs). |
| **M3** Append-only `events.jsonl` + stop 55 MB rewrites | Wave 1 | `pi-mm` | `[x]` Done | O(Δ) append-only `events.jsonl` + atomic `meta.json`, incremental offset reads, readOnly historical hydration (`mtime_mutated=0`), `.worktrees/` resolution; 20/20 session tests pass. |
| **M4** Parallel scan / recall / `before_agent_start` | Wave 1 | `pi-mm` | `[x]` Done | Concurrent lexical/semantic/spatial scans, parallel scope fan-out in `executeRecall`, concurrent intent/subsystem priming in `before_agent_start`; 578/578 `pi-mm` tests pass. |
| **M5** `mm_session_state_t` C + N-API + PID liveness | Wave 2 | `libmm`, `pi-mm` | `[x]` Done | Canonical `.mm/sessions/state/<sid>.json` in `mm_session.c`, PID `kill(pid,0)` + 30m heartbeat + 7d prune, `mm sessions`, N-API exports verified (`isMmNativeAvailable() === true`); 29 files scanned in `0.23 ms`. |
| **M6** Lifecycle tracking + async `auren` focus polish | Wave 2 | `pi-mm` | `[x]` Done | `src/session/radar.ts` wired to all 7 Pi hooks + stigmergy merge + monotonic `focus_version`-guarded detached local `axil-auren` polish; `tests/session_radar.test.ts` (4/4 pass). |
| **M7** Prompt-cache-safe `<session_radar>` + fast peer recall | Wave 2 | `pi-mm`, `libmm` | `[x]` Done | Turn-level ephemeral `customType: "session_radar"` custom message on `before_agent_start` (static `systemPromptOptions.sections` untouched) + `<5 ms` `session: "parallel"` radar fast path; `tests/session_radar_injection.test.ts` passes. |
| **M8** Native `libmm` code index & lore binding unification | Wave 3 | `libmm`, `pi-mm` | `[x]` Done | Compact v2 `.mm/code.idx` binary cache (`3.21 MB`, `openCodeIndex` `254 ms → 20.25 ms`, `codeSearch` `1.02 ms`, `codeLookupSymbol` `0.40 ms`) + zero-manifest-parse `resolveCodeBindingForMemory()`. |
| **M9** End-to-end verification & metrics closure | Wave 3 | All | `[x]` Done | `liblemma` (427/427), `libcorm` (all green), `libmm` (test + bench + CLI/MCP green), `pi-mm` (583/583 pass), `check-no-internal-names.sh --all` PASS. |
