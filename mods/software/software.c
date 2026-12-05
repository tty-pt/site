#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ttypt/xy-mod.h>
#include <ttypt/axil.h>
#include <ttypt/corm.h>

#include "../index/index.h"
#include "../common/common.h"
#include "../i18n/i18n.h"
#include "../source/source.h"
#include "../auth/auth.h"
#include "fields.h"
#include "dict.h"
#include "markdown.h"
#include "man.h"

#include "site_ui.h"

bud_node *software_render_detail_body(
	const software_cache_t *meta, const char *rendered_html,
	const char *owner, const char *id,
	const char *forge_url,
	const software_doc_entry_t *docs, size_t doc_count,
	const software_doc_entry_t *mans, size_t man_count);

bud_node *software_render_man_page(
	const software_cache_t *meta, const char *id,
	const char *page_name, const char *man_label,
	const char *rendered_html,
	const software_doc_entry_t *mans, size_t man_count);

bud_node *software_render_doc_page(
	const software_cache_t *meta, const char *id,
	const char *doc_label, const char *rendered_html,
	const software_doc_entry_t *docs, size_t doc_count);

bud_node *software_render_featured_strip(const char *active_category);

/* ── Meta reader & safe sub-doc scanning ──────────────────────── */

static void software_meta_read(const char *path, software_cache_t *m)
{
	source_meta_read(path, software_fields, SOFTWARE_FIELD_COUNT, m, sizeof(*m));
}

static int is_safe_doc_name(const char *s)
{
	if (!s || !s[0] || s[0] == '.')
		return 0;
	size_t len = 0;
	for (const char *p = s; *p; p++, len++) {
		unsigned char c = (unsigned char)*p;
		if (len >= 127)
			return 0;
		if (c == '/' || c == '\\')
			return 0;
		if (c == '.' && p[1] == '.')
			return 0;
		if (!(isalnum(c) || c == '.' || c == '_' || c == '-' || c == '+'))
			return 0;
	}
	return 1;
}

static int doc_entry_cmp(const void *a, const void *b)
{
	const software_doc_entry_t *ea = (const software_doc_entry_t *)a;
	const software_doc_entry_t *eb = (const software_doc_entry_t *)b;
	return strcmp(ea->name, eb->name);
}

/* Parse a man filename like "mm.h.3" or "ban.10" into label "mm.h(3)" and section "3".
 * Returns 1 if it has a valid numeric section suffix, 0 otherwise. */
static int parse_man_filename(const char *fname, char *label, size_t label_sz,
                              char *section, size_t section_sz)
{
	const char *dot = strrchr(fname, '.');
	if (!dot || dot == fname || !isdigit((unsigned char)dot[1]))
		return 0;
	for (const char *p = dot + 1; *p; p++) {
		if (!isalnum((unsigned char)*p))
			return 0;
	}
	size_t base_len = (size_t)(dot - fname);
	snprintf(section, section_sz, "%s", dot + 1);
	snprintf(label, label_sz, "%.*s(%s)", (int)base_len, fname, dot + 1);
	return 1;
}

static int is_safe_rel_path(const char *s)
{
	if (!s || !s[0] || s[0] == '/')
		return 0;
	size_t total = 0;
	int depth = 0;
	const char *p = s;
	while (*p) {
		const char *seg = p;
		size_t slen = 0;
		while (*p && *p != '/') {
			unsigned char c = (unsigned char)*p;
			if (slen >= 127 || total >= 200)
				return 0;
			if (c == '\\')
				return 0;
			if (c == '.' && p[1] == '.')
				return 0;
			if (!(isalnum(c) || c == '.' || c == '_' || c == '-' || c == '+'))
				return 0;
			p++;
			slen++;
			total++;
		}
		if (slen == 0 || seg[0] == '.')
			return 0;
		depth++;
		if (depth > 4)
			return 0;
		if (*p == '/') {
			p++;
			total++;
			if (!*p)
				return 0; /* trailing slash not allowed */
		}
	}
	return depth > 0;
}

