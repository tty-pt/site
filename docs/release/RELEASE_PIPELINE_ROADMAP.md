# Sovereign Release Pipeline & Full-Ecosystem Re-Release Roadmap

> **Status:** `PARTIAL` (Phases 1–4 complete & live across all 52 repos; Phase 5 OS signing deferred; Phases 6–8 unified `zig cc` zero-Docker + host-native Bark packaging roadmap active)
> **Updated:** `2026-12-06` · **Scope:** `scripts/release-dag.tsv`, `scripts/release-wave.sh`, `~/ci/` · **Owner of:** Sovereign 52-repo release pipeline, ABI isolation, and throughput roadmap

> **Scope**: All 52 active public repositories in [`scripts/release-dag.tsv`](../../scripts/release-dag.tsv) (Waves 0–12) plus root `site` (Wave 13), published sovereignly to `https://tty.pt/` via `bark publish --open` (`~/ci/bin/ttypt-release`) with minimal Apple-only signing (`macos-sign.yml`).
>
> **Goal**: Make full-ecosystem re-releases **correct by construction**, **standards-compliant (SemVer + ELF/Mach-O ABI isolation)**, **resumable on failure**, and **5–10× faster** (~6–10 minutes locally instead of 45–60+ minutes).

---

## 1. Current Bottlenecks & Failure Modes (Measured Baseline)

On a 16-thread / 14 GiB Linux build host, 43 of the 52 public repositories build 9 OS formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`, `android-lib`, `ios-lib`) plus `bark-open`, `node-arm64`, `npm`, `docs`, `prebuilds`, and `release`.

| Bottleneck / Bug | Observed Impact | Root Cause |
|---|---|---|
| **O(N²) repo re-indexing & lock contention** | 43 repos × 4 indexed Linux repos = **172 lock cycles, 172 Docker indexer boots, 172 GPG re-signs, 172 rsyncs** | Each repo invokes `ttypt-pkg-publish` independently instead of batching all artifacts in a wave into one index update per format. |
| **QEMU user-mode `node-arm64` emulation** | **~21s/repo** (~15 min across addon repos) | `build_node_arm64_container` runs inside `--platform linux/arm64` QEMU instead of native x86_64 → `aarch64-linux-gnu-gcc` cross-compilation. |
| **Uncached container dep downloads** | Every `deb`/`apk`/`rpm`/`pacman` container re-downloads metadata and upstream deps from scratch (~300+ cold installs) | No shared host package-manager cache mounts (`apt`/`apk`/`dnf`/`pacman`) in `ttypt-pkg-build`. |
| **macOS GitHub Actions blocks local waves** | Local 16-core host sits idle waiting on GitHub macOS runners between Wave `W` and Wave `W+1` | `release-wave.sh` waits for Wave `W` `macos-sign.yml` before advancing local Linux/Win/Android/OpenBSD builds in Wave `W+1`. |
| **Under-utilized parallelism + per-repo SSH sockets** | `WAVE_JOBS=2`, `_pub_jobs=4` leaves >60% of CPU idle; every repo creates its own SSH ControlMaster | Conservative defaults and per-repo SSH socket lifecycle in `release-wave.sh` / `ttypt-release`. |
| **ELF SONAME collision across `@tty-pt/*` addons** | `deno: symbol lookup error: ... stele.node: undefined symbol: stl_file_lock_is_held` | `build-node-addon.sh` previously placed transitive `.so`s directly in `prebuilds/linux-*/` with `RPATH=$ORIGIN`. If any older addon loaded before `@tty-pt/stele`, `ld.so` loaded its stale bundled `libstele.so` globally for the whole process. |
| **`run_tests=false` ignored during `--format npm`** | `pi-mm` executed `npm test` despite `run_tests=false` in `.ttypt-pkg.env` | `ttypt-release` checks `PKG_RUN_TESTS` only for `make test` and does not forward `--skip-test` to `ttypt-pkg-build --format npm`. |
| **Wave placement & non-resumable push** | `pi-mm` sat in Wave 0 despite depending on W0–W3 packages; mid-wave publish failure leaves a pushed git tag skipped on retry | `release-dag.tsv` wave assignment + `release-wave.sh push` only checking git `origin` tag instead of live `https://tty.pt` state. |

