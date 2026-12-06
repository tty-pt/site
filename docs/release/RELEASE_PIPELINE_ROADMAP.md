# Sovereign Release Pipeline & Full-Ecosystem Re-Release Roadmap

> **Status:** `PARTIAL` (v1 Phases 1–4 complete & live across all 52 public repos; v2 Phases 5–8 zero-Docker `zig cc`, containerless Bark packaging, zero-AI `make release`, and deferred OS trust active)
> **Updated:** `2026-12-06` · **Scope:** `scripts/release-dag.tsv`, `scripts/release-wave.sh`, `Makefile`, `~/ci/` · **Owner of:** Sovereign 52-repo release pipeline, ABI isolation, `zig cc` cross-compilation, and zero-AI throughput roadmap

> **Scope**: All 52 active public repositories in [`scripts/release-dag.tsv`](../../scripts/release-dag.tsv) (Waves 0–12) plus root `site` (Wave 13), published sovereignly to `https://tty.pt/` through Bark's unified portability & packaging architecture (with Bark itself remaining private and protected; only its minimal base C dependencies sit below the bootstrap boundary).
>
> **Goal**: Every public repository keeps its full multi-OS package matrix (`deb`, `rpm`, `pacman`, `apk`, `openbsd`, `winget`, `brew`, `android-lib`, `ios-lib`, `npm`, `bark-open`), compiled **100% locally on Linux via `zig cc`** with **zero Docker containers**, **zero compilation on `tty.pt`**, and **zero GitHub Actions compile queues** — reducing a full 52-repo rebuild from ~2–6 hours to **~3–5 minutes** and incremental releases to **< 30 seconds**, driven unattended by a single `make release` command.

---

## 1. Bottlenecks & Failure Modes (Measured Baselines)

### 1.1 v1 Baseline (Pre-Phase 2)
On a 16-thread / 14 GiB Linux build host, 43 of the 52 public repositories originally built 9 OS formats (`deb`, `apk`, `rpm`, `pacman`, `brew`, `openbsd`, `winget`, `android-lib`, `ios-lib`) plus `bark-open`, `node-arm64`, `npm`, `docs`, `prebuilds`, and `release` inside isolated per-distro Docker containers + remote OpenBSD chroot + GitHub Actions macOS runners:

| Bottleneck / Bug | Observed Impact | Status |
|---|---|---|
| **O(N²) repo re-indexing & lock contention** | 43 repos × 4 indexed Linux repos = 172 lock/sign/rsync cycles (~18–25 min) | Resolved in Phase 2 |
| **QEMU user-mode `node-arm64` emulation** | ~21s/repo (~15 min across addon repos) | Resolved in Phase 3 |
| **Uncached container dep downloads** | ~300+ cold metadata/dep downloads per full rebuild | Resolved in Phase 3 |
| **macOS GitHub Actions blocking local waves** | Local 16-core host sat idle between Wave `W` and Wave `W+1` | Resolved in Phase 2 |
| **ELF SONAME collision across `@tty-pt/*` addons** | `stele.node: undefined symbol: stl_file_lock_is_held` under multi-package loads | Resolved in Phase 1 |
| **`run_tests=false` ignored during `--format npm`** | `pi-mm` ran `npm test` despite `.ttypt-pkg.env` | Resolved in Phase 1 |
| **Wave placement & non-resumable push** | `pi-mm` in Wave 0; partial publish skipped on retry | Resolved in Phase 1 |

### 1.2 v2 Structural Bottlenecks (Observed During Phase 4 Full 52-Repo Run)
Even with Phases 1–3 landed, the full 52-repo Phase 4 re-release still took most of a day due to structural overhead in the Docker + remote-compile architecture:

