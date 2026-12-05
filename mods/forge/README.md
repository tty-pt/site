# `mods/forge` — Self-Hosted Git Transport & Auth (Phase 1)

Pure-C, zero-CI Git hosting for `tty.pt`:

- **Smart HTTP** via `axil` reverse proxy (`mods/forge/forge.so`) → privilege-separated `forge-git-worker` over `AF_UNIX` → `git-http-backend`.
- **SSH** via OpenBSD `sshd` `AuthorizedKeysCommand` (`ttypt-ssh-keys`) + forced command (`ttypt-git-shell`).
- **Credentials** managed in `mods/auth` (`/auth/keys` for SSH public keys, `/auth/tokens` for SHA-256 hashed scoped PATs) using `mods/auth/auth_cred.{h,c}` (`0600` files, atomic writes).
- **Fail-closed ACLs** in `mods/forge/forge_acl.{h,c}` reading `$GIT_DIR/ttypt-meta`. Missing or malformed metadata defaults to private/deny.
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