---

## 2. Architectural Invariants

1. **Standard SemVer Cascade Policy (No Blind Cascades)**
   - **Patch (`x.y.Z`)**: bugfix or metadata change; ABI backwards-compatible → no automatic downstream cascade.
   - **Minor (`x.Y.0`)**: backwards-compatible API/symbol additions → consumers only bump when adopting new APIs; existing Node addons remain safe because bundled `.so` SONAMEs are content-hashed.
   - **Major (`X.0.0`)**: breaking ABI/API change → cascades rebuild to transitive dependents.
   - **Explicit Full Re-Release (`--all` / `--cascade`)**: operator opt-in for platform-wide migrations (such as post-GitHub sovereign `tty.pt` verification).
2. **Process-Safe Addon Isolation (Sibling-First `RPATH` + `prebuilds/<key>/deps/` Separation)**
   - Each package's **primary** native files (`<stem>.node` + `lib<stem>.so`) stay directly in `prebuilds/<key>/` (preserving `CORM_AXIS_PATH` & `resolveSiblingPrebuildDirs` exact discovery).
   - **Transitive fallback** copies (`libstele.so`, `libcorm.so`, `libxxhash.so.0`, etc.) are placed in `prebuilds/<key>/deps/`.
   - `DT_RPATH` searches `$ORIGIN` → sibling canonical `$ORIGIN/../../../<dep>/prebuilds/<key>` (plus nested `node_modules/@tty-pt/<dep>/prebuilds/<key>`) → `$ORIGIN/deps` fallback.
   - Result: multi-package installs **always** bind every addon to the single canonical `@tty-pt/<dep>` library regardless of load order (preserving global registries like `rec_axis_register()` and preventing stale-copy symbol collisions), while standalone single-package installs seamlessly fall back to `$ORIGIN/deps`.
   - OS packages (`deb`/`apk`/`rpm`/`pacman`/OpenBSD/Homebrew) keep normal system libraries and standard SemVer rules.
3. **Two-Track Wave Execution (Decoupled Sovereign vs. Apple Tracks)**
   - **Track A — Local Sovereign Track (Waves 0 → 12)**: builds & wave-batch-publishes `deb`, `apk`, `rpm`, `pacman`, `openbsd`, `winget`, `android-lib`, `bark-open`, `node-{linux-x64,linux-arm64,win32-x64}`, `prebuilds`, `docs`, and `release`. Never waits on GitHub Actions.
   - **Track B — Async Apple Track (Waves 0 → 12)**: dispatches `macos-sign.yml` in topological wave order (so Wave `W+1` `brew`/`ios-lib` sees Wave `W` on `https://tty.pt/homebrew-tap` and `/releases/`), running concurrently behind Track A and running `--finalize-npm` for each 6-platform addon as soon as its macOS job finishes.
4. **Resumable & Idempotent State Machine**
   - Every repo step checks live `https://tty.pt` state (`ttypt_release_state` / release manifest) in addition to git tags. Re-running after a partial failure resumes only unpublished/unfinalized targets cleanly.

---

## 3. Phased Execution Plan

### Phase 1 — Correctness, ABI Isolation & Resumability
*Target: eliminate all blockers and make single-wave and retry flows rock-solid.*

- [x] **1.1 Sibling-first `RPATH` + `prebuilds/<key>/deps/` isolation (`~/ci/scripts/build-node-addon.sh`)**
  - In `bundle_linux()`, keep primary `lib<stem>.so*` in `prebuilds/<key>/` and move transitive `.so`s into `prebuilds/<key>/deps/`.
  - Patch `DT_RPATH` to search `$ORIGIN` → sibling canonical `@tty-pt/<dep>/prebuilds/<key>` → `$ORIGIN/deps` fallback (preserving single-instance `libcorm.so` / `libstele.so` global registries and eliminating stale-copy symbol collisions).
  - Add real compiled C/ELF/Node.js test in `~/ci/scripts/test-standalone-ci.sh` proving order-independent canonical binding AND standalone `deps/` fallback.
