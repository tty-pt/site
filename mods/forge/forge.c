/*
 * mods/forge/forge.c — Self-hosted Git forge Axil module (Phases 1–3).
 *
 * Phase 1: Reverse-proxies Smart HTTP Git endpoints (/git/<org>/<repo>.git/...)
 *          to the privsep forge-git-worker over AF_UNIX (or TCP override).
 * Phase 2: Pure-C read-only web code browser integrated with site_ui / libbud:
 *          /git, /git/:org, /git/:org/:repo, /tree, /blob, /raw, /commits,
 *          /commit/:sha, /compare/:spec, /refs, /archive/:spec, /releases.
 * Phase 3: Issues (Markdown, labels, assignees, search), bounded --shared bare
 *          forks, direct git format-patch PRs, in-memory merge-tree checks,
 *          line-level PR reviews, and bare-repo Merge / Squash.
 *
 * Route precedence: axil matches local handlers before prefix proxies, so
 * explicit web browsing routes never interfere with Smart HTTP Git transport
 * (/git/<org>/<repo>.git/info/refs, /git-upload-pack, /git-receive-pack).
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <ttypt/axil.h>
#include <ttypt/xy-mod.h>

#include "../common/common.h"
#include "../i18n/i18n.h"
#include "../auth/auth.h"
#include "../software/markdown.h"
#include "site_ui.h"

#include "dict.h"
#include "forge_acl.h"
#include "forge_git.h"
#include "forge_hl.h"
#include "forge_collab.h"
#include "ux/forge_views.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char *
forge_git_root(void)
{
	const char *env = getenv("TTYPT_GIT_ROOT");
	return (env && env[0]) ? env : "var/git";
}

static const char *
forge_releases_root(void)
{
	const char *env = getenv("TTYPT_RELEASES_DIR");
	return (env && env[0]) ? env : "var/releases";
}

static const char *
forge_state_root(void)
{
	const char *env = getenv("TTYPT_FORGE_STATE_DIR");
	return (env && env[0]) ? env : "var/forge/state";
}

static const char *
forge_hook_src(void)
{
	const char *env = getenv("TTYPT_FORGE_HOOK_SRC");
	return (env && env[0]) ? env : "mods/forge/hooks/post-receive";
}

static int
forge_form_get(const char *body, const char *key, char *out, size_t out_sz)
{
	if (!out || out_sz == 0)
		return -1;
	out[0] = '\0';
	if (!body || !key || !key[0])
		return -1;

	size_t klen = strlen(key);
	const char *p = body;
	while (*p) {
		const char *amp = strchr(p, '&');
		size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
		const char *eq = memchr(p, '=', pair_len);
		if (eq && (size_t)(eq - p) == klen && memcmp(p, key, klen) == 0) {
			const char *v = eq + 1;
			size_t vlen = pair_len - klen - 1;
			size_t o = 0;
			for (size_t i = 0; i < vlen && o + 1 < out_sz; i++) {
				if (v[i] == '+') {
					out[o++] = ' ';
				} else if (v[i] == '%' && i + 2 < vlen &&
				           isxdigit((unsigned char)v[i + 1]) &&
				           isxdigit((unsigned char)v[i + 2]))
				{
					char hx[3] = { v[i + 1], v[i + 2], '\0' };
					unsigned val = (unsigned)strtoul(hx, NULL, 16);
					if (val != 0)
						out[o++] = (char)val;
					i += 2;
				} else {
					out[o++] = v[i];
				}
			}
			out[o] = '\0';
			return 0;
		}
		if (!amp)
			break;
		p = amp + 1;
	}
	return -1;
}

static int
forge_parse_u32_param(int fd, const char *name, uint32_t *out)
{
	char buf[32] = { 0 };
	if (axil_param(fd, name, buf, sizeof(buf)) <= 0 || !buf[0])
		return -1;
	for (const char *p = buf; *p; p++)
		if (!isdigit((unsigned char)*p))
			return -1;
	unsigned long v = strtoul(buf, NULL, 10);
	if (v == 0 || v > 0x7fffffffUL)
		return -1;
	*out = (uint32_t)v;
	return 0;
}

static int
forge_require_login(int fd, const char *user, const char *ret_path)
{
	if (user && user[0])
		return 0;
	char loc[512];
	if (ret_path && ret_path[0])
		snprintf(loc, sizeof(loc), "/auth/login?ret=%s", ret_path);
	else
		snprintf(loc, sizeof(loc), "/auth/login");
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return -1;
}

static int
forge_can_write_repo(const char *org, const char *repo, const char *user)
{
	if (!user || !user[0])
		return 0;
	return forge_repo_check_access(forge_git_root(), org, repo, user, 1, NULL) == FORGE_ACL_OK;
}

static char *
forge_render_md_plain(const char *md)
{
	if (!md || !md[0])
		return NULL;
	md_render_opts_t opts = {
		.readme_url = NULL,
		.doc_base = NULL,
		.asset_base = NULL,
		.cur_dir = "",
		.repo_url = NULL,
		.allow_img_prefix = NULL,
	};
	return markdown_to_html_opts(md, &opts);
}

static int
url_decode_path(const char *src, char *dst, size_t dst_sz)
{
	size_t o = 0;
	for (const char *p = src; *p; p++) {
		if (o + 1 >= dst_sz)
			return -1;
		if (*p == '%' && isxdigit((unsigned char)p[1]) &&
		    isxdigit((unsigned char)p[2]))
		{
			char hx[3] = { p[1], p[2], '\0' };
			unsigned val = (unsigned)strtoul(hx, NULL, 16);
			if (val == 0)
				return -1;
			dst[o++] = (char)val;
			p += 2;
		} else {
			dst[o++] = *p;
		}
	}
	dst[o] = '\0';
	return 0;
}

static int
extract_section_tail(int fd, const char *org, const char *repo,
                     const char *section, const char *ref,
                     char *out, size_t out_sz)
{
	char uri[2048] = { 0 };
	if (axil_env_get(fd, uri, sizeof(uri), "DOCUMENT_URI") != 0)
		return -1;
	char *q = strchr(uri, '?');
	if (q)
		*q = '\0';

	char prefix[512];
	int plen = snprintf(prefix, sizeof(prefix), "/git/%s/%s/%s/%s",
	                    org, repo, section, ref);
	if (plen <= 0 || (size_t)plen >= sizeof(prefix))
		return -1;
	if (strncmp(uri, prefix, (size_t)plen) != 0)
		return -1;
	const char *rest = uri + plen;
	if (*rest == '\0' || (*rest == '/' && rest[1] == '\0')) {
		out[0] = '\0';
		return 0;
	}
	if (*rest != '/')
		return -1;
	rest++;
	/* Strip trailing slash */
	size_t rlen = strlen(rest);
	char raw[FORGE_MAX_PATH];
	while (rlen > 0 && rest[rlen - 1] == '/')
		rlen--;
	if (rlen >= sizeof(raw))
		return -1;
	memcpy(raw, rest, rlen);
	raw[rlen] = '\0';
	return url_decode_path(raw, out, out_sz);
}

