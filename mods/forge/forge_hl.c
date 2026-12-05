#define _POSIX_C_SOURCE 200809L

#include "forge_hl.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ------------------------------------------------------------------ */
/* Growable HTML Buffer                                                */
/* ------------------------------------------------------------------ */

typedef struct {
	char  *data;
	size_t len;
	size_t cap;
	int    oom;
} hl_buf_t;

static void
hb_init(hl_buf_t *b, size_t initial)
{
	b->cap = initial > 256 ? initial : 256;
	b->data = malloc(b->cap);
	b->len = 0;
	b->oom = (b->data == NULL);
	if (b->data)
		b->data[0] = '\0';
}

static void
hb_grow(hl_buf_t *b, size_t add)
{
	if (b->oom || b->len + add + 1 <= b->cap)
		return;
	size_t ncap = b->cap * 2;
	while (ncap < b->len + add + 1)
		ncap *= 2;
	char *nd = realloc(b->data, ncap);
	if (!nd) {
		b->oom = 1;
		return;
	}
	b->data = nd;
	b->cap = ncap;
}

static void
hb_raw(hl_buf_t *b, const char *s, size_t n)
{
	if (b->oom || !n)
		return;
	hb_grow(b, n);
	if (b->oom)
		return;
	memcpy(b->data + b->len, s, n);
	b->len += n;
	b->data[b->len] = '\0';
}

static void
hb_str(hl_buf_t *b, const char *s)
{
	hb_raw(b, s, strlen(s));
}

static void
hb_esc(hl_buf_t *b, const char *s, size_t n)
{
	if (b->oom || !n)
		return;
	size_t start = 0;
	for (size_t i = 0; i < n; i++) {
		const char *rep = NULL;
		switch (s[i]) {
		case '&':  rep = "&amp;";  break;
		case '<':  rep = "&lt;";   break;
		case '>':  rep = "&gt;";   break;
		case '"':  rep = "&quot;"; break;
		default:   break;
		}
		if (rep) {
			if (i > start)
				hb_raw(b, s + start, i - start);
			hb_str(b, rep);
			start = i + 1;
		}
	}
	if (n > start)
		hb_raw(b, s + start, n - start);
}

static void
hb_span(hl_buf_t *b, const char *cls, const char *s, size_t n)
{
	if (!n)
		return;
	hb_str(b, "<span class=\"");
	hb_str(b, cls);
	hb_str(b, "\">");
	hb_esc(b, s, n);
	hb_str(b, "</span>");
}

/* ------------------------------------------------------------------ */
/* Language Detection & Binary Check                                   */
/* ------------------------------------------------------------------ */

forge_lang_t
forge_hl_detect_lang(const char *filename)
{
	if (!filename || !filename[0])
		return FORGE_LANG_PLAIN;

	const char *base = strrchr(filename, '/');
	base = base ? base + 1 : filename;

	if (strcmp(base, "Makefile") == 0 ||
	    strcmp(base, "GNUmakefile") == 0 ||
	    strcmp(base, "BSDmakefile") == 0 ||
	    strcmp(base, "makefile") == 0)
		return FORGE_LANG_MAKE;

	if (strcmp(base, "post-receive") == 0 ||
	    strcmp(base, "pre-receive") == 0 ||
	    strcmp(base, "configure") == 0)
		return FORGE_LANG_SH;

	const char *dot = strrchr(base, '.');
	if (!dot)
		return FORGE_LANG_PLAIN;

	if (strcasecmp(dot, ".c") == 0 || strcasecmp(dot, ".h") == 0 ||
	    strcasecmp(dot, ".cx") == 0 || strcasecmp(dot, ".cc") == 0 ||
	    strcasecmp(dot, ".cpp") == 0 || strcasecmp(dot, ".hpp") == 0)
		return FORGE_LANG_C;
	if (strcasecmp(dot, ".mk") == 0)
		return FORGE_LANG_MAKE;
	if (strcasecmp(dot, ".sh") == 0 || strcasecmp(dot, ".ksh") == 0 ||
	    strcasecmp(dot, ".bash") == 0 || strcasecmp(dot, ".zsh") == 0)
		return FORGE_LANG_SH;
	if (strcasecmp(dot, ".js") == 0 || strcasecmp(dot, ".mjs") == 0 ||
	    strcasecmp(dot, ".cjs") == 0 || strcasecmp(dot, ".ts") == 0 ||
	    strcasecmp(dot, ".tsx") == 0 || strcasecmp(dot, ".jsx") == 0 ||
	    strcasecmp(dot, ".json") == 0)
		return FORGE_LANG_JS;
	if (strcasecmp(dot, ".css") == 0)
		return FORGE_LANG_CSS;
	if (strcasecmp(dot, ".md") == 0 || strcasecmp(dot, ".markdown") == 0)
		return FORGE_LANG_MD;
	if (strcasecmp(dot, ".glsl") == 0 || strcasecmp(dot, ".vert") == 0 ||
	    strcasecmp(dot, ".frag") == 0 || strcasecmp(dot, ".comp") == 0)
		return FORGE_LANG_GLSL;

	return FORGE_LANG_PLAIN;
}

