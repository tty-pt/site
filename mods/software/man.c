#include "man.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Growable output buffer ───────────────────────────────────── */

typedef struct {
	char *data;
	size_t len;
	size_t cap;
} man_buf_t;

static int buf_init(man_buf_t *b, size_t initial)
{
	b->data = malloc(initial);
	if (!b->data)
		return -1;
	b->len = 0;
	b->cap = initial;
	b->data[0] = '\0';
	return 0;
}

static int buf_grow(man_buf_t *b, size_t needed)
{
	if (b->len + needed + 1 <= b->cap)
		return 0;
	size_t ncap = b->cap * 2;
	if (ncap < b->len + needed + 1)
		ncap = b->len + needed + 1024;
	char *nd = realloc(b->data, ncap);
	if (!nd)
		return -1;
	b->data = nd;
	b->cap = ncap;
	return 0;
}

static int buf_append(man_buf_t *b, const char *s, size_t n)
{
	if (!s || n == 0)
		return 0;
	if (buf_grow(b, n) != 0)
		return -1;
	memcpy(b->data + b->len, s, n);
	b->len += n;
	b->data[b->len] = '\0';
	return 0;
}

static int buf_puts(man_buf_t *b, const char *s)
{
	return s ? buf_append(b, s, strlen(s)) : 0;
}

static int buf_putc(man_buf_t *b, char c)
{
	if (buf_grow(b, 1) != 0)
		return -1;
	b->data[b->len++] = c;
	b->data[b->len] = '\0';
	return 0;
}

static int buf_escape_char(man_buf_t *b, char c)
{
	switch (c) {
	case '&':  return buf_puts(b, "&amp;");
	case '<':  return buf_puts(b, "&lt;");
	case '>':  return buf_puts(b, "&gt;");
	case '"':  return buf_puts(b, "&quot;");
	case '\'': return buf_puts(b, "&#39;");
	default:   return buf_putc(b, c);
	}
}

static int buf_append_escaped(man_buf_t *b, const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (buf_escape_char(b, s[i]) != 0)
			return -1;
	}
	return 0;
}

/* ── Cross-link lookup ────────────────────────────────────────── */

static int is_ref_name_char(unsigned char c)
{
	return isalnum(c) || c == '_' || c == '-' || c == '.' || c == '+';
}

static int is_sec_char(unsigned char c)
{
	return isalnum(c);
}

static const char *find_man_page(const man_render_opts_t *opts,
                                 const char *name, size_t name_len,
                                 const char *sec, size_t sec_len)
{
	if (!opts || !opts->href_prefix || !opts->pages || opts->page_count == 0)
		return NULL;
	if (name_len == 0 || sec_len == 0 || name_len + 1 + sec_len >= 128)
		return NULL;

	char cand[128];
	memcpy(cand, name, name_len);
	cand[name_len] = '.';
	memcpy(cand + name_len + 1, sec, sec_len);
	cand[name_len + 1 + sec_len] = '\0';

	for (size_t i = 0; i < opts->page_count; i++) {
		if (opts->pages[i] && strcmp(opts->pages[i], cand) == 0)
			return opts->pages[i];
	}
	return NULL;
}

static int emit_man_link(man_buf_t *out, const man_render_opts_t *opts,
                         const char *page, const char *name, size_t name_len,
                         const char *sec, size_t sec_len)
{
	if (buf_puts(out, "<a class=\"man-ref\" href=\"") != 0) return -1;
	if (buf_append_escaped(out, opts->href_prefix, strlen(opts->href_prefix)) != 0) return -1;
	if (buf_append_escaped(out, page, strlen(page)) != 0) return -1;
	if (buf_puts(out, "\"><strong>") != 0) return -1;
	if (buf_append_escaped(out, name, name_len) != 0) return -1;
	if (buf_puts(out, "</strong>(") != 0) return -1;
	if (buf_append_escaped(out, sec, sec_len) != 0) return -1;
	return buf_puts(out, ")</a>");
}

/* ── Inline font & escape renderer ────────────────────────────── */

typedef enum {
	FONT_R = 0,
	FONT_B,
	FONT_I,
	FONT_BI,
	FONT_C
} man_font_t;

static int font_close(man_buf_t *out, man_font_t f)
{
	switch (f) {
	case FONT_B:  return buf_puts(out, "</strong>");
	case FONT_I:  return buf_puts(out, "</em>");
	case FONT_BI: return buf_puts(out, "</em></strong>");
	case FONT_C:  return buf_puts(out, "</code>");
	case FONT_R:
	default:      return 0;
	}
}

