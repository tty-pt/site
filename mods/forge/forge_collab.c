#define _POSIX_C_SOURCE 200809L

#include "forge_collab.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* ------------------------------------------------------------------ */
/* Safe Filesystem & Atomic Write Helpers                              */
/* ------------------------------------------------------------------ */

static int
mkdir_p(const char *path, mode_t mode)
{
	char tmp[PATH_MAX];
	size_t len = strlen(path);
	if (len == 0 || len >= sizeof(tmp))
		return -1;
	memcpy(tmp, path, len + 1);
	for (size_t i = 1; i < len; i++) {
		if (tmp[i] == '/') {
			tmp[i] = '\0';
			if (mkdir(tmp, mode) != 0 && errno != EEXIST)
				return -1;
			tmp[i] = '/';
		}
	}
	if (mkdir(tmp, mode) != 0 && errno != EEXIST)
		return -1;
	return 0;
}

static int
write_file_atomic(const char *path, const void *data, size_t len, mode_t mode)
{
	char tmp[PATH_MAX];
	int n = snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
	if (n <= 0 || (size_t)n >= sizeof(tmp))
		return -1;

	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (fd < 0)
		return -1;
	const uint8_t *p = (const uint8_t *)data;
	size_t done = 0;
	while (done < len) {
		ssize_t w = write(fd, p + done, len - done);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			unlink(tmp);
			return -1;
		}
		done += (size_t)w;
	}
	if (fchmod(fd, mode) != 0 || fsync(fd) != 0) {
		close(fd);
		unlink(tmp);
		return -1;
	}
	close(fd);
	if (rename(tmp, path) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

static char *
slurp_bounded(const char *path, size_t max_bytes, size_t *out_len)
{
	if (out_len)
		*out_len = 0;
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return NULL;
	if (fseek(fp, 0, SEEK_END) != 0) {
		fclose(fp);
		return NULL;
	}
	long sz = ftell(fp);
	if (sz < 0) {
		fclose(fp);
		return NULL;
	}
	rewind(fp);
	size_t want = (size_t)sz;
	if (want > max_bytes)
		want = max_bytes;
	char *buf = malloc(want + 1);
	if (!buf) {
		fclose(fp);
		return NULL;
	}
	size_t rd = fread(buf, 1, want, fp);
	fclose(fp);
	buf[rd] = '\0';
	if (out_len)
		*out_len = rd;
	return buf;
}

static void
sanitize_line(const char *in, char *out, size_t out_sz)
{
	size_t o = 0;
	if (!in) {
		out[0] = '\0';
		return;
	}
	while (*in == ' ' || *in == '\t')
		in++;
	for (; *in && o + 1 < out_sz; in++) {
		unsigned char c = (unsigned char)*in;
		if (c == '\r' || c == '\n' || c < 0x20u)
			continue;
		out[o++] = (char)c;
	}
	while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '\t'))
		o--;
	out[o] = '\0';
}

static int
contains_ci(const char *haystack, const char *needle)
{
	if (!needle || !needle[0])
		return 1;
	if (!haystack || !haystack[0])
		return 0;
	size_t nlen = strlen(needle);
	for (const char *p = haystack; *p; p++) {
		if (strncasecmp(p, needle, nlen) == 0)
			return 1;
	}
	return 0;
}

static int
csv_has_ci(const char *csv, const char *token)
{
	if (!token || !token[0])
		return 1;
	if (!csv || !csv[0])
		return 0;
	size_t tlen = strlen(token);
	const char *p = csv;
	while (*p) {
		while (*p == ' ' || *p == '\t' || *p == ',')
			p++;
		const char *s = p;
		while (*p && *p != ',')
			p++;
		const char *e = p;
		while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
			e--;
		if ((size_t)(e - s) == tlen && strncasecmp(s, token, tlen) == 0)
			return 1;
	}
	return 0;
}

static int
repo_state_dir(const char *state_root, const char *org, const char *repo,
               char *out, size_t out_sz)
{
	if (!state_root || !state_root[0] || !forge_valid_ident(org) || !forge_valid_ident(repo))
		return -1;
	int n = snprintf(out, out_sz, "%s/%s/%s", state_root, org, repo);
	if (n <= 0 || (size_t)n >= out_sz)
		return -1;
	return 0;
}

