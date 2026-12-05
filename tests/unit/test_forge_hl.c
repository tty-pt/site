#define _POSIX_C_SOURCE 200809L

#include "forge_hl.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int
main(void)
{
	/* 1. Language detection */
	assert(forge_hl_detect_lang("src/main.c") == FORGE_LANG_C);
	assert(forge_hl_detect_lang("ux/detail.cx") == FORGE_LANG_C);
	assert(forge_hl_detect_lang("Makefile") == FORGE_LANG_MAKE);
	assert(forge_hl_detect_lang("build.mk") == FORGE_LANG_MAKE);
	assert(forge_hl_detect_lang("scripts/deploy.sh") == FORGE_LANG_SH);
	assert(forge_hl_detect_lang("hooks/post-receive") == FORGE_LANG_SH);
	assert(forge_hl_detect_lang("htdocs/app.js") == FORGE_LANG_JS);
	assert(forge_hl_detect_lang("styles.css") == FORGE_LANG_CSS);
	assert(forge_hl_detect_lang("README.md") == FORGE_LANG_MD);
	assert(forge_hl_detect_lang("shader.frag") == FORGE_LANG_GLSL);
	assert(forge_hl_detect_lang("LICENSE") == FORGE_LANG_PLAIN);

	/* 2. Binary detection */
	const uint8_t txt[] = "hello world\n";
	const uint8_t bin[] = { 0x7f, 'E', 'L', 'F', 0x00, 0x01 };
	assert(forge_hl_is_binary(txt, sizeof(txt) - 1) == 0);
	assert(forge_hl_is_binary(bin, sizeof(bin)) == 1);

	/* 3. C highlighting + strict XSS escaping */
	const char *c_src =
	        "#include <stdio.h>\n"
	        "/* multi\n"
	        "   comment <script> */\n"
	        "int main(void) { return 42; } // <img onerror=1>\n";
	size_t lines = 0;
	char *html = forge_hl_render_code(c_src, strlen(c_src), FORGE_LANG_C, &lines);
	assert(html != NULL && lines == 4);
	assert(strstr(html, "id=\"L1\"") != NULL);
	assert(strstr(html, "id=\"L4\"") != NULL);
	assert(strstr(html, "hl-pp") != NULL);
	assert(strstr(html, "hl-kw") != NULL);
	assert(strstr(html, "hl-num") != NULL);
	assert(strstr(html, "<script>") == NULL);
	assert(strstr(html, "&lt;script&gt;") != NULL);
	assert(strstr(html, "<img") == NULL);
	free(html);

	/* 4. Makefile & Shell highlighting */
	const char *mk = "all: foo\n\t$(CC) -o $@ $<\n# note\n";
	html = forge_hl_render_code(mk, strlen(mk), FORGE_LANG_MAKE, &lines);
	assert(html != NULL && lines == 3);
	assert(strstr(html, "hl-fn") != NULL);
	assert(strstr(html, "hl-ty") != NULL);
	assert(strstr(html, "hl-com") != NULL);
	free(html);

	const char *sh = "#!/bin/sh\nif [ \"$X\" = \"1\" ]; then echo hi; fi\n";
	html = forge_hl_render_code(sh, strlen(sh), FORGE_LANG_SH, &lines);
	assert(html != NULL && lines == 2);
	assert(strstr(html, "hl-pp") != NULL);
	assert(strstr(html, "hl-kw") != NULL);
	free(html);

	/* 5. Diff highlighting + XSS escaping */
	const char *diff =
	        "diff --git a/src/main.c b/src/main.c\n"
	        "index 111..222 100644\n"
	        "--- a/src/main.c\n"
	        "+++ b/src/main.c\n"
	        "@@ -1 +1 @@\n"
	        "-int x = 0;\n"
	        "+int x = 1; /* <script>alert(1)</script> */\n";
	html = forge_hl_render_diff(diff, strlen(diff));
	assert(html != NULL);
	assert(strstr(html, "forge-diff-file") != NULL);
	assert(strstr(html, "src/main.c") != NULL);
	assert(strstr(html, "forge-diff-hunk") != NULL);
	assert(strstr(html, "forge-diff-del") != NULL);
	assert(strstr(html, "forge-diff-add") != NULL);
	assert(strstr(html, "<script>") == NULL);
	assert(strstr(html, "&lt;script&gt;") != NULL);
	free(html);

	printf("test_forge_hl: ALL PASSED\n");
	return 0;
}
