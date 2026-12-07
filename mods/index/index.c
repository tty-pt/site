#include <stdio.h>
#include <limits.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ttypt/corm.h>
#include <ttypt/xy-mod.h>
#include <ttypt/axil.h>

#include "./../common/common.h"
#include "./../i18n/i18n.h"
#include "./../source/source.h"
#include "./../mpfd/mpfd.h"
#include "./../auth/auth.h"

#include "index-types.h"

#define MAX_MODULES 64

static int index_add_get_handler(int fd, char *body);
static int index_generic_edit_get_handler(int fd, char *body);
static int index_delete_get_handler(int fd, char *body);
static int index_delete_handler(int fd, char *body);
int index_add_item(int fd, char *body, char *id_out, size_t id_len);

static char modules_json[256 * MAX_MODULES], *modules_json_end = modules_json;

static size_t modules_rem = sizeof(modules_json), modules_count = 0;

static unsigned module_hd;

static char module_names[MAX_MODULES][256];
static char module_titles[MAX_MODULES][256];
static char module_subtitles[MAX_MODULES][128];
static unsigned module_hds[MAX_MODULES];
static void (*module_cleanups[MAX_MODULES])(const char *id);
static size_t module_slot_count = 0;

#include "ux/all.c"
#include "list_fill.c"

int index_update_json(const char *id, const char *title)
{
	long offset;
	char id_esc[512], title_esc[512];

	if (modules_count >= MAX_MODULES)
		return -1;

	snprintf(
	        module_names[modules_count], sizeof(module_names[0]), "%s", id);
	snprintf(
	        module_titles[modules_count], sizeof(module_titles[0]), "%s",
	        title);

	axil_json_escape(id, id_esc, sizeof(id_esc));
	axil_json_escape(title, title_esc, sizeof(title_esc));

	offset = snprintf(
	        modules_json_end, modules_rem,
	        "%c{"
	        "\"id\":\"%s\","
	        "\"title\":\"%s\"}",
	        (modules_count ? ',' : '['), id_esc, title_esc);

	if (offset < 0)
		return -1;

	modules_json_end += offset;
	modules_rem -= offset;
	modules_json_end[0] = ']';
	modules_json_end[1] = '\0';

	modules_count++;

	return 0;
}

static const char *index_name(int fd)
{
	static __thread char uri[256];
	char *module;

	axil_env_get(fd, uri, sizeof(uri), "DOCUMENT_URI");
	module = strchr(uri + 1, '/');
	if (module)
		*module = '\0';
	module = uri + 1;
	return module;
}

/*
 * XY hook: create an index item from a parsed multipart form on fd/body.
 * Performs auth check, creates the item directory, writes the title file,
 * records ownership, and updates the in-memory index.
 * Writes the generated id into id_out (up to id_len bytes).
 * On error, sends the error response itself and returns non-zero.
 * On success returns 0 and id_out is populated — caller must redirect.
 */
XY_IMPL(int, index_add_item,
	int, fd,
	char *, body,
	char *, id_out,
	size_t, id_len)
{
	char title[256], id[256], path[1024];
	int parse_result, title_len;
	const char *module;
	unsigned hd;

	const char *username = get_request_user(fd);
	if (require_login(fd, username))
		return 1;

	parse_result = mpfd_parse(fd, body);
	if (parse_result == -1)
		return respond_error(fd, 415, "Expected multipart/form-data");

	if (csrf_check_mpfd(fd))
		return 1;

	title_len = mpfd_get("title", title, sizeof(title));
	if (title_len <= 0)
		return bad_request(fd, "Missing title");

	axil_slugify(title, (size_t)title_len, id, sizeof(id));
	module = index_name(fd);

	if (item_path_build(fd, module, id, path, sizeof(path)) != 0)
		return server_error(fd, "Failed to resolve item path");

	int r = mkdir(path, 0755);
	if (r == -1 && errno == EEXIST)
		return respond_error(
		        fd, 409, "An item with that title already exists");
	if (r == -1)
		return respond_error(
		        fd, 403, "You don't have permissions for that");

	if (module_item_owner_record(fd, module, id, username) != 0) {
		item_remove_path_recursive(path);
		return server_error(fd, "Failed to record ownership");
	}

	if (write_meta_file(path, "title", title, (size_t)title_len) != 0) {
		item_remove_path_recursive(path);
		return respond_error(
		        fd, 403, "You don't have permissions for that");
	}

	{
		char dataset_id[512];
		snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);
		if (source_refresh_row(fd, dataset_id, id) != 0) {
			item_remove_path_recursive(path);
			return server_error(fd, "Failed to refresh item");
		}
	}

	snprintf(id_out, id_len, "%s", id);
	return 0;
}

