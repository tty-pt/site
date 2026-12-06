#!/bin/sh
# scripts/check-release-dag.sh — Validate scripts/release-dag.tsv against .gitmodules,
# CI workflow deps:, and Makefile LDLIBS-* so the DAG can never drift or invert.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
DAG="$ROOT/scripts/release-dag.tsv"

python3 - "$ROOT" "$DAG" <<'PY'
import glob, os, re, subprocess, sys

root, dag_path = sys.argv[1], sys.argv[2]
if not os.path.isfile(dag_path):
    print(f"FAIL: missing {dag_path}", file=sys.stderr)
    sys.exit(1)

entries = {} # path -> (wave, repo, flags)
by_repo = {}
errors = []

with open(dag_path) as f:
    for lineno, raw in enumerate(f, 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 4:
            errors.append(f"{dag_path}:{lineno}: expected 4 tab-separated columns, got {len(parts)}")
            continue
        w_str, repo, path, flags_str = parts
        flags = set(t for t in flags_str.split(",") if t)
        if w_str == "-":
            wave = None
        else:
            try:
                wave = int(w_str)
            except ValueError:
                errors.append(f"{dag_path}:{lineno}: invalid wave '{w_str}'")
                continue
        if path in entries:
            errors.append(f"{dag_path}:{lineno}: duplicate path '{path}'")
        if repo in by_repo:
            errors.append(f"{dag_path}:{lineno}: duplicate repo '{repo}'")
        entries[path] = (wave, repo, flags)
        by_repo[repo] = (wave, path, flags)

# 1. Exact 1-to-1 coverage with public submodules in .gitmodules
gm_out = subprocess.check_output(
    ["git", "-C", root, "config", "--file", ".gitmodules", "--get-regexp", r"^submodule\..*\.path$"],
    text=True,
)
public_subs = set(
    line.split()[1] for line in gm_out.strip().splitlines()
    if line.strip() and line.split()[1] != ".business"
)
dag_subs = set(p for p in entries if p != ".")

missing = sorted(public_subs - dag_subs)
extra = sorted(dag_subs - public_subs)
for p in missing:
    errors.append(f"submodule in .gitmodules missing from release-dag.tsv: {p}")
for p in extra:
    errors.append(f"entry in release-dag.tsv not found in .gitmodules: {p}")

# 2. Verify no private .business paths appear in public release-dag.tsv
for p in entries:
    if p == ".business" or p.startswith(".business/"):
        errors.append(f"private path forbidden in public release-dag.tsv: {p}")

# 3. Verify DAG monotonicity against CI workflow deps: and Makefile LDLIBS-*
lib_to_repo = {}
for repo in by_repo:
    lib_to_repo[repo] = repo
    if repo.startswith("lib"):
        lib_to_repo[repo[3:]] = repo

for repo, (wave, path, flags) in sorted(by_repo.items()):
    if wave is None or path == ".":
        continue
    d = os.path.join(root, path)
    if not os.path.isdir(d):
        continue
    deps = set()
    for wf in glob.glob(os.path.join(d, ".github", "workflows", "*.yml")):
        txt = open(wf).read()
        for m in re.finditer(r"^\s*deps:\s*['\"]?([^'\"\n#]+)", txt, re.M):
            for tok in re.split(r"[,\s]+", m.group(1).strip()):
                if tok in by_repo:
                    deps.add(tok)
    pkg_env = os.path.join(d, ".ttypt-pkg.env")
    if os.path.isfile(pkg_env):
        txt = open(pkg_env).read()
        for m in re.finditer(r"^\s*(?:PKG_)?deps(?:_[a-z]+)?\s*=\s*['\"]?([^'\"\n#]+)", txt, re.M | re.I):
            for tok in re.split(r"[,\s]+", m.group(1).strip()):
                if tok in by_repo:
                    deps.add(tok)
    for pj in (os.path.join(d, "package.json"), os.path.join(d, "npm", "package.json")):
        if os.path.isfile(pj):
            try:
                import json as _json
                pdata = _json.load(open(pj))
                bark = pdata.get("bark")
                if isinstance(bark, dict):
                    bdeps = bark.get("deps") or bark.get("depends") or []
                    if isinstance(bdeps, str):
                        bdeps = re.split(r"[,\s]+", bdeps.strip())
                    for tok in bdeps:
                        if tok in by_repo:
                            deps.add(tok)
                for dep_key in pdata.get("dependencies", {}) or {}:
                    if dep_key.startswith("@tty-pt/"):
                        short = dep_key[len("@tty-pt/"):]
                        if short in lib_to_repo:
                            deps.add(lib_to_repo[short])
            except Exception:
                pass
    mk = os.path.join(d, "Makefile")
    if os.path.isfile(mk):
        txt = open(mk).read()
        for m in re.finditer(r"^LDLIBS-[^:=\n]+[:?]?=\s*(.*)$", txt, re.M):
            for tok in m.group(1).split():
                if tok.startswith("-l"):
                    name = tok[2:]
                    if name in lib_to_repo:
                        deps.add(lib_to_repo[name])
    deps.discard(repo)
    for dep in sorted(deps):
        dep_wave = by_repo[dep][0]
        if dep_wave is not None and dep_wave >= wave:
            errors.append(
                f"wave inversion: {repo} (wave {wave}) depends on {dep} (wave {dep_wave})"
            )

if errors:
    for e in errors:
        print(f"FAIL: {e}", file=sys.stderr)
    sys.exit(1)

active = sum(1 for w, _, _ in entries.values() if w is not None)
archived = sum(1 for w, _, _ in entries.values() if w is None)
max_w = max(w for w, _, _ in entries.values() if w is not None)
print(f"check-release-dag PASS: {len(dag_subs)} public submodules + root ({active} active across waves 0..{max_w}, {archived} archived), 0 inversions")
PY