static int
forge_load_repo_access(int fd, char *org, size_t org_sz,
                       char *repo, size_t repo_sz,
                       char *repo_dir, size_t rdir_sz,
                       forge_repo_meta_t *meta, const char **user_out)
{
	if (axil_param(fd, "org", org, org_sz) <= 0 ||
	    axil_param(fd, "repo", repo, repo_sz) <= 0)
	{
		axil_respond_plain(fd, 400, "Invalid repository path");
		return -1;
	}

	/* Allow browser navigation to /git/<org>/<repo>.git by stripping suffix */
	size_t rlen = strlen(repo);
	if (rlen > 4 && strcmp(repo + rlen - 4, ".git") == 0)
		repo[rlen - 4] = '\0';

	if (!forge_valid_ident(org) || !forge_valid_ident(repo)) {
		axil_respond_plain(fd, 400, "Invalid repository identifier");
		return -1;
	}

	const char *user = get_request_user(fd);
	if (user_out)
		*user_out = user;

	forge_acl_rc_t acl = forge_repo_check_access(
	        forge_git_root(), org, repo, user, 0, meta);
	if (acl == FORGE_ACL_NOT_FOUND) {
		axil_respond_plain(fd, 404, "Repository not found");
		return -1;
	}
	if (acl == FORGE_ACL_UNAUTH) {
		char loc[512];
		snprintf(loc, sizeof(loc), "/auth/login?ret=%%2Fgit%%2F%s%%2F%s", org, repo);
		axil_header_set(fd, "Location", loc);
		axil_respond(fd, 303, "");
		return -1;
	}
	if (acl == FORGE_ACL_FORBIDDEN) {
		axil_respond_plain(fd, 403, "Forbidden");
		return -1;
	}

	if (forge_repo_dir_path(forge_git_root(), org, repo, repo_dir, rdir_sz) != 0) {
		axil_respond_plain(fd, 500, "Repository path error");
		return -1;
	}
	if (meta->is_private)
		axil_header_set(fd, "Cache-Control", "private, no-store");
	return 0;
}

static int
forge_send_page(int fd, const char *title, const char *path,
                const char *user, bud_node *body)
{
	const char *lang = i18n_resolve_locale(fd);
	site_ui_set_locale(lang);
	return site_ui_respond_page(
	        fd, title, path, "\xf0\x9f\x94\x80", user, NULL, "forge", body);
}

static int
forge_send_bytes(int fd, const char *ctype, const char *disposition,
                 const uint8_t *data, size_t len, int is_private)
{
	char clen[32];
	snprintf(clen, sizeof(clen), "%zu", len);
	axil_header_set(fd, "Content-Type", ctype);
	axil_header_set(fd, "Content-Length", clen);
	axil_header_set(fd, "X-Content-Type-Options", "nosniff");
	if (disposition && disposition[0])
		axil_header_set(fd, "Content-Disposition", disposition);
	if (is_private)
		axil_header_set(fd, "Cache-Control", "private, no-store");
	else
		axil_header_set(fd, "Cache-Control", "public, max-age=3600");

	void *defer = axil_respond_defer(fd, 200);
	if (!defer)
		return 1;
	if (len > 0)
		axil_write(fd, (void *)data, len);
	axil_respond_defer_done(defer);
	return 0;
}

static int
read_small_text_file(const char *path, char *out, size_t out_sz)
{
	out[0] = '\0';
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return -1;
	size_t n = fread(out, 1, out_sz - 1, fp);
	fclose(fp);
	out[n] = '\0';
	return 0;
}

/* ------------------------------------------------------------------ */
/* Route Handlers                                                      */
/* ------------------------------------------------------------------ */

static int
forge_index_handler(int fd, char *body)
{
	(void)body;
	const char *user = get_request_user(fd);
	forge_repo_summary_t *repos = calloc(FORGE_MAX_REPOS, sizeof(*repos));
	if (!repos)
		return axil_respond_plain(fd, 500, "OOM");

	int n = forge_git_list_repos(forge_git_root(), user, NULL, repos, FORGE_MAX_REPOS);
	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_index(NULL, repos, n > 0 ? (size_t)n : 0);
	free(repos);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");
	return forge_send_page(fd, "Git Repositories", "/git", user, view);
}

