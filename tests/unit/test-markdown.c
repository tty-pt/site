#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "../../mods/software/markdown.h"

static void test_headings(void)
{
	const char *md = "# Title\n## Section\n### Sub\n#### Subsub\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<h1") != NULL);
	assert(strstr(html, "Title</h1>") != NULL);
	assert(strstr(html, "<h2") != NULL);
	assert(strstr(html, "Section</h2>") != NULL);
	assert(strstr(html, "<h3") != NULL);
	assert(strstr(html, "Sub</h3>") != NULL);
	assert(strstr(html, "<h4") != NULL);
	assert(strstr(html, "Subsub</h4>") != NULL);
	free(html);
	printf("PASS: test_headings\n");
}

static void test_formatting(void)
{
	const char *md = "This is **bold** and *italic* and `code`.\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<strong>bold</strong>") != NULL);
	assert(strstr(html, "<em>italic</em>") != NULL);
	assert(strstr(html, "<code>code</code>") != NULL);
	free(html);
	printf("PASS: test_formatting\n");
}

static void test_links(void)
{
	const char *md = "Visit [GitHub](https://github.com/tty-pt/corm) for code.\n"
	                 "Or direct link: https://github.com/tty-pt/site\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<a href=\"https://github.com/tty-pt/corm\"") != NULL);
	assert(strstr(html, "target=\"_blank\"") != NULL);
	assert(strstr(html, "GitHub</a>") != NULL);
	assert(strstr(html, "<a href=\"https://github.com/tty-pt/site\"") != NULL);
	free(html);
	printf("PASS: test_links\n");
}

static void test_code_blocks(void)
{
	const char *md = "```c\n#include <stdio.h>\nint main() { return 0; }\n```\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<pre><code class=\"language-c\">") != NULL);
	assert(strstr(html, "&lt;stdio.h&gt;") != NULL);
	assert(strstr(html, "return 0;") != NULL);
	free(html);
	printf("PASS: test_code_blocks\n");
}

static void test_lists(void)
{
	const char *md = "- First item\n- Second item\n\n1. Number one\n2. Number two\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<ul>") != NULL);
	assert(strstr(html, "<li>First item</li>") != NULL);
	assert(strstr(html, "</ul>") != NULL);
	assert(strstr(html, "<ol>") != NULL);
	assert(strstr(html, "<li>Number one</li>") != NULL);
	assert(strstr(html, "</ol>") != NULL);
	free(html);
	printf("PASS: test_lists\n");
}

static void test_escaping(void)
{
	const char *md = "Dangerous <script>alert('xss')</script> & \"quotes\"\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<script>") == NULL);
	assert(strstr(html, "&lt;script&gt;") != NULL);
	assert(strstr(html, "&amp;") != NULL);
	assert(strstr(html, "&quot;") != NULL);
	free(html);
	printf("PASS: test_escaping\n");
}

static void test_images_and_badges(void)
{
	const md_render_opts_t opts = {
		.readme_url = "/software/libcorm",
		.doc_base = "/software/libcorm/docs/",
		.asset_base = "/software/libcorm/files/",
		.cur_dir = "",
		.repo_url = "https://github.com/tty-pt/libcorm",
		.allow_img_prefix = "https://img.shields.io/",
	};
	const char *md =
		"<p align=\"center\">\n"
		"  <img src=\"assets/logo.png\" alt=\"libcorm logo\" width=\"220\" />\n"
		"</p>\n\n"
		"<img src=\"https://raw.githubusercontent.com/tty-pt/libcorm/main/assets/logo.png\" alt=\"raw logo\" width=\"200\" />\n"
		"<img src=\"https://github.com/tty-pt/libcorm/blob/main/usage.gif?raw=true\" width=\"512\" />\n"
		"[![npm](https://img.shields.io/badge/npm-@tty--pt/corm-CB3837)](npm/README.md)\n"
		"See [API](docs/API.md#funcs) and [changelog](CHANGELOG.md).\n";
	char *html = markdown_to_html_opts(md, &opts);
	assert(html != NULL);
	assert(strstr(html, "<p class=\"md-align-center\">") != NULL);
	assert(strstr(html, "src=\"/software/libcorm/files/assets/logo.png\"") != NULL);
	assert(strstr(html, "src=\"/software/libcorm/files/usage.gif\"") != NULL);
	assert(strstr(html, "raw.githubusercontent.com") == NULL);
	assert(strstr(html, "width=\"220\"") != NULL);
	assert(strstr(html, "<a href=\"/software/libcorm/docs/npm/README.md\"><img src=\"https://img.shields.io/badge/npm-@tty--pt/corm-CB3837\" alt=\"npm\"") != NULL);
	assert(strstr(html, "<a href=\"/software/libcorm/docs/API.md#funcs\">API</a>") != NULL);
	assert(strstr(html, "<a href=\"/software/libcorm/docs/CHANGELOG.md\">changelog</a>") != NULL);
	free(html);

	/* From nested npm/README.md back to root README.md and sibling docs */
	const md_render_opts_t sub_opts = {
		.readme_url = "/software/libcorm",
		.doc_base = "/software/libcorm/docs/",
		.asset_base = "/software/libcorm/files/",
		.cur_dir = "npm/",
		.repo_url = "https://github.com/tty-pt/libcorm",
		.allow_img_prefix = "https://img.shields.io/",
	};
	const char *sub_md = "Back to [main README](../README.md) or ![logo](../assets/logo.png).\n";
	char *sub_html = markdown_to_html_opts(sub_md, &sub_opts);
	assert(sub_html != NULL);
	assert(strstr(sub_html, "<a href=\"/software/libcorm\">main README</a>") != NULL);
	assert(strstr(sub_html, "src=\"/software/libcorm/files/assets/logo.png\"") != NULL);
	free(sub_html);
	printf("PASS: test_images_and_badges\n");
}

