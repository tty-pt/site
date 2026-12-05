#define _POSIX_C_SOURCE 200809L

#include "forge_git.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* ------------------------------------------------------------------ */
/* Strict Input Validators                                             */
/* ------------------------------------------------------------------ */

int
forge_valid_ref(const char *ref)
{
	if (!ref || !ref[0])
		return 0;
	if (ref[0] == '-' || ref[0] == '.' || ref[0] == '/')
		return 0;
	size_t len = 0;
	for (const char *p = ref; *p; p++, len++) {
		unsigned char c = (unsigned char)*p;
		if (len >= FORGE_MAX_REF - 1)
			return 0;
		if (c == '.' && p[1] == '.')
			return 0;
		if (c == '@' && p[1] == '{')
			return 0;
		if (c == '/' && p[1] == '/')
			return 0;
		if (!(isalnum(c) || c == '.' || c == '_' || c == '-' || c == '/'))
			return 0;
	}
	if (len == 0 || ref[len - 1] == '/' || ref[len - 1] == '.')
		return 0;
	return 1;
}

int
forge_valid_rel_path(const char *path)
{
	if (!path || !path[0])
		return 0;
	if (path[0] == '/' || path[0] == '\\')
		return 0;
	size_t len = 0;
	const char *p = path;
	while (*p) {
		const char *seg = p;
		size_t slen = 0;
		while (*p && *p != '/') {
			unsigned char c = (unsigned char)*p;
			if (len >= FORGE_MAX_PATH - 1)
				return 0;
			if (c < 0x20u || c == 0x7fu || c == '\\')
				return 0;
			p++;
			slen++;
			len++;
		}
		if (slen == 0)
			return 0;
		if ((slen == 1 && seg[0] == '.') ||
		    (slen == 2 && seg[0] == '.' && seg[1] == '.'))
			return 0;
		if (*p == '/') {
			p++;
			len++;
			if (!*p)
				return 0; /* trailing slash */
		}
	}
	return len > 0;
}

int
forge_valid_sha(const char *sha)
{
	if (!sha)
		return 0;
	size_t len = 0;
	for (const char *p = sha; *p; p++, len++) {
		if (len >= 40)
			return 0;
		if (!isxdigit((unsigned char)*p))
			return 0;
	}
	return (len >= 7 && len <= 40);
}

int
forge_parse_compare_spec(const char *spec,
                         char *out_base, size_t base_sz,
                         char *out_head, size_t head_sz,
                         int *out_three_dot)
{
	if (!spec || !spec[0])
		return -1;
	const char *dots = strstr(spec, "...");
	int three = 0;
	size_t sep_len = 2;
	if (dots) {
		three = 1;
		sep_len = 3;
	} else {
		dots = strstr(spec, "..");
		if (!dots)
			return -1;
	}
	size_t blen = (size_t)(dots - spec);
	const char *h = dots + sep_len;
	size_t hlen = strlen(h);
	if (blen == 0 || hlen == 0 || blen >= base_sz || hlen >= head_sz)
		return -1;
	memcpy(out_base, spec, blen);
	out_base[blen] = '\0';
	memcpy(out_head, h, hlen + 1);
	if (!forge_valid_ref(out_base) || !forge_valid_ref(out_head))
		return -1;
	if (out_three_dot)
		*out_three_dot = three;
	return 0;
}

