#include "markdown.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

typedef struct {
	char *data;
	size_t len;
	size_t cap;
} md_buf_t;

static int buf_init(md_buf_t *b, size_t initial)
{
	b->data = malloc(initial);
	if (!b->data)
		return -1;
	b->data[0] = '\0';
	b->len = 0;
	b->cap = initial;
	return 0;
}

static int buf_grow(md_buf_t *b, size_t needed)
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

static int buf_append(md_buf_t *b, const char *s, size_t n)
{
	if (buf_grow(b, n) != 0)
		return -1;
	memcpy(b->data + b->len, s, n);
	b->len += n;
	b->data[b->len] = '\0';
	return 0;
}

static int buf_puts(md_buf_t *b, const char *s)
{
	return buf_append(b, s, strlen(s));
}

static int buf_putc(md_buf_t *b, char c)
{
	if (buf_grow(b, 1) != 0)
		return -1;
	b->data[b->len++] = c;
	b->data[b->len] = '\0';
	return 0;
}

static int buf_append_escaped(md_buf_t *b, const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		char c = s[i];
		switch (c) {
		case '&':
			if (buf_puts(b, "&amp;") != 0) return -1;
			break;
		case '<':
			if (buf_puts(b, "&lt;") != 0) return -1;
			break;
		case '>':
			if (buf_puts(b, "&gt;") != 0) return -1;
			break;
		case '"':
			if (buf_puts(b, "&quot;") != 0) return -1;
			break;
		default:
			if (buf_putc(b, c) != 0) return -1;
			break;
		}
	}
	return 0;
}

static int is_safe_url(const char *url, size_t len)
{
	if (len == 0)
		return 0;
	while (len > 0 && isspace((unsigned char)*url)) {
		url++;
		len--;
	}
	if (len == 0)
		return 0;
	if (len >= 11 && strncasecmp(url, "javascript:", 11) == 0)
		return 0;
	if (len >= 5 && strncasecmp(url, "data:", 5) == 0)
		return 0;
	if (len >= 9 && strncasecmp(url, "vbscript:", 9) == 0)
		return 0;
	return 1;
}

static int has_ci_suffix(const char *s, size_t len, const char *suf)
{
	size_t slen = strlen(suf);
	if (len < slen)
		return 0;
	return strncasecmp(s + len - slen, suf, slen) == 0;
}

/* Normalize cur_dir + rel_path into clean slash-separated relative path.
 * Returns 0 on success, -1 if path escapes repo root or overflows. */
static int normalize_rel_path(const char *cur_dir, const char *raw, size_t raw_len,
                              char *out, size_t out_cap)
{
	char joined[512];
	size_t jlen = 0;

	if (cur_dir && cur_dir[0]) {
		size_t dlen = strlen(cur_dir);
		if (dlen + 2 >= sizeof(joined))
			return -1;
		memcpy(joined, cur_dir, dlen);
		jlen = dlen;
		if (joined[jlen - 1] != '/')
			joined[jlen++] = '/';
	}
	if (jlen + raw_len >= sizeof(joined))
		return -1;
	memcpy(joined + jlen, raw, raw_len);
	jlen += raw_len;
	joined[jlen] = '\0';

	const char *segs[16];
	size_t slens[16];
	int nseg = 0;

	const char *p = joined;
	while (*p) {
		while (*p == '/')
			p++;
		if (!*p)
			break;
		const char *s = p;
		while (*p && *p != '/')
			p++;
		size_t sl = (size_t)(p - s);
		if (sl == 1 && s[0] == '.')
			continue;
		if (sl == 2 && s[0] == '.' && s[1] == '.') {
			if (nseg == 0)
				return -1;
			nseg--;
			continue;
		}
		if (nseg >= 16)
			return -1;
		segs[nseg] = s;
		slens[nseg] = sl;
		nseg++;
	}

	size_t pos = 0;
	for (int i = 0; i < nseg; i++) {
		if (i > 0) {
			if (pos + 1 >= out_cap) return -1;
			out[pos++] = '/';
		}
		if (pos + slens[i] >= out_cap) return -1;
		memcpy(out + pos, segs[i], slens[i]);
		pos += slens[i];
	}
	out[pos] = '\0';
	return (pos > 0) ? 0 : -1;
}

static int is_external_url(const char *url, size_t len)
{
	return (len > 7 && strncasecmp(url, "http://", 7) == 0) ||
	       (len > 8 && strncasecmp(url, "https://", 8) == 0);
}

/* Rewrite repo-own GitHub image URLs:
 *   https://raw.githubusercontent.com/<org>/<repo>/<branch>/<rel>
 *   https://github.com/<org>/<repo>/(blob|raw)/<branch>/<rel>[?raw=true]
 * into normalized repo-relative <rel> so they are served from 'self'. */
