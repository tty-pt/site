#!/bin/sh
# scripts/plans.sh — Single-source-of-truth remaining plans CLI
# Reads docs/plans.tsv (public) + optional .business/plans.tsv (private).
# Usage:
#   plans [--public] [--json] [code|ops|qa|p1|p2|p3|<area>|<id>]
#   plans done <id>
#   plans check [--public]
set -eu

resolve_root() {
    if [ -n "${PLANS_ROOT:-}" ]; then
        printf '%s\n' "$PLANS_ROOT"
        return 0
    fi
    if git_root=$(git rev-parse --show-toplevel 2>/dev/null) && [ -f "$git_root/docs/plans.tsv" ]; then
        printf '%s\n' "$git_root"
        return 0
    fi
    self="$0"
    if command -v readlink >/dev/null 2>&1; then
        resolved=$(readlink -f "$self" 2>/dev/null || printf '%s' "$self")
    else
        resolved="$self"
    fi
    dir=$(CDPATH= cd -- "$(dirname -- "$resolved")" && pwd)
    CDPATH= cd -- "$dir/.." && pwd
}

usage() {
    cat <<'EOF'
Usage:
  plans [--public] [--json] [code|ops|qa|p1|p2|p3|<area>|<id>]
  plans done <id>
  plans check [--public]

Reads docs/plans.tsv (public) and .business/plans.tsv (private, if present).
EOF
}

ROOT=$(resolve_root)
PUB_TSV="$ROOT/docs/plans.tsv"
PRIV_TSV="$ROOT/.business/plans.tsv"

PUBLIC_ONLY=0
JSON_OUT=0
CMD="list"
ARG=""

while [ $# -gt 0 ]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        --public)
            PUBLIC_ONLY=1
            ;;
        --json)
            JSON_OUT=1
            ;;
        check)
            CMD="check"
            ;;
        done)
            CMD="done"
            shift
            if [ $# -eq 0 ]; then
                printf 'plans done: missing <id>\n' >&2
                exit 2
            fi
            ARG="$1"
            ;;
        -*)
            printf 'plans: unknown option: %s\n' "$1" >&2
            exit 2
            ;;
        *)
            if [ -n "$ARG" ]; then
                printf 'plans: unexpected extra argument: %s\n' "$1" >&2
                exit 2
            fi
            ARG="$1"
            ;;
    esac
    shift
done

if [ ! -f "$PUB_TSV" ]; then
    printf 'plans: missing %s\n' "$PUB_TSV" >&2
    exit 1
fi

HAVE_PRIV=0
if [ "$PUBLIC_ONLY" -eq 0 ] && [ -f "$PRIV_TSV" ]; then
    HAVE_PRIV=1
fi

if [ "$CMD" = "check" ]; then
    awk -v root="$ROOT" -v pub_tsv="$PUB_TSV" -v have_priv="$HAVE_PRIV" '
    BEGIN {
        FS = "\t"
        errors = 0
        pub_n = 0
        priv_n = 0
        expected_hdr = "id\tbucket\tprio\tarea\ttitle\tspec"
    }
    FNR == 1 {
        is_pub = (FILENAME == pub_tsv)
        if ($0 != expected_hdr) {
            printf "ERROR %s:1: bad header (expected: id<TAB>bucket<TAB>prio<TAB>area<TAB>title<TAB>spec)\n", FILENAME > "/dev/stderr"
            errors++
        }
        next
    }
    /^[[:space:]]*$/ || /^[[:space:]]*#/ { next }
    {
        if (NF != 6) {
            printf "ERROR %s:%d: expected 6 tab-separated fields, got %d\n", FILENAME, FNR, NF > "/dev/stderr"
            errors++
            next
        }
        id = $1; bucket = $2; prio = $3; area = $4; title = $5; spec = $6
        for (i = 1; i <= 6; i++) {
            if ($i == "") {
                printf "ERROR %s:%d: empty field %d\n", FILENAME, FNR, i > "/dev/stderr"
                errors++
            }
        }
        if (id !~ /^[a-z0-9][a-z0-9-]*$/) {
            printf "ERROR %s:%d: invalid id \"%s\" (use lowercase [a-z0-9-])\n", FILENAME, FNR, id > "/dev/stderr"
            errors++
        }
        if (id in seen_id) {
            printf "ERROR %s:%d: duplicate id \"%s\" (already in %s)\n", FILENAME, FNR, id, seen_id[id] > "/dev/stderr"
            errors++
        } else {
            seen_id[id] = FILENAME ":" FNR
        }
        if (bucket != "code" && bucket != "ops" && bucket != "qa") {
            printf "ERROR %s:%d: invalid bucket \"%s\" (expected code|ops|qa)\n", FILENAME, FNR, bucket > "/dev/stderr"
            errors++
        }
        if (prio != "P1" && prio != "P2" && prio != "P3") {
            printf "ERROR %s:%d: invalid prio \"%s\" (expected P1|P2|P3)\n", FILENAME, FNR, prio > "/dev/stderr"
            errors++
        }
        if (is_pub && spec ~ /^\.business\//) {
            printf "ERROR %s:%d: public plans.tsv must not reference .business/ (%s)\n", FILENAME, FNR, spec > "/dev/stderr"
            errors++
        }
        spec_list[++spec_n] = FILENAME ":" FNR "\t" spec
        if (is_pub) pub_n++
        else priv_n++
    }
    END {
        for (i = 1; i <= spec_n; i++) {
            split(spec_list[i], parts, "\t")
            loc = parts[1]; sp = parts[2]
            full = root "/" sp
            rc = (getline _line < full)
            if (rc < 0) {
                printf "ERROR %s: missing spec file \"%s\"\n", loc, sp > "/dev/stderr"
                errors++
            } else {
                close(full)
            }
        }
        if (errors > 0) {
            printf "FAIL: %d error(s) found.\n", errors > "/dev/stderr"
            exit 1
        }
        printf "OK: %d plans verified (%d public, %d private)\n", pub_n + priv_n, pub_n, priv_n
    }
    ' "$PUB_TSV" $([ "$HAVE_PRIV" -eq 1 ] && printf '%s' "$PRIV_TSV")
    exit $?