int
forge_repo_dir_path(const char *git_root, const char *org, const char *repo,
                    char *out, size_t out_sz)
{
	if (!git_root || !git_root[0] || !out || out_sz == 0)
		return -1;
	if (!forge_valid_ident(org) || !forge_valid_ident(repo))
		return -1;
	int n = snprintf(out, out_sz, "%s/%s/%s.git", git_root, org, repo);
	if (n <= 0 || (size_t)n >= out_sz)
		return -1;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Bounded Direct-Exec Git Runner (No Shell)                           */
/* ------------------------------------------------------------------ */

static int
run_git_capture(const char *repo_dir, const char *const *extra_argv,
                size_t extra_argc,
                uint8_t **out_buf, size_t *out_len,
                size_t max_bytes, int *out_truncated)
{
	if (out_buf)
		*out_buf = NULL;
	if (out_len)
		*out_len = 0;
	if (out_truncated)
		*out_truncated = 0;

	if (!repo_dir || !repo_dir[0] || extra_argc > 24)
		return -1;

	int pfd[2];
	if (pipe(pfd) != 0)
		return -1;

	pid_t pid = fork();
	if (pid < 0) {
		close(pfd[0]);
		close(pfd[1]);
		return -1;
	}

	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], STDOUT_FILENO);
		close(pfd[1]);

		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2)
				close(devnull);
		}

		const char *argv[36];
		size_t ai = 0;
		argv[ai++] = "git";
		argv[ai++] = "-c";
		argv[ai++] = "core.fsmonitor=false";
		argv[ai++] = "-c";
		argv[ai++] = "safe.directory=*";
		argv[ai++] = "--git-dir";
		argv[ai++] = repo_dir;
		for (size_t i = 0; i < extra_argc; i++)
			argv[ai++] = extra_argv[i];
		argv[ai] = NULL;

		execvp("git", (char *const *)argv);
		_exit(127);
	}

	close(pfd[1]);

	size_t cap = 4096;
	if (max_bytes < cap)
		cap = max_bytes + 1;
	uint8_t *buf = malloc(cap);
	if (!buf) {
		close(pfd[0]);
		waitpid(pid, NULL, 0);
		return -1;
	}

	size_t len = 0;
	int truncated = 0;
	uint8_t tmp[8192];

	for (;;) {
		ssize_t n = read(pfd[0], tmp, sizeof(tmp));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0)
			break;
		if (!truncated) {
			size_t take = (size_t)n;
			if (len + take > max_bytes) {
				take = max_bytes - len;
				truncated = 1;
			}
			if (len + take + 1 > cap) {
				size_t ncap = cap * 2;
				while (ncap < len + take + 1)
					ncap *= 2;
				if (ncap > max_bytes + 1)
					ncap = max_bytes + 1;
				uint8_t *nb = realloc(buf, ncap);
				if (!nb) {
					free(buf);
					close(pfd[0]);
					waitpid(pid, NULL, 0);
					return -1;
				}
				buf = nb;
				cap = ncap;
			}
			if (take > 0) {
				memcpy(buf + len, tmp, take);
				len += take;
			}
			if (truncated) {
				/* Stop reading so child exits promptly on SIGPIPE */
				break;
			}
		}
	}

	close(pfd[0]);
	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR)
			break;
	}

	buf[len] = '\0';
	if (out_truncated)
		*out_truncated = truncated;

	/* If we intentionally closed pipe early after hitting max_bytes, treat
	 * SIGPIPE/nonzero as bounded success; otherwise require exit status 0. */
	if (!truncated && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) {
		free(buf);
		return -1;
	}

	if (out_buf)
		*out_buf = buf;
	else
		free(buf);
	if (out_len)
		*out_len = len;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Repo Discovery & Default Ref                                        */
/* ------------------------------------------------------------------ */

static int
repo_summary_cmp(const void *a, const void *b)
{
	const forge_repo_summary_t *ra = (const forge_repo_summary_t *)a;
	const forge_repo_summary_t *rb = (const forge_repo_summary_t *)b;
	int c = strcmp(ra->org, rb->org);
	if (c != 0)
		return c;
	return strcmp(ra->repo, rb->repo);
}

static void
scan_org_dir(const char *git_root, const char *org, const char *username,
             forge_repo_summary_t *out, size_t *count, size_t max_out)
{
	char org_path[PATH_MAX];
	if ((size_t)snprintf(org_path, sizeof(org_path), "%s/%s", git_root, org) >= sizeof(org_path))
		return;
	DIR *d = opendir(org_path);
	if (!d)
		return;

	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && *count < max_out) {
		const char *name = ent->d_name;
		size_t nlen = strlen(name);
		if (nlen <= 4 || strcmp(name + nlen - 4, ".git") != 0)
			continue;
		char repo[FORGE_MAX_REPO];
		size_t rlen = nlen - 4;
		if (rlen >= sizeof(repo))
			continue;
		memcpy(repo, name, rlen);
		repo[rlen] = '\0';
		if (!forge_valid_ident(repo))
			continue;

		forge_repo_meta_t meta;
		if (forge_repo_check_access(git_root, org, repo, username, 0, &meta) != FORGE_ACL_OK)
			continue;

		forge_repo_summary_t *s = &out[*count];
		memset(s, 0, sizeof(*s));
		snprintf(s->org, sizeof(s->org), "%s", org);
		snprintf(s->repo, sizeof(s->repo), "%s", repo);
		snprintf(s->owner, sizeof(s->owner), "%s", meta.owner);
		snprintf(s->software_id, sizeof(s->software_id), "%s", meta.software_id);
		s->is_private = meta.is_private;

		char rdir[PATH_MAX];
		if (forge_repo_dir_path(git_root, org, repo, rdir, sizeof(rdir)) == 0) {
			forge_git_default_ref(rdir, &meta, s->default_branch, sizeof(s->default_branch));
			forge_commit_t head;
			if (forge_git_log(rdir, s->default_branch, NULL, 1, 0, &head, 1) == 1) {
				snprintf(s->head_sha_short, sizeof(s->head_sha_short), "%s", head.short_sha);
				snprintf(s->head_date, sizeof(s->head_date), "%s", head.date);
				snprintf(s->head_subject, sizeof(s->head_subject), "%s", head.subject);
			}
		}
		(*count)++;
	}
	closedir(d);
}