static int try_extract_repo_asset_rel(const char *repo_url, const char *url, size_t len,
                                      char *out, size_t out_cap)
{
	if (!repo_url)
		return 0;

	/* Extract "<org>/<repo>" from repo_url (GitHub or sovereign forge https://tty.pt/git/) */
	const char *slug = NULL;
	if (strncasecmp(repo_url, "https://github.com/", 19) == 0)
		slug = repo_url + 19;
	else if (strncasecmp(repo_url, "https://tty.pt/git/", 19) == 0)
		slug = repo_url + 19;
	else
		return 0;

	const char *s1 = strchr(slug, '/');
	if (!s1 || s1 == slug || !s1[1])
		return 0;
	const char *s2 = strchr(s1 + 1, '/');
	size_t slug_len = s2 ? (size_t)(s2 - slug) : strlen(slug);
	if (slug_len > 4 && strncasecmp(slug + slug_len - 4, ".git", 4) == 0)
		slug_len -= 4;
	if (slug_len == 0 || slug_len > 128)
		return 0;

	const char *rest = NULL;
	size_t rest_len = 0;

	/* Pattern 1: https://raw.githubusercontent.com/<org>/<repo>/<branch>/<path> */
	const char *raw_pfx = "https://raw.githubusercontent.com/";
	size_t raw_pfx_len = 34;
	if (len > raw_pfx_len + slug_len + 1 &&
	    strncasecmp(url, raw_pfx, raw_pfx_len) == 0 &&
	    strncasecmp(url + raw_pfx_len, slug, slug_len) == 0 &&
	    url[raw_pfx_len + slug_len] == '/') {
		rest = url + raw_pfx_len + slug_len + 1;
		rest_len = len - (size_t)(rest - url);
	}

	/* Pattern 2: https://github.com/<org>/<repo>/(blob|raw)/<branch>/<path> */
	const char *gh_pfx = "https://github.com/";
	size_t gh_pfx_len = 19;
	if (!rest && len > gh_pfx_len + slug_len + 6 &&
	    strncasecmp(url, gh_pfx, gh_pfx_len) == 0 &&
	    strncasecmp(url + gh_pfx_len, slug, slug_len) == 0 &&
	    url[gh_pfx_len + slug_len] == '/') {
		const char *after_slug = url + gh_pfx_len + slug_len + 1;
		size_t alen = len - (size_t)(after_slug - url);
		if (alen > 5 && strncasecmp(after_slug, "blob/", 5) == 0) {
			rest = after_slug + 5;
			rest_len = alen - 5;
		} else if (alen > 4 && strncasecmp(after_slug, "raw/", 4) == 0) {
			rest = after_slug + 4;
			rest_len = alen - 4;
		}
	}

	if (!rest || rest_len == 0)
		return 0;

	/* Skip <branch>/ segment */
	const char *bslash = memchr(rest, '/', rest_len);
	if (!bslash)
		return 0;
	const char *rel = bslash + 1;
	size_t rel_len = rest_len - (size_t)(rel - rest);

	/* Strip query (?raw=true) and fragment (#...) */
	for (size_t i = 0; i < rel_len; i++) {
		if (rel[i] == '?' || rel[i] == '#') {
			rel_len = i;
			break;
		}
	}
	if (rel_len == 0)
		return 0;

	return normalize_rel_path("", rel, rel_len, out, out_cap) == 0;
}

/* Strict image URL allowlist:
 *   1. Local relative paths or single-slash site paths (never protocol-relative //)
 *   2. Repo-own GitHub raw/blob URLs (rewritten to local asset_base)
 *   3. Explicitly configured opts->allow_img_prefix (e.g. "https://img.shields.io/")
 * All other external image URLs are blocked. */
static int is_allowed_img_url(const char *url, size_t len, const md_render_opts_t *opts)
{
	while (len > 0 && isspace((unsigned char)*url)) { url++; len--; }
	while (len > 0 && isspace((unsigned char)url[len - 1])) len--;
	if (!is_safe_url(url, len))
		return 0;

	/* Reject protocol-relative external URLs like //evil.com/a.png */
	if (len >= 2 && url[0] == '/' && url[1] == '/')
		return 0;

	if (is_external_url(url, len)) {
		char rel[512];
		if (opts && opts->asset_base && opts->repo_url &&
		    try_extract_repo_asset_rel(opts->repo_url, url, len, rel, sizeof(rel)))
			return 1;
		if (opts && opts->allow_img_prefix && opts->allow_img_prefix[0]) {
			size_t plen = strlen(opts->allow_img_prefix);
			if (len >= plen && strncasecmp(url, opts->allow_img_prefix, plen) == 0)
				return 1;
		}
		return 0;
	}

	/* Reject any other URI scheme (e.g. file:, ftp:, blob:) */
	for (size_t i = 0; i < len && url[i] != '/' && url[i] != '?' && url[i] != '#'; i++) {
		if (url[i] == ':')
			return 0;
	}
	return 1;
}