const char *
forge_hl_lang_name(forge_lang_t lang)
{
	switch (lang) {
	case FORGE_LANG_C:    return "C";
	case FORGE_LANG_MAKE: return "Makefile";
	case FORGE_LANG_SH:   return "Shell";
	case FORGE_LANG_JS:   return "JavaScript";
	case FORGE_LANG_CSS:  return "CSS";
	case FORGE_LANG_MD:   return "Markdown";
	case FORGE_LANG_GLSL: return "GLSL";
	default:              return "Plain Text";
	}
}

int
forge_hl_is_binary(const uint8_t *buf, size_t len)
{
	if (!buf || len == 0)
		return 0;
	size_t probe = len < 8192 ? len : 8192;
	return memchr(buf, '\0', probe) != NULL ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Keyword Tables                                                      */
/* ------------------------------------------------------------------ */

static int
word_in_list(const char *w, size_t len, const char *const *list)
{
	for (size_t i = 0; list[i]; i++) {
		if (strlen(list[i]) == len && memcmp(w, list[i], len) == 0)
			return 1;
	}
	return 0;
}

static const char *const C_KW[] = {
	"auto", "break", "case", "const", "continue", "default", "do", "else",
	"enum", "extern", "for", "goto", "if", "inline", "register", "restrict",
	"return", "sizeof", "static", "struct", "switch", "typedef", "union",
	"volatile", "while", "_Static_assert", NULL
};

static const char *const C_TY[] = {
	"void", "char", "short", "int", "long", "float", "double", "signed",
	"unsigned", "bool", "_Bool", "size_t", "ssize_t", "ptrdiff_t",
	"int8_t", "int16_t", "int32_t", "int64_t",
	"uint8_t", "uint16_t", "uint32_t", "uint64_t", "uintptr_t",
	"FILE", "NULL", "true", "false", NULL
};

static const char *const GLSL_KW[] = {
	"attribute", "break", "case", "const", "continue", "default", "discard",
	"do", "else", "for", "if", "in", "inout", "layout", "out", "precision",
	"return", "struct", "switch", "uniform", "varying", "while", NULL
};

static const char *const GLSL_TY[] = {
	"void", "bool", "int", "uint", "float", "double",
	"vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4",
	"mat2", "mat3", "mat4", "sampler2D", "samplerCube", "true", "false", NULL
};

static const char *const JS_KW[] = {
	"async", "await", "break", "case", "catch", "class", "const", "continue",
	"default", "delete", "do", "else", "export", "extends", "finally", "for",
	"from", "function", "if", "import", "in", "instanceof", "let", "new", "of",
	"return", "static", "super", "switch", "this", "throw", "try", "typeof",
	"var", "void", "while", "yield", NULL
};

static const char *const JS_TY[] = {
	"true", "false", "null", "undefined", "NaN", "Infinity",
	"Array", "Object", "Promise", "Map", "Set", "Uint8Array", "String", "Number", NULL
};

static const char *const SH_KW[] = {
	"if", "then", "else", "elif", "fi", "for", "in", "do", "done",
	"while", "until", "case", "esac", "function", "return", "exit",
	"local", "export", "readonly", "unset", "shift", "set", "trap", NULL
};

static const char *const MAKE_KW[] = {
	"ifeq", "ifneq", "ifdef", "ifndef", "else", "endif", "include", "-include",
	"define", "endef", "export", "unexport", "override", "vpath", NULL
};

/* ------------------------------------------------------------------ */
/* Per-Line Syntax Highlighters                                        */
/* ------------------------------------------------------------------ */

static int
is_ident_start(unsigned char c)
{
	return isalpha(c) || c == '_';
}

static int
is_ident_char(unsigned char c)
{
	return isalnum(c) || c == '_';
}

static void
hl_line_c_like(hl_buf_t *b, const char *line, size_t len,
               forge_lang_t lang, int *in_block_comment)
{
	size_t i = 0;

	/* Leading preprocessor line for C/GLSL */
	if (!*in_block_comment && (lang == FORGE_LANG_C || lang == FORGE_LANG_GLSL)) {
		size_t ws = 0;
		while (ws < len && (line[ws] == ' ' || line[ws] == '\t'))
			ws++;
		if (ws < len && line[ws] == '#') {
			if (ws > 0)
				hb_raw(b, line, ws);
			hb_span(b, "hl-pp", line + ws, len - ws);
			return;
		}
	}

	const char *const *kw = (lang == FORGE_LANG_JS) ? JS_KW
	                      : (lang == FORGE_LANG_GLSL) ? GLSL_KW : C_KW;
	const char *const *ty = (lang == FORGE_LANG_JS) ? JS_TY
	                      : (lang == FORGE_LANG_GLSL) ? GLSL_TY : C_TY;

	while (i < len) {
		if (*in_block_comment) {
			size_t start = i;
			while (i + 1 < len && !(line[i] == '*' && line[i + 1] == '/'))
				i++;
			if (i + 1 < len) {
				i += 2;
				*in_block_comment = 0;
			} else {
				i = len;
			}
			hb_span(b, "hl-com", line + start, i - start);
			continue;
		}

		/* Line comment // */
		if (i + 1 < len && line[i] == '/' && line[i + 1] == '/') {
			hb_span(b, "hl-com", line + i, len - i);
			break;
		}

		/* Block comment start */
		if (i + 1 < len && line[i] == '/' && line[i + 1] == '*') {
			size_t start = i;
			i += 2;
			*in_block_comment = 1;
			while (i + 1 < len && !(line[i] == '*' && line[i + 1] == '/'))
				i++;
			if (i + 1 < len) {
				i += 2;
				*in_block_comment = 0;
			} else {
				i = len;
			}
			hb_span(b, "hl-com", line + start, i - start);
			continue;
		}

		/* Strings & char literals */
		if (line[i] == '"' || line[i] == '\'' ||
		    (lang == FORGE_LANG_JS && line[i] == '`'))
		{
			char q = line[i];
			size_t start = i++;
			while (i < len) {
				if (line[i] == '\\' && i + 1 < len) {
					i += 2;
					continue;
				}
				if (line[i] == q) {
					i++;
					break;
				}
				i++;
			}
			hb_span(b, "hl-str", line + start, i - start);
			continue;
		}

		/* Numbers */
		if (isdigit((unsigned char)line[i]) &&
		    (i == 0 || !is_ident_char((unsigned char)line[i - 1])))
		{
			size_t start = i++;
			while (i < len && (isalnum((unsigned char)line[i]) ||
			                   line[i] == '.' || line[i] == '_'))
				i++;
			hb_span(b, "hl-num", line + start, i - start);
			continue;
		}

		/* Identifiers & keywords */
		if (is_ident_start((unsigned char)line[i])) {
			size_t start = i++;
			while (i < len && is_ident_char((unsigned char)line[i]))
				i++;
			size_t wlen = i - start;
			if (word_in_list(line + start, wlen, kw))
				hb_span(b, "hl-kw", line + start, wlen);
			else if (word_in_list(line + start, wlen, ty) ||
			         (lang == FORGE_LANG_C && wlen > 2 &&
			          line[i - 2] == '_' && line[i - 1] == 't'))
				hb_span(b, "hl-ty", line + start, wlen);
			else
				hb_esc(b, line + start, wlen);
			continue;
		}

		hb_esc(b, line + i, 1);
		i++;
	}
}

static void
hl_line_sh(hl_buf_t *b, const char *line, size_t len)
{
	if (len >= 2 && line[0] == '#' && line[1] == '!') {
		hb_span(b, "hl-pp", line, len);
		return;
	}
	size_t i = 0;
	while (i < len) {
		if (line[i] == '#' && (i == 0 || isspace((unsigned char)line[i - 1]))) {
			hb_span(b, "hl-com", line + i, len - i);
			break;
		}
		if (line[i] == '"' || line[i] == '\'') {
			char q = line[i];
			size_t start = i++;
			while (i < len) {
				if (q == '"' && line[i] == '\\' && i + 1 < len) {
					i += 2;
					continue;
				}
				if (line[i] == q) {
					i++;
					break;
				}
				i++;
			}
			hb_span(b, "hl-str", line + start, i - start);
			continue;
		}
		if (line[i] == '$') {
			size_t start = i++;
			if (i < len && line[i] == '{') {
				while (i < len && line[i] != '}')
					i++;
				if (i < len)
					i++;
			} else {
				while (i < len && is_ident_char((unsigned char)line[i]))
					i++;
			}
			hb_span(b, "hl-ty", line + start, i - start);
			continue;
		}
		if (is_ident_start((unsigned char)line[i]) &&
		    (i == 0 || !is_ident_char((unsigned char)line[i - 1])))
		{
			size_t start = i++;
			while (i < len && is_ident_char((unsigned char)line[i]))
				i++;
			size_t wlen = i - start;
			if (word_in_list(line + start, wlen, SH_KW))
				hb_span(b, "hl-kw", line + start, wlen);
			else
				hb_esc(b, line + start, wlen);
			continue;
		}
		hb_esc(b, line + i, 1);
		i++;
	}
}

static void
hl_line_make(hl_buf_t *b, const char *line, size_t len)
{
	size_t ws = 0;
	while (ws < len && (line[ws] == ' ' || line[ws] == '\t'))
		ws++;
	if (ws < len && line[ws] == '#') {
		if (ws > 0)
			hb_raw(b, line, ws);
		hb_span(b, "hl-com", line + ws, len - ws);
		return;
	}
	/* Target rule: non-indented line containing ':' before '=' */
	if (len > 0 && line[0] != '\t' && line[0] != ' ') {
		const char *col = memchr(line, ':', len);
		const char *eq = memchr(line, '=', len);
		if (col && (!eq || col < eq)) {
			size_t tlen = (size_t)(col - line);
			hb_span(b, "hl-fn", line, tlen);
			hb_esc(b, line + tlen, len - tlen);
			return;
		}
	}
	size_t i = 0;
	while (i < len) {
		if (line[i] == '#') {
			hb_span(b, "hl-com", line + i, len - i);
			break;
		}
		if (line[i] == '$' && i + 1 < len) {
			size_t start = i++;
			if (line[i] == '(' || line[i] == '{') {
				char close = (line[i] == '(') ? ')' : '}';
				i++;
				while (i < len && line[i] != close)
					i++;
				if (i < len)
					i++;
			} else {
				i++;
			}
			hb_span(b, "hl-ty", line + start, i - start);
			continue;
		}
		if ((is_ident_start((unsigned char)line[i]) || line[i] == '-') &&
		    (i == 0 || isspace((unsigned char)line[i - 1])))
		{
			size_t start = i++;
			while (i < len && (is_ident_char((unsigned char)line[i]) || line[i] == '-'))
				i++;
			size_t wlen = i - start;
			if (word_in_list(line + start, wlen, MAKE_KW))
				hb_span(b, "hl-kw", line + start, wlen);
			else
				hb_esc(b, line + start, wlen);
			continue;
		}
		hb_esc(b, line + i, 1);
		i++;
	}
}

static void
hl_line_css(hl_buf_t *b, const char *line, size_t len, int *in_block_comment)
{
	size_t i = 0;
	while (i < len) {
		if (*in_block_comment) {
			size_t start = i;
			while (i + 1 < len && !(line[i] == '*' && line[i + 1] == '/'))
				i++;
			if (i + 1 < len) {
				i += 2;
				*in_block_comment = 0;
			} else {
				i = len;
			}
			hb_span(b, "hl-com", line + start, i - start);
			continue;
		}
		if (i + 1 < len && line[i] == '/' && line[i + 1] == '*') {
			size_t start = i;
			i += 2;
			*in_block_comment = 1;
			while (i + 1 < len && !(line[i] == '*' && line[i + 1] == '/'))
				i++;
			if (i + 1 < len) {
				i += 2;
				*in_block_comment = 0;
			} else {
				i = len;
			}
			hb_span(b, "hl-com", line + start, i - start);
			continue;
		}
		if (line[i] == '"' || line[i] == '\'') {
			char q = line[i];
			size_t start = i++;
			while (i < len && line[i] != q)
				i++;
			if (i < len)
				i++;
			hb_span(b, "hl-str", line + start, i - start);
			continue;
		}
		if (line[i] == '@' || (line[i] == '-' && i + 1 < len && line[i + 1] == '-')) {
			size_t start = i++;
			while (i < len && (isalnum((unsigned char)line[i]) || line[i] == '-'))
				i++;
			hb_span(b, "hl-pp", line + start, i - start);
			continue;
		}
		if (line[i] == '#' && i + 1 < len && isxdigit((unsigned char)line[i + 1])) {
			size_t start = i++;
			while (i < len && isxdigit((unsigned char)line[i]))
				i++;
			hb_span(b, "hl-num", line + start, i - start);
			continue;
		}
		hb_esc(b, line + i, 1);
		i++;
	}
}

static void
hl_line_md(hl_buf_t *b, const char *line, size_t len)
{
	if (len > 0 && line[0] == '#') {
		hb_span(b, "hl-kw", line, len);
		return;
	}
	if (len >= 3 && strncmp(line, "```", 3) == 0) {
		hb_span(b, "hl-pp", line, len);
		return;
	}
	if (len > 0 && line[0] == '>') {
		hb_span(b, "hl-com", line, len);
		return;
	}
	size_t i = 0;
	while (i < len) {
		if (line[i] == '`') {
			size_t start = i++;
			while (i < len && line[i] != '`')
				i++;
			if (i < len)
				i++;
			hb_span(b, "hl-str", line + start, i - start);
			continue;
		}
		hb_esc(b, line + i, 1);
		i++;
	}
}

/* ------------------------------------------------------------------ */
/* Public Code & Diff Renderers                                        */
/* ------------------------------------------------------------------ */

char *
forge_hl_render_code(const char *src, size_t len, forge_lang_t lang,
                     size_t *out_lines)
{
	hl_buf_t b;
	hb_init(&b, len * 2 + 512);
	if (b.oom)
		return NULL;

	hb_str(&b, "<table class=\"forge-code\"><tbody>\n");

	size_t line_no = 0;
	size_t pos = 0;
	int in_block_comment = 0;

	while (pos < len) {
		const char *nl = memchr(src + pos, '\n', len - pos);
		size_t llen = nl ? (size_t)(nl - (src + pos)) : (len - pos);
		size_t clean = llen;
		if (clean > 0 && src[pos + clean - 1] == '\r')
			clean--;

		line_no++;
		char row_head[128];
		snprintf(row_head, sizeof(row_head),
		         "<tr id=\"L%zu\"><td class=\"forge-ln\">"
		         "<a href=\"#L%zu\">%zu</a></td><td class=\"forge-lc\">",
		         line_no, line_no, line_no);
		hb_str(&b, row_head);

		switch (lang) {
		case FORGE_LANG_C:
		case FORGE_LANG_JS:
		case FORGE_LANG_GLSL:
			hl_line_c_like(&b, src + pos, clean, lang, &in_block_comment);
			break;
		case FORGE_LANG_SH:
			hl_line_sh(&b, src + pos, clean);
			break;
		case FORGE_LANG_MAKE:
			hl_line_make(&b, src + pos, clean);
			break;
		case FORGE_LANG_CSS:
			hl_line_css(&b, src + pos, clean, &in_block_comment);
			break;
		case FORGE_LANG_MD:
			hl_line_md(&b, src + pos, clean);
			break;
		default:
			hb_esc(&b, src + pos, clean);
			break;
		}

		hb_str(&b, "</td></tr>\n");
		pos += llen + (nl ? 1 : 0);
	}

	hb_str(&b, "</tbody></table>\n");
	if (out_lines)
		*out_lines = line_no;
	if (b.oom) {
		free(b.data);
		return NULL;
	}
	return b.data;
}

char *
forge_hl_render_diff(const char *diff, size_t len)
{
	hl_buf_t b;
	hb_init(&b, len * 2 + 512);
	if (b.oom)
		return NULL;

	if (!diff || len == 0) {
		hb_str(&b, "<p class=\"text-muted\">No diff changes.</p>");
		return b.data;
	}

	hb_str(&b, "<div class=\"forge-diff\">\n");
	int in_file = 0;
	size_t pos = 0;

	while (pos < len) {
		const char *nl = memchr(diff + pos, '\n', len - pos);
		size_t llen = nl ? (size_t)(nl - (diff + pos)) : (len - pos);
		size_t clean = llen;
		if (clean > 0 && diff[pos + clean - 1] == '\r')
			clean--;
		const char *line = diff + pos;
		pos += llen + (nl ? 1 : 0);

		if (clean >= 11 && strncmp(line, "diff --git ", 11) == 0) {
			if (in_file)
				hb_str(&b, "</pre></section>\n");
			in_file = 1;
			/* Extract display path after " b/" if present */
			const char *disp = line + 11;
			const char *bsep = strstr(disp, " b/");
			size_t dlen = clean - 11;
			if (bsep && (size_t)(bsep - line) + 3 < clean) {
				disp = bsep + 3;
				dlen = clean - (size_t)(disp - line);
			}
			hb_str(&b, "<section class=\"forge-diff-file\">"
			           "<header class=\"forge-diff-hdr\"><code>");
			hb_esc(&b, disp, dlen);
			hb_str(&b, "</code></header><pre class=\"forge-diff-body\">");
			continue;
		}

		if (!in_file) {
			in_file = 1;
			hb_str(&b, "<section class=\"forge-diff-file\"><pre class=\"forge-diff-body\">");
		}

		const char *cls = "forge-diff-ctx";
		if (clean >= 2 && line[0] == '@' && line[1] == '@')
			cls = "forge-diff-hunk";
		else if ((clean >= 3 && strncmp(line, "+++", 3) == 0) ||
		         (clean >= 3 && strncmp(line, "---", 3) == 0) ||
		         (clean >= 6 && strncmp(line, "index ", 6) == 0))
			cls = "forge-diff-meta";
		else if (clean >= 1 && line[0] == '+')
			cls = "forge-diff-add";
		else if (clean >= 1 && line[0] == '-')
			cls = "forge-diff-del";

		hb_str(&b, "<span class=\"forge-diff-line ");
		hb_str(&b, cls);
		hb_str(&b, "\">");
		hb_esc(&b, line, clean);
		hb_str(&b, "\n</span>");
	}

	if (in_file)
		hb_str(&b, "</pre></section>\n");
	hb_str(&b, "</div>\n");

	if (b.oom) {
		free(b.data);
		return NULL;
	}
	return b.data;
}