| Remaining Bottleneck | Observed Impact in Phase 4 | v2 Fix |
|---|---|---|
| **6 Docker containers per repo × 52 repos** | ~300+ container spawns, 40–60 GB Docker cache filling `/` to 100%, redundant C compiles per distro | **Phase 5**: single `zig cc` compile per target ABI into a local staged sysroot (0 Docker) |
| **Remote compilation on `tty.pt` (OpenBSD) & GitHub Actions (macOS)** | 52 sequential SSH chroot builds hammering production `tty.pt`; 50+ queued macOS GHA runner jobs | **Phases 5–6**: cross-compile `x86_64-openbsd` and `aarch64`/`x86_64`-`macos` locally via `zig cc`; real target OS used *only* if strictly needed for signing/packaging |
| **Container-based archive wrapping** | Booting Debian/Rocky/Arch/Alpine/MinGW containers solely to pack `.deb`/`.rpm`/`.pkg.tar.zst`/`.apk`/`.msix` | **Phase 6**: host-native containerless emitters unified under Bark (~100–200 ms/package) |
| **Operational friction blocking zero-AI runs** | Working-tree bloat (`axil-nd/art/` 76 MB), `pi-mm` `npm install` stall, transient mirror/GHA drops, unpushed submodule caught after 5 min `scp` upload | **Phase 7**: decoupled `make release`, `git archive <tag>`, fast-path npm, retry/`--resume`, 1s pre-deploy check, `rsync` delta deploy |

---

## 2. Architectural Invariants

1. **Unified Bark Portability & Packaging (Open + Protected)**
   - **Everything uses Bark** — both open-source repos and private/protected apps (including Bark itself, which stays private & protected) — for portability, cross-target packaging, and signing.
   - All public repositories retain their full OS package matrix (`deb`, `rpm`, `pacman`, `apk`, `openbsd`, `winget`, `brew`, `android-lib`, `ios-lib`, `npm`, `bark-open`).
   - The only bootstrap boundary is the minimal base C dependency chain required to build Bark itself (`libstele`, `libcorm`, `libxylem`, `libbud`, `axil`).
2. **Strict Separation of Compilation vs. Packaging vs. Signing**
   - **Compilation** runs **100% on one Linux host via `zig cc`** against a local per-target sysroot (`~/.cache/ttypt-sysroot/<target>/`). Wave `W+1` links directly against Wave `W` on local disk — never re-downloading Wave `W` over HTTPS.
   - **Packaging** runs **host-natively on Linux with zero Docker** (`dpkg-deb`, `nfpm`/`rpmbuild`, `tar`+`zstd`, `apk` tarball emitter, `zip`/`.msix`, OpenBSD `.tgz` emitter, Homebrew `.tar.gz`/`.rb`, `bark pack`, `npm pack`).
   - **Real Target OS Boundary (Signing / Native Shell Tail Only)**: Remote macOS or OpenBSD hosts **never compile C code**. At most, they perform thin final OS signing/notarization (e.g., Apple Developer ID `codesign`/`notarytool` where `rcodesign` cannot cover a workflow, OpenBSD `signify`/`pkg_sign` if not signed locally, or the thin 2-file iOS UIKit/Metal shell link + `xcodebuild -exportArchive` `.ipa` export). Production `tty.pt` serves static files and Git only — never compiler workloads.
   - **Mobile App-as-Lib & Zero-Root Onboarding**: Getting Bark up and running is a single zero-root command (`bark doctor --setup`, with opt-in `--install-android-ndk` / `--install-android-sdk`). Android libraries (`android-lib`) and apps (`.apk`/`.aab`) build and sign **100% locally on Linux**. For iOS `.ipa` apps, ~98% of the application compiles as a static C library (`libbark_app_ios.a`) through the same `bark build` pipeline, leaving macOS with only the ~5s thin shell link and Apple Developer signing/export step.
3. **Process-Safe Addon Isolation (Sibling-First `RPATH` + `prebuilds/<key>/deps/` Separation)**
   - Primary native files (`<stem>.node` + `lib<stem>.so`) stay in `prebuilds/<key>/`; transitive fallback copies live in `prebuilds/<key>/deps/`.
   - `DT_RPATH` searches `$ORIGIN` → sibling canonical `$ORIGIN/../../../<dep>/prebuilds/<key>` → `$ORIGIN/deps` fallback, guaranteeing single-instance global registries (`rec_axis_register()`, etc.) regardless of load order.
4. **SemVer & ABI Discipline + Resumable State Machine**
   - Default `release-wave.sh bump` derives version bumps strictly from real git diffs since each repo's last tag (`v*`); explicit `--all` / `--cascade` remain opt-in.
   - Every step verifies live `https://tty.pt/` state (`ttypt_release_state`) so re-runs cleanly resume only unpublished/unfinalized targets.