static int extract_subroute_tail(int fd, const char *id, const char *segment,
                                 char *out, size_t out_sz)
{
	char uri[512] = { 0 };
	if (axil_env_get(fd, uri, sizeof(uri), "DOCUMENT_URI") != 0)
		return -1;
	char *q = strchr(uri, '?');
	if (q)
		*q = '\0';

	char prefix[256];
	int plen = snprintf(prefix, sizeof(prefix), "/software/%s/%s/", id, segment);
	if (plen <= 0 || (size_t)plen >= sizeof(prefix))
		return -1;
	if (strncmp(uri, prefix, (size_t)plen) != 0)
		return -1;

	const char *tail = uri + plen;
	if (!tail[0] || strlen(tail) >= out_sz)
		return -1;
	snprintf(out, out_sz, "%s", tail);
	return 0;
}

static void software_scan_docs_rec(const char *base_dir, const char *rel_prefix,
                                   int depth, software_doc_entry_t *out,
                                   size_t *count, size_t max)
{
	if (depth > 3 || *count >= max)
		return;

	char dir_path[PATH_MAX];
	if (rel_prefix && rel_prefix[0]) {
		if ((size_t)snprintf(dir_path, sizeof(dir_path), "%s/%s", base_dir, rel_prefix) >= sizeof(dir_path))
			return;
	} else {
		if ((size_t)snprintf(dir_path, sizeof(dir_path), "%s", base_dir) >= sizeof(dir_path))
			return;
	}

	DIR *d = opendir(dir_path);
	if (!d)
		return;

	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && *count < max) {
		const char *name = ent->d_name;
		if (!is_safe_doc_name(name))
			continue;

		char full[PATH_MAX];
		if ((size_t)snprintf(full, sizeof(full), "%s/%s", dir_path, name) >= sizeof(full))
			continue;

		struct stat st;
		if (stat(full, &st) != 0)
			continue;

		char rel[128];
		if (rel_prefix && rel_prefix[0]) {
			if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", rel_prefix, name) >= sizeof(rel))
				continue;
		} else {
			if ((size_t)snprintf(rel, sizeof(rel), "%s", name) >= sizeof(rel))
				continue;
		}

		if (S_ISDIR(st.st_mode)) {
			software_scan_docs_rec(base_dir, rel, depth + 1, out, count, max);
			continue;
		}
		if (!S_ISREG(st.st_mode))
			continue;

		size_t rlen = strlen(rel);
		if (rlen <= 3 || strcasecmp(rel + rlen - 3, ".md") != 0)
			continue;

		software_doc_entry_t *e = &out[*count];
		memset(e, 0, sizeof(*e));
		snprintf(e->name, sizeof(e->name), "%s", rel);
		snprintf(e->label, sizeof(e->label), "%.*s", (int)(rlen - 3), rel);
		(*count)++;
	}
	closedir(d);
}

static size_t software_scan_dir(const char *item_path, const char *subdir,
                                int is_man, software_doc_entry_t *out, size_t max)
{
	char dir_path[PATH_MAX];
	if (item_child_path(item_path, subdir, dir_path, sizeof(dir_path)) != 0)
		return 0;

	if (!is_man) {
		size_t count = 0;
		software_scan_docs_rec(dir_path, "", 0, out, &count, max);
		if (count > 1)
			qsort(out, count, sizeof(*out), doc_entry_cmp);
		return count;
	}

	DIR *d = opendir(dir_path);
	if (!d)
		return 0;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max) {
		const char *name = ent->d_name;
		if (!is_safe_doc_name(name))
			continue;

		char full[PATH_MAX];
		if ((size_t)snprintf(full, sizeof(full), "%s/%s", dir_path, name) >= sizeof(full))
			continue;

		struct stat st;
		if (stat(full, &st) != 0 || !S_ISREG(st.st_mode))
			continue;

		software_doc_entry_t *e = &out[count];
		memset(e, 0, sizeof(*e));
		if (!parse_man_filename(name, e->label, sizeof(e->label),
		                        e->section, sizeof(e->section)))
			continue;
		snprintf(e->name, sizeof(e->name), "%s", name);
		count++;
	}
	closedir(d);

	if (count > 1)
		qsort(out, count, sizeof(*out), doc_entry_cmp);
	return count;
}

