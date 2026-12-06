# WASM, Web HAL & `.cx` Reactive UI Hub (`docs/wasm/`)

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `external/libstele/**`, `external/libbud/**`, `external/liblamina/**`, `mods/*/ux/**`, `htdocs/*.{wasm,js}` · **Owner of:** Canonical index of pure-C isomorphic WASM, Web HAL, shared memory, `.cx` UI, and Node/WASM adapter docs

---

## 1. Canonical Reference (`ACTIVE`)

| Document | Owner of |
|---|---|
| [`WEB_HAL_SPECIFICATION.md`](WEB_HAL_SPECIFICATION.md) | Web Hardware Abstraction Layer: C/WASM host boundary, capability bridges (`*-cap.js`), 60fps loop & dual-compile contract |
| [`WASM_SHARED_MEMORY_ARCHITECTURE.md`](WASM_SHARED_MEMORY_ARCHITECTURE.md) | Unified unbounded shared-memory WebAssembly architecture (`libstele` + workers) |
| [`MONOREPO_UNIFIED_WASM_KERNEL.md`](MONOREPO_UNIFIED_WASM_KERNEL.md) | Unified single-instantiation WASM kernel architecture (`htdocs/site.wasm` + `libstele`) |
| [`CX_NATIVE_REACTIVE_UI_SPEC.md`](CX_NATIVE_REACTIVE_UI_SPEC.md) | `.cx` native reactive UI syntax, `bud_reconcile`, `cx` transpiler & `cx-lsp` |
| [`COLOCATED_NODE_WASM_ADAPTERS.md`](COLOCATED_NODE_WASM_ADAPTERS.md) | Colocated Node.js N-API and WebAssembly adapters across `external/*/npm/` |

---

## 2. Archive & Future

| Document | Status | Notes |
|---|---|---|
| [`archive/wasm/WEB_HAL_IMPLEMENTATION_PLAN.md`](../archive/wasm/WEB_HAL_IMPLEMENTATION_PLAN.md) | `COMPLETED` | Web HAL rollout roadmap — capability bridges, `stele-client.js`, and unified WASM substrate shipped |
| [`archive/wasm/NEXT_GEN_WASM_ARCHITECTURAL_PLAN.md`](../archive/wasm/NEXT_GEN_WASM_ARCHITECTURAL_PLAN.md) | `COMPLETED` | Colocated capability bridges & `libcorm`/`libxylem` WASM adapters shipped |
| [`future/cx.md`](../future/cx.md) | `DRAFT` | Exploratory future `.cx` language design notes |