---

## 3. Target-by-Target Execution Matrix (v2 Target State)

Across all 52 public repos, an audit of every `.ttypt-pkg.env` confirmed only **5 external C dependencies** exist in the entire ecosystem: `xxhash`; `openssl` (`axil*`); `libpng`/`glfw3`/`glew` (`liblamina` only); `libbsd` (Alpine `libstele` only); and `pcre2`/`libiconv`/`mman-win32` (Windows builds). Everything else is self-contained C11.

| Target ABI (`zig cc`) | Compilation Host | Package Formats Fed | Packaging Host | Signing Host |
|---|---|---|---|---|
| `x86_64-linux-gnu.2.17` | Local Linux (`zig cc`) | `deb`, `rpm`, `pacman`, `node-linux-x64`, `bark-open` | Local Linux (zero Docker) | Local Linux (`gpg`, Ed25519) |
| `aarch64-linux-gnu.2.17` | Local Linux (`zig cc`) | `node-arm64`, `bark-open` (+ optional arm64 `deb`/`rpm`) | Local Linux (zero Docker) | Local Linux (`gpg`, Ed25519) |
| `x86_64-linux-musl` | Local Linux (`zig cc`) | `apk` | Local Linux (zero Docker) | Local Linux (`openssl` RSA) |
| `x86_64-windows-gnu` | Local Linux (`zig cc`) | `winget` (`.msix`/`.zip`), `node-win32-x64`, `bark-open` | Local Linux (zero Docker) | Local Linux (`osslsigncode`/`jsign`, Phase 8) |
| `x86_64-openbsd` | Local Linux (`zig cc` + cached OpenBSD 7.8 sysroot) | OpenBSD `.tgz` | Local Linux (`+CONTENTS`/`+DESC`/`tar.gz`) | Local Linux (`signify`) or thin 2s `pkg_sign` pass |
| `aarch64-macos` & `x86_64-macos` | Local Linux (`zig cc` Mach-O) | `brew` (`.tar.gz` + `.rb`), `node-darwin-{arm64,x64}` | Local Linux | Built-in `zig` ad-hoc (dev); `rcodesign` or thin macOS runner for Developer ID + notarization (Phase 8) |
| `aarch64-android` & `x86_64-android` (API 24) | Local Linux (NDK r27c via `bark sysroot` / `bark build`, zero Docker) | `android-lib` (static `.tar.gz`), Android apps (`.apk`/`.aab` via `bark mobile android`) | Local Linux (zero Docker) | Local Linux (`apksigner` / release keystore) |
| `aarch64-ios`, `aarch64-ios-sim`, `x86_64-ios-sim` | Local Linux (`zig cc` + cached Apple iOS SDK) or macOS fallback | `ios-lib` (slice `.tar.gz` + universal `.xcframework.zip`), iOS apps (App-as-Lib `libbark_app_ios.a` → `.ipa`) | Local Linux (`ios-lib` via `llvm-lipo` + `libbark_app_ios.a`); thin macOS Xcode shell-link for `.ipa` | Thin macOS tail (`AppDelegate.swift` + `BarkMobileBridge.m` link + `xcodebuild -exportArchive` + Apple Developer signing) |
| `wasm32-freestanding` | Local Linux (`zig cc`) | `npm` WASM, `bark-open`, web | Local Linux | Local Linux (Ed25519 / `gpg`) |

---

## 4. Phased Execution Plan

### Phase 1 — Correctness, ABI Isolation & Resumability *(Completed)*
*Target: eliminate all blockers and make single-wave and retry flows rock-solid.*

- [x] **1.1 Sibling-first `RPATH` + `prebuilds/<key>/deps/` isolation (`~/ci/scripts/build-node-addon.sh`)**
  - Kept primary `lib<stem>.so*` in `prebuilds/<key>/`, moved transitive `.so`s into `prebuilds/<key>/deps/`, patched `DT_RPATH` to sibling-first, and verified via compiled C/ELF/Node.js tests in `~/ci/scripts/test-standalone-ci.sh`.
