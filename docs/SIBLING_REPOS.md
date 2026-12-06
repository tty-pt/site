# Sibling Repositories & External Services

> **Status:** `ACTIVE`
> **Updated:** `2026-12-06` · **Scope:** `external/axil-nd`, `.business/axil-auren`, `.business/axil-resume-search` · **Owner of:** Build, run, and integration guides for `axil-nd` and optional auxiliary services

This document contains operational, build, and test guides for sibling repositories and services that integrate with or run alongside this site.

---

## axil-nd (in-tree submodule `external/axil-nd`) — build, run & test

In-tree submodule **`external/axil-nd`** (historically developed as sibling `~/axil-nd` alongside `~/nd/ND_PORT.md`, now consolidated into `external/axil-nd/`): NeverDark MUCK engine as a generic axil module
(`libaxil-nd.so`). Builds via root `make axil-nd-lib` or locally against the **system-installed**
axil/corm/xylem (`/usr/bin/axil`, headers `/usr/include/ttypt`, libs
`/lib`+`/usr/lib` or `PREFIX="$HOME/.local"`).

```sh
make -C external/axil-nd   # builds lib/libaxil-nd.so (+ lib/axil-nd.so SONAME link)
(cd external/axil-nd && ./test.sh)   # RUN the suite (`make test` only bakes the `test` artifact — it does NOT run it)
```

Run manually (module loader appends `.so`, so pass the SONAME path):

```sh
( cd external/axil-nd && LD_LIBRARY_PATH=$PWD/lib axil -d -A -p 28000 -m "$PWD/lib/axil-nd" & )
```

Known issues:
- `test.sh` flakes ~1 in 4 (`FAIL: no 101 in response` — real connection gets
  `HTTP/1.1 200 OK`+COOP instead of 101); compare against `external/axil-tty/test.sh` (identical structure) when diagnosing.
- `make` prints `find: './htdocs': No such file or directory` — harmless
  (htdocs/ is gitignored/absent, same as `external/axil-tty`).
- After debug sessions run `pgrep -x axil` to catch stray axil daemons left
  on fixed ports.

Key axil wiring (verified from axil source): `on_axil_connect` fires ONLY on
WS upgrade; raw TCP accepts use the weak `axil_accept` hook; returning <0
from `on_axil_parse` skips `cmd_parse` (which routes HTTP methods, so it must
pass through for HTTP/WS-upgrade requests).

---

## axil-auren (local LLM inference engine — proprietary free-to-use)

Local LLM inference, OpenAI-compatible streaming chat, and dense vector embeddings engine
running on port 4242 (`libaxil-auren.so`). `axil-auren` moved to private proprietary
distribution after historical public release `v1.6.6` while remaining **free to use** as
an authorized binary service. Full guide and Pi agent setup in `docs/ai/LOCAL_LLM.md`.
To build custom semantic and hybrid search engines with `axil-auren`, `libsepal`, and `liblemma`, see `docs/ai/SEMANTIC_SEARCH.md`.

---

## axil-resume-search (PDF resume ingestion & job semantic search — proprietary)

Pure-C Axil service module providing `POST /resume` (PDF upload via multipart/raw/JSON, `pdftotext` extraction, file persistence in `uploads/`, vector generation via `axil-auren` on port 4242, persistent vector storage in `libsepal`, lexical indexing in `liblemma`, metadata in `libcorm`), `GET /candidates` (candidate semantic and hybrid matching against job opportunity descriptions), `GET /resume/file` (PDF file download), and an interactive browser UI form at `GET /`.

`axil-resume-search` is maintained in a private proprietary repository (`tty-pt/axil-resume-search`, mounted inside `.business/axil-resume-search` under `BUL-1.0`). When checked out inside `.business/`:

```sh
# Build via .business/Makefile:
make -C .business axil-resume-search

# Turnkey launcher (runs on :8092 by default):
./.business/axil-resume-search/run.sh
```