static int
forge_org_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 };
	if (axil_param(fd, "org", org, sizeof(org)) <= 0 || !forge_valid_ident(org))
		return axil_respond_plain(fd, 404, "Organization not found");

	const char *user = get_request_user(fd);
	forge_repo_summary_t *repos = calloc(FORGE_MAX_REPOS, sizeof(*repos));
	if (!repos)
		return axil_respond_plain(fd, 500, "OOM");

	int n = forge_git_list_repos(forge_git_root(), user, org, repos, FORGE_MAX_REPOS);
	char title[128], path[128];
	snprintf(title, sizeof(title), "%s — Git", org);
	snprintf(path, sizeof(path), "/git/%s", org);

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_index(org, repos, n > 0 ? (size_t)n : 0);
	free(repos);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_serve_tree(int fd, const forge_repo_meta_t *meta, const char *repo_dir,
                 const char *user, const char *ref, const char *subpath)
{
	forge_ref_t *refs = calloc(FORGE_MAX_REFS, sizeof(*refs));
	forge_tree_entry_t *entries = calloc(FORGE_MAX_TREE, sizeof(*entries));
	if (!refs || !entries) {
		free(refs);
		free(entries);
		return axil_respond_plain(fd, 500, "OOM");
	}

	int ref_count = forge_git_refs_fast(repo_dir, refs, FORGE_MAX_REFS);
	if (ref_count < 0)
		ref_count = 0;

	int entry_count = 0;
	forge_commit_t latest;
	memset(&latest, 0, sizeof(latest));
	char *readme_html = NULL;

	if (forge_git_ref_exists(repo_dir, ref)) {
		entry_count = forge_git_tree(repo_dir, ref, subpath, entries, FORGE_MAX_TREE);
		if (entry_count < 0) {
			free(refs);
			free(entries);
			return axil_respond_plain(fd, 404, "Path not found");
		}
		(void)forge_git_log(repo_dir, ref, subpath, 1, 0, &latest, 1);

		/* Only fetch README.md if the directory tree actually contains one */
		int has_readme = 0;
		for (int i = 0; i < entry_count; i++) {
			if (strcmp(entries[i].type, "blob") == 0 &&
			    strcmp(entries[i].name, "README.md") == 0)
			{
				has_readme = 1;
				break;
			}
		}

		if (has_readme) {
			char readme_rel[FORGE_MAX_PATH];
			if (subpath && subpath[0])
				snprintf(readme_rel, sizeof(readme_rel), "%s/README.md", subpath);
			else
				snprintf(readme_rel, sizeof(readme_rel), "README.md");

			uint8_t *rm_bytes = NULL;
			size_t rm_len = 0;
			if (forge_git_blob(repo_dir, ref, readme_rel, &rm_bytes, &rm_len,
			                   256u * 1024u, NULL) == 0 && rm_bytes)
			{
				if (!forge_hl_is_binary(rm_bytes, rm_len)) {
					char rurl[320], dbase[320], abase[320];
					snprintf(rurl, sizeof(rurl), "/git/%s/%s", meta->org, meta->name);
					snprintf(dbase, sizeof(dbase), "/git/%s/%s/blob/%s/", meta->org, meta->name, ref);
					snprintf(abase, sizeof(abase), "/git/%s/%s/raw/%s/", meta->org, meta->name, ref);
					md_render_opts_t opts = {
						.readme_url = rurl,
						.doc_base = dbase,
						.asset_base = abase,
						.cur_dir = "",
						.repo_url = NULL,
						.allow_img_prefix = NULL,
					};
					readme_html = markdown_to_html_opts((const char *)rm_bytes, &opts);
				}
				free(rm_bytes);
			}
		}
	} else if (subpath && subpath[0]) {
		free(refs);
		free(entries);
		return axil_respond_plain(fd, 404, "Ref not found");
	}

	char csrf[33] = { 0 };
	if (user && user[0])
		csrf_set_cookie(fd, csrf, sizeof(csrf));

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_tree(
	        meta, ref, subpath,
	        user, csrf[0] ? csrf : NULL,
	        refs, (size_t)ref_count,
	        latest.sha[0] ? &latest : NULL,
	        entries, (size_t)entry_count,
	        readme_html);
	free(readme_html);
	free(refs);
	free(entries);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[768];
	snprintf(title, sizeof(title), "%s/%s", meta->org, meta->name);
	if (subpath && subpath[0])
		snprintf(path, sizeof(path), "/git/%s/%s/tree/%s/%s",
		         meta->org, meta->name, ref, subpath);
	else
		snprintf(path, sizeof(path), "/git/%s/%s", meta->org, meta->name);

	return forge_send_page(fd, title, path, user, view);
}

static int
forge_repo_overview_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;

	char def_ref[FORGE_MAX_REF] = { 0 };
	forge_git_default_ref(repo_dir, &meta, def_ref, sizeof(def_ref));
	return forge_serve_tree(fd, &meta, repo_dir, user, def_ref, NULL);
}

static int
forge_tree_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char ref[FORGE_MAX_REF] = { 0 }, subpath[FORGE_MAX_PATH] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "ref", ref, sizeof(ref)) <= 0 || !forge_valid_ref(ref))
		return axil_respond_plain(fd, 400, "Invalid ref");
	if (extract_section_tail(fd, org, repo, "tree", ref, subpath, sizeof(subpath)) != 0)
		return axil_respond_plain(fd, 400, "Invalid path");
	if (subpath[0] && !forge_valid_rel_path(subpath))
		return axil_respond_plain(fd, 400, "Invalid path");

	return forge_serve_tree(fd, &meta, repo_dir, user, ref, subpath[0] ? subpath : NULL);
}

static int
forge_blob_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char ref[FORGE_MAX_REF] = { 0 }, filepath[FORGE_MAX_PATH] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "ref", ref, sizeof(ref)) <= 0 || !forge_valid_ref(ref))
		return axil_respond_plain(fd, 400, "Invalid ref");
	if (extract_section_tail(fd, org, repo, "blob", ref, filepath, sizeof(filepath)) != 0 ||
	    !forge_valid_rel_path(filepath))
		return axil_respond_plain(fd, 400, "Invalid file path");

	uint8_t *data = NULL;
	size_t dlen = 0;
	int truncated = 0;
	if (forge_git_blob(repo_dir, ref, filepath, &data, &dlen,
	                   FORGE_BLOB_MAX_BYTES, &truncated) != 0)
		return axil_respond_plain(fd, 404, "File not found");

	int is_bin = forge_hl_is_binary(data, dlen);
	forge_lang_t lang = forge_hl_detect_lang(filepath);
	int is_md = (lang == FORGE_LANG_MD);
	int show_source = axil_req_param_bool(fd, NULL, "source", 0);

	char *content_html = NULL;
	size_t lines = 0;
	if (!is_bin) {
		if (is_md && !show_source) {
			/* Count lines for metadata display */
			for (size_t i = 0; i < dlen; i++)
				if (data[i] == '\n')
					lines++;
			if (dlen > 0 && data[dlen - 1] != '\n')
				lines++;
			char rurl[320], dbase[320], abase[320];
			snprintf(rurl, sizeof(rurl), "/git/%s/%s", meta.org, meta.name);
			snprintf(dbase, sizeof(dbase), "/git/%s/%s/blob/%s/", meta.org, meta.name, ref);
			snprintf(abase, sizeof(abase), "/git/%s/%s/raw/%s/", meta.org, meta.name, ref);
			md_render_opts_t opts = {
				.readme_url = rurl,
				.doc_base = dbase,
				.asset_base = abase,
				.cur_dir = "",
				.repo_url = NULL,
				.allow_img_prefix = NULL,
			};
			content_html = markdown_to_html_opts((const char *)data, &opts);
		} else {
			content_html = forge_hl_render_code((const char *)data, dlen, lang, &lines);
		}
	}
	free(data);

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_blob(
	        &meta, ref, filepath, forge_hl_lang_name(lang),
	        dlen, lines, is_bin, is_md, show_source, truncated,
	        content_html);
	free(content_html);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[384], path[896];
	snprintf(title, sizeof(title), "%s — %s/%s", filepath, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/blob/%s/%s",
	         meta.org, meta.name, ref, filepath);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_raw_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char ref[FORGE_MAX_REF] = { 0 }, filepath[FORGE_MAX_PATH] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "ref", ref, sizeof(ref)) <= 0 || !forge_valid_ref(ref))
		return axil_respond_plain(fd, 400, "Invalid ref");
	if (extract_section_tail(fd, org, repo, "raw", ref, filepath, sizeof(filepath)) != 0 ||
	    !forge_valid_rel_path(filepath))
		return axil_respond_plain(fd, 400, "Invalid file path");

	uint8_t *data = NULL;
	size_t dlen = 0;
	if (forge_git_blob(repo_dir, ref, filepath, &data, &dlen,
	                   FORGE_BLOB_MAX_BYTES, NULL) != 0)
		return axil_respond_plain(fd, 404, "File not found");

	const char *ctype = forge_hl_is_binary(data, dlen)
	                    ? "application/octet-stream"
	                    : "text/plain; charset=utf-8";
	int rc = forge_send_bytes(fd, ctype, NULL, data, dlen, meta.is_private);
	free(data);
	return rc;
}