static int font_open(man_buf_t *out, man_font_t f)
{
	switch (f) {
	case FONT_B:  return buf_puts(out, "<strong>");
	case FONT_I:  return buf_puts(out, "<em>");
	case FONT_BI: return buf_puts(out, "<strong><em>");
	case FONT_C:  return buf_puts(out, "<code>");
	case FONT_R:
	default:      return 0;
	}
}

static int font_switch(man_buf_t *out, man_font_t *cur, man_font_t *prev, man_font_t next)
{
	*prev = *cur;
	if (next == *cur)
		return 0;
	if (font_close(out, *cur) != 0)
		return -1;
	*cur = next;
	return font_open(out, *cur);
}

/* Parse \fX, \f(XX, or \f[XXX]. Advances *pos past the escape and returns target font. */
static man_font_t parse_font_escape(const char *s, size_t len, size_t *pos,
                                    man_font_t cur, man_font_t prev)
{
	size_t i = *pos;
	if (i >= len)
		return cur;

	char tok[16];
	size_t tlen = 0;

	if (s[i] == '(') {
		i++;
		for (size_t k = 0; k < 2 && i < len; k++, i++)
			tok[tlen++] = s[i];
	} else if (s[i] == '[') {
		i++;
		while (i < len && s[i] != ']') {
			if (tlen + 1 < sizeof(tok))
				tok[tlen++] = s[i];
			i++;
		}
		if (i < len && s[i] == ']')
			i++;
	} else {
		tok[tlen++] = s[i++];
	}
	tok[tlen] = '\0';
	*pos = i;

	if (tlen == 0 || strcmp(tok, "P") == 0)
		return prev;
	if (strcmp(tok, "R") == 0 || strcmp(tok, "1") == 0)
		return FONT_R;
	if (strcmp(tok, "B") == 0 || strcmp(tok, "3") == 0)
		return FONT_B;
	if (strcmp(tok, "I") == 0 || strcmp(tok, "2") == 0)
		return FONT_I;
	if (strcmp(tok, "BI") == 0 || strcmp(tok, "4") == 0)
		return FONT_BI;
	if (strcmp(tok, "C") == 0 || strcmp(tok, "CR") == 0 || strcmp(tok, "CW") == 0)
		return FONT_C;
	return FONT_R;
}

/* Try to match \fB<name>\fP(<sec>) or \fB<name>\fR(<sec>) starting at s[i] == '\\'. */
static int try_inline_man_ref(man_buf_t *out, const char *s, size_t len, size_t *pos,
                              man_font_t cur, const man_render_opts_t *opts)
{
	if (!opts || !opts->href_prefix || opts->page_count == 0 || cur != FONT_R)
		return 0;

	size_t i = *pos;
	if (i + 3 >= len || s[i] != '\\' || s[i + 1] != 'f' || s[i + 2] != 'B')
		return 0;

	size_t nstart = i + 3;
	size_t j = nstart;
	while (j < len && is_ref_name_char((unsigned char)s[j]))
		j++;
	size_t nlen = j - nstart;
	if (nlen == 0 || j + 3 >= len)
		return 0;

	if (s[j] != '\\' || s[j + 1] != 'f' || (s[j + 2] != 'P' && s[j + 2] != 'R'))
		return 0;
	j += 3;

	if (j >= len || s[j] != '(')
		return 0;
	j++;
	size_t sstart = j;
	while (j < len && is_sec_char((unsigned char)s[j]))
		j++;
	size_t slen = j - sstart;
	if (slen == 0 || j >= len || s[j] != ')' || !isdigit((unsigned char)s[sstart]))
		return 0;
	j++;

	const char *page = find_man_page(opts, s + nstart, nlen, s + sstart, slen);
	if (!page)
		return 0;

	if (emit_man_link(out, opts, page, s + nstart, nlen, s + sstart, slen) != 0)
		return -1;
	*pos = j;
	return 1;
}

