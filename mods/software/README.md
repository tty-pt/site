# software — Software Catalog & Documentation Viewer

Declarative software registry, Markdown documentation viewer, and pure-C `man(7)` manual page renderer built on `mods/index`, `libhyle`, and `libhyle-bud`.

## Overview

The `software` module manages software project entries stored in `var/software/{id}/`, providing searchable/filterable catalog listings (`/software`), project overview pages (`/software/{id}` rendering `README.md`), flexible Markdown guides (`/software/{id}/docs/{slug}`), and scoped `man(7)` manual pages (`/software/{id}/man/{page}` + `?raw=1` raw roff download).

Proprietary and open-source libraries use the exact same storage layout and publish pipeline (`scripts/publish-software-docs.sh`); the server only ever holds public documentation artifacts, never source code.

## Routes & Endpoints

| Method | Route | Description |
|--------|-------|-------------|
| `GET` | `/software` | Filterable, sortable software catalog listing |
| `GET` | `/software/{id}` | Software detail view with rendered `README.md` and `docs/` / `man/` links |
| `GET` | `/software/{id}/docs/{slug}` | Markdown guide from `docs/{slug}.md` (normal prose styling) |
| `GET` | `/software/{id}/man/{page}` | Rendered `man(7)` manual page from `man/{page}` with cross-links |
| `GET` | `/software/{id}/man/{page}?raw=1` | Raw `text/plain` roff source (`curl ... \| man -l -`) |
| `GET` / `POST` | `/software/add` | Add a new software entry (authenticated) |
| `GET` / `POST` | `/software/{id}/edit` | Edit software metadata and `README.md` (owner) |
| `POST` | `/software/{id}/delete` | Delete a software entry (owner) |

## Storage Structure

Entries live under `var/software/{id}/` (`store_fs`, one file per metadata field):

```text
var/software/{id}/
  ├── id, title, repo_url, summary, version, license, category, owner
  ├── README.md          # Overview rendered on /software/{id} (markdown.c)
  ├── docs/              # Optional extra Markdown guides (*.md, markdown.c)
  └── man/               # Optional canonical man(7) pages (*.1, *.3, *.7, *.10, man.c)
```

## Architecture & Files

- `software.c` — Module registration (`xy_install`), `index_module_init`, sub-doc directory scanning, and `/man/:page` + `/docs/:doc` handlers.
- `fields.h` — Canonical `hyle_schema_desc_t` (`software_fields`) and `software_doc_entry_t`.
- `markdown.c` / `markdown.h` — Pure-C Markdown-to-HTML renderer for `README.md` and `docs/*.md`.
- `man.c` / `man.h` — Pure-C `man(7)` roff-to-HTML renderer for Doxygen `.3`/`.1` and hand-written man pages, with intra-package cross-linking and full HTML escaping.
- `dict.h` — Internationalization dictionary entries registered via `i18n_register_dict`.
- `ux/detail.cx` — Isomorphic `.cx` / `libbud` views (`software_render_detail_body`, `software_render_man_page`, `software_render_doc_page`).

## Publishing Documentation

```sh
scripts/publish-software-docs.sh \
  --id mylib --title "libmylib" --version 1.0.0 --license Proprietary \
  --src /path/to/mylib --run-doxygen --dest user@host:/var/www/var/software
```

## Building & Testing

```sh
sh tests/unit/run-man-test.sh
sh tests/unit/run-markdown-test.sh
make -C mods/software
make test-mod MOD=software
```