static int
forge_commits_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char ref[FORGE_MAX_REF] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "ref", ref, sizeof(ref)) <= 0 || !ref[0])
		forge_git_default_ref(repo_dir, &meta, ref, sizeof(ref));
	if (!forge_valid_ref(ref))
		return axil_respond_plain(fd, 400, "Invalid ref");

	size_t page = 0;
	char qs[256] = { 0 }, page_s[16] = { 0 };
	if (axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING") == 0 && qs[0]) {
		axil_query_parse(qs);
		if (axil_query_param("page", page_s, sizeof(page_s)) == 0 && page_s[0]) {
			long p = strtol(page_s, NULL, 10);
			if (p > 0 && p < 10000)
				page = (size_t)p;
		}
	}

	const size_t per_page = 30;
	forge_commit_t *commits = calloc(per_page + 1, sizeof(*commits));
	if (!commits)
		return axil_respond_plain(fd, 500, "OOM");

	int n = forge_git_log(repo_dir, ref, NULL, per_page + 1, page * per_page,
	                      commits, per_page + 1);
	if (n < 0)
		n = 0;
	int has_more = ((size_t)n > per_page);
	size_t show_n = has_more ? per_page : (size_t)n;

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_commits(&meta, ref, commits, show_n, page, has_more);
	free(commits);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[320];
	snprintf(title, sizeof(title), "Commits (%s) — %s/%s", ref, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/commits/%s", meta.org, meta.name, ref);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_commit_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char sha[FORGE_MAX_SHA] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "sha", sha, sizeof(sha)) <= 0 || !forge_valid_sha(sha))
		return axil_respond_plain(fd, 400, "Invalid commit SHA");

	forge_commit_t commit;
	char *diff_raw = NULL;
	size_t diff_len = 0;
	if (forge_git_commit_show(repo_dir, sha, &commit, &diff_raw, &diff_len,
	                          FORGE_DIFF_MAX_BYTES) != 0)
		return axil_respond_plain(fd, 404, "Commit not found");

	char *diff_html = forge_hl_render_diff(diff_raw, diff_len);
	free(diff_raw);

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_commit(&meta, &commit, diff_html);
	free(commit.body);
	free(diff_html);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[320];
	snprintf(title, sizeof(title), "%s — %s/%s", commit.short_sha, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/commit/%s", meta.org, meta.name, commit.sha);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_compare_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char spec[FORGE_MAX_REF * 2 + 8] = { 0 };
	char base[FORGE_MAX_REF] = { 0 }, head[FORGE_MAX_REF] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	int three_dot = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "spec", spec, sizeof(spec)) <= 0 ||
	    forge_parse_compare_spec(spec, base, sizeof(base), head, sizeof(head), &three_dot) != 0)
		return axil_respond_plain(fd, 400, "Invalid compare spec (use base..head)");

	forge_commit_t *commits = calloc(50, sizeof(*commits));
	if (!commits)
		return axil_respond_plain(fd, 500, "OOM");
	size_t ncommits = 0;
	char *diff_raw = NULL;
	size_t diff_len = 0;

	if (forge_git_compare(repo_dir, base, head, three_dot,
	                      commits, 50, &ncommits,
	                      &diff_raw, &diff_len, FORGE_DIFF_MAX_BYTES) != 0)
	{
		free(commits);
		return axil_respond_plain(fd, 404, "Refs not found");
	}

	char *diff_html = forge_hl_render_diff(diff_raw, diff_len);
	free(diff_raw);

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_compare(&meta, base, head, three_dot,
	                                      commits, ncommits, diff_html);
	free(commits);
	free(diff_html);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[320], path[512];
	snprintf(title, sizeof(title), "Compare %s — %s/%s", spec, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/compare/%s", meta.org, meta.name, spec);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_refs_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;

	forge_ref_t *refs = calloc(FORGE_MAX_REFS, sizeof(*refs));
	if (!refs)
		return axil_respond_plain(fd, 500, "OOM");
	int n = forge_git_refs(repo_dir, refs, FORGE_MAX_REFS);
	if (n < 0)
		n = 0;

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_refs(&meta, refs, (size_t)n);
	free(refs);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "Refs — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/refs", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_archive_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char spec[FORGE_MAX_REF + 16] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (axil_param(fd, "spec", spec, sizeof(spec)) <= 0)
		return axil_respond_plain(fd, 400, "Invalid archive spec");

	size_t slen = strlen(spec);
	if (slen <= 7 || strcmp(spec + slen - 7, ".tar.gz") != 0)
		return axil_respond_plain(fd, 400, "Only .tar.gz archives are supported");

	char ref[FORGE_MAX_REF];
	size_t rlen = slen - 7;
	if (rlen >= sizeof(ref))
		return axil_respond_plain(fd, 400, "Ref too long");
	memcpy(ref, spec, rlen);
	ref[rlen] = '\0';
	if (!forge_valid_ref(ref))
		return axil_respond_plain(fd, 400, "Invalid ref");

	char prefix[256];
	snprintf(prefix, sizeof(prefix), "%s-%s", meta.name, ref);

	uint8_t *tgz = NULL;
	size_t tgz_len = 0;
	if (forge_git_archive_targz(repo_dir, ref, prefix, &tgz, &tgz_len,
	                            FORGE_ARCHIVE_MAX_BYTES) != 0)
		return axil_respond_plain(fd, 404, "Archive ref not found");

	char disp[320];
	snprintf(disp, sizeof(disp), "attachment; filename=\"%s-%s.tar.gz\"",
	         meta.name, ref);
	int rc = forge_send_bytes(fd, "application/gzip", disp,
	                          tgz, tgz_len, meta.is_private);
	free(tgz);
	return rc;
}