static int
alloc_next_id(const char *dir, uint32_t *out_id)
{
	if (mkdir_p(dir, 0755) != 0)
		return -1;
	char cpath[PATH_MAX];
	if ((size_t)snprintf(cpath, sizeof(cpath), "%s/next_id", dir) >= sizeof(cpath))
		return -1;

	uint32_t cur = 0;
	FILE *fp = fopen(cpath, "r");
	if (fp) {
		unsigned long v = 0;
		if (fscanf(fp, "%lu", &v) == 1 && v < 100000000UL)
			cur = (uint32_t)v;
		fclose(fp);
	}
	cur++;
	char buf[32];
	int n = snprintf(buf, sizeof(buf), "%u\n", cur);
	if (write_file_atomic(cpath, buf, (size_t)n, 0640) != 0)
		return -1;
	*out_id = cur;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Direct-Exec Git Helper (with optional stdin & exit-code return)     */
/* ------------------------------------------------------------------ */

static int
run_git_io(const char *repo_dir, const char *const *args, size_t argc,
           const char *stdin_data, size_t stdin_len,
           const char *author_name,
           char **out_stdout, size_t *out_len, size_t max_bytes)
{
	if (out_stdout)
		*out_stdout = NULL;
	if (out_len)
		*out_len = 0;
	if (argc > 24)
		return -1;

	int in_p[2] = { -1, -1 };
	int out_p[2] = { -1, -1 };
	if (pipe(out_p) != 0)
		return -1;
	if (stdin_data && pipe(in_p) != 0) {
		close(out_p[0]); close(out_p[1]);
		return -1;
	}

	pid_t pid = fork();
	if (pid < 0) {
		close(out_p[0]); close(out_p[1]);
		if (in_p[0] >= 0) { close(in_p[0]); close(in_p[1]); }
		return -1;
	}

	if (pid == 0) {
		close(out_p[0]);
		dup2(out_p[1], STDOUT_FILENO);
		dup2(out_p[1], STDERR_FILENO);
		close(out_p[1]);

		if (in_p[0] >= 0) {
			close(in_p[1]);
			dup2(in_p[0], STDIN_FILENO);
			close(in_p[0]);
		} else {
			int devnull = open("/dev/null", O_RDONLY);
			if (devnull >= 0) {
				dup2(devnull, STDIN_FILENO);
				if (devnull > 2)
					close(devnull);
			}
		}

		if (author_name && author_name[0]) {
			char email[128];
			snprintf(email, sizeof(email), "%s@tty.pt", author_name);
			setenv("GIT_AUTHOR_NAME", author_name, 1);
			setenv("GIT_AUTHOR_EMAIL", email, 1);
			setenv("GIT_COMMITTER_NAME", author_name, 1);
			setenv("GIT_COMMITTER_EMAIL", email, 1);
		}

		const char *argv[36];
		size_t ai = 0;
		argv[ai++] = "git";
		argv[ai++] = "-c";
		argv[ai++] = "core.fsmonitor=false";
		argv[ai++] = "-c";
		argv[ai++] = "safe.directory=*";
		if (repo_dir && repo_dir[0]) {
			argv[ai++] = "--git-dir";
			argv[ai++] = repo_dir;
		}
		for (size_t i = 0; i < argc; i++)
			argv[ai++] = args[i];
		argv[ai] = NULL;

		execvp("git", (char *const *)argv);
		_exit(127);
	}

	close(out_p[1]);
	if (in_p[0] >= 0) {
		close(in_p[0]);
		size_t done = 0;
		while (done < stdin_len) {
			ssize_t w = write(in_p[1], stdin_data + done, stdin_len - done);
			if (w < 0) {
				if (errno == EINTR)
					continue;
				break;
			}
			done += (size_t)w;
		}
		close(in_p[1]);
	}

	size_t cap = 4096;
	if (max_bytes < cap)
		cap = max_bytes + 1;
	char *buf = malloc(cap);
	size_t len = 0;
	if (buf) {
		char tmp[4096];
		for (;;) {
			ssize_t n = read(out_p[0], tmp, sizeof(tmp));
			if (n < 0) {
				if (errno == EINTR)
					continue;
				break;
			}
			if (n == 0)
				break;
			if (len < max_bytes) {
				size_t take = (size_t)n;
				if (len + take > max_bytes)
					take = max_bytes - len;
				if (len + take + 1 > cap) {
					size_t ncap = cap * 2;
					while (ncap < len + take + 1)
						ncap *= 2;
					if (ncap > max_bytes + 1)
						ncap = max_bytes + 1;
					char *nb = realloc(buf, ncap);
					if (nb) {
						buf = nb;
						cap = ncap;
					} else {
						take = 0;
					}
				}
				if (take > 0) {
					memcpy(buf + len, tmp, take);
					len += take;
				}
			}
		}
		buf[len] = '\0';
	}
	close(out_p[0]);

	int status = 0;
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

	if (out_stdout)
		*out_stdout = buf;
	else
		free(buf);
	if (out_len)
		*out_len = len;

	if (!WIFEXITED(status))
		return -1;
	return WEXITSTATUS(status);
}

/* ------------------------------------------------------------------ */
/* Shared Comment Store (used by both Issues & Pull Requests)          */
/* ------------------------------------------------------------------ */

void
forge_comments_free(forge_comment_t *arr, size_t n)
{
	if (!arr)
		return;
	for (size_t i = 0; i < n; i++) {
		free(arr[i].body);
		arr[i].body = NULL;
	}
}

static int
comment_cmp(const void *a, const void *b)
{
	const forge_comment_t *ca = (const forge_comment_t *)a;
	const forge_comment_t *cb = (const forge_comment_t *)b;
	return (ca->id < cb->id) ? -1 : (ca->id > cb->id ? 1 : 0);
}

static int
item_comment_add(const char *item_dir, const char *author,
                 const char *file_path, int32_t line_num,
                 uint8_t verdict, const char *body, uint32_t *out_cid)
{
	if (!author || !forge_valid_ident(author))
		return -1;
	if (!body)
		body = "";
	size_t blen = strlen(body);
	if (blen > FORGE_MAX_BODY_BYTES)
		return -1;
	if (file_path && file_path[0] && !forge_valid_rel_path(file_path))
		return -1;
	if (verdict > FORGE_VERDICT_CHANGES)
		verdict = FORGE_VERDICT_COMMENT;

	char cdir[PATH_MAX];
	if ((size_t)snprintf(cdir, sizeof(cdir), "%s/comments", item_dir) >= sizeof(cdir))
		return -1;

	uint32_t cid = 0;
	if (alloc_next_id(cdir, &cid) != 0)
		return -1;

	char fpath[256] = { 0 };
	if (file_path && file_path[0])
		sanitize_line(file_path, fpath, sizeof(fpath));

	int64_t now = (int64_t)time(NULL);
	char mpath[PATH_MAX], bpath[PATH_MAX], mbuf[512];
	snprintf(mpath, sizeof(mpath), "%s/%u.meta", cdir, cid);
	snprintf(bpath, sizeof(bpath), "%s/%u.md", cdir, cid);

	int mn = snprintf(mbuf, sizeof(mbuf),
	                  "id=%u\nauthor=%s\nfile_path=%s\nline_num=%d\n"
	                  "verdict=%u\ncreated_at=%lld\n",
	                  cid, author, fpath, (int)line_num,
	                  (unsigned)verdict, (long long)now);
	if (mn <= 0 || (size_t)mn >= sizeof(mbuf))
		return -1;

	if (write_file_atomic(bpath, body, blen, 0640) != 0)
		return -1;
	if (write_file_atomic(mpath, mbuf, (size_t)mn, 0640) != 0)
		return -1;
	if (out_cid)
		*out_cid = cid;
	return 0;
}

static int
item_comments_list(const char *item_dir, forge_comment_t *out, size_t max_out)
{
	char cdir[PATH_MAX];
	if ((size_t)snprintf(cdir, sizeof(cdir), "%s/comments", item_dir) >= sizeof(cdir))
		return 0;
	DIR *d = opendir(cdir);
	if (!d)
		return 0;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max_out) {
		const char *name = ent->d_name;
		size_t nlen = strlen(name);
		if (nlen <= 5 || strcmp(name + nlen - 5, ".meta") != 0)
			continue;
		unsigned long cid = strtoul(name, NULL, 10);
		if (cid == 0)
			continue;

		char mpath[PATH_MAX], bpath[PATH_MAX];
		snprintf(mpath, sizeof(mpath), "%s/%s", cdir, name);
		snprintf(bpath, sizeof(bpath), "%s/%lu.md", cdir, cid);

		FILE *fp = fopen(mpath, "r");
		if (!fp)
			continue;
		forge_comment_t *c = &out[count];
		memset(c, 0, sizeof(*c));
		c->id = (uint32_t)cid;

		char line[512];
		while (fgets(line, sizeof(line), fp)) {
			char *eq = strchr(line, '=');
			if (!eq)
				continue;
			*eq++ = '\0';
			char val[300];
			sanitize_line(eq, val, sizeof(val));
			if (strcmp(line, "author") == 0)
				snprintf(c->author, sizeof(c->author), "%s", val);
			else if (strcmp(line, "file_path") == 0)
				snprintf(c->file_path, sizeof(c->file_path), "%s", val);
			else if (strcmp(line, "line_num") == 0)
				c->line_num = (int32_t)strtol(val, NULL, 10);
			else if (strcmp(line, "verdict") == 0)
				c->verdict = (uint8_t)strtoul(val, NULL, 10);
			else if (strcmp(line, "created_at") == 0)
				c->created_at = (int64_t)strtoll(val, NULL, 10);
		}
		fclose(fp);
		c->body = slurp_bounded(bpath, FORGE_MAX_BODY_BYTES, NULL);
		count++;
	}
	closedir(d);
	if (count > 1)
		qsort(out, count, sizeof(*out), comment_cmp);
	return (int)count;
}