static int list_respond_page_impl(
	int fd,
	list_state_t *state,
	const char *module,
	const char *username,
	const char *banner_html)
{
	bud_node *layout = NULL;
	char *json = NULL;
	int rc = -1;

	if (!state || !module) {
		if (fd >= 0)
			respond_error(fd, 500, "Internal Server Error");
		return -1;
	}

	if (fd >= 0) {
		char accept[256] = { 0 };
		char qs[512] = { 0 };
		axil_header_get(fd, "Accept", accept, sizeof(accept));
		axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");

		/* Binary table stream (HYLT wire protocol) */
		if (strstr(qs, "format=bin") != NULL ||
		    (accept[0] && strstr(accept, "application/octet-stream") != NULL)) {
			size_t bin_budget = 65536 +
			        (size_t)state->nids * (size_t)(state->ncols * 512 + 128) +
			        (size_t)state->nopts * 512;
			if (bin_budget < 262144)
				bin_budget = 262144;
			void *bin_buf = malloc(bin_budget);
			if (bin_buf) {
				int bin_sz = list_state_to_bin(state, bin_buf, bin_budget);
				if (bin_sz > 0) {
					rc = respond_bin(fd, 200, bin_buf, (size_t)bin_sz);
					free(bin_buf);
					goto cleanup;
				}
				free(bin_buf);
			}
			respond_error(fd, 500, "Binary Serialization Error");
			rc = -1;
			goto cleanup;
		}

		if (strstr(qs, "format=json") != NULL ||
		    (accept[0] && strstr(accept, "application/json") != NULL)) {
			size_t json_budget =
			        8192 +
			        (size_t)state->nids * (size_t)(state->ncols * 512 + 128) +
			        (size_t)state->nopts * 256;
			json = malloc(json_budget);
			if (json && list_state_to_json(state, json, json_budget) == 0) {
				rc = respond_json(fd, 200, json);
				goto cleanup;
			}
			free(json);
			json = NULL;
		}
	}

	site_ui_set_locale(state->lang[0] ? state->lang : "en");
	layout = list_render(state);
	if (!layout) {
		axil_respond(fd, 500, "Internal Server Error");
		goto cleanup;
	}

	char title[128];
	snprintf(title, sizeof(title), "%ss", state->display_name);
	if (title[0] >= 'a')
		title[0] -= 32;

	char path[256];
	snprintf(path, sizeof(path), "/%s/", module);

	char bin_src[512];
	char qs[512] = { 0 };
	if (fd >= 0)
		axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");

	if (qs[0]) {
		char clean_qs[512] = { 0 };
		const char *p = qs;
		size_t cpos = 0;
		while (*p) {
			const char *amp = strchr(p, '&');
			size_t seg = amp ? (size_t)(amp - p) : strlen(p);
			if (seg > 0 && strncmp(p, "format=", 7) != 0) {
				if (cpos > 0 && cpos + 1 < sizeof(clean_qs))
					clean_qs[cpos++] = '&';
				size_t cp = (cpos + seg < sizeof(clean_qs) - 1) ? seg : (sizeof(clean_qs) - 1 - cpos);
				memcpy(clean_qs + cpos, p, cp);
				cpos += cp;
				clean_qs[cpos] = '\0';
			}
			p += seg;
			if (*p == '&') p++;
		}
		if (clean_qs[0])
			snprintf(bin_src, sizeof(bin_src), "/%s/?%s&format=bin", module, clean_qs);
		else
			snprintf(bin_src, sizeof(bin_src), "/%s/?format=bin", module);
	} else {
		snprintf(bin_src, sizeof(bin_src), "/%s/?format=bin", module);
	}

	if (banner_html && banner_html[0]) {
		char *list_html = bud_render_hydrated_html(layout);
		bud_free(layout);
		layout = NULL;
		if (!list_html) {
			axil_respond(fd, 500, "Internal Server Error");
			goto cleanup;
		}
		size_t blen = strlen(banner_html);
		size_t llen = strlen(list_html);
		char *combined = malloc(blen + llen + 2);
		if (!combined) {
			bud_free_string(list_html);
			axil_respond(fd, 500, "Internal Server Error");
			goto cleanup;
		}
		memcpy(combined, banner_html, blen);
		combined[blen] = '\n';
		memcpy(combined + blen + 1, list_html, llen + 1);
		bud_free_string(list_html);
		bud_node *raw = bud_raw(combined);
		rc = site_ui_respond_with_state_preload(
		        fd, ui_t(title), path, site_ui_module_icon(module),
		        username, bin_src, NULL, "list", raw);
		bud_free(raw);
		free(combined);
	} else {
		rc = site_ui_respond_with_state_preload(
		        fd, ui_t(title), path, site_ui_module_icon(module),
		        username, bin_src, NULL, "list", layout);
		bud_free(layout);
		layout = NULL;
	}

cleanup:
	free(json);
	list_fill_free(state);
	return rc;
}