- [x] **1.2 Forward `run_tests=false` to npm packaging (`~/ci/bin/ttypt-release`, `~/ci/bin/ttypt-pkg-build`)**
- [x] **1.3 Fix `pi-mm` wave placement in `scripts/release-dag.tsv`** (moved Wave 0 → Wave 4).
- [x] **1.4 Resumable publish detection + `--republish` (`scripts/release-wave.sh`)**

**Phase 1 Exit Criteria**: `test-standalone-ci.sh`, `run-test-release-tools.sh`, and `release-preflight.sh` all exit `0`.

---

### Phase 2 — Wave-Batch Publishing & Two-Track Async Execution *(Completed)*
*Target: eliminate O(N²) repo re-indexing, lock thrashing, and macOS wave stalls.*

- [x] **2.1 Split `--defer-indexed` and `--batch` publishing (`~/ci/bin/ttypt-release`, `~/ci/bin/ttypt-pkg-publish`, `scripts/release-wave.sh`)**
- [x] **2.2 Wave-wide shared SSH ControlMaster (`scripts/release-wave.sh`, `~/ci/bin/ttypt-release`)**
- [x] **2.3 Two-Track Async Apple Pipeline (`scripts/release-wave.sh`)**
- [x] **2.4 Tuned concurrency defaults (`WAVE_JOBS=4`, `_pub_jobs=8`)**

**Phase 2 Exit Criteria**: Verified via `test-standalone-ci.sh` (177/177 passed), `run-test-release-tools.sh`, and `release-preflight.sh`.

---

### Phase 3 — Per-Repo Container Build Speedups *(Completed)*
*Target: cut per-repo container & QEMU overhead prior to full Phase 4 re-release.*

- [x] **3.1 Native x86_64 → aarch64 cross-compilation for `node-arm64`** (`1s` `libstele` / `4s` `libxylem`, verified under ARM64 Node.js).
- [x] **3.2 Persistent host package-manager caches under `~/.cache/ttypt-ci/`**
- [x] **3.3 Host-native repo indexers where installed (`~/ci/bin/ttypt-pkg-publish`)**

**Phase 3 Exit Criteria**: Measured warm times on `libxylem v1.9.5` (`deb` 4s, `apk` 11s, `rpm` 2s, `pacman` 4s, `node-arm64` 4s); `test-standalone-ci.sh` green.

---

### Phase 4 — Full-Ecosystem Sovereign Re-Release & Verification *(Completed)*
*Target: prove end-to-end sovereign release across all 52 public repos (Waves 0–12) + `site` (Wave 13) on `https://tty.pt/`.*

- [x] **4.1 Add explicit `--all` / `--cascade` ergonomics (`scripts/release-wave.sh`)**
- [x] **4.2 Execute full Waves 0 → 12 sovereign re-release**
  - All 52/52 active public repos live on `https://tty.pt/` (`libstele v1.10.3` through `nd-mob-gl v0.1.2`), all 21/21 `@tty-pt/*` npm packages verified, 16 `bark/open` libs verified, 63 formulas synced in `tap.git`.
  - Fixed root causes surfaced by the full run: `libbud` MinGW-w64 `BUD_WEAK` export guard (`v1.4.7`), OpenBSD chroot `PATH` & `/bin/chmod`, `~/ci` node-addon `$stem` probe, and local `zig` symlink.
- [x] **4.3 Root `site` (Wave 13) + `make deploy` cutover & live HTTPS signature verification**
  - Verified live cryptographic signatures (`deb` `InRelease`/`Release.gpg`, `rpm` `repomd.xml.asc`, `pacman` `ttypt.db.tar.gz.sig`, `apk` `APKINDEX.tar.gz`, `releases/*/SHA256SUMS.asc`, `bark/open` SHA-256 + Ed25519 key), `doctor-prod` (`fail=0 warn=0`), and `smoke-http` (`28/28 passed`).

---

### Phase 5 — Unified `zig cc` Cross-Compilation Engine *(Completed — 45/45 Package Repos Validated in ~3.5 min)*
*Target: compile all 52 public repos (and protected Bark builds) locally on one Linux host across every target ABI using `zig 0.13.0` + cached per-target sysroots inside Bark (`bark sysroot` / `bark build`).*

