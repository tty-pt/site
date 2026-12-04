#!/bin/sh
set -eu

echo "=== Testing mods/resume ==="

REPO_ROOT="$(cd ../.. && pwd)"
TMP_BIN="/tmp/test_resume_unit_$$"
trap 'rm -f "$TMP_BIN" "$TMP_BIN.c"' EXIT

cat << 'EOF' > "$TMP_BIN.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bud/bud.h"
#include "site_ui.h"
#include "ux/resume_core.h"
#include "ux/resume_ui.h"

const char *site_ui_get_locale(void) { return "en"; }

int main(void)
{
	resume_ctx_t ctx;
	resume_ctx_init(&ctx);
	assert(ctx.entry_count == 6);
	assert(ctx.hit_count == 6);

	/* 1. Hybrid search: kernel query should rank Elena Rostova first */
	snprintf(ctx.query, sizeof(ctx.query), "linux kernel eBPF");
	resume_search_run(&ctx);
	assert(ctx.hit_count >= 1);
	assert(strcmp(ctx.entries[ctx.hits[0].index].id, "elena-rostova") == 0);

	/* 2. Semantic concept bridge: "portugal" matches Lisbon/Porto/Braga candidates */
	ctx.mode = RESUME_MODE_SEMANTIC;
	snprintf(ctx.query, sizeof(ctx.query), "portugal");
	resume_search_run(&ctx);
	assert(ctx.hit_count >= 2);

	/* 3. Experience filter */
	ctx.query[0] = '\0';
	ctx.mode = RESUME_MODE_HYBRID;
	ctx.min_years = 9;
	resume_search_run(&ctx);
	assert(ctx.hit_count == 2); /* Elena (10), Sofia (9) */

	/* 4. Custom browser-local resume addition via QS (same path as WASM action 3 & No-JS GET) */
	resume_ctx_init(&ctx);
	resume_apply_qs(&ctx, "add_name=Ada+Lovelace&add_role=Compiler+Architect&add_skills=WASM%2C+C99&add_years=12");
	assert(ctx.entry_count == 7);
	assert(strcmp(ctx.entries[6].name, "Ada Lovelace") == 0);
	assert(ctx.entries[6].experience_years == 12);

	/* 5. JSON round-trip */
	char json[1024];
	snprintf(ctx.query, sizeof(ctx.query), "cuda quantization");
	ctx.mode = RESUME_MODE_LEXICAL;
	ctx.min_years = 5;
	assert(resume_state_to_json(&ctx, json, sizeof(json)) > 0);
	resume_ctx_t restored;
	assert(resume_state_from_json(&restored, json, strlen(json)) == 0);
	assert(strcmp(restored.query, "cuda quantization") == 0);
	assert(restored.mode == RESUME_MODE_LEXICAL);
	assert(restored.min_years == 5);
	assert(restored.hit_count >= 1);
	assert(strcmp(restored.entries[restored.hits[0].index].id, "mateo-silva") == 0);

	/* 6. Isomorphic SSR HTML check: must include #bud-root data-slot="1", data-action, data-bud-on */
	bud_node *root = resume_ui_render(&restored, NULL);
	assert(root != NULL);
	char *html = bud_render_hydrated_html(root);
	assert(html != NULL);
	assert(strstr(html, "id=\"bud-root\"") != NULL);
	assert(strstr(html, "data-slot=\"1\"") != NULL);
	assert(strstr(html, "data-action=\"1\"") != NULL);
	assert(strstr(html, "data-bud-on=\"input:1\"") != NULL);
	assert(strstr(html, "Mateo Silva") != NULL);
	bud_free_string(html);
	bud_free(root);

	printf("PASS: mods/resume unit + SSR hydration assertions\n");
	return 0;
}
EOF

clang -g -O0 -I. -Iux \
	-I"$REPO_ROOT/include" \
	-I"$REPO_ROOT/mods/common" \
	-I"$REPO_ROOT/mods/common/ux" \
	-I"$REPO_ROOT/external/libbud/include" \
	-I"$REPO_ROOT/external/libstele/include" \
	-I"$REPO_ROOT/external/libhyle/include" \
	-I"$REPO_ROOT/external/libhyle-bud/include" \
	"$TMP_BIN.c" ux/resume_core.c ux/resume_ui.c \
	"$REPO_ROOT/mods/common/ux/site_layout.cx.c" \
	"$REPO_ROOT/mods/common/ux/site_paths.c" \
	"$REPO_ROOT/external/libbud/src/libbud.c" \
	"$REPO_ROOT/external/libbud/src/bud_tpl.c" \
	"$REPO_ROOT/external/libbud/src/bud_render.c" \
	"$REPO_ROOT/external/libbud/src/bud_runtime.c" \
	"$REPO_ROOT/external/libbud/src/bud_json.c" \
	"$REPO_ROOT/external/libbud/src/bud_reconcile.c" \
	-lm -o "$TMP_BIN"

"$TMP_BIN"
echo "=== mods/resume tests passed ==="