XY_IMPL(int, list_respond_page,
	int, fd,
	list_state_t *, state,
	const char *, module,
	const char *, username)
{
	return list_respond_page_impl(fd, state, module, username, NULL);
}

XY_IMPL(int, list_respond_page_banner,
	int, fd,
	list_state_t *, state,
	const char *, module,
	const char *, username,
	const char *, banner_html)
{
	return list_respond_page_impl(fd, state, module, username, banner_html);
}

static int idx_render_list_bud(
        int fd, const char *module, const char *query_str, const char *username)
{
	char dataset_id[256];
	list_state_t state;
	bud_node *layout;
	char title[128];
	char path[256];
	char *extra_head = NULL;
	int rc;

	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);

	memset(&state, 0, sizeof(state));
	snprintf(
	        state.module, sizeof(state.module), "%s", module ? module : "");
	snprintf(
	        state.username, sizeof(state.username), "%s",
	        username ? username : "");
	snprintf(state.lang, sizeof(state.lang), "%s", lang);
	snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);

	/* Filler parses params, whitelists the qs into state.query, queries
	 * and slices. On query failure it leaves nids/total at 0 with the
	 * column metadata intact so the chrome still renders (empty page). */
	list_fill_state(&state, dataset_id, query_str, 1);

	/* One render path: serialize state -> JSON, render, respond. */
	rc = list_respond_page(fd, &state, module, username);
	return rc;
}

XY_IMPL(int, index_render_list,
	int, fd,
	unsigned, hd,
	index_format_fn, fmt)
{
	char query[512] = { 0 };
	const char *username;

	(void)hd;
	(void)fmt;
	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	axil_env_get(fd, query, sizeof(query), "QUERY_STRING");
	username = get_request_user(fd);
	return idx_render_list_bud(
	        fd, index_name(fd), query, username ? username : "");
}

static int index_list_handler(int fd, char *body)
{
	const char *module;
	unsigned hd;

	(void)body;
	module = index_name(fd);
	hd = *(unsigned *)corm_get(module_hd, module);
	return index_render_list(fd, hd, NULL);
}

static int index_generic_add_handler(int fd, char *body)
{
	char id[256] = { 0 };
	char title[256] = { 0 };
	const char *module = index_name(fd);
	char items_path[512];
	char dataset_id[512];

	const char *username = get_request_user(fd);
	if (require_login(fd, username))
		return 1;

	if (mpfd_parse(fd, body) == -1)
		return respond_error(fd, 415, "Expected multipart/form-data");
	if (csrf_check_mpfd(fd))
		return 1;

	int title_len = mpfd_get("title", title, sizeof(title));
	if (title_len <= 0)
		return bad_request(fd, "Missing title");

	axil_slugify(title, (size_t)title_len, id, sizeof(id));
	snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);

	if (item_path_build(fd, module, id, items_path, sizeof(items_path)) !=
	    0)
		return server_error(fd, "Failed to resolve item path");

	if (mkdir(items_path, 0755) == -1) {
		if (errno == EEXIST)
			return respond_error(
			        fd, 409,
			        "An item with that title already exists");
		return respond_error(
		        fd, 403, "Failed to create item directory");
	}

	if (module_item_owner_record(fd, module, id, username) != 0) {
		item_remove_path_recursive(items_path);
		return server_error(fd, "Failed to record ownership");
	}

	unsigned data_handle = source_parse_form(dataset_id);
	if (!data_handle) {
		item_remove_path_recursive(items_path);
		return server_error(fd, "OOM");
	}

	if (source_update_item(fd, dataset_id, id, data_handle) != 0) {
		corm_close(data_handle);
		item_remove_path_recursive(items_path);
		return server_error(fd, "Failed to save item data");
	}
	corm_close(data_handle);

	return redirect_to_item(fd, module, id);
}