/* ── HTTP handlers ────────────────────────────────────────────── */

static int
software_detail_auth(int fd, char *body, const item_ctx_t *ctx, void *user_data)
{
	(void)body;
	(void)user_data;
	char owner[64] = { 0 };

	software_cache_t meta;
	memset(&meta, 0, sizeof(meta));
	software_meta_read(ctx->item_path, &meta);

	if (!meta.title[0])
		return respond_error(fd, 404, "Software not found");

	char readme_url[256], doc_base[256], asset_base[256];
	snprintf(readme_url, sizeof(readme_url), "/software/%s", ctx->id);
	snprintf(doc_base, sizeof(doc_base), "/software/%s/docs/", ctx->id);
	snprintf(asset_base, sizeof(asset_base), "/software/%s/files/", ctx->id);
	md_render_opts_t md_opts = {
		.readme_url = readme_url,
		.doc_base = doc_base,
		.asset_base = asset_base,
		.cur_dir = "",
		.repo_url = meta.repo_url[0] ? meta.repo_url : NULL,
		.allow_img_prefix = "https://img.shields.io/",
	};

	char content_path[PATH_MAX];
	item_child_path(
	        ctx->item_path, "README.md", content_path,
	        sizeof(content_path));
	char *readme_md = slurp_file(content_path);
	char *rendered_html = markdown_to_html_opts(readme_md ? readme_md : "", &md_opts);
	free(readme_md);

	item_owner_read(ctx->item_path, owner, sizeof(owner));

	software_doc_entry_t docs[SOFTWARE_MAX_DOCS];
	software_doc_entry_t mans[SOFTWARE_MAX_DOCS];
	size_t doc_count = software_scan_dir(ctx->item_path, "docs", 0, docs, SOFTWARE_MAX_DOCS);
	size_t man_count = software_scan_dir(ctx->item_path, "man", 1, mans, SOFTWARE_MAX_DOCS);

	/* Check if a public bare repository exists in local forge */
	char forge_url[256] = { 0 };
	{
		const char *groot = getenv("TTYPT_GIT_ROOT");
		if (!groot || !groot[0])
			groot = "var/git";
		char mpath[PATH_MAX];
		if (is_safe_doc_name(ctx->id) &&
		    (size_t)snprintf(mpath, sizeof(mpath), "%s/tty-pt/%s.git/ttypt-meta",
		                     groot, ctx->id) < sizeof(mpath))
		{
			FILE *mfp = fopen(mpath, "r");
			if (mfp) {
				char line[256];
				int is_pub = 0;
				while (fgets(line, sizeof(line), mfp)) {
					if (strncmp(line, "private=0", 9) == 0 &&
					    (line[9] == '\0' || line[9] == '\n' || line[9] == '\r'))
						is_pub = 1;
				}
				fclose(mfp);
				if (is_pub)
					snprintf(forge_url, sizeof(forge_url), "/git/tty-pt/%s", ctx->id);
			}
		}
	}

	bud_node *frag = software_render_detail_body(
	        &meta, rendered_html, owner, ctx->id,
	        forge_url[0] ? forge_url : NULL,
	        docs, doc_count, mans, man_count);
	free(rendered_html);

	if (!frag)
		return server_error(fd, "OOM");

	respond_allow_img_src(fd, "https://img.shields.io");
	return site_ui_respond_item_detail(fd, ctx, "software", meta.title, frag);
}

static int software_detail_handler(int fd, char *body)
{
	return with_module_item_access(
	        fd, body, "software", 0, NULL, NULL, software_detail_auth, NULL);
}

