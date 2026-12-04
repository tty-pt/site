# lib/bud-lamina — Native WebSocket Transport Helper

Static C helper library (`libbud-lamina.a`) providing native RFC 6455 WebSocket + optional OpenSSL TLS (`AXIL_WS_TLS`) transport implementing the `AXIL_WS_NATIVE` declarations in `<ttypt/axil-ws.h>` for `apps/nd-native`.

*(The native CSS/UI layout and rendering host lives in Bark `<bark/view.h>` / `libbark`.)*

## Components

- **`axil_ws_native.h` / `axil_ws_native.c`** — Native RFC 6455 WebSocket + optional OpenSSL TLS (`AXIL_WS_TLS`) client implementing `<ttypt/axil-ws.h>`.
- **`test_ws_native.c`** — Unit tests for frame encoding/decoding and native WebSocket transport.

## Build & Test

```sh
make -C lib/bud-lamina
make -C lib/bud-lamina test
```