static int index_generic_edit_authorized(
        int fd, char *body, const item_ctx_t *ctx, void *user)
{
	(void)user;
	char dataset_id[512];
	char items_path[512];
	const char *module = index_name(fd);

	if (mpfd_parse(fd, body) == -1) {
		return respond_error(fd, 415, "Expected multipart/form-data");
	}
	if (csrf_check_mpfd(fd))
		return 1;

	snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);

	unsigned data_handle = source_parse_form(dataset_id);
	if (!data_handle)
		return server_error(fd, "OOM");

	int rc = source_update_item(fd, dataset_id, ctx->id, data_handle);
	corm_close(data_handle);
	if (rc != 0) {
		return server_error(fd, "Failed to update item data");
	}

	return redirect_to_item(fd, module, ctx->id);
}

static int index_generic_edit_handler(int fd, char *body)
{
	const char *module = index_name(fd);

	return with_module_item_access(
	        fd, body, module, ICTX_NEED_LOGIN | ICTX_NEED_OWNERSHIP, NULL,
	        NULL, index_generic_edit_authorized, NULL);
}

XY_IMPL(unsigned, index_open,
	const char *, name,
	const char *, dataset_name,
	index_cleanup_fn, cleanup,
	index_detail_handler_fn, detail_handler,
	index_handler_fn, add_handler,
	index_handler_fn, edit_get_handler,
	index_handler_fn, edit_post_handler,
	const char *, url_slug)
{
	struct dirent *entry;
	char buf[PATH_MAX / 2];
	char id[256] = { 0 };
	char doc_root[256] = { 0 };
	DIR *dir;

	resolve_doc_root(0, doc_root, sizeof(doc_root));

	unsigned hd = source_get_data_hd(dataset_name);
	if (!hd)
		return CM_MISS;

	if (url_slug && url_slug[0])
		snprintf(id, sizeof(id), "%s", url_slug);
	else
		axil_slugify(name, strlen(name), id, sizeof(id));
	index_update_json(id, name);
	if (module_path_build(doc_root, id, buf, sizeof(buf)) != 0)
		return CM_MISS;
	mkdir(buf, 0755);
	if (module_items_path_build(doc_root, id, buf, sizeof(buf)) != 0)
		return CM_MISS;
	mkdir(buf, 0755);

	dir = opendir(buf);
	if (!dir) {
		perror("opendir");
		return CM_MISS;
	}
	closedir(dir);

	snprintf(buf, sizeof(buf), "POST:/%s/add", id);
	axil_register_handler(
	        buf, add_handler ? add_handler : index_generic_add_handler);

	snprintf(buf, sizeof(buf), "GET:/%s/add", id);
	axil_register_handler(buf, index_add_get_handler);

	snprintf(buf, sizeof(buf), "GET:/%s", id);
	axil_register_handler(buf, index_list_handler);

	snprintf(buf, sizeof(buf), "GET:/%s/", id);
	axil_register_handler(buf, index_list_handler);

	if (detail_handler) {
		snprintf(buf, sizeof(buf), "GET:/%s/:id", id);
		axil_register_handler(buf, detail_handler);
	}

	snprintf(buf, sizeof(buf), "GET:/%s/:id/delete", id);
	axil_register_handler(buf, index_delete_get_handler);

	snprintf(buf, sizeof(buf), "POST:/%s/:id/delete", id);
	axil_register_handler(buf, index_delete_handler);

	snprintf(buf, sizeof(buf), "GET:/%s/:id/edit", id);
	axil_register_handler(
	        buf, edit_get_handler ? edit_get_handler
	                              : index_generic_edit_get_handler);
	snprintf(buf, sizeof(buf), "POST:/%s/:id/edit", id);
	axil_register_handler(
	        buf, edit_post_handler ? edit_post_handler
	                               : index_generic_edit_handler);

	if (module_slot_count < MAX_MODULES) {
		size_t slot = module_slot_count++;
		snprintf(
		        module_names[slot], sizeof(module_names[slot]), "%s",
		        id);
		module_subtitles[slot][0] = '\0';
		module_hds[slot] = hd;
		module_cleanups[slot] = cleanup;
	}

	corm_put(module_hd, id, &hd);
	return hd;
}

XY_IMPL(int, index_register_nav,
	const char *, slug,
	const char *, title)
{
	size_t i;

	if (!slug || !slug[0] || !title || !title[0])
		return -1;

	for (i = 0; i < module_slot_count; i++) {
		if (strcmp(module_names[i], slug) == 0)
			return 0;
	}

	if (module_slot_count >= MAX_MODULES || modules_count >= MAX_MODULES)
		return -1;

	if (index_update_json(slug, title) != 0)
		return -1;

	{
		size_t slot = module_slot_count++;
		snprintf(module_names[slot], sizeof(module_names[slot]), "%s", slug);
		snprintf(module_titles[slot], sizeof(module_titles[slot]), "%s", title);
		module_subtitles[slot][0] = '\0';
		module_hds[slot] = 0;
		module_cleanups[slot] = NULL;
	}
	return 0;
}