static int
software_man_auth(int fd, char *body, const item_ctx_t *ctx, void *user_data)
{
	(void)body;
	(void)user_data;

	software_cache_t meta;
	memset(&meta, 0, sizeof(meta));
	software_meta_read(ctx->item_path, &meta);
	if (!meta.title[0])
		return respond_error(fd, 404, "Software not found");

	char page[128] = { 0 };
	if (axil_param(fd, "page", page, sizeof(page)) <= 0 || !is_safe_doc_name(page))
		return respond_error(fd, 400, "Invalid manual page name");

	char rel[256];
	snprintf(rel, sizeof(rel), "man/%s", page);
	char man_path[PATH_MAX];
	if (item_child_path(ctx->item_path, rel, man_path, sizeof(man_path)) != 0)
		return respond_error(fd, 400, "Invalid manual page path");

	char *roff = slurp_file(man_path);
	if (!roff)
		return respond_error(fd, 404, "Manual page not found");

	if (axil_req_param_bool(fd, NULL, "raw", 0)) {
		int rc = axil_respond_plain(fd, 200, roff);
		free(roff);
		return rc;
	}

	software_doc_entry_t mans[SOFTWARE_MAX_DOCS];
	size_t man_count = software_scan_dir(ctx->item_path, "man", 1, mans, SOFTWARE_MAX_DOCS);
	const char *page_names[SOFTWARE_MAX_DOCS];
	for (size_t i = 0; i < man_count; i++)
		page_names[i] = mans[i].name;

	char href_prefix[256];
	snprintf(href_prefix, sizeof(href_prefix), "/software/%s/man/", ctx->id);
	man_render_opts_t opts = {
		.href_prefix = href_prefix,
		.pages = page_names,
		.page_count = man_count,
	};

	man_meta_t mmeta;
	char *rendered_html = man_to_html(roff, &opts, &mmeta);
	free(roff);
	if (!rendered_html)
		return server_error(fd, "OOM");

	char man_label[160];
	char sec_tmp[16];
	if (mmeta.title[0] && mmeta.section[0])
		snprintf(man_label, sizeof(man_label), "%s(%s)", mmeta.title, mmeta.section);
	else if (!parse_man_filename(page, man_label, sizeof(man_label), sec_tmp, sizeof(sec_tmp)))
		snprintf(man_label, sizeof(man_label), "%s", page);

	bud_node *frag = software_render_man_page(
	        &meta, ctx->id, page, man_label, rendered_html, mans, man_count);
	free(rendered_html);
	if (!frag)
		return server_error(fd, "OOM");

	char page_title[384];
	char req_path[384];
	snprintf(page_title, sizeof(page_title), "%s — %s", man_label, meta.title);
	snprintf(req_path, sizeof(req_path), "/software/%s/man/%s", ctx->id, page);

	return site_ui_respond_page(
	        fd, page_title, req_path, "📖", ctx->username, NULL, "software", frag);
}

static int software_man_handler(int fd, char *body)
{
	return with_module_item_access(
	        fd, body, "software", 0, NULL, NULL, software_man_auth, NULL);
}