static int emit_resolved_url(md_buf_t *out, const char *url, size_t len,
                             int is_asset, const md_render_opts_t *opts)
{
	/* Trim surrounding spaces */
	while (len > 0 && isspace((unsigned char)*url)) { url++; len--; }
	while (len > 0 && isspace((unsigned char)url[len - 1])) len--;

	if (is_asset && opts && opts->asset_base && opts->repo_url && is_external_url(url, len)) {
		char rel[512];
		if (try_extract_repo_asset_rel(opts->repo_url, url, len, rel, sizeof(rel))) {
			buf_puts(out, opts->asset_base);
			return buf_append_escaped(out, rel, strlen(rel));
		}
	}

	if (!opts || len == 0 ||
	    is_external_url(url, len) ||
	    (len > 7 && strncasecmp(url, "mailto:", 7) == 0) ||
	    url[0] == '/' || url[0] == '#') {
		return buf_append_escaped(out, url, len);
	}

	/* Split fragment (#...) if present */
	const char *frag = NULL;
	size_t frag_len = 0;
	size_t path_len = len;
	for (size_t i = 0; i < len; i++) {
		if (url[i] == '#') {
			frag = url + i;
			frag_len = len - i;
			path_len = i;
			break;
		}
	}

	char norm[512];
	if (normalize_rel_path(opts->cur_dir, url, path_len, norm, sizeof(norm)) != 0)
		return buf_append_escaped(out, url, len);

	size_t nlen = strlen(norm);
	if (is_asset) {
		if (opts->asset_base) {
			buf_puts(out, opts->asset_base);
			buf_append_escaped(out, norm, nlen);
			if (frag) buf_append_escaped(out, frag, frag_len);
			return 0;
		}
		return buf_append_escaped(out, url, len);
	}

	/* Link rewriting: relative *.md links -> software docs routes */
	if (has_ci_suffix(norm, nlen, ".md")) {
		if (strcasecmp(norm, "README.md") == 0 && opts->readme_url) {
			buf_puts(out, opts->readme_url);
			if (frag) buf_append_escaped(out, frag, frag_len);
			return 0;
		}
		if (opts->doc_base) {
			const char *doc_rel = norm;
			if (strncmp(norm, "docs/", 5) == 0)
				doc_rel = norm + 5;
			buf_puts(out, opts->doc_base);
			buf_append_escaped(out, doc_rel, strlen(doc_rel));
			if (frag) buf_append_escaped(out, frag, frag_len);
			return 0;
		}
	}

	/* Relative image links */
	if (opts->asset_base &&
	    (has_ci_suffix(norm, nlen, ".png") || has_ci_suffix(norm, nlen, ".svg") ||
	     has_ci_suffix(norm, nlen, ".jpg") || has_ci_suffix(norm, nlen, ".jpeg") ||
	     has_ci_suffix(norm, nlen, ".webp") || has_ci_suffix(norm, nlen, ".gif"))) {
		buf_puts(out, opts->asset_base);
		buf_append_escaped(out, norm, nlen);
		if (frag) buf_append_escaped(out, frag, frag_len);
		return 0;
	}

	return buf_append_escaped(out, url, len);
}

static int is_safe_dim(const char *s, size_t len)
{
	if (len == 0 || len > 8)
		return 0;
	for (size_t i = 0; i < len; i++) {
		if (isdigit((unsigned char)s[i]))
			continue;
		if (i == len - 1 && s[i] == '%' && i > 0)
			continue;
		return 0;
	}
	return 1;
}

/* Try to parse a safe HTML <img ...> tag starting at text[0] == '<'.
 * Whitelists ONLY src (validated), alt, width, height; rejects all other attrs.
 * Returns number of bytes consumed, or 0 if not a safe <img> tag. */
