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

## 5. Ecosystem Status & Wave Tracking Matrix (`2026-12-04` — 48 Active Public Repos + 5 Moved-Private)

> **Audit Summary (`2026-12-04`):** `sh scripts/check-pkgconfig-versions.sh` **PASS**. `sh scripts/check-npm-include-drift.sh` detected **1 drift** (`external/libxylem/npm/include/ttypt/xy.h` behind `include/ttypt/xy.h` after `ff70c45`). Exactly **4 public `external/*` repos** have unreleased code commits and are due for a targeted 3-batch release wave (`libstele`, `libxylem`, `axil`, `axil-auth`), followed by `site`. Nine other repos (`axil-tty`, `libareole`, `libchaff`, `libcorolla`, `libhyle`, `libhyle-bud`, `libhyle-react`, `libhyle-source`, plus archived `pi-instruct`) have only docs/logo/changelog commits ahead of their tags and do not require binary rebuilds.

| Layer | Repository | Latest Published | Next Target | Status | Notes |
|:---:|:---|:---:|:---:|:---:|:---|
| **0** | `libstele` | `v1.10.0` | **`v1.10.1`** | **PENDING WAVE (Batch 1)** | OpenBSD make `.cx` cycle guard + preserve `/etc/rc.d` (`5031e59`), refuse installing binaries shadowing POSIX core utilities (`a8bb651`) |
| **1** | `libcorm` | `v2.5.3` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **1** | `libbud` | `v1.4.4` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **1** | `libchaff` | `v1.3.1` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **1** | `libcorolla` | `v1.0.1` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **1** | `libpitch` | `v1.0.3` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **1** | `libstigma` | `v0.3.0` | *(private)* | **MOVED PRIVATE** | Converted to proprietary `BUL-1.0` in `.business/libstigma` (`1188c6a`); public CI removed |
| **2a** | `libxylem` | `v1.9.3` | **`v1.9.4`** | **PENDING WAVE (Batch 1)** | Win64 `XY_MODULE_API` match on `xy_ctx_abi()` (`ff70c45`) — **MUST sync `npm/include/ttypt/xy.h` before tagging** |
| **2a** | `libislet` | `v1.7.2` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **2a** | `libjoint` | `v1.8.2` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **2a** | `liblemma` | `v1.4.3` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **2a** | `libsepal` | `v1.5.3` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **2a** | `liblamina` | `v2.0.0` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **2b** | `libareole` | `v1.3.0` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **2b** | `libmm` | `v1.1.1` | *(private)* | **MOVED PRIVATE** | Proprietary `.business/libmm`; public CI removed |
| **3** | `axil` | `v1.10.0` (`v20260407`) | **`v1.11.0`** | **PENDING WAVE (Batch 2)** | **Minor bump (public API):** `axil_set_fd_tick` / `axil_set_update` (`82d28e4`), async `select()` body staging + non-blocking SSL `EAGAIN` (`fe7f4d8`), explicit local handlers beat proxy prefixes (`af1cba7`), `npm/include/ttypt/axil.h` synced (`0ddd31a`) |
| **3** | `libhyle` | `v2.0.0` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **4a** | `libhyle-source` | `v1.4.3` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **4b** | `libhyle-bud` | `v1.2.3` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **4b** | `libhyle-react` | `v1.1.0` | *(docs-only)* | **PUBLISHED (npm)** | `+1` docs/logo commit only; zero code changes |
| **5** | `axil-auth` | `v1.4.0` | **`v1.4.1`** | **PENDING WAVE (Batch 3)** | Raise `AUTH_UID_MIN` to `10000` to avoid aliasing host service UIDs (`10e9f29`) *(release after `axil v1.11.0`)* |
| **5** | `axil-tty` | `v1.7.1` | *(docs-only)* | **PUBLISHED (9/9)** | `+1` docs/logo commit only; zero C code changes |
| **6a** | `axil-hyle` | `v1.2.0` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **6a** | `axil-auren` | `v1.6.6` | *(private)* | **MOVED PRIVATE (free-to-use)** | Frozen public `v1.6.6`; proprietary `.business/axil-auren` |
| **6a** | `axil-scribe` | `v0.1.6` | *(private)* | **MOVED PRIVATE** | Frozen public `v0.1.6`; proprietary `.business/axil-scribe` |
| **6a** | `axil-nd` | `v1.4.6` | *(done)* | **PUBLISHED (9/9)** | Clean at tag (`0` ahead) |
| **6b** | `libjarvis` | `v1.1.6` | *(private)* | **MOVED PRIVATE** | Frozen public `v1.1.6`; proprietary `.business/libjarvis` |
| **7a** | `pi-mm` | `v0.9.1` | *(done)* | **PUBLISHED** | Clean at tag (`0` ahead) |
| **7a** | `pi-instruct` | `v1.0.0` | *(archived)* | **ARCHIVED** | `+4` docs commits only; no release needed |
| **7a–7g** | All 26 `nd-*` modules | `v0.1.0`–`v1.2.1` | *(done)* | **PUBLISHED (9/9)** | All 26 `nd-*` repos clean at latest tag (`0` ahead) |
| **8** | `site` | `v2026.12` | **`v1.3.0` / next** | **PENDING WAVE (Final)** | Tag after deploying Bark UI polish (`htdocs/styles.css` + `bark_portal.c`) and completing the 4-repo wave + `make test-fast` |

---

## 6. How to Execute the Pending 4-Repo Wave

1. **Pre-flight drift fix (`libxylem`):**
   - Sync `external/libxylem/npm/include/ttypt/xy.h` from `external/libxylem/include/ttypt/xy.h`, verify `sh scripts/check-npm-include-drift.sh` exits `0`.
   - Bump `.pc` / `package.json` versions and add `CHANGELOG.md` release headers for `libstele v1.10.1`, `libxylem v1.9.4`, `axil v1.11.0`, and `axil-auth v1.4.1`, verifying `sh scripts/check-pkgconfig-versions.sh` exits `0`.
2. **Batch 1 (Parallel — Layer 0 & Layer 2a):**
   - Tag & push `libstele v1.10.1` and `libxylem v1.9.4`.
   - Wait for all CI targets (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`, `android-lib`, `ios-lib`, `npm`) to publish green.
3. **Batch 2 (Layer 3 — depends on Batch 1):**
   - Tag & push `axil v1.11.0` (minor bump required for `axil_set_fd_tick` / `axil_set_update` public API).
   - Wait for all CI targets and package indexes to publish green.
4. **Batch 3 (Layer 5 — depends on `axil v1.11.0`):**
   - Tag & push `axil-auth v1.4.1`.
   - Wait for all CI targets to publish green.
5. **Final (`site`):**
   - Bump `site` submodule pointers for `external/{libstele,libxylem,axil,axil-auth}`, run `make test-fast`, deploy to `tty.pt`, update [`RELEASES.md`](../RELEASES.md) and Section 5 above, and cut the `site` release tag.
