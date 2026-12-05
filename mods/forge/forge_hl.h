#ifndef FORGE_HL_H
#define FORGE_HL_H

/*
 * mods/forge/forge_hl.h — Compact pure-C syntax highlighter & unified diff
 * HTML renderer for tty.pt forge.
 *
 * Every output byte is HTML-escaped. Supports C/.cx, Makefile, sh, JS/TS/JSON,
 * CSS, Markdown, GLSL, and plain text.
 */

#include <stddef.h>
#include <stdint.h>

typedef enum {
	FORGE_LANG_PLAIN = 0,
	FORGE_LANG_C,
	FORGE_LANG_MAKE,
	FORGE_LANG_SH,
	FORGE_LANG_JS,
	FORGE_LANG_CSS,
	FORGE_LANG_MD,
	FORGE_LANG_GLSL,
} forge_lang_t;

forge_lang_t forge_hl_detect_lang(const char *filename);
const char  *forge_hl_lang_name(forge_lang_t lang);

/* Returns 1 if buf looks like binary (NUL byte in first 8 KiB). */
int forge_hl_is_binary(const uint8_t *buf, size_t len);

/* Render source code into an HTML <table class="forge-code"> with clickable
 * #L<n> line numbers and semantic <span class="hl-*"> tokens.
 * Sets *out_lines if non-NULL. Caller frees returned string. */
char *forge_hl_render_code(const char *src, size_t len, forge_lang_t lang,
                           size_t *out_lines);

/* Render a unified `git diff` / `git show --patch` payload into escaped HTML
 * with file cards, hunk headers, and add/del/context highlighting.
 * Caller frees returned string. */
char *forge_hl_render_diff(const char *diff, size_t len);

#endif /* FORGE_HL_H */