static void test_tables_and_identifiers(void)
{
	const char *md =
		"| Function | Alignment | Description |\n"
		"| :--- | :---: | ---: |\n"
		"| `corm_open` | center | Calls corm_open_v2_fast |\n";
	char *html = markdown_to_html(md);
	assert(html != NULL);
	assert(strstr(html, "<table>") != NULL);
	assert(strstr(html, "<thead>") != NULL);
	assert(strstr(html, "<th>Function</th>") != NULL);
	assert(strstr(html, "<td style=\"text-align:center\">center</td>") != NULL);
	assert(strstr(html, "<td style=\"text-align:right\">Calls corm_open_v2_fast</td>") != NULL);
	assert(strstr(html, "<em>open</em>") == NULL);
	free(html);
	printf("PASS: test_tables_and_identifiers\n");
}

static void test_img_xss_and_external_rejected(void)
{
	const md_render_opts_t opts = {
		.readme_url = "/software/libcorm",
		.doc_base = "/software/libcorm/docs/",
		.asset_base = "/software/libcorm/files/",
		.cur_dir = "",
		.repo_url = "https://github.com/tty-pt/libcorm",
		.allow_img_prefix = "https://img.shields.io/",
	};
	const char *md =
		"<img src=\"javascript:alert(1)\" onerror=\"alert(2)\" />\n"
		"<img src=\"assets/ok.png\" onerror=\"alert(3)\" width=\"100\" />\n"
		"<img src=\"https://evil.example/track.png\" alt=\"evil\" />\n"
		"<img src=\"//evil.example/proto.png\" alt=\"proto\" />\n"
		"<img src=\"https://raw.githubusercontent.com/other/repo/main/x.png\" alt=\"other\" />\n"
		"![blocked](https://evil.example/pic.jpg)\n"
		"![no-shields-without-opt](https://img.shields.io/badge/a-b-red)\n";
	char *html = markdown_to_html_opts(md, &opts);
	assert(html != NULL);
	assert(strstr(html, "javascript:") == NULL || strstr(html, "&lt;img src=&quot;javascript:") != NULL);
	assert(strstr(html, "onerror=\"alert(3)\"") == NULL);
	assert(strstr(html, "<img src=\"/software/libcorm/files/assets/ok.png\" alt=\"\" width=\"100\"") != NULL);
	assert(strstr(html, "<img src=\"https://evil.example") == NULL);
	assert(strstr(html, "<img src=\"//evil.example") == NULL);
	assert(strstr(html, "<img src=\"https://raw.githubusercontent.com/other") == NULL);
	assert(strstr(html, "blocked") != NULL);
	free(html);

	/* Without allow_img_prefix, even img.shields.io is blocked */
	char *strict_html = markdown_to_html("![badge](https://img.shields.io/badge/a-b-red)\n");
	assert(strict_html != NULL);
	assert(strstr(strict_html, "<img") == NULL);
	assert(strstr(strict_html, "badge") != NULL);
	free(strict_html);
	printf("PASS: test_img_xss_and_external_rejected\n");
}

int main(void)
{
	printf("Running Markdown parser unit tests...\n");
	test_headings();
	test_formatting();
	test_links();
	test_code_blocks();
	test_lists();
	test_escaping();
	test_images_and_badges();
	test_tables_and_identifiers();
	test_img_xss_and_external_rejected();
	printf("All Markdown unit tests passed successfully!\n");
	return 0;
}