XY_IMPL(int, index_set_nav_subtitle,
	const char *, slug,
	const char *, subtitle)
{
	if (!slug || !slug[0])
		return -1;

	for (size_t i = 0; i < module_slot_count; i++) {
		if (strcmp(module_names[i], slug) == 0) {
			snprintf(module_subtitles[i], sizeof(module_subtitles[i]),
			         "%s", subtitle ? subtitle : "");
			return 0;
		}
	}
	return -1;
}

XY_IMPL(int, core_get, int, fd, char *, body)
{
	(void)body;
	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	char uri[1024] = { 0 };
	axil_env_get(fd, uri, sizeof(uri), "DOCUMENT_URI");
	if (uri[0] && strcmp(uri, "/") != 0)
		return not_found(fd, "Not found");

	const char *username = get_request_user(fd);
	const char *mod_names[MAX_MODULES];
	const char *mod_titles_p[MAX_MODULES];
	const char *mod_subs_p[MAX_MODULES];
	for (size_t i = 0; i < module_slot_count; i++) {
		mod_names[i] = module_names[i];
		mod_titles_p[i] = i18n_translate(lang, module_titles[i]);
		mod_subs_p[i] = module_subtitles[i][0]
		                        ? i18n_translate(lang, module_subtitles[i])
		                        : "";
	}

	const char *icon = site_ui_module_icon(NULL);
	bud_node *layout = idx_home_layout(
	        username, mod_names, mod_titles_p, mod_subs_p,
	        module_slot_count);

	if (layout) {
		return respond_html(
		        fd, site_ui_page(
		                    "tty.pt", "/", icon,
		                    username, NULL, NULL, layout));
	}
	axil_respond(fd, 500, "Internal Server Error");
	return 0;
}

static bud_node *legal_section(const char *heading, const char *body_text)
{
	bud_node *sec = bud_element_lit("section");
	bud_node *h2 = bud_element_lit("h2");
	bud_append(h2, bud_text(heading));
	bud_append(sec, h2);
	bud_node *p = bud_element_lit("p");
	bud_append(p, bud_text(body_text));
	bud_append(sec, p);
	return sec;
}

static int privacy_get(int fd, char *body)
{
	(void)body;
	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	const char *username = get_request_user(fd);

	bud_node *art = bud_element_lit("article");
	bud_set_attr_lit(art, "class", "legal-doc");
	bud_append(art, legal_section(
	        "Overview",
	        "tty.pt and its companion personal software tools (including Phenology) are operated by "
	        "Paulo Quirino (Portugal). We collect only the minimum data strictly necessary to operate "
	        "the requested service and never sell, rent, or share personal data with third-party "
	        "advertisers or data brokers."));
	bud_append(art, legal_section(
	        "Data Processed",
	        "Web browsing on tty.pt requires no tracking cookies or third-party analytics. Account "
	        "authentication stores only your chosen username and hashed credentials. When you "
	        "explicitly authorize read-only Open Banking (PSD2) access in a local personal tool, "
	        "account balances and transaction records are fetched directly to your own device, stored "
	        "locally with restricted file permissions, and never transmitted to third parties."));
	bud_append(art, legal_section(
	        "Retention & GDPR Rights",
	        "Data is kept only for as long as needed to provide the service or until you delete it. "
	        "Under the EU General Data Protection Regulation (GDPR), you have the right to access, "
	        "rectify, export, or erase your personal data, and to revoke any PSD2 bank consent at any "
	        "time directly with your bank or by removing local session files."));
	bud_append(art, legal_section(
	        "Contact",
	        "For privacy inquiries or data requests, email legal@tty.pt."));

	bud_node *layout = site_ui_form_page(
	        username, "Privacy Policy", "/privacy", NULL, NULL, NULL, art);
	if (layout) {
		return respond_html(
		        fd, site_ui_page(
		                    "Privacy Policy — tty.pt", "/privacy", NULL,
		                    username, NULL, NULL, layout));
	}
	axil_respond(fd, 500, "Internal Server Error");
	return 0;
}