int
forge_git_list_repos(const char *git_root, const char *username,
                     const char *org_filter,
                     forge_repo_summary_t *out, size_t max_out)
{
	if (!git_root || !git_root[0] || !out || max_out == 0)
		return 0;
	size_t count = 0;

	if (org_filter && org_filter[0]) {
		if (!forge_valid_ident(org_filter))
			return 0;
		scan_org_dir(git_root, org_filter, username, out, &count, max_out);
	} else {
		DIR *d = opendir(git_root);
		if (!d)
			return 0;
		struct dirent *ent;
		while ((ent = readdir(d)) != NULL && count < max_out) {
			if (!forge_valid_ident(ent->d_name))
				continue;
			char p[PATH_MAX];
			if ((size_t)snprintf(p, sizeof(p), "%s/%s", git_root, ent->d_name) >= sizeof(p))
				continue;
			struct stat st;
			if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode))
				continue;
			scan_org_dir(git_root, ent->d_name, username, out, &count, max_out);
		}
		closedir(d);
	}

	if (count > 1)
		qsort(out, count, sizeof(*out), repo_summary_cmp);
	return (int)count;
}

int
forge_git_ref_exists(const char *repo_dir, const char *ref)
{
	if (!repo_dir || !forge_valid_ref(ref))
		return 0;
	char spec[FORGE_MAX_REF + 16];
	snprintf(spec, sizeof(spec), "%s^{commit}", ref);
	const char *args[] = { "rev-parse", "--verify", "--quiet", spec };
	return run_git_capture(repo_dir, args, 4, NULL, NULL, 256, NULL) == 0 ? 1 : 0;
}

int
forge_git_default_ref(const char *repo_dir, const forge_repo_meta_t *meta,
                      char *out_ref, size_t out_sz)
{
	if (!repo_dir || !out_ref || out_sz == 0)
		return -1;
	out_ref[0] = '\0';

	if (meta && meta->default_branch[0] && forge_valid_ref(meta->default_branch)) {
		if (forge_git_ref_exists(repo_dir, meta->default_branch)) {
			snprintf(out_ref, out_sz, "%s", meta->default_branch);
			return 0;
		}
	}

	/* Try HEAD symbolic ref */
	const char *sym_args[] = { "symbolic-ref", "--short", "HEAD" };
	uint8_t *buf = NULL;
	size_t len = 0;
	if (run_git_capture(repo_dir, sym_args, 3, &buf, &len, 256, NULL) == 0 && buf) {
		while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
			buf[--len] = '\0';
		if (len > 0 && forge_valid_ref((const char *)buf) &&
		    forge_git_ref_exists(repo_dir, (const char *)buf))
		{
			snprintf(out_ref, out_sz, "%s", (const char *)buf);
			free(buf);
			return 0;
		}
		free(buf);
	}

	/* Fallback: first existing branch under refs/heads */
	const char *br_args[] = {
		"for-each-ref", "--count=1", "--format=%(refname:short)", "refs/heads"
	};
	buf = NULL;
	len = 0;
	if (run_git_capture(repo_dir, br_args, 4, &buf, &len, 256, NULL) == 0 && buf) {
		while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
			buf[--len] = '\0';
		if (len > 0 && forge_valid_ref((const char *)buf)) {
			snprintf(out_ref, out_sz, "%s", (const char *)buf);
			free(buf);
			return 0;
		}
		free(buf);
	}

	snprintf(out_ref, out_sz, "%s",
	         (meta && meta->default_branch[0]) ? meta->default_branch : "main");
	return 0;
}