/* ------------------------------------------------------------------ */
/* Issues                                                              */
/* ------------------------------------------------------------------ */

static int
write_issue_meta(const char *idir, const forge_issue_t *is)
{
	char mpath[PATH_MAX], buf[1024];
	snprintf(mpath, sizeof(mpath), "%s/meta", idir);
	int n = snprintf(buf, sizeof(buf),
	                 "id=%u\nstate=%s\ntitle=%s\nauthor=%s\n"
	                 "assignee=%s\nlabels=%s\ncreated_at=%lld\nupdated_at=%lld\n",
	                 is->id,
	                 is->state == FORGE_STATE_CLOSED ? "closed" : "open",
	                 is->title, is->author, is->assignee, is->labels,
	                 (long long)is->created_at, (long long)is->updated_at);
	if (n <= 0 || (size_t)n >= sizeof(buf))
		return -1;
	return write_file_atomic(mpath, buf, (size_t)n, 0640);
}

static int
read_issue_meta(const char *idir, forge_issue_t *out)
{
	char mpath[PATH_MAX];
	snprintf(mpath, sizeof(mpath), "%s/meta", idir);
	FILE *fp = fopen(mpath, "r");
	if (!fp)
		return -1;
	memset(out, 0, sizeof(*out));
	char line[512];
	while (fgets(line, sizeof(line), fp)) {
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq++ = '\0';
		char val[300];
		sanitize_line(eq, val, sizeof(val));
		if (strcmp(line, "id") == 0)
			out->id = (uint32_t)strtoul(val, NULL, 10);
		else if (strcmp(line, "state") == 0)
			out->state = (strcmp(val, "closed") == 0) ? FORGE_STATE_CLOSED : FORGE_STATE_OPEN;
		else if (strcmp(line, "title") == 0)
			snprintf(out->title, sizeof(out->title), "%s", val);
		else if (strcmp(line, "author") == 0)
			snprintf(out->author, sizeof(out->author), "%s", val);
		else if (strcmp(line, "assignee") == 0)
			snprintf(out->assignee, sizeof(out->assignee), "%s", val);
		else if (strcmp(line, "labels") == 0)
			snprintf(out->labels, sizeof(out->labels), "%s", val);
		else if (strcmp(line, "created_at") == 0)
			out->created_at = (int64_t)strtoll(val, NULL, 10);
		else if (strcmp(line, "updated_at") == 0)
			out->updated_at = (int64_t)strtoll(val, NULL, 10);
	}
	fclose(fp);
	return out->id > 0 ? 0 : -1;
}

int
forge_issue_create(const char *state_root, const char *org, const char *repo,
                   const char *author, const char *title, const char *body,
                   const char *labels, const char *assignee,
                   uint32_t *out_id)
{
	char sdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	if (!author || !forge_valid_ident(author))
		return -1;

	forge_issue_t is;
	memset(&is, 0, sizeof(is));
	sanitize_line(title, is.title, sizeof(is.title));
	if (!is.title[0])
		return -1;
	snprintf(is.author, sizeof(is.author), "%s", author);
	if (labels)
		sanitize_line(labels, is.labels, sizeof(is.labels));
	if (assignee && assignee[0] && forge_valid_ident(assignee))
		snprintf(is.assignee, sizeof(is.assignee), "%s", assignee);

	if (!body)
		body = "";
	size_t blen = strlen(body);
	if (blen > FORGE_MAX_BODY_BYTES)
		return -1;

	uint32_t id = 0;
	if (alloc_next_id(sdir, &id) != 0)
		return -1;

	char idir[PATH_MAX], bpath[PATH_MAX];
	snprintf(idir, sizeof(idir), "%s/issues/%u", sdir, id);
	if (mkdir_p(idir, 0755) != 0)
		return -1;

	is.id = id;
	is.state = FORGE_STATE_OPEN;
	is.created_at = (int64_t)time(NULL);
	is.updated_at = is.created_at;

	snprintf(bpath, sizeof(bpath), "%s/body.md", idir);
	if (write_file_atomic(bpath, body, blen, 0640) != 0)
		return -1;
	if (write_issue_meta(idir, &is) != 0)
		return -1;

	if (out_id)
		*out_id = id;
	return 0;
}

