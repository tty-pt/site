#!/bin/sh
# Fast mechanical documentation hygiene gate (<1s, zero daemons, zero network).
# Checks:
#   1. Zero broken relative markdown links in active public docs (and optional .business/ core docs).
#   2. Every active docs/**/*.md (excluding docs/archive/ and docs/future/) has an H1 and Status: header in lines 1-15.
#   3. Every git-tracked mods/<M>/ directory has a README.md.
#   4. Zero regressions on verified stale targets/paths in core entry docs.
set -eu

REPO_ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$REPO_ROOT"

python3 - << 'EOF'
import glob
import os
import re
import subprocess
import sys

errors = []

def strip_fenced(text: str) -> str:
    return re.sub(r"```.*?```", "", text, flags=re.S)

def active_doc_files():
    out = []
    for root, dirs, files in os.walk("docs"):
        dirs[:] = [d for d in sorted(dirs) if d not in ("archive", "future")]
        for fn in sorted(files):
            if fn.endswith(".md"):
                out.append(os.path.join(root, fn))
    return sorted(out)

# 1. Broken relative markdown links
link_scope = sorted(
    glob.glob("*.md")
    + active_doc_files()
    + glob.glob(".agents/skills/*/SKILL.md")
    + glob.glob("mods/*/README.md")
)

if os.path.isdir(".business") and os.path.isfile(".business/AGENTS.md"):
    link_scope += sorted(
        glob.glob(".business/*.md")
        + glob.glob(".business/docs/*.md")
        + glob.glob(".business/deploy/*.md")
        + glob.glob(".business/finance/*.md")
        + glob.glob(".business/legal/*.md")
    )

link_re = re.compile(r"\[[^\]]*\]\(([^)]+)\)")
for path in link_scope:
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        text = strip_fenced(f.read())
    base = os.path.dirname(path)
    for m in link_re.finditer(text):
        raw = m.group(1).strip()
        if not raw:
            continue
        target = raw.split()[0].strip("<>")
        if target.startswith(("http://", "https://", "mailto:", "#", "file://")):
            continue
        path_only = target.split("#")[0].split("?")[0]
        if not path_only:
            continue
        resolved = os.path.normpath(os.path.join(base, path_only))
        if not os.path.exists(resolved):
            errors.append(f"BROKEN LINK: {path} -> ({target}) [resolved: {resolved}]")

# 2. H1 + Status header on all active docs/**/*.md
active_docs = active_doc_files()
for path in active_docs:
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        lines = [l.rstrip("\n") for l in f.readlines()[:15]]
    if not any(l.startswith("# ") for l in lines[:5]):
        errors.append(f"MISSING H1 (lines 1-5): {path}")
    head = "\n".join(lines)
    if not re.search(r"(\*\*Status\*\*:|\*\*Status:\*\*|^Status:)", head, re.I | re.M):
        errors.append(f"MISSING STATUS HEADER (lines 1-15): {path}")

# 3. Every git-tracked mods/<M>/ has README.md
tracked_mods = subprocess.check_output(["git", "ls-files", "mods/"], text=True).splitlines()
mod_dirs = sorted({p.split("/")[1] for p in tracked_mods if len(p.split("/")) >= 3})
for m in mod_dirs:
    readme = os.path.join("mods", m, "README.md")
    if not os.path.isfile(readme):
        errors.append(f"MISSING MODULE README: {readme}")

# 4. Every active docs/<domain>/ subfolder has a README.md hub
for entry in sorted(os.listdir("docs")):
    dpath = os.path.join("docs", entry)
    if os.path.isdir(dpath) and entry not in ("archive", "future"):
        hub = os.path.join(dpath, "README.md")
        if not os.path.isfile(hub):
            errors.append(f"MISSING DOMAIN HUB: {hub}")

# 4b. Root monoliths carry Status headers; project skills live only under .agents/skills/
for root_doc in ("ALL_OF_IT.md", "TERRAIN.md", "RELEASES.md", "ROADMAP.md", "AGENTIC_NAVIGATION.md"):
    if os.path.isfile(root_doc):
        with open(root_doc, "r", encoding="utf-8", errors="replace") as f:
            head = "".join(f.readlines()[:15])
        if not re.search(r"(\*\*Status\*\*:|\*\*Status:\*\*|^Status:)", head, re.I | re.M):
            errors.append(f"MISSING STATUS HEADER (lines 1-15): {root_doc}")
if os.path.isdir("skills"):
    errors.append("STRAY SKILLS DIR: root skills/ shadows .agents/skills/ (move active skills to .agents/skills/ or archive under docs/archive/skills/)")

# 5. Known stale-regression checks in core entry docs
stale_patterns = [
    ("make matrix-tests", "nonexistent Makefile target (use make unit-c-tests)"),
    ("./mods/nd/seven/nd_seven_gl.c", "removed split file (use nd_seven_gl_core.c)"),
    ("/home/quirinpa/axil-auren/scripts/auren-server", "stale path (use ./.business/axil-auren/scripts/auren-server)"),
    (".business/.agents/skills/", "nonexistent directory"),
]
core_docs = [
    "AGENTS.md",
    "README.md",
    "docs/OVERVIEW.md",
    "docs/BUILD.md",
    "docs/TESTING.md",
    "docs/ai/LOCAL_LLM.md",
]
if os.path.isfile(".business/AGENTS.md"):
    core_docs.append(".business/AGENTS.md")

for path in core_docs:
    if not os.path.isfile(path):
        continue
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    for needle, why in stale_patterns:
        if needle in text:
            errors.append(f"STALE REF: {path} contains '{needle}' ({why})")

if errors:
    for e in errors:
        print(f"FAIL: {e}", file=sys.stderr)
    print(f"check-docs: FAIL ({len(errors)} issue(s))", file=sys.stderr)
    sys.exit(1)

print(
    f"check-docs: PASS ({len(link_scope)} files links checked, "
    f"{len(active_docs)} active docs headers verified, "
    f"{len(mod_dirs)} tracked mods have README.md)"
)
EOF