- [x] **5.1 Reproducible per-target sysroot bootstrap (`bark sysroot`, `~/.cache/ttypt-sysroot/<target>/`)**
  - Implemented `bark sysroot` (`init`, `status`, `env`, `clean`) populating all 8 targets (`x86_64-linux-gnu.2.17`, `aarch64-linux-gnu.2.17`, `x86_64-linux-musl`, `x86_64-windows-gnu`, `x86_64-openbsd`, `aarch64-macos`, `x86_64-macos`, `wasm32-freestanding`): `libxxhash`, OpenBSD 7.8 headers/CRT/`libc`/LibreSSL from `cdn.openbsd.org` (zero build dependency on `tty.pt`), Win64 `libmman.dll`/`mman.lib` + `pthread_time.h`, and target-native ABI link stubs + headers for `openssl` (`libssl`/`libcrypto`), `zlib`, `libpng`, `glfw3`, `EGL`/`GL`/`GLEW`, and `iconv` (verified building `axil` across all 7 native targets in 2.0s).
- [x] **5.2 Single-pass local DAG compiler driver (`bark build`)**
  - Implemented `bark build` inside Bark: builds from clean `git archive` export across targets in parallel, generates target POSIX `sh` `zig cc` wrappers (OpenBSD `ld.lld` linking, Win64 `EXPORTS` `.def` + `.lib`/`.dll.a` + sysroot dep-DLL staging), stages per-repo `DESTDIR`, promotes wave outputs into `~/.cache/ttypt-sysroot/<target>/usr/local` via `--stage-sysroot`, and verifies every emitted binary via `file -b`.
  - Emits one portable `x86_64-linux-gnu.2.17` build per repo shared by `deb`, `rpm`, `pacman`, `node-linux-x64`, and `bark-open`.
- [x] **5.3 Proof-of-concept & parity gate (Waves 0 → 2)**
  - Passed **28/28** builds (`libstele`, `libbud`, `libcorm`, `libxylem` × all 7 native targets) in **14 seconds total wall-clock** with zero Docker and zero remote compiles.
  - Verified ELF/PE32+/Mach-O headers, `GLIBC <= 2.17` symbol floor, Windows `bud.lib` exports (`bud_app_set_state`, `bud_patch_attr`, `bud_patch_text`), native Linux `stele_port_test` execution, live OpenBSD 7.8 execution of cross-compiled `cx` on `tty.pt`, and automated regression suite `tests/test_bark_zig_build.sh` in Bark `make test`.
- [x] **5.4 Zero-root onboarding & local mobile cross-compilation in Bark (`bark doctor --setup`, Android & iOS)** *(verified via `tests/test_bark_mobile_local.sh`)*
  - **One-command onboarding (`bark doctor --setup`)**: Zero-root, idempotent bootstrap installing pinned Zig `0.13.0` (`~/.local/zig`) and initializing `bark sysroot`, plus opt-in `--install-android-ndk` (SHA-256 verified Linux Android NDK r27c into `~/.local/android-ndk`, auto-discovered without manual `ANDROID_NDK_HOME`) and optional `--install-android-sdk` (JDK/build-tools for full `.apk`/`.aab` app builds).
  - **Android targets (`aarch64-android`, `x86_64-android`, API 24)**: First-class targets in `bark sysroot` + `bark build` emitting static `.a` archives + relocatable `.pc` files (`prefix=${pcfiledir}/../..`) 100% locally on Linux with zero Docker.
  - **iOS targets (`aarch64-ios`, `aarch64-ios-sim`, `x86_64-ios-sim`)**: Auto-enabled in `bark sysroot` + `bark build` whenever cached `iPhoneOS.sdk` + `iPhoneSimulator.sdk` (`~/.cache/ttypt-sysroot/ios-sdk/`) or native macOS Xcode SDK are present; graceful fallback otherwise.