fi

if [ "$CMD" = "done" ]; then
    TARGET_FILE=""
    REMOVED_SPEC=""
    REMOVED_TITLE=""
    for f in "$PUB_TSV" "$PRIV_TSV"; do
        [ -f "$f" ] || continue
        match=$(awk -F '\t' -v id="$ARG" 'NR > 1 && $1 == id { print $5 "\t" $6; exit }' "$f")
        if [ -n "$match" ]; then
            TARGET_FILE="$f"
            REMOVED_TITLE=$(printf '%s' "$match" | awk -F '\t' '{ print $1 }')
            REMOVED_SPEC=$(printf '%s' "$match" | awk -F '\t' '{ print $2 }')
            break
        fi
    done

    if [ -z "$TARGET_FILE" ]; then
        printf 'plans done: id "%s" not found\n' "$ARG" >&2
        exit 1
    fi

    tmp="${TARGET_FILE}.tmp.$$"
    awk -F '\t' -v id="$ARG" 'NR == 1 || $1 != id { print }' "$TARGET_FILE" > "$tmp"
    mv "$tmp" "$TARGET_FILE"
    printf 'Done: %s (%s)\n' "$ARG" "$REMOVED_TITLE"

    rem=$(awk -F '\t' -v sp="$REMOVED_SPEC" 'FNR > 1 && $6 == sp { c++ } END { print c + 0 }' \
        "$PUB_TSV" $([ -f "$PRIV_TSV" ] && printf '%s' "$PRIV_TSV"))
    if [ "$rem" -eq 0 ]; then
        printf 'WARNING: 0 remaining plans reference %s — delete or archive it to prevent zombie docs.\n' "$REMOVED_SPEC" >&2
    fi
    exit 0
fi

# Default: list / filter
awk -v pub_tsv="$PUB_TSV" -v filt="$ARG" -v json_out="$JSON_OUT" '
function jesc(s,    t) {
    t = s
    gsub(/\\/, "\\\\", t)
    gsub(/"/, "\\\"", t)
    gsub(/\r/, "\\r", t)
    gsub(/\t/, "\\t", t)
    return t
}
BEGIN {
    FS = "\t"
    fl = tolower(filt)
    n = 0
}
FNR == 1 { next }
/^[[:space:]]*$/ || /^[[:space:]]*#/ { next }
{
    scope = (FILENAME == pub_tsv) ? "public" : "private"
    id = $1; bucket = $2; prio = $3; area = $4; title = $5; spec = $6
    if (fl != "") {
        if (tolower(bucket) != fl && tolower(prio) != fl && tolower(area) != fl && tolower(id) != fl) {
            next
        }
    }
    n++
    R_scope[n]  = scope
    R_id[n]     = id
    R_bucket[n] = bucket
    R_prio[n]   = prio
    R_area[n]   = area
    R_title[n]  = title
    R_spec[n]   = spec
}
END {
    b_ord[1] = "code"; b_lbl[1] = "CODE"
    b_ord[2] = "ops";  b_lbl[2] = "OPS"
    b_ord[3] = "qa";   b_lbl[3] = "QA"
    p_ord[1] = "P1"; p_ord[2] = "P2"; p_ord[3] = "P3"

    if (json_out == 1) {
        printf "["
        first = 1
        for (bi = 1; bi <= 3; bi++) {
            for (pi = 1; pi <= 3; pi++) {
                for (i = 1; i <= n; i++) {
                    if (R_bucket[i] == b_ord[bi] && R_prio[i] == p_ord[pi]) {
                        if (!first) printf ","
                        first = 0
                        printf "\n  {\"id\":\"%s\",\"scope\":\"%s\",\"bucket\":\"%s\",\"prio\":\"%s\",\"area\":\"%s\",\"title\":\"%s\",\"spec\":\"%s\"}", \
                            jesc(R_id[i]), jesc(R_scope[i]), jesc(R_bucket[i]), jesc(R_prio[i]), \
                            jesc(R_area[i]), jesc(R_title[i]), jesc(R_spec[i])
                    }
                }
            }
        }
        if (!first) printf "\n"
        printf "]\n"
        exit 0
    }

    if (n == 0) {
        printf "(no matching plans)\n"
        exit 0
    }

    printed_group = 0
    for (bi = 1; bi <= 3; bi++) {
        cnt = 0
        for (i = 1; i <= n; i++) {
            if (R_bucket[i] == b_ord[bi]) cnt++
        }
        if (cnt == 0) continue
        if (printed_group) printf "\n"
        printed_group = 1
        printf "=== %s (%d) ===\n", b_lbl[bi], cnt
        for (pi = 1; pi <= 3; pi++) {
            for (i = 1; i <= n; i++) {
                if (R_bucket[i] == b_ord[bi] && R_prio[i] == p_ord[pi]) {
                    printf "  [%s] %-18s %-10s %s\n", R_prio[i], R_id[i], R_area[i], R_title[i]
                    printf "       -> %s\n", R_spec[i]
                }
            }
        }
    }
}
' "$PUB_TSV" $([ "$HAVE_PRIV" -eq 1 ] && printf '%s' "$PRIV_TSV")