static int render_inline(man_buf_t *out, const char *s, size_t len,
                         const man_render_opts_t *opts, man_font_t base_font)
{
	man_font_t cur = base_font;
	man_font_t prev = base_font;

	if (font_open(out, cur) != 0)
		return -1;

	size_t i = 0;
	while (i < len) {
		if (s[i] == '\\') {
			/* Inline comment \" strips rest of line */
			if (i + 1 < len && s[i + 1] == '"')
				break;

			/* Check for \fBname\fP(sec) cross-link */
			int linked = try_inline_man_ref(out, s, len, &i, cur, opts);
			if (linked < 0)
				return -1;
			if (linked > 0)
				continue;

			if (i + 1 >= len)
				break;

			char next = s[i + 1];
			switch (next) {
			case 'f': {
				i += 2;
				man_font_t nf = parse_font_escape(s, len, &i, cur, prev);
				if (font_switch(out, &cur, &prev, nf) != 0)
					return -1;
				break;
			}
			case '-':
				if (buf_putc(out, '-') != 0) return -1;
				i += 2;
				break;
			case '&':
			case '|':
			case '^':
			case 'c':
				/* Zero-width / non-printing roff escapes */
				i += 2;
				break;
			case ' ':
				if (buf_putc(out, ' ') != 0) return -1;
				i += 2;
				break;
			case '~':
				if (buf_puts(out, "&nbsp;") != 0) return -1;
				i += 2;
				break;
			case '\\':
			case 'e':
				if (buf_putc(out, '\\') != 0) return -1;
				i += 2;
				break;
			case '(': {
				if (i + 3 < len) {
					const char *g = s + i + 2;
					if (g[0] == 'b' && g[1] == 'u')      buf_puts(out, "&bull;");
					else if (g[0] == 'e' && g[1] == 'm') buf_puts(out, "&mdash;");
					else if (g[0] == 'e' && g[1] == 'n') buf_puts(out, "&ndash;");
					else if (g[0] == 'c' && g[1] == 'o') buf_puts(out, "&copy;");
					else if (g[0] == 'l' && g[1] == 'q') buf_puts(out, "&ldquo;");
					else if (g[0] == 'r' && g[1] == 'q') buf_puts(out, "&rdquo;");
					else if (g[0] == 'a' && g[1] == 'q') buf_putc(out, '\'');
					else if (g[0] == 'd' && g[1] == 'q') buf_puts(out, "&quot;");
					else if (g[0] == 'm' && g[1] == 'i') buf_puts(out, "&minus;");
					else if (g[0] == 'h' && g[1] == 'y') buf_putc(out, '-');
					else if (g[0] == 't' && g[1] == 'i') buf_putc(out, '~');
					else if (g[0] == 'h' && g[1] == 'a') buf_putc(out, '^');
					else if (g[0] == 'r' && g[1] == 's') buf_putc(out, '\\');
					else buf_append_escaped(out, g, 2);
					i += 4;
				} else {
					i = len;
				}
				break;
			}
			case '[': {
				size_t end = i + 2;
				while (end < len && s[end] != ']')
					end++;
				size_t glen = end - (i + 2);
				const char *g = s + i + 2;
				if (glen == 2 && memcmp(g, "bu", 2) == 0)      buf_puts(out, "&bull;");
				else if (glen == 2 && memcmp(g, "em", 2) == 0) buf_puts(out, "&mdash;");
				else if (glen == 2 && memcmp(g, "en", 2) == 0) buf_puts(out, "&ndash;");
				else if (glen == 2 && memcmp(g, "co", 2) == 0) buf_puts(out, "&copy;");
				else if (glen == 2 && memcmp(g, "lq", 2) == 0) buf_puts(out, "&ldquo;");
				else if (glen == 2 && memcmp(g, "rq", 2) == 0) buf_puts(out, "&rdquo;");
				else if (glen > 0) buf_append_escaped(out, g, glen);
				i = (end < len) ? end + 1 : len;
				break;
			}
			case 's': {
				/* Size change \s+N / \s-N / \sN — ignore cleanly */
				i += 2;
				if (i < len && (s[i] == '+' || s[i] == '-'))
					i++;
				while (i < len && isdigit((unsigned char)s[i]))
					i++;
				break;
			}
			default:
				if (buf_escape_char(out, next) != 0)
					return -1;
				i += 2;
				break;
			}
		} else {
			if (buf_escape_char(out, s[i]) != 0)
				return -1;
			i++;
		}
	}

	return font_close(out, cur);
}

/* Strip roff escapes into plain text (for .TH metadata fields). */
static void extract_plain(const char *s, size_t len, char *dst, size_t dst_sz)
{
	size_t o = 0;
	for (size_t i = 0; i < len && o + 1 < dst_sz;) {
		if (s[i] == '\\' && i + 1 < len) {
			if (s[i + 1] == '"')
				break;
			if (s[i + 1] == 'f') {
				i += 2;
				parse_font_escape(s, len, &i, FONT_R, FONT_R);
				continue;
			}
			if (s[i + 1] == '&') {
				i += 2;
				continue;
			}
			if (s[i + 1] == '-' || s[i + 1] == ' ') {
				dst[o++] = s[i + 1];
				i += 2;
				continue;
			}
			dst[o++] = s[i + 1];
			i += 2;
		} else {
			dst[o++] = s[i++];
		}
	}
	dst[o] = '\0';
}

/* ── Macro argument parser ────────────────────────────────────── */

#define MAN_MAX_ARGS 16

typedef struct {
	const char *ptr;
	size_t len;
} man_arg_t;