int
forge_issue_get(const char *state_root, const char *org, const char *repo,
                uint32_t id, forge_issue_t *out)
{
	if (!id || !out)
		return -1;
	char sdir[PATH_MAX], idir[PATH_MAX], bpath[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(idir, sizeof(idir), "%s/issues/%u", sdir, id);
	if (read_issue_meta(idir, out) != 0)
		return -1;
	snprintf(bpath, sizeof(bpath), "%s/body.md", idir);
	out->body = slurp_bounded(bpath, FORGE_MAX_BODY_BYTES, NULL);
	return 0;
}

static int
issue_desc_cmp(const void *a, const void *b)
{
	const forge_issue_t *ia = (const forge_issue_t *)a;
	const forge_issue_t *ib = (const forge_issue_t *)b;
	return (ia->id > ib->id) ? -1 : (ia->id < ib->id ? 1 : 0);
}

int
forge_issue_list(const char *state_root, const char *org, const char *repo,
                 int state_filter, const char *label_filter,
                 const char *query,
                 forge_issue_t *out, size_t max_out)
{
	char sdir[PATH_MAX], idirs[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return 0;
	snprintf(idirs, sizeof(idirs), "%s/issues", sdir);
	DIR *d = opendir(idirs);
	if (!d)
		return 0;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max_out) {
		if (!isdigit((unsigned char)ent->d_name[0]))
			continue;
		char idir[PATH_MAX];
		snprintf(idir, sizeof(idir), "%s/%s", idirs, ent->d_name);
		forge_issue_t is;
		if (read_issue_meta(idir, &is) != 0)
			continue;
		if (state_filter >= 0 && (int)is.state != state_filter)
			continue;
		if (label_filter && label_filter[0] && !csv_has_ci(is.labels, label_filter))
			continue;
		if (query && query[0]) {
			int matched = contains_ci(is.title, query) ||
			              contains_ci(is.labels, query) ||
			              contains_ci(is.author, query);
			if (!matched) {
				char bpath[PATH_MAX];
				snprintf(bpath, sizeof(bpath), "%s/body.md", idir);
				char *b = slurp_bounded(bpath, 65536, NULL);
				if (b) {
					matched = contains_ci(b, query);
					free(b);
				}
			}
			if (!matched)
				continue;
		}
		out[count++] = is;
	}
	closedir(d);
	if (count > 1)
		qsort(out, count, sizeof(*out), issue_desc_cmp);
	return (int)count;
}

int
forge_issue_set_state(const char *state_root, const char *org, const char *repo,
                      uint32_t id, uint8_t new_state)
{
	char sdir[PATH_MAX], idir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(idir, sizeof(idir), "%s/issues/%u", sdir, id);
	forge_issue_t is;
	if (read_issue_meta(idir, &is) != 0)
		return -1;
	is.state = (new_state == FORGE_STATE_CLOSED) ? FORGE_STATE_CLOSED : FORGE_STATE_OPEN;
	is.updated_at = (int64_t)time(NULL);
	return write_issue_meta(idir, &is);
}

int
forge_issue_comment_add(const char *state_root, const char *org, const char *repo,
                        uint32_t issue_id, const char *author, const char *body,
                        uint32_t *out_cid)
{
	char sdir[PATH_MAX], idir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(idir, sizeof(idir), "%s/issues/%u", sdir, issue_id);
	forge_issue_t is;
	if (read_issue_meta(idir, &is) != 0)
		return -1;
	return item_comment_add(idir, author, NULL, 0, FORGE_VERDICT_COMMENT, body, out_cid);
}

int
forge_issue_comments_list(const char *state_root, const char *org, const char *repo,
                          uint32_t issue_id, forge_comment_t *out, size_t max_out)
{
	char sdir[PATH_MAX], idir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return 0;
	snprintf(idir, sizeof(idir), "%s/issues/%u", sdir, issue_id);
	return item_comments_list(idir, out, max_out);
}

/* ------------------------------------------------------------------ */
/* Bounded Bare Forks (--shared)                                       */
/* ------------------------------------------------------------------ */

static size_t
count_user_repos(const char *git_root, const char *user)
{
	char udir[PATH_MAX];
	if ((size_t)snprintf(udir, sizeof(udir), "%s/%s", git_root, user) >= sizeof(udir))
		return 0;
	DIR *d = opendir(udir);
	if (!d)
		return 0;
	size_t cnt = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		size_t l = strlen(ent->d_name);
		if (l > 4 && strcmp(ent->d_name + l - 4, ".git") == 0)
			cnt++;
	}
	closedir(d);
	return cnt;
}