static size_t try_parse_img_tag(md_buf_t *out, const char *text, size_t len,
                                const md_render_opts_t *opts)
{
	if (len < 5 || strncasecmp(text, "<img", 4) != 0 ||
	    !(isspace((unsigned char)text[4]) || text[4] == '>' || text[4] == '/'))
		return 0;

	/* Find closing '>' */
	size_t gt = 4;
	char in_quote = 0;
	while (gt < len) {
		char c = text[gt];
		if (in_quote) {
			if (c == in_quote) in_quote = 0;
		} else {
			if (c == '"' || c == '\'') in_quote = c;
			else if (c == '>') break;
		}
		gt++;
	}
	if (gt >= len)
		return 0;

	const char *src = NULL; size_t src_len = 0;
	const char *alt = NULL; size_t alt_len = 0;
	const char *wid = NULL; size_t wid_len = 0;
	const char *hgt = NULL; size_t hgt_len = 0;

	size_t p = 4;
	while (p < gt) {
		while (p < gt && (isspace((unsigned char)text[p]) || text[p] == '/'))
			p++;
		if (p >= gt)
			break;
		size_t ns = p;
		while (p < gt && (isalnum((unsigned char)text[p]) || text[p] == '-' || text[p] == '_'))
			p++;
		size_t nl = p - ns;
		while (p < gt && isspace((unsigned char)text[p]))
			p++;
		if (p >= gt || text[p] != '=')
			continue;
		p++;
		while (p < gt && isspace((unsigned char)text[p]))
			p++;
		if (p >= gt)
			break;
		const char *vs = NULL;
		size_t vl = 0;
		if (text[p] == '"' || text[p] == '\'') {
			char q = text[p++];
			vs = text + p;
			while (p < gt && text[p] != q)
				p++;
			vl = (size_t)((text + p) - vs);
			if (p < gt && text[p] == q)
				p++;
		} else {
			vs = text + p;
			while (p < gt && !isspace((unsigned char)text[p]) && text[p] != '/')
				p++;
			vl = (size_t)((text + p) - vs);
		}

		if (nl == 3 && strncasecmp(text + ns, "src", 3) == 0) {
			src = vs; src_len = vl;
		} else if (nl == 3 && strncasecmp(text + ns, "alt", 3) == 0) {
			alt = vs; alt_len = vl;
		} else if (nl == 5 && strncasecmp(text + ns, "width", 5) == 0 && is_safe_dim(vs, vl)) {
			wid = vs; wid_len = vl;
		} else if (nl == 6 && strncasecmp(text + ns, "height", 6) == 0 && is_safe_dim(vs, vl)) {
			hgt = vs; hgt_len = vl;
		}
	}

	if (!src || !is_allowed_img_url(src, src_len, opts))
		return 0;

	buf_puts(out, "<img src=\"");
	emit_resolved_url(out, src, src_len, 1, opts);
	buf_puts(out, "\" alt=\"");
	if (alt)
		buf_append_escaped(out, alt, alt_len);
	buf_puts(out, "\"");
	if (wid) {
		buf_puts(out, " width=\"");
		buf_append_escaped(out, wid, wid_len);
		buf_puts(out, "\"");
	}
	if (hgt) {
		buf_puts(out, " height=\"");
		buf_append_escaped(out, hgt, hgt_len);
		buf_puts(out, "\"");
	}
	buf_puts(out, " class=\"md-img\">");
	return gt + 1;
}

