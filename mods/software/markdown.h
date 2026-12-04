#ifndef SOFTWARE_MARKDOWN_H
#define SOFTWARE_MARKDOWN_H

#include <stddef.h>

typedef struct {
	const char *readme_url;       /* e.g. "/software/libcorm" (target for relative README.md) */
	const char *doc_base;         /* e.g. "/software/libcorm/docs/" (base for relative *.md links) */
	const char *asset_base;       /* e.g. "/software/libcorm/files/" (base for relative image srcs) */
	const char *cur_dir;          /* e.g. "" for README.md, "npm/" for npm/README.md */
	const char *repo_url;         /* e.g. "https://github.com/tty-pt/libcorm" (rewrites own GitHub raw/blob images to asset_base) */
	const char *allow_img_prefix; /* optional explicit external image prefix, e.g. "https://img.shields.io/" */
} md_render_opts_t;

/**
 * @brief Parse a Markdown document into safe HTML with optional relative URL rewriting.
 *
 * Supports:
 * - Headings: #, ##, ###, ####
 * - Unordered lists: - item, * item
 * - Ordered lists: 1. item
 * - GFM tables: | col | col | with alignment separator rows
 * - Fenced code blocks: ```lang ... ```
 * - Inline code: `code`
 * - Images: ![alt](url) and safe <p align="center"><img .../></p> logo tags
 * - Links: [label](url) (including nested badge images) and raw https:// / http:// URLs
 * - Bold: **text** or __text__
 * - Italic: *text* or _text_ (word-boundary aware for snake_case identifiers)
 * - Blockquotes: > quote
 * - Horizontal rules: --- or ***
 * - Paragraphs with automatic line grouping
 * - Full HTML entity escaping for all non-whitelisted tags to prevent XSS
 *
 * @param md   Markdown input string (UTF-8).
 * @param opts Optional URL rewriting context (may be NULL).
 * @return Dynamically allocated HTML string (caller must free with free()),
 *         or NULL on OOM.
 */
char *markdown_to_html_opts(const char *md, const md_render_opts_t *opts);

/**
 * @brief Convenience wrapper calling markdown_to_html_opts(md, NULL).
 */
char *markdown_to_html(const char *md);

#endif /* SOFTWARE_MARKDOWN_H */