/* ------------------------------------------------------------------ */
/* Tree Listing                                                        */
/* ------------------------------------------------------------------ */

static int
tree_entry_cmp(const void *a, const void *b)
{
	const forge_tree_entry_t *ea = (const forge_tree_entry_t *)a;
	const forge_tree_entry_t *eb = (const forge_tree_entry_t *)b;
	int da = (strcmp(ea->type, "tree") == 0) ? 0 : 1;
	int db = (strcmp(eb->type, "tree") == 0) ? 0 : 1;
	if (da != db)
		return da - db;
	return strcmp(ea->name, eb->name);
}

int
forge_git_tree(const char *repo_dir, const char *ref, const char *subpath,
               forge_tree_entry_t *out, size_t max_out)
{
	if (!repo_dir || !forge_valid_ref(ref) || !out || max_out == 0)
		return -1;

	char tree_spec[FORGE_MAX_REF + FORGE_MAX_PATH + 4];
	if (subpath && subpath[0]) {
		if (!forge_valid_rel_path(subpath))
			return -1;
		snprintf(tree_spec, sizeof(tree_spec), "%s:%s", ref, subpath);
	} else {
		snprintf(tree_spec, sizeof(tree_spec), "%s", ref);
	}

	/* Verify target is actually a tree (or commit resolving to tree) */
	if (subpath && subpath[0]) {
		const char *targs[] = { "cat-file", "-t", tree_spec };
		uint8_t *tbuf = NULL;
		size_t tlen = 0;
		if (run_git_capture(repo_dir, targs, 3, &tbuf, &tlen, 64, NULL) != 0 || !tbuf)
			return -1;
		int is_tree = (strncmp((const char *)tbuf, "tree", 4) == 0);
		free(tbuf);
		if (!is_tree)
			return -1;
	}

	const char *args[] = { "ls-tree", "-l", "-z", tree_spec };
	uint8_t *buf = NULL;
	size_t len = 0;
	if (run_git_capture(repo_dir, args, 4, &buf, &len, 512u * 1024u, NULL) != 0 || !buf)
		return -1;

	size_t count = 0;
	size_t pos = 0;
	while (pos < len && count < max_out) {
		char *rec = (char *)(buf + pos);
		size_t rlen = strlen(rec);
		pos += rlen + 1;
		if (rlen == 0)
			continue;

		/* Format: "<mode> <type> <sha> <padded-size>\t<name>" */
		char *tab = strchr(rec, '\t');
		if (!tab)
			continue;
		*tab = '\0';
		const char *name = tab + 1;
		if (!name[0])
			continue;

		char mode[16] = { 0 }, type[16] = { 0 }, sha[64] = { 0 }, szs[32] = { 0 };
		if (sscanf(rec, "%15s %15s %63s %31s", mode, type, sha, szs) != 4)
			continue;

		forge_tree_entry_t *e = &out[count];
		memset(e, 0, sizeof(*e));
		snprintf(e->mode, sizeof(e->mode), "%s", mode);
		snprintf(e->type, sizeof(e->type), "%s", type);
		snprintf(e->sha, sizeof(e->sha), "%s", sha);
		e->size = (strcmp(szs, "-") == 0) ? -1 : (int64_t)strtoll(szs, NULL, 10);
		snprintf(e->name, sizeof(e->name), "%s", name);
		if (subpath && subpath[0])
			snprintf(e->path, sizeof(e->path), "%s/%s", subpath, name);
		else
			snprintf(e->path, sizeof(e->path), "%s", name);
		count++;
	}

	free(buf);
	if (count > 1)
		qsort(out, count, sizeof(*out), tree_entry_cmp);
	return (int)count;
}

/* ------------------------------------------------------------------ */
/* Blob Fetch                                                          */
/* ------------------------------------------------------------------ */