/* Strip trailing inline \" comment (outside quotes) and parse up to MAN_MAX_ARGS. */
static size_t parse_macro_args(const char *s, size_t len, man_arg_t args[MAN_MAX_ARGS])
{
	size_t n = 0;
	size_t i = 0;

	while (i < len && n < MAN_MAX_ARGS) {
		while (i < len && (s[i] == ' ' || s[i] == '\t'))
			i++;
		if (i >= len)
			break;
		if (s[i] == '\\' && i + 1 < len && s[i + 1] == '"')
			break;

		if (s[i] == '"') {
			i++;
			size_t start = i;
			while (i < len) {
				if (s[i] == '"') {
					if (i + 1 < len && s[i + 1] == '"') {
						i += 2;
						continue;
					}
					break;
				}
				i++;
			}
			args[n].ptr = s + start;
			args[n].len = i - start;
			n++;
			if (i < len && s[i] == '"')
				i++;
		} else {
			size_t start = i;
			while (i < len && s[i] != ' ' && s[i] != '\t') {
				if (s[i] == '\\' && i + 1 < len && s[i + 1] == '"')
					break;
				i++;
			}
			args[n].ptr = s + start;
			args[n].len = i - start;
			n++;
		}
	}

	return n;
}

/* ── Parser state machine ─────────────────────────────────────── */

typedef enum {
	BLK_NONE = 0,
	BLK_PARA,
	BLK_PRE,
	BLK_UL,
	BLK_DL
} man_blk_t;

typedef struct {
	man_buf_t out;
	const man_render_opts_t *opts;
	man_meta_t *meta;
	man_blk_t blk;
	int blk_has_text;   /* whether current <p>/<li>/<dd>/<div class="man-decl"> has text */
	int dd_open;        /* inside <dd> of BLK_DL */
	int li_open;        /* inside <li> of BLK_UL */
	int tp_expect_term; /* next content line is <dt> for .TP */
	int next_line_font; /* 0=none, FONT_B or FONT_I for 0-arg .B/.I */
	int indent_depth;   /* nested <div class="man-indent"> count */
	int decl_open;      /* inside <div class="man-decl"> (Doxygen .ti) */
} man_state_t;

static int close_decl(man_state_t *st)
{
	if (!st->decl_open)
		return 0;
	st->decl_open = 0;
	st->blk_has_text = 0;
	return buf_puts(&st->out, "</div>\n");
}

static int close_block(man_state_t *st)
{
	if (close_decl(st) != 0)
		return -1;
	switch (st->blk) {
	case BLK_PARA:
		if (buf_puts(&st->out, "</p>\n") != 0) return -1;
		break;
	case BLK_PRE:
		if (buf_puts(&st->out, "</code></pre>\n") != 0) return -1;
		break;
	case BLK_UL:
		if (st->li_open) {
			if (buf_puts(&st->out, "</li>\n") != 0) return -1;
			st->li_open = 0;
		}
		if (buf_puts(&st->out, "</ul>\n") != 0) return -1;
		break;
	case BLK_DL:
		if (st->dd_open) {
			if (buf_puts(&st->out, "</dd>\n") != 0) return -1;
			st->dd_open = 0;
		}
		if (buf_puts(&st->out, "</dl>\n") != 0) return -1;
		break;
	case BLK_NONE:
	default:
		break;
	}
	st->blk = BLK_NONE;
	st->blk_has_text = 0;
	st->tp_expect_term = 0;
	return 0;
}

static int close_indents(man_state_t *st)
{
	if (close_block(st) != 0)
		return -1;
	while (st->indent_depth > 0) {
		if (buf_puts(&st->out, "</div>\n") != 0)
			return -1;
		st->indent_depth--;
	}
	return 0;
}

static int ensure_content_open(man_state_t *st)
{
	if (st->decl_open)
		return 0;
	if (st->blk == BLK_NONE) {
		if (buf_puts(&st->out, "<p>") != 0)
			return -1;
		st->blk = BLK_PARA;
		st->blk_has_text = 0;
	}
	return 0;
}

static int emit_space_if_needed(man_state_t *st)
{
	if (st->blk_has_text) {
		if (buf_putc(&st->out, ' ') != 0)
			return -1;
	}
	return 0;
}

/* Try rendering `.BR name (sec)` or `.BR a,b,c (sec)` with clickable links.
 * Returns 1 if handled, 0 if not a man-ref pattern, -1 on OOM. */