- [x] **1.2 Forward `run_tests=false` to npm packaging (`~/ci/bin/ttypt-release`, `~/ci/bin/ttypt-pkg-build`)**
  - Pass `--skip-test` to `ttypt-pkg-build --format npm` whenever `SKIP_TEST=1` or `PKG_RUN_TESTS=false`, and honor `PKG_RUN_TESTS=false` directly inside `ttypt-pkg-build`.
- [x] **1.3 Fix `pi-mm` wave order & harden DAG verifier (`scripts/release-dag.tsv`, `scripts/check-release-dag.sh`)**
  - Move `pi-mm` from **Wave 0 → Wave 4** (after `libstele` W0, `libcorm` W1, `libislet`/`libjoint`/`liblemma`/`libsepal` W2, `axil` W3).
  - Extend `scripts/check-release-dag.sh` to validate `.ttypt-pkg.env` `deps*=` and `package.json` / `npm/package.json` `@tty-pt/*` dependencies (0 inversions).
- [x] **1.4 Resumable publish detection + `--republish` (`scripts/release-wave.sh`)**
  - In `push_one_wave`, if `tag` is already at `HEAD` and pushed to `origin`, check live `ttypt_release_state` (or `--republish`): if the version is not yet live on `https://tty.pt`, queue it for publish instead of skipping.
  - Add regression tests in `tests/unit/run-test-release-tools.sh`.

**Phase 1 Exit Criteria**: `~/ci/scripts/test-standalone-ci.sh`, `tests/unit/run-test-release-tools.sh`, and `scripts/release-preflight.sh` all exit `0`; `pi-mm v0.9.3` publishes cleanly without symbol errors.

---

### Phase 2 — Wave-Batch Publishing & Two-Track Async Execution (5–8× Speedup)
*Target: eliminate O(N²) repo re-indexing, lock thrashing, and macOS wave stalls.*

- [x] **2.1 Split `--defer-indexed` and `--batch` publishing (`~/ci/bin/ttypt-release`, `~/ci/bin/ttypt-pkg-publish`, `scripts/release-wave.sh`)**
  - `ttypt-release --defer-indexed --out <wave-dist>/<repo>` builds all repos in Wave `W` concurrently into a wave staging root while publishing uncontended per-repo targets (`android-lib`, `prebuilds`, non-deferred `npm`, `release`, `docs`) in parallel.
  - `ttypt-pkg-publish --batch --dist <wave-dist> --format <fmt>` batches all 7 indexed/locked formats (`deb`, `apk`, `rpm`, `pacman`, `openbsd`, `winget`, `bark-open`): acquires `publish.lock` **once**, ingests all Wave `W` artifacts, runs the indexer **once**, signs **once**, and delta-rsyncs **once**.
  - `release-wave.sh` auto-enables wave-batching on waves with >= 2 repos (override with `--no-batch`) and runs all present indexed formats concurrently.
- [x] **2.2 Wave-wide shared SSH ControlMaster (`scripts/release-wave.sh`, `~/ci/bin/ttypt-release`)**
  - `init_wave_ssh_ctl` opens **one** SSH ControlMaster at wave/advance start and exports `TTYPT_SSH_CONTROL_PATH` to all child `ttypt-release` / `ttypt-pkg-publish` / `publish-software-docs.sh` / `publish-npm-static.sh` processes; torn down cleanly via `cleanup_wave_runtime` trap.