static int parse_inline(md_buf_t *out, const char *text, size_t len,
                        const md_render_opts_t *opts)
{
	size_t i = 0;
	while (i < len) {
		/* Inline code: `...` */
		if (text[i] == '`') {
			size_t start = i + 1;
			size_t end = start;
			while (end < len && text[end] != '`')
				end++;
			if (end < len) {
				buf_puts(out, "<code>");
				buf_append_escaped(out, text + start, end - start);
				buf_puts(out, "</code>");
				i = end + 1;
				continue;
			}
		}

		/* Safe inline HTML <img ...> */
		if (text[i] == '<') {
			size_t consumed = try_parse_img_tag(out, text + i, len - i, opts);
			if (consumed > 0) {
				i += consumed;
				continue;
			}
		}

		/* Markdown image: ![alt](url) */
		if (text[i] == '!' && i + 1 < len && text[i + 1] == '[') {
			size_t astart = i + 2;
			size_t aend = astart;
			while (aend < len && text[aend] != ']') {
				if (text[aend] == '\\' && aend + 1 < len)
					aend += 2;
				else
					aend++;
			}
			if (aend < len && aend + 1 < len && text[aend + 1] == '(') {
				size_t ustart = aend + 2;
				size_t uend = ustart;
				int pdepth = 0;
				while (uend < len) {
					if (text[uend] == '(') pdepth++;
					else if (text[uend] == ')') {
						if (pdepth == 0) break;
						pdepth--;
					}
					uend++;
				}
				if (uend < len) {
					if (is_allowed_img_url(text + ustart, uend - ustart, opts)) {
						buf_puts(out, "<img src=\"");
						emit_resolved_url(out, text + ustart, uend - ustart, 1, opts);
						buf_puts(out, "\" alt=\"");
						buf_append_escaped(out, text + astart, aend - astart);
						buf_puts(out, "\" class=\"md-img\">");
					} else if (aend > astart) {
						buf_append_escaped(out, text + astart, aend - astart);
					}
					i = uend + 1;
					continue;
				}
			}
		}

		/* Markdown link: [text](url) — supports nested ![badge](img) labels */
		if (text[i] == '[') {
			size_t lstart = i + 1;
			size_t lend = lstart;
			int bdepth = 1;
			while (lend < len && bdepth > 0) {
				if (text[lend] == '\\' && lend + 1 < len) {
					lend += 2;
					continue;
				}
				if (text[lend] == '[') bdepth++;
				else if (text[lend] == ']') {
					bdepth--;
					if (bdepth == 0) break;
				}
				lend++;
			}
			if (bdepth == 0 && lend < len && lend + 1 < len && text[lend + 1] == '(') {
				size_t ustart = lend + 2;
				size_t uend = ustart;
				int pdepth = 0;
				while (uend < len) {
					if (text[uend] == '(') pdepth++;
					else if (text[uend] == ')') {
						if (pdepth == 0) break;
						pdepth--;
					}
					uend++;
				}
				if (uend < len) {
					size_t ulen = uend - ustart;
					if (is_safe_url(text + ustart, ulen)) {
						int is_ext = is_external_url(text + ustart, ulen);
						buf_puts(out, "<a href=\"");
						emit_resolved_url(out, text + ustart, ulen, 0, opts);
						if (is_ext)
							buf_puts(out, "\" target=\"_blank\" rel=\"noopener noreferrer\">");
						else
							buf_puts(out, "\">");
						parse_inline(out, text + lstart, lend - lstart, opts);
						buf_puts(out, "</a>");
						i = uend + 1;
						continue;
					}
				}
			}
		}

		/* Auto-link raw http:// and https:// URLs */
		if ((i == 0 || isspace((unsigned char)text[i - 1])) &&
		    (strncmp(text + i, "http://", 7) == 0 || strncmp(text + i, "https://", 8) == 0)) {
			size_t ustart = i;
			size_t uend = ustart;
			while (uend < len && !isspace((unsigned char)text[uend]) &&
			       text[uend] != ')' && text[uend] != '>' && text[uend] != ']' && text[uend] != '"')
				uend++;
			/* Trim trailing punctuation */
			while (uend > ustart && (text[uend - 1] == '.' || text[uend - 1] == ',' ||
			                        text[uend - 1] == ';' || text[uend - 1] == ':'))
				uend--;
			size_t ulen = uend - ustart;
			if (ulen > 0) {
				buf_puts(out, "<a href=\"");
				buf_append_escaped(out, text + ustart, ulen);
				buf_puts(out, "\" target=\"_blank\" rel=\"noopener noreferrer\">");
				buf_append_escaped(out, text + ustart, ulen);
				buf_puts(out, "</a>");
				i = uend;
				continue;
			}
		}

		/* Bold & Italic: ***text*** */
		if (i + 2 < len && text[i] == '*' && text[i + 1] == '*' && text[i + 2] == '*') {
			size_t start = i + 3;
			size_t end = start;
			while (end + 2 < len && !(text[end] == '*' && text[end + 1] == '*' && text[end + 2] == '*'))
				end++;
			if (end + 2 < len) {
				buf_puts(out, "<strong><em>");
				parse_inline(out, text + start, end - start, opts);
				buf_puts(out, "</em></strong>");
				i = end + 3;
				continue;
			}
		}

		/* Bold: **text** or __text__ */
		if (i + 1 < len && ((text[i] == '*' && text[i + 1] == '*') ||
		                    (text[i] == '_' && text[i + 1] == '_' &&
		                     (i == 0 || !isalnum((unsigned char)text[i - 1]))))) {
			char delim = text[i];
			size_t start = i + 2;
			size_t end = start;
			while (end + 1 < len && !(text[end] == delim && text[end + 1] == delim))
				end++;
			if (end + 1 < len && (delim == '*' || end + 2 >= len || !isalnum((unsigned char)text[end + 2]))) {
				buf_puts(out, "<strong>");
				parse_inline(out, text + start, end - start, opts);
				buf_puts(out, "</strong>");
				i = end + 2;
				continue;
			}
		}

		/* Italic: *text* or _text_ (respect word boundaries for '_' so snake_case stays intact) */
		if (text[i] == '*' ||
		    (text[i] == '_' && (i == 0 || !isalnum((unsigned char)text[i - 1])))) {
			char delim = text[i];
			size_t start = i + 1;
			size_t end = start;
			while (end < len && text[end] != delim)
				end++;
			if (end < len && end > start &&
			    (delim == '*' || end + 1 >= len || !isalnum((unsigned char)text[end + 1]))) {
				buf_puts(out, "<em>");
				parse_inline(out, text + start, end - start, opts);
				buf_puts(out, "</em>");
				i = end + 1;
				continue;
			}
		}

		/* Default: escape character */
		buf_append_escaped(out, text + i, 1);
		i++;
	}
	return 0;
}

