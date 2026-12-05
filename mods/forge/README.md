# `mods/forge` — Self-Hosted Git Forge (Phases 1–3)

Pure-C, zero-CI Git hosting, web code browser, issues, forks, and pull requests for `tty.pt`:

- **Smart HTTP** via `axil` reverse proxy (`mods/forge/forge.so`) → privilege-separated `forge-git-worker` over `AF_UNIX` → `git-http-backend`.
- **SSH** via OpenBSD `sshd` `AuthorizedKeysCommand` (`ttypt-ssh-keys`) + forced command (`ttypt-git-shell`).
- **Credentials** managed in `mods/auth` (`/auth/keys` for SSH public keys, `/auth/tokens` for SHA-256 hashed scoped PATs) using `mods/auth/auth_cred.{h,c}` (`0600` files, atomic writes).
- **Fail-closed ACLs** in `mods/forge/forge_acl.{h,c}` reading `$GIT_DIR/ttypt-meta`. Missing or malformed metadata defaults to private/deny.
- **Web Code Browser (Phase 2)** in `mods/forge/forge_git.{h,c}`, `mods/forge/forge_hl.{h,c}`, and `mods/forge/ux/forge_views.cx`:
  - `/git`, `/git/:org`, `/git/:org/:repo` (repository index & overview with rendered README)
  - `/git/:org/:repo/tree/:ref[/*]`, `/blob/:ref/*` (pure-C syntax highlighter for C/`.cx`/Makefile/sh/JS/CSS/Markdown/GLSL + line anchors), `/raw/:ref/*`
  - `/git/:org/:repo/commits[/:ref]`, `/commit/:sha` (colored unified diff), `/compare/:base..:head`, `/refs`
  - `/git/:org/:repo/archive/:ref.tar.gz` (byte-for-byte deterministic `git archive` + `gzip -n`) and `/releases` (tags, tarballs, `SHA256SUMS`, OS/npm/Bark links)
  - Integrated with `/software/:id` ("Browse Code" & "Releases" buttons when a public repo exists in `var/git/tty-pt/<id>.git`).
- **Issues, Forks & Pull Requests (Phase 3)** in `mods/forge/forge_collab.{h,c}` and `mods/forge/ux/forge_collab_views.cx`:
  - Issues (`/git/:org/:repo/issues`, `/issues/new`, `/issues/:id`, `/issues/:id/comment`, `/issues/:id/state`) with Markdown rendering, labels, assignees, open/close toggles, and `?q=&state=&label=` search.
  - Zero-bloat bare user forks (`POST /git/:org/:repo/fork` via `git clone --bare --shared` sharing upstream objects via `objects/info/alternates`, bounded by `FORGE_MAX_USER_FORKS=25` and `receive.maxInputSize=64m`).
  - Pull Requests (`/git/:org/:repo/pulls`, `/pulls/new`, `/pulls/patch`, `/pulls/:id`, `/pulls/:id/comment`, `/pulls/:id/merge`, `/pulls/:id/state`): cross-fork/same-repo branch PRs stored under `refs/pulls/<n>/head`, direct `git format-patch` submissions (zero fork required), in-memory `git merge-tree --write-tree` mergeability & conflict detection, colored unified diff viewer, file+line review comments (`comment`/`approve`/`request_changes`), and bare-repo Merge/Squash (`git commit-tree` + CAS `git update-ref`).
  - State stored under `var/forge/state` (`TTYPT_FORGE_STATE_DIR` override) with CSRF validation on every POST and write-ACL enforcement on merge.
- **Zero CI / Zero builds on `tty.pt`:** `hooks/post-receive` only syncs public docs (`README.md`, `docs/*.md`, `man/*`) through a leak gate and optionally pushes a one-way public mirror.

## Build & Test

```sh
make -C mods/forge
make -C mods/forge test
```

Unit tests:

```sh
sh tests/unit/run-auth-cred.sh
sh tests/unit/run-forge-acl.sh
sh tests/unit/run-forge-git.sh
sh tests/unit/run-forge-hl.sh
sh tests/unit/run-forge-collab.sh
```

## Provisioning a Repository

Public repository with `/software/<id>` doc auto-sync:

```sh
scripts/forge-init-repo.sh \
  --git-root /var/git \
  --org tty-pt \
  --repo libstele \
  --owner quirinpa \
  --private 0 \
  --software-id libstele
```

Private repository (default `--private 1`, `0700` dir, zero mirroring, zero doc sync):

```sh
scripts/forge-init-repo.sh \
  --git-root /var/git \
  --org tty-pt \
  --repo private-repo \
  --owner quirinpa \
  --private 1 \
  --collaborators alice \
  --readers bob
```

## OpenBSD Production Wiring (`tty.pt`)

### 1. Dedicated `git` system user & directories

```sh
useradd -m -s /sbin/nologin -d /var/git git
install -d -o git -g _axil -m 0750 /var/www/var/forge
install -d -o git -g git   -m 0755 /var/git
install -m 0755 mods/forge/forge-git-worker /usr/local/libexec/ttypt/forge-git-worker
install -m 0755 mods/forge/ttypt-ssh-keys   /usr/local/libexec/ttypt/ttypt-ssh-keys
install -m 0755 mods/forge/ttypt-git-shell  /usr/local/libexec/ttypt/ttypt-git-shell
```

### 2. `/etc/rc.d/forge_git`

```sh
#!/bin/ksh
daemon="/usr/local/libexec/ttypt/forge-git-worker"
daemon_user="git"
daemon_flags="-s /var/www/var/forge/git.sock -g /var/git -a /var/www/var/auth"

. /etc/rc.d/rc.subr

rc_bg=YES
rc_reload=NO

rc_cmd $1
```

Optional environment variables for `forge-git-worker` (inherited by `hooks/post-receive`):

- `TTYPT_SOFTWARE_DIR=/var/www/var/software`
- `TTYPT_LEAK_REGEX='...'` (or put one pattern per line in `/etc/ttypt/leak-regex`)
- `TTYPT_DISABLE_MIRROR=1` (disable all outbound mirror pushes)

### 3. `/etc/ssh/sshd_config`

```sshd_config
Match User git
    AuthorizedKeysCommand /usr/local/libexec/ttypt/ttypt-ssh-keys %f %t %k
    AuthorizedKeysCommandUser _ttypt_auth
    AuthorizedKeysFile none
    AllowAgentForwarding no
    AllowTcpForwarding no
    PermitTTY no
    X11Forwarding no
    PermitTunnel no
```

Notes:
- Configure `TTYPT_AUTH_DIR=/var/www/var/auth` and `TTYPT_GIT_SHELL=/usr/local/libexec/ttypt/ttypt-git-shell` via a thin wrapper script or compile-time defaults if paths differ from `/var/www/var/auth` and `/usr/local/libexec/ttypt/ttypt-git-shell`.
- `ttypt-ssh-keys` emits:
  `command="<shell> <user>",no-port-forwarding,no-X11-forwarding,no-agent-forwarding,no-pty <type> <base64>`
- `axil` loads `mods/forge/forge.so` and proxies `/git/*` to `unix:var/forge/git.sock` (override with `FORGE_GIT_SOCK` or `FORGE_GIT_HOST`/`FORGE_GIT_PORT`).