static int terms_get(int fd, char *body)
{
	(void)body;
	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	const char *username = get_request_user(fd);

	bud_node *art = bud_element_lit("article");
	bud_set_attr_lit(art, "class", "legal-doc");
	bud_append(art, legal_section(
	        "Acceptance of Terms",
	        "By accessing tty.pt or using companion software tools operated under the tty.pt domain "
	        "(including Phenology), you agree to these Terms of Service and the Privacy Policy "
	        "published at https://tty.pt/privacy."));
	bud_append(art, legal_section(
	        "Permitted Use",
	        "Services and tools are provided for lawful personal and professional use. You agree not "
	        "to disrupt the service, attempt unauthorized access, or use automated scraping against "
	        "protected endpoints. Read-only Open Banking (PSD2) integrations are strictly for "
	        "viewing and reconciling accounts you are authorized to access."));
	bud_append(art, legal_section(
	        "Disclaimer & Liability",
	        "Services and software are provided \"as is\" without warranties of any kind. Financial "
	        "projections, budgets, or account summaries are informational only and do not constitute "
	        "regulated financial, tax, or legal advice. To the maximum extent permitted by Portuguese "
	        "and EU law, the operator is not liable for indirect or consequential damages."));
	bud_append(art, legal_section(
	        "Governing Law & Contact",
	        "These terms are governed by the laws of Portugal and applicable European Union "
	        "regulations. Questions may be sent to legal@tty.pt."));

	bud_node *layout = site_ui_form_page(
	        username, "Terms of Service", "/terms", NULL, NULL, NULL, art);
	if (layout) {
		return respond_html(
		        fd, site_ui_page(
		                    "Terms of Service — tty.pt", "/terms", NULL,
		                    username, NULL, NULL, layout));
	}
	axil_respond(fd, 500, "Internal Server Error");
	return 0;
}

static int index_add_get_handler(int fd, char *body)
{
	(void)body;
	const char *user = require_user(fd);
	if (!user)
		return 1;

	const char *module = index_name(fd);
	char dataset_id[128];
	snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);

	int count = 0;
	const source_desc_t *defs = source_get_desc(dataset_id, &count);
	if (!defs)
		return core_get(fd, body);

	const char *csrf_token = csrf_setup(fd);
	char action[128], cancel_href[128];
	snprintf(action, sizeof(action), "/%s/add", module);
	snprintf(cancel_href, sizeof(cancel_href), "/%s/", module);

	pick_view_t pv;
	int active_scope = -1;
	char qs[4096] = { 0 };
	if (fd > 0)
		axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");
	hyle_bud_picker_view_collect_schema(qs, defs, NULL, &pv, &active_scope);

	bud_node *form = site_ui_form_from_desc(
	        action, cancel_href, "Add", defs, NULL, csrf_token, &pv, NULL);

	return site_ui_respond_add_page(
	        fd, user, module, site_ui_module_icon(module), form);
}

static int
index_generic_edit_auth(int fd, char *body, const item_ctx_t *ctx, void *user)
{
	(void)body;
	(void)user;
	const char *module = index_name(fd);
	char dataset_id[128];
	snprintf(dataset_id, sizeof(dataset_id), "%s.items", module);

	int count = 0;
	const source_desc_t *defs = source_get_desc(dataset_id, &count);
	if (!defs)
		return respond_error(fd, 404, "Module schema not found");

	size_t rec_sz = source_get_record_size(dataset_id);
	if (rec_sz == 0 || rec_sz > 65536)
		rec_sz = 4096;

	char *record = calloc(1, rec_sz);
	if (!record)
		return server_error(fd, "OOM");

	source_meta_read(ctx->item_path, defs, count, record, rec_sz);
	source_resolve_meta_display(dataset_id, ctx->id, defs, count, record);

	char title[256] = { 0 };
	read_meta_file(ctx->item_path, "title", title, sizeof(title));

	char *vstr_val = NULL;
	for (int i = 0; i < count; i++) {
		if (defs[i].qm_type == BUD_CM_VSTR && defs[i].file) {
			char vstr_path[PATH_MAX];
			item_child_path(
			        ctx->item_path, defs[i].file, vstr_path,
			        sizeof(vstr_path));
			vstr_val = slurp_file(vstr_path);
			break;
		}
	}

	const char *csrf_token = csrf_setup(fd);
	char action[256], cancel_href[256];
	snprintf(action, sizeof(action), "/%s/%s/edit", module, ctx->id);
	snprintf(cancel_href, sizeof(cancel_href), "/%s/%s", module, ctx->id);

	pick_view_t pv;
	int active_scope = -1;
	char qs[4096] = { 0 };
	if (fd > 0)
		axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");
	hyle_bud_picker_view_collect_schema(
	        qs, defs, record, &pv, &active_scope);

	bud_node *form = site_ui_form_from_desc(
	        action, cancel_href, "Save Changes", defs, record, csrf_token,
	        &pv, vstr_val);

	if (vstr_val)
		free(vstr_val);
	free(record);

	return site_ui_respond_edit_page(
	        fd, ctx->username, module, site_ui_module_icon(module),
	        title[0] ? title : ctx->id, ctx->id, form);
}