int
forge_git_blob(const char *repo_dir, const char *ref, const char *path,
               uint8_t **out_data, size_t *out_len,
               size_t max_bytes, int *out_truncated)
{
	if (!repo_dir || !forge_valid_ref(ref) || !forge_valid_rel_path(path))
		return -1;
	if (!out_data || !out_len)
		return -1;

	char spec[FORGE_MAX_REF + FORGE_MAX_PATH + 4];
	snprintf(spec, sizeof(spec), "%s:%s", ref, path);

	/* Ensure object is a blob (not a directory tree) */
	const char *targs[] = { "cat-file", "-t", spec };
	uint8_t *tbuf = NULL;
	size_t tlen = 0;
	if (run_git_capture(repo_dir, targs, 3, &tbuf, &tlen, 64, NULL) != 0 || !tbuf)
		return -1;
	int is_blob = (strncmp((const char *)tbuf, "blob", 4) == 0);
	free(tbuf);
	if (!is_blob)
		return -1;

	const char *args[] = { "cat-file", "blob", spec };
	return run_git_capture(repo_dir, args, 3, out_data, out_len,
	                       max_bytes ? max_bytes : FORGE_BLOB_MAX_BYTES,
	                       out_truncated);
}

/* ------------------------------------------------------------------ */
/* Commit Log, Single Commit Show & Compare                            */
/* ------------------------------------------------------------------ */

static int
parse_commit_records(const uint8_t *buf, size_t len,
                     forge_commit_t *out, size_t max_out)
{
	size_t count = 0;
	size_t pos = 0;
	while (pos < len && count < max_out) {
		const char *rec = (const char *)(buf + pos);
		const char *end = memchr(rec, '\x1e', len - pos);
		size_t rlen = end ? (size_t)(end - rec) : (len - pos);
		pos += rlen + (end ? 1 : 0);

		while (rlen > 0 && (*rec == '\n' || *rec == '\r')) {
			rec++;
			rlen--;
		}
		if (rlen == 0)
			continue;

		/* Fields separated by 0x1f: sha, short_sha, parents, author, email, date, subject */
		const char *fields[7] = { 0 };
		size_t flens[7] = { 0 };
		int fi = 0;
		const char *p = rec;
		const char *limit = rec + rlen;
		while (fi < 7) {
			const char *sep = (fi < 6) ? memchr(p, '\x1f', (size_t)(limit - p)) : NULL;
			fields[fi] = p;
			flens[fi] = sep ? (size_t)(sep - p) : (size_t)(limit - p);
			fi++;
			if (!sep)
				break;
			p = sep + 1;
		}
		if (fi < 7 || flens[0] < 7)
			continue;

		forge_commit_t *c = &out[count];
		memset(c, 0, sizeof(*c));
		snprintf(c->sha, sizeof(c->sha), "%.*s", (int)flens[0], fields[0]);
		snprintf(c->short_sha, sizeof(c->short_sha), "%.*s", (int)flens[1], fields[1]);
		/* First parent only if merge commit has space-separated parents */
		size_t plen = flens[2];
		const char *sp = memchr(fields[2], ' ', plen);
		if (sp)
			plen = (size_t)(sp - fields[2]);
		snprintf(c->parent, sizeof(c->parent), "%.*s", (int)plen, fields[2]);
		snprintf(c->author, sizeof(c->author), "%.*s", (int)flens[3], fields[3]);
		snprintf(c->email, sizeof(c->email), "%.*s", (int)flens[4], fields[4]);
		snprintf(c->date, sizeof(c->date), "%.*s", (int)flens[5], fields[5]);
		/* Strip trailing newline from subject */
		size_t slen = flens[6];
		while (slen > 0 && (fields[6][slen - 1] == '\n' || fields[6][slen - 1] == '\r'))
			slen--;
		snprintf(c->subject, sizeof(c->subject), "%.*s", (int)slen, fields[6]);
		count++;
	}
	return (int)count;
}

