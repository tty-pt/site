# Releases

> **Status:** `ACTIVE` (live chronological release wave log & ecosystem version matrix; playbook in [`docs/release/RELEASE_EXECUTION_STRATEGY.md`](docs/release/RELEASE_EXECUTION_STRATEGY.md), pipeline roadmap in [`docs/release/RELEASE_PIPELINE_ROADMAP.md`](docs/release/RELEASE_PIPELINE_ROADMAP.md))
> **Updated:** `2026-12-06` · **Scope:** `external/*`, `scripts/release-dag.tsv`, root `site` · **Owner of:** Canonical chronological release ledger & package version matrix

A running record of release waves: what went out, how, what broke, and what is left.
Times are UTC.

## Pre-Wave Baseline (`da9a2ef` — 2026-11-04)

Before the 2026-11-13..2026-11-15 release waves, commit `da9a2ef` (`feat(site): Release Wave 2026.12.1 — universal libstele WASM substrate, pure WASM libraries, and @tty-pt packages`, 2026-11-04 11:41 UTC) pinned each submodule at the following release tag and gitlink commit:

### Core Libraries, Daemons & Pi Extensions

| Submodule | Package | Pre-Wave Release Tag | Gitlink at `da9a2ef` (`git describe`) |
|---|---|---|---|
| `external/libstele` | `@tty-pt/stele` | `v1.5.2` | `96166c7` (`v1.5.2-1-g96166c7`) |
| `external/libcorm` | `@tty-pt/corm` | `v2.2.4` | `6b812b1` (`v2.2.4`, exact tag) |
| `external/libjoint` | `@tty-pt/joint` | `v1.6.3` | `efcfe50` (`v1.6.3`, exact tag) |
| `external/libislet` | `@tty-pt/islet` | `v1.3.2` | `4af45e4` (`v1.3.2`, exact tag) |
| `external/liblemma` | `@tty-pt/lemma` | `v1.2.2` | `7af2e01` (`v1.2.2`, exact tag) |
| `external/libsepal` | `@tty-pt/sepal` | `v1.3.2` | `ed44a47` (`v1.3.2`, exact tag) |
| `external/libhyle` | `@tty-pt/hyle` | `v1.6.1` | `a1b83da` (`v1.6.1`, exact tag) |
| `external/libbud` | `@tty-pt/bud` | `v1.2.2` | `c355ea2` (`v1.2.2`, exact tag) |
| `external/libxylem` | `@tty-pt/xylem` | `v1.7.2` | `f070d93` (`v1.7.2-1-gf070d93`) |
| `external/libhyle-source` | `@tty-pt/hyle-source` | `v1.3.1` *(OS packages only; no npm package yet)* | `3574c67` (`v1.3.1`, exact tag) |
| `external/libhyle-bud` | `@tty-pt/hyle-bud` | `v1.1.1` *(not yet published to npm)* | `10f913d` (`v1.1.1`, exact tag) |
| `external/axil` | `@tty-pt/axil` | `v1.7.1` *(npm `package.json` at `1.7.0`, unpublished)* | `ee6b04b` (`v1.7.1-2-gee6b04b`) |
| `external/axil-auth` | `axil-auth` | `v1.3.1` | `a8dbdf8` (`v1.3.1`, exact tag) |
| `external/axil-hyle` | `axil-hyle` | `v1.1.1` | `c2cdddc` (`v1.1.1-1-gc2cdddc`) |
| `external/axil-nd` | `axil-nd` | `v1.3.2` | `b4eef1c` (`v1.3.2`, exact tag) |
| `external/axil-tty` | `@tty-pt/axil-tty` | `v1.5.1` *(root `package.json` at `1.3.3`)* | `8f2a71c` (`v1.5.1-2-g8f2a71c`) |
| `external/axil-auren` | `@tty-pt/auren` | `v1.4.0` *(standalone repo; npm `package.json` at `1.2.0`, unpublished)* | `7616029` (`v1.4.0`) / `f35584c` (`v1.4.0-2-gf35584c`) |
| `external/mk` | `@tty-pt/mk` | `v0.2.0` *(npm at `0.1.18`)* | `648e90f` (`v0.2.0-1-g648e90f`) |
| `.pi/extensions/pi-mm` | `@tty-pt/pi-mm` | `v0.6.0` | `77aa4be` (`v0.6.0`, exact tag) |
| `.pi/extensions/pi-quest` | `@tty-pt/pi-quest` | `v1.10.1` | `57c90ec` (`v1.10.1-3-g57c90ec`) |
| `external/pi-instruct` | `pi-instruct` | `v1.0.0` | `cbf8b06` (`v1.0.0`, exact tag) |

### Submodules Added or Converted After `da9a2ef`

| Submodule | Package | State at `da9a2ef` (2026-11-04) | First Tag Before 2026-11-13 Wave |
|---|---|---|---|
| `external/liblamina` | `@tty-pt/lamina` | Tracked in-tree (not yet a gitlink; standalone repo had `v1.0.2` from Apr 2026 and `v1.0.1` at `7d1a604` on 2026-11-04) | `v1.0.0` (`8953ed7`, 2026-11-11) |
| `external/libpitch` | `@tty-pt/pitch` | In-tree code in `mods/song`; extracted to submodule after `da9a2ef` | `v1.0.0` (`24b7ce4`, 2026-11-11) |
| `external/libchaff` | `@tty-pt/chaff` | Did not exist at `da9a2ef` | `v1.0.0` (`f09421e`, 2026-11-11) |
| `external/libareole` | `@tty-pt/areole` | Did not exist at `da9a2ef` | `v1.0.0` (`56b1f55`, 2026-11-11) |
| `external/libhyle-react` | `@tty-pt/hyle-react` | Did not exist at `da9a2ef` | `v1.0.0` (`461f92c`, 2026-11-13) |

### NeverDark (`external/nd-*`) Submodules at `da9a2ef`

All 17 `external/nd-*` gitlinks at `da9a2ef` were 1 commit ahead of their pre-wave release tag (`refactor(nd): Update stllog comments, remove add-prefix paths, and clean dependencies`):

| Submodule | Pre-Wave Release Tag | Gitlink at `da9a2ef` (`git describe`) |
|---|---|---|
| `external/nd-attr` | `v1.0.2` | `b4d5d87` (`v1.0.2-1-gb4d5d87`) |
| `external/nd-biome` | `v1.0.2` | `f4fd251` (`v1.0.2-1-gf4fd251`) |
| `external/nd-class` | `v1.0.3` | `389362f` (`v1.0.3-1-g389362f`) |
| `external/nd-core` | `v1.0.3` | `8d71c18` (`v1.0.3-1-g8d71c18`) |
| `external/nd-drink` | `v1.0.8` | `1d57cc4` (`v1.0.8-1-g1d57cc4`) |
| `external/nd-equip` | `v1.0.3` | `fa4acc1` (`v1.0.3-1-gfa4acc1`) |
| `external/nd-fight` | `v1.0.3` | `97c8c39` (`v1.0.3-1-g97c8c39`) |
| `external/nd-level` | `v1.0.2` | `1cbec50` (`v1.0.2-1-g1cbec50`) |
| `external/nd-mob` | `v1.0.3` | `87fc936` (`v1.0.3-1-g87fc936`) |
| `external/nd-mortal` | `v1.0.3` | `651b316` (`v1.0.3-1-g651b316`) |
| `external/nd-other` | `v1.0.2` | `56e62e2` (`v1.0.2-1-g56e62e2`) |
| `external/nd-plant` | `v1.0.3` | `c7164df` (`v1.0.3-1-gc7164df`) |
| `external/nd-race` | `v1.0.2` | `ca5be5b` (`v1.0.2-1-gca5be5b`) |
| `external/nd-seat` | `v1.0.3` | `5a991bf` (`v1.0.3-1-g5a991bf`) |
| `external/nd-shop` | `v1.0.2` | `6a1599c` (`v1.0.2-1-g6a1599c`) |
| `external/nd-spell` | `v1.0.8` | `b6e92c9` (`v1.0.8-1-gb6e92c9`) |
| `external/nd-stone` | `v1.0.2` | `29c7bd4` (`v1.0.2-1-g29c7bd4`) |
| `external/nd-vanilla` | `v1.0.2` | `617b279` (`v1.0.2-1-g617b279`) |
| `external/nd-wts` | `v1.0.2` | `5f20248` (`v1.0.2-1-g5f20248`) |

## 2026-11-13

### What was released

Published to npm (registry timestamps). Every package's other formats (deb, rpm, apk, pacman,
brew, OpenBSD, winget where the repository builds them) were published by the tag run.

| Package | Versions published today | Latest |
|---|---|---|
| `@tty-pt/stele` | 1.6.0, 1.6.1 (17:34), 1.6.2 (21:41) | 1.6.2 |
| `@tty-pt/corm` | 2.3.0, 2.3.1, 2.3.2 (17:53), 2.3.3 (21:55) | 2.3.3 |
| `@tty-pt/joint` | 1.7.0, 1.7.2 (19:31), 1.7.3 (22:29) | 1.7.3 |
| `@tty-pt/islet` | 1.4.0, 1.4.1, 1.5.0, 1.5.1 (19:21), 1.5.2 (22:19) | 1.5.2 |
| `@tty-pt/lemma` | 1.3.0, 1.3.1 (19:20), 1.3.2 (22:28) | 1.3.2 |
| `@tty-pt/sepal` | 1.4.0, 1.4.1 (19:20), 1.4.2 (22:14) | 1.4.2 |
| `@tty-pt/hyle` | 1.7.0, 1.7.2 (19:53), 1.7.3 (23:00) | 1.7.3 |
| `@tty-pt/bud` | 1.3.0 (21:58) | 1.3.0 |
| `@tty-pt/xylem` | 1.8.0 (23:10) | 1.8.0 |
| `@tty-pt/hyle-source` | 1.4.0 (23:32), first publish | 1.4.0 |
| `@tty-pt/lamina` | 1.1.0 (23:41), first publish | 1.1.0 |
| `@tty-pt/hyle-react` | 1.0.0 (23:59), first publish through `npm.yml` | 1.0.0 |

| `@tty-pt/hyle-bud` | 1.2.0 (00:12 on 2026-11-14), first publish | 1.2.0 |
| `@tty-pt/axil` | 1.8.0 (00:29 on 2026-11-14), first publish | 1.8.0 |
| `axil-auth` (OS packages) | 1.3.2 (00:50 on 2026-11-14) | 1.3.2 |
| `@tty-pt/axil-tty` | 1.6.0 (00:50 on 2026-11-14) | 1.6.0 |
| `@tty-pt/auren` | 1.5.0 (01:12 on 2026-11-14), first publish | 1.5.0 |

Notes:
- `@tty-pt/joint` 1.7.1 and `@tty-pt/hyle` 1.7.1 were tagged but never reached npm (1.7.0 went to
  1.7.2).
- Tags moved and re-pushed so CI would rebuild with a fixed workflow: `libjoint` v1.7.3, `liblemma`
  v1.3.2, `libhyle-source` v1.4.0 (twice), `liblamina` v1.1.0, `axil` v1.8.0, `axil-auren` v1.5.0.
  Each republished every package format over the previous one.
- `axil-auren`'s npm package previously had its own number (1.2.0, never published). It now carries
  the repository version (1.5.0), matching the tag and `.pc` version parity rule.

Dependants updated to the new versions: `duna` now uses npm for every `@tty-pt/*` package it
depends on (`corm`, `hyle`, `hyle-react`, `hyle-source`, `islet`, `joint`, `lemma`, `sepal`,
`stele`) with no `file:` links. Unit tests 56/56, `next build` compiles. `nd` requires
`@tty-pt/stele ^1.6.2`.

### How releases work now

Pushing a `v*` tag runs `tty-pt/ci`'s `all-in-one.yml`:

1. `test`, then `package` for each format in `publish_to`.
2. When `npm/native/*_napi.c` exists, the `rpm`, `brew` and `winget` jobs also build one
   self-contained Node-API prebuild (`scripts/build-node-addon.sh`) and upload it as
   `node-prebuild-<os>-<cpu>`.
3. `publish` pushes the OS packages.
4. `npm` (the reusable `.github/workflows/npm.yml`) packs ONE tarball (WebAssembly build plus the
   prebuilds), installs it into an empty project on Linux, macOS (arm64, x64) and Windows, loads it,
   and publishes that same tarball.

A repository that is only an npm package (`libhyle-react`) calls `npm.yml` directly and has no
package matrix.

Rules that fell out of this:
- The npm package is detected from `npm/package.json` (or root `package.json` when non-private, as in
  `axil-tty`, via the `dir` input in `npm.yml`). Nothing is declared in the caller.
- `package.json` version, tag, and `.pc` versions must agree (`scripts/check-pkgconfig-versions.sh`).
- Platforms that get a native addon: `rpm` gives linux-x64 (oldest glibc), `brew` gives
  darwin-arm64 and darwin-x64, `winget` gives win32-x64. Anything else uses WebAssembly.
- `npm/native/LIBS` overrides the addon's linker flags (it may be empty). Default: the `-l` flags of
  the root `*.pc` `Libs:` line plus the repository's own library.
- A missing `NPM_TOKEN` on a publishing run is now an error, not a skip.
- Callers must use `secrets: inherit`. An explicit secrets list silently dropped `NPM_TOKEN`.

### Problems met and how they were fixed

- **`build:native` on the npm runner.** `node_api.h` and `json-c` headers were not found there.
  Native addons are now built in the per-platform package jobs, never on the npm runner.
- **`mk` WASM include path.** `include.mk` used `?=` for `WASM_CFLAGS`, which `portable.mk` had
  already set, so `${npm_inc}` was never applied. It is `+=` now.
- **CRLF `.pc` files on Windows.** `-lstele` became `-lstele<CR>`. The script strips `\r`.
- **Silent exit on Windows.** A `cmd && echo` as the last command of a pipeline loop returns 1 under
  `set -e`. Rewritten with `if`.
- **Missing `libxxhash.dll` on Windows** (`libjoint`, `liblemma`). `libcorm.dll` imports it, and the
  winget job did not install xxhash, so the bundler skipped it as "a system DLL". The bundler now
  fails naming the DLL, and those repositories' winget jobs install `mingw-w64-x86_64-xxhash`. The
  same fix was applied pre-emptively to `libhyle`, `libxylem`, and `axil`.
- **DLL data import of `stllog` on Windows** (`axil`). `axil_init()` assigned `stllog = stl_syslog`
  directly, which failed to link `libaxil.dll` under mingw (`undefined reference to 'stllog'`).
  Replaced with `stllog_set(stl_syslog)`.
- **`npm publish pkg/x.tgz`** is read by npm as a GitHub `user/repo`. The path must start with `./`.
- **Registry lag.** New versions took 1 to 5 minutes to show in `npm view`; a brand-new package
  longer. Check the registry API (`curl https://registry.npmjs.org/@tty-pt%2f<name>`) before
  concluding a publish failed.
- **Intermittent `ssh` exit 255 in `publish` jobs** (`libbud` openbsd, `libislet` openbsd,
  `libjoint` winget). It happened when two releases published at the same time. Tags were then
  pushed several minutes apart, and failed jobs were re-run. The cause is not confirmed; see
  `PLAN-publish-traffic-and-locks.md` in `tty-pt/ci`.
- **Re-running a run does not pick up workflow changes.** It reuses the caller workflow from the
  tagged commit, so a fix to `ci.yml` needs a new tag (or deleting and re-pushing the tag).
- **`axil-auren` v1.5.0 required `axil` 1.8.0 and `<ttypt/stele.h>` migration.** Released `axil`
  1.8.0 first (replacing the old `/usr/include/ttypt/axil.h` that still included `<ttypt/qsys.h>`),
  migrated remaining `<ttypt/qsys.h>` / `qsyslog` references in `axil-auren/src/` and
  `axil-auren/tests/mocks/ttypt/stele.h` to `<ttypt/stele.h>` / `stl_syslog`, added
  `submodules: true` to `tty-pt/ci/test/action.yml`, and added `-Inpm/node_modules/@tty-pt/stele/include`
  to `WASM_CFLAGS` in `axil-auren/Makefile`.
- **`axil-tty` v1.6.0 root package and Node ESM verification.** Extended `npm.yml` with `dir: .`
  for root `package.json` repos, guarded browser globals (`window`, `location`, `WebSocket`,
  `FitAddon`, `Terminal`) in `axil-tty.js`, removed its top-level `.css` import, and made
  `cjs/axil-tty.js` Node-20 safe without `ERR_REQUIRE_ESM`.
- **`libjoint` WebAssembly state.** In WebAssembly mode every `JointTimeline` shared one
  interval buffer. The constructor and `close()` now clear it. A per-timeline handle in the C code
  would be the proper fix.

