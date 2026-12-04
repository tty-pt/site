# Ecosystem Release Execution Strategy

> **Location**: `docs/RELEASE_EXECUTION_STRATEGY.md`  
> **Status**: Active Operational Playbook  
> **Author**: Core Systems Architecture & Release Engineering  

This document formalizes the reproducible, battle-tested release methodology used across the **tty-pt** ecosystem (20+ repositories covering pure-C runtime harnesses, storage engines, search axes, isomorphic WASM UI binders, HTTP multiplexers, and game engines).

---

## 1. Core Principles

1. **Topological Ordering (Strict DAG)**:
   Downstream repositories consume upstream dependencies via system packages (`apk`, `deb`, `rpm`, `pacman`, `brew`, `winget`). Upstream packages **must be fully built, released, and published to repository indexes** before downstream CI pipelines are triggered.

2. **Batching Heuristic (At Least 3 to 4 at a Time When Safe)**:
   Do not serialize releases one-by-one. When upstream layer prerequisites are fully published and dependencies are satisfied, release in parallel batches of **at least 3 or 4 repositories at a time**.
   - **Throughput & Efficiency**: Batching 3–4 repositories maintains strong release momentum across the 20+ ecosystem without stalling.
   - **Runner Safety & Resource Limits**: 3–4 concurrent workflows remain within GitHub Actions concurrent runner limits for specialized runners (macOS `arm64`, macOS `x86_64`, and Windows MinGW64), preventing queue starvation.
   - **Topological Integrity**: Only batch repositories whose mutual dependencies are already published or completely independent.