int
forge_git_log(const char *repo_dir, const char *ref, const char *subpath,
              size_t limit, size_t skip,
              forge_commit_t *out, size_t max_out)
{
	if (!repo_dir || !forge_valid_ref(ref) || !out || max_out == 0)
		return -1;
	if (subpath && subpath[0] && !forge_valid_rel_path(subpath))
		return -1;
	if (limit == 0 || limit > max_out)
		limit = max_out;

	char n_arg[32], skip_arg[32];
	snprintf(n_arg, sizeof(n_arg), "-n%zu", limit);
	snprintf(skip_arg, sizeof(skip_arg), "--skip=%zu", skip);

	const char *args[10];
	size_t ai = 0;
	args[ai++] = "log";
	args[ai++] = "--format=%H%x1f%h%x1f%P%x1f%an%x1f%ae%x1f%cs%x1f%s%x1e";
	args[ai++] = n_arg;
	args[ai++] = skip_arg;
	args[ai++] = ref;
	if (subpath && subpath[0]) {
		args[ai++] = "--";
		args[ai++] = subpath;
	}

	uint8_t *buf = NULL;
	size_t len = 0;
	if (run_git_capture(repo_dir, args, ai, &buf, &len, 512u * 1024u, NULL) != 0 || !buf)
		return -1;

	int count = parse_commit_records(buf, len, out, max_out);
	free(buf);
	return count;
}

int
forge_git_commit_show(const char *repo_dir, const char *sha,
                      forge_commit_t *out_commit,
                      char **out_diff, size_t *out_diff_len,
                      size_t max_diff_bytes)
{
	if (!repo_dir || !forge_valid_sha(sha) || !out_commit)
		return -1;
	memset(out_commit, 0, sizeof(*out_commit));
	if (out_diff)
		*out_diff = NULL;
	if (out_diff_len)
		*out_diff_len = 0;

	/* 1. Fetch metadata + full commit body */
	const char *meta_args[] = {
		"show", "-s",
		"--format=%H%x1f%h%x1f%P%x1f%an%x1f%ae%x1f%cs%x1f%s%x1e%b",
		sha
	};
	uint8_t *mbuf = NULL;
	size_t mlen = 0;
	if (run_git_capture(repo_dir, meta_args, 4, &mbuf, &mlen, 128u * 1024u, NULL) != 0 || !mbuf)
		return -1;

	uint8_t *sep = memchr(mbuf, '\x1e', mlen);
	size_t head_len = sep ? (size_t)(sep - mbuf) : mlen;
	if (parse_commit_records(mbuf, head_len, out_commit, 1) != 1) {
		free(mbuf);
		return -1;
	}
	if (sep && (size_t)(sep - mbuf + 1) < mlen) {
		const char *b = (const char *)(sep + 1);
		size_t blen = mlen - (size_t)(sep - mbuf + 1);
		while (blen > 0 && (b[blen - 1] == '\n' || b[blen - 1] == '\r'))
			blen--;
		if (blen > 0) {
			out_commit->body = malloc(blen + 1);
			if (out_commit->body) {
				memcpy(out_commit->body, b, blen);
				out_commit->body[blen] = '\0';
			}
		}
	}
	free(mbuf);

	/* 2. Fetch unified diff */
	if (out_diff) {
		const char *diff_args[] = {
			"show", "--format=", "--patch", "--no-color", "--root", sha
		};
		uint8_t *dbuf = NULL;
		size_t dlen = 0;
		if (run_git_capture(repo_dir, diff_args, 6, &dbuf, &dlen,
		                    max_diff_bytes ? max_diff_bytes : FORGE_DIFF_MAX_BYTES,
		                    NULL) == 0 && dbuf)
		{
			*out_diff = (char *)dbuf;
			if (out_diff_len)
				*out_diff_len = dlen;
		}
	}
	return 0;
}