static int try_br_man_refs(man_state_t *st, const man_arg_t *args, size_t argc)
{
	if (!st->opts || !st->opts->href_prefix || st->opts->page_count == 0)
		return 0;
	if (argc < 2 || args[0].len == 0 || args[1].len < 3 || args[1].ptr[0] != '(')
		return 0;

	/* Parse section from args[1]: "(10)" or "(3)," */
	size_t sstart = 1;
	size_t j = sstart;
	while (j < args[1].len && is_sec_char((unsigned char)args[1].ptr[j]))
		j++;
	size_t slen = j - sstart;
	if (slen == 0 || j >= args[1].len || args[1].ptr[j] != ')' ||
	    !isdigit((unsigned char)args[1].ptr[sstart]))
		return 0;
	const char *sec = args[1].ptr + sstart;
	size_t tail_off = j + 1;

	/* Check if any comma-separated item in args[0] resolves to a known page */
	int any_match = 0;
	const char *p = args[0].ptr;
	const char *end = p + args[0].len;
	while (p < end) {
		const char *comma = memchr(p, ',', (size_t)(end - p));
		const char *tok_end = comma ? comma : end;
		while (p < tok_end && *p == ' ') p++;
		while (tok_end > p && tok_end[-1] == ' ') tok_end--;
		if (find_man_page(st->opts, p, (size_t)(tok_end - p), sec, slen)) {
			any_match = 1;
			break;
		}
		p = comma ? comma + 1 : end;
	}
	if (!any_match)
		return 0;

	/* Render each comma-separated ref */
	p = args[0].ptr;
	int first = 1;
	while (p < end) {
		const char *comma = memchr(p, ',', (size_t)(end - p));
		const char *tok_end = comma ? comma : end;
		while (p < tok_end && *p == ' ') p++;
		while (tok_end > p && tok_end[-1] == ' ') tok_end--;
		size_t tlen = (size_t)(tok_end - p);
		if (tlen > 0) {
			if (!first && buf_puts(&st->out, ", ") != 0)
				return -1;
			first = 0;
			const char *page = find_man_page(st->opts, p, tlen, sec, slen);
			if (page) {
				if (emit_man_link(&st->out, st->opts, page, p, tlen, sec, slen) != 0)
					return -1;
			} else {
				if (buf_puts(&st->out, "<strong>") != 0) return -1;
				if (buf_append_escaped(&st->out, p, tlen) != 0) return -1;
				if (buf_puts(&st->out, "</strong>(") != 0) return -1;
				if (buf_append_escaped(&st->out, sec, slen) != 0) return -1;
				if (buf_putc(&st->out, ')') != 0) return -1;
			}
		}
		p = comma ? comma + 1 : end;
	}

	/* Emit trailing punctuation after "(sec)" plus any extra args (2..) */
	if (tail_off < args[1].len) {
		if (render_inline(&st->out, args[1].ptr + tail_off,
		                  args[1].len - tail_off, st->opts, FONT_R) != 0)
			return -1;
	}
	for (size_t k = 2; k < argc; k++) {
		man_font_t f = (k % 2 == 0) ? FONT_B : FONT_R;
		if (render_inline(&st->out, args[k].ptr, args[k].len, st->opts, f) != 0)
			return -1;
	}
	return 1;
}

static int render_font_macro(man_state_t *st, const char *macro,
                             const man_arg_t *args, size_t argc)
{
	man_font_t f0 = FONT_R;
	man_font_t f1 = FONT_R;
	int join_spaces = 0;

	if (strcmp(macro, "B") == 0)       { f0 = f1 = FONT_B; join_spaces = 1; }
	else if (strcmp(macro, "I") == 0)  { f0 = f1 = FONT_I; join_spaces = 1; }
	else if (strcmp(macro, "BR") == 0) { f0 = FONT_B; f1 = FONT_R; }
	else if (strcmp(macro, "RB") == 0) { f0 = FONT_R; f1 = FONT_B; }
	else if (strcmp(macro, "BI") == 0) { f0 = FONT_B; f1 = FONT_I; }
	else if (strcmp(macro, "IB") == 0) { f0 = FONT_I; f1 = FONT_B; }
	else if (strcmp(macro, "RI") == 0) { f0 = FONT_R; f1 = FONT_I; }
	else if (strcmp(macro, "IR") == 0) { f0 = FONT_I; f1 = FONT_R; }
	else return 0;

	if (argc == 0) {
		st->next_line_font = (int)f0;
		return 0;
	}

	/* If this line is the term of a .TP definition, wrap in <dt>...</dt><dd> */
	if (st->tp_expect_term) {
		st->tp_expect_term = 0;
		if (buf_puts(&st->out, "<dt>") != 0) return -1;
		for (size_t k = 0; k < argc; k++) {
			if (join_spaces && k > 0 && buf_putc(&st->out, ' ') != 0)
				return -1;
			man_font_t f = (k % 2 == 0) ? f0 : f1;
			if (render_inline(&st->out, args[k].ptr, args[k].len, st->opts, f) != 0)
				return -1;
		}
		if (buf_puts(&st->out, "</dt>\n<dd>") != 0) return -1;
		st->dd_open = 1;
		st->blk_has_text = 0;
		return 0;
	}

	if (ensure_content_open(st) != 0)
		return -1;
	if (emit_space_if_needed(st) != 0)
		return -1;

	if (strcmp(macro, "BR") == 0) {
		int rc = try_br_man_refs(st, args, argc);
		if (rc < 0) return -1;
		if (rc > 0) {
			st->blk_has_text = 1;
			return 0;
		}
	}

	for (size_t k = 0; k < argc; k++) {
		if (join_spaces && k > 0 && buf_putc(&st->out, ' ') != 0)
			return -1;
		man_font_t f = (k % 2 == 0) ? f0 : f1;
		if (render_inline(&st->out, args[k].ptr, args[k].len, st->opts, f) != 0)
			return -1;
	}
	st->blk_has_text = 1;
	return 0;
}