3. **Mandatory Documentation & Changelog Currency**:
   No repository may be tagged or released with stale documentation or out-of-date changelogs.
   - **`CHANGELOG.md`**: Must adhere to [Keep a Changelog](https://keepachangelog.com/) and SemVer standards. It must contain the release version header (e.g. `## [1.6.0]`), the release date, architectural breakthroughs, API shifts, and detailed bullet points for all breaking or added functionality.
   - **`README.md` & Manpages**: Must document newly introduced flags, configuration options, and public C headers.
   - **Header Contracts (`include/ttypt/*.h`)**: Must include complete Doxygen/C-style contract comments for every newly exported function, enum, and struct.

3. **Zero Tolerance for Unchecked Releases**:
   Every release must be verified to have completed all packaging and publishing steps before releasing its direct dependents.

4. **Semantic Versioning & Bumping Rule**:
   **Bump minor only if public API changes. Otherwise bump patch.**
   - Minor increments are strictly required when public headers (`include/ttypt/*.h`), ABI structures, exported symbol tables, or public CLI options are added or modified.
   - Patch increments are reserved for internal refactorings, performance optimizations, bug fixes, documentation updates, and implementation improvements that leave public API signatures and header contracts unchanged.

---

## 2. Topological Dependency Layers

```
Layer 0: System Fundamentals, Portable Build System & Substrate
         └── libstele (OS/IPC/proc shims, stl_wq/stl_job, stl_json/iso_json, WASM substrate, mk/)

Layer 1: Storage Engine, UI, Noise, Pitch & Speech Kernels
         ├── libcorm   (memory-mapped columnar storage, arenas, HTOK)
         ├── libbud    (isomorphic UI binder, VDOM diff, .cx transpiler, cx-lsp)
         ├── libchaff  (2D/3D/4D recursive noise, 4-wide SIMD)
         ├── libpitch  (musical chord parser & key transposition)
         └── libstigma (pure-C Whisper/Parakeet-TDT ASR & Silero Neural VAD)

Layer 2a: Harnesses, Graphics & Corm Search Axes
         ├── libxylem  (dynamic/static/in-memory module loader, in-WASM hook dispatcher)
         ├── libjoint  (time axis: interval trees, temporal validities)
         ├── libislet  (space axis: 4D Morton curves, quadtree spatial map)
         ├── libsepal  (semantics axis: vector store, cosine ANN search)
         ├── liblemma  (lexical axis: lossless tokenizer, 3-gram index)
         └── liblamina (2D/3D OpenGL/GLFW/WebGL2/framebuffer renderer & CSS UI)

Layer 2b: Spatial LOD & Federated Memory (depend on Layer 2a)
         ├── libareole (16-level quadtree LOD, SAT frustum, 2D Hi-Z occluder; deps: libislet)
         └── libmm     (two-tier federated memory & codebase AST/call-graph; test deps: libjoint,liblemma,libsepal,libislet)

Layer 3: Multiplexing Server & Data Kernel
         ├── axil      (HTTP/WS server, framed streaming, proxy/deny, embedded server)
         └── libhyle   (canonical schemas, query engine, token array storage)

Layer 4a: Data Persistence
         └── libhyle-source (storage drivers: DSV, JSON, store_tok binary, LRU cache)

Layer 4b: UI Bridge & React Bindings (depend on Layer 4a)
         ├── libhyle-bud    (schema-to-DOM declarative bridge; deps: libhyle-source)
         └── libhyle-react  (React 19 / Next.js hooks & components)

Layer 5: Axil Companion Services
         ├── axil-auth (PAM/shadow/PBKDF2 auth, session tokens, gating)
         └── axil-tty  (pure WebSocket-to-PTY terminal capability bridge over axil)

Layer 6a: Integrated Application Harnesses & Daemons
         ├── axil-hyle   (HTTP API layer for Hyle datasets)
         └── axil-nd     (NeverDark MUCK engine core, MCP/BCP protocol multiplexer)

Layer 6b: Voice Daemon (depends on Layer 1 libstigma; consumes frozen public axil-auren v1.6.6)
         └── libjarvis   (low-latency voice daemon jarvisd & desktop extensions)

Layer 7: Domain Modules (`nd-*` 7 sub-waves) & Tool Extensions
         ├── 7a: nd-core, nd-level, nd-biome, nd-other, nd-stone, nd-vanilla, nd-wts, pi-mm, pi-instruct
         ├── 7b: nd-attr (nd-level), nd-shop (nd-core)
         ├── 7c: nd-class, nd-equip, nd-mortal, nd-race (nd-attr)
         ├── 7d: nd-drink (nd-mortal,nd-core), nd-fight (nd-attr,nd-level,nd-mortal,nd-core)
         ├── 7e: nd-plant (nd-drink,nd-core), nd-seat (nd-fight)
         ├── 7f: nd-mob (nd-fight,nd-plant,nd-race), nd-spell (nd-attr,nd-fight,nd-mortal,nd-seat,nd-equip)
         └── 7g: nd-mob-gl (nd-mob, liblamina)

Layer 8: Main Platform Deployment
         └── site        (top-level isomorphic platform aggregator)
```

*(Note: `external/mk` was retired and consolidated into `libstele/mk/` as of `libstele v1.8.0`; `pi-quest` is deactivated in favor of built-in `todo` + `pi-mm`.)*

---

## 3. Pre-Flight Quality Gates

Before creating a Git tag and triggering the remote CI workflow, every repository must satisfy these checks:

### 3.1 Header & Portability Hygiene
- **Windows / MinGW (`winget`) Compatibility**:
  - **No unconditional `<dlfcn.h>`**: Windows lacks `<dlfcn.h>`. Dynamic symbols must be loaded through `<ttypt/stele.h>` (`stl_dlopen`, `stl_dlsym`, `stl_dlclose`) or guarded behind `#ifndef _WIN32`.
  - **GNU Extensions**: Define `#ifndef _GNU_SOURCE \n #define _GNU_SOURCE \n #endif` when using `dlsym(RTLD_DEFAULT, ...)`.
- **OpenBSD & Mobile (Android / iOS) Portability**:
  - Ensure iconv, math (`-lm`), `LDLIBS_DL`, `LDLIBS_PTHREAD`, and socket libraries are conditionally linked via `ttypt/include.mk`.
  - Mobile-enabled core libraries must pass `android-lib` (NDK static `.a` + relocatable `.pc`) and `ios-lib` (universal XCFramework) targets without desktop-only POSIX assumptions.
- **WASM Safety**:
  - Isomorphic / guest components must not link native host POSIX symbols (`fork`, `exec`, `dlopen`, direct filesystem APIs) and must pass `wasm-audit.sh`.

### 3.2 Version & Manifest Parity
Verify that the intended tag version matches:
1. `include/ttypt/*.h` / `src/*.c` version macros (if any).
2. `pkg-config` `.pc` file `Version:` field and `package.json` `version` (`sh scripts/check-pkgconfig-versions.sh`).
3. `CHANGELOG.md` entry header (e.g., `## [1.9.0]`).
4. `README.md` / `npm/README.md` installation commands (`https://tty.pt/npm/`, `https://tty.pt/android/`, `https://tty.pt/ios/`) and dynamic version badges.

### 3.3 Local Build & Test Verification
Run the local test suite prior to release:
```bash
make clean
make test
```
The exit code must be `0` with zero test assertion failures and zero compilation warnings.

---

## 4. Release Execution Protocol (Step-by-Step)

### Step 1: Ensure Working Tree Cleanliness
```bash
git -C external/<repo> status -s
# Must output empty (0 uncommitted changes)
git -C external/<repo> log -1 --oneline
```

### Step 2: Create Annotated Semantic Version Tag
```bash
git -C external/<repo> tag -a vX.Y.Z -m "Release vX.Y.Z: <Summary of Key Features>"
```

### Step 3: Push Tag to Origin
```bash
git -C external/<repo> push origin vX.Y.Z
```

### Step 4: Monitor Pipeline Progress via GitHub CLI
```bash
# Check the newly queued workflow run
gh run list --repo tty-pt/<repo> -L 1

# Inspect real-time status of individual packaging jobs
gh run view <run-id> --repo tty-pt/<repo>
```

### Step 5: Verify All Packaging & Publishing Targets
Every release job runs through `tty-pt/ci/.github/workflows/all-in-one.yml`:
- `✓ build / test`
- `✓ build / package` across configured matrix targets:
  - `deb` (Ubuntu / Debian)
  - `apk` (Alpine Linux + `linux-x64-musl` N-API prebuild)
  - `rpm` (Rocky Linux + `linux-x64` N-API prebuild)
  - `pacman` (Arch Linux)
  - `node-arm64` (`linux-arm64` N-API prebuild)
  - `brew x86_64` & `brew arm64` (macOS Intel + cross-compiled Apple Silicon + `darwin-{x64,arm64}` N-API prebuilds)
  - `openbsd` (OpenBSD 7.x)
  - `winget` (Windows MinGW64 + `win32-x64` N-API prebuild + auto-generated Scoop bucket at `https://tty.pt/winget/scoop/`)
  - `android-lib` (Android static sysroot `arm64-v8a`, `armeabi-v7a`, `x86_64` → `https://tty.pt/android/`)
  - `ios-lib` (iOS static sysroot `arm64`, `sim-arm64`, `sim-x86_64` + universal `.xcframework` + auto-generated SwiftPM `Package.swift` → `https://tty.pt/ios/xcframework/`)
- `✓ build / release` (GitHub Releases asset upload including verified `.tgz` npm tarball)
- `✓ build / publish` (OS repository indexes, mobile static repos, SwiftPM/Scoop manifests, and self-hosted `https://tty.pt/npm/` registry updated; `registry.npmjs.org` non-blocking mirror)

### Step 6: Handling Transient Runner Flakes & Locking Hazards
- **Homebrew Remote Lock Contention**:
  - `publish (brew)` runs on `ubuntu-latest`, pushes formulas to `github.com/tty-pt/tap`, and attaches bottles to GitHub Releases. It does not publish to `/var/www/htdocs`.
- **OpenBSD SSH Network Flakes**: OpenBSD builds use an external runner host. If `publish (openbsd)` fails due to an SSH drop while all packages succeeded, rerun only the failed job:
  ```bash
  gh run rerun <run-id> --failed --repo tty-pt/<repo>
  ```
- **Rocky Linux (`rpm`) Duration**: The Rocky builder installs full dependency toolchains and may take 2–5 minutes. Allow it to finish naturally without cancellation.

---

## 5. Ecosystem Status & Wave Tracking Matrix (`2026-12-02` — 41 Active Public C Repos + 4 Moved-Private Historical at 9/9 Platforms)

*(Before tagging the next public wave, push `tty-pt/ci` `main` (`bb53a3d`, `704dc5d`: docs publishing workflow + automatic `npm/include/` & `npm/*.pc` pre-pack sync).)*

| Layer | Repository | Latest Published | Next Target | Status | Notes |
|:---:|:---|:---:|:---:|:---:|:---|
| **0** | `libstele` | `v1.9.2` | **`v1.10.0`** | **PENDING WAVE** | Fixed-inode OS advisory file lock C API (`stl_file_lock_*`) + N-API bindings (`tryLockFile`/`unlockFile`/`isFileLocked`) + `$ORIGIN` rpath (`3179651`) — **release before `libcorm`/`pi-mm`** |
| **1** | `libcorm` | `v2.5.2` | **`v2.5.3`** | **PENDING WAVE** | Atomic `cormd` `.mm.lock` → `.cormd.lock` (`O_CLOEXEC`) startup handoff, `O_CLOEXEC` in `corm.c`, Linux `$ORIGIN` RUNPATH (`3f27a18`) *(release after `libstele v1.10.0`)* |
| **1** | `libbud` | `v1.4.3` | *(optional patch)* | **PUBLISHED (9/9)** | `.cx` transpiler, `cx-lsp`, `bud_arena`, mobile libs, N-API `diffVdom`; `npm/include/` synced ahead of tag |
| **1** | `libchaff` | `v1.2.0` | **`v1.3.0`** | **PENDING WAVE** | Continuous $C^2$ cascade `<ttypt/chaff_surf.h>` + `std140` GPU UBO + fast inline floor/wrap (`b0f4f26`) |
| **1** | `libpitch` | `v1.0.2` | *(optional patch)* | **PUBLISHED (9/9)** | `android-lib`/`ios-lib`, `ttypt/include.mk`; `npm/include/` + `npm/pitch.pc` synced ahead of tag |
| **1** | `libstigma` | `v0.3.0` | *(done)* | **PUBLISHED (9/9)** | Pure-C Whisper/Parakeet-TDT ASR & Silero Neural VAD, streaming post-processing (`stigma_drop_prompt`, `stigma_cut_loops`, `max_tokens`), 9/9 platforms |
| **2a** | `libxylem` | `v1.9.2` | *(optional patch)* | **PUBLISHED (9/9)** | `XY_STATIC_MOD`, `xy_load_mem()`, `_WIN32` PE/COFF fix, wildcard OpenBSD `@depend`; `npm/include/` synced ahead of tag |
| **2a** | `libislet` | `v1.7.1` | *(optional patch)* | **PUBLISHED (9/9)** | `islet_quad` backward-shift deletion & probe stats, wildcard OpenBSD `@depend`; `npm/include/` synced ahead of tag |
| **2a** | `libjoint` | `v1.8.2` | *(done)* | **PUBLISHED (9/9)** | `android-lib`/`ios-lib` packaging, `ttypt/include.mk` |
| **2a** | `liblemma` | `v1.4.3` | *(done)* | **PUBLISHED (9/9)** | `android-lib`/`ios-lib` packaging, `ttypt/include.mk` |
| **2a** | `libsepal` | `v1.5.3` | *(done)* | **PUBLISHED (9/9)** | `android-lib`/`ios-lib` packaging, `ttypt/include.mk` |
| **2a** | `liblamina` | `v1.3.0` | *(done)* | **PUBLISHED (9/9)** | Browser-parity serif fonts, `lam_font_*_px_ex()`, color emoji priority, inline/replaced layout, form control sizing, 9/9 platforms + `@tty-pt/lamina@1.3.0` |
| **2b** | `libareole` | `v1.2.1` | **`v1.3.0`** | **PENDING WAVE** | Continuous LOD morph (`ar_draw_item_t.morph`) + mid-split `pre_rasterized` dedup (`4d761d2`, `3f95f00`) |
| **2b** | `libmm` | `v1.1.1` | *(private)* | **MOVED PRIVATE** | Historical public release frozen at `v1.1.1`; moved to proprietary `.business/libmm` (`2280cc2`) with kernel `flock` `.mm.lock`, `cormd.sock`/realpath forwarding & `.ref_seq` parity (`9172785`); public CI removed |
| **3** | `axil` | `v1.9.1` | **`v1.10.0`** | **PENDING WAVE** | `-u`/`-U` `AF_UNIX`, `unix:` proxy, `axil_peer_cred()`, `axil_privsep_key()`, `axil_drop_ids()`, `on_axil_post_bind` (`5566090`, `6995e34`) + `npm/include/` |
| **3** | `libhyle` | `v1.7.5` | *(done)* | **PUBLISHED (9/9)** | `<ttypt/iso_json.h>` migration, `android-lib`/`ios-lib`, `ttypt/include.mk` |
| **4a** | `libhyle-source` | `v1.4.2` | *(optional patch)* | **PUBLISHED (9/9)** | Mobile UTF-8 slugify fallback, 9/9 platforms; `npm/include/` synced ahead of tag |
| **4b** | `libhyle-bud` | `v1.2.2` | *(done)* | **PUBLISHED (9/9)** | Legacy JS bridge removal, `android-lib`/`ios-lib`, `ttypt/include.mk`, `@tty-pt/hyle-bud@1.2.2` |
| **4b** | `libhyle-react` | `v1.0.0` | **`v1.1.0`** | **PENDING WAVE** | Client-side post-sort `page` / `perPage` pagination in `<HyleTable>` (`d177652`..`51c6c45`, npm only) |
| **5** | `axil-auth` | `v1.3.8` | **`v1.4.0`** | **PENDING WAVE** | Jailed privsep credential worker + HMAC TTY tickets (`c03310c`), configurable sendmail/femail-chroot confirmation delivery (`cb20b1d`), `npm/include/` sync *(release after `axil v1.10.0`)* |
| **5** | `axil-tty` | `v1.6.7` | **`v1.7.0`** | **PENDING WAVE** | Jailed PTY spawner (`SCM_RIGHTS`) + non-root cross-UID refusal (`ac0f0f2`, `5664ce8`) *(release after `axil v1.10.0`)* |
| **6a** | `axil-hyle` | `v1.1.5` | *(done)* | **PUBLISHED (9/9)** | `stl_json` migration, `android-lib`/`ios-lib`, `ttypt/include.mk`, `@tty-pt/axil-hyle@1.1.5` |
| **6a** | `axil-auren` | `v1.6.6` | *(private)* | **MOVED PRIVATE (free-to-use)** | Historical public release frozen at `v1.6.6`; moved to proprietary free-to-use private distribution (public CI disabled) |
| **6a** | `axil-scribe` | `v0.1.6` | *(private)* | **MOVED PRIVATE** | Historical public release frozen at `v0.1.6`; moved to proprietary private distribution (public CI disabled) |
| **6a** | `axil-nd` | `v1.4.5` | *(done)* | **PUBLISHED (9/9)** | Ships 6 pure ISO-C XY protocol headers (`nd/{xy,world,regions}*.h`), `_WIN32` shims, wildcard OpenBSD `@depend`, 9/9 platforms |
| **6b** | `libjarvis` | `v1.1.6` | *(private)* | **MOVED PRIVATE** | Historical public release frozen at `v1.1.6`; moved to proprietary `.business/libjarvis` (`704dec2`, public CI disabled) |
| **7a** | `pi-mm` | `v0.9.0` | **`v0.9.1`** | **PENDING WAVE** | Fixed-inode kernel `flock` lock protocol (`@tty-pt/stele` N-API pinned against GC → Deno → `flock` fallback), simplified `isDaemonLockHeld()`, docs workflow & proprietary `libmm` note (`55fdc87`, `7d9811c`) *(release after `libstele v1.10.0` & `libcorm v2.5.3`)* |
| **7a** | `pi-instruct` | *(untagged)* | **`v1.0.0`** | **PENDING TAG** | Push initial `v1.0.0` git tag matching `CHANGELOG.md` (`80e1031`, templates repo) |
| **7a** | `nd-core`, `nd-level`, `nd-biome`, `nd-other`, `nd-vanilla`, `nd-wts` | `v1.1.2`, `v1.0.5`×2, `v1.0.4`×3 | *(done)* | **PUBLISHED (9/9)** | 6/6 Wave 7a modules green across all 9 formats + Scoop + SwiftPM |
| **7b** | `nd-attr`, `nd-shop` | `v1.0.3`×2 | *(done)* | **PUBLISHED (9/9)** | 2/2 green across all 9 formats + Scoop + SwiftPM |
| **7b** | `nd-stone` | `v1.0.4` | **`v1.1.0`** | **PENDING WAVE** | Continuous mineral cover evaluation `nd_stone_eval_cover()` (`fdf71bd`, `d29ae03`) |
| **7c** | `nd-class`, `nd-equip`, `nd-mortal`, `nd-race` | `v1.0.4`×3, `v1.0.3` | *(done)* | **PUBLISHED (9/9)** | 4/4 Wave 7c modules green across all 9 formats + Scoop + SwiftPM |
| **7d** | `nd-drink`, `nd-fight` | `v1.0.9`, `v1.0.4` | *(done)* | **PUBLISHED (9/9)** | 2/2 Wave 7d modules green across all 9 formats + Scoop + SwiftPM |
| **7e** | `nd-plant` | `v1.1.0` | **`v1.2.0`** | **PENDING WAVE** | `nd_plant_eval_cover()` (`a29077b`) + 6-tier woody LOD builders, crown AO parity, pheno-fitted proxies (`2d78286`) |
| **7e** | `nd-seat` | `v1.0.4` | *(done)* | **PUBLISHED (9/9)** | Green across all 9 formats + Scoop + SwiftPM |
| **7f** | `nd-mob`, `nd-spell` | `v1.1.0`, `v1.0.9` | *(done)* | **PUBLISHED (9/9)** | 2/2 Wave 7f modules green across all 9 formats + Scoop + SwiftPM |
| **7g** | `nd-mob-gl` | `v0.1.0` | *(done)* | **PUBLISHED (9/9)** | First public release green across all 9 formats + Scoop + SwiftPM |
| **8** | `site` | `v1.2.1` | **`v1.3.0`** | **PENDING WAVE** | NeverDark Phase 1–4 flora engine (`544847e`) + `libmm` move to `.business/libmm` committed; tag `v1.3.0` once the pending public wave completes and `make test-fast` is green |

---

## 6. How to Resume the Release Wave

To execute the pending public wave:
1. Inspect the matrix in Section 5 and [`RELEASES.md`](../RELEASES.md) (single source of truth).
2. Push `tty-pt/ci` `main` (`bb53a3d`, `704dc5d`) first so downstream npm pack steps auto-sync `include/` and `*.pc`.
3. Release Layer 0 + independent upstream batch (`libstele v1.10.0`, `libchaff v1.3.0`, `libareole v1.3.0`, `axil v1.10.0`, `libhyle-react v1.1.0`) and wait for all OS, mobile (`android-lib`/`ios-lib`), and `https://tty.pt/npm/` publish jobs to turn green.
4. Once `libstele v1.10.0` is published, release `libcorm v2.5.3` (and in parallel after `axil v1.10.0`: `axil-auth v1.4.0`, `axil-tty v1.7.0`, `nd-stone v1.1.0`, `nd-plant v1.2.0`, plus tag-only `pi-instruct v1.0.0`).
5. Once `libcorm v2.5.3` is published, release `pi-mm v0.9.1` (bumping `@tty-pt/{stele,corm}` dependency floors; `.business/libmm` ships privately), plus optionally any of the 5 npm-drift patch repos (`libbud`, `libhyle-source`, `libislet`, `libpitch`, `libxylem`).
6. Bump `.pc` + `package.json` versions (`sh scripts/check-pkgconfig-versions.sh` & `sh scripts/check-npm-include-drift.sh`), replace `## [Unreleased] (target: vX.Y.Z)` with `## [X.Y.Z] - YYYY-MM-DD`, execute Steps 1–6 from Section 4, and finally tag `site v1.3.0` + update [`RELEASES.md`](../RELEASES.md) and Section 5 of this document.