- [x] **2.3 Two-Track Async Apple Pipeline (`scripts/release-wave.sh`)**
  - Decouples `macos-sign.yml` from blocking Wave `W+1` local builds during `advance` (override with `--sync-mac`):
    - Track A runs Waves `FROM → TO` back-to-back without waiting on GitHub Actions, emitting `wave-W.pushed` + `wave-W.local-done` sentinels.
    - Track B (`run_mac_track`) advances Waves `FROM → TO` asynchronously in strict topological order (respecting `brew`/`ios-lib` wave dependencies) and runs parallel `--finalize-npm` once both Wave `W`'s Apple signing and Wave `W`'s local prebuilds complete.
- [x] **2.4 Tuned concurrency defaults (`scripts/release-wave.sh`, `~/ci/bin/ttypt-release`)**
  - Raised default `WAVE_JOBS` from `2` → `4` (configurable via `RELEASE_WAVE_JOBS`) and raised `ttypt-release` parallel publish cap `_pub_jobs` from `4` → `8`.

**Phase 2 Exit Criteria**: Verified via `test-standalone-ci.sh` (177/177 passed), `run-test-release-tools.sh` (wave-batch once-per-format + `--no-batch` + Two-Track Async Apple overlap & topological order), and `release-preflight.sh` (all pass). Live multi-repo wave timing benchmark will be observed during Phase 4 execution (or Phase 3 validation).

---

### Phase 3 — Per-Repo Build Speedups (2–4× Additional Speedup)
*Target: cut per-repo container & QEMU overhead.*

- [x] **3.1 Native x86_64 → aarch64 cross-compilation for `node-arm64` (`~/ci/docker/node-arm64-cross/Dockerfile`, `~/ci/scripts/build-node-addon.sh`, `~/ci/bin/ttypt-pkg-build`)**
  - Replaced slow QEMU `--platform linux/arm64` container execution (~21–90s/repo) with native x86_64 cross-compilation (`ttypt/node-arm64-cross:local` using `aarch64-linux-gnu-gcc`, pre-baked multiarch `:arm64` dev libs, SHA-keyed `~/.cache/ttypt-ci/arm64-deps/` cache, `readelf -d` cross-bundle resolution, and `AArch64` ELF header verification) → **1s (`libstele`) / 4s (`libxylem`, warm)**, verified loading under real ARM64 Node.js.
  - Kept QEMU `ttypt/node-arm64:local` container as automatic fallback on non-x86_64 hosts or with `TTYPT_NODE_ARM64_QEMU=1`.
- [x] **3.2 Persistent host package-manager caches for Docker builds (`~/ci/bin/ttypt-pkg-build`, `~/ci/scripts/build-node-addon.sh`)**
  - Added concurrency-safe seed + atomic write-back host caches under `~/.cache/ttypt-ci/` (`pkg-cache/{deb,apk,rpm,pacman,winget,deb-arm64}`, `headers/node-api-headers-1.9.0.tgz`, `arm64-deps/`), disabling with `TTYPT_NO_CACHE=1`.
  - Upstream distro metadata (`apt` lists, Rocky/EPEL `yum` repodata, Arch `sync/*.db`) cached for 6h while `tty.pt` repo metadata is always refreshed live on every build with automatic self-healing fallback.
- [x] **3.3 Host-native repo indexers where installed (`~/ci/bin/ttypt-pkg-publish`)**
  - Prefers host `apt-ftparchive` (`deb`), `createrepo_c` (`rpm`), `apk` + `abuild-sign` (`apk`), and `repo-add` (`pacman`) when installed, falling back cleanly to Docker builder images.

**Phase 3 Exit Criteria**: Measured on `libxylem v1.9.5` (cold → warm): `deb` 31s → 4s, `apk` 33s → 11s, `rpm` 136s → 2s, `pacman` 33s → 4s, `node-arm64` 1s (`libstele`) / 4s (`libxylem`) verified executing in ARM64 Node.js; `test-standalone-ci.sh` green.

---

### Phase 4 — Full-Ecosystem Sovereign Re-Release & Verification
*Target: re-release all 52 public repos (Waves 0–12) + `site` (Wave 13) cleanly on `https://tty.pt/`.*

