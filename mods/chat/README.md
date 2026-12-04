# chat — Browser LLM Inference Chat

Interactive in-browser LLM chat powered by Auren WebGPU / WebAssembly and pure-C isomorphic UI rendering.

## Overview

The `chat` module serves the `/chat` browser inference chat page. It renders an initial SSR view via `libbud` (`chat_ui_render_view`) and progressively hydrates in the browser via the unified `htdocs/site.wasm` bundle (or standalone `htdocs/chat.wasm`, built from `ux/chat_fe.c` + `ux/chat_ui.cx`) and `/chat-client.js` to run local quantized instruction models (defaulting to `smollm2-135m-instruct`) directly in the browser with WebGPU acceleration and model cache state tracking.

## SSR Routes

| Method | Route | Description |
|--------|-------|-------------|
| `GET` | `/chat` | Render the in-browser LLM chat interface |
| `GET` | `/chat/` | `301 Moved Permanently` redirect to `/chat` |

## Architecture & Files

- `chat.c` — Axil HTTP route handler (`/chat`, `/chat/`) and `xy_install()` entrypoint.
- `chat-types.h` — Shared state structure (`chat_state_t`: model selection, status, WebGPU availability, cache progress, streaming state, and message history).
- `ux/chat_ui.cx` / `ux/chat_ui.h` — Pure-C `.cx` isomorphic `libbud` component tree compiled into `chat.so` (native SSR) and bundled into `htdocs/site.wasm` (client hydration).
- `ux/chat_fe.c` — Browser WASM frontend controller (`STL_WASM_MODULE`) managing prompt submission, streaming token updates, and status transitions.

## Dependencies

- `mods/common/common` — Shared page shell (`site_ui_respond_page`), layout, and chrome integration.
- `libbud` — Isomorphic SSR + WASM VDOM rendering.

## Building & Testing

```sh
make -C mods/chat
make test-mod MOD=chat
```