static int is_bullet_tag(const char *s, size_t len)
{
	if (len == 4 && memcmp(s, "\\(bu", 4) == 0) return 1;
	if (len == 5 && memcmp(s, "\\[bu]", 5) == 0) return 1;
	if (len == 1 && (s[0] == '*' || s[0] == '-' || s[0] == 'o')) return 1;
	if (len == 3 && (unsigned char)s[0] == 0xE2 && (unsigned char)s[1] == 0x80 &&
	    (unsigned char)s[2] == 0xA2) return 1; /* UTF-8 bullet */
	return 0;
}

static int handle_macro(man_state_t *st, const char *line, size_t len)
{
	/* Comments: .\" or \' or bare . */
	if (len <= 1 || line[1] == '"' || (len >= 3 && line[1] == '\\' && line[2] == '"'))
		return 0;

	/* Extract macro name (skip leading spaces after '.') */
	size_t i = 1;
	while (i < len && (line[i] == ' ' || line[i] == '\t'))
		i++;
	size_t mstart = i;
	while (i < len && line[i] != ' ' && line[i] != '\t')
		i++;
	size_t mlen = i - mstart;
	if (mlen == 0 || mlen >= 16)
		return 0;

	char macro[16];
	memcpy(macro, line + mstart, mlen);
	macro[mlen] = '\0';

	man_arg_t args[MAN_MAX_ARGS];
	size_t argc = parse_macro_args(line + i, len - i, args);

	/* Formatting/ignored hints */
	if (strcmp(macro, "ad") == 0 || strcmp(macro, "nh") == 0 ||
	    strcmp(macro, "hy") == 0 || strcmp(macro, "ll") == 0 ||
	    strcmp(macro, "pl") == 0 || strcmp(macro, "IX") == 0 ||
	    strcmp(macro, "na") == 0 || strcmp(macro, "ft") == 0)
		return 0;

	/* .TH title section [date [source [manual]]] */
	if (strcmp(macro, "TH") == 0) {
		if (close_indents(st) != 0)
			return -1;
		man_meta_t local_meta;
		memset(&local_meta, 0, sizeof(local_meta));
		if (argc >= 1) extract_plain(args[0].ptr, args[0].len, local_meta.title, sizeof(local_meta.title));
		if (argc >= 2) extract_plain(args[1].ptr, args[1].len, local_meta.section, sizeof(local_meta.section));
		if (argc >= 3) extract_plain(args[2].ptr, args[2].len, local_meta.date, sizeof(local_meta.date));
		if (argc >= 4) extract_plain(args[3].ptr, args[3].len, local_meta.source, sizeof(local_meta.source));
		if (argc >= 5) extract_plain(args[4].ptr, args[4].len, local_meta.manual, sizeof(local_meta.manual));
		if (st->meta)
			*st->meta = local_meta;

		if (local_meta.title[0]) {
			if (buf_puts(&st->out, "<header class=\"man-header\"><span class=\"man-title\">") != 0) return -1;
			if (buf_append_escaped(&st->out, local_meta.title, strlen(local_meta.title)) != 0) return -1;
			if (local_meta.section[0]) {
				if (buf_putc(&st->out, '(') != 0) return -1;
				if (buf_append_escaped(&st->out, local_meta.section, strlen(local_meta.section)) != 0) return -1;
				if (buf_putc(&st->out, ')') != 0) return -1;
			}
			if (buf_puts(&st->out, "</span>") != 0) return -1;
			const char *center = local_meta.manual[0] ? local_meta.manual : local_meta.source;
			if (center[0]) {
				if (buf_puts(&st->out, "<span class=\"man-manual\">") != 0) return -1;
				if (buf_append_escaped(&st->out, center, strlen(center)) != 0) return -1;
				if (buf_puts(&st->out, "</span>") != 0) return -1;
			}
			if (local_meta.date[0]) {
				if (buf_puts(&st->out, "<span class=\"man-date\">") != 0) return -1;
				if (buf_append_escaped(&st->out, local_meta.date, strlen(local_meta.date)) != 0) return -1;
				if (buf_puts(&st->out, "</span>") != 0) return -1;
			}
			if (buf_puts(&st->out, "</header>\n") != 0) return -1;
		}
		return 0;
	}

	/* .SH / .SS headings */
	if (strcmp(macro, "SH") == 0 || strcmp(macro, "SS") == 0) {
		if (close_indents(st) != 0)
			return -1;
		int is_sh = (macro[1] == 'H');
		if (buf_puts(&st->out, is_sh ? "<h2>" : "<h3>") != 0)
			return -1;
		for (size_t k = 0; k < argc; k++) {
			if (k > 0 && buf_putc(&st->out, ' ') != 0)
				return -1;
			if (render_inline(&st->out, args[k].ptr, args[k].len, st->opts, FONT_R) != 0)
				return -1;
		}
		return buf_puts(&st->out, is_sh ? "</h2>\n" : "</h3>\n");
	}

	/* .PP / .P / .LP paragraph break */
	if (strcmp(macro, "PP") == 0 || strcmp(macro, "P") == 0 || strcmp(macro, "LP") == 0) {
		if (close_block(st) != 0)
			return -1;
		return 0;
	}

	/* .br line break */
	if (strcmp(macro, "br") == 0) {
		if (st->decl_open)
			return close_decl(st);
		if (st->blk == BLK_PRE)
			return buf_putc(&st->out, '\n');
		if (st->blk_has_text) {
			st->blk_has_text = 0;
			return buf_puts(&st->out, "<br>\n");
		}
		return 0;
	}

	/* .sp vertical space */
	if (strcmp(macro, "sp") == 0) {
		if (st->blk == BLK_PRE)
			return buf_putc(&st->out, '\n');
		return close_block(st);
	}

	/* .nf / .fi preformatted block */
	if (strcmp(macro, "nf") == 0) {
		if (close_block(st) != 0)
			return -1;
		st->blk = BLK_PRE;
		st->blk_has_text = 0;
		return buf_puts(&st->out, "<pre><code>");
	}
	if (strcmp(macro, "fi") == 0) {
		if (st->blk == BLK_PRE)
			return close_block(st);
		return 0;
	}

	/* .RS / .RE relative indent */
	if (strcmp(macro, "RS") == 0) {
		if (close_block(st) != 0)
			return -1;
		st->indent_depth++;
		return buf_puts(&st->out, "<div class=\"man-indent\">\n");
	}
	if (strcmp(macro, "RE") == 0) {
		if (close_block(st) != 0)
			return -1;
		if (st->indent_depth > 0) {
			st->indent_depth--;
			return buf_puts(&st->out, "</div>\n");
		}
		return 0;
	}

	/* .in +Nc / .in -Nc (used heavily by Doxygen around synopsis & enumerators) */
	if (strcmp(macro, "in") == 0) {
		if (close_block(st) != 0)
			return -1;
		if (argc >= 1 && args[0].len > 0 && args[0].ptr[0] == '+') {
			st->indent_depth++;
			return buf_puts(&st->out, "<div class=\"man-indent\">\n");
		}
		if (argc >= 1 && args[0].len > 0 && args[0].ptr[0] == '-') {
			if (st->indent_depth > 0) {
				st->indent_depth--;
				return buf_puts(&st->out, "</div>\n");
			}
		}
		return 0;
	}

	/* .ti -1c (Doxygen hanging-indent declaration line) */
	if (strcmp(macro, "ti") == 0) {
		if (close_block(st) != 0)
			return -1;
		st->decl_open = 1;
		st->blk_has_text = 0;
		return buf_puts(&st->out, "<div class=\"man-decl\">");
	}

	/* .TP tagged paragraph (next line is <dt>) */
	if (strcmp(macro, "TP") == 0) {
		if (st->blk != BLK_DL) {
			if (close_block(st) != 0)
				return -1;
			st->blk = BLK_DL;
			if (buf_puts(&st->out, "<dl class=\"man-dl\">\n") != 0)
				return -1;
		} else if (st->dd_open) {
			if (buf_puts(&st->out, "</dd>\n") != 0)
				return -1;
			st->dd_open = 0;
		}
		st->tp_expect_term = 1;
		st->blk_has_text = 0;
		return 0;
	}

	/* .IP [tag [indent]] indented / bulleted / tagged item */
	if (strcmp(macro, "IP") == 0) {
		if (argc >= 1 && is_bullet_tag(args[0].ptr, args[0].len)) {
			if (st->blk != BLK_UL) {
				if (close_block(st) != 0)
					return -1;
				st->blk = BLK_UL;
				if (buf_puts(&st->out, "<ul>\n") != 0)
					return -1;
			} else if (st->li_open) {
				if (buf_puts(&st->out, "</li>\n") != 0)
					return -1;
				st->li_open = 0;
			}
			st->li_open = 1;
			st->blk_has_text = 0;
			return buf_puts(&st->out, "<li>");
		}
		if (argc >= 1 && args[0].len > 0) {
			if (st->blk != BLK_DL) {
				if (close_block(st) != 0)
					return -1;
				st->blk = BLK_DL;
				if (buf_puts(&st->out, "<dl class=\"man-dl\">\n") != 0)
					return -1;
			} else if (st->dd_open) {
				if (buf_puts(&st->out, "</dd>\n") != 0)
					return -1;
				st->dd_open = 0;
			}
			if (buf_puts(&st->out, "<dt>") != 0) return -1;
			if (render_inline(&st->out, args[0].ptr, args[0].len, st->opts, FONT_R) != 0)
				return -1;
			if (buf_puts(&st->out, "</dt>\n<dd>") != 0) return -1;
			st->dd_open = 1;
			st->blk_has_text = 0;
			return 0;
		}
		return close_block(st);
	}

	/* Font macros (.B, .I, .BR, .RB, .BI, .IB, .RI, .IR) */
	return render_font_macro(st, macro, args, argc);
}