- [x] **4.1 Add explicit `--all` / `--cascade` ergonomics (`scripts/release-wave.sh`)**
  - `release-wave.sh bump --all [--apply]` (or `--from N --to M`): bumps patch version across all active public repos for full-platform verification while keeping default `bump` strictly SemVer-diff driven.
  - `release-wave.sh plan --cascade`: optional flag for major ABI bumps to include transitive dependents.
- [x] **4.2 Execute full Waves 0 → 12 sovereign re-release**
  - Run `release-preflight.sh` (must pass 100%).
  - Run Local Sovereign Track (Waves 0 → 12) + Async Apple Track (`macos-sign.yml` → `--finalize-npm`).
  - Verified all 52 active public repos live on `https://tty.pt` via `release-wave.sh ledger` (`libstele v1.10.3` through `nd-mob-gl v0.1.2`, including `libbud v1.4.7` MinGW-w64 export fix, `liblemma v1.4.5`, `liblamina v2.0.3`, all Apple `brew`+`ios-lib` + `tap.git` formulas, and all 6-platform `@tty-pt/*` npm addons).
- [x] **4.3 Root `site` (Wave 13) + `make deploy` cutover**
  - Update submodule pointers, run `make deploy`, and verify live HTTPS signatures (`deb`, `rpm`, `pacman`, `apk`, `bark-open`, `npm`) + HTTP smoke suite.

---

### Phase 5 — Windows Authenticode & End-to-End Trust Hardening (Post-Cutover)
*Target: eliminate Windows Defender SmartScreen ("Unknown publisher") warnings on `.exe`, `.dll`, `.msix`, and `win32-x64/*.node`.*

- [ ] **5.1 Provision Microsoft-trusted Authenticode signing**
  - Provision **Azure Trusted Signing** (recommended: Microsoft-rooted short-lived certs, immediate SmartScreen reputation) or cloud HSM / SignPath.io code-signing credentials.
- [ ] **5.2 Integrate Authenticode signing into `~/ci/bin/ttypt-pkg-build` (`winget` format)**
  - Sign all staged PE binaries (`.exe`, `.dll`, `*.node`) and the final `.msix` using `jsign` / `osslsigncode` (with RFC 3161 timestamping) directly from Linux when Authenticode credentials are configured.
  - Verify Authenticode signatures (`osslsigncode verify` / `jsign`) before uploading to `https://tty.pt/winget/`.
- [ ] **5.3 Audit Apple Developer ID & notarization secrets (`macos-sign.yml`)**
  - Verify `APPLE_CODESIGN_IDENTITY`, P12 certificate, and `notarytool` credentials so macOS Gatekeeper trusts downloaded `.dylib` / binaries out of the box without ad-hoc warnings.

- [ ] **5.4 Server TLS upgrade (`tty.pt`)**
  - Upgrade `tty.pt` from OpenBSD 7.8 (LibreSSL 4.2.0) to OpenBSD 7.9/8.0 + `syspatch` so external macOS Homebrew clients (OpenSSL 4.1+ advertising 39 TLS 1.3 `signature_algorithms`) do not hit LibreSSL 4.2.0's 32-entry cap.

---

### Phase 6 — Unified `zig cc` Cross-Compilation Engine (Zero Docker, Zero Remote Builds)
*Target: compile all 52 public repos (and protected Bark builds) from a single Linux host into local per-target sysroots — eliminating Docker containers, OpenBSD `tty.pt` chroot builds, and GitHub Actions macOS compile queues.*