int
forge_repo_fork(const char *git_root, const char *src_org, const char *src_repo,
                const char *user, size_t max_user_forks, const char *hook_src)
{
	if (!git_root || !user || !forge_valid_ident(user))
		return -1;
	if (!forge_valid_ident(src_org) || !forge_valid_ident(src_repo))
		return -1;
	if (strcmp(src_org, user) == 0)
		return -2; /* cannot fork onto self */

	forge_repo_meta_t src_meta;
	if (forge_repo_check_access(git_root, src_org, src_repo, user, 0, &src_meta) != FORGE_ACL_OK)
		return -4;

	char src_dir[PATH_MAX], dst_dir[PATH_MAX], dst_org_dir[PATH_MAX];
	if (forge_repo_dir_path(git_root, src_org, src_repo, src_dir, sizeof(src_dir)) != 0 ||
	    forge_repo_dir_path(git_root, user, src_repo, dst_dir, sizeof(dst_dir)) != 0)
		return -1;

	struct stat st;
	if (stat(dst_dir, &st) == 0)
		return -2; /* already forked */

	size_t cap = max_user_forks ? max_user_forks : FORGE_MAX_USER_FORKS;
	if (count_user_repos(git_root, user) >= cap)
		return -3; /* quota exceeded */

	snprintf(dst_org_dir, sizeof(dst_org_dir), "%s/%s", git_root, user);
	if (mkdir_p(dst_org_dir, 0755) != 0)
		return -1;

	/* Zero-bloat bare shared clone (uses objects/info/alternates) */
	const char *clone_args[] = { "clone", "--bare", "--shared", src_dir, dst_dir };
	if (run_git_io(NULL, clone_args, 5, NULL, 0, NULL, NULL, NULL, 4096) != 0)
		return -1;

	/* Harden fork repo limits (prevent disk exhaustion on tty.pt) */
	const char *cfg1[] = { "config", "http.receivepack", "true" };
	const char *cfg2[] = { "config", "receive.maxInputSize", "67108864" };
	const char *cfg3[] = { "config", "transfer.fsckObjects", "true" };
	const char *cfg4[] = { "config", "core.sharedRepository", "group" };
	(void)run_git_io(dst_dir, cfg1, 3, NULL, 0, NULL, NULL, NULL, 1024);
	(void)run_git_io(dst_dir, cfg2, 3, NULL, 0, NULL, NULL, NULL, 1024);
	(void)run_git_io(dst_dir, cfg3, 3, NULL, 0, NULL, NULL, NULL, 1024);
	(void)run_git_io(dst_dir, cfg4, 3, NULL, 0, NULL, NULL, NULL, 1024);

	char mpath[PATH_MAX], mbuf[512];
	snprintf(mpath, sizeof(mpath), "%s/ttypt-meta", dst_dir);
	int mn = snprintf(mbuf, sizeof(mbuf),
	                  "owner=%s\nprivate=%u\ndefault_branch=%s\nfork_of=%s/%s\n",
	                  user, (unsigned)src_meta.is_private,
	                  src_meta.default_branch[0] ? src_meta.default_branch : "main",
	                  src_org, src_repo);
	if (mn <= 0 || (size_t)mn >= sizeof(mbuf))
		return -1;
	const char *grp_env = getenv("TTYPT_AUTH_GROUP_READ");
	int shared_grp = (grp_env && strcmp(grp_env, "1") == 0);
	mode_t meta_mode = src_meta.is_private ? (shared_grp ? 0640 : 0600) : 0644;
	mode_t dir_mode = src_meta.is_private ? (shared_grp ? 02770 : 0700)
	                                      : (shared_grp ? 02775 : 0755);
	if (write_file_atomic(mpath, mbuf, (size_t)mn, meta_mode) != 0)
		return -1;

	chmod(dst_dir, dir_mode);

	if (hook_src && hook_src[0]) {
		size_t hlen = 0;
		char *hdata = slurp_bounded(hook_src, 65536, &hlen);
		if (hdata) {
			char hdir[PATH_MAX], hdst[PATH_MAX];
			snprintf(hdir, sizeof(hdir), "%s/hooks", dst_dir);
			(void)mkdir_p(hdir, 0755);
			snprintf(hdst, sizeof(hdst), "%s/post-receive", hdir);
			(void)write_file_atomic(hdst, hdata, hlen, 0755);
			free(hdata);
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Pull Requests (Ref PRs + format-patch PRs + Bare Merge/Squash)      */
/* ------------------------------------------------------------------ */

static int
write_pr_meta(const char *pdir, const forge_pr_t *pr)
{
	char mpath[PATH_MAX], buf[1536];
	snprintf(mpath, sizeof(mpath), "%s/meta", pdir);
	const char *st_s = (pr->state == FORGE_STATE_MERGED) ? "merged"
	                 : (pr->state == FORGE_STATE_CLOSED) ? "closed" : "open";
	int n = snprintf(buf, sizeof(buf),
	                 "id=%u\nstate=%s\nis_patch=%u\ntitle=%s\nauthor=%s\n"
	                 "base_ref=%s\nhead_org=%s\nhead_repo=%s\nhead_ref=%s\n"
	                 "head_sha=%s\nmerge_sha=%s\ncreated_at=%lld\nupdated_at=%lld\n",
	                 pr->id, st_s, (unsigned)pr->is_patch,
	                 pr->title, pr->author,
	                 pr->base_ref, pr->head_org, pr->head_repo, pr->head_ref,
	                 pr->head_sha, pr->merge_sha,
	                 (long long)pr->created_at, (long long)pr->updated_at);
	if (n <= 0 || (size_t)n >= sizeof(buf))
		return -1;
	return write_file_atomic(mpath, buf, (size_t)n, 0640);
}

static int
read_pr_meta(const char *pdir, forge_pr_t *out)
{
	char mpath[PATH_MAX];
	snprintf(mpath, sizeof(mpath), "%s/meta", pdir);
	FILE *fp = fopen(mpath, "r");
	if (!fp)
		return -1;
	memset(out, 0, sizeof(*out));
	char line[512];
	while (fgets(line, sizeof(line), fp)) {
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq++ = '\0';
		char val[300];
		sanitize_line(eq, val, sizeof(val));
		if (strcmp(line, "id") == 0)
			out->id = (uint32_t)strtoul(val, NULL, 10);
		else if (strcmp(line, "state") == 0) {
			if (strcmp(val, "merged") == 0) out->state = FORGE_STATE_MERGED;
			else if (strcmp(val, "closed") == 0) out->state = FORGE_STATE_CLOSED;
			else out->state = FORGE_STATE_OPEN;
		} else if (strcmp(line, "is_patch") == 0)
			out->is_patch = (uint8_t)strtoul(val, NULL, 10);
		else if (strcmp(line, "title") == 0)
			snprintf(out->title, sizeof(out->title), "%s", val);
		else if (strcmp(line, "author") == 0)
			snprintf(out->author, sizeof(out->author), "%s", val);
		else if (strcmp(line, "base_ref") == 0)
			snprintf(out->base_ref, sizeof(out->base_ref), "%s", val);
		else if (strcmp(line, "head_org") == 0)
			snprintf(out->head_org, sizeof(out->head_org), "%s", val);
		else if (strcmp(line, "head_repo") == 0)
			snprintf(out->head_repo, sizeof(out->head_repo), "%s", val);
		else if (strcmp(line, "head_ref") == 0)
			snprintf(out->head_ref, sizeof(out->head_ref), "%s", val);
		else if (strcmp(line, "head_sha") == 0)
			snprintf(out->head_sha, sizeof(out->head_sha), "%s", val);
		else if (strcmp(line, "merge_sha") == 0)
			snprintf(out->merge_sha, sizeof(out->merge_sha), "%s", val);
		else if (strcmp(line, "created_at") == 0)
			out->created_at = (int64_t)strtoll(val, NULL, 10);
		else if (strcmp(line, "updated_at") == 0)
			out->updated_at = (int64_t)strtoll(val, NULL, 10);
	}
	fclose(fp);
	return out->id > 0 ? 0 : -1;
}

static int
resolve_commit_sha(const char *repo_dir, const char *ref, char *out_sha, size_t out_sz)
{
	char spec[FORGE_MAX_REF + 16];
	snprintf(spec, sizeof(spec), "%s^{commit}", ref);
	const char *args[] = { "rev-parse", "--verify", spec };
	char *buf = NULL;
	size_t len = 0;
	if (run_git_io(repo_dir, args, 3, NULL, 0, NULL, &buf, &len, 128) != 0 || !buf) {
		free(buf);
		return -1;
	}
	while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
		buf[--len] = '\0';
	int ok = forge_valid_sha(buf);
	if (ok)
		snprintf(out_sha, out_sz, "%s", buf);
	free(buf);
	return ok ? 0 : -1;
}

int
forge_pr_create_ref(const char *state_root, const char *git_root,
                    const char *org, const char *repo,
                    const char *author, const char *title, const char *body,
                    const char *base_ref,
                    const char *head_org, const char *head_repo,
                    const char *head_ref,
                    uint32_t *out_id)
{
	char sdir[PATH_MAX], dst_rdir[PATH_MAX], src_rdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	if (!author || !forge_valid_ident(author))
		return -1;
	if (!forge_valid_ref(base_ref) || !forge_valid_ref(head_ref))
		return -1;
	if (!head_org || !head_org[0]) head_org = org;
	if (!head_repo || !head_repo[0]) head_repo = repo;
	if (!forge_valid_ident(head_org) || !forge_valid_ident(head_repo))
		return -1;

	/* Verify author has read access to both target and source repos */
	if (forge_repo_check_access(git_root, org, repo, author, 0, NULL) != FORGE_ACL_OK ||
	    forge_repo_check_access(git_root, head_org, head_repo, author, 0, NULL) != FORGE_ACL_OK)
		return -1;

	if (forge_repo_dir_path(git_root, org, repo, dst_rdir, sizeof(dst_rdir)) != 0 ||
	    forge_repo_dir_path(git_root, head_org, head_repo, src_rdir, sizeof(src_rdir)) != 0)
		return -1;

	if (!forge_git_ref_exists(dst_rdir, base_ref) ||
	    !forge_git_ref_exists(src_rdir, head_ref))
		return -1;

	forge_pr_t pr;
	memset(&pr, 0, sizeof(pr));
	sanitize_line(title, pr.title, sizeof(pr.title));
	if (!pr.title[0])
		return -1;
	if (!body)
		body = "";
	size_t blen = strlen(body);
	if (blen > FORGE_MAX_BODY_BYTES)
		return -1;

	uint32_t id = 0;
	if (alloc_next_id(sdir, &id) != 0)
		return -1;

	/* Snapshot head_ref into target bare repo at refs/pulls/<id>/head */
	char refspec[FORGE_MAX_REF + 64];
	char pr_ref[64];
	snprintf(pr_ref, sizeof(pr_ref), "refs/pulls/%u/head", id);

	if (strcmp(src_rdir, dst_rdir) == 0) {
		char hsha[FORGE_MAX_SHA];
		if (resolve_commit_sha(dst_rdir, head_ref, hsha, sizeof(hsha)) != 0)
			return -1;
		const char *uargs[] = { "update-ref", pr_ref, hsha };
		if (run_git_io(dst_rdir, uargs, 3, NULL, 0, NULL, NULL, NULL, 1024) != 0)
			return -1;
		snprintf(pr.head_sha, sizeof(pr.head_sha), "%s", hsha);
	} else {
		snprintf(refspec, sizeof(refspec), "+refs/heads/%s:%s", head_ref, pr_ref);
		const char *fargs[] = { "fetch", "--no-tags", src_rdir, refspec };
		if (run_git_io(dst_rdir, fargs, 4, NULL, 0, NULL, NULL, NULL, 4096) != 0)
			return -1;
		if (resolve_commit_sha(dst_rdir, pr_ref, pr.head_sha, sizeof(pr.head_sha)) != 0)
			return -1;
	}

	char pdir[PATH_MAX], bpath[PATH_MAX];
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, id);
	if (mkdir_p(pdir, 0755) != 0)
		return -1;

	pr.id = id;
	pr.state = FORGE_STATE_OPEN;
	pr.is_patch = 0;
	snprintf(pr.author, sizeof(pr.author), "%s", author);
	snprintf(pr.base_ref, sizeof(pr.base_ref), "%s", base_ref);
	snprintf(pr.head_org, sizeof(pr.head_org), "%s", head_org);
	snprintf(pr.head_repo, sizeof(pr.head_repo), "%s", head_repo);
	snprintf(pr.head_ref, sizeof(pr.head_ref), "%s", head_ref);
	pr.created_at = (int64_t)time(NULL);
	pr.updated_at = pr.created_at;

	snprintf(bpath, sizeof(bpath), "%s/body.md", pdir);
	if (write_file_atomic(bpath, body, blen, 0640) != 0)
		return -1;
	if (write_pr_meta(pdir, &pr) != 0)
		return -1;

	if (out_id)
		*out_id = id;
	return 0;
}

int
forge_pr_create_patch(const char *state_root, const char *org, const char *repo,
                      const char *author, const char *title, const char *body,
                      const char *base_ref,
                      const char *patch_text, size_t patch_len,
                      uint32_t *out_id)
{
	char sdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	if (!author || !forge_valid_ident(author) || !forge_valid_ref(base_ref))
		return -1;
	if (!patch_text || patch_len == 0 || patch_len > FORGE_MAX_PATCH_BYTES)
		return -1;
	/* Basic sanity check: must look like a unified/git patch */
	if (!strstr(patch_text, "diff --git ") && !strstr(patch_text, "--- "))
		return -1;

	forge_pr_t pr;
	memset(&pr, 0, sizeof(pr));
	sanitize_line(title, pr.title, sizeof(pr.title));
	if (!pr.title[0])
		return -1;
	if (!body)
		body = "";
	size_t blen = strlen(body);
	if (blen > FORGE_MAX_BODY_BYTES)
		return -1;

	uint32_t id = 0;
	if (alloc_next_id(sdir, &id) != 0)
		return -1;

	char pdir[PATH_MAX], bpath[PATH_MAX], dpath[PATH_MAX];
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, id);
	if (mkdir_p(pdir, 0755) != 0)
		return -1;

	pr.id = id;
	pr.state = FORGE_STATE_OPEN;
	pr.is_patch = 1;
	snprintf(pr.author, sizeof(pr.author), "%s", author);
	snprintf(pr.base_ref, sizeof(pr.base_ref), "%s", base_ref);
	snprintf(pr.head_ref, sizeof(pr.head_ref), "format-patch");
	pr.created_at = (int64_t)time(NULL);
	pr.updated_at = pr.created_at;

	snprintf(bpath, sizeof(bpath), "%s/body.md", pdir);
	snprintf(dpath, sizeof(dpath), "%s/patch.diff", pdir);
	if (write_file_atomic(bpath, body, blen, 0640) != 0)
		return -1;
	if (write_file_atomic(dpath, patch_text, patch_len, 0640) != 0)
		return -1;
	if (write_pr_meta(pdir, &pr) != 0)
		return -1;

	if (out_id)
		*out_id = id;
	return 0;
}

int
forge_pr_get(const char *state_root, const char *org, const char *repo,
             uint32_t id, forge_pr_t *out)
{
	if (!id || !out)
		return -1;
	char sdir[PATH_MAX], pdir[PATH_MAX], bpath[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, id);
	if (read_pr_meta(pdir, out) != 0)
		return -1;
	snprintf(bpath, sizeof(bpath), "%s/body.md", pdir);
	out->body = slurp_bounded(bpath, FORGE_MAX_BODY_BYTES, NULL);
	return 0;
}

static int
pr_desc_cmp(const void *a, const void *b)
{
	const forge_pr_t *pa = (const forge_pr_t *)a;
	const forge_pr_t *pb = (const forge_pr_t *)b;
	return (pa->id > pb->id) ? -1 : (pa->id < pb->id ? 1 : 0);
}

int
forge_pr_list(const char *state_root, const char *org, const char *repo,
              int state_filter, forge_pr_t *out, size_t max_out)
{
	char sdir[PATH_MAX], pdirs[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return 0;
	snprintf(pdirs, sizeof(pdirs), "%s/pulls", sdir);
	DIR *d = opendir(pdirs);
	if (!d)
		return 0;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max_out) {
		if (!isdigit((unsigned char)ent->d_name[0]))
			continue;
		char pdir[PATH_MAX];
		snprintf(pdir, sizeof(pdir), "%s/%s", pdirs, ent->d_name);
		forge_pr_t pr;
		if (read_pr_meta(pdir, &pr) != 0)
			continue;
		if (state_filter >= 0 && (int)pr.state != state_filter)
			continue;
		out[count++] = pr;
	}
	closedir(d);
	if (count > 1)
		qsort(out, count, sizeof(*out), pr_desc_cmp);
	return (int)count;
}

int
forge_pr_set_state(const char *state_root, const char *org, const char *repo,
                   uint32_t id, uint8_t new_state)
{
	char sdir[PATH_MAX], pdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, id);
	forge_pr_t pr;
	if (read_pr_meta(pdir, &pr) != 0)
		return -1;
	if (pr.state == FORGE_STATE_MERGED)
		return -1;
	pr.state = (new_state == FORGE_STATE_CLOSED) ? FORGE_STATE_CLOSED : FORGE_STATE_OPEN;
	pr.updated_at = (int64_t)time(NULL);
	return write_pr_meta(pdir, &pr);
}

