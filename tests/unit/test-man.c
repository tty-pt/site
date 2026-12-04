#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../mods/software/man.h"

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz < 0) {
		fclose(f);
		return NULL;
	}
	char *buf = malloc((size_t)sz + 1);
	if (!buf) {
		fclose(f);
		return NULL;
	}
	size_t n = fread(buf, 1, (size_t)sz, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static void test_th_and_sections(void)
{
	const char *roff =
		".TH \"ttypt/sample.h\" 3 \"sample\" \"v1.0\" \"Library Manual\" \\\" -*- nroff -*-\n"
		".ad l\n"
		".nh\n"
		".SH NAME\n"
		"ttypt/sample.h \\- Public API for libsample\\&.\n"
		".SH \"Detailed Description\"\n"
		".SS \"Enumerations\"\n"
		".PP\n"
		"First paragraph.\n"
		".PP\n"
		"Second paragraph.\n";

	man_meta_t meta;
	char *html = man_to_html(roff, NULL, &meta);
	assert(html != NULL);
	assert(strcmp(meta.title, "ttypt/sample.h") == 0);
	assert(strcmp(meta.section, "3") == 0);
	assert(strcmp(meta.date, "sample") == 0);
	assert(strcmp(meta.source, "v1.0") == 0);
	assert(strcmp(meta.manual, "Library Manual") == 0);

	assert(strstr(html, "<header class=\"man-header\">") != NULL);
	assert(strstr(html, "ttypt/sample.h(3)") != NULL);
	assert(strstr(html, "Library Manual") != NULL);
	assert(strstr(html, "<h2>NAME</h2>") != NULL);
	assert(strstr(html, "ttypt/sample.h - Public API for libsample.") != NULL);
	assert(strstr(html, "<h2>Detailed Description</h2>") != NULL);
	assert(strstr(html, "<h3>Enumerations</h3>") != NULL);
	assert(strstr(html, "<p>First paragraph.</p>") != NULL);
	assert(strstr(html, "<p>Second paragraph.</p>") != NULL);
	assert(strstr(html, "-*- nroff -*-") == NULL);
	assert(strstr(html, "\\&") == NULL);
	free(html);
}

static void test_font_macros_and_inline(void)
{
	const char *roff =
		".PP\n"
		"Run\n"
		".B loadmod libnd-core\n"
		"with\n"
		".IR player ,\n"
		"or\n"
		".RB ( grant \" bob 0\" )\n"
		"and\n"
		".BI world \" N\"\n"
		"plus \\fBbold\\fP, \\fIital\\fP, \\f(BIboth\\fP, \\fCcode\\fP, \\fRplain\\fP.\n";

	char *html = man_to_html(roff, NULL, NULL);
	assert(html != NULL);
	assert(strstr(html, "<strong>loadmod</strong> <strong>libnd-core</strong>") != NULL);
	assert(strstr(html, "<em>player</em>,") != NULL);
	assert(strstr(html, "(<strong>grant</strong> bob 0<strong>)</strong>") != NULL);
	assert(strstr(html, "<strong>world</strong><em> N</em>") != NULL);
	assert(strstr(html, "<strong>bold</strong>") != NULL);
	assert(strstr(html, "<em>ital</em>") != NULL);
	assert(strstr(html, "<strong><em>both</em></strong>") != NULL);
	assert(strstr(html, "<code>code</code>") != NULL);
	assert(strstr(html, "plain.") != NULL);
	free(html);
}

static void test_lists_tp_ip_nf_indent(void)
{
	const char *roff =
		".SH OPTIONS\n"
		".TP\n"
		"\\f(BISAMPLE_TIER_AUTO \\fP\n"
		"Route writes automatically.\n"
		".TP\n"
		".B -v\n"
		"Verbose mode.\n"
		".PP\n"
		"Bullets:\n"
		".IP \"\\(bu\" 2\n"
		"Item one\n"
		".IP \\(bu\n"
		"Item two\n"
		".PP\n"
		".nf\n"
		"int x = a < b && c > d;\n"
		"return x;\n"
		".fi\n"
		".RS 4\n"
		"Indented line.\n"
		".RE\n";

	char *html = man_to_html(roff, NULL, NULL);
	assert(html != NULL);
	assert(strstr(html, "<dl class=\"man-dl\">") != NULL);
	assert(strstr(html, "<dt><strong><em>SAMPLE_TIER_AUTO </em></strong></dt>") != NULL);
	assert(strstr(html, "<dd>Route writes automatically.</dd>") != NULL);
	assert(strstr(html, "<dt><strong>-v</strong></dt>") != NULL);
	assert(strstr(html, "<dd>Verbose mode.</dd>") != NULL);
	assert(strstr(html, "<ul>") != NULL);
	assert(strstr(html, "<li>Item one</li>") != NULL);
	assert(strstr(html, "<li>Item two</li>") != NULL);
	assert(strstr(html, "<pre><code>int x = a &lt; b &amp;&amp; c &gt; d;\nreturn x;</code></pre>") != NULL);
	assert(strstr(html, "<div class=\"man-indent\">") != NULL);
	assert(strstr(html, "Indented line.") != NULL);
	free(html);
}

static void test_cross_linking(void)
{
	const char *pages[] = { "ban.10", "unban.10", "target.10", "grant.10" };
	man_render_opts_t opts = {
		.href_prefix = "/software/axil-nd/man/",
		.pages = pages,
		.page_count = sizeof(pages) / sizeof(pages[0]),
	};

	const char *roff =
		".PP\n"
		"See \\fBtarget\\fP(10) and \\fBnonexistent\\fP(10).\n"
		".SH SEE ALSO\n"
		".BR unban,target,missing (10)\n";

	char *html = man_to_html(roff, &opts, NULL);
	assert(html != NULL);
	assert(strstr(html, "<a class=\"man-ref\" href=\"/software/axil-nd/man/target.10\"><strong>target</strong>(10)</a>") != NULL);
	assert(strstr(html, "<strong>nonexistent</strong>(10)") != NULL);
	assert(strstr(html, "href=\"/software/axil-nd/man/nonexistent.10\"") == NULL);
	assert(strstr(html, "<a class=\"man-ref\" href=\"/software/axil-nd/man/unban.10\"><strong>unban</strong>(10)</a>") != NULL);
	assert(strstr(html, "<strong>missing</strong>(10)") != NULL);
	assert(strstr(html, "href=\"/software/axil-nd/man/missing.10\"") == NULL);
	free(html);
}

static void test_xss_escaping(void)
{
	const char *roff =
		".TH \"<script>alert(1)</script>\" 3\n"
		".SH \"<b>Evil</b>\"\n"
		".PP\n"
		"<img src=x onerror=\"alert('xss')\"> & \\fB<script>\\fP\n";

	char *html = man_to_html(roff, NULL, NULL);
	assert(html != NULL);
	assert(strstr(html, "<script>") == NULL);
	assert(strstr(html, "<img ") == NULL);
	assert(strstr(html, "<b>Evil</b>") == NULL);
	assert(strstr(html, "&lt;script&gt;alert(1)&lt;/script&gt;") != NULL);
	assert(strstr(html, "&lt;img src=x onerror=&quot;alert(&#39;xss&#39;)&quot;&gt;") != NULL);
	free(html);
}

static void test_real_corpus(const char *repo_root)
{
	char path[1024];

	/* 1. Doxygen-generated man(3) page: external/libbud/man/bud.h.3 */
	snprintf(path, sizeof(path), "%s/external/libbud/man/bud.h.3", repo_root);
	char *bud_roff = slurp(path);
	if (bud_roff) {
		man_meta_t meta;
		char *html = man_to_html(bud_roff, NULL, &meta);
		assert(html != NULL);
		assert(strcmp(meta.title, "bud/bud.h") == 0);
		assert(strcmp(meta.section, "3") == 0);
		assert(strstr(html, "<h2>NAME</h2>") != NULL);
		assert(strstr(html, "<h2>SYNOPSIS</h2>") != NULL);
		assert(strstr(html, "bud_field_desc") != NULL);
		assert(strstr(html, "BUD_NODE_ELEMENT") != NULL);
		assert(strstr(html, "<dl class=\"man-dl\">") != NULL);
		assert(strstr(html, "\\fB") == NULL);
		assert(strstr(html, "\\&") == NULL);
		free(html);
		free(bud_roff);
	}

	/* 2. Hand-written man(10) pages from external/axil-nd/man/ */
	const char *nd_pages[] = { "ban.10", "unban.10", "target.10", "grant.10", "modules.10", "loadmod.10", "modlist.10", "sh.10" };
	man_render_opts_t nd_opts = {
		.href_prefix = "/software/axil-nd/man/",
		.pages = nd_pages,
		.page_count = sizeof(nd_pages) / sizeof(nd_pages[0]),
	};

	const char *samples[] = { "ban.10", "modules.10", "grant.10" };
	for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
		snprintf(path, sizeof(path), "%s/external/axil-nd/man/%s", repo_root, samples[i]);
		char *roff = slurp(path);
		if (!roff)
			continue;
		man_meta_t meta;
		char *html = man_to_html(roff, &nd_opts, &meta);
		assert(html != NULL);
		assert(meta.title[0] != '\0');
		assert(strcmp(meta.section, "10") == 0);
		assert(strstr(html, "<h2>NAME</h2>") != NULL);
		assert(strstr(html, "<h2>SEE ALSO</h2>") != NULL);
		assert(strstr(html, "<a class=\"man-ref\"") != NULL);
		assert(strstr(html, "\\fB") == NULL);
		assert(strstr(html, "\\fP") == NULL);
		free(html);
		free(roff);
	}
}

int main(int argc, char **argv)
{
	const char *repo_root = (argc > 1 && argv[1][0]) ? argv[1] : ".";
	test_th_and_sections();
	test_font_macros_and_inline();
	test_lists_tp_ip_nf_indent();
	test_cross_linking();
	test_xss_escaping();
	test_real_corpus(repo_root);
	printf("All man(7) parser tests passed!\n");
	return 0;
}