static int
software_doc_auth(int fd, char *body, const item_ctx_t *ctx, void *user_data)
{
	(void)body;
	(void)user_data;

	software_cache_t meta;
	memset(&meta, 0, sizeof(meta));
	software_meta_read(ctx->item_path, &meta);
	if (!meta.title[0])
		return respond_error(fd, 404, "Software not found");

	char doc[208] = { 0 };
	if (extract_subroute_tail(fd, ctx->id, "docs", doc, sizeof(doc)) != 0 ||
	    !is_safe_rel_path(doc))
		return respond_error(fd, 400, "Invalid documentation name");

	char fname[224];
	char doc_label[208];
	size_t dlen = strlen(doc);
	if (dlen > 3 && strcasecmp(doc + dlen - 3, ".md") == 0) {
		snprintf(fname, sizeof(fname), "%s", doc);
		snprintf(doc_label, sizeof(doc_label), "%.*s", (int)(dlen - 3), doc);
	} else {
		snprintf(fname, sizeof(fname), "%s.md", doc);
		snprintf(doc_label, sizeof(doc_label), "%s", doc);
	}

	char rel[256];
	snprintf(rel, sizeof(rel), "docs/%s", fname);
	char doc_path[PATH_MAX];
	if (item_child_path(ctx->item_path, rel, doc_path, sizeof(doc_path)) != 0)
		return respond_error(fd, 400, "Invalid documentation path");

	char *raw_md = slurp_file(doc_path);
	if (!raw_md)
		return respond_error(fd, 404, "Documentation page not found");

	char cur_dir[208] = { 0 };
	const char *last_slash = strrchr(fname, '/');
	if (last_slash) {
		size_t dsz = (size_t)(last_slash - fname) + 1;
		if (dsz < sizeof(cur_dir)) {
			memcpy(cur_dir, fname, dsz);
			cur_dir[dsz] = '\0';
		}
	}

	char readme_url[256], doc_base[256], asset_base[256];
	snprintf(readme_url, sizeof(readme_url), "/software/%s", ctx->id);
	snprintf(doc_base, sizeof(doc_base), "/software/%s/docs/", ctx->id);
	snprintf(asset_base, sizeof(asset_base), "/software/%s/files/", ctx->id);
	md_render_opts_t md_opts = {
		.readme_url = readme_url,
		.doc_base = doc_base,
		.asset_base = asset_base,
		.cur_dir = cur_dir,
		.repo_url = meta.repo_url[0] ? meta.repo_url : NULL,
		.allow_img_prefix = "https://img.shields.io/",
	};

	char *rendered_html = markdown_to_html_opts(raw_md, &md_opts);
	free(raw_md);
	if (!rendered_html)
		return server_error(fd, "OOM");

	software_doc_entry_t docs[SOFTWARE_MAX_DOCS];
	size_t doc_count = software_scan_dir(ctx->item_path, "docs", 0, docs, SOFTWARE_MAX_DOCS);

	bud_node *frag = software_render_doc_page(
	        &meta, ctx->id, doc_label, rendered_html, docs, doc_count);
	free(rendered_html);
	if (!frag)
		return server_error(fd, "OOM");

	char page_title[384];
	char req_path[384];
	snprintf(page_title, sizeof(page_title), "%s — %s", doc_label, meta.title);
	snprintf(req_path, sizeof(req_path), "/software/%s/docs/%s", ctx->id, doc_label);

	respond_allow_img_src(fd, "https://img.shields.io");
	return site_ui_respond_page(
	        fd, page_title, req_path, "📄", ctx->username, NULL, "software", frag);
}

static int software_doc_handler(int fd, char *body)
{
	return with_module_item_access(
	        fd, body, "software", 0, NULL, NULL, software_doc_auth, NULL);
}

static int
software_file_auth(int fd, char *body, const item_ctx_t *ctx, void *user_data)
{
	(void)body;
	(void)user_data;

	char file_rel[208] = { 0 };
	if (extract_subroute_tail(fd, ctx->id, "files", file_rel, sizeof(file_rel)) != 0 ||
	    !is_safe_rel_path(file_rel))
		return respond_error(fd, 400, "Invalid asset path");

	char rel[256];
	snprintf(rel, sizeof(rel), "files/%s", file_rel);
	char full_path[PATH_MAX];
	if (item_child_path(ctx->item_path, rel, full_path, sizeof(full_path)) != 0)
		return respond_error(fd, 400, "Invalid asset path");

	return axil_respond_file(fd, full_path, "png,jpg,jpeg,svg,webp,gif");
}

static int software_file_handler(int fd, char *body)
{
	return with_module_item_access(
	        fd, body, "software", 0, NULL, NULL, software_file_auth, NULL);
}

static int ct_token_eq(const char *a, const char *b)
{
	size_t la = strlen(a);
	size_t lb = strlen(b);
	size_t max_len = la > lb ? la : lb;
	volatile unsigned char diff = (unsigned char)(la != lb);
	for (size_t i = 0; i < max_len; i++) {
		unsigned char ca = i < la ? (unsigned char)a[i] : 0;
		unsigned char cb = i < lb ? (unsigned char)b[i] : 0;
		diff |= (unsigned char)(ca ^ cb);
	}
	return diff == 0;
}