**Verified foundation (`zig 0.13.0` + 52-repo `.ttypt-pkg.env` audit)**:
- Across all 52 public repos, there are only **5 external C dependencies** (`xxhash`; `openssl` for `axil*`; `libpng`/`glfw3`/`glew` for `liblamina` only; `libbsd` for Alpine `libstele` only; `pcre2`/`libiconv`/`mman-win32` for Windows builds). Everything else is self-contained C11.
- `zig cc` already compiles and links natively on Linux x86_64 for:
  - `x86_64-linux-gnu.2.17` → **one** compile serves `deb`, `rpm`, `pacman`, `node-linux-x64`, and `bark-open` (replacing 4 Docker builds)
  - `aarch64-linux-gnu.2.17` → feeds `node-arm64` + `bark-open` (replacing `node-arm64` container/QEMU)
  - `x86_64-linux-musl` → feeds Alpine `apk` (replacing Alpine Docker container)
  - `x86_64-windows-gnu` → feeds `winget` + `node-win32-x64` + `bark-open` (replacing MinGW Docker container)
  - `aarch64-macos` & `x86_64-macos` → compiles & links Mach-O `.dylib` and executables directly on Linux with built-in ad-hoc signing (replacing GitHub Actions macOS compilation)
  - `x86_64-openbsd` → cross-compiles locally against a cached OpenBSD 7.8 sysroot (`base78.tgz`/`comp78.tgz` headers + `libc` stubs — zero compilation on `tty.pt`)
  - `wasm32-freestanding` → browser/npm WASM & `bark-open`

- [ ] **6.1 Local target sysroot cache (`~/.cache/ttypt-sysroot/<target>/`)**
  - Seed each target sysroot once with the 5 external libraries (plus cached OpenBSD 7.8 `/usr/include` + `/usr/lib` and minimal macOS stub `.tbd`/headers for `openssl`/`glfw`/`libpng`).
  - Build Waves 0 → 12 sequentially into the local per-target sysroot so Wave `W+1` compiles immediately against Wave `W` on local disk — zero HTTPS re-downloads between waves.
- [ ] **6.2 Proof-of-concept & parity gate (Waves 0–2)**
  - Prove `zig cc` cross-compilation across all 7 targets on `libstele` → `libbud` / `libcorm` → `libxylem`, verifying ELF/COFF/Mach-O headers, exported symbols (including Windows `BUD_WEAK` / `dllexport`), and runtime execution.
- [ ] **6.3 Full-DAG `zig cc` cutover & Docker retirement (`~/ci/bin/ttypt-pkg-build`)**
  - Wire `zig cc` as the default compiler driver across all 52 public repos (keeping `bark` itself private & protected; only its minimal base C dependencies sit below the bootstrap boundary).
  - Retire `~/ci/docker/*` builder containers (reclaiming 20–60 GB disk permanently).

---

### Phase 7 — Host-Native Containerless Packaging Unified Under Bark
*Target: keep every OS package format (`deb`, `rpm`, `pacman`, `apk`, `openbsd`, `winget`, `brew`, `npm`, `bark-open`) for every public repo, emitted directly on the Linux host in ~100–200 ms per package with zero Docker and zero `tty.pt` build load.*

- [ ] **7.1 Unified containerless package emitters (Bark `bark-dist` + `bark-pack`)**
  - Emit `.deb` (`dpkg-deb`), `.rpm` (`nfpm` / native cpio+header), `.pkg.tar.zst` (`tar`+`zstd`+`.PKGINFO`), `.apk` (signed concatenated `tar.gz`), `.msix`/winget (`zip` + manifest), and Homebrew `.tar.gz` + `.rb` directly from one `zig cc` staged `DESTDIR` per target ABI.
- [ ] **7.2 Local OpenBSD `.tgz` emitter (zero `tty.pt` build load)**
  - Generate `+CONTENTS` (`@name`, `@depend`, `@sha`, `@size`, `@ts`), `+DESC`, and gzipped `.tgz` directly on Linux from the `x86_64-openbsd` staged `DESTDIR` and sign/index in one batch upload (`tty.pt` becomes a pure static host + Git forge, never a build server).
- [ ] **7.3 Linux-native macOS/Windows signing path (Phase 5 integration)**
  - Keep `zig cc` ad-hoc Mach-O signing for open development releases and integrate `rcodesign` (Apple Developer ID + notarization from Linux) and `osslsigncode`/`jsign` (Windows Authenticode from Linux) so even Phase 5 signing requires zero remote macOS/Windows runners.
