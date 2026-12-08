# CI Automation & Universal C Distribution via NPM

> **Status:** `PARTIAL` (see `docs/release/RELEASE_EXECUTION_STRATEGY.md` for current sovereign `tty.pt` release pipeline)
> **Updated:** `2026-12-06` · **Scope:** `external/*/npm/**`, `scripts/release-*.sh` · **Owner of:** CI automation and universal C library distribution via `@tty-pt/*` NPM packages

## 1. Overview & Vision

The `tty.pt` continuous integration system (`~/ci`) builds, signs, and publishes native packages across operating systems:
- **Debian / Ubuntu** (`.deb` via APT)
- **Alpine Linux** (`.apk` via APK repository)
- **Fedora / RHEL / CentOS** (`.rpm` via YUM/DNF)
- **Arch Linux** (`.pkg.tar.zst` via PACMAN & AUR)
- **macOS** (Homebrew formulas via `tty-pt/homebrew-tap`)
- **OpenBSD** (ports & tarballs)
- **Windows** (MSYS2 / winget)
- **Android** (`arm64-v8a` & `x86_64` static libraries + relocatable `*.pc` at `https://tty.pt/android/<abi>/`)

Now, with colocated `npm/` adapters across our pure-C libraries (`libstele`, `libbud`, `libcorm`, `libjoint`, `libislet`, `libhyle`, `libhyle-bud`, `liblemma`, `libsepal`, `liblamina`, `libxylem`, `libtransp`), we extend this distribution pipeline to **NPM** — published primarily to our self-hosted static registry at **`https://tty.pt/npm/`** and **GitHub Releases** (with `registry.npmjs.org` as an optional, non-blocking mirror so no third-party registry can ever hold a release hostage).

NPM serves a dual role:
1. **JavaScript / TypeScript Runtime**: Delivering native Node-API addons and precompiled WebAssembly reactors for Node.js, Next.js, and browser applications.
2. **Universal C Header & Library Distribution**: Allowing C and C++ developers to install libraries (`npm config set @tty-pt:registry https://tty.pt/npm/ && npm install @tty-pt/corm`) and compile against headers in `node_modules/@tty-pt/corm/include` with **zero system privileges, zero OS fragmentation, and deterministic SemVer version locking**.

---

## 2. CI Pipeline Integration (`~/ci`)

### 2.1 Reusable Workflows: `all-in-one.yml` + `npm.yml`

In `~/ci`, `all-in-one.yml` automatically detects whether a repository houses `npm/package.json` (or a non-private root `package.json`), collects per-platform native addon prebuilds (`linux-x64`, `linux-arm64`, `linux-x64-musl`, `darwin-arm64`, `darwin-x64`, `win32-x64`) from the OS package jobs, and delegates to the shared reusable workflow `tty-pt/ci/.github/workflows/npm.yml@main`:

1. **`pack`**: Assembles all native prebuilds, builds the portable WebAssembly backend (`npm run build:wasm`), runs `npm test`, and packs **one** verified `.tgz` tarball.
2. **`verify`**: Installs that exact `.tgz` into a clean project across Linux (`x64`, `arm64`, Alpine `musl`), macOS (`x64`; `darwin-arm64` is already `process.dlopen()`-verified during `package (brew, arm64)`), and Windows (`x64`), verifying native addon loading and WASM fallback.
3. **`publish` (tags `v*` only)**:
   - **GitHub Releases**: Attaches the verified `.tgz` directly to the tag's GitHub Release (`gh release upload --clobber`).
   - **Self-Hosted Static Registry (`https://tty.pt/npm/`)**: Publishes via `scripts/publish-npm-static.sh` + `scripts/update-npm-packument.mjs` over SSH under an atomic `publish.lock` — packuments at `/var/www/htdocs/npm/@scope/name` (served for `/npm/@scope%2fname` via `axil`'s native `%2f` decoding) and tarballs at `/var/www/htdocs/npm/-/<tgz>` (avoiding POSIX file-vs-directory collisions).
   - **Public Mirror (`registry.npmjs.org`, best-effort)**: If `NPM_TOKEN` is set, mirrors the tarball to `registry.npmjs.org`; failures emit `::warning::` and never fail the release.

Consumers configure the self-hosted registry once (anonymous public read, zero tokens):
```sh
npm config set @tty-pt:registry https://tty.pt/npm/
npm install @tty-pt/stele
```
Or install a release tarball directly from GitHub Releases without any registry:
```sh
npm install https://github.com/tty-pt/libstele/releases/download/v1.8.0/tty-pt-stele-1.8.0.tgz
```

### 2.2 Synchronized Multi-Format Release Matrix

When a version tag (`v1.8.0`) is pushed to a repository (e.g. `github.com/tty-pt/libstele`), GitHub Actions launches a matrix release:

```text
               ┌───────────────────┐
               │  Release Tag v*   │
               └─────────┬─────────┘
                         │
        ┌────────────────┼────────────────┐
        ▼                ▼                ▼
 [OS Native Matrix] [Android Libs]  [NPM Package Pipeline]
   - APT (.deb)      - arm64-v8a      - GitHub Release (.tgz)
   - RPM (.rpm)      - x86_64         - https://tty.pt/npm/
   - APK (.apk)      - relocatable    - registry.npmjs.org (mirror)
   - Brew (macOS)      *.pc + *.a     - Headers + N-API + WASM
   - Pacman (Arch)
   - OpenBSD / Winget
```

---

## 3. Distributing C Headers & Sources via NPM

### 3.1 The NPM C-Package Standard
In every colocated `npm/package.json`, the `"files"` field declares both runtime artifacts and C development assets:

```json
{
  "name": "@tty-pt/corm",
  "version": "0.2.0",
  "main": "dist/index.js",
  "types": "dist/index.d.ts",
  "files": [
    "dist/",
    "include/",
    "corm.pc",
    "README.md",
    "LICENSE"
  ]
}
```

### 3.2 Directory Layout After `npm install`
When a C developer or Node addon author runs `npm install @tty-pt/corm`, their project gains:
```text
my-project/
├── node_modules/
│   └── @tty-pt/
│       ├── corm/
│       │   ├── include/
│       │   │   └── ttypt/
│       │   │       ├── corm.h      <-- Canonical C API
│       │   │       └── cormr.h     <-- Recall Kernel API
│       │   ├── dist/
│       │   │   ├── index.js        <-- TypeScript/JS entry point
│       │   │   └── corm.wasm       <-- Pre-compiled WebAssembly reactor
│       │   └── corm.pc             <-- Pkg-config descriptor
│       ├── joint/
│       │   └── include/ttypt/joint.h
│       └── stele/
│           └── mk/include.mk       <-- Turnkey build system
```

### 3.3 Consuming in Makefiles Without System Installation
A C developer writes their Makefile:
```makefile
# Include tty-pt build helper from node_modules
-include node_modules/@tty-pt/stele/mk/include.mk

# Headers are automatically resolved by include.mk
CFLAGS += -I./node_modules/@tty-pt/corm/include -I./node_modules/@tty-pt/joint/include
LDLIBS += -lcorm -ljoint
```

**Benefits**:
1. **Zero Sudo / Root Access**: Works cleanly in unprivileged Docker containers, restricted enterprise workstations, and serverless environments.
2. **Deterministic Version Pinning**: Versioning is locked via `package-lock.json` or `pnpm-lock.yaml`, preventing system library version mismatch bugs across development machines.
3. **Multi-Language Interop**: A single `npm install` provides both the C development headers and the TypeScript types.

---

## 4. Multi-OS Prebuilt Binary Strategy (Zero-Compiler Node Runtime)

### 4.1 The Platform-Specific Optional Dependencies Model
To eliminate native compilation during `npm install` on end-user machines while maximizing raw C performance, the CI pipeline builds precompiled platform packages using the standard industry pattern (pioneered by `esbuild`, `@swc`, and `sharp`):

- `@tty-pt/corm-linux-x64-gnu`
- `@tty-pt/corm-linux-arm64-gnu`
- `@tty-pt/corm-darwin-arm64` (Apple Silicon)
- `@tty-pt/corm-darwin-x64` (Intel macOS)
- `@tty-pt/corm-win32-x64-msvc`

The root `@tty-pt/corm` package lists these in `optionalDependencies`:
```json
{
  "name": "@tty-pt/corm",
  "optionalDependencies": {
    "@tty-pt/corm-linux-x64-gnu": "0.2.0",
    "@tty-pt/corm-darwin-arm64": "0.2.0"
  }
}
```

When npm installs `@tty-pt/corm` on Ubuntu x86_64, it downloads **only** `@tty-pt/corm-linux-x64-gnu`.

### 4.2 Infallible Runtime Tiering
```typescript
// dist/index.js
let nativeBinding = null;

// Tier 1: Try prebuilt platform package
try {
  nativeBinding = await import(`@tty-pt/corm-${process.platform}-${process.arch}`);
} catch {}

// Tier 2: Try locally compiled build/Release/corm_node.node
if (!nativeBinding) {
  try {
    nativeBinding = require("../build/Release/corm_node.node");
  } catch {}
}

// Tier 3: Infallible WebAssembly Reactor (Browsers, FreeBSD, Edge)
if (!nativeBinding) {
  backend = new WasmBackend("dist/corm.wasm");
}
```

---

## 5. Build System `include.mk` Auto-Discovery

`external/libstele/mk/include.mk` automatically checks for `node_modules/@tty-pt/*/include` in the project tree and appends them to `CFLAGS`:
```makefile
# NPM C-Dependency Auto-Discovery
NPM_TTYPT_INCLUDES := $(wildcard node_modules/@tty-pt/*/include) \
                      $(wildcard ../node_modules/@tty-pt/*/include) \
                      $(wildcard ../../node_modules/@tty-pt/*/include)
ifneq ($(NPM_TTYPT_INCLUDES),)
CFLAGS += $(foreach inc,$(NPM_TTYPT_INCLUDES),-I$(inc))
endif
```
This guarantees that any C project in the monorepo or downstream immediately resolves headers installed via npm.