- [x] **5.5 Full 52-repo cutover & Docker build retirement**
  - Cut `~/ci/bin/ttypt-pkg-build` and `~/ci/bin/ttypt-release` over to Bark (`bark build` + `bark dist`) across all 52 public repos and migrated all 27 remaining legacy `all-in-one.yml` workflows to the thin Apple-signing-only `macos-sign.yml@main` workflow (`0` legacy workflows remaining).
  - Validated **45/45** package-publishing repos across Waves 0 → 12 (+ 7 docs-only repos confirmed) end-to-end in **~3.5 minutes** total wall-clock with zero Docker, zero remote OpenBSD compiles, and zero macOS runner waits; fixed `axil-nd/include/nd/xy.h` (`strlcpy`/`strlcat` shim for `glibc < 2.38`) and added missing sysroot stubs (`X11`, `GLU`, `glew32`, macOS `OpenGL/` + framework `.tbd`s + `libiconv.tbd` + `util.h`, Windows `pcre2posix`, Linux `crypt.h`/`libcrypt`) in `bark-sysroot`.
  - Retaining `TTYPT_LEGACY_DOCKER=1` temporarily as an opt-in fallback until the first live publish run, then retiring `~/ci/docker/*`.

---

### Phase 6 — Host-Native Containerless Packaging & Thin Real-OS Signing Tail
*Target: wrap every `zig cc` staged `DESTDIR` into native OS packages right on Linux in ~100–200 ms per format, restricting real target OS hosts strictly to signing/packaging steps that genuinely require them.*

- [x] **6.1 Unified containerless Linux/Windows emitters under Bark (`bark-dist` + `~/ci/bin/ttypt-pkg-build`)**
  - [x] Implemented inside `bark dist` (verified via `tests/test_bark_dist_containerless.sh` with zero Docker): `--destdir` / `--destdir-dir` library & CLI staging, `.deb` + multi-arch APT repo, native zero-dependency Python RPM v3.0 + `repodata/repomd.xml` (zero `rpmbuild`/Docker), `.pkg.tar.zst` + native `.db.tar.gz`/`.files.tar.gz` (zero `repo-add`/Docker), `.apk` + `--apk-key` RSA signing + `APKINDEX.tar.gz`, `win64` `.zip` + `winget`/Scoop, `brew` `.rb`, and `npm`.
  - [x] Wired `~/ci/bin/ttypt-pkg-build` to delegate `deb`, `apk`, `rpm`, `pacman`, `winget`, and `node-arm64` packaging to `bark build` + `bark dist --destdir-dir` with shared `flock`-serialized per-target builds.
- [x] **6.2 Local OpenBSD `.tgz` packaging (zero compilation on `tty.pt`)**
  - [x] Implemented inside `bark dist` (`openbsd` format): emits `+CONTENTS` (`@name`, `@version 12`, `@arch amd64`, `@cwd /usr/local`, `@depend`, `@bin`/`@man`, `@sha`, `@size`, `@ts`), `+DESC`, gzipped `.tgz`, and `openbsd/amd64/index.txt` directly on Linux from the `x86_64-openbsd` staged `DESTDIR`.
  - [x] Cut `~/ci/bin/ttypt-pkg-build` OpenBSD path over to `bark build` + `bark dist --os openbsd`, paired with `ttypt-pkg-publish`'s existing thin `doas /usr/local/sbin/ci-sign-pkg` + `ci-sign-repo` tail on `tty.pt` (zero compilation on `tty.pt`).