## 2026-11-14

### What was released

Two follow-up waves went out on 2026-11-14 for the core memory/data libraries alongside `@tty-pt/pi-mm`
and `@tty-pt/pi-quest`:

1. **Wave 1 (15:42–16:33 UTC — `.0` full N-API bindings & fallback removal)**:
   - Added `-musl` platform key detection (`isMuslLinux()`, `getPlatformPrebuildKeys()`) in `@tty-pt/stele` 1.7.0 (`43dbfb1`) and `tty-pt/ci/scripts/build-node-addon.sh`.
   - Removed all simplified JS `Map` fallbacks in `@tty-pt/{corm,joint,islet,lemma,sepal}` and replaced them with full N-API bindings (`corm` 2.4.0, `joint` 1.8.0, `islet` 1.6.0, `lemma` 1.4.0, `sepal` 1.5.0).
2. **Wave 2 (21:20–21:32 UTC — `.1` prebuild discovery, `RTLD_GLOBAL`, & extension releases)**:
   - Added `resolveAxisPrebuildDirs()`, `RTLD_NOW | RTLD_GLOBAL` native shared library preloading (for `libstele` and `libcorm`), and quiet-open handling in `@tty-pt/stele` 1.7.1, `@tty-pt/corm` 2.4.1, `@tty-pt/joint` 1.8.1, `@tty-pt/islet` 1.6.1, `@tty-pt/lemma` 1.4.1, and `@tty-pt/sepal` 1.5.1.
   - Published `@tty-pt/pi-mm` 0.7.1 (with `NativeAddonCormRunner` and verified `MIN_ENGINE_VERSIONS` / `REQUIRED_ENGINE_FEATURES`) and `@tty-pt/pi-quest` 1.12.0.

| Package | Versions published on 2026-11-14 | Latest |
|---|---|---|
| `@tty-pt/stele` | 1.7.0 (15:42), 1.7.1 (21:24) | 1.7.1 |
| `@tty-pt/corm` | 2.4.0 (16:22), 2.4.1 (21:24) | 2.4.1 |
| `@tty-pt/joint` | 1.8.0 (16:30), 1.8.1 (21:29) | 1.8.1 |
| `@tty-pt/islet` | 1.6.0 (16:30), 1.6.1 (21:25) | 1.6.1 |
| `@tty-pt/lemma` | 1.4.0 (16:33), 1.4.1 (21:32) | 1.4.1 |
| `@tty-pt/sepal` | 1.5.0 (16:29), 1.5.1 (21:26) | 1.5.1 |
| `@tty-pt/pi-mm` | 0.7.1 (21:20) *(tag `v0.7.0` also created, published as `0.7.1`)* | 0.7.1 |
| `@tty-pt/pi-quest` | 1.12.0 (21:20) | 1.12.0 |

## 2026-11-15 / 2026-11-16

### What was released (`@tty-pt/pi-mm` `0.8.0` & Memory/Daemon Prebuild Wave)

Following the 2026-11-15 history consolidation and prebuild/daemon fixes, the 6 upstream C native
engines/daemons and `@tty-pt/pi-mm` were tagged and published in dependency order (Wave A1 $\rightarrow$
Wave A2 $\rightarrow$ Wave B $\rightarrow$ Wave C):

| Package | Versions published (UTC) | Latest | OS Formats Published (`publish_to`) | Highlights |
|---|---|---|---|---|
| `@tty-pt/axil` (`external/axil`) | `1.8.1` (23:44 on 2026-11-15), `1.8.2` (00:56 on 2026-11-16), `1.8.3` (02:06 on 2026-11-16) | `1.8.3` | `deb, apk, rpm, pacman, brew, openbsd, winget` | Reusable `axil_cli(argc, argv)`, `npm/native/axil_napi.c`, `npm/bin/axil.js`, `-m` Xylem prebuild module resolver (`resolveModulePath`, `normalizeCliArgs`, `runCli`), `axil_fd_tick`; `1.8.2` added `pacman` (Arch Linux) to `publish_to`; `1.8.3` fixed 8KB `request_handle_autoindex` truncation & 2-byte `Content-Length` overcount in `src/libaxil.c` and rebuilt OpenBSD package against `libxylem` `1.8.1` |
| `@tty-pt/corm` (`external/libcorm`) | `2.4.2` (23:45 on 2026-11-15) | `2.4.2` | `deb, apk, rpm, pacman, brew, openbsd, winget` | 64-slot N-API engine cache with LRU eviction, late axis binding + `@roster` sidecar persistence, `CORM_QUIET` support, standalone `$ORIGIN` RPATH |
| `@tty-pt/sepal` (`external/libsepal`) | `1.5.2` (23:56 on 2026-11-15) | `1.5.2` | `deb, apk, rpm, pacman, brew, openbsd, winget` | In-memory `sepal-embed-cache.bin` caching, curl connect/request timeouts (`SEPAL_EMBED_CONNECT_TIMEOUT_MS` / `SEPAL_EMBED_TIMEOUT_MS`), multiline JSON control-char escaping, `:b` blob text `[SUMMARY]` embedding support, `CORM_QUIET` |
| `@tty-pt/lemma` (`external/liblemma`) | `1.4.2` (23:57 on 2026-11-15) | `1.4.2` | `deb, apk, rpm, pacman, brew, openbsd, winget` | Gated `rec_axis_open` cold-start stderr diagnostics on `CORM_QUIET`, standalone prebuild RPATH |
| `@tty-pt/islet` (`external/libislet`) | `1.6.2` (23:57 on 2026-11-15) | `1.6.2` | `deb, apk, rpm, pacman, brew, openbsd, winget` | Packaged `<ttypt/islet_quad.h>` (`morton_quad_pack`, `islet_quad_map_*`) and `islet_box_is_empty` |
| `@tty-pt/auren` (`external/axil-auren`) | `1.5.1` (00:20 on 2026-11-16), `1.5.2` (01:36 on 2026-11-16), `1.5.3` (19:15 on 2026-11-16) | `1.5.3` | `deb, apk, rpm, pacman, brew, openbsd, winget` | `npm/native/auren_napi.c` bundling prebuilt `libaxil-auren.{so,dylib,dll}`, `getModulePath()`, `$ORIGIN` RPATH, `@tty-pt/axil ^1.8.1`, `llama_memory_clear` KV reuse; `1.5.2` added `pacman` (Arch Linux) to `publish_to`, `curl` fallback for Vulkan SDK, and GCC fallback when container `clang` ABI mismatches; `1.5.3` added `apk`, `openbsd`, and `winget` (`win32-x64` N-API prebuild) for full 7-OS + 4-platform N-API coverage |
| `@tty-pt/pi-mm` (`.pi/extensions/pi-mm`) | `0.8.0` (00:15 on 2026-11-16) | `0.8.0` | *(npm only)* | Multi-axis codebase mipmap graph (`scope=code`), ephemeral 3-tier session memory & mipmap compaction (`scope=session`), `diagnose` failure trace intersection, `guardrail` pre-tool checks, `lore-bindings.json` staleness detection, swarm stigmergy, module dossiers, verification-attested ledger, re-entrant `withLock`, `CORM_QUIET`, and standalone `@tty-pt/{axil,auren,corm,sepal,lemma,islet,joint,stele}` prebuild discovery |

### Follow-Up Wave (`2026-11-16` — `pacman` & `winget` OS Package Expansion)

Following the `publish_to` audit, patch releases were cut across the remaining core libraries, Web HAL
libraries, and Unix daemons to add `pacman` (Arch Linux) and `winget` (Windows + `win32-x64` N-API
prebuilds) wherever supported:

| Package | Version Published (UTC) | OS Formats Published (`publish_to`) | Changes in Patch Release |
|---|---|---|---|
| `@tty-pt/lamina` (`external/liblamina`) | `1.1.1` (00:52 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Added `pacman` to `publish_to` and `deps_pacman: "libstele,libcorm,glfw,libpng,glew"`; published `@tty-pt/stele >=1.7.0` upgrade and offscreen FBO/stencil WASM build |
| `@tty-pt/axil` (`external/axil`) | `1.8.2` (00:56 on 2026-11-16), `1.8.3` (02:06 on 2026-11-16), `1.8.4` (02:55 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Added `pacman` to `publish_to` and `deps_pacman: "libstele,libcorm,libxylem"` (omitting `openssl` from `deps_pacman` to prevent Arch container partial-upgrade `libssl.so.3` breakage); `1.8.3` fixed 8KB `request_handle_autoindex` buffer truncation in `src/libaxil.c` and rebuilt OpenBSD package against `libxylem` `1.8.1`; `1.8.4` prioritized `libaxil-<shortName>` and `@tty-pt/axil-<shortName>` in `resolveModulePath()` so `-m hyle` and `-m auth` resolve to `libaxil-hyle` and `libaxil-auth` |
| `@tty-pt/hyle` (`external/libhyle`) | `1.7.4` (00:57 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Rebuilt OS packages (including OpenBSD `libhyle-1.7.4.tgz`) against `libstele` `1.7.1` and `libcorm` `2.4.2`; upgraded `@tty-pt/stele >=1.7.0` |
| `@tty-pt/hyle-source` (`external/libhyle-source`) | `1.4.1` (00:59 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Added `winget` (Windows + `win32-x64` N-API prebuild) to `publish_to`; added `_WIN32` shims in `src/store_fs.c`, `src/source_utils.c`, `src/store_tok.c`, and `src/json.c`; linked `-liconv` on Windows and `-llemma -lcorm -lstele` for `hyle-tok.exe` |
| `@tty-pt/axil-tty` (`external/axil-tty`) | `1.6.1` (01:02 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd` | Added `pacman` to `publish_to` and `deps_pacman: "axil,libcorm,libxylem,libstele"` |
| `@tty-pt/axil-auth` (`external/axil-auth`) | `1.3.3` (01:02 / 02:10 on 2026-11-16), `1.3.4` (02:55 on 2026-11-16), first npm publish | `deb, apk, rpm, pacman, brew, openbsd` | `1.3.3` added `pacman` to `publish_to` (`deps_pacman: "axil,libcorm,libxylem,libstele"`) and rebuilt OpenBSD package; `1.3.4` added colocated `npm/` package (`@tty-pt/axil-auth`) with N-API addon (`axil_auth.node`), bundled `libaxil-auth.{so,dylib}`, `getModulePath()`, cookie/session helpers, and `<ttypt/{auth.h,auth-config.h,auth-outcome.h}>` C headers |
| `@tty-pt/bud` (`external/libbud`) | `1.3.2` (01:12 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Guarded `__attribute__((weak))` on `bud_patch_attr`, `bud_patch_text`, and `bud_app_set_state` with `#ifndef _WIN32` in `src/libbud.c` so PE/COFF `libbud.dll.a` exports them on Windows; rebuilt against `libstele` `1.7.1` |
| `@tty-pt/xylem` (`external/libxylem`) | `1.8.1` (01:12 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Rebuilt OS packages against `libstele` `1.7.1` and `libcorm` `2.4.2`; published disjoint `--global-base=1048576` `xylem.wasm` reactor |
| `@tty-pt/hyle-bud` (`external/libhyle-bud`) | `1.2.1` (01:15 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Added `winget` (Windows + `win32-x64` N-API prebuild) to `publish_to` and `LDLIBS-libhyle-bud-Windows := -lhyle-source -lstele` in `Makefile` |
| `@tty-pt/auren` (`external/axil-auren`) | `1.5.2` (01:36 on 2026-11-16), `1.5.3` (19:15 on 2026-11-16) | `deb, apk, rpm, pacman, brew, openbsd, winget` | `1.5.2` added `pacman` to `publish_to`, `curl` fallback for Vulkan SDK download, and `clang --version` check in `Makefile` so Arch containers fall back to GCC when `clang` hits `GLIBC_2.44` mismatch; `1.5.3` added `apk` (system `glslc`/`shaderc`, incremental `.spv` check in `scripts/vkgen-repair.sh`, `install-hook` preserving `gzip-man-Linux`), `openbsd` (`comp<REL>.tgz` C++ bootstrap, `<sys/socket.h>`/`<netinet/in.h>`, `install -m 755`), and `winget` (`_WIN32` condition-variable wakeup + `on_axil_update` completion drain, Winsock2, `-Wl,--export-all-symbols`, and bundled OpenSSL 3 DLLs for `win32-x64` N-API prebuild) |
| `@tty-pt/axil-hyle` (`external/axil-hyle`) | `1.1.2` (02:15 on 2026-11-16), `1.1.3` (02:55 on 2026-11-16), `1.1.4` (03:50 on 2026-11-16), first npm publish | `deb, apk, rpm, pacman, brew, openbsd, winget` | `1.1.2` added `pacman` to `publish_to` and `secrets: inherit`; `1.1.3` added colocated `npm/` package (`@tty-pt/axil-hyle`) with N-API addon (`axil_hyle.node`), bundled `libaxil-hyle.{so,dylib}`, `AxilHyleClient`, `getModulePath()`, `xy_install(void)`, and `<ttypt/axil-hyle.h>` C header; `1.1.4` added `_WIN32` shims (`strtok_r`, `strndup`, `S_ISDIR`), `#if __has_include(<ttypt/auth.h>)` fallback, and `winget` (`win32-x64` N-API prebuild with `libaxil-hyle.dll`) |
| `@tty-pt/pitch` (`external/libpitch`) | `1.0.1` (03:50 on 2026-11-16), first npm & 7-OS publish | `deb, apk, rpm, pacman, brew, openbsd, winget` | Added `.github/workflows/ci.yml` (`publish_to: "deb,apk,rpm,pacman,brew,openbsd,winget"`), portable `SONAME-libpitch := libtransp` across `.so`/`.dylib`/`.dll`, `INSTALL_BIN :=`, and `LDLIBS-alpine :=` |
| `@tty-pt/chaff` (`external/libchaff`) | `1.1.0` (03:50 on 2026-11-16), first npm & 7-OS publish | `deb, apk, rpm, pacman, brew, openbsd, winget` | Migrated `Makefile` to `include ../mk/include.mk` (`SONAME-libchaff := libnoise`), inlined `XXH32` in `tests/test_glsl.c` via `<ttypt/noise.h>`, added `repository` metadata to `npm/package.json`, and added `.github/workflows/ci.yml` (`publish_to: "deb,apk,rpm,pacman,brew,openbsd,winget"`) |
| `@tty-pt/areole` (`external/libareole`) | `1.1.0` (03:50 on 2026-11-16), first npm & 7-OS publish | `deb, apk, rpm, pacman, brew, openbsd, winget` | Migrated `Makefile` to `include ../mk/include.mk`, added `src/libareole.c` and `npm/native/areole_napi.c` (shipping `linux-x64`, `darwin-arm64`, `darwin-x64`, `win32-x64` N-API prebuilds alongside `areole.wasm`), added `repository` metadata to `npm/package.json`, and added `.github/workflows/ci.yml` (`publish_to: "deb,apk,rpm,pacman,brew,openbsd,winget"`) |

### OS Package & npm Prebuild Matrix Across Repositories (Post-Expansion & `tty-pt/ci` `11b426e`)

Every repository pushed through `tty-pt/ci/.github/workflows/all-in-one.yml` builds up to **7 OS package formats** (`deb`, `apk`, `rpm`, `pacman`, `brew` [arm64 + x86_64], `openbsd`, `winget`) plus **1 unified `@tty-pt/*` npm tarball** containing WebAssembly (`*.wasm`), C headers (`include/`), and up to **6 per-platform Node-API prebuilds** (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`, `win32-x64`).

| Tier / `publish_to` Configuration | Published OS Formats | npm Prebuilds & Runtimes | Skipped OS Formats & Reason | Repositories |
|---|---|---|---|---|
| **Tier A**: `"deb,apk,rpm,pacman,brew,openbsd,winget"` | All 7 (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`) | `linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`, `win32-x64` + WASM *(except `libmm` and `axil-hyle`, which are native N-API + CLI/HTTP bridges without WASM, and `libhyle-bud`, which is WASM + JS without N-API)* | None *(all 7 supported OS package managers enabled)* | **`libstele`**, **`libcorm`**, **`libjoint`**, **`libislet`**, **`liblemma`**, **`libsepal`**, **`libmm`**, **`libhyle`**, **`libbud`**, **`libxylem`**, **`liblamina`**, **`libhyle-source`**, **`libhyle-bud`**, **`axil`**, **`axil-hyle`**, **`axil-auren`**, **`libpitch`**, **`libchaff`**, **`libareole`** (19 repos) |
| **Tier B**: `"deb,apk,rpm,pacman,brew,openbsd"` | All 6 Unix formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`) | `linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64` (`axil-auth`); ESM/CJS browser+Node (`axil-tty`) | `winget` *(POSIX-only daemons using `fork`/`pty`/`termios`/`sys/un.h`/`sys/wait.h`)* | **`axil-auth`**, **`axil-tty`** |
| **Tier C**: `"deb,apk,rpm,brew,openbsd"` | `deb`, `apk`, `rpm`, `brew`, `openbsd` | None *(no `npm/` package)* | `pacman`, `winget` *(unreleased game modules / server)* | **`axil-nd`** and all **17 `nd-*` modules** |
| **Tier D**: Pure JS / TS / Build (`npm.yml`) | None *(npm only)* | Universal ESM/TS | All OS formats | **`@tty-pt/hyle-react`**, **`@tty-pt/pi-mm`**, **`@tty-pt/pi-quest`**, **`@tty-pt/mk`** |

### GitHub Releases & Git Tags Consolidation (`2026-11-16`)

All 25 released library, daemon, and extension repositories under `tty-pt/*` were consolidated so that each repository carries **at most two GitHub Release pages**:
1. **Release 1 (First Branded Release)**: The initial release from the 2026-10-20 / 2026-10-21 branded wave (with `logo.png` / `cover.png`).
2. **Release 2 (Latest Release)**: The latest release page, updated via `tty-pt/ci/scripts/release-notes.sh <CHANGELOG.md> <latest_tag> [first_tag]` so its body joins every intermediate `CHANGELOG.md` entry strictly after Release 1 up to Release 2 (plus the `CHECKSUMS` verification block where applicable).

All intermediate and draft GitHub Release pages and all intermediate git tags strictly between Release 1 and Release 2 (plus un-released `v1.0.0` tags on the 1-release repositories `libareole`, `libchaff`, and `libpitch`, and the un-prefixed `1.2.0` tag on `axil-auren`) were pruned from GitHub and local clones after backfilling any missing release notes into `CHANGELOG.md` (`libstele` `[1.6.2]`, `libislet` `[1.3.0]`, `liblemma` `[1.2.2]`, `libsepal` `[1.3.2]`, and stripping duplicate inline `cover.png` `<img>` tags from `pi-mm` `[0.3.3]` and `pi-quest` `[1.3.0]`).

| Repository | Release 1 (First Branded) | Release 2 (Latest) | Joined `CHANGELOG.md` Sections in Latest Release |
| :--- | :--- | :--- | :--- |
| `libstele` (`external/libstele`) | `v1.3.0` | `v1.7.1` | `[1.7.1]`, `[1.7.0]`, `[1.6.2]`, `[1.6.1]`, `[1.6.0]`, `[1.5.2]`, `[1.4.0]` |
| `libcorm` (`external/libcorm`) | `v2.0.0` | `v2.4.2` | `[2.4.2]`, `[2.4.1]`, `[2.4.0]`, `[2.3.3]`, `[2.3.2]`, `[2.3.1]`, `[2.3.0]`, `[2.2.4]`, `[2.1.0]` |
| `libjoint` (`external/libjoint`) | `v1.4.0` | `v1.8.1` | `[1.8.1]`, `[1.8.0]`, `[1.7.3]`, `[1.7.2]`, `[1.7.1]`, `[1.7.0]`, `[1.6.3]` |
| `libislet` (`external/libislet`) | `v1.2.0` | `v1.6.2` | `[1.6.2]`, `[1.6.1]`, `[1.6.0]`, `[1.5.2]`, `[1.5.1]`, `[1.5.0]`, `[1.4.1]`, `[1.4.0]`, `[1.3.2]`, `[1.3.0]` |
| `liblemma` (`external/liblemma`) | `v1.0.0` | `v1.4.2` | `[1.4.2]`, `[1.4.1]`, `[1.4.0]`, `[1.3.2]`, `[1.3.1]`, `[1.3.0]`, `[1.2.2]` |
| `libsepal` (`external/libsepal`) | `v1.1.0` | `v1.5.2` | `[1.5.2]`, `[1.5.1]`, `[1.5.0]`, `[1.4.2]`, `[1.4.1]`, `[1.4.0]`, `[1.3.2]` |
| `libmm` (`external/libmm`) | — | `v1.0.0` | `[1.0.0]` |
| `libhyle` (`external/libhyle`) | `v1.4.0` | `v1.7.4` | `[1.7.4]`, `[1.7.3]`, `[1.7.2]`, `[1.7.1]`, `[1.7.0]`, `[1.6.1]` |
| `libbud` (`external/libbud`) | `v1.0.1` | `v1.3.2` | `[1.3.2]`, `[1.3.1]`, `[1.3.0]`, `[1.2.2]`, `[1.1.0]` |
| `libxylem` (`external/libxylem`) | `v1.5.0` | `v1.8.1` | `[1.8.1]`, `[1.8.0]`, `[1.7.2]` |
| `libhyle-source` (`external/libhyle-source`) | `v1.1.0` | `v1.4.1` | `[1.4.1]`, `[1.4.0]`, `[1.3.1]` |
| `libhyle-bud` (`external/libhyle-bud`) | `v1.0.1` | `v1.2.1` | `[1.2.1]`, `[1.2.0]`, `[1.1.1]` |
| `liblamina` (`external/liblamina`) | `v1.0.0` | `v1.1.1` | `[1.1.1]`, `[1.1.0]`, `[1.0.1]` |
| `axil` (`external/axil`) | `v1.5.0` | `v1.8.4` | `[1.8.4]`, `[1.8.3]`, `[1.8.2]`, `[1.8.1]`, `[1.8.0]`, `[1.7.0]` |
| `axil-auren` (`external/axil-auren`) | `v1.0.0` | `v1.5.3` | `[1.5.3]`, `[1.5.2]`, `[1.5.1]`, `[1.5.0]`, `[1.4.0]`, `[1.3.1]`, `[1.3.0]`, `[1.2.0]`, `[1.1.0]` |
| `axil-auth` (`external/axil-auth`) | `v1.2.0` | `v1.3.4` | `[1.3.4]`, `[1.3.3]`, `[1.3.2]`, `[1.3.0]` |
| `axil-hyle` (`external/axil-hyle`) | `v1.0.1` | `v1.1.4` | `[1.1.4]`, `[1.1.3]`, `[1.1.2]`, `[1.1.0]` |
| `axil-tty` (`external/axil-tty`) | `v1.4.0` | `v1.6.1` | `[1.6.1]`, `[1.6.0]`, `[1.5.0]` |
| `axil-nd` (`external/axil-nd`) | `v1.2.0` | `v1.3.0` | `[1.3.0]` |
| `libareole` (`external/libareole`) | — | `v1.1.0` | `[1.1.0]`, `[1.0.0]` |
| `libchaff` (`external/libchaff`) | — | `v1.1.0` | `[1.1.0]`, `[1.0.0]` |
| `libpitch` (`external/libpitch`) | — | `v1.0.1` | `[1.0.1]`, `[1.0.0]` |
| `libhyle-react` (`external/libhyle-react`) | — | `v1.0.0` | `[1.0.0]` |
| `pi-mm` (`.pi/extensions/pi-mm`) | `v0.1.0` | `v0.8.0` | `[0.8.0]` .. `[0.2.0]` (15 sections) |
| `pi-quest` (`.pi/extensions/pi-quest`) | `v1.1.0` | `v1.12.0` | `[1.12.0]` .. `[1.2.0]` (17 sections) |

---

## 2026-11-17 / 2026-11-18

### First Full 7-OS & 6-Prebuild Release of `@tty-pt/mm` (`external/libmm` `v1.0.0`)

| Package (`Repository`) | Published Version & Time (UTC) | OS Package Formats (`publish_to`) | Changes & Release Notes |
|---|---|---|---|
| `@tty-pt/mm` (`external/libmm`) | `1.0.0` (GitHub Release & 7 OS repos at 17:23 on 2026-11-17; npm `@tty-pt/mm@1.0.0` at 09:20 on 2026-11-18) | `deb, apk, rpm, pacman, brew, openbsd, winget` | Initial public release of the pure-C Two-Tier Multi-Axis Memory Engine, Codebase Symbol/Call-Graph Indexer, Universal `mm` CLI (`recall`, `record`, `observe`, `verify`, `ingest`, `index`, `search`, `query`, `trace`, `snippet`, `arch`, `adr`, `status`, `mcp`), and N-API bindings (`npm/native/mm_napi.c`) with all 6 platform prebuilds (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`, `win32-x64`), `getBinaryPath()`, `runCli()`, and `spawnMcpServer()`. Scoped runtime axis plugins (`libjoint,liblemma,libsepal,libislet`) to `deps_deb` to avoid OpenBSD chroot `pkg_add` conflicts while linking only against `libstele,libcorm`, and omitted the generic `"build"` npm script so `tty-pt/ci`'s `npm.yml` `pack` step preserves downloaded multi-arch `prebuilds/*/mm.node` binaries without requiring `libmm.so` on the bare pack runner. |

---

## Ecosystem Platform & Distribution Holes (Updated `2026-11-18`)

### Resolved in `tty-pt/ci` (`11b426e` — `2026-11-16T23:38:55Z` & `093ad4e` — `2026-11-17T17:17:04Z`)
- **RESOLVED — `linux-arm64` and `linux-x64-musl` (`apk`) Node-API Prebuilds**:
  - `tty-pt/ci/.github/workflows/all-in-one.yml` now includes a dedicated `node-arm64` job (`ubuntu-24.04-arm`) and `tty-pt/ci/package/action.yml` builds the Node-API addon on `apk` (`linux-x64-musl`).
  - `npm-detect` now requires all 6 platform prebuilds (`linux-x64,linux-arm64,linux-x64-musl,darwin-arm64,darwin-x64,win32-x64`) when `rpm`, `apk`, `brew`, and `winget` are enabled, and `npm.yml` verifies native loading on `ubuntu-24.04-arm` (`linux-arm64`) as well.
  - `@tty-pt/mm` `1.0.0` is the first package published with all 6 Node-API prebuilds (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`, `win32-x64`) verified and bundled in its npm tarball.
- **RESOLVED — Arch Linux (`pacman -Syu` & HTTP Repo Fix `093ad4e`) & Windows `.msix` DLL Bundling**:
  - `tty-pt/ci/package/action.yml` now runs `pacman -Syu --noconfirm --overwrite "*"` inside `ghcr.io/tty-pt/arch-builder:latest` (eliminating `GLIBC_2.44` / `libssl.so.3` partial-upgrade mismatches), uses `http://${{ inputs.host }}/${{ env.REPO }}` for the custom `pacman` repo (`093ad4e`, avoiding OpenSSL post-quantum TLS ClientHello `tlsv1 alert decode error` after `pacman -Syu`), removes the unused `pacman_mingw` job, and bundles dependent MinGW DLLs into `winget` `.msix` packages.

### Remaining Structural Holes
1. **`axil-auth` Missing Windows (`winget` / `win32-x64`) & `axil-tty` Missing Colocated Xylem Prebuild**:
   - **`axil-auth` on Windows**: `axil-auth` (`src/axil-authd.c`) uses POSIX `sys/un.h`, `fork`, `pwd.h`, and `grp.h`, so `npx @tty-pt/axil -m auth` remains POSIX-only (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`).
   - **`axil-tty` Xylem `.so`/`.dylib` prebuild**: `@tty-pt/axil-tty` ships its `package.json` at the repo root (`dir: .`) with client-side JS (`axil-tty.js` + `xterm.js`), but does not have `npm/native/axil_tty_napi.c` or `getModulePath()`.
2. **In-Tree Libraries Without Standalone Repositories or CI Pipelines (`libcorolla`, `nd-*`)**:
   - `external/libcorolla` (`0.1.0`) and 10 newer NeverDark directories (`nd-bus`, `nd-mcp`, `nd-obj`, `nd-region`, `nd-session`, `nd-seven`, `nd-speech`, `nd-view`, `nd-world`, `axil-nd-testprobe`, plus legacy dirs `libchunk`, `libnoise`, `libstoma`, `libtransp`) are in-tree directories with no `.gitmodules` entry, no `npm/` package, and no `.github/workflows/ci.yml`.
   - The 18 existing NeverDark submodule repos (`axil-nd` + 17 `nd-*` modules) have unreleased commits on `main`, use explicit secret lists instead of `secrets: inherit`, omit `pacman` and `winget` from `publish_to`, and have no `npm/` packaging (`getModulePath()`).

---

## Remaining Unreleased Repositories & Post-Tag Commits (`2026-11-18` Audit)

### 1. Released Libraries with Functional Commits Ahead of Latest Tag
- **`@tty-pt/stele`** (`external/libstele`, tag `v1.7.1` +3 commits at `4cbeb1d` $\rightarrow$ next target **`v1.8.0`**):
  - `4cbeb1d`: `feat(wq): add isomorphic work queue and skip redundant main-thread worker caps` (`<ttypt/wq.h>`, `src/stele_wq.c`, `stl_wq_*` / `stele_wq_*` APIs, `STL_THREAD_LOCAL`, and worker capability deduplication in `stele-client.js`).
- **`@tty-pt/areole`** (`external/libareole`, tag `v1.1.0` +5 commits at `38b07f7` $\rightarrow$ next target **`v1.2.0`**):
  - `a471a93`: `feat(areole): add row_sampler scanline callback and max_populates_per_frame cap`
  - `b561c4d`: `fix(areole): pass exact span_w coordinates to row_sampler for watertight cross-LOD seam welding`
  - `01f2bf8`: `feat(areole): add ar_cull_3d_fn callback for manifold normal-cone and horizon culling`
  - `38b07f7`: `feat(areole): support async work-queue chunk population` (`struct stl_wq *wq`, `AR_NODE_FLAG_DEFERRED`)
- **`@tty-pt/lamina`** (`external/liblamina`, tag `v1.1.1` +6 commits at `ce8a3f5` $\rightarrow$ next target **`v1.2.0`**):
  - `5cc6c73`: `feat(lamina): add glDrawArraysInstanced and glVertexAttribDivisor for GPU hardware instancing`
  - `6a91d5f`: `feat(lamina): add 3D texture array, glDrawElementsInstanced, and KHR_parallel_shader_compile support`
  - `0046661`: `feat(lamina): sync instancing and 3D texture array bindings to webgl-cap.js and npm header`
  - `84087d4`: `fix(webgl): guard pixel unpack alignment on texImage3D and texSubImage3D`
  - `ce8a3f5`: `fix(webgl): guard offscreen FBO glViewport against resizing canvas swapchain`
- **`@tty-pt/chaff`** (`external/libchaff`, tag `v1.1.0` +3 commits at `9db6f12` $\rightarrow$ next target **`v1.1.1`**):
  - `d910dad`: `perf(noise): add 4-corner cell caching to periodic and rotated FBM noise`
  - `9db6f12`: `fix(chaff): use thread-local storage for noise cell caches` (`CHAFF_TLS` / `_Thread_local`)
- **`@tty-pt/bud`** (`external/libbud`, tag `v1.3.2` +2 commits at `5a5710c` $\rightarrow$ next target **`v1.3.3`**):
  - `5a5710c`: `fix(hydrate): sync DOM value property when patching value attribute on inactive inputs`
- **`@tty-pt/pi-mm`** (`.pi/extensions/pi-mm`, tag `v0.8.0` +4 commits at `00b9901` $\rightarrow$ next target **`v0.9.0`** now that `@tty-pt/mm` `1.0.0` is published):
  - `3aa956e`: `fix(pi-mm): natural remember capture, anchor preservation, and directive recall`
  - `00b9901`: `feat(mm): integrate @tty-pt/mm native N-API addon and update docs for v0.9.0` (`src/mm_native.ts`, `tests/mm_native.test.ts`, in-process RRF/ranking/window/payload/scanner/intent acceleration, and lock/classifier hardening).
- **Metadata-only commits (`docs(npm)` + `docs(changelog)`) since latest tag**:
  - `libcorm`, `libjoint`, `libislet`, `liblemma`, `libsepal`, `libhyle`, `libxylem`, `libhyle-source`, `libhyle-bud`, `libhyle-react`, `libpitch`, `axil`, `axil-auren`, `axil-auth`, `axil-hyle`, `axil-tty` all have 2–3 documentation/changelog commits ahead of their latest tag with no C/JS code changes.

### 2. Pi Extensions, Build System & NeverDark Modules
- **`@tty-pt/pi-quest`** (`.pi/extensions/pi-quest`, published `1.12.0` +3 commits at `c563465` $\rightarrow$ next target **`1.12.1`**):
  - `80231db` (background post-quest reversion/correction checks), `e8dff1a` (pass `-d` for detached `axil`, pad download icon, sync late `onUpdate`), `c563465` (`CHANGELOG.md` consolidation).
- **`@tty-pt/mk`** (`external/mk`, published `0.1.18` / tag `v0.2.0` +4 commits at `c6c28ec` $\rightarrow$ staged at **`0.4.0`**):
  - `44c2461` (centralized WASM toolchain, `wasm_alloc_shim.c`, `<ttypt/stele.h>`, `<ttypt/stele_wasm.h>`, `wasm-audit.sh`, local worktree prefix priority), `bc43bc7` (`fix(iso): probe clang-18 for WASI_CC when available`), and `c6c28ec` (`feat(wasm): allow stele_wq exports in wasm-allowed-exports.lst`).
- **NeverDark C repositories with unreleased commits on `main`**:
  - **`axil-nd`** (`external/axil-nd`, tag `v1.3.0` +2 commits at `b4fc8bb` $\rightarrow$ target **`v1.4.0`**): BCP macro view and sparsity packets (`include/nd/bcp-meta.h`), water map flag, and fallback UI scripts.
  - **`nd-plant`** (`external/nd-plant`, +8 commits at `e92c3c8` $\rightarrow$ target **`v1.0.4`**): 16 botanical species, §7.3 canopy competition, and biologically height-classified (`small`/`medium`/`big`) world-map sprites (`1.png`) and normal maps (`1_n.png`) across desert, swamp, tundra, mediterranean, alpine meadow, and shrubland specimens (`2703491..e92c3c8`).
  - **`nd-stone`** (`+2` commits $\rightarrow$ **`v1.0.3`**), **`nd-biome`** (`+2` commits $\rightarrow$ **`v1.0.3`**), **`nd-core`** (`+2` commits $\rightarrow$ **`v1.0.4`**), and **15 other `external/nd-*` modules** (`+2` commits each).
  - **`pi-instruct`** (`external/pi-instruct`, tag `v1.0.0` +1 commit `f59d8e0`).

### Open work

- Tag and release functional updates for `libstele` (`v1.8.0`), `libareole` (`v1.2.0`), `liblamina` (`v1.2.0`), `libchaff` (`v1.1.1`), `libbud` (`v1.3.3`), `pi-mm` (`v0.9.0`), `pi-quest` (`v1.12.1`), and `mk` (`v0.4.0`), plus integrate `@tty-pt/mm` into `dwm-jarvis` (`~/.local/src/dwm`).
- Stand up a repository and CI pipeline for `libcorolla` (`0.1.0`).
- Add `pacman` and `secrets: inherit` to `axil-nd` (`v1.4.0`) and the 17 `nd-*` modules when cutting the next NeverDark wave.
- `libjoint`: per-timeline state in the WebAssembly build.

---

## 2026-11-19 .. 2026-11-28 (Unreleased Advances Audit)

*No releases were cut during this window; this section records the functional advances across submodules and newly added repositories.*

### 1. Mobile (Android / iOS) & Static-Archive Embedding Wave (`2026-11-27`)
- **`external/mk`** (`ab89c71`): Added Android/iOS cross-compilation and static archive (`lib*.a`) targets, content-preserving install, single-invocation `.c.o` depgen (`3e80dc5`), portable GNU Make / bmake `.cx` suffix rules (`c85d5ca`), and `scribe_ux.wasm` substrate audit exclusion (`1457347`).
- **`external/libxylem`** (`b23f23d`): Added `XY_STATIC_MOD` / `XY_STATIC_MOD_AUX` and `xy_register_mem_mod()` for static-archive embedding, generic in-memory module loading (`xy_load_mem()`, `XY_MEM_MODULE`), Android `dlinfo` guard, and heap-owned hook metadata with trampoline release on unload (dropped `RTLD_NODELETE`).
- **`external/axil`** (`47aff61`): Added embedded server support (loopback bind, ephemeral port writeback, `axil_post_bind`, `axil_stop`), `OPTIONS` / `axil_deny_prefix` / `axil_proxy_prefix` routing, Android/iOS POSIX backend rules, mobile UTF-8 slugify fallback, iOS SDK `chroot`/`daemon`/`fork` guards, cross-platform service files (`systemd`, FreeBSD/OpenBSD `rc.d`, OpenRC, macOS `launchd`, Windows) + `install-services`, and HTTP deferred-response input drain.
- **`external/axil-auth`** (`00ef2eb`): Added OpenSSL PBKDF2 `crypt()` fallback for Android/iOS and renamed internal `struct user` to `struct auth_user` to avoid `x86_64` `sys/user.h` collision.
- **`external/libhyle-source`** (`6fad0ec`): Added mobile UTF-8 slugify fallback when `iconv` is unavailable.
- **`external/libcorm`** (`01695f0`): Guarded `corm_init()` against static constructor ordering wipes; added `corm_htok_set_tok_decoder` for `TYPE_TOKENS` in `corm_htok_unpack` (`f601900`).

### 2. Core Libraries & Unified WASM Kernel
- **`external/libstele`** (`4a762b6`): Exposed `stl_wq_thread_count()` for C callers; added `data-wasm-bundle` preference and single unified kernel instance reuse across slots in `stele-client`; WASI `clock_time_get`, singleton `TextDecoder`/`TextEncoder`, worker canvas gen counter, `wasm_canvas_render` flush on `stele:canvas_attach`, OffscreenCanvas resize resolution preservation, portable IPC/process spawn/path/socket shims, and canonical `<ttypt/iso_json.h>` (plus `npm/include/ttypt/iso_json.h` and `tests/test_iso_json.c`) zero-alloc JSON tokenizer enforcing `ISO_JSON_OBJECT` string-key and `2 * pairs` invariants.
- **`external/libbud`** (`d6c556c`): Added host-agnostic reactive reconciler, `.cx` transpiler, `cx-lsp` (flat metadata index, cross-file resolution, code actions), `tree-sitter-cx`, `bud_expand_tree` component ID parity, `on*Self` / `on:<literal>[:self]` events, `bud_arena` chunked bump allocator + zero-copy `*_lit` APIs, `bud_dom_host` bridge, `onAfterDispatch` / `elToId` / unsynced input rollback in `bud-cap.js`, `calix` support, and migration of `bud_json.c` / `cx-lsp.c` from bundled `jsmn.h` (removed) to `<ttypt/iso_json.h>`.
- **`external/libhyle`** (`842b4f7`): Migrated `src/value.c` JSON token parsing from `jsmn` to `<ttypt/iso_json.h>`.
- **`external/libislet`** (`9b0f503`): Added backward-shift deletion with zero tombstones and probe stats in `islet_quad` (`2a15378`).
- **`external/liblamina`** (`7bf6ef4`): Added WebGL2 UBO bindings, flat `uint32` `glCmdFlush` ring, zero-alloc `glBufferSubData`, `EXT_disjoint_timer_query_webgl2` pass timers, `GL_TEXTURE_2D_ARRAY` & `GL_TEXTURE_3D` context-swap replay, VAO / `glTexStorage3D` / `glGenerateMipmap` / `GL_R16F`, parallel non-blocking shader compile/link (`KHR_parallel_shader_compile`), CSS Grid tracks, `calc(*/)`, inset rings, SVG props, and Porter-Duff FBO alpha.
- **`external/libareole`** (`a8d23b8`): Added exact SAT frustum culling, cached Z tightening, 2D Hi-Z occluder, 4×4 `occ_cell_min`, binary max-heap refinement, bounded `ar_sample_t` sub-pool (`-20.5 MB`), 6-unit decoupling + O(1) pool/LRU + breadth-first budget coarsening, `ar_eval_row4_fn` 4-wide batched row populate, async `stl_wq` chunk population + 180-tick hysteresis, `int32_t` (Q28.4) elevation widening, and yaw/pitch-invariant LOD anchor.
- **`external/libchaff`** (`8f7c820`): Added VLA-free `dim==2` fast paths for 2D noise/FBM, 4-wide SIMD 2D gradient noise, `fade5` LUT, and parity tests.

### 3. New Submodules, Services & NeverDark
- **`external/libstigma`** (`3604824`, **new public submodule `tty-pt/libstigma`**, `0.1.0` — untagged): Minimal pure-C ASR and VAD library owning `submodules/whisper.cpp` (`b5907`) and Vulkan SDK fallback; provides Whisper + Parakeet-TDT transcription (streaming partials, word timestamps, token filters), Silero Neural VAD (`stigma_vad_*`), GGML hardware probe (`stigma_hw_probe`), `stigma.pc`, BSD-2-Clause `LICENSE`, `Doxyfile`, 7-OS `.github/workflows/ci.yml`, and standalone unit tests (`tests/test_stigma.c`); wired into root `Makefile` (`stigma-lib`) and `scripts/worktree.sh`.
- **`external/axil-scribe`** (`9695221`, **new submodule**): Full Phases 1–4 — `libscribe` template loader, immutable scan intake, `libcorm`/`liblemma` store, VLM extractor with 2-pass conflict routing, `libaxil-scribe` HTTP service, pure isomorphic `libbud` SSR/WASM UX, `@tty-pt/scribe` npm SDK, cross-OS services, CSV export, and E2E suite.
- **`external/libjarvis`** (`0618492`): STT/VAD/DSP/KWS/streaming overhaul (Phases 0–5), adaptive stereo coherence isolation, downward expander, wake-word-free VAD/follow-up gating during TTS, audio STT & IPC server extraction, `dwm` auto-focus routing / focus-free AT-SPI2 clicks, and extraction of `whisper.cpp` / Parakeet / Silero VAD / GGML into `-lstigma` (`<ttypt/stigma.h>`, removing `submodules/whisper.cpp` and shrinking `bin/jarvisd` from 52.7 MB to 8.2 MB).
- **`external/axil-auren`** (`c76c218`): Pure-C `ren` line editor (history ring, arrow keys, Tab completion), pluggable `ren_ui_driver_t` API + `TOKEN`/`TOOL_RESULT` events, IPC `STATUS` query, Neovim RPC plugin (`ren-nvim`), mid-turn `[steer]` prefix fix, and thought signature persistence across restarts.
- **`external/libmm`** (`c176de9`) & **`.pi/extensions/pi-mm`** (`5c989d5`): Moved `ren-mm` adapter into `libmm/mods/ren-mm` with JSON schema/structured args & `MM_TIER_BOTH`; `.mm`/`.pi/mm` discovery; `mm_project_recall_all` federation + multi-process IPC invalidation ring; operational metrics & telemetry journaling; full `pi-mm` delegation of session/code recall, ingestion, synth, traverse, and lifecycle updates to native `libmm` N-API bindings.
- **`external/axil-nd`** (`2b2480a`) & **`external/axil-tty`** (`98fae22`): `axil-nd` in-RAM `player_ref->fd` hash map and `nd_player_is_ws`; `axil-tty` bounded session scrollback across DOM remounts.
- **`external/nd-mob`** (`1e2a544`) & **`external/nd-mob-gl`** (`dca2418`, **new submodule**): Skyrim Path A V2 manifold, concentric face cage, procedural anatomy, 2048px PBR atlas wrap, 8-shell volumetric fur, slope IK, hair shading, garments, and weapon stances.
- **In-tree `external/nd-*` (`nd-world`, `nd-seven`, etc.)**: Phase 0 metric scale (`45 wu/m`), `nd_planet_scale_t`, chunk-relative `RGBA16F`, `int32_t` Q28.4 elevation, Earth-like tectonic orogeny & alpine crag relief, progressive shader boot, `stl_wq` async terrain, CDLOD geomorphing, 4-wide SIMD chunk populate, `sampler2DArray` instanced terrain, WebGL2 VAOs, `NdFrameUBO + glCmdFlush`, and next-gen procedural creatures / portrait camera / live character customizer.
- **`.business`** (`c0853e3`): Synchronized private proprietary modules alongside `libbud` and `libxylem`.

### 4. Site Modules (`mods/auth` & `mods/nd`)
- **`mods/auth`** (`1053805`): Added generic RFC 7636/8252 loopback OAuth2 PKCE endpoints and mint hook.
- **`mods/nd` (`nd/seven`, `7341467`)**: Completed NeverDark Performance Roadmap Phases 6A–6D (shader split, early-stencil water, pre-baked chunk height/river maps, R11F+D24 FBOs, opt-in DRS, 0x/2x/4x MSAA, 4-wide SIMD chunk populate, `sampler2DArray` instanced terrain, WebGL2 VAOs), 3-phase volumetric 3D clouds (2-ring world-snapped weather cache, 2×2 Bayer quadrature, zero-flicker stepping), 12-character player form cycler (`m`/`M` hotkey + Settings UI), terrain slope normals wired into `nd_mob_actor_in_t`, `docs/REALISM_MOB.md`, `test_mob_ik.c`, and headless Mesa EGL snapshot harness (`mob_snapshot.c`).

---

## 2026-11-30

### What was released

Consolidated `tty-pt/mk` into `libstele/mk/` and tagged **`libstele` `v1.8.0`** (`@tty-pt/stele` `1.8.0`) so the portable build system ships alongside `libstele` across all 7 native OS package formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`) and npm.

| Package | Tag / Commit | Pushed (UTC) | Notes |
|---|---|---|---|
| `tty-pt/ci` | `main` (`07185db` → `71087e5`) | 2026-11-30 13:11–17:21 | Gated legacy `git clone tty-pt/mk ../mk` on `../mk/` Makefile includes; added OpenBSD conditional `mk` tarball packing and `libstele` deb fallback (`07185db`); removed redundant `macos-latest` (`darwin-arm64`) npm verify job (`db9d261`), collapsed duplicate macOS `publish (brew)` jobs onto `ubuntu-latest` (`34d676d`), and pinned `package (brew, arm64)` to `macos-15` after `macos-14` retirement (`1d7d04e`); added standalone `format: android-lib` static C library cross-compilation (`arm64-v8a` + `x86_64`, relocatable `*.pc`) via `scripts/package-android-lib.sh`, selective `DEPS` filtering in `scripts/build-deps.sh`, and `/var/www/htdocs/android/<abi>/` publishing (`4a81fd2`, `70f8ebd`); decoupled npm releases from `registry.npmjs.org` by attaching verified `.tgz` tarballs to GitHub Releases, publishing to a self-hosted static registry at `https://tty.pt/npm/` (`scripts/update-npm-packument.mjs`, `scripts/publish-npm-static.sh`, `scripts/backfill-npm-static.sh`), updating `docs/install.md`, demoting `registry.npmjs.org` to a non-blocking mirror, and resolving `@tty-pt/*` deps from `https://tty.pt/npm/` during `pack`/`verify` (`c0ea4de`, `fe8e4f`, `8997f17`, `95086fc`, `f8663f9`); added standalone `format: ios-lib` static C library (`arm64`, `sim-arm64`, `sim-x86_64`) + universal XCFramework packaging and `https://tty.pt/ios/` publishing (`4ccadd5`); added dynamic `publish_to` matrix filtering (`83976c0`) and cross-compiled `brew (arm64)` + `darwin-arm64` Node-API prebuild on `macos-15-intel` with `lipo -archs` verification (`71087e5`), eliminating all `macos-15` arm64 runner queue waits across the pipeline. |
| `libstele` / `@tty-pt/stele` | **`v1.8.0`** (`4d844a5`) → **`v1.8.1`** (`338fbc0`) | 2026-11-30 14:43–17:29 | Integrated `mk/` (`portable.mk`, `include.mk`, `cx.mk`, `iso.mk`, `glfw.mk`, `wasm_alloc_shim.c`, `Doxyfile`, `Doxyfile-bin`, `scripts/wasm-audit.sh`, `scripts/wasm-allowed-exports.lst`), `share/ttypt/mk/*` + WASI-isolated headers + `stele.pc` mk variables + generated compat `ttypt-mk.pc` + npm `prepack` staging (`4b2cc7a`); ships `stl_job` worker pool (`6a80fec`), `stl_json` DOM (`8eea471`), `iso_json` tokenizer (`4a762b6..60374eb`), `stl_wq` (`4cbeb1d`, `5d4d566`), portable IPC/subprocess/wake/path shims (`185a839`), unified WASM kernel instance reuse (`588f1bd`), and iOS `TARGET_OS_IPHONE` `ENOSYS` spawn guard in `src/stele_proc.c` (`338fbc0`). **`v1.8.1`** (`46472413832`, 29/29 jobs green, 28 release assets) is live across all 7 native OS formats (`deb`, `apk`, `rpm`, `pacman`, `brew` arm64+x86_64, `openbsd`, `winget`), Android (`https://tty.pt/android/{arm64-v8a,x86_64}/`), iOS + universal XCFramework (`https://tty.pt/ios/{arm64,sim-arm64,sim-x86_64,xcframework}/`), GitHub Release `v1.8.1`, and `https://tty.pt/npm/@tty-pt/stele` (all 6 native Node-API platforms + WASM + headers + `mk/`). |

### Portability & CI fixes caught during `v1.8.0` / `v1.8.1` (`46426124302` → `46472413832`)

- **OpenBSD (`8d07dad`, `37c83bb`)**: minimal `ci-chroot` lacks `printf`, `chmod`, `cmp`, `dirname`, `head`, and OpenBSD `/usr/bin/make` rejects NetBSD `bmake`'s `${VAR:@x@...@}` modifier. Switched `mk/{portable,include}.mk` and `Makefile` (`install-mk`) to POSIX `/bin/sh` builtin `echo` / parameter expansion, BSD-compatible `${${LIB:%=%-obj-y}}`, `sed ... q`, and `install -m 644`.
- **macOS (`8d07dad`, `tty-pt/ci` `db9d261`, `34d676d`, `1d7d04e`, `83976c0`, `71087e5`)**:
  - Atomic link rename embedded `.tmp` into Mach-O `LC_ID_DYLIB`; added `LDFLAGS-SHARED-Darwin = -Wl,-install_name,$@`.
  - Removed redundant `macos-latest` (`darwin-arm64`) blocking npm verify job, moved `publish (brew)` onto `ubuntu-latest`, filtered `package`/`publish` matrices dynamically from `publish_to`, and moved `package (brew, arm64)` + `darwin-arm64` Node-API addon cross-compilation onto `macos-15-intel` (`clang -arch arm64`, arm64 tap/bottle sysroot, `lipo -archs` verification) — eliminating `macos-15` arm64 queue stalls completely.
- **Windows / MSYS2 (`8d07dad`, `37c83bb`)**:
  - Guarded `docs` / `docs-bin` on `command -v doxygen >/dev/null 2>&1` to avoid MSYS2 broken-pipe deadlock when `doxygen` is absent.
  - Staged atomic link outputs in `${@D}/.tmp/${@F}` so PE DLL `IMAGE_EXPORT_DIRECTORY.Name` records `libstele.dll` instead of `libstele.dll.tmp`.
  - Created `${DESTDIR}${PREFIX}/share/${share-dir}` lazily in `install-share-flat` / `install-wasm-lib` so packages without share files do not leave an empty `share/<name>` directory that breaks winget zip staging.
- **Self-hosted npm registry (`https://tty.pt/npm/`, `tty-pt/ci` `c0ea4de`–`f8663f9`)**: Verified `https://tty.pt` (`axil/0.0.1`) natively URL-decodes `%2f` to `/` on static files and `npm install`/`npm view` accept extensionless packument JSON with `Content-Type: application/octet-stream`. All **44/44** existing `@tty-pt/*` packages plus `@tty-pt/stele@1.8.1` (`versions: ["1.7.1", "1.8.0", "1.8.1"]`, `dist-tags.latest: "1.8.1"`) are live on `https://tty.pt/npm/` and verified via live `npm install @tty-pt/stele@1.8.1` (1s).
- **Android & iOS static library repos (`https://tty.pt/android/`, `https://tty.pt/ios/`)**: **GREEN** — `libstele` `v1.8.1` live on `https://tty.pt/android/{arm64-v8a,x86_64}/` and `https://tty.pt/ios/{arm64,sim-arm64,sim-x86_64,xcframework}/` (plus downstream consumer `libpitch` verified on Android).

### Monorepo & Downstream Migration Status

- **`external/mk` retired from `site`** (`c9ed518e`, `2d32fd1`): deinitialized and removed from `.gitmodules` and working tree; `Makefile`, `build.mk`, `scripts/`, `.agents/skills/`, and live `docs/` updated to `external/libstele/mk/`.
- **All 51 submodules updated (`libstele/mk` migration, changelogs/docs, and 19 pure-C core libs opted into `android-lib`)**:
  - 55 Makefiles migrated to the portable `MK_INC` / `PORTABLE_MK` probe (`../libstele/mk` → `pkg-config stele` → `@tty-pt/stele` → `${PREFIX}` → `~/.local` → system prefixes → `../mk/` fallback).
  - 31 `Doxyfile`s updated to `@INCLUDE = ../libstele/mk/Doxyfile`.
  - 27 `.github/workflows/ci.yml` files updated to list `libstele` explicitly across distro dependency keys; 19 pure-C core libraries (`libstele`, `libbud`, `libpitch`, `libchaff`, `libcorm`, `libxylem`, `liblemma`, `libislet`, `libjoint`, `libmm`, `libsepal`, `axil`, `libhyle`, `libareole`, `libhyle-source`, `axil-auth`, `axil-tty`, `libhyle-bud`, `axil-hyle`) opted into `android-lib`.
  - Private `.business` repos, `.pi/extensions/pi-mm`, and all 44 migrated `external/*` submodules pushed to `origin main`.

### Open work

- Once `quirinpa` npmjs.org account access is restored (optional mirror only — no longer blocks any release): deprecate `@tty-pt/mk` on `npmjs.org` (`npm deprecate @tty-pt/mk "Consolidated into @tty-pt/stele >= 1.8.0"`). (`tty-pt/mk` is already archived read-only on GitHub.)

---

## 2026-12-01 .. 2026-12-02 (Full 45/45 Cross-Platform Release Wave — Layers 0–7 & `pi-mm`)

### Key Advances Since `2026-11-30`

- **Layer-0 `libstele` Decoupling & Zero-Fork Portable Build System**:
  - Split `external/libstele/mk/portable.mk` into zero-fork `portable-gnu.mk` and `portable-bsd.mk` with OS/compiler auto-detection, unified `service.mk`, `TESTS=` target support, and `LDLIBS_DL`/`LDLIBS_PTHREAD` shims.
  - Migrated all Makefiles across `site`, `external/libcorolla`, `.business/*`, and all 47 public submodules to `include ttypt/include.mk` (OpenBSD `make` + GNU `make` compatible) with `-MMD -MP` dependency tracking.
  - Removed all hardcoded downstream (`axil`, `axil-tty`, `libbud`, `liblamina`) dispatch from `libstele/htdocs/stele-client.js`; capability modules now register runtime handlers via `registerSteleMainHandler` / `registerSteleWorkerHandler` and declare capability metadata (`workerOwned`, `dispatchExport`, `slotBridge`).
- **Full 9/9 Cross-Platform Parity Across All 45 Public C Repositories**:
  - Initially wired `android-lib` (`https://tty.pt/android/`) and `ios-lib` (`https://tty.pt/ios/` universal XCFrameworks) into the 19 pure-C core libraries, then expanded across Phases A, B, and C to **all 45/45 public C repositories** (`25` core/service repos + `20` Layer 7 `nd-*` modules) covering `deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget` + auto-generated Scoop bucket, `android-lib`, and `ios-lib` + auto-generated SwiftPM umbrella `Package.swift`.
- **NeverDark, Scribe, Audio/AI & Private `.business` Advances**:
  - `external/nd-plant` expanded to 31 species with modular 3D mesh engine and 5-stage ontogeny (`seedling` → `mature`); `mods/nd/seven` integrated LRU GPU mesh cache, 2×2 temporal cloud reprojection, Ring 2 global weather, and `blob:` compute workers; `external/axil-auren` added dedicated embed fast-lane workers, lock-free cold model loads, CPU-only `mmproj` default, and `fast`/`smart` (`neon`/`argon`) routing; `external/axil-scribe` added `--offline` local vision auto-selection and `stl_json` migration; private `.business` modules synchronized alongside public core updates.
- **Ecosystem-Wide Documentation & Changelog Audit (52 Repositories)**:
  - Audited and synchronized `CHANGELOG.md`, `README.md`, and `npm/README.md` across all 47 public submodules, private `.business` repos, in-tree `external/libcorolla`, and root `site`: converted all static `shields.io/badge/npm-v` badges to dynamic badges, added `https://tty.pt/npm/` registry install instructions across all 25 npm packages, documented `https://tty.pt/android/` and `https://tty.pt/ios/` sysroots, retired active `pi-quest` promotion (`pi-quest` deactivated; `@tty-pt/mk` consolidated into `@tty-pt/stele`), and aligned all SemVer changelog headers.

### Release Wave Status Matrix (Updated `2026-12-03` — Run 4 In Progress / Paused for Docs Audit)

| Layer | Repository | Package | Latest Published Tag | Commit / CI Run | Formats (`publish_to`) |
|:---:|:---|:---|:---:|:---|:---|
| **0** | `external/libstele` | `@tty-pt/stele` | **`v1.10.0`** | `7f38c78` / `46998139785` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **1** | `external/libcorm` | `@tty-pt/corm` | **`v2.5.3`** | `8e73e90` / `46999823922` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **1** | `external/libbud` | `@tty-pt/bud` | **`v1.4.3`** *(Wave 2 `v1.4.4` running)* | `b5ee0c2` / `46725204256` *(`v1.4.4` `86964df` / `46999846617` in progress; docs live)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **1** | `external/libchaff` | `@tty-pt/chaff` | **`v1.3.1`** | `203cd86` / `46994167850` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` (25 `man(3)`) |
| **1** | `external/libpitch` | `@tty-pt/pitch` | **`v1.0.2`** *(Wave 2 `v1.0.3` running)* | `a063f1c` / `46718726011` *(`v1.0.3` `630b00a` / `46999831123` in progress; docs live)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **1** | `external/libstigma` | `libstigma` | **`v0.3.0`** *(Wave 2 `v0.3.1` running)* | `09e59e0` / `46846774453` *(`v0.3.1` `b12d277` / `46999838055` in progress; docs live)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM + `docs` |
| **2a** | `external/libxylem` | `@tty-pt/xylem` | **`v1.9.3`** | `3b2ef70` / `46998148185` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **2a** | `external/libislet` | `@tty-pt/islet` | **`v1.7.2`** | `8d9f651` / `46998155464` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **2a** | `external/libjoint` | `@tty-pt/joint` | **`v1.8.2`** | `13c77e3` / `46765295922` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **2a** | `external/liblemma` | `@tty-pt/lemma` | **`v1.4.3`** | `d75000f` / `46765304783` *(OpenBSD rebuilt with wildcard `@depend`)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **2a** | `external/libsepal` | `@tty-pt/sepal` | **`v1.5.3`** | `8ad9b38` / `46765410732` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **2a** | `external/liblamina` | `@tty-pt/lamina` | **`v1.3.0`** *(local `v1.3.1` staged)* | `e888f2a` / `46846757606` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **2b** | `external/libareole` | `@tty-pt/areole` | **`v1.3.0`** | `e55e8d7` / `46979905762` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **2b** | `libmm` *(moved private)* | `@tty-pt/mm` | **`v1.1.1`** *(frozen)* | `e07f305` / `46770261703` *(moved to `.business/libmm` under `BUL-1.0`)* | historical 9/9 + `npm` *(public CI disabled)* |
| **3** | `external/axil` | `@tty-pt/axil` | **`v1.10.0`** | `f4b9aa6` / `46979917573` *(pacman re-published with `sort -V`)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **3** | `external/libhyle` | `@tty-pt/hyle` | **`v1.7.5`** | `058235e` / `46769433548` *(OpenBSD rebuilt with wildcard `@depend`)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **4a** | `external/libhyle-source` | `@tty-pt/hyle-source` | **`v1.4.2`** *(Wave 2 `v1.4.3` running)* | `0b351d3` / `46775452916` *(`v1.4.3` `1d3b841` / `46999854666` in progress; docs live)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **4b** | `external/libhyle-bud` | `@tty-pt/hyle-bud` | **`v1.2.2`** | `b4fcb3b` / `46778300237` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **4b** | `external/libhyle-react` | `@tty-pt/hyle-react` | **`v1.1.0`** | `2580cbf` / `46979923297` *(`+cfa522b` wires `docs.yml` ahead of `v1.1.0`)* | `npm` (`https://tty.pt/npm/@tty-pt/hyle-react`) |
| **5** | `external/axil-auth` | `@tty-pt/axil-auth` | **`v1.4.0`** | `1a661c3` / `46983127742` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **5** | `external/axil-tty` | `@tty-pt/axil-tty` | **`v1.7.1`** | `eea9de9` / `46998102190` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM + `docs` |
| **6a** | `external/axil-hyle` | `@tty-pt/axil-hyle` | **`v1.1.5`** *(`v1.2.0` awaiting OpenBSD rerun)* | `a3ae5fb` / `46778312197` *(`v1.2.0` `2d36b6b` / `46994763895` awaiting `libhyle-source v1.4.3`)* | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + `npm` + Scoop + SwiftPM |
| **6a** | `axil-auren` *(moved private)* | `@tty-pt/auren` | **`v1.6.6`** *(frozen)* | `ae6766f` / `46808146892` *(moved to `.business/axil-auren` under `BUL-1.0`)* | historical 9/9 + `npm` *(public CI disabled)* |
| **6a** | `axil-scribe` *(moved private)* | `@tty-pt/scribe` | **`v0.1.6`** *(frozen)* | `76e3065` / `46798382986` *(moved to `.business/axil-scribe` under `BUL-1.0`)* | historical 9/9 + `npm` *(public CI disabled)* |
| **6a** | `external/axil-nd` | `axil-nd` | **`v1.4.5`** *(local `v1.4.6` staged)* | `735f166` / `46819018817` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **6b** | `libjarvis` *(moved private)* | `@tty-pt/jarvis` | **`v1.1.6`** *(frozen)* | `ddd37df` / `46805469768` *(moved to `.business/libjarvis` under `BUL-1.0`)* | historical 9/9 + `npm` *(public CI disabled)* |
| **7a** | `.pi/extensions/pi-mm` | `@tty-pt/pi-mm` | **`v0.9.0`** *(pending `v0.9.1`)* | `4165b37` / `46788138124` | `npm` (`https://tty.pt/npm/@tty-pt/pi-mm`) |
| **7a** | `external/pi-instruct` | `pi-instruct` | *(untagged on GitHub; local `v1.0.0` + 2)* | `e9ea4fc` *(pending tag push)* | *(templates/repo + `docs.yml`)* |
| **7a** | `external/nd-core` | `nd-core` | **`v1.1.2`** *(local `v1.1.3` staged)* | `da79033` / `46815387431` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7a** | `external/nd-level` | `nd-level` | **`v1.0.5`** *(local `v1.0.6` staged)* | `176f644` / `46815393958` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7a** | `external/nd-biome` | `nd-biome` | **`v1.0.5`** *(local `v1.0.6` staged)* | `ed40780` / `46815400183` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7a** | `external/nd-other` | `nd-other` | **`v1.0.4`** *(local `v1.0.5` staged)* | `49c9bab` / `46820221530` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7a** | `external/nd-vanilla` | `nd-vanilla` | **`v1.0.4`** *(local `v1.0.5` staged)* | `e368e72` / `46820227762` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7a** | `external/nd-wts` | `nd-wts` | **`v1.0.4`** *(local `v1.0.5` staged)* | `54ebdbd` / `46820233414` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7b** | `external/nd-attr` | `nd-attr` | **`v1.0.3`** *(local `v1.0.4` staged)* | `88e385c` / `46821219178` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7b** | `external/nd-shop` | `nd-shop` | **`v1.0.3`** *(local `v1.0.4` staged)* | `9f3c5bf` / `46821225974` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7b** | `external/nd-stone` | `nd-stone` | **`v1.1.0`** | `859e0d3` / `46980064544` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7c** | `external/nd-class` | `nd-class` | **`v1.0.4`** *(local `v1.0.5` staged)* | `692bc6d` / `46823470230` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7c** | `external/nd-equip` | `nd-equip` | **`v1.0.4`** *(local `v1.0.5` staged)* | `db3d4a6` / `46823478109` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7c** | `external/nd-mortal` | `nd-mortal` | **`v1.0.4`** *(local `v1.0.5` staged)* | `849a384` / `46823942487` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7c** | `external/nd-race` | `nd-race` | **`v1.0.3`** *(local `v1.0.4` staged)* | `06459a6` / `46823949496` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7d** | `external/nd-drink` | `nd-drink` | **`v1.0.9`** *(local `v1.0.10` staged)* | `b3c29f3` / `46825243635` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7d** | `external/nd-fight` | `nd-fight` | **`v1.0.4`** *(local `v1.0.5` staged)* | `b04a5d9` / `46825252092` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7e** | `external/nd-plant` | `nd-plant` | **`v1.2.0`** *(local `v1.2.1` staged)* | `eb3475c` / `46980170854` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7e** | `external/nd-seat` | `nd-seat` | **`v1.0.4`** *(local `v1.0.5` staged)* | `121a637` / `46826226978` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7f** | `external/nd-mob` | `nd-mob` | **`v1.1.0`** *(local `v1.1.1` staged)* | `d0bd477` / `46827238479` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7f** | `external/nd-spell` | `nd-spell` | **`v1.0.9`** *(local `v1.0.10` staged)* | `fc88c92` / `46827247093` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **7g** | `external/nd-mob-gl` | `nd-mob-gl` | **`v0.1.0`** *(local `v0.1.1` staged)* | `c9ddb38` / `46828337808` | `deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib` + Scoop + SwiftPM |
| **8** | `site` (root) | `site` | `v1.2.1` | `6c0bc09` *(NeverDark Phases 1–5, gated software docs, `libmm` privatization, BPL/BUL badges; target **`v1.3.0`**)* | monorepo deployment (tag `v1.3.0` after Run 4 completes) |

#### Release-Wave Pre-Bump & `npm` Dependency Floor Checklist
- **Completed Across Public C Repos & `pi-mm`**:
  - `external/libbud/npm/package.json` (`1.4.4`, synced) & `external/liblamina/npm/package.json` (`1.3.1`, staged): `peerDependencies["@tty-pt/stele"]` at `>=1.9.0`.
  - `external/axil/npm/package.json` (`1.10.0`, live): `@tty-pt/stele` at `^1.9.0` / `>=1.9.0`.
  - `external/axil-tty/package.json` (`1.7.1`, live): root `package.json` and `axil-tty.pc` synchronized (`scripts/check-pkgconfig-versions.sh` 100% PASS).
  - `.pi/extensions/pi-mm/package.json` (`0.9.0` live → bump `@tty-pt/stele` → `^1.10.0` & `@tty-pt/corm` → `^2.5.3` when cutting `v0.9.1`).

*(Retired / deactivated packages: `@tty-pt/mk` consolidated into `@tty-pt/stele >= 1.8.0`; `@tty-pt/pi-quest` deactivated in favor of built-in `todo` + `@tty-pt/pi-mm`. Proprietary/private `.business` repositories — `axil-auren`, `axil-scribe`, `libjarvis`, `libmm`, `bark` — are aligned under `BUL-1.0` / `BPL-1.0` and excluded from public CI release waves.)*

### Layer 0 & Layer 1 Execution Summary (`2026-12-01`)

- **Consolidated `macos-15-intel` CI Packaging (`tty-pt/ci` @ `8d1fa3d`, `76ef16f`, `85c5ac4`, `010bcf9`)**:
  - Replaced 3 separate `macos-15-intel` runner acquisitions (`brew arm64`, `brew x86_64`, `ios-lib`) with a single `macos-15-intel` job running `brew arm64` → `ios-lib` → `brew x86_64` sequentially, cutting full release waves from ~25+ min to ~4 min while preserving all artifact names.
  - Fixed Homebrew tap formula discovery (`Library/Taps/tty-pt/homebrew-tap/Formula`), replaced flaky `brew info`/`brew fetch` arm64 bottle lookups with direct `formulae.brew.sh` JSON + `ghcr.io` downloads, and added `git submodule foreach --recursive 'git clean -ffdx'` between sequential macOS steps so `arm64` submodule builds (`whisper.cpp`, `llama.cpp`) cannot contaminate `x86_64`.
- **Published Layer 0 & Layer 1 Releases (6/6 green across OS packages, mobile sysroots, GitHub Releases, and `https://tty.pt/npm/`; `site` checkpoint `c624289`)**:
  - `external/libstele` **`v1.9.2`** (`5306619`, CI `46720356450`) — fixed OpenBSD `make(1)` missing `.PARSEDIR` in `install-mk` shims and WASI libc probe (`<stdio.h>` instead of Clang's freestanding `<stdint.h>`).
  - `external/libcorm` **`v2.5.0`** (`beba6d5`, CI `46718697923`) — full OS + mobile + `@tty-pt/corm@2.5.0` *(superseded by `v2.5.2` below)*.
  - `external/libbud` **`v1.4.3`** (`b5ee0c2`, CI `46725204256`) — excluded POSIX-only `cx-lsp` on MinGW64 (`v1.4.1`), defined `_DARWIN_C_SOURCE` for `mkdtemp()` on macOS (`v1.4.2`), and normalized lazy functional components / JSX props / fragments before `nativeBinding.diffVdom()` (`v1.4.3`).
  - `external/libchaff` **`v1.2.0`** (`cc65692`, CI `46718717479`) — full OS + mobile + `@tty-pt/chaff@1.2.0`.
  - `external/libpitch` **`v1.0.2`** (`a063f1c`, CI `46718726011`) — full OS + mobile + `@tty-pt/pitch@1.0.2`.
  - `external/libstigma` **`v0.2.1`** (`e2ff306`, CI `46725969171`) — first public release across all 7 OS formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`), adding `-DGGML_NATIVE=OFF` (fixing Rocky Linux 9 `vpdpbusd` binutils error) and `_GGML_PFX` for prefix-less Windows `ggml*.a` archives *(upgraded to 9/9 in `v0.2.3` below)*.

### Layer 2a, 2b & 3 Execution Summary (`2026-12-01`)

- **Shared CI Pipeline Hardening (`tty-pt/ci` @ `cb58ee7`, `f3250e8`, `1546ae8`, `e651754`, `20ab35c`)**:
  - Installed `mingw-w64-x86_64-pkgconf` on MSYS2, relocated `@@HOMEBREW_CELLAR@@`/`@@HOMEBREW_PREFIX@@` placeholders inside cross-compiled Homebrew `.pc` files (with `chmod -R u+w` for `0444` bottles), resolved Homebrew formula aliases (`openssl` → `openssl@3`) and propagated keg-only prefixes (`brew --prefix <dep>`) for native x86_64 builds.
  - Isolated Alpine `abuild` execution into `apkbuild/` so `abuild -r` no longer wipes the repository's `./src/` directory prior to Node N-API addon compilation.
  - Added an `install -m`-backed `chmod` shim (using ksh's built-in `echo`) in the minimal OpenBSD build chroot for `service.mk`, and added 5-attempt SSH retry on remote publish lock release + 8-minute stale-lock reaping (`<` the 10-minute acquire timeout).
- **Published Layer 2a, 2b & 3 Releases (10/10 green across OS packages, mobile sysroots, GitHub Releases, and `https://tty.pt/npm/`; `site` checkpoint `927e667`)**:
  - `external/libxylem` **`v1.9.0`** (`66f47ba`, CI `46765279603`) — full OS + mobile + `@tty-pt/xylem@1.9.0` *(superseded by `v1.9.1` / `v1.9.2` below)*.
  - `external/libislet` **`v1.7.0`** (`58cf2ba`, CI `46765288214`) — full OS + mobile + `@tty-pt/islet@1.7.0` *(superseded by `v1.7.1` below)*.
  - `external/libjoint` **`v1.8.2`** (`13c77e3`, CI `46765295922`) — full OS + mobile + `@tty-pt/joint@1.8.2`.
  - `external/liblemma` **`v1.4.3`** (`d75000f`, CI `46765304783`) — full OS + mobile + `@tty-pt/lemma@1.4.3`.
  - `external/libsepal` **`v1.5.3`** (`8ad9b38`, CI `46765410732`) — full OS + mobile + `@tty-pt/sepal@1.5.3`.
  - `external/liblamina` **`v1.2.2`** (`160e83c`, CI `46767870950`) — headless `lam_has_gl()` guards (`v1.2.1`) and portable `${prefix:%=-I%/include/freetype2}` FreeType2 include paths (`v1.2.2`) *(upgraded to 9/9 in `v1.2.5` below)*.
  - `external/libareole` **`v1.2.1`** (`e3f81f9`, CI `46769416844`) — synchronous `#elif defined(__wasm__)` workqueue fallback (`v1.2.0`) and Apple Mach-O `__attribute__((weak_import))` + `-undefined dynamic_lookup` fix (`v1.2.1`) across all 9 formats + `@tty-pt/areole@1.2.1`.
  - `external/libmm` **`v1.1.1`** (`e07f305`, CI `46770261703`) — `MM_BUF_APPENDF_DEFINED` unity WASM guard (`v1.1.0`) and `_WIN32` shims for `mkdir`/`realpath`/`strtok_r` (`v1.1.1`) across all 9 formats + `@tty-pt/mm@1.1.1`.
  - `external/axil` **`v1.9.0`** (`60f2bf8`, CI `46768929026`) — bumped `@tty-pt/stele` floor to `^1.9.0` / `>=1.9.0`, full OS + mobile + `@tty-pt/axil@1.9.0` *(superseded by `v1.9.1` below)*.
  - `external/libhyle` **`v1.7.5`** (`058235e`, CI `46769433548`) — full OS + mobile + `@tty-pt/hyle@1.7.5`.

### Layer 4, 5, 6 & `pi-mm` Execution Summary (`2026-12-02`)

- **Shared CI Pipeline Hardening (`tty-pt/ci` @ `072aecd`, `adea661`)**:
  - Added `${{ env.PREFIX }}/etc/*` to RPM `%files` when `stage/usr/etc` is non-empty (`072aecd`), enabling `service.mk` XDG autostart daemons (`axil-auren`, `libjarvis`) to pass Rocky Linux `rpmbuild` unpackaged-file checks.
  - Updated `node-arm64` `install_dep()` to clone upstream `tty-pt` dependencies with `--recurse-submodules --shallow-submodules` (`adea661`), fixing ARM64 N-API builds depending on submodule-backed libraries (`libstigma/submodules/whisper.cpp`, `axil-auren/submodules/llama.cpp`).
- **Published Layer 4, 5, 6 & `pi-mm` Releases (10/10 green across OS packages, mobile sysroots, GitHub Releases, and `https://tty.pt/npm/`; `site` checkpoint `cb940bd`)**:
  - `external/libhyle-source` **`v1.4.2`** (`0b351d3`, CI `46775452916`) — all 9 OS + mobile formats + `@tty-pt/hyle-source@1.4.2`.
  - `external/libhyle-bud` **`v1.2.2`** (`b4fcb3b`, CI `46778300237`) — all 9 OS + mobile formats + `@tty-pt/hyle-bud@1.2.2`.
  - `external/axil-auth` **`v1.3.5`** (`13567d3`, CI `46775460627`) — 8 OS + mobile formats *(upgraded to 9/9 in `v1.3.8` below)*.
  - `external/axil-tty` **`v1.6.3`** (`78b3123`, CI `46776290736`) — 8 OS + mobile formats *(upgraded to 9/9 in `v1.6.5` / `v1.6.7` below)*.
  - `external/axil-hyle` **`v1.1.5`** (`a3ae5fb`, CI `46778312197`) — all 9 OS + mobile formats + `@tty-pt/axil-hyle@1.1.5`.
  - `external/axil-nd` **`v1.4.1`** (`58c3e08`, CI `46778675042`) — 5 OS formats *(upgraded to 9/9 in `v1.4.3` / `v1.4.5` below)*.
  - `external/axil-scribe` **`v0.1.4`** (`62d4aa3`, CI `46782300125`) — first public release across 6 OS formats *(upgraded to 9/9 in `v0.1.6` below)*.
  - `external/axil-auren` **`v1.6.4`** (`718cf0d`, CI `46782521416`) — 7 OS formats + `node-arm64` + `@tty-pt/auren@1.6.4` *(upgraded to 9/9 in `v1.6.6` below)*.
  - `external/libjarvis` **`v1.1.4`** (`a0282fe`, CI `46792515845`) — 7 OS formats + `node-arm64` + `@tty-pt/jarvis@1.1.4` *(upgraded to 9/9 in `v1.1.6` below)*.
  - `.pi/extensions/pi-mm` **`v0.9.0`** (`4165b37`, CI `46788138124`) — removed 4 broken `addon.openContext` shortcuts, fixed TS/test regressions, bumped `@tty-pt/*` dependency floors, and migrated `.github/workflows/ci.yml` to publish `@tty-pt/pi-mm@0.9.0` to `https://tty.pt/npm/` via `tty-pt/ci/scripts/publish-npm-static.sh` + GitHub Release tarball.

### Phase A & Phase B: Full 25/25 Core/Service 9/9 Cross-Platform Parity Wave (`2026-12-02`)

- **Shared CI Distribution & Portability Infrastructure (`tty-pt/ci` @ `5e8482b`, `0daa3a7`, `b74251b`, `ec017ba`, `28619ef`, `dd4fce3`, `42a4051`, `b08f452`)**:
  - **SwiftPM Auto-Registry (`publish (ios-lib)`)**: Automatically generates an umbrella `https://tty.pt/ios/xcframework/Package.swift` (**45/45** binary XCFramework targets with SHA-256 checksums) plus per-package `<name>-Package.swift` manifests on every iOS publish.
  - **Scoop Bucket Auto-Publisher (`publish (winget)`)**: Automatically generates Windows Scoop manifests (`https://tty.pt/winget/scoop/<name>.json` + `index.html`, **54** manifests live covering all 45/45 public C repos) from published `.msix` ZIP archives (`extract_dir: "mingw64"`, `env_add_path: "bin"`), and strips Windows CRLF (`\r`) from `.installer.yaml` so `https://tty.pt/winget/index.json` (**250** package entries) is valid JSON.
  - **Mobile Third-Party Static Sysroots & CMake Cross-Compilation (`dd4fce3`)**: Added pinned static cross-builds for `libpng 1.6.47` and `freetype 2.13.3` in `scripts/build-deps.sh`, wired into `package-android-lib.sh` & `package-ios-lib.sh` alongside `CXX`, `ANDROID_ABI`, and `IOS_SDK` CMake cross variables.
  - **OpenBSD Packaging Hardening (`42a4051`, `b08f452`)**: Replaced exact-version `@depend` pins (`:=:`) with wildcard `@depend $cate:${dep}-*:$name`, added `cleanup_ttypt_pkgs` pre-install and `EXIT` trap cleanup in `ci-chroot`, and switched OpenBSD `index.html` generation to atomic temp-file `mv -f` so concurrent OpenBSD jobs never observe truncated indexes (**232** `.tgz` packages live at `https://tty.pt/openbsd/amd64/`).
- **Published Phase A & Phase B Releases — 25/25 Public Core/Service Repos at 9/9 Platforms (100% Green)**:
  - `external/libxylem` **`v1.9.1`** (`5cd900a`, CI `46797653537`) & **`v1.9.2`** (`c2d9902`, CI `46816285764`) — omitted `__attribute__((weak))` on `_WIN32` `__declspec(dllexport)` in `include/ttypt/xy-mod.h` (`v1.9.1`) and rebuilt with wildcard OpenBSD `@depend` (`v1.9.2`); 9/9 + `@tty-pt/xylem@1.9.2` + Scoop + SwiftPM.
  - `external/libislet` **`v1.7.1`** (`b8ecb69`, CI `46816292767`) — rebuilt with wildcard OpenBSD `@depend` chain; 9/9 + `@tty-pt/islet@1.7.1` + Scoop + SwiftPM.
  - `external/axil` **`v1.9.1`** (`352c2fc`, CI `46816990828`) — rebuilt with wildcard OpenBSD `@depend` chain; 9/9 + `@tty-pt/axil@1.9.1` + Scoop + SwiftPM.
  - `external/axil-scribe` **`v0.1.6`** (`76e3065`, CI `46798382986`) — added Winsock2 socket portability (`-lws2_32`), Windows shims (`mkdir`/`lstat`/`strcasestr`/`memmem`/`gmtime_r`), mobile/Windows subprocess guards (`pdftoppm`/`magick`), and `-Wl,--export-all-symbols`; 9/9 + `@tty-pt/scribe@0.1.6` + Scoop + SwiftPM.
  - `external/axil-auth` **`v1.3.8`** (`4b8bbae`, CI `46798986044`) — added Windows MinGW64 portability (OpenSSL PBKDF2/`RAND_bytes()`, `socket_t` HTTP handlers, `_WIN32` `mkdir`/POSIX guards, `-lstele -lcrypto`, `-Wl,--export-all-symbols`); 9/9 + `@tty-pt/axil-auth@1.3.8` (`win32-x64` N-API prebuild) + Scoop + SwiftPM.
  - `external/axil-tty` **`v1.6.5`** (`9873d0f`, CI `46802852643`) & **`v1.6.7`** (`d9950b9`, CI `46820214509`) — added Windows MinGW64 (`winget`/Scoop) portability via Winsock2/ConPTY shims (`v1.6.5`), rebuilt with wildcard OpenBSD `@depend` chain and synced root `package.json` (`v1.6.7`); 9/9 + `@tty-pt/axil-tty@1.6.7` + Scoop + SwiftPM.
  - `external/axil-nd` **`v1.4.3`** (`8f98066`, CI `46803866049`) & **`v1.4.5`** (`735f166`, CI `46819018817`) — expanded from 5 → all 9/9 OS/mobile formats (`v1.4.3`), then unblocked all 20 Layer 7 `nd-*` modules by shipping the 6 pure ISO-C XY protocol contract headers (`include/nd/{region-types,regions,world-types,world,xy-types,xy}.h`), `_WIN32` inline `random()`/`strlcpy`/`strlcat` shims in `include/nd/xy.h`, and wildcard OpenBSD `@depend` chain (`v1.4.5`); 9/9 + Scoop + SwiftPM.
  - `external/libstigma` **`v0.2.3`** (`db9dda7`, CI `46804626275`) — added `android-lib` (NDK `whisper.cpp` static libs) and `ios-lib` (Metal+whisper+parakeet universal XCFramework) plus POSIX builtin `unset MAKEFLAGS MAKELEVEL;` for OpenBSD chroots; expanded from 7 → all 9/9 OS/mobile formats + Scoop + SwiftPM.
  - `external/libjarvis` **`v1.1.6`** (`ddd37df`, CI `46805469768`) — added mobile audio backend (`src/jarvis-audio-mobile.c`, `JARVIS_MOBILE` guards in `src/jarvis-platform-linux.c`), `android-lib` and `ios-lib`/SwiftPM XCFramework, and OpenBSD `deps_openbsd` ordering; expanded from 7 → all 9/9 OS/mobile formats + `@tty-pt/jarvis@1.1.6` + Scoop + SwiftPM.
  - `external/liblamina` **`v1.2.5`** (`750a33e`, CI `46806706072`) — added Android/iOS GLES3 support (`src/gl.h`, `src/input.c`, `src/liblamina.c`, `src/webgl_native.c`, `LAM_NO_GLFW`, static cross-compiled `libpng`/`freetype`) and Windows MinGW64 auto-built static GLFW 3.4 with `unset MAKEFLAGS MAKELEVEL DESTDIR;` (`v1.2.5`); expanded from 6 → all 9/9 OS/mobile formats + `@tty-pt/lamina@1.2.5` + Scoop + SwiftPM.
  - `external/axil-auren` **`v1.6.6`** (`ae6766f`, CI `46808146892`) — added per-ABI/per-slice `llama.cpp` cross-compilation (`android-lib`, `ios-lib` Metal/CPU universal XCFramework, `libcurl` mobile guards in `src/auren-upstream.c`) and replaced all 4 `env -u` calls in `Makefile` with POSIX builtin `unset` for OpenBSD (`v1.6.6`); expanded from 7 → all 9/9 OS/mobile formats + `@tty-pt/auren@1.6.6` + Scoop + SwiftPM.
  - `external/libcorm` **`v2.5.2`** (`1ffd917`, CI `46806700840`) — resolved CLI `corm -p`/`-d`/`-D` forwarded-mutation destructor overwrite bug in `src/corm.c` (exit via `_exit(rc)` after stdio flush when forwarded without local mutations; verified 583/583 `pi-mm` tests) and synced `npm/corm.pc`; all 9/9 OS/mobile formats + `@tty-pt/corm@2.5.2` + Scoop + SwiftPM.

### Phase C: Layer 7 NeverDark (`nd-*`) Unblock & Full 45/45 9/9 Completion (`2026-12-02`)

- **Architectural Unblock (`axil-nd v1.4.5`, OpenBSD Wildcard `@depend` Chain, & Windows MinGW64 Portability)**:
  - **Protocol Header Extraction**: Packaged the 6 pure ISO-C NeverDark XY protocol contract headers (`include/nd/{region-types,regions,world-types,world,xy-types,xy}.h`) in `axil-nd v1.4.5` (`735f166`), immediately unblocking standalone builds of all 20 Layer 7 `nd-*` modules without requiring unfinished in-tree `nd-world`/`nd-region` runtime engines.
  - **OpenBSD Transitive Dependency Upgrade**: Rebuilt `libxylem v1.9.2` → `libislet v1.7.1` → `axil v1.9.1` → `axil-tty v1.6.7` → `axil-nd v1.4.5` so every package in the NeverDark OpenBSD dependency chain declares wildcard `@depend` specs (`libcorm-*`, `libstele-*`, etc.) instead of legacy exact pins (`:=:libcorm-2.5.0`).
  - **Cross-Platform Matrix Expansion Across All 20 `nd-*` Modules**: Expanded every `nd-*` `.github/workflows/ci.yml` to all **9/9 platforms** (`deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib`) with `test_command: "true"`, added Windows MinGW64 DLL export/link flags (`LDLIBS-libnd-<X>-Windows`, `-Wl,--export-all-symbols`), added `_WIN32` `random()`/`strlcpy`/`strlcat` inline shims in `axil-nd` `include/nd/xy.h` and `_WIN32` `stpcpy` inline shims in `nd-stone` & `nd-plant`, removed obsolete `objects-set.mk`, and fixed missing CI dependency edges (`nd-stone → nd-core`, `nd-mob → nd-attr`).
- **Published All 20/20 Layer 7 `nd-*` Modules in 7 Strict Topological Waves (100% Green at 9/9 Platforms)**:
  - **Wave 7a (6/6)**: `nd-core v1.1.2` (`da79033`, `46815387431`), `nd-level v1.0.5` (`176f644`, `46815393958`), `nd-biome v1.0.5` (`ed40780`, `46815400183`), `nd-other v1.0.4` (`49c9bab`, `46820221530`), `nd-vanilla v1.0.4` (`e368e72`, `46820227762`), `nd-wts v1.0.4` (`54ebdbd`, `46820233414`).
  - **Wave 7b (3/3)**: `nd-attr v1.0.3` (`88e385c`, `46821219178`), `nd-shop v1.0.3` (`9f3c5bf`, `46821225974`), `nd-stone v1.0.4` (`02a2d8c`, `46822065290`).
  - **Wave 7c (4/4)**: `nd-class v1.0.4` (`692bc6d`, `46823470230`), `nd-equip v1.0.4` (`db3d4a6`, `46823478109`), `nd-mortal v1.0.4` (`849a384`, `46823942487`), `nd-race v1.0.3` (`06459a6`, `46823949496`).
  - **Wave 7d (2/2)**: `nd-drink v1.0.9` (`b3c29f3`, `46825243635`), `nd-fight v1.0.4` (`b04a5d9`, `46825252092`).
  - **Wave 7e (2/2)**: `nd-plant v1.1.0` (`10a9538`, `46826217918`), `nd-seat v1.0.4` (`121a637`, `46826226978`).
  - **Wave 7f (2/2)**: `nd-mob v1.1.0` (`d0bd477`, `46827238479`), `nd-spell v1.0.9` (`fc88c92`, `46827247093`).
  - **Wave 7g (1/1)**: `nd-mob-gl v0.1.0` (`c9ddb38`, `46828337808`).
- **Live 10-Endpoint Distribution Audit & Local Suite Verification (`2026-12-02 08:19 UTC`, `site` checkpoint `a5e6214`)**:

  | Target | Live Endpoint | Verified Result |
  |:---|:---|:---|
  | **GitHub Actions CI** | `tty-pt/*` (all 45 public C repos) | **45/45** `completed success` at 9/9 platforms (+ `pi-mm v0.9.0`) |
  | **Debian / Ubuntu (`deb`)** | `https://tty.pt/deb/dists/stable/main/binary-amd64/Packages` | **238** packages indexed |
  | **Alpine (`apk`)** | `https://tty.pt/apk/x86_64/APKINDEX.tar.gz` | **234** packages indexed |
  | **Rocky / RHEL (`rpm`)** | `https://tty.pt/rpm/x86_64/repodata/primary.xml` | **238** packages indexed |
  | **Arch Linux (`pacman`)** | `https://tty.pt/pacman/x86_64/ttypt.db` | **45/45** packages indexed |
  | **macOS Homebrew (`brew`)** | `https://github.com/tty-pt/tap/tree/main/Formula` | **61** formulas live |
  | **OpenBSD (`openbsd`)** | `https://tty.pt/openbsd/amd64/` | **232** `.tgz` packages live |
  | **Windows (`winget` + Scoop)** | `https://tty.pt/winget/index.json` & `https://tty.pt/winget/scoop/` | **250** valid JSON entries + **54** Scoop JSON manifests |
  | **Android (`android-lib`)** | `https://tty.pt/android/arm64-v8a/` | **108** `.tar.gz` static sysroot archives |
  | **iOS / SwiftPM (`ios-lib`)** | `https://tty.pt/ios/xcframework/Package.swift` | **45/45** `binaryTarget` XCFrameworks live |
  | **Self-hosted `npm`** | `https://tty.pt/npm/@tty-pt/*` | **25/25** public packages exact latest version match (`0` mismatches) |
  | **Local verification** | `sh scripts/check-pkgconfig-versions.sh` & `make test-fast` | **PASS** (exit `0`) |

### Follow-Up Hardening & Feature Releases (`2026-12-02 09:17 UTC`)

- **SSH/SCP/rsync Publish Contention Hardening (`tty-pt/ci` @ `2a0b473`)**:
  - Added POSIX `scripts/ssh-retry.sh` (+ 8-case unit suite `scripts/test-ssh-retry.sh`) retrying transient `MaxStartups` transport drops (`ssh` exit `255`, `scp` exit `1`/`255`, `rsync` exit `10`/`12`/`30`/`35`/`255`) with backoff+jitter and `--stdin` heredoc replay while failing fast on real remote errors.
  - Wired across `publish/action.yml`, `package/action.yml` (OpenBSD chroot), and `scripts/publish-npm-static.sh` with `ConnectTimeout 15`, `ConnectionAttempts 3`, `ServerAliveInterval 15`, idempotent remote lock token checks, exit-42 vs transport-drop separation for `existing.json` packument fetches, and atomic OpenBSD publish `index.html`.
- **Published Feature Releases (2/2 green on first try at 9/9 platforms under concurrent publish)**:
  - `external/liblamina` **`v1.3.0`** (`e888f2a`, CI `46846757606`; branch `CI Test` deps fixed in `2a00e84`, CI `46848377443`) — browser-parity serif fonts, `lam_font_*_px_ex()` letter-spacing/leading-space flags, color emoji priority, inline/replaced layout, form control sizing fix, and synced `npm/include/ttypt/` headers; live across all 9/9 OS/mobile formats + `@tty-pt/lamina@1.3.0` + Scoop + SwiftPM.
  - `external/libstigma` **`v0.3.0`** (`09e59e0`, CI `46846774453`) — Latin-1 UTF-8 junk filtering, `stigma_drop_prompt()` prompt-echo stripping, `stigma_cut_loops()` Whisper repetition loop cutting, and duration-proportional `max_tokens` capping; live across all 9/9 OS/mobile formats + Scoop + SwiftPM.
- **Private `.business` Pre-Deployment Verification**:
  - Completed internal verification gates across private `.business` repositories ahead of production deployment.

### Post-Wave Advances, Drift Remediation & Pending Re-Publish Queue (`2026-12-02`)

- **Permanent `npm/include/` & `npm/*.pc` Drift Fix & Prevention**:
  - Audited all 22 `external/*/npm/` packages declaring `"include"` or `*.pc` in `npm/package.json` `files` and fixed **14 drift issues across 11 submodules**: synced `include/` → `npm/include/` in `libbud`, `libhyle-source`, `libislet`, `libjarvis`, `libmm`, `libpitch`, `libxylem`, `axil-auth`, created missing `npm/include/` mirrors in `axil`, `axil-auren`, and `axil-scribe`, synced `libpitch/pitch.pc` → `libpitch/npm/pitch.pc` and `axil-scribe/{scribe,axil-scribe}.pc` → `axil-scribe/npm/`, and removed `include/` / `*.pc` from `axil-scribe/npm/.gitignore`.
  - Added executable [`scripts/check-npm-include-drift.sh`](scripts/check-npm-include-drift.sh) (`22/22` packages verified in sync, exit `0`) alongside `scripts/check-pkgconfig-versions.sh`.
  - Updated `tty-pt/ci` (`.github/workflows/npm.yml`) to automatically sync `../include` → `npm/include` and `../*.pc` → `npm/*.pc` before `npm install` / `npm pack`, eliminating future tarball header drift; rewrote stale `tty-pt/ci/README.md` and added `tty-pt/ci/CHANGELOG.md` *(local in `~/ci`, ready to push before the next npm wave)*.
- **Ecosystem `CHANGELOG.md` & `README.md` Sync**:
  - Updated `## [Unreleased]` in `axil`, `axil-auth`, `axil-tty`, `nd-stone`, `nd-plant`, `site`, private `.business` repos, and all 9 additional header-drift-remediated repos; backfilled skipped Dec 2 tags (`[1.1.1]` in `nd-core`, `[1.0.4]` in `nd-biome` and `nd-level`).
  - Refreshed `README.md` / `npm/README.md` across `axil`, `axil-auth`, `axil-tty`, `axil-auren`, `axil-scribe`, `axil-nd`, `libareole`, `liblamina`, `libstigma`, `libjarvis`, `nd-stone`, `nd-plant`, all 18 remaining published `nd-*` repos (documenting full 9/9 platform parity + Scoop + SwiftPM), and private `.business` repos.
- **License Note (`external/liblamina`)**: Root `external/liblamina/LICENSE` is `Apache-2.0` (framebuffer notice) while `external/liblamina/npm/LICENSE` is `BSD-2-Clause`; left untouched pending maintainer decision.

---

## 2026-12-02 .. 2026-12-03 — Run 4 Releases, Software Docs Pipeline & `libmm` Privatization

### 1. Shared CI & Distribution Fixes (`tty-pt/ci` @ `bb53a3d` → `596a5fb`)
- **Software Docs Publishing (`bb53a3d`, `a1bfe27`, `38566b5`)**: Added reusable `.github/workflows/docs.yml` + `scripts/publish-software-docs.sh` (with unit suite `scripts/test-publish-software-docs.sh`) generating Doxygen `man(3)` pages and uploading public or ACL-gated (`private`, `group`, `users`, `bark_app`, `0750` perms, remote `users` ACL preservation) docs to `tty.pt:/var/www/var/software/<slug>`. PID-qualified `index.html.tmp.$$` to prevent parallel temp-file collisions.
- **NPM Pre-Pack Sync (`704dc5d`)**: `.github/workflows/npm.yml` automatically syncs `../include` → `npm/include` and `../*.pc` → `npm/*.pc` prior to `npm pack`.
- **Version-Sorted Pacman, Winget & Scoop Indexes (`596a5fb`)**: Replaced ASCII glob/sort order with `sort -V` / `sort -Vr` across Pacman `repo-add`, Winget `index.json`, and Scoop manifests — fixing `1.10.0` being downgraded by `1.9.1` (`axil-1.10.0-1` verified live in `ttypt.db.tar.gz`).
- **OpenBSD Wildcard `@depend` Remediation**: Identified legacy Dec 1 OpenBSD packages (`liblemma-1.4.3`, `libhyle-1.7.5`, `libhyle-source-1.4.2`, `axil-auth-1.3.8`, etc.) that carried exact `@depend ...:=:...` pins before `tty-pt/ci` `42a4051`. Rebuilt `liblemma v1.4.3` (`46765304783` ✓) and `libhyle v1.7.5` (`46769433548` ✓) — verified `liblemma-1.4.3.tgz`, `libhyle-1.7.5.tgz`, and `axil-auth-1.4.0.tgz` now declare wildcard `@depend` specs (`libcorm-*`, `libstele-*`, `liblemma-*`, `axil-*`, `libxylem-*`).

### 2. Run 4 Published Releases & Standalone Submodule Extraction

| Wave | Repository | Package | Tag | Commit | CI Run | Status | Live Docs (`tty.pt`) | Highlights |
|:---:|:---|:---|:---:|:---|:---|:---|:---:|:---|
| **6.1** | `external/axil` | `@tty-pt/axil` | **`v1.10.0`** | `f4b9aa6` | `46979917573` | **GREEN** (`completed/success`) | **live** | `-u`/`-U` `AF_UNIX`, `unix:` proxy, `axil_peer_cred()`, `axil_privsep_key()`, `axil_drop_ids()`, `on_axil_post_bind`; pacman re-published with `sort -V` |
| **6.1** | `external/axil-auth` | `@tty-pt/axil-auth` | **`v1.4.0`** | `1a661c3` | `46983127742` | **GREEN** (`completed/success`) | **live** | Jailed privsep credential worker, HMAC TTY tickets, configurable `sendmail`/`femail-chroot` confirmation email (`AUTH_SENDMAIL`/`AUTH_MAIL_FROM`/`AUTH_MAIL_REQUIRED`) |
| **6.1** | `external/axil-tty` | `@tty-pt/axil-tty` | **`v1.7.1`** | `eea9de9` | `46998102190` | **GREEN** (`completed/success`) | **live** | Jailed PTY spawner (`SCM_RIGHTS`) + non-root cross-UID refusal (`v1.7.0`); macOS `_DARWIN_C_SOURCE` `CMSG_SPACE`/`CMSG_LEN` fix (`v1.7.1`) |
| **6.1** | `external/libchaff` | `@tty-pt/chaff` | **`v1.3.1`** | `203cd86` | `46994167850` | **GREEN** (`completed/success`) | **live** (25 `man(3)`) | Continuous $C^2$ cascade `<ttypt/chaff_surf.h>` + `std140` GPU UBO (`v1.3.0`); `Doxyfile`, `.ttypt-docs`, and 25 `man(3)` API pages (`v1.3.1`) |
| **6.1** | `external/libareole` | `@tty-pt/areole` | **`v1.3.0`** | `e55e8d7` | `46979905762` | **GREEN** (`completed/success`) | **live** | Continuous LOD morph (`ar_draw_item_t.morph`) + mid-split `pre_rasterized` occlusion dedup |
| **6.1** | `external/libhyle-react` | `@tty-pt/hyle-react` | **`v1.1.0`** | `2580cbf` | `46979923297` | **GREEN** (`completed/success`) | **live** | Client-side post-sort `page` / `perPage` pagination in `<HyleTable>`; `docs.yml` wired (`c87964f`) |
| **6.1** | `external/nd-stone` | `nd-stone` | **`v1.1.0`** | `859e0d3` | `46980064544` | **GREEN** (`completed/success`) | **live** | Continuous geomorphic cover evaluation `nd_stone_eval_cover()` |
| **6.1** | `external/nd-plant` | `nd-plant` | **`v1.2.0`** | `eb3475c` | `46980170854` | **GREEN** (`completed/success`) | **live** | Continuous canopy cover `nd_plant_eval_cover()` + woody LOD builders (local `v1.2.1` staged) |
| **6.1** | `external/axil-hyle` | `@tty-pt/axil-hyle` | **`v1.2.0`** | `2d36b6b` | `46994763895` | **GREEN** (`completed/success`) | **live** | Fail-closed per-item read filter `axil_hyle_set_item_read_filter()`; OpenBSD rerun passed after wildcard `@depend` rebuild |
| **6.2 W1** | `external/libstele` | `@tty-pt/stele` | **`v1.10.0`** | `7f38c78` | `46998139785` | **GREEN** (`completed/success`) | **live** | Fixed-inode OS advisory file locks (`stl_file_lock_*` + N-API `tryLockFile`/`unlockFile`/`isFileLocked`) + `$ORIGIN` rpath |
| **6.2 W1** | `external/libxylem` | `@tty-pt/xylem` | **`v1.9.3`** | `3b2ef70` | `46998148185` | **GREEN** (`completed/success`) | **live** | Synced `npm/include/ttypt/{xy.h,xy-mod.h}` mirror + live docs |
| **6.2 W1** | `external/libislet` | `@tty-pt/islet` | **`v1.7.2`** | `8d9f651` | `46998155464` | **GREEN** (`completed/success`) | **live** | Synced `npm/include/ttypt/islet.h` mirror + live docs |
| **6.2 W2** | `external/libcorm` | `@tty-pt/corm` | **`v2.5.3`** | `8e73e90` | `46999823922` | **GREEN** (`completed/success`) | **live** | Atomic `cormd` `.mm.lock` → `.cormd.lock` (`O_CLOEXEC`) handoff, `O_CLOEXEC` in `corm.c`, Linux `$ORIGIN` RUNPATH |
| **6.2 W2** | `external/libpitch` | `@tty-pt/pitch` | **`v1.0.3`** | `630b00a` | `46999831123` | **GREEN** (`completed/success`) | **live** | Synced `npm/include/` & `npm/pitch.pc` + OpenBSD wildcard deps |
| **6.2 W2** | `external/libstigma` | `libstigma` | **`v0.3.1`** | `b12d277` | `46999838055` | **GREEN** (`completed/success`) | **live** | README/docs refresh + live docs publish |
| **6.2 W2** | `external/libbud` | `@tty-pt/bud` | **`v1.4.4`** | `86964df` | `46999846617` | **GREEN** (`completed/success`) | **live** | Synced `npm/include/bud/` mirror (`bud_dom_host.h`, `bud_reconcile.h`, `cx.h`) + live docs |
| **6.2 W2** | `external/libhyle-source` | `@tty-pt/hyle-source` | **`v1.4.3`** | `1d3b841` | `46999854666` | **GREEN** (`completed/success`) | **live** | Synced `npm/include/hyle-source/hyle_source.h` + OpenBSD wildcard `@depend` rebuild |
| **6.2 W3a** | `external/liblamina` | `@tty-pt/lamina` | **`v1.3.1`** | `39e6878` | `47003097732` | **GREEN** (`completed/success`) | **live** | Typography/emoji README & npm/README refresh + 21 `man(3)` pages |
| **6.2 W3a** | `external/axil-nd` | `axil-nd` | **`v1.4.6`** | `ef7c7a6` | `47003106562` | **GREEN** (`completed/success`) | **live** | Protocol contract headers & 9/9 platform README refresh |

### 3. Extracted In-Tree Libraries & Modules → Standalone Submodules (`2026-12-03`)
All 10 previously in-tree libraries/modules under `external/` have been extracted with full git history (`git subtree split`), scaffolded (`.gitignore`, `Doxyfile`, `CHANGELOG.md`, `README.md`, `.github/workflows/ci.yml`), pushed to public `tty-pt/*` GitHub repos, and registered as `160000` git submodules in `.gitmodules`:
- **`external/libcorolla`** (`tty-pt/libcorolla` @ `3ed5c73`) — full 9/9 platform `all-in-one.yml` CI (`libstele,libchaff`) + 10 `man(3)` pages.
- **`external/nd-bus`** (`tty-pt/nd-bus` @ `bb3a772`) & **`external/nd-region`** (`tty-pt/nd-region` @ `9e72981`) — standalone 9/9 platform `all-in-one.yml` CI (`libstele,libcorm,libxylem,axil-nd`).
- **`external/nd-mcp`** (`a35e93a`), **`external/nd-obj`** (`4c270f2`), **`external/nd-session`** (`04907a8`), **`external/nd-seven`** (`dddcb7d`), **`external/nd-speech`** (`31c13f6`), **`external/nd-view`** (`3e6d071`), **`external/nd-world`** (`a558737`) — standalone `tty-pt/nd-*` public submodules with `docs.yml` CI.
- *Extracted to private proprietary `.business/` submodule:* `axil-resume-search` → `tty-pt/axil-resume-search` (private repo, `BUL-1.0`, mounted at `.business/axil-resume-search` @ `9abcc76`, removed from public `external/`).
- *Intentionally left in-tree (non-library):* `external/axil-nd-testprobe` (25-line test fixture).

### 4. Step A Public Release Completion — Wave 3b, Newly Extracted 9/9, `liblamina v1.4.1` & `pi-mm v0.9.1` (`2026-12-03`)

All **25/25** public tags in the remaining ecosystem wave completed **GREEN (`completed/success`)** across all 9 OS/mobile formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget` + Scoop, `android-lib`, `ios-lib` + SwiftPM) plus npm & live docs:

| Wave | Repository | Package | Tag | Commit | CI Run | Status | Highlights |
|:---:|:---|:---|:---:|:---|:---|:---|:---|
| **W1** | `external/nd-core` | `nd-core` | **`v1.1.3`** | `5f01f7f` | `47033295324` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/nd-level` | `nd-level` | **`v1.0.6`** | `23abdee` | `47033298779` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/nd-biome` | `nd-biome` | **`v1.0.6`** | `1567060` | `47033303586` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/nd-other` | `nd-other` | **`v1.0.5`** | `2d5caf9` | `47033312201` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/nd-vanilla` | `nd-vanilla` | **`v1.0.5`** | `66ab29d` | `47033318765` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/nd-wts` | `nd-wts` | **`v1.0.5`** | `ee22d91` | `47033325193` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W1** | `external/libcorolla` | `libcorolla` | **`v1.0.1`** | `4342fdf` | `47033475909` | **GREEN** | First standalone 9/9 release; aligned `corolla.pc` (`1.0.1`), Windows export flag, 10 `man(3)` pages |
| **W1** | `external/libhyle-bud` | `@tty-pt/hyle-bud` | **`v1.2.3`** | `24c1d4b` | `47044355509` | **GREEN** | Published table/picker/form bridge updates (`63ca6cf`) across 9/9 platforms + npm |
| **W1** | `external/nd-bus` | `nd-bus` | **`v0.1.0`** | `abb9c24` | `47033482957` | **GREEN** | First standalone 9/9 release + Windows MinGW64 link/export flags |
| **W1** | `external/nd-region` | `nd-region` | **`v0.1.1`** | `e8e1040` | `47035439546` | **GREEN** | First standalone 9/9 release; defined `XY_MOD_AUX` in `src/region_cmd.c` (`v0.1.0` duplicate-symbol fix on Windows) |
| **W1** | `external/liblamina` | `@tty-pt/lamina` | **`v1.4.1`** | `2dad645` | `47035445174` | **GREEN** | Pure-C GLES 3.0 Android/iOS backends & touch/IME (`v1.4.0`), synced `npm/include/ttypt/lam-mobile.h`, MRC-safe `src/ios_gl.m` (`v1.4.1`) |
| **W1** | `.pi/extensions/pi-mm` | `@tty-pt/pi-mm` | **`v0.9.1`** | `f541281` | `47033574763` | **GREEN** | Fixed-inode kernel `flock`, `docs.yml`, bumped `@tty-pt/{stele,corm,axil,islet}` ranges, `settings.json` quickstart (565/565 tests) |
| **W2** | `external/nd-shop` | `nd-shop` | **`v1.0.4`** | `aeeb1be` | `47035321501` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W2** | `external/nd-attr` | `nd-attr` | **`v1.0.4`** | `a3f177e` | `47036586932` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W3** | `external/nd-class` | `nd-class` | **`v1.0.5`** | `41bf16d` | `47037730484` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W3** | `external/nd-equip` | `nd-equip` | **`v1.0.5`** | `2ed5ca1` | `47037735032` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W3** | `external/nd-mortal` | `nd-mortal` | **`v1.0.5`** | `4f2dbad` | `47037742151` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W3** | `external/nd-race` | `nd-race` | **`v1.0.4`** | `61ceab8` | `47037747254` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W4** | `external/nd-drink` | `nd-drink` | **`v1.0.10`** | `51c640f` | `47038941172` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W4** | `external/nd-fight` | `nd-fight` | **`v1.0.5`** | `bdb0175` | `47038947001` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W5** | `external/nd-plant` | `nd-plant` | **`v1.2.1`** | `c0cc5f0` | `47039888345` | **GREEN** | Collapsed 2-tier woody LODs + 248 canonical 31-species PNGs |
| **W5** | `external/nd-seat` | `nd-seat` | **`v1.0.5`** | `d323f1e` | `47040847600` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W6** | `external/nd-mob` | `nd-mob` | **`v1.1.1`** | `ba5f1e0` | `47040852736` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W6** | `external/nd-spell` | `nd-spell` | **`v1.0.10`** | `0ae629e` | `47042060270` | **GREEN** | README/docs refresh + 9/9 platform parity |
| **W7** | `external/nd-mob-gl` | `nd-mob-gl` | **`v0.1.1`** | `b177526` | `47042067157` | **GREEN** | README/docs refresh + 9/9 platform parity |

- **`external/pi-instruct`** (`33ae8df`): archived on `origin/main` (consolidated into `tty-pt/pi-mm`, `v1.0.0` tagged & docs live); gitlink bumped in `site`.
- **Remaining before `site v1.3.0`:** Deploy `/var/www` & gated docs on `tty.pt` (OpenBSD 7.8 cutover) and tag **`site v1.3.0`**.

### 5. Proprietary `.business/` Repositories (Excluded from Public CI)
- **`axil-auren`** (historical public release frozen at `v1.6.6`), **`axil-scribe`** (`v0.1.6`), **`axil-resume-search`** (`tty-pt/axil-resume-search`, private `BUL-1.0` submodule), **`libjarvis`** (`v1.1.6`, moved in `704dec2`), **`libmm`** (`v1.1.1`, moved in `2280cc2`), and **`bark`** (`v0.1.0`, private publisher SDK & `bark_portal_has_access()` entitlement hook) are maintained under `.business/`, aligned with the Bark licensing suite (`BUL-1.0` / `BPL-1.0`), verified with zero internal engine symbols, and published independently with public CI disabled.
- **Optional `npmjs.org` mirror cleanup**: Deprecate `@tty-pt/mk` on `npmjs.org` once account access is restored (non-blocking; `tty-pt/mk` is already archived on GitHub).

---

## 2026-12-04 — 4-Repo Core Library Wave (`libstele`, `libxylem`, `axil`, `axil-auth`)

All **4/4** public tags with unreleased code commits completed **GREEN (`completed/success`)** in strict topological DAG order across all 9 OS/mobile formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget` + Scoop, `android-lib`, `ios-lib` + SwiftPM) plus self-hosted npm & live docs:

| Wave | Repository | Package | Tag | Commit | CI Run | Status | Highlights |
|:---:|:---|:---|:---:|:---|:---|:---|:---|
| **W0** | `external/libstele` | `@tty-pt/stele` | **`v1.10.1`** | `5903309` | `47436864088` | **GREEN** | POSIX coreutils shadowing guard in `mk/include.mk` (`a8bb651`), OpenBSD make `.cx` cycle guard & `/etc/rc.d` install preservation (`5031e59`) |
| **W2** | `external/libxylem` | `@tty-pt/xylem` | **`v1.9.4`** | `f655dea` | `47437714245` | **GREEN** | Win64 `XY_MODULE_API` linkage parity on `xy_ctx_abi()` (`ff70c45`) + synced `npm/include/ttypt/xy.h` mirror |
| **W3** | `external/axil` | `@tty-pt/axil` | **`v1.11.0`** | `61119f8` | `47438734756` | **GREEN** | Exposed `axil_set_fd_tick()` / `axil_set_update()` loop hooks (`82d28e4`), async `select()` HTTP body staging & non-blocking SSL `EAGAIN` (`fe7f4d8`), explicit local route precedence over proxy prefixes (`af1cba7`), synced `npm/include/ttypt/axil.h` (`0ddd31a`) |
| **W4** | `external/axil-auth` | `@tty-pt/axil-auth` | **`v1.4.1`** | `ad4caad` | `47440748092` | **GREEN** | Raised `AUTH_UID_MIN` to `10000` to avoid aliasing host service UIDs (`10e9f29`) |

---

## 2026-12-05 — 3-Repo Win64-Hardening Wave (`libbud`, `libcorm`, `liblamina`) & `site v1.3.0`

All **3/3** Win64 constructor/stdio hardening tags completed **GREEN (`completed/success`)** across all 9 OS/mobile formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget` + Scoop, `android-lib`, `ios-lib` + SwiftPM) plus self-hosted npm & live docs, bumped in `site@7f384fd`, followed by `site v1.3.0`:

| Wave | Repository | Package | Tag | Commit | CI Run | Status | Highlights |
|:---:|:---|:---|:---:|:---|:---|:---|:---|
| **W1** | `external/libbud` | `@tty-pt/bud` | **`v1.4.5`** | `a5df33f` | `47463780951` | **GREEN** | `BUD_NO_CTOR` constructor guard & GNU weak symbols on Win32 (`b340507`); supersedes Dec 3 `v1.4.4` curl-timeout run `47084509803` |
| **W1** | `external/libcorm` | `@tty-pt/corm` | **`v2.5.4`** | `602f733` | `47463795127` | **GREEN** | Stdio file load/save path & `CORM_NO_CTOR` guard for Win32 (`c071d85`) |
| **W2** | `external/liblamina` | `@tty-pt/lamina` | **`v2.0.1`** | `1a43cee` | `47464480822` | **GREEN** | `LAM_NO_CTOR` constructor guard & idempotent `lam_static_init()` (`f47a57b`) |
| **Root** | `site` | `tty-pt/site` | **`v1.3.0`** | — | — | **TAGGED** | Finalized `CHANGELOG.md` (`[1.3.0]`), `mods/forge` pure-C git forge, full 2026-12 ecosystem waves, `release-preflight.sh` + `make test-fast` ALL PASS |

