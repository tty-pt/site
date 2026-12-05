#define _POSIX_C_SOURCE 200809L

#include "forge_acl.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

int
forge_valid_ident(const char *s)
{
	if (!s || !s[0] || s[0] == '.' || s[0] == '-')
		return 0;
	size_t n = 0;
	for (const char *p = s; *p; p++, n++) {
		unsigned char c = (unsigned char)*p;
		if (n >= FORGE_MAX_REPO - 1u)
			return 0;
		if (c == '.' && p[1] == '.')
			return 0;
		if (!(isalnum(c) || c == '_' || c == '-' || c == '.'))
			return 0;
	}
	return n > 0;
}

static int
valid_objects_subpath(const char *sub)
{
	if (strncmp(sub, "objects/", 8) != 0)
		return 0;
	const char *p = sub + 8;
	if (!*p || *p == '/' || *p == '.')
		return 0;
	for (; *p; p++) {
		unsigned char c = (unsigned char)*p;
		if (c == '.' && p[1] == '.')
			return 0;
		if (c == '/' && p[1] == '/')
			return 0;
		if (!(isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-'))
			return 0;
	}
	return 1;
}

static int
query_has_service_receive_pack(const char *query)
{
	if (!query || !query[0])
		return 0;
	const char *p = query;
	while (*p) {
		const char *amp = strchr(p, '&');
		size_t len = amp ? (size_t)(amp - p) : strlen(p);
		if (len == 24 && strncmp(p, "service=git-receive-pack", 24) == 0)
			return 1;
		if (!amp)
			break;
		p = amp + 1;
	}
	return 0;
}

int
forge_parse_git_http_path(const char *uri, const char *query,
                          char *out_org, size_t org_sz,
                          char *out_repo, size_t repo_sz,
                          char *out_subpath, size_t subpath_sz,
                          int *out_need_write)
{
	if (!uri || strncmp(uri, "/git/", 5) != 0)
		return -1;

	const char *p = uri + 5;
	const char *slash1 = strchr(p, '/');
	if (!slash1 || slash1 == p)
		return -1;
	size_t org_len = (size_t)(slash1 - p);
	if (org_len >= org_sz || org_len >= FORGE_MAX_ORG)
		return -1;

	char org[FORGE_MAX_ORG];
	memcpy(org, p, org_len);
	org[org_len] = '\0';
	if (!forge_valid_ident(org))
		return -1;

	const char *rstart = slash1 + 1;
	const char *slash2 = strchr(rstart, '/');
	if (!slash2 || slash2 == rstart)
		return -1;
	size_t rseg_len = (size_t)(slash2 - rstart);
	if (rseg_len < 5 || rseg_len >= FORGE_MAX_REPO + 4)
		return -1;
	if (memcmp(rstart + rseg_len - 4, ".git", 4) != 0)
		return -1;

	size_t repo_len = rseg_len - 4;
	if (repo_len == 0 || repo_len >= repo_sz || repo_len >= FORGE_MAX_REPO)
		return -1;
	char repo[FORGE_MAX_REPO];
	memcpy(repo, rstart, repo_len);
	repo[repo_len] = '\0';
	if (!forge_valid_ident(repo))
		return -1;

	const char *sub = slash2 + 1;
	size_t sub_len = strlen(sub);
	if (sub_len == 0 || sub_len >= subpath_sz || sub_len >= FORGE_MAX_SUBPATH)
		return -1;

	int need_write = 0;
	if (strcmp(sub, "info/refs") == 0) {
		need_write = query_has_service_receive_pack(query);
	} else if (strcmp(sub, "git-upload-pack") == 0) {
		need_write = 0;
	} else if (strcmp(sub, "git-receive-pack") == 0) {
		need_write = 1;
	} else if (strcmp(sub, "HEAD") == 0 || valid_objects_subpath(sub)) {
		need_write = 0;
	} else {
		return -1;
	}

	snprintf(out_org, org_sz, "%s", org);
	snprintf(out_repo, repo_sz, "%s", repo);
	snprintf(out_subpath, subpath_sz, "%s", sub);
	if (out_need_write)
		*out_need_write = need_write;
	return 0;
}

int
forge_parse_ssh_command(const char *cmd,
                        char *out_service, size_t service_sz,
                        char *out_org, size_t org_sz,
                        char *out_repo, size_t repo_sz,
                        int *out_need_write)
{
	if (!cmd || !cmd[0])
		return -1;

	/* Reject any control characters or shell metacharacters upfront */
	for (const char *c = cmd; *c; c++) {
		unsigned char ch = (unsigned char)*c;
		if (ch < 0x20u || ch == 0x7fu ||
		    ch == ';' || ch == '|' || ch == '&' || ch == '$' ||
		    ch == '`' || ch == '(' || ch == ')' || ch == '<' ||
		    ch == '>' || ch == '\\' || ch == '"')
			return -1;
	}

	const char *service = NULL;
	int need_write = 0;
	const char *rest = NULL;

	if (strncmp(cmd, "git-upload-pack ", 16) == 0) {
		service = "git-upload-pack";
		need_write = 0;
		rest = cmd + 16;
	} else if (strncmp(cmd, "git-receive-pack ", 17) == 0) {
		service = "git-receive-pack";
		need_write = 1;
		rest = cmd + 17;
	} else {
		return -1;
	}

	/* Strip optional single quotes around argument */
	size_t rlen = strlen(rest);
	if (rlen >= 2 && rest[0] == '\'' && rest[rlen - 1u] == '\'') {
		rest++;
		rlen -= 2;
	}
	/* Reject embedded quotes or whitespace (prevents multi-arg injection) */
	for (size_t i = 0; i < rlen; i++) {
		if (rest[i] == '\'' || isspace((unsigned char)rest[i]))
			return -1;
	}
	/* Allow optional leading '/' */
	if (rlen > 0 && rest[0] == '/') {
		rest++;
		rlen--;
	}
	/* Allow optional leading "git/" prefix */
	if (rlen > 4 && strncmp(rest, "git/", 4) == 0) {
		rest += 4;
		rlen -= 4;
	}

	char pathbuf[FORGE_MAX_ORG + FORGE_MAX_REPO + 16];
	if (rlen == 0 || rlen >= sizeof(pathbuf))
		return -1;
	memcpy(pathbuf, rest, rlen);
	pathbuf[rlen] = '\0';

	char *slash = strchr(pathbuf, '/');
	if (!slash || slash == pathbuf || strchr(slash + 1, '/') != NULL)
		return -1;
	*slash = '\0';
	char *org = pathbuf;
	char *repo = slash + 1;

	size_t repolen = strlen(repo);
	if (repolen > 4 && strcmp(repo + repolen - 4, ".git") == 0)
		repo[repolen - 4] = '\0';

	if (!forge_valid_ident(org) || !forge_valid_ident(repo))
		return -1;
	if (strlen(org) >= org_sz || strlen(repo) >= repo_sz ||
	    strlen(service) >= service_sz)
		return -1;

	snprintf(out_service, service_sz, "%s", service);
	snprintf(out_org, org_sz, "%s", org);
	snprintf(out_repo, repo_sz, "%s", repo);
	if (out_need_write)
		*out_need_write = need_write;
	return 0;
}

static int
csv_contains(const char *csv, const char *needle)
{
	if (!csv || !csv[0] || !needle || !needle[0])
		return 0;
	size_t nlen = strlen(needle);
	const char *p = csv;
	while (*p) {
		while (*p == ' ' || *p == '\t' || *p == ',')
			p++;
		const char *start = p;
		while (*p && *p != ',')
			p++;
		const char *end = p;
		while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
			end--;
		if ((size_t)(end - start) == nlen && memcmp(start, needle, nlen) == 0)
			return 1;
	}
	return 0;
}

int
forge_repo_read_meta(const char *git_root, const char *org, const char *repo,
                     forge_repo_meta_t *out)
{
	if (!git_root || !git_root[0] || !forge_valid_ident(org) ||
	    !forge_valid_ident(repo) || !out)
		return -1;

	char rdir[PATH_MAX];
	int n = snprintf(rdir, sizeof(rdir), "%s/%s/%s.git", git_root, org, repo);
	if (n <= 0 || (size_t)n >= sizeof(rdir))
		return -1;

	struct stat st;
	if (stat(rdir, &st) != 0 || !S_ISDIR(st.st_mode))
		return -1;

	memset(out, 0, sizeof(*out));
	snprintf(out->org, sizeof(out->org), "%s", org);
	snprintf(out->name, sizeof(out->name), "%s", repo);
	snprintf(out->default_branch, sizeof(out->default_branch), "main");
	/* Fail-closed POSIX mode parity with mods/auth: 0700 dirs are always private */
	if ((st.st_mode & 0007) == 0)
		out->is_private = 1;

	char mpath[PATH_MAX];
	n = snprintf(mpath, sizeof(mpath), "%s/ttypt-meta", rdir);
	if (n <= 0 || (size_t)n >= sizeof(mpath))
		return 0;

	FILE *fp = fopen(mpath, "r");
	if (!fp)
		return 0;

	char line[600];
	while (fgets(line, sizeof(line), fp)) {
		size_t l = strlen(line);
		while (l > 0 && (line[l - 1u] == '\n' || line[l - 1u] == '\r'))
			line[--l] = '\0';
		if (l == 0 || line[0] == '#')
			continue;
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq++ = '\0';
		if (strcmp(line, "owner") == 0)
			snprintf(out->owner, sizeof(out->owner), "%s", eq);
		else if (strcmp(line, "software_id") == 0)
			snprintf(out->software_id, sizeof(out->software_id), "%s", eq);
		else if (strcmp(line, "default_branch") == 0)
			snprintf(out->default_branch, sizeof(out->default_branch), "%s", eq);
		else if (strcmp(line, "mirror_url") == 0)
			snprintf(out->mirror_url, sizeof(out->mirror_url), "%s", eq);
		else if (strcmp(line, "collaborators") == 0)
			snprintf(out->collaborators, sizeof(out->collaborators), "%s", eq);
		else if (strcmp(line, "readers") == 0)
			snprintf(out->readers, sizeof(out->readers), "%s", eq);
		else if (strcmp(line, "private") == 0 && strcmp(eq, "1") == 0)
			out->is_private = 1;
		else if (strcmp(line, "allow_forks") == 0)
			out->allow_forks = (uint8_t)(strcmp(eq, "1") == 0);
	}
	fclose(fp);
	return 0;
}

forge_acl_rc_t
forge_repo_check_access(const char *git_root,
                        const char *org, const char *repo,
                        const char *username, int need_write,
                        forge_repo_meta_t *out_meta)
{
	forge_repo_meta_t meta;
	if (forge_repo_read_meta(git_root, org, repo, &meta) != 0)
		return FORGE_ACL_NOT_FOUND;

	if (out_meta)
		*out_meta = meta;

	int has_user = (username && username[0] != '\0');
	int is_owner = has_user && meta.owner[0] && strcmp(meta.owner, username) == 0;
	int is_collab = has_user && csv_contains(meta.collaborators, username);
	int is_reader = has_user && csv_contains(meta.readers, username);

	if (need_write) {
		if (!has_user)
			return FORGE_ACL_UNAUTH;
		return (is_owner || is_collab) ? FORGE_ACL_OK : FORGE_ACL_FORBIDDEN;
	}

	if (!meta.is_private)
		return FORGE_ACL_OK;

	if (!has_user)
		return FORGE_ACL_UNAUTH;
	return (is_owner || is_collab || is_reader) ? FORGE_ACL_OK : FORGE_ACL_FORBIDDEN;
}