- [x] **6.3 Local mobile packaging (`android-lib`, `ios-lib`) & App-as-Lib `.ipa`/`.apk` tail**
  - [x] Implemented inside Bark (`tests/test_bark_mobile_local.sh`): `bark dist android-lib` (`<name>-<ver>-android-{arm64-v8a,x86_64}.tar.gz` with relocatable `.pc`), `bark dist ios-lib` (per-slice `.tar.gz` + Linux `llvm-lipo` universal `.xcframework.zip`), and `bark mobile {android,ios} --build-app-lib` / `--prebuilt-app-lib` decoupling C app compilation from the thin native shell/signing tail.
  - [x] Wired `~/ci/bin/ttypt-pkg-build` `android-lib` and `ios-lib` (when cached iOS SDK is present) paths to `bark build` + `bark dist`.
  - [x] **Unified developer-facing Bark CLI ergonomics** (`tests/test_bark_unified_cli.sh`): streamlined 8-command front door (`setup`, `init`, `run`, `build`, `pack`, `dist`, `publish`, `doctor`; plumbing tucked under `bark help --all`), bare `bark build` / `bark pack` / `bark dist` default to all available targets (or `package.json` `bark.targets`, with `host` for single-host and `--strict` for CI), auto-preparing missing sysroots on first use with `WOOF!` banners.
  - [x] **Acyclic 4-layer `mk/` + `libstele` + universal `npm` (Node N-API + WASM) support** (`tests/test_bark_mk_and_npm.sh`):
    - **Layer 0 (zero C deps)**: portable Make rules (`portable.mk`, `include.mk`, `iso.mk`, `cx.mk`, `glfw.mk`, `service.mk`, `wasm-audit.sh`) now live in Bark (`make install-mk`) and publish as standalone zero-dep public package `ttypt-mk` (`tar.gz`, `deb`, `rpm`, `pacman`, `apk`, OpenBSD `tgz`); `bark build` auto-injects Bark's bundled `mk/` without requiring pre-installed `libstele`.
    - **Layer 1 (Wave 0 C runtime + WASM substrate)**: `libstele` drops `mk/`, moves `wasm_alloc_shim.c` to `wasm/`, and exposes `wasm_includedir` + `wasm_alloc_shim` via `stele.pc` (`share/stele/`), eliminating the circular build-system dependency.
    - **Unified multi-platform `npm` packaging**: `bark sysroot ensure-node-headers` caches verified `node-api-headers` + Zig-generated Win64 import libs (`libnode_api.a`, `libnode_js.a`); `bark build` cross-compiles `npm/native/*_napi.c` for all 6 Node targets (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `win32-x64`, `darwin-arm64`, `darwin-x64`) with bundled shared libs + sibling-first `DT_RPATH` + live host `dlopen` check, builds `WASM_SRCS` via WASI clang, and `bark pack` / `bark dist` pack everything into a single universal `npm` `.tgz`.
- [x] **6.4 Thin macOS packaging/signing boundary**
  - `build_brew_bark()` in `~/ci/bin/ttypt-pkg-build` emits both `arm64` and `x86_64` Homebrew `.tar.gz` + `.rb` formulas and both `node-darwin-{arm64,x64}` prebuilds directly on Linux from `zig cc` Mach-O outputs, and `ttypt-release` routes inline `brew`/`ios-lib` locally when neither `--mac-host` nor `--trigger-mac` is set so universal `npm` packaging completes in one pass.
  - All 43 C package repos now use the thin `macos-sign.yml@main` workflow reserving GitHub Actions macOS runners solely for optional Apple Developer ID signing/notarization — zero C compilation on macOS runners.
- [ ] **6.5 Single-shot batched publish**
  - Upload all wave artifacts and update all repo indexes (`deb`, `rpm`, `pacman`, `apk`, `openbsd`, `winget`, `bark-open`, `npm`, `tap.git`, `releases`) in one batched multiplexed SSH sync.

---

### Phase 7 — Zero-AI Operational Polish (`make release` & `make deploy`)
*Target: make `make release` and `make deploy` 100% unattended, self-healing, and decoupled — closing every operational gap observed during Phase 4.*

- [ ] **7.1 Decouple `make release` from `make deploy` (`Makefile`, deploy preflight)**
  - Add a dedicated `make release` target (`release-wave.sh bump --apply` → `release-preflight.sh` → `release-wave.sh advance --from 0 --to 12 --apply` → commit & push `site` submodule pointers) strictly separated from live server cutover (`make deploy`).
  - Add a 1-second local submodule reachability pre-check to `make deploy` so unpushed submodule commits fail locally before any bundle upload.
- [x] **7.2 Build strictly from `git archive <tag>` (`~/ci/bin/ttypt-pkg-build`)**
  - Export every release tag via `git archive` so untracked local artifacts (e.g., 76 MB `art/` trees) or uncommitted dev HEADs can never pollute a package.
- [x] **7.3 Fast-path pure-wrapper npm packages (`~/ci/bin/ttypt-pkg-build`)**
  - In `build_npm_local()`, skip `npm install` before `npm pack` whenever `package.json` has no `build`/`build:wasm` script and `run_tests=false` (eliminating stalls on `pi-mm`).