/* ── GFM table helpers ────────────────────────────────────────── */

#define MD_MAX_COLS 16

static int is_table_sep_line(const char *l, size_t len, char aligns[MD_MAX_COLS], int *out_cols)
{
	if (!l || len < 3 || !memchr(l, '|', len))
		return 0;

	size_t i = 0;
	if (l[i] == '|') i++;
	size_t end = len;
	while (end > i && isspace((unsigned char)l[end - 1])) end--;
	if (end > i && l[end - 1] == '|') end--;

	int cols = 0;
	while (i <= end && cols < MD_MAX_COLS) {
		size_t cs = i;
		while (i < end && l[i] != '|') i++;
		size_t ce = i;
		if (i < end && l[i] == '|') i++;

		while (cs < ce && isspace((unsigned char)l[cs])) cs++;
		while (ce > cs && isspace((unsigned char)l[ce - 1])) ce--;
		if (cs >= ce)
			return 0;

		int left = 0, right = 0, dashes = 0;
		if (l[cs] == ':') { left = 1; cs++; }
		if (ce > cs && l[ce - 1] == ':') { right = 1; ce--; }
		for (size_t k = cs; k < ce; k++) {
			if (l[k] != '-')
				return 0;
			dashes++;
		}
		if (dashes < 1)
			return 0;

		if (left && right) aligns[cols] = 'c';
		else if (right) aligns[cols] = 'r';
		else if (left) aligns[cols] = 'l';
		else aligns[cols] = 0;
		cols++;
		if (i >= end)
			break;
	}

	if (cols < 1)
		return 0;
	*out_cols = cols;
	return 1;
}

static void emit_table_row(md_buf_t *out, const char *l, size_t len,
                           const char *tag, const char aligns[MD_MAX_COLS],
                           int ncols, const md_render_opts_t *opts)
{
	size_t i = 0;
	while (i < len && isspace((unsigned char)l[i])) i++;
	if (i < len && l[i] == '|') i++;
	size_t end = len;
	while (end > i && isspace((unsigned char)l[end - 1])) end--;
	if (end > i && l[end - 1] == '|' && !(end >= 2 && l[end - 2] == '\\'))
		end--;

	buf_puts(out, "<tr>");
	int col = 0;
	while (col < ncols) {
		size_t cs = i;
		int in_code = 0;
		while (i < end) {
			if (l[i] == '`') in_code = !in_code;
			else if (l[i] == '\\' && i + 1 < end) { i += 2; continue; }
			else if (l[i] == '|' && !in_code) break;
			i++;
		}
		size_t ce = i;
		if (i < end && l[i] == '|') i++;

		while (cs < ce && isspace((unsigned char)l[cs])) cs++;
		while (ce > cs && isspace((unsigned char)l[ce - 1])) ce--;

		buf_puts(out, "<");
		buf_puts(out, tag);
		if (aligns[col] == 'c') buf_puts(out, " style=\"text-align:center\"");
		else if (aligns[col] == 'r') buf_puts(out, " style=\"text-align:right\"");
		buf_puts(out, ">");
		if (ce > cs)
			parse_inline(out, l + cs, ce - cs, opts);
		buf_puts(out, "</");
		buf_puts(out, tag);
		buf_puts(out, ">");
		col++;
	}
	buf_puts(out, "</tr>\n");
}

static int is_center_p_open(const char *l, size_t len)
{
	if (len < 18 || strncasecmp(l, "<p", 2) != 0 || l[len - 1] != '>')
		return 0;
	/* Only accept <p align="center"> (or single quotes) with no extra attributes */
	size_t p = 2;
	while (p < len - 1 && isspace((unsigned char)l[p])) p++;
	if (p + 14 > len - 1 || strncasecmp(l + p, "align=", 6) != 0)
		return 0;
	p += 6;
	char q = l[p];
	if (q != '"' && q != '\'')
		return 0;
	p++;
	if (p + 7 > len - 1 || strncasecmp(l + p, "center", 6) != 0 || l[p + 6] != q)
		return 0;
	p += 7;
	while (p < len - 1 && isspace((unsigned char)l[p])) p++;
	return p == len - 1;
}

static int is_p_close(const char *l, size_t len)
{
	return len == 4 && strncasecmp(l, "</p>", 4) == 0;
}

static void peek_next_line(const char *p, const char **out_l, size_t *out_len)
{
	const char *s = p;
	while (*p && *p != '\n')
		p++;
	size_t len = (size_t)(p - s);
	if (len > 0 && s[len - 1] == '\r')
		len--;
	while (len > 0 && isspace((unsigned char)*s)) { s++; len--; }
	*out_l = s;
	*out_len = len;
}

