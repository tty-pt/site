# Testing — commands, prereqs, known failures, debug

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `Makefile`, `tests/**`, `mods/*/test.sh`, `scripts/check-*.sh` · **Owner of:** Test commands, tiered verification gates, server prerequisites, WASM/DOM debugging, and E2E anti-flake rules

How to run the test suites, what the server must look like, what fails
pre-existing, and how to write e2e assertions that don't flake.

## Iteration & verification rule: tiered gates (matches `AGENTS.md` Rule 8)

While iterating and when verifying a change, run **only the tier matching the scope of your diff** — never run the full monolithic `make test` for single-module, UI, docs, or client asset fixes (it takes ~2–3 minutes and floods output):

- **Tier 0 (Targeted Module / UX / Asset):** `make test-mod MOD=<M>` (or `(cd mods/<M> && ./test.sh)`), `sh scripts/check-module-boundaries.sh`, `sh scripts/check-wasm-imports.sh`, `sh scripts/check-no-site-specific-js.sh`, `sh scripts/check-docs.sh`, or a single E2E file:
  ```bash
  # one e2e file (auto-spawns server)
  make test-e2e FILE=song-type.test.ts
  # one e2e file against an already-running server
  AUTH_SKIP_CONFIRM=1 deno test --allow-all tests/e2e/song-type.test.ts
  # a few related files
  deno test --allow-all tests/e2e/picker-omni.test.ts tests/e2e/gig-zoom.test.ts
  ```
  Pick files by feature area (picker → `picker-*`, `song-type`, `gig-*`;
  list/search → `song-search*`, `song-ssr-filter`; hydration → `bud-hydration`).
- **Tier 1 (Fast Repo Suite, <3s, no server):** `make test-fast` (`boundary-check` + `standalone-unit-tests`).
- **Tier 2 (Integration Suite):** `make test-integration` (`unit-c-tests`, `pages-test`, `test-nd-harvest`, `test-wasm`, `test-graphics`).
- **Tier 3 (Monolithic Suite — reserved ONLY for cross-cutting core HTTP/TCP/storage changes):** `make test`.

## Commands

| Command | What |
|---------|------|
| `make test-mod MOD=<M>` | Tier 0: builds + runs `mods/<M>/test.sh` against a transient server. |
| `make test-fast` | Tier 1: `boundary-check` + `standalone-unit-tests` (<3s, no daemon or Deno E2E). |
| `make standalone-unit-tests` | Compiles/runs standalone C contract tests + `tests/unit/run-*.sh` without spawning `axil`. |
| `make test-integration` | Tier 2: `unit-c-tests`, `pages-test`, `test-nd-harvest`, `test-wasm`, and `test-graphics`. |
| `make unit-c-tests` | Runs C cross-library memory/matrix tests (`tests/scripts/repro-matrix.sh --build`). |
| `make test-graphics` | Runs `external/libareole` tests + NeverDark/Seven/Lamina graphics unit scripts. |
| `make test-wasm` | Runs `@tty-pt/*` npm/WASM package suites across `external/lib*/npm` (and `~/duna` if present). |
| `make pages-test` | Page-render HTTP smoke tests (`tests/pages/*.sh`) against a transient server. |
| `make unit-tests` | Runs `test.sh` for each module in `mods.load` (transient server) + `standalone-unit-tests`. |
| `make test-e2e` | Runs Playwright/Deno E2E suites (`FILE=foo.test.ts` for a single file) with auto-managed server. |
| `make test` | Tier 3 (cross-cutting core changes only): `boundary-check`, `unit-c-tests`, `unit-tests`, `pages-test`, `integration-tests`, `test-e2e`. |
| `./scripts/run-with-server.sh deno test --allow-all tests/e2e/<file>.test.ts` | Run specific E2E test against an auto-spawned transient axil instance. |
| `AUTH_SKIP_CONFIRM=1 deno test --allow-all tests/e2e/<file>.test.ts` | Single e2e file execution against already-running server. |
| `DEBUG=1 AUTH_SKIP_CONFIRM=1 deno test --allow-all tests/e2e/<file>.test.ts` | Single e2e file with WASM/DOM lookahead and browser console diagnostics. |
| `make hyle-tests` | cargo test on the `external/libhyle` Rust workspace. |
| `make -C external/libhyle test` | hyle C unit suite (incl. zig-test step — see below). |