- [ ] **7.4 Single-shot batched publish**
  - Upload and re-index all built wave artifacts once per format over a single multiplexed SSH connection.

---

### Phase 8 — Zero-AI Operational Polish (`make release` & `make deploy`)
*Target: make `make release` and `make deploy` 100% unattended, self-healing, and decoupled — closing every operational failure mode observed during Phase 4.*

- [ ] **8.1 Decouple `make release` from `make deploy` (`Makefile`, deploy preflight)**
  - Add a dedicated `make release` target (`release-wave.sh bump --apply` → `release-preflight.sh` → `release-wave.sh advance --from 0 --to 12 --apply` → commit & push `site` submodule pointers) strictly separated from live server cutover (`make deploy`).
  - Add a 1-second local submodule reachability pre-check to `make deploy` (fail fast before uploading if any referenced submodule commit is not pushed to `origin`).
- [ ] **8.2 Build strictly from `git archive <tag>` (`~/ci/bin/ttypt-pkg-build`)**
  - Export every release tag via `git archive` so untracked local artifacts (e.g., 76 MB `art/` trees) or uncommitted dev HEADs can never enter a package.
- [ ] **8.3 Fast-path pure-wrapper npm packages (`~/ci/bin/ttypt-pkg-build`)**
  - In `build_npm_local()`, skip `npm install` before `npm pack` whenever `package.json` has no `build`/`build:wasm` script and `run_tests=false` (eliminating stalls on `pi-mm`).
- [ ] **8.4 Automatic network retry & `--resume` (`scripts/release-wave.sh`, `~/ci/bin/ttypt-pkg-build`)**
  - Add 3× exponential-backoff retries on transient SSH/HTTPS network calls and `--resume` to skip already-live formats/tags.
- [ ] **8.5 Preflight disk check & monorepo test parity (`scripts/release-preflight.sh`, `nd-world`)**
  - Fail fast in `release-preflight.sh` if free disk space on `/` is below 10 GiB.
  - Add the 3 missing biome backdrops (`alpine meadow`, `mediterranean`, `wetland`) in `nd-world/art/biome/` matching `nd-biome/data/biomes.dsv` so `axil-nd/test.sh` passes without `--skip-test`.
- [ ] **8.6 Delta-synced deploy bundle (`make deploy`)**
  - Replace full 82 MB `scp` bundle uploads (~5 min) with `rsync -az` / content-addressed delta sync (~10–20 seconds).

---

## 4. Expected Timeline Impact

| Stage | Baseline (Docker × 52) | After Phases 2–3 (Cached Containers) | After Phases 6–7 (`zig cc` + Containerless Bark) |
|---|---:|---:|---:|
| Repo re-indexes | 172 (~18–25 min) | ~24–40 (~1–2 min) | **1 batched sync (<20s)** |
| `node-arm64` builds (~18 addons) | ~6–8 min (QEMU) | <30s (cross container) | **<15s (`zig cc`)** |
| OpenBSD builds (52 repos) | ~25–40 min (remote `tty.pt`) | ~25–40 min (remote `tty.pt`) | **<30s (local `zig cc` + `.tgz`)** |
| macOS builds (52 repos) | ~45–90 min (GitHub Actions) | ~45–90 min (async GHA) | **<45s (local `zig cc` Mach-O)** |
| Full 52-repo rebuild (all targets) | ~2–6 hrs | ~45–90 min (incl. Apple/BSD) | **~3–5 min (100% local Linux)** |
| Incremental release (1–2 repos) | ~5–15 min | ~2–4 min | **~15–30 sec** |
| `make deploy` (site cutover) | ~6 min | ~6 min | **~20–40 sec *(P8.6)*** |
| Docker disk footprint | 40–60 GB | 20–40 GB | **0 GB** |