int
forge_pr_comment_add(const char *state_root, const char *org, const char *repo,
                     uint32_t pr_id, const char *author,
                     const char *file_path, int32_t line_num,
                     uint8_t verdict, const char *body,
                     uint32_t *out_cid)
{
	char sdir[PATH_MAX], pdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, pr_id);
	forge_pr_t pr;
	if (read_pr_meta(pdir, &pr) != 0)
		return -1;
	return item_comment_add(pdir, author, file_path, line_num, verdict, body, out_cid);
}

int
forge_pr_comments_list(const char *state_root, const char *org, const char *repo,
                       uint32_t pr_id, forge_comment_t *out, size_t max_out)
{
	char sdir[PATH_MAX], pdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return 0;
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, pr_id);
	return item_comments_list(pdir, out, max_out);
}

int
forge_pr_check_mergeable(const char *repo_dir, const char *base_ref,
                         uint32_t pr_id, int *out_mergeable,
                         char *conflict_buf, size_t conflict_sz)
{
	if (out_mergeable)
		*out_mergeable = 0;
	if (conflict_buf && conflict_sz > 0)
		conflict_buf[0] = '\0';
	if (!repo_dir || !forge_valid_ref(base_ref) || !pr_id)
		return -1;

	char pr_ref[64];
	snprintf(pr_ref, sizeof(pr_ref), "refs/pulls/%u/head", pr_id);
	const char *args[] = { "merge-tree", "--write-tree", "--name-only", base_ref, pr_ref };
	char *out = NULL;
	size_t olen = 0;
	int rc = run_git_io(repo_dir, args, 5, NULL, 0, NULL, &out, &olen, 8192);
	if (rc == 0) {
		if (out_mergeable)
			*out_mergeable = 1;
		free(out);
		return 0;
	}
	if (rc == 1) {
		if (out_mergeable)
			*out_mergeable = 0;
		if (conflict_buf && conflict_sz > 0 && out) {
			/* Skip first line (tree SHA) and copy conflicting paths */
			const char *nl = strchr(out, '\n');
			const char *rest = nl ? nl + 1 : out;
			snprintf(conflict_buf, conflict_sz, "%s", rest);
		}
		free(out);
		return 0;
	}
	free(out);
	return -1;
}