static int index_generic_edit_get_handler(int fd, char *body)
{
	const char *module = index_name(fd);
	return with_module_item_access(
	        fd, body, module, ICTX_NEED_LOGIN | ICTX_NEED_OWNERSHIP,
	        "Not found", NULL, index_generic_edit_auth, NULL);
}

/* GET /<module>/:id/delete — confirmation page */
static int index_delete_get_handler(int fd, char *body)
{
	(void)body;

	char id[128] = { 0 };
	axil_env_get(fd, id, sizeof(id), "PATTERN_PARAM_ID");
	if (!id[0])
		return bad_request(fd, "Missing ID");

	const char *module = index_name(fd);

	char item_path[512];
	if (item_path_build(fd, module, id, item_path, sizeof(item_path)) != 0)
		return server_error(fd, "Failed to resolve item path");

	const char *username = get_request_user(fd);
	if (item_require_access(
	            fd, item_path, username,
	            ICTX_NEED_LOGIN | ICTX_NEED_OWNERSHIP, "Not found",
	            "Forbidden"))
		return 1;

	char title[256] = { 0 };
	read_meta_file(item_path, "title", title, sizeof(title));

	const char *csrf_token = csrf_setup(fd);

	bud_node *form = site_ui_delete_confirm(module, id, title, csrf_token);
	char page_title[512];
	snprintf(
	        page_title, sizeof(page_title), "Delete %s",
	        title[0] ? title : id);

	char href_path[256];
	snprintf(href_path, sizeof(href_path), "/%s/%s/delete", module, id);

	return site_ui_respond_form_page(
	        fd, username, page_title, href_path, "🗑️", module, form);
}

/* POST /<module>/:id/delete — perform delete */
static int index_delete_handler(int fd, char *body)
{
	char id[128] = { 0 };

	if (mpfd_parse(fd, body) == -1)
		return respond_error(fd, 415, "Expected multipart/form-data");
	if (csrf_check_mpfd(fd))
		return 1;

	axil_env_get(fd, id, sizeof(id), "PATTERN_PARAM_ID");
	if (!id[0])
		return bad_request(fd, "Missing ID");

	const char *module = index_name(fd);

	char item_path[512];
	if (item_path_build(fd, module, id, item_path, sizeof(item_path)) != 0)
		return server_error(fd, "Failed to resolve item path");

	const char *username = get_request_user(fd);
	if (item_require_access(
	            fd, item_path, username,
	            ICTX_NEED_LOGIN | ICTX_NEED_OWNERSHIP, "Not found",
	            "Forbidden"))
		return 1;

	/* Clear inverse references in other datasets before purging corm */
	{
		char dset[256];
		snprintf(dset, sizeof(dset), "%s.items", module);
		source_clear_inverse_refs(fd, dset, id);
	}

	/* Find module slot and call module-specific cleanup */
	{
		size_t i;
		for (i = 0; i < module_slot_count; i++) {
			char simple_name[257];
			snprintf(
			        simple_name, sizeof(simple_name), "%s",
			        module_names[i]);
			char *dot = strchr(simple_name, '.');
			if (dot)
				*dot = '\0';
			if (strcmp(module_names[i], module) == 0 ||
			    strcmp(simple_name, module) == 0)
			{
				if (module_cleanups[i])
					module_cleanups[i](id);
				break;
			}
		}
	}

	/* Delete through hyle (removes dir + corms + marks lemma_dirty) */
	{
		char dset[256];
		source_def_t *def;
		snprintf(dset, sizeof(dset), "%s.items", module);
		def = source_find(dset);
		if (def)
			source_delete_item(fd, def, id);
		else
			item_remove_path_recursive(item_path);
	}

	char location[256];
	snprintf(location, sizeof(location), "/%s", module);
	return axil_redirect(fd, location);
}

XY_IMPL(int, check_item_access,
	int, fd,
	const char *, module,
	char *, id, size_t, id_sz,
	const char **, user,
	char *, item_path, size_t, path_sz)
{
	*user = require_user(fd);
	if (!*user)
		return -1;

	axil_env_get(fd, id, id_sz, "PATTERN_PARAM_ID");
	if (!id[0]) {
		bad_request(fd, "Missing ID");
		return -1;
	}

	if (item_path_build(fd, module, id, item_path, path_sz) != 0) {
		server_error(fd, "Failed to resolve path");
		return -1;
	}

	if (item_require_access(
	            fd, item_path, *user, ICTX_NEED_LOGIN | ICTX_NEED_OWNERSHIP,
	            "Not found", "Forbidden"))
		return -1;

	return 0;
}