static int
forge_releases_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;

	forge_ref_t *refs = calloc(FORGE_MAX_REFS, sizeof(*refs));
	forge_release_t *rels = calloc(FORGE_MAX_REFS, sizeof(*rels));
	if (!refs || !rels) {
		free(refs);
		free(rels);
		return axil_respond_plain(fd, 500, "OOM");
	}

	int nrefs = forge_git_refs(repo_dir, refs, FORGE_MAX_REFS);
	size_t nrels = 0;
	const char *rel_root = forge_releases_root();
	const char *pkg_key = meta.software_id[0] ? meta.software_id : meta.name;

	for (int i = 0; i < nrefs; i++) {
		if (!refs[i].is_tag)
			continue;
		forge_release_t *rel = &rels[nrels++];
		memset(rel, 0, sizeof(*rel));
		snprintf(rel->tag, sizeof(rel->tag), "%s", refs[i].name);
		snprintf(rel->sha_short, sizeof(rel->sha_short), "%s", refs[i].short_sha);
		snprintf(rel->date, sizeof(rel->date), "%s", refs[i].date);
		snprintf(rel->message, sizeof(rel->message), "%s", refs[i].subject);

		if (!meta.is_private) {
			char sums_path[PATH_MAX];
			snprintf(sums_path, sizeof(sums_path), "%s/%s/%s/SHA256SUMS",
			         rel_root, pkg_key, rel->tag);
			if (read_small_text_file(sums_path, rel->sha256sums,
			                         sizeof(rel->sha256sums)) == 0)
			{
				snprintf(rel->pkg_url, sizeof(rel->pkg_url),
				         "/releases/%s/%s/", pkg_key, rel->tag);
			}
			char dir_path[PATH_MAX];
			struct stat st;
			snprintf(dir_path, sizeof(dir_path), "%s/%s/%s/npm",
			         rel_root, pkg_key, rel->tag);
			if (stat(dir_path, &st) == 0)
				snprintf(rel->npm_url, sizeof(rel->npm_url), "/npm/");
			snprintf(dir_path, sizeof(dir_path), "%s/%s/%s/bark",
			         rel_root, pkg_key, rel->tag);
			if (stat(dir_path, &st) == 0)
				snprintf(rel->bark_url, sizeof(rel->bark_url),
				         "/bark/open/%s/manifest", pkg_key);
		}
	}

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_releases(&meta, rels, nrels);
	free(refs);
	free(rels);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "Releases — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/releases", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

/* ------------------------------------------------------------------ */
/* Phase 3: Issues, Forks & Pull Requests                              */
/* ------------------------------------------------------------------ */

