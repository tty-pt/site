#ifndef SOFTWARE_MAN_H
#define SOFTWARE_MAN_H

#include <stddef.h>

/**
 * @brief Metadata extracted from a man(7) .TH header line.
 */
typedef struct {
	char title[128];
	char section[16];
	char date[64];
	char source[64];
	char manual[64];
} man_meta_t;

/**
 * @brief Optional rendering parameters for intra-package cross-linking.
 */
typedef struct {
	const char *href_prefix;   /* e.g. "/software/axil-nd/man/" or NULL */
	const char *const *pages;  /* available filenames in man/ (e.g. "ban.10") */
	size_t page_count;
} man_render_opts_t;

/**
 * @brief Parse a man(7) roff document into a sanitized HTML fragment.
 *
 * Supports Doxygen-generated man(3)/man(1) pages and hand-written man(7) pages:
 * - Header & sections: .TH, .SH, .SS
 * - Paragraphs & breaks: .PP, .P, .LP, .br, .sp
 * - Preformatted blocks: .nf / .fi
 * - Lists & definitions: .TP, .IP (bullets & tagged definitions)
 * - Indentation: .RS / .RE, .in +/-N, .ti
 * - Font macros: .B, .I, .BR, .RB, .BI, .IB, .RI, .IR
 * - Inline escapes: \fB, \fI, \fR, \fP, \fC, \f(BI, \-, \&, \(bu, \\, \"
 * - Intra-package cross-links for matching name(section) references
 * - Full HTML entity escaping to prevent XSS
 *
 * @param roff     Man(7) input string (UTF-8).
 * @param opts     Optional cross-linking configuration (may be NULL).
 * @param meta_out Optional output struct populated from .TH (may be NULL).
 * @return Dynamically allocated HTML string (caller must free()), or NULL on OOM.
 */
char *man_to_html(const char *roff, const man_render_opts_t *opts, man_meta_t *meta_out);

#endif /* SOFTWARE_MAN_H */