int
forge_pr_diff_and_commits(const char *state_root, const char *repo_dir,
                          const char *org, const char *repo,
                          const forge_pr_t *pr,
                          forge_commit_t *out_commits, size_t max_commits,
                          size_t *out_commit_count,
                          char **out_diff, size_t *out_diff_len)
{
	if (out_commit_count)
		*out_commit_count = 0;
	if (out_diff)
		*out_diff = NULL;
	if (out_diff_len)
		*out_diff_len = 0;
	if (!pr)
		return -1;

	if (pr->is_patch) {
		char sdir[PATH_MAX], dpath[PATH_MAX];
		if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
			return -1;
		snprintf(dpath, sizeof(dpath), "%s/pulls/%u/patch.diff", sdir, pr->id);
		size_t plen = 0;
		char *pbuf = slurp_bounded(dpath, FORGE_MAX_PATCH_BYTES, &plen);
		if (!pbuf)
			return -1;
		if (out_diff)
			*out_diff = pbuf;
		else
			free(pbuf);
		if (out_diff_len)
			*out_diff_len = plen;
		return 0;
	}

	char pr_ref[64];
	snprintf(pr_ref, sizeof(pr_ref), "refs/pulls/%u/head", pr->id);
	return forge_git_compare(repo_dir, pr->base_ref, pr_ref, 1,
	                         out_commits, max_commits, out_commit_count,
	                         out_diff, out_diff_len, FORGE_DIFF_MAX_BYTES);
}