## Server prerequisites

- unit/pages/e2e all hit `http://localhost:8080` — start axil first
  (`docs/BUILD.md`). `AUTH_SKIP_CONFIRM=1` must be set **at server startup**
  (not just at test time) — the auth module reads it on boot.

## Pre-existing failures (not caused by local changes)

- `start.sh` and `scripts/watch.sh` enable `AUTH_SKIP_CONFIRM=1` in dev
  mode. This is a development convenience, not production behavior.
- `make -C external/libhyle test` `zig-test` step fails when `zig` is not
  installed (unrelated to the C suite).
- `tests/pages/20-song-search.sh` expects the "No items" empty state: a
  valid-but-zero FTS result renders `<p class="text-muted">No items</p>` (the
  deliberate zero-row empty state) instead of a `0 of 0 rows` pagination line;
  `row_count` maps that marker to `0 of 0 rows`.
- `make hyle-tests` / `make integration-tests` are not part of `make test` — run manually.

## Debug logging & WASM/DOM Diagnostics

All logs captured to `debug/`:

```
debug/builds/    make output with timestamps
debug/runtime/   axil.log (via make watch)
debug/tests/     e2e output with timestamps
```

```bash
make debug-logs            # recent logs tail
make build-capture         # rebuild + save log
make test-capture          # run e2e + save
make test-single-capture TEST=foo.ts
fprintf(stderr, "DEBUG: %s\n", val);   # C debug — check debug/runtime/axil.log
```

### Diagnosing WASM vs DOM Hydration Mismatches

When Playwright E2E tests fail during hydration or WASM state initialization:

1. **Isolate the single failing test**:
   `DEBUG=1 AUTH_SKIP_CONFIRM=1 deno test --allow-all tests/e2e/<file>.test.ts`
2. **Check for WASM LinkError imports**:
   Look for `LinkError: WebAssembly.instantiate(): Import ... function import requires a callable`. This indicates native C symbols (like `stl_json_*` DOM helpers) leaked into WASM builds because of missing `#ifndef __wasm__` preprocessor guards in UX/component files.
3. **Inspect WASM vs DOM node count diffs**:
   Compare the WASM lookahead tree vs DOM lookahead tree in the `[error] WASM/SSR mismatch` log output. For example, if WASM renders `<select>` or `<div class="hyle-picker-empty">` while DOM renders 50 `<label class="hyle-picker-option">` elements, check:
   - Was `bud-state` JSON serialized correctly on the native SSR side?
   - Did `hyle_bud_picker_state_from_json` or WASM state deserializer fail due to struct field memory alignment mismatches (`pick_view_t` vs `hyle_bud_picker_view_t`)?
   - Is `__thread` used inside UX code compiled for WASM? (Remove `__thread` from WASM build paths as WebAssembly does not support thread-local storage).
4. **Stale Server Process Check**:
   If C shared libraries (`.so`) are recompiled but the server process was already running, `dlopen` will continue executing stale code in memory. Kill running `axil` processes (`ps aux | grep axil`, `kill -9 <pid>`) and restart (`make watch` or `bg_run` with name `"axil dev server"`).

## Writing e2e assertions (anti-flake rules)

- **Don't use `page.waitForFunction` with `document`/`window`.** Deno's test
  type-checker (TS2584) has no DOM lib and rejects it. Use a locator-based
  polling helper (`waitFor(fn, ms, msg)`) instead.
- **URL order is DOM order.** A GET form submits checkboxes in document order
  (`?type=comunhao&type=natal`), so wait for the params **order-independently**
  (e.g. `new URL(page.url()).searchParams.getAll("type")` in the `waitFor`
  callback), not a `waitForURL(/type=natal&type=comunhao/)` regex.
- Wait for text via locator `textContent()` polling, not raw CSS selectors,
  when the value is patch-updated by wasm.

## Related docs

- `docs/BUILD.md` — build/restart steps the server prereqs depend on.
- `docs/ARCHITECTURE.md` — runtime model.