static int
forge_issues_list_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;

	int state_filter = FORGE_STATE_OPEN;
	char qs[512] = { 0 }, state_s[16] = { 0 }, query[128] = { 0 }, label[64] = { 0 };
	if (axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING") == 0 && qs[0]) {
		forge_form_get(qs, "state", state_s, sizeof(state_s));
		forge_form_get(qs, "q", query, sizeof(query));
		forge_form_get(qs, "label", label, sizeof(label));
		if (strcmp(state_s, "closed") == 0)
			state_filter = FORGE_STATE_CLOSED;
		else if (strcmp(state_s, "all") == 0)
			state_filter = -1;
	}

	forge_issue_t *issues = calloc(FORGE_MAX_ISSUES, sizeof(*issues));
	if (!issues)
		return axil_respond_plain(fd, 500, "OOM");
	int n = forge_issue_list(forge_state_root(), org, repo, state_filter,
	                         label[0] ? label : NULL,
	                         query[0] ? query : NULL,
	                         issues, FORGE_MAX_ISSUES);
	if (n < 0)
		n = 0;

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_issues_list(
	        &meta, user, state_filter, query, label, issues, (size_t)n);
	free(issues);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "Issues — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/issues", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_issue_new_get_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	char ret[320];
	snprintf(ret, sizeof(ret), "%%2Fgit%%2F%s%%2F%s%%2Fissues%%2Fnew", org, repo);
	if (forge_require_login(fd, user, ret) != 0)
		return 0;

	char csrf[33] = { 0 };
	csrf_set_cookie(fd, csrf, sizeof(csrf));

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_issue_new(&meta, csrf, NULL);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "New Issue — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/issues/new", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_issue_new_post_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");

	char csrf[64] = { 0 }, title[256] = { 0 }, labels[256] = { 0 }, assignee[FORGE_MAX_USER] = { 0 };
	char *ibody = calloc(1, 32768);
	if (!ibody)
		return axil_respond_plain(fd, 500, "OOM");

	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "title", title, sizeof(title));
	forge_form_get(body, "labels", labels, sizeof(labels));
	forge_form_get(body, "assignee", assignee, sizeof(assignee));
	forge_form_get(body, "body", ibody, 32768);

	if (csrf_validate(fd, csrf) != 0) {
		free(ibody);
		return axil_respond_plain(fd, 403, "Invalid CSRF token");
	}
	if (!title[0]) {
		free(ibody);
		return axil_respond_plain(fd, 400, "Title is required");
	}

	uint32_t id = 0;
	int rc = forge_issue_create(forge_state_root(), org, repo, user,
	                            title, ibody, labels, assignee, &id);
	free(ibody);
	if (rc != 0)
		return axil_respond_plain(fd, 500, "Failed to create issue");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/issues/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_issue_detail_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Issue not found");

	forge_issue_t issue;
	if (forge_issue_get(forge_state_root(), org, repo, id, &issue) != 0)
		return axil_respond_plain(fd, 404, "Issue not found");

	forge_comment_t *comments = calloc(FORGE_MAX_COMMENTS, sizeof(*comments));
	char **chtmls = calloc(FORGE_MAX_COMMENTS, sizeof(*chtmls));
	if (!comments || !chtmls) {
		free(issue.body);
		free(comments);
		free(chtmls);
		return axil_respond_plain(fd, 500, "OOM");
	}

	int nc = forge_issue_comments_list(forge_state_root(), org, repo, id,
	                                   comments, FORGE_MAX_COMMENTS);
	if (nc < 0)
		nc = 0;
	for (int i = 0; i < nc; i++)
		chtmls[i] = forge_render_md_plain(comments[i].body);

	char *body_html = forge_render_md_plain(issue.body);
	char csrf[33] = { 0 };
	if (user && user[0])
		csrf_set_cookie(fd, csrf, sizeof(csrf));

	int can_toggle = (user && user[0] &&
	                  (strcmp(user, issue.author) == 0 ||
	                   forge_can_write_repo(org, repo, user)));

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_issue_detail(
	        &meta, user, csrf[0] ? csrf : NULL, can_toggle,
	        &issue, body_html,
	        comments, (const char *const *)chtmls, (size_t)nc);

	free(body_html);
	free(issue.body);
	for (int i = 0; i < nc; i++)
		free(chtmls[i]);
	free(chtmls);
	forge_comments_free(comments, (size_t)nc);
	free(comments);

	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[320], path[320];
	snprintf(title, sizeof(title), "#%u %s — %s/%s", id, issue.title, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/issues/%u", meta.org, meta.name, id);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_issue_comment_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Issue not found");

	char csrf[64] = { 0 };
	char *cbody = calloc(1, 32768);
	if (!cbody)
		return axil_respond_plain(fd, 500, "OOM");
	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "body", cbody, 32768);

	if (csrf_validate(fd, csrf) != 0) {
		free(cbody);
		return axil_respond_plain(fd, 403, "Invalid CSRF token");
	}
	if (!cbody[0]) {
		free(cbody);
		return axil_respond_plain(fd, 400, "Comment body is required");
	}

	int rc = forge_issue_comment_add(forge_state_root(), org, repo, id, user, cbody, NULL);
	free(cbody);
	if (rc != 0)
		return axil_respond_plain(fd, 404, "Issue not found");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/issues/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_issue_state_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Issue not found");

	char csrf[64] = { 0 }, state_s[16] = { 0 };
	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "state", state_s, sizeof(state_s));
	if (csrf_validate(fd, csrf) != 0)
		return axil_respond_plain(fd, 403, "Invalid CSRF token");

	forge_issue_t issue;
	if (forge_issue_get(forge_state_root(), org, repo, id, &issue) != 0)
		return axil_respond_plain(fd, 404, "Issue not found");
	free(issue.body);

	if (strcmp(user, issue.author) != 0 && !forge_can_write_repo(org, repo, user))
		return axil_respond_plain(fd, 403, "Forbidden");

	uint8_t ns = (strcmp(state_s, "closed") == 0) ? FORGE_STATE_CLOSED : FORGE_STATE_OPEN;
	if (forge_issue_set_state(forge_state_root(), org, repo, id, ns) != 0)
		return axil_respond_plain(fd, 500, "Failed to update issue state");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/issues/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_fork_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");

	char csrf[64] = { 0 };
	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	if (csrf_validate(fd, csrf) != 0)
		return axil_respond_plain(fd, 403, "Invalid CSRF token");

	int rc = forge_repo_fork(forge_git_root(), org, repo, user,
	                         FORGE_MAX_USER_FORKS, forge_hook_src());
	if (rc == -2)
		return axil_respond_plain(fd, 409, "Fork already exists");
	if (rc == -3)
		return axil_respond_plain(fd, 429, "User fork quota exceeded");
	if (rc == -4)
		return axil_respond_plain(fd, 403, "Forbidden");
	if (rc != 0)
		return axil_respond_plain(fd, 500, "Failed to create fork");

	char loc[280];
	snprintf(loc, sizeof(loc), "/git/%s/%s", user, repo);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_pulls_list_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;

	int state_filter = FORGE_STATE_OPEN;
	char qs[256] = { 0 }, state_s[16] = { 0 };
	if (axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING") == 0 && qs[0]) {
		forge_form_get(qs, "state", state_s, sizeof(state_s));
		if (strcmp(state_s, "closed") == 0)
			state_filter = FORGE_STATE_CLOSED;
		else if (strcmp(state_s, "merged") == 0)
			state_filter = FORGE_STATE_MERGED;
		else if (strcmp(state_s, "all") == 0)
			state_filter = -1;
	}

	forge_pr_t *prs = calloc(FORGE_MAX_PRS, sizeof(*prs));
	if (!prs)
		return axil_respond_plain(fd, 500, "OOM");
	int n = forge_pr_list(forge_state_root(), org, repo, state_filter,
	                      prs, FORGE_MAX_PRS);
	if (n < 0)
		n = 0;

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_pulls_list(&meta, user, state_filter, prs, (size_t)n);
	free(prs);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "Pull Requests — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/pulls", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_pull_new_get_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	char ret[320];
	snprintf(ret, sizeof(ret), "%%2Fgit%%2F%s%%2F%s%%2Fpulls%%2Fnew", org, repo);
	if (forge_require_login(fd, user, ret) != 0)
		return 0;

	char def_ref[FORGE_MAX_REF] = { 0 };
	forge_git_default_ref(repo_dir, &meta, def_ref, sizeof(def_ref));
	char csrf[33] = { 0 };
	csrf_set_cookie(fd, csrf, sizeof(csrf));

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_pull_new(&meta, user, csrf, def_ref, NULL);
	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[256], path[280];
	snprintf(title, sizeof(title), "New Pull Request — %s/%s", meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/pulls/new", meta.org, meta.name);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_pull_new_post_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");

	char csrf[64] = { 0 }, title[256] = { 0 }, base_ref[FORGE_MAX_REF] = { 0 };
	char head_org[FORGE_MAX_ORG] = { 0 }, head_repo[FORGE_MAX_REPO] = { 0 };
	char head_ref[FORGE_MAX_REF] = { 0 };
	char *pbody = calloc(1, 32768);
	if (!pbody)
		return axil_respond_plain(fd, 500, "OOM");

	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "title", title, sizeof(title));
	forge_form_get(body, "base_ref", base_ref, sizeof(base_ref));
	forge_form_get(body, "head_org", head_org, sizeof(head_org));
	forge_form_get(body, "head_repo", head_repo, sizeof(head_repo));
	forge_form_get(body, "head_ref", head_ref, sizeof(head_ref));
	forge_form_get(body, "body", pbody, 32768);

	if (csrf_validate(fd, csrf) != 0) {
		free(pbody);
		return axil_respond_plain(fd, 403, "Invalid CSRF token");
	}
	if (!head_org[0])
		snprintf(head_org, sizeof(head_org), "%s", org);
	if (!head_repo[0])
		snprintf(head_repo, sizeof(head_repo), "%s", repo);

	/* Ensure submitting user has read access to the source head repo */
	if (forge_repo_check_access(forge_git_root(), head_org, head_repo,
	                            user, 0, NULL) != FORGE_ACL_OK)
	{
		free(pbody);
		return axil_respond_plain(fd, 403, "Cannot access head repository");
	}

	uint32_t id = 0;
	int rc = forge_pr_create_ref(forge_state_root(), forge_git_root(),
	                             org, repo, user, title, pbody,
	                             base_ref, head_org, head_repo, head_ref, &id);
	free(pbody);
	if (rc != 0)
		return axil_respond_plain(fd, 400, "Failed to create pull request (check refs)");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/pulls/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_pull_patch_post_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");

	char csrf[64] = { 0 }, title[256] = { 0 }, base_ref[FORGE_MAX_REF] = { 0 };
	char *pbody = calloc(1, 32768);
	char *patch = calloc(1, 262144);
	if (!pbody || !patch) {
		free(pbody);
		free(patch);
		return axil_respond_plain(fd, 500, "OOM");
	}

	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "title", title, sizeof(title));
	forge_form_get(body, "base_ref", base_ref, sizeof(base_ref));
	forge_form_get(body, "body", pbody, 32768);
	forge_form_get(body, "patch", patch, 262144);

	if (csrf_validate(fd, csrf) != 0) {
		free(pbody);
		free(patch);
		return axil_respond_plain(fd, 403, "Invalid CSRF token");
	}
	if (!title[0] || !patch[0]) {
		free(pbody);
		free(patch);
		return axil_respond_plain(fd, 400, "Title and patch are required");
	}

	uint32_t id = 0;
	int rc = forge_pr_create_patch(forge_state_root(), org, repo, user,
	                               title, pbody, base_ref,
	                               patch, strlen(patch), &id);
	free(pbody);
	free(patch);
	if (rc != 0)
		return axil_respond_plain(fd, 400, "Failed to submit patch PR");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/pulls/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_pull_detail_handler(int fd, char *body)
{
	(void)body;
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");

	forge_pr_t pr;
	if (forge_pr_get(forge_state_root(), org, repo, id, &pr) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");

	int mergeable = 0;
	char conflicts[2048] = { 0 };
	if (pr.state == FORGE_STATE_OPEN && !pr.is_patch)
		(void)forge_pr_check_mergeable(repo_dir, pr.base_ref, pr.id,
		                               &mergeable, conflicts, sizeof(conflicts));

	forge_commit_t *commits = calloc(50, sizeof(*commits));
	forge_comment_t *comments = calloc(FORGE_MAX_COMMENTS, sizeof(*comments));
	char **chtmls = calloc(FORGE_MAX_COMMENTS, sizeof(*chtmls));
	if (!commits || !comments || !chtmls) {
		free(pr.body);
		free(commits);
		free(comments);
		free(chtmls);
		return axil_respond_plain(fd, 500, "OOM");
	}

	size_t ncommits = 0, diff_len = 0;
	char *diff_raw = NULL;
	(void)forge_pr_diff_and_commits(forge_state_root(), repo_dir, org, repo, &pr,
	                                commits, 50, &ncommits,
	                                &diff_raw, &diff_len);
	char *diff_html = diff_raw ? forge_hl_render_diff(diff_raw, diff_len) : NULL;
	free(diff_raw);

	int nc = forge_pr_comments_list(forge_state_root(), org, repo, id,
	                                comments, FORGE_MAX_COMMENTS);
	if (nc < 0)
		nc = 0;
	for (int i = 0; i < nc; i++)
		chtmls[i] = forge_render_md_plain(comments[i].body);

	char *body_html = forge_render_md_plain(pr.body);
	char csrf[33] = { 0 };
	if (user && user[0])
		csrf_set_cookie(fd, csrf, sizeof(csrf));

	int can_write = forge_can_write_repo(org, repo, user);
	int can_toggle = (can_write || (user && strcmp(user, pr.author) == 0));

	site_ui_set_locale(i18n_resolve_locale(fd));
	bud_node *view = forge_render_pull_detail(
	        &meta, user, csrf[0] ? csrf : NULL, can_write, can_toggle,
	        &pr, body_html, mergeable, conflicts,
	        commits, ncommits, diff_html,
	        comments, (const char *const *)chtmls, (size_t)nc);

	free(body_html);
	free(diff_html);
	free(pr.body);
	free(commits);
	for (int i = 0; i < nc; i++)
		free(chtmls[i]);
	free(chtmls);
	forge_comments_free(comments, (size_t)nc);
	free(comments);

	if (!view)
		return axil_respond_plain(fd, 500, "OOM");

	char title[320], path[320];
	snprintf(title, sizeof(title), "PR #%u %s — %s/%s", id, pr.title, meta.org, meta.name);
	snprintf(path, sizeof(path), "/git/%s/%s/pulls/%u", meta.org, meta.name, id);
	return forge_send_page(fd, title, path, user, view);
}

static int
forge_pull_comment_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");

	char csrf[64] = { 0 }, verdict_s[32] = { 0 }, file_path[256] = { 0 }, line_s[16] = { 0 };
	char *cbody = calloc(1, 32768);
	if (!cbody)
		return axil_respond_plain(fd, 500, "OOM");

	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "verdict", verdict_s, sizeof(verdict_s));
	forge_form_get(body, "file_path", file_path, sizeof(file_path));
	forge_form_get(body, "line_num", line_s, sizeof(line_s));
	forge_form_get(body, "body", cbody, 32768);

	if (csrf_validate(fd, csrf) != 0) {
		free(cbody);
		return axil_respond_plain(fd, 403, "Invalid CSRF token");
	}
	if (!cbody[0]) {
		free(cbody);
		return axil_respond_plain(fd, 400, "Comment body is required");
	}

	uint8_t verdict = FORGE_VERDICT_COMMENT;
	if (strcmp(verdict_s, "approve") == 0)
		verdict = FORGE_VERDICT_APPROVE;
	else if (strcmp(verdict_s, "request_changes") == 0)
		verdict = FORGE_VERDICT_CHANGES;

	int32_t line_num = 0;
	if (line_s[0]) {
		long ln = strtol(line_s, NULL, 10);
		if (ln > 0 && ln < 10000000)
			line_num = (int32_t)ln;
	}

	int rc = forge_pr_comment_add(forge_state_root(), org, repo, id, user,
	                              file_path, line_num, verdict, cbody, NULL);
	free(cbody);
	if (rc != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/pulls/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_pull_merge_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");
	if (!forge_can_write_repo(org, repo, user))
		return axil_respond_plain(fd, 403, "Write permission required to merge");

	char csrf[64] = { 0 }, mode[16] = { 0 }, msg[512] = { 0 };
	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "mode", mode, sizeof(mode));
	forge_form_get(body, "message", msg, sizeof(msg));
	if (csrf_validate(fd, csrf) != 0)
		return axil_respond_plain(fd, 403, "Invalid CSRF token");

	int squash = (strcmp(mode, "squash") == 0);
	char sha[FORGE_MAX_SHA] = { 0 };
	int rc = forge_pr_merge(forge_state_root(), repo_dir, org, repo, id, user,
	                        squash, msg[0] ? msg : NULL, sha, sizeof(sha));
	if (rc == -2)
		return axil_respond_plain(fd, 409, "Merge conflict");
	if (rc == -3)
		return axil_respond_plain(fd, 400, "Pull request is not mergeable");
	if (rc != 0)
		return axil_respond_plain(fd, 500, "Merge failed");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/pulls/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