int
forge_git_compare(const char *repo_dir,
                  const char *base, const char *head, int three_dot,
                  forge_commit_t *out_commits, size_t max_commits,
                  size_t *out_commit_count,
                  char **out_diff, size_t *out_diff_len,
                  size_t max_diff_bytes)
{
	if (!repo_dir || !forge_valid_ref(base) || !forge_valid_ref(head))
		return -1;
	if (!forge_git_ref_exists(repo_dir, base) || !forge_git_ref_exists(repo_dir, head))
		return -1;
	if (out_commit_count)
		*out_commit_count = 0;
	if (out_diff)
		*out_diff = NULL;
	if (out_diff_len)
		*out_diff_len = 0;

	char range_log[FORGE_MAX_REF * 2 + 8];
	snprintf(range_log, sizeof(range_log), "%s..%s", base, head);

	if (out_commits && max_commits > 0) {
		char n_arg[32];
		snprintf(n_arg, sizeof(n_arg), "-n%zu", max_commits);
		const char *largs[] = {
			"log",
			"--format=%H%x1f%h%x1f%P%x1f%an%x1f%ae%x1f%cs%x1f%s%x1e",
			n_arg,
			range_log
		};
		uint8_t *lbuf = NULL;
		size_t llen = 0;
		if (run_git_capture(repo_dir, largs, 4, &lbuf, &llen, 512u * 1024u, NULL) == 0 && lbuf) {
			int n = parse_commit_records(lbuf, llen, out_commits, max_commits);
			if (out_commit_count && n > 0)
				*out_commit_count = (size_t)n;
			free(lbuf);
		}
	}

	if (out_diff) {
		char range_diff[FORGE_MAX_REF * 2 + 8];
		snprintf(range_diff, sizeof(range_diff), "%s%s%s",
		         base, three_dot ? "..." : "..", head);
		const char *dargs[] = { "diff", "--no-color", "--patch", range_diff };
		uint8_t *dbuf = NULL;
		size_t dlen = 0;
		if (run_git_capture(repo_dir, dargs, 4, &dbuf, &dlen,
		                    max_diff_bytes ? max_diff_bytes : FORGE_DIFF_MAX_BYTES,
		                    NULL) != 0)
			return -1;
		*out_diff = (char *)dbuf;
		if (out_diff_len)
			*out_diff_len = dlen;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Branches & Tags                                                     */
/* ------------------------------------------------------------------ */

int
forge_git_refs(const char *repo_dir, forge_ref_t *out, size_t max_out)
{
	if (!repo_dir || !out || max_out == 0)
		return -1;

	const char *args[] = {
		"for-each-ref",
		"--sort=-creatordate",
		"--format=%(refname)%1f%(refname:short)%1f%(objectname)%1f%(objectname:short)%1f%(creatordate:short)%1f%(contents:subject)%1e",
		"refs/heads",
		"refs/tags"
	};

	uint8_t *buf = NULL;
	size_t len = 0;
	if (run_git_capture(repo_dir, args, 5, &buf, &len, 256u * 1024u, NULL) != 0 || !buf)
		return -1;

	size_t count = 0;
	size_t pos = 0;
	while (pos < len && count < max_out) {
		const char *rec = (const char *)(buf + pos);
		const char *end = memchr(rec, '\x1e', len - pos);
		size_t rlen = end ? (size_t)(end - rec) : (len - pos);
		pos += rlen + (end ? 1 : 0);

		while (rlen > 0 && (*rec == '\n' || *rec == '\r')) {
			rec++;
			rlen--;
		}
		if (rlen == 0)
			continue;

		const char *fields[6] = { 0 };
		size_t flens[6] = { 0 };
		int fi = 0;
		const char *p = rec;
		const char *limit = rec + rlen;
		while (fi < 6) {
			const char *sep = (fi < 5) ? memchr(p, '\x1f', (size_t)(limit - p)) : NULL;
			fields[fi] = p;
			flens[fi] = sep ? (size_t)(sep - p) : (size_t)(limit - p);
			fi++;
			if (!sep)
				break;
			p = sep + 1;
		}
		if (fi < 6 || flens[1] == 0)
			continue;

		forge_ref_t *r = &out[count];
		memset(r, 0, sizeof(*r));
		r->is_tag = (flens[0] >= 10 && memcmp(fields[0], "refs/tags/", 10) == 0) ? 1 : 0;
		snprintf(r->name, sizeof(r->name), "%.*s", (int)flens[1], fields[1]);
		snprintf(r->sha, sizeof(r->sha), "%.*s", (int)flens[2], fields[2]);
		snprintf(r->short_sha, sizeof(r->short_sha), "%.*s", (int)flens[3], fields[3]);
		snprintf(r->date, sizeof(r->date), "%.*s", (int)flens[4], fields[4]);
		size_t slen = flens[5];
		while (slen > 0 && (fields[5][slen - 1] == '\n' || fields[5][slen - 1] == '\r'))
			slen--;
		snprintf(r->subject, sizeof(r->subject), "%.*s", (int)slen, fields[5]);
		count++;
	}

	free(buf);
	return (int)count;
}

/* ------------------------------------------------------------------ */
/* Deterministic .tar.gz Archive                                       */
/* ------------------------------------------------------------------ */

int
forge_git_archive_targz(const char *repo_dir, const char *ref,
                        const char *prefix,
                        uint8_t **out_data, size_t *out_len,
                        size_t max_bytes)
{
	if (!repo_dir || !forge_valid_ref(ref) || !out_data || !out_len)
		return -1;
	*out_data = NULL;
	*out_len = 0;

	if (!forge_git_ref_exists(repo_dir, ref))
		return -1;

	if (!max_bytes)
		max_bytes = FORGE_ARCHIVE_MAX_BYTES;

	char pfx_arg[256];
	if (prefix && prefix[0]) {
		if (!forge_valid_ref(prefix))
			return -1;
		snprintf(pfx_arg, sizeof(pfx_arg), "--prefix=%s/", prefix);
	} else {
		snprintf(pfx_arg, sizeof(pfx_arg), "--prefix=archive/");
	}

	/* Pipe: git archive --format=tar -> gzip -n (zero gzip timestamp => deterministic!) */
	int p_mid[2], p_out[2];
	if (pipe(p_mid) != 0)
		return -1;
	if (pipe(p_out) != 0) {
		close(p_mid[0]); close(p_mid[1]);
		return -1;
	}

	pid_t pid_git = fork();
	if (pid_git < 0) {
		close(p_mid[0]); close(p_mid[1]);
		close(p_out[0]); close(p_out[1]);
		return -1;
	}
	if (pid_git == 0) {
		close(p_mid[0]);
		close(p_out[0]); close(p_out[1]);
		dup2(p_mid[1], STDOUT_FILENO);
		close(p_mid[1]);
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2)
				close(devnull);
		}
		const char *argv[] = {
			"git", "-c", "core.fsmonitor=false", "-c", "safe.directory=*",
			"--git-dir", repo_dir,
			"archive", "--format=tar", pfx_arg, ref, NULL
		};
		execvp("git", (char *const *)argv);
		_exit(127);
	}

	pid_t pid_gz = fork();
	if (pid_gz < 0) {
		close(p_mid[0]); close(p_mid[1]);
		close(p_out[0]); close(p_out[1]);
		waitpid(pid_git, NULL, 0);
		return -1;
	}
	if (pid_gz == 0) {
		close(p_mid[1]);
		close(p_out[0]);
		dup2(p_mid[0], STDIN_FILENO);
		dup2(p_out[1], STDOUT_FILENO);
		close(p_mid[0]);
		close(p_out[1]);
		int devnull = open("/dev/null", O_WRONLY);
		if (devnull >= 0) {
			dup2(devnull, STDERR_FILENO);
			if (devnull > 2)
				close(devnull);
		}
		const char *argv[] = { "gzip", "-n", "-c", NULL };
		execvp("gzip", (char *const *)argv);
		_exit(127);
	}

	close(p_mid[0]);
	close(p_mid[1]);
	close(p_out[1]);

	size_t cap = 16384;
	uint8_t *buf = malloc(cap);
	if (!buf) {
		close(p_out[0]);
		waitpid(pid_git, NULL, 0);
		waitpid(pid_gz, NULL, 0);
		return -1;
	}

	size_t len = 0;
	int overflow = 0;
	uint8_t tmp[16384];
	for (;;) {
		ssize_t n = read(p_out[0], tmp, sizeof(tmp));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0)
			break;
		if (len + (size_t)n > max_bytes) {
			overflow = 1;
			break;
		}
		if (len + (size_t)n > cap) {
			size_t ncap = cap * 2;
			while (ncap < len + (size_t)n)
				ncap *= 2;
			if (ncap > max_bytes)
				ncap = max_bytes;
			uint8_t *nb = realloc(buf, ncap);
			if (!nb) {
				overflow = 1;
				break;
			}
			buf = nb;
			cap = ncap;
		}
		memcpy(buf + len, tmp, (size_t)n);
		len += (size_t)n;
	}
	close(p_out[0]);

	int st_git = 0, st_gz = 0;
	while (waitpid(pid_git, &st_git, 0) < 0 && errno == EINTR) {}
	while (waitpid(pid_gz, &st_gz, 0) < 0 && errno == EINTR) {}

	if (overflow || len == 0 ||
	    !WIFEXITED(st_git) || WEXITSTATUS(st_git) != 0 ||
	    !WIFEXITED(st_gz) || WEXITSTATUS(st_gz) != 0)
	{
		free(buf);
		return -1;
	}

	*out_data = buf;
	*out_len = len;
	return 0;
}