static void close_blocks(md_buf_t *out, int *in_para, int *in_ul, int *in_ol, int *in_quote)
{
	if (*in_para) { buf_puts(out, "</p>\n"); *in_para = 0; }
	if (*in_ul) { buf_puts(out, "</ul>\n"); *in_ul = 0; }
	if (*in_ol) { buf_puts(out, "</ol>\n"); *in_ol = 0; }
	if (*in_quote) { buf_puts(out, "</blockquote>\n"); *in_quote = 0; }
}

char *markdown_to_html_opts(const char *md, const md_render_opts_t *opts)
{
	if (!md)
		return strdup("");

	md_buf_t out;
	if (buf_init(&out, 4096) != 0)
		return NULL;

	const char *p = md;
	int in_code_block = 0;
	int in_ul = 0;
	int in_ol = 0;
	int in_quote = 0;
	int in_para = 0;
	int in_center_p = 0;

	while (*p) {
		/* Find end of line */
		const char *line_start = p;
		while (*p && *p != '\n')
			p++;
		size_t line_len = (size_t)(p - line_start);
		if (line_len > 0 && line_start[line_len - 1] == '\r')
			line_len--;
		if (*p == '\n')
			p++;

		/* Check for fenced code block ``` */
		if (line_len >= 3 && strncmp(line_start, "```", 3) == 0) {
			if (in_code_block) {
				buf_puts(&out, "</code></pre>\n");
				in_code_block = 0;
			} else {
				close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);

				buf_puts(&out, "<pre><code");
				const char *lang = line_start + 3;
				while (lang < line_start + line_len && isspace((unsigned char)*lang))
					lang++;
				size_t lang_len = (size_t)((line_start + line_len) - lang);
				while (lang_len > 0 && isspace((unsigned char)lang[lang_len - 1]))
					lang_len--;
				if (lang_len > 0) {
					buf_puts(&out, " class=\"language-");
					buf_append_escaped(&out, lang, lang_len);
					buf_puts(&out, "\"");
				}
				buf_puts(&out, ">");
				in_code_block = 1;
			}
			continue;
		}

		if (in_code_block) {
			buf_append_escaped(&out, line_start, line_len);
			buf_putc(&out, '\n');
			continue;
		}

		/* Trim leading and trailing whitespace for block inspection */
		size_t trim_start = 0;
		while (trim_start < line_len && isspace((unsigned char)line_start[trim_start]))
			trim_start++;

		/* Blank line */
		if (trim_start == line_len) {
			close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);
			continue;
		}

		const char *l = line_start + trim_start;
		size_t llen = line_len - trim_start;
		while (llen > 0 && isspace((unsigned char)l[llen - 1]))
			llen--;

		/* Safe HTML <p align="center"> ... </p> blocks (GitHub README logos) */
		if (!in_center_p && is_center_p_open(l, llen)) {
			close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);
			buf_puts(&out, "<p class=\"md-align-center\">");
			in_center_p = 1;
			continue;
		}
		if (in_center_p) {
			if (is_p_close(l, llen)) {
				buf_puts(&out, "</p>\n");
				in_center_p = 0;
				continue;
			}
			parse_inline(&out, l, llen, opts);
			buf_putc(&out, '\n');
			continue;
		}

		/* GFM Table: header row containing '|' followed by separator row */
		if (memchr(l, '|', llen) != NULL) {
			const char *next_l = NULL;
			size_t next_len = 0;
			char aligns[MD_MAX_COLS];
			int ncols = 0;
			peek_next_line(p, &next_l, &next_len);
			if (is_table_sep_line(next_l, next_len, aligns, &ncols)) {
				close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);
				/* Consume separator line */
				while (*p && *p != '\n') p++;
				if (*p == '\n') p++;

				buf_puts(&out, "<div class=\"md-table-wrap\"><table>\n<thead>\n");
				emit_table_row(&out, l, llen, "th", aligns, ncols, opts);
				buf_puts(&out, "</thead>\n<tbody>\n");

				while (*p) {
					const char *rl = NULL;
					size_t rlen = 0;
					peek_next_line(p, &rl, &rlen);
					if (rlen == 0 || !memchr(rl, '|', rlen))
						break;
					const char *rs = p;
					while (*p && *p != '\n') p++;
					size_t raw_rlen = (size_t)(p - rs);
					if (raw_rlen > 0 && rs[raw_rlen - 1] == '\r') raw_rlen--;
					if (*p == '\n') p++;
					emit_table_row(&out, rs, raw_rlen, "td", aligns, ncols, opts);
				}

				buf_puts(&out, "</tbody>\n</table></div>\n");
				continue;
			}
		}

		/* Horizontal rule: --- or *** */
		if (llen >= 3 && ((l[0] == '-' && l[1] == '-' && l[2] == '-') ||
		                  (l[0] == '*' && l[1] == '*' && l[2] == '*'))) {
			size_t hr_idx = 0;
			char hr_char = l[0];
			while (hr_idx < llen && (l[hr_idx] == hr_char || isspace((unsigned char)l[hr_idx])))
				hr_idx++;
			if (hr_idx == llen) {
				close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);
				buf_puts(&out, "<hr>\n");
				continue;
			}
		}

		/* Headings: #, ##, ###, #### */
		if (l[0] == '#') {
			int level = 0;
			while (level < 6 && (size_t)level < llen && l[level] == '#')
				level++;
			if ((size_t)level < llen && l[level] == ' ') {
				close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);

				size_t hstart = (size_t)level + 1;
				while (hstart < llen && isspace((unsigned char)l[hstart]))
					hstart++;

				switch (level) {
				case 1: buf_puts(&out, "<h1>"); break;
				case 2: buf_puts(&out, "<h2>"); break;
				case 3: buf_puts(&out, "<h3>"); break;
				default: buf_puts(&out, "<h4>"); break;
				}
				parse_inline(&out, l + hstart, llen - hstart, opts);
				if (level == 1) buf_puts(&out, "</h1>\n");
				else if (level == 2) buf_puts(&out, "</h2>\n");
				else if (level == 3) buf_puts(&out, "</h3>\n");
				else buf_puts(&out, "</h4>\n");
				continue;
			}
		}

		/* Blockquote: > quote */
		if (l[0] == '>') {
			if (in_para) { buf_puts(&out, "</p>\n"); in_para = 0; }
			if (in_ul) { buf_puts(&out, "</ul>\n"); in_ul = 0; }
			if (in_ol) { buf_puts(&out, "</ol>\n"); in_ol = 0; }
			if (!in_quote) {
				buf_puts(&out, "<blockquote>\n");
				in_quote = 1;
			}
			size_t qstart = 1;
			while (qstart < llen && isspace((unsigned char)l[qstart]))
				qstart++;
			parse_inline(&out, l + qstart, llen - qstart, opts);
			buf_puts(&out, "<br>\n");
			continue;
		} else if (in_quote) {
			buf_puts(&out, "</blockquote>\n");
			in_quote = 0;
		}

		/* Unordered list item: - or * */
		if (llen >= 2 && (l[0] == '-' || l[0] == '*') && isspace((unsigned char)l[1])) {
			if (in_para) { buf_puts(&out, "</p>\n"); in_para = 0; }
			if (in_ol) { buf_puts(&out, "</ol>\n"); in_ol = 0; }
			if (!in_ul) {
				buf_puts(&out, "<ul>\n");
				in_ul = 1;
			}
			size_t istart = 2;
			while (istart < llen && isspace((unsigned char)l[istart]))
				istart++;
			buf_puts(&out, "  <li>");
			parse_inline(&out, l + istart, llen - istart, opts);
			buf_puts(&out, "</li>\n");
			continue;
		}

		/* Ordered list item: 1. , 2. etc. */
		int is_ol_item = 0;
		size_t num_digits = 0;
		while (num_digits < llen && isdigit((unsigned char)l[num_digits]))
			num_digits++;
		if (num_digits > 0 && num_digits + 1 < llen && l[num_digits] == '.' && isspace((unsigned char)l[num_digits + 1]))
			is_ol_item = 1;

		if (is_ol_item) {
			if (in_para) { buf_puts(&out, "</p>\n"); in_para = 0; }
			if (in_ul) { buf_puts(&out, "</ul>\n"); in_ul = 0; }
			if (!in_ol) {
				buf_puts(&out, "<ol>\n");
				in_ol = 1;
			}
			size_t istart = num_digits + 2;
			while (istart < llen && isspace((unsigned char)l[istart]))
				istart++;
			buf_puts(&out, "  <li>");
			parse_inline(&out, l + istart, llen - istart, opts);
			buf_puts(&out, "</li>\n");
			continue;
		}

		/* If we were in a list and hit normal text, close list */
		if (in_ul) { buf_puts(&out, "</ul>\n"); in_ul = 0; }
		if (in_ol) { buf_puts(&out, "</ol>\n"); in_ol = 0; }

		/* Paragraph line */
		if (!in_para) {
			buf_puts(&out, "<p>");
			in_para = 1;
		} else {
			buf_putc(&out, ' ');
		}
		parse_inline(&out, l, llen, opts);
	}

	if (in_code_block) buf_puts(&out, "</code></pre>\n");
	if (in_center_p) buf_puts(&out, "</p>\n");
	close_blocks(&out, &in_para, &in_ul, &in_ol, &in_quote);

	return out.data;
}

char *markdown_to_html(const char *md)
{
	return markdown_to_html_opts(md, NULL);
}