static int
forge_pull_state_handler(int fd, char *body)
{
	char org[FORGE_MAX_ORG] = { 0 }, repo[FORGE_MAX_REPO] = { 0 };
	char repo_dir[PATH_MAX] = { 0 };
	forge_repo_meta_t meta;
	const char *user = NULL;
	uint32_t id = 0;

	if (forge_load_repo_access(fd, org, sizeof(org), repo, sizeof(repo),
	                           repo_dir, sizeof(repo_dir), &meta, &user) != 0)
		return 1;
	if (!user || !user[0])
		return axil_respond_plain(fd, 401, "Authentication required");
	if (forge_parse_u32_param(fd, "id", &id) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");

	char csrf[64] = { 0 }, state_s[16] = { 0 };
	forge_form_get(body, "csrf_token", csrf, sizeof(csrf));
	forge_form_get(body, "state", state_s, sizeof(state_s));
	if (csrf_validate(fd, csrf) != 0)
		return axil_respond_plain(fd, 403, "Invalid CSRF token");

	forge_pr_t pr;
	if (forge_pr_get(forge_state_root(), org, repo, id, &pr) != 0)
		return axil_respond_plain(fd, 404, "Pull request not found");
	free(pr.body);

	if (pr.state == FORGE_STATE_MERGED)
		return axil_respond_plain(fd, 400, "Merged pull request cannot change state");
	if (strcmp(user, pr.author) != 0 && !forge_can_write_repo(org, repo, user))
		return axil_respond_plain(fd, 403, "Forbidden");

	uint8_t ns = (strcmp(state_s, "closed") == 0) ? FORGE_STATE_CLOSED : FORGE_STATE_OPEN;
	if (forge_pr_set_state(forge_state_root(), org, repo, id, ns) != 0)
		return axil_respond_plain(fd, 500, "Failed to update pull request state");

	char loc[320];
	snprintf(loc, sizeof(loc), "/git/%s/%s/pulls/%u", org, repo, id);
	axil_header_set(fd, "Location", loc);
	axil_respond(fd, 303, "");
	return 0;
}

/* ------------------------------------------------------------------ */
/* Module Initialization                                               */
/* ------------------------------------------------------------------ */

void
xy_install(void)
{
	static char proxy_target[256];
	unsigned short proxy_port = 0;

	xy_load("./mods/common/common");
	xy_load("./mods/auth/auth");
	i18n_register_dict(forge_dict, FORGE_DICT_COUNT);

	const char *tcp_host = getenv("FORGE_GIT_HOST");
	const char *tcp_port = getenv("FORGE_GIT_PORT");
	const char *sock_env = getenv("FORGE_GIT_SOCK");

	if (tcp_host && tcp_host[0] && tcp_port && atoi(tcp_port) > 0) {
		snprintf(proxy_target, sizeof(proxy_target), "%s", tcp_host);
		proxy_port = (unsigned short)atoi(tcp_port);
	} else {
		const char *sp = (sock_env && sock_env[0]) ? sock_env
		                                           : "var/forge/git.sock";
		if (strncmp(sp, "unix:", 5) == 0)
			snprintf(proxy_target, sizeof(proxy_target), "%s", sp);
		else
			snprintf(proxy_target, sizeof(proxy_target), "unix:%s", sp);
		proxy_port = 0;
	}

	/* Phase 2 Web Code Browser routes (checked before Smart HTTP proxy) */
	axil_register_handler("GET:/git", forge_index_handler);
	axil_register_handler("GET:/git/", forge_index_handler);
	axil_register_handler("GET:/git/:org", forge_org_handler);
	axil_register_handler("GET:/git/:org/:repo", forge_repo_overview_handler);
	axil_register_handler("GET:/git/:org/:repo/tree/:ref", forge_tree_handler);
	axil_register_handler("GET:/git/:org/:repo/tree/:ref/*", forge_tree_handler);
	axil_register_handler("GET:/git/:org/:repo/blob/:ref/*", forge_blob_handler);
	axil_register_handler("GET:/git/:org/:repo/raw/:ref/*", forge_raw_handler);
	axil_register_handler("GET:/git/:org/:repo/commits", forge_commits_handler);
	axil_register_handler("GET:/git/:org/:repo/commits/:ref", forge_commits_handler);
	axil_register_handler("GET:/git/:org/:repo/commit/:sha", forge_commit_handler);
	axil_register_handler("GET:/git/:org/:repo/compare/:spec", forge_compare_handler);
	axil_register_handler("GET:/git/:org/:repo/refs", forge_refs_handler);
	axil_register_handler("GET:/git/:org/:repo/archive/:spec", forge_archive_handler);
	axil_register_handler("GET:/git/:org/:repo/releases", forge_releases_handler);

	/* Phase 3 Issues, Forks & Pull Requests (literal subpaths before :id) */
	axil_register_handler("GET:/git/:org/:repo/issues", forge_issues_list_handler);
	axil_register_handler("GET:/git/:org/:repo/issues/new", forge_issue_new_get_handler);
	axil_register_handler("POST:/git/:org/:repo/issues/new", forge_issue_new_post_handler);
	axil_register_handler("GET:/git/:org/:repo/issues/:id", forge_issue_detail_handler);
	axil_register_handler("POST:/git/:org/:repo/issues/:id/comment", forge_issue_comment_handler);
	axil_register_handler("POST:/git/:org/:repo/issues/:id/state", forge_issue_state_handler);

	axil_register_handler("POST:/git/:org/:repo/fork", forge_fork_handler);

	axil_register_handler("GET:/git/:org/:repo/pulls", forge_pulls_list_handler);
	axil_register_handler("GET:/git/:org/:repo/pulls/new", forge_pull_new_get_handler);
	axil_register_handler("POST:/git/:org/:repo/pulls/new", forge_pull_new_post_handler);
	axil_register_handler("POST:/git/:org/:repo/pulls/patch", forge_pull_patch_post_handler);
	axil_register_handler("GET:/git/:org/:repo/pulls/:id", forge_pull_detail_handler);
	axil_register_handler("POST:/git/:org/:repo/pulls/:id/comment", forge_pull_comment_handler);
	axil_register_handler("POST:/git/:org/:repo/pulls/:id/merge", forge_pull_merge_handler);
	axil_register_handler("POST:/git/:org/:repo/pulls/:id/state", forge_pull_state_handler);

	/* Phase 1 Smart HTTP Git proxy (/git/<org>/<repo>.git/info/refs, etc.) */
	axil_proxy_prefix("/git/", proxy_target, proxy_port);
}