int
forge_pr_merge(const char *state_root, const char *repo_dir,
               const char *org, const char *repo,
               uint32_t pr_id, const char *merger,
               int squash, const char *commit_msg,
               char *out_sha, size_t out_sha_sz)
{
	if (!merger || !forge_valid_ident(merger))
		return -1;

	char sdir[PATH_MAX], pdir[PATH_MAX];
	if (repo_state_dir(state_root, org, repo, sdir, sizeof(sdir)) != 0)
		return -1;
	snprintf(pdir, sizeof(pdir), "%s/pulls/%u", sdir, pr_id);

	forge_pr_t pr;
	if (read_pr_meta(pdir, &pr) != 0)
		return -1;
	if (pr.state != FORGE_STATE_OPEN || pr.is_patch)
		return -3;

	char base_full[FORGE_MAX_REF + 16], pr_ref[64];
	snprintf(base_full, sizeof(base_full), "refs/heads/%s", pr.base_ref);
	snprintf(pr_ref, sizeof(pr_ref), "refs/pulls/%u/head", pr.id);

	char base_sha[FORGE_MAX_SHA] = { 0 }, head_sha[FORGE_MAX_SHA] = { 0 };
	if (resolve_commit_sha(repo_dir, base_full, base_sha, sizeof(base_sha)) != 0 ||
	    resolve_commit_sha(repo_dir, pr_ref, head_sha, sizeof(head_sha)) != 0)
		return -1;

	/* 1. Compute merged tree in-memory (zero working-tree checkout!) */
	const char *mt_args[] = { "merge-tree", "--write-tree", base_sha, head_sha };
	char *mt_out = NULL;
	size_t mt_len = 0;
	int mt_rc = run_git_io(repo_dir, mt_args, 4, NULL, 0, NULL, &mt_out, &mt_len, 4096);
	if (mt_rc == 1) {
		free(mt_out);
		return -2; /* conflict */
	}
	if (mt_rc != 0 || !mt_out) {
		free(mt_out);
		return -1;
	}
	/* First line is the 40-char merged tree SHA */
	char *nl = strchr(mt_out, '\n');
	if (nl)
		*nl = '\0';
	char tree_sha[FORGE_MAX_SHA];
	snprintf(tree_sha, sizeof(tree_sha), "%s", mt_out);
	free(mt_out);
	if (!forge_valid_sha(tree_sha))
		return -1;

	/* 2. Build commit object via `git commit-tree` (2 parents for merge, 1 for squash) */
	char default_msg[512];
	if (!commit_msg || !commit_msg[0]) {
		snprintf(default_msg, sizeof(default_msg),
		         "%s PR #%u: %s\n",
		         squash ? "Squash" : "Merge", pr.id, pr.title);
		commit_msg = default_msg;
	}

	const char *ct_args[8];
	size_t cti = 0;
	ct_args[cti++] = "commit-tree";
	ct_args[cti++] = tree_sha;
	ct_args[cti++] = "-p";
	ct_args[cti++] = base_sha;
	if (!squash) {
		ct_args[cti++] = "-p";
		ct_args[cti++] = head_sha;
	}

	char *ct_out = NULL;
	size_t ct_len = 0;
	if (run_git_io(repo_dir, ct_args, cti,
	               commit_msg, strlen(commit_msg), merger,
	               &ct_out, &ct_len, 128) != 0 || !ct_out)
	{
		free(ct_out);
		return -1;
	}
	while (ct_len > 0 && (ct_out[ct_len - 1] == '\n' || ct_out[ct_len - 1] == '\r'))
		ct_out[--ct_len] = '\0';
	char new_sha[FORGE_MAX_SHA];
	snprintf(new_sha, sizeof(new_sha), "%s", ct_out);
	free(ct_out);
	if (!forge_valid_sha(new_sha))
		return -1;

	/* 3. Atomic compare-and-swap update of target branch ref */
	const char *ur_args[] = { "update-ref", base_full, new_sha, base_sha };
	if (run_git_io(repo_dir, ur_args, 4, NULL, 0, NULL, NULL, NULL, 1024) != 0)
		return -1;

	pr.state = FORGE_STATE_MERGED;
	snprintf(pr.merge_sha, sizeof(pr.merge_sha), "%s", new_sha);
	pr.updated_at = (int64_t)time(NULL);
	if (write_pr_meta(pdir, &pr) != 0)
		return -1;

	if (out_sha && out_sha_sz > 0)
		snprintf(out_sha, out_sha_sz, "%s", new_sha);
	return 0;
}