/* ── Main entry point ─────────────────────────────────────────── */

char *man_to_html(const char *roff, const man_render_opts_t *opts, man_meta_t *meta_out)
{
	if (meta_out)
		memset(meta_out, 0, sizeof(*meta_out));
	if (!roff)
		return strdup("");

	man_state_t st;
	memset(&st, 0, sizeof(st));
	st.opts = opts;
	st.meta = meta_out;

	size_t in_len = strlen(roff);
	if (buf_init(&st.out, in_len * 2 + 256) != 0)
		return NULL;

	const char *p = roff;
	while (*p) {
		const char *nl = strchr(p, '\n');
		size_t llen = nl ? (size_t)(nl - p) : strlen(p);
		const char *next = nl ? nl + 1 : p + llen;

		/* Strip trailing \r */
		while (llen > 0 && p[llen - 1] == '\r')
			llen--;

		/* Control line starting with '.' or '\'' */
		if (llen > 0 && (p[0] == '.' || p[0] == '\'')) {
			if (handle_macro(&st, p, llen) != 0)
				goto oom;
			p = next;
			continue;
		}

		/* Blank line */
		size_t non_ws = 0;
		while (non_ws < llen && (p[non_ws] == ' ' || p[non_ws] == '\t'))
			non_ws++;
		if (non_ws == llen) {
			if (st.blk == BLK_PRE) {
				if (buf_putc(&st.out, '\n') != 0)
					goto oom;
			} else if (!st.tp_expect_term && st.blk == BLK_PARA) {
				if (close_block(&st) != 0)
					goto oom;
			}
			p = next;
			continue;
		}

		/* Preformatted text line */
		if (st.blk == BLK_PRE) {
			if (st.blk_has_text && buf_putc(&st.out, '\n') != 0)
				goto oom;
			if (render_inline(&st.out, p, llen, st.opts, FONT_R) != 0)
				goto oom;
			st.blk_has_text = 1;
			p = next;
			continue;
		}

		/* Term line for pending .TP */
		if (st.tp_expect_term) {
			st.tp_expect_term = 0;
			man_font_t f = st.next_line_font ? (man_font_t)st.next_line_font : FONT_R;
			st.next_line_font = 0;
			if (buf_puts(&st.out, "<dt>") != 0) goto oom;
			if (render_inline(&st.out, p, llen, st.opts, f) != 0) goto oom;
			if (buf_puts(&st.out, "</dt>\n<dd>") != 0) goto oom;
			st.dd_open = 1;
			st.blk_has_text = 0;
			p = next;
			continue;
		}

		/* Ordinary body line */
		if (ensure_content_open(&st) != 0)
			goto oom;
		if (emit_space_if_needed(&st) != 0)
			goto oom;
		man_font_t f = st.next_line_font ? (man_font_t)st.next_line_font : FONT_R;
		st.next_line_font = 0;
		if (render_inline(&st.out, p, llen, st.opts, f) != 0)
			goto oom;
		st.blk_has_text = 1;
		p = next;
	}

	if (close_indents(&st) != 0)
		goto oom;

	return st.out.data;

oom:
	free(st.out.data);
	return NULL;
}