- [ ] **7.4 Automatic network retry & `--resume` (`scripts/release-wave.sh`, `~/ci/bin/ttypt-pkg-build`)**
  - Add 3× exponential-backoff retries on transient SSH/HTTPS/mirror/GHA failures and `--resume` to skip already-live formats/tags.
- [ ] **7.5 Preflight disk check & monorepo test parity (`scripts/release-preflight.sh`, `nd-world`)**
  - Fail fast in `release-preflight.sh` when free disk space on `/` is below 10 GiB.
  - Add the 3 missing biome backdrops (`alpine meadow`, `mediterranean`, `wetland`) in `nd-world/art/biome/` matching `nd-biome/data/biomes.dsv` so `axil-nd/test.sh` passes without `--skip-test`.
- [ ] **7.6 Delta-synced deploy bundle (`make deploy`)**
  - Replace full 82 MB `scp` bundle uploads (~5 min on asymmetric uplinks) with `rsync -az` / content-addressed delta sync (~10–20 seconds).

---

### Phase 8 — End-to-End OS Trust & Server TLS Hardening *(Deferred — Post-Cutover)*
*Target: eliminate OS Gatekeeper/SmartScreen warnings and fix external macOS TLS handshakes.*

- [ ] **8.1 Windows Authenticode signing (`winget` + `win32-x64/*.node` + protected Bark binaries)**
  - Provision **Azure Trusted Signing** (or cloud HSM / SignPath.io) and sign PE binaries (`.exe`, `.dll`, `*.node`) and `.msix` directly from Linux using `osslsigncode` / `jsign` with RFC 3161 timestamping; verify signatures before upload.
- [ ] **8.2 Apple Developer ID & notarization**
  - Provision `APPLE_CODESIGN_IDENTITY`, P12 certificate, and `notarytool` credentials and sign/notarize macOS Mach-O binaries (via Linux `rcodesign` where supported, or thin signing-only macOS runner) so Gatekeeper trusts downloaded binaries out of the box.
- [ ] **8.3 Server TLS upgrade (`tty.pt`)**
  - Upgrade `tty.pt` from OpenBSD 7.8 (LibreSSL 4.2.0) to OpenBSD 7.9/8.0 + `syspatch` so external macOS Homebrew clients (OpenSSL 4.1+ advertising 39 TLS 1.3 `signature_algorithms`) do not hit LibreSSL 4.2.0's 32-entry cap.

---

## 5. Expected Timeline Impact

| Stage | v1 Baseline (Docker × 52) | After Phases 2–3 (Cached Containers) | After Phases 5–6 (`zig cc` + Containerless Bark) |
|---|---:|---:|---:|
| Repo re-indexes | 172 (~18–25 min) | ~24–40 (~1–2 min) | **1 batched sync (<20s)** |
| `node-arm64` builds (~18 addons) | ~6–8 min (QEMU) | <30s (cross container) | **<15s (`zig cc`)** |
| OpenBSD builds (52 repos) | ~25–40 min (remote `tty.pt`) | ~25–40 min (remote `tty.pt`) | **<30s local `zig cc` + `.tgz` (0 compile on `tty.pt`)** |
| macOS builds (52 repos) | ~45–90 min (GitHub Actions) | ~45–90 min (async GHA) | **<45s local `zig cc` Mach-O (signing-only tail)** |
| Android & iOS (`*-lib` + mobile apps) | Docker NDK + macOS GHA C compile | Docker NDK + async GHA | **100% local Android; local iOS `*-lib` & App-as-Lib (~5s macOS `.ipa` shell/sign tail)** |
| Full 52-repo rebuild (all targets) | ~2–6 hrs | ~45–90 min (incl. Apple/BSD) | **~3–5 min (100% local Linux compile)** |
| Incremental release (1–2 repos) | ~5–15 min | ~2–4 min | **~15–30 sec** |
| `make deploy` (site cutover) | ~6 min | ~6 min | **~20–40 sec *(P7.6)*** |
| Docker disk footprint | 40–60 GB | 20–40 GB | **0 GB** |