struct index_asset_closure {
	char module[64];
	char filename[64];
	char exts[64];
};

static struct index_asset_closure g_asset_closures[16];
static size_t g_n_asset_closures = 0;

static int index_body_auth(int fd, char *body, const item_ctx_t *ctx, void *user)
{
	(void)body;
	const struct index_asset_closure *c = (const struct index_asset_closure *)user;
	return respond_item_file(fd, ctx->item_path, c->filename, c->exts);
}

static int index_body_handler(int fd, char *body)
{
	const char *module = index_name(fd);
	struct index_asset_closure *match = NULL;
	for (size_t i = 0; i < g_n_asset_closures; i++) {
		if (strcmp(g_asset_closures[i].module, module) == 0 && g_asset_closures[i].filename[0]) {
			match = &g_asset_closures[i];
			break;
		}
	}
	if (!match)
		return not_found(fd, "Asset not found");
	return with_module_item_access(fd, body, module, 0, NULL, NULL, index_body_auth, match);
}

static int index_media_auth(int fd, char *body, const item_ctx_t *ctx, void *user)
{
	(void)body;
	const struct index_asset_closure *c = (const struct index_asset_closure *)user;
	char file[256] = { 0 };
	axil_env_get(fd, file, sizeof(file), "PATTERN_PARAM_FILE");
	return respond_item_file(fd, ctx->item_path, file, c->exts);
}

static int index_media_handler(int fd, char *body)
{
	const char *module = index_name(fd);
	struct index_asset_closure *match = NULL;
	for (size_t i = 0; i < g_n_asset_closures; i++) {
		if (strcmp(g_asset_closures[i].module, module) == 0 && !g_asset_closures[i].filename[0]) {
			match = &g_asset_closures[i];
			break;
		}
	}
	if (!match)
		return not_found(fd, "Media not found");
	return with_module_item_access(fd, body, module, 0, NULL, NULL, index_media_auth, match);
}

XY_IMPL(uint32_t, index_module_init, const index_module_def_t *, def)
{
	if (!def || !def->name)
		return 0;

	char dataset_id[128];
	snprintf(dataset_id, sizeof(dataset_id), "%s.items", def->name);

	uint32_t rid = source_setup(
	        dataset_id, def->key_field, def->record_size,
	        def->items_path ? def->items_path : "", def->schema,
	        def->field_count, def->flags, def->list_view);

	index_open(
	        def->display_name ? def->display_name : def->name, dataset_id,
	        NULL, NULL, NULL, NULL, NULL, NULL);

	if (def->nav_subtitle && def->nav_subtitle[0])
		index_set_nav_subtitle(def->name, def->nav_subtitle);

	register_standard_item_handlers(def->name, &def->handlers);

	if (def->body_file && def->body_file[0] && g_n_asset_closures < 16) {
		struct index_asset_closure *c = &g_asset_closures[g_n_asset_closures++];
		snprintf(c->module, sizeof(c->module), "%s", def->name);
		snprintf(c->filename, sizeof(c->filename), "%s", def->body_file);
		const char *dot = strrchr(def->body_file, '.');
		snprintf(c->exts, sizeof(c->exts), "%s", dot ? dot + 1 : "html");
		char route[256];
		snprintf(route, sizeof(route), "GET:/%s/:id/%s", def->name, def->body_file);
		axil_register_handler(route, index_body_handler);
	}

	if (def->media_exts && def->media_exts[0] && g_n_asset_closures < 16) {
		struct index_asset_closure *c = &g_asset_closures[g_n_asset_closures++];
		snprintf(c->module, sizeof(c->module), "%s", def->name);
		c->filename[0] = '\0';
		snprintf(c->exts, sizeof(c->exts), "%s", def->media_exts);
		char route[256];
		snprintf(route, sizeof(route), "GET:/%s/:id/:file", def->name);
		axil_register_handler(route, index_media_handler);
	}

	return rid;
}

void xy_install(void)
{
	xy_load("./mods/common/common");
	xy_load("./mods/auth/auth");
	xy_load("./mods/mpfd/mpfd");

	module_hd = corm_open(NULL, NULL, CM_STR, CM_U32, 0x1FF, 0);

	axil_register_handler("GET:/", core_get);
	axil_register_handler("GET:/privacy", privacy_get);
	axil_register_handler("GET:/terms", terms_get);
	axil_config.default_handler = core_get;
}