static int software_reload_handler(int fd, char *body)
{
	(void)body;
	const char *expected = getenv("SOFTWARE_RELOAD_TOKEN");
	if (!expected || !expected[0])
		return respond_json(fd, 503, "{\"error\":\"reload disabled\"}");

	char auth[512] = { 0 };
	if (axil_header_get(fd, "Authorization", auth, sizeof(auth)) != 0 ||
	    strncmp(auth, "Bearer ", 7) != 0 ||
	    !ct_token_eq(auth + 7, expected))
		return respond_json(fd, 401, "{\"error\":\"unauthorized\"}");

	char id[128] = { 0 };
	if (axil_param(fd, "id", id, sizeof(id)) <= 0 || !is_safe_doc_name(id))
		return respond_json(fd, 400, "{\"error\":\"invalid software id\"}");

	if (source_refresh_row(fd, "software.items", id) != 0)
		return respond_json(fd, 404, "{\"error\":\"software entry not found\"}");

	char resp[256];
	snprintf(resp, sizeof(resp), "{\"ok\":true,\"id\":\"%s\"}", id);
	return respond_json(fd, 200, resp);
}

static const source_list_field_t software_list_fields[] = {
	{ "title", "Software" },
	{ "category", "Category" },
	{ "version", "Version" },
	{ "summary", "Summary" },
	{ "owner", "Maintainer" },
};

static const source_list_view_t software_list_view = {
	"software",
	software_list_fields,
	sizeof(software_list_fields) / sizeof(software_list_fields[0]),
	NULL,
	NULL,
	NULL,
	NULL,
};

static int software_list_handler(int fd, char *body)
{
	char qs[512] = { 0 };
	list_state_t state;
	const char *username;
	const char *lang;
	const char *active_cat = "";
	char *banner_html = NULL;
	int rc;

	(void)body;
	lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");
	username = get_request_user(fd);

	memset(&state, 0, sizeof(state));
	snprintf(state.module, sizeof(state.module), "%s", "software");
	snprintf(state.username, sizeof(state.username), "%s", username ? username : "");
	snprintf(state.lang, sizeof(state.lang), "%s", lang ? lang : "en");

	list_fill_state(&state, "software.items", qs, 1);

	for (int i = 0; i < state.ncols; i++) {
		if (strcmp(state.cols[i].key, "category") == 0) {
			active_cat = state.cols[i].current;
			break;
		}
	}

	bud_node *strip = software_render_featured_strip(active_cat);
	if (strip) {
		banner_html = bud_render_html(strip);
		bud_free(strip);
	}

	rc = list_respond_page_banner(
	        fd, &state, "software", username ? username : "", banner_html);
	if (banner_html)
		bud_free_string(banner_html);
	return rc;
}

void xy_install(void)
{
	xy_load("./mods/index/index");

	i18n_register_dict(software_dict, SOFTWARE_DICT_COUNT);

	index_module_init(&(index_module_def_t){
	        .name = "software",
	        .display_name = "Software",
	        .schema = software_fields,
	        .field_count = SOFTWARE_FIELD_COUNT,
	        .record_size = sizeof(software_cache_t),
	        .items_path = "var/software",
	        .list_view = &software_list_view,
	        .handlers = { .detail = software_detail_handler },
	        .body_file = "README.md",
	        .media_exts = "png,jpg,jpeg,svg,webp,gif",
	        .nav_subtitle = "Pure-C libraries, tools & docs",
	});

	axil_register_handler("GET:/software", software_list_handler);
	axil_register_handler("GET:/software/", software_list_handler);
	axil_register_handler("GET:/software/:id/man/:page", software_man_handler);
	axil_register_handler("GET:/software/:id/docs/*", software_doc_handler);
	axil_register_handler("GET:/software/:id/files/*", software_file_handler);
	axil_register_handler("POST:/software/:id/reload", software_reload_handler);
}
