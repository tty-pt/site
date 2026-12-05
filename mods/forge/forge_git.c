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
#include <time.h>
#include <unistd.h>
#include <zlib.h>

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
/* Native Disk Ref Resolution, Pure-C Object Reader & Content Caches   */
/* ------------------------------------------------------------------ */

#define FORGE_OBJ_READ_MAX       (64u * 1024u)
#define FORGE_COMMIT_CACHE_SZ    512u          /* power of 2, ~328 KiB BSS */
#define FORGE_TREE_CACHE_SZ      64u
#define FORGE_SUBLOG_CACHE_SZ    64u
#define FORGE_BLOB_CACHE_SZ      32u
#define FORGE_BLOB_CACHE_MAX     (256u * 1024u)
#define FORGE_REFS_CACHE_SZ      32u

typedef struct {
	char           key_sha[FORGE_MAX_SHA];
	forge_commit_t commit; /* body always NULL */
} forge_commit_cache_t;

typedef struct {
	uint64_t            last_used;
	char                commit_sha[FORGE_MAX_SHA];
	char                subpath[FORGE_MAX_PATH];
	forge_tree_entry_t *entries;
	size_t              count;
} forge_tree_cache_t;

typedef struct {
	uint64_t       last_used;
	char           commit_sha[FORGE_MAX_SHA];
	char           subpath[FORGE_MAX_PATH];
	forge_commit_t commit;
} forge_sublog_cache_t;

typedef struct {
	uint64_t last_used;
	char     commit_sha[FORGE_MAX_SHA];
	char     path[FORGE_MAX_PATH];
	uint8_t *data;
	size_t   len;
} forge_blob_cache_t;

typedef struct {
	uint64_t     last_used;
	uint64_t     fingerprint;
	char         repo_dir[PATH_MAX];
	forge_ref_t *refs;
	size_t       count;
} forge_refs_cache_t;

static uint64_t             g_cache_seq = 0;
static forge_commit_cache_t g_commit_cache[FORGE_COMMIT_CACHE_SZ];
static forge_tree_cache_t   g_tree_cache[FORGE_TREE_CACHE_SZ];
static forge_sublog_cache_t g_sublog_cache[FORGE_SUBLOG_CACHE_SZ];
static forge_blob_cache_t   g_blob_cache[FORGE_BLOB_CACHE_SZ];
static forge_refs_cache_t   g_refs_cache[FORGE_REFS_CACHE_SZ];

static uint64_t
fnv1a_update(uint64_t h, const void *data, size_t len)
{
	const uint8_t *p = (const uint8_t *)data;
	for (size_t i = 0; i < len; i++) {
		h ^= (uint64_t)p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

static uint32_t
be32_read(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) |
	       ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8)  |
	       (uint32_t)p[3];
}

static uint64_t
be64_read(const uint8_t *p)
{
	return ((uint64_t)be32_read(p) << 32) | (uint64_t)be32_read(p + 4);
}

static int
is_hex40(const char *s)
{
	if (!s)
		return 0;
	for (size_t i = 0; i < 40; i++) {
		if (!isxdigit((unsigned char)s[i]))
			return 0;
	}
	return s[40] == '\0';
}

static int
hex_nibble(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int
hex_to_oid(const char *hex, uint8_t oid[20])
{
	if (!is_hex40(hex))
		return -1;
	for (size_t i = 0; i < 20; i++) {
		int hi = hex_nibble(hex[i * 2]);
		int lo = hex_nibble(hex[i * 2 + 1]);
		if (hi < 0 || lo < 0)
			return -1;
		oid[i] = (uint8_t)((hi << 4) | lo);
	}
	return 0;
}

static int
read_loose_ref_file(const char *path, char out_sha[FORGE_MAX_SHA])
{
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return 0;
	char buf[96];
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n < 40)
		return 0;
	buf[n] = '\0';
	size_t len = (size_t)n;
	while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' ||
	                   buf[len - 1] == ' ' || buf[len - 1] == '\t'))
		buf[--len] = '\0';
	if (!is_hex40(buf))
		return 0;
	memcpy(out_sha, buf, 41);
	return 1;
}

static int
read_head_symbolic(const char *repo_dir, char *out_branch, size_t out_sz)
{
	char hpath[PATH_MAX];
	if ((size_t)snprintf(hpath, sizeof(hpath), "%s/HEAD", repo_dir) >= sizeof(hpath))
		return 0;
	int fd = open(hpath, O_RDONLY);
	if (fd < 0)
		return 0;
	char buf[256];
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = '\0';
	size_t len = (size_t)n;
	while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' ||
	                   buf[len - 1] == ' ' || buf[len - 1] == '\t'))
		buf[--len] = '\0';
	static const char pfx[] = "ref: refs/heads/";
	size_t plen = sizeof(pfx) - 1;
	if (len <= plen || memcmp(buf, pfx, plen) != 0)
		return 0;
	const char *bname = buf + plen;
	size_t blen = len - plen;
	if (!forge_valid_ref(bname) || blen >= out_sz)
		return 0;
	memcpy(out_branch, bname, blen + 1);
	return 1;
}

static int
resolve_packed_ref(const char *repo_dir, const char *ref, char out_sha[FORGE_MAX_SHA])
{
	char ppath[PATH_MAX];
	if ((size_t)snprintf(ppath, sizeof(ppath), "%s/packed-refs", repo_dir) >= sizeof(ppath))
		return 0;
	FILE *fp = fopen(ppath, "r");
	if (!fp)
		return 0;

	char want_head[FORGE_MAX_REF + 16];
	char want_tag[FORGE_MAX_REF + 16];
	snprintf(want_head, sizeof(want_head), "refs/heads/%s", ref);
	snprintf(want_tag, sizeof(want_tag), "refs/tags/%s", ref);

	char tag_sha[FORGE_MAX_SHA] = { 0 };
	int want_peel = 0;
	int found_head = 0;
	char line[512];

	while (fgets(line, sizeof(line), fp)) {
		size_t l = strlen(line);
		while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
			line[--l] = '\0';
		if (l == 0 || line[0] == '#') {
			want_peel = 0;
			continue;
		}
		if (line[0] == '^') {
			if (want_peel && l == 41 && is_hex40(line + 1))
				memcpy(tag_sha, line + 1, 41);
			want_peel = 0;
			continue;
		}
		want_peel = 0;
		if (l <= 41 || line[40] != ' ')
			continue;
		line[40] = '\0';
		if (!is_hex40(line))
			continue;
		const char *rname = line + 41;
		if (strcmp(rname, want_head) == 0) {
			memcpy(out_sha, line, 41);
			found_head = 1;
			break;
		}
		if (!tag_sha[0] && strcmp(rname, want_tag) == 0) {
			memcpy(tag_sha, line, 41);
			want_peel = 1;
		}
	}
	fclose(fp);

	if (found_head)
		return 1;
	if (tag_sha[0]) {
		memcpy(out_sha, tag_sha, 41);
		return 1;
	}
	return 0;
}

static int
resolve_ref_sha_local(const char *repo_dir, const char *ref, char out_sha[FORGE_MAX_SHA])
{
	out_sha[0] = '\0';
	if (!repo_dir || !forge_valid_ref(ref))
		return 0;

	char path[PATH_MAX];
	if ((size_t)snprintf(path, sizeof(path), "%s/refs/heads/%s", repo_dir, ref) < sizeof(path) &&
	    read_loose_ref_file(path, out_sha))
		return 1;

	if ((size_t)snprintf(path, sizeof(path), "%s/refs/tags/%s", repo_dir, ref) < sizeof(path) &&
	    read_loose_ref_file(path, out_sha))
		return 1;

	if (resolve_packed_ref(repo_dir, ref, out_sha))
		return 1;

	return 0;
}

static int
find_first_loose_branch_rec(const char *dir_path, const char *prefix, int depth,
                            char *out_ref, size_t out_sz, char out_sha[FORGE_MAX_SHA])
{
	if (depth > 8)
		return 0;
	DIR *d = opendir(dir_path);
	if (!d)
		return 0;

	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		if (name[0] == '.')
			continue;
		char full[PATH_MAX];
		if ((size_t)snprintf(full, sizeof(full), "%s/%s", dir_path, name) >= sizeof(full))
			continue;
		char rel[FORGE_MAX_REF];
		if (prefix && prefix[0]) {
			if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", prefix, name) >= sizeof(rel))
				continue;
		} else {
			if ((size_t)snprintf(rel, sizeof(rel), "%s", name) >= sizeof(rel))
				continue;
		}
		struct stat st;
		if (stat(full, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (find_first_loose_branch_rec(full, rel, depth + 1, out_ref, out_sz, out_sha)) {
				closedir(d);
				return 1;
			}
		} else if (S_ISREG(st.st_mode) && forge_valid_ref(rel) &&
		           read_loose_ref_file(full, out_sha))
		{
			snprintf(out_ref, out_sz, "%s", rel);
			closedir(d);
			return 1;
		}
	}
	closedir(d);
	return 0;
}

static int
find_first_branch_local(const char *repo_dir, char *out_ref, size_t out_sz,
                        char out_sha[FORGE_MAX_SHA])
{
	char hdir[PATH_MAX];
	if ((size_t)snprintf(hdir, sizeof(hdir), "%s/refs/heads", repo_dir) < sizeof(hdir) &&
	    find_first_loose_branch_rec(hdir, "", 0, out_ref, out_sz, out_sha))
		return 1;

	char ppath[PATH_MAX];
	if ((size_t)snprintf(ppath, sizeof(ppath), "%s/packed-refs", repo_dir) >= sizeof(ppath))
		return 0;
	FILE *fp = fopen(ppath, "r");
	if (!fp)
		return 0;

	char line[512];
	int found = 0;
	while (fgets(line, sizeof(line), fp)) {
		size_t l = strlen(line);
		while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
			line[--l] = '\0';
		if (l <= 52 || line[0] == '#' || line[0] == '^' || line[40] != ' ')
			continue;
		if (memcmp(line + 41, "refs/heads/", 11) != 0)
			continue;
		line[40] = '\0';
		const char *bname = line + 52;
		if (is_hex40(line) && forge_valid_ref(bname)) {
			snprintf(out_ref, out_sz, "%s", bname);
			memcpy(out_sha, line, 41);
			found = 1;
			break;
		}
	}
	fclose(fp);
	return found;
}

static int
forge_git_default_ref_sha(const char *repo_dir, const forge_repo_meta_t *meta,
                          char *out_ref, size_t out_sz,
                          char out_sha[FORGE_MAX_SHA])
{
	if (!repo_dir || !out_ref || out_sz == 0)
		return -1;
	out_ref[0] = '\0';
	if (out_sha)
		out_sha[0] = '\0';

	char sha[FORGE_MAX_SHA] = { 0 };

	if (meta && meta->default_branch[0] && forge_valid_ref(meta->default_branch)) {
		if (resolve_ref_sha_local(repo_dir, meta->default_branch, sha)) {
			snprintf(out_ref, out_sz, "%s", meta->default_branch);
			if (out_sha)
				memcpy(out_sha, sha, 41);
			return 0;
		}
	}

	char head_br[FORGE_MAX_REF] = { 0 };
	if (read_head_symbolic(repo_dir, head_br, sizeof(head_br)) &&
	    resolve_ref_sha_local(repo_dir, head_br, sha))
	{
		snprintf(out_ref, out_sz, "%s", head_br);
		if (out_sha)
			memcpy(out_sha, sha, 41);
		return 0;
	}

	if (find_first_branch_local(repo_dir, out_ref, out_sz, sha)) {
		if (out_sha)
			memcpy(out_sha, sha, 41);
		return 0;
	}

	snprintf(out_ref, out_sz, "%s",
	         (meta && meta->default_branch[0]) ? meta->default_branch : "main");
	return 0;
}

/* ------------------------------------------------------------------ */
/* Pure-C Loose & Pack-v2 Commit/Tag Object Reader (Zero Fork)         */
/* ------------------------------------------------------------------ */

static int
inflate_zlib_buf(const uint8_t *in, size_t in_len,
                 uint8_t *out, size_t out_cap, size_t *out_len)
{
	z_stream strm;
	memset(&strm, 0, sizeof(strm));
	strm.next_in = (Bytef *)in;
	strm.avail_in = (uInt)in_len;
	strm.next_out = (Bytef *)out;
	strm.avail_out = (uInt)out_cap;

	if (inflateInit(&strm) != Z_OK)
		return -1;
	int rc = inflate(&strm, Z_FINISH);
	size_t produced = (size_t)strm.total_out;
	inflateEnd(&strm);

	if (rc != Z_STREAM_END)
		return -1;
	*out_len = produced;
	return 0;
}

static int
read_loose_object_local(const char *repo_dir, const char *sha,
                        int *out_type, uint8_t *out_buf, size_t out_cap,
                        size_t *out_len)
{
	char path[PATH_MAX];
	if ((size_t)snprintf(path, sizeof(path), "%s/objects/%.2s/%s",
	                     repo_dir, sha, sha + 2) >= sizeof(path))
		return -1;

	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;

	uint8_t zbuf[FORGE_OBJ_READ_MAX];
	size_t zlen = 0;
	for (;;) {
		if (zlen >= sizeof(zbuf)) {
			close(fd);
			return -1;
		}
		ssize_t n = read(fd, zbuf + zlen, sizeof(zbuf) - zlen);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return -1;
		}
		if (n == 0)
			break;
		zlen += (size_t)n;
	}
	close(fd);
	if (zlen == 0)
		return -1;

	uint8_t raw[FORGE_OBJ_READ_MAX + 64];
	size_t raw_len = 0;
	if (inflate_zlib_buf(zbuf, zlen, raw, sizeof(raw), &raw_len) != 0)
		return -1;

	uint8_t *nul = memchr(raw, '\0', raw_len < 48 ? raw_len : 48);
	if (!nul)
		return -1;
	size_t hdr_len = (size_t)(nul - raw);
	size_t body_len = raw_len - hdr_len - 1;
	if (body_len >= out_cap)
		return -1;

	int type = 0;
	if (hdr_len > 7 && memcmp(raw, "commit ", 7) == 0)
		type = 1;
	else if (hdr_len > 4 && memcmp(raw, "tag ", 4) == 0)
		type = 4;
	else
		return -1;

	memcpy(out_buf, nul + 1, body_len);
	out_buf[body_len] = '\0';
	*out_type = type;
	*out_len = body_len;
	return 0;
}

static int
read_pack_entry_at(const char *pack_path, uint64_t pack_off,
                   int *out_type, uint8_t *out_buf, size_t out_cap,
                   size_t *out_len)
{
	int pfd = open(pack_path, O_RDONLY);
	if (pfd < 0)
		return -1;

	uint8_t hdr[16];
	ssize_t hn = pread(pfd, hdr, sizeof(hdr), (off_t)pack_off);
	if (hn < 2) {
		close(pfd);
		return -1;
	}

	int type = (hdr[0] >> 4) & 7;
	size_t obj_size = (size_t)(hdr[0] & 0x0fu);
	size_t pos = 1;
	unsigned shift = 4;
	uint8_t b = hdr[0];
	while ((b & 0x80u) != 0) {
		if (pos >= (size_t)hn || shift >= 28) {
			close(pfd);
			return -1;
		}
		b = hdr[pos++];
		obj_size |= (size_t)(b & 0x7fu) << shift;
		shift += 7;
	}

	/* Only handle non-delta commit (1) or tag (4); deltas fall back to git */
	if ((type != 1 && type != 4) || obj_size >= out_cap || obj_size > FORGE_OBJ_READ_MAX) {
		close(pfd);
		return -1;
	}

	z_stream strm;
	memset(&strm, 0, sizeof(strm));
	if (inflateInit(&strm) != Z_OK) {
		close(pfd);
		return -1;
	}
	strm.next_out = (Bytef *)out_buf;
	strm.avail_out = (uInt)out_cap;

	uint8_t inbuf[8192];
	off_t cur_off = (off_t)(pack_off + pos);
	int rc = Z_OK;
	while (rc == Z_OK) {
		ssize_t rn = pread(pfd, inbuf, sizeof(inbuf), cur_off);
		if (rn <= 0) {
			if (rn < 0 && errno == EINTR)
				continue;
			rc = Z_DATA_ERROR;
			break;
		}
		cur_off += rn;
		strm.next_in = (Bytef *)inbuf;
		strm.avail_in = (uInt)rn;
		rc = inflate(&strm, Z_NO_FLUSH);
	}
	size_t produced = (size_t)strm.total_out;
	inflateEnd(&strm);
	close(pfd);

	if (rc != Z_STREAM_END || produced != obj_size)
		return -1;
	out_buf[produced] = '\0';
	*out_type = type;
	*out_len = produced;
	return 0;
}

static int
read_packed_object_local(const char *repo_dir, const char *sha,
                         int *out_type, uint8_t *out_buf, size_t out_cap,
                         size_t *out_len)
{
	uint8_t oid[20];
	if (hex_to_oid(sha, oid) != 0)
		return -1;

	char pack_dir[PATH_MAX];
	if ((size_t)snprintf(pack_dir, sizeof(pack_dir), "%s/objects/pack", repo_dir) >= sizeof(pack_dir))
		return -1;

	DIR *d = opendir(pack_dir);
	if (!d)
		return -1;

	struct dirent *ent;
	int found_rc = -1;
	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		size_t nlen = strlen(name);
		if (nlen <= 4 || strcmp(name + nlen - 4, ".idx") != 0)
			continue;

		char idx_path[PATH_MAX];
		if ((size_t)snprintf(idx_path, sizeof(idx_path), "%s/%s", pack_dir, name) >= sizeof(idx_path))
			continue;

		int ifd = open(idx_path, O_RDONLY);
		if (ifd < 0)
			continue;

		uint8_t hdr[1032];
		if (pread(ifd, hdr, sizeof(hdr), 0) != (ssize_t)sizeof(hdr)) {
			close(ifd);
			continue;
		}
		if (hdr[0] != 0xff || hdr[1] != 't' || hdr[2] != 'O' || hdr[3] != 'c' ||
		    be32_read(hdr + 4) != 2u)
		{
			close(ifd);
			continue;
		}

		uint32_t total = be32_read(hdr + 8 + 255u * 4u);
		uint32_t lo = (oid[0] == 0) ? 0u : be32_read(hdr + 8 + (uint32_t)(oid[0] - 1) * 4u);
		uint32_t hi = be32_read(hdr + 8 + (uint32_t)oid[0] * 4u);
		if (lo >= hi || hi > total) {
			close(ifd);
			continue;
		}

		int matched = 0;
		uint32_t match_idx = 0;
		while (lo < hi) {
			uint32_t mid = lo + (hi - lo) / 2u;
			uint8_t cand[20];
			off_t sha_off = (off_t)1032 + (off_t)mid * 20;
			if (pread(ifd, cand, 20, sha_off) != 20)
				break;
			int cmp = memcmp(oid, cand, 20);
			if (cmp == 0) {
				matched = 1;
				match_idx = mid;
				break;
			}
			if (cmp < 0)
				hi = mid;
			else
				lo = mid + 1u;
		}

		if (!matched) {
			close(ifd);
			continue;
		}

		off_t off32_pos = (off_t)1032 + (off_t)total * 24 + (off_t)match_idx * 4;
		uint8_t obuf[8];
		if (pread(ifd, obuf, 4, off32_pos) != 4) {
			close(ifd);
			break;
		}
		uint32_t off32 = be32_read(obuf);
		uint64_t pack_off = 0;
		if ((off32 & 0x80000000u) != 0) {
			uint32_t idx64 = off32 & 0x7fffffffu;
			off_t off64_pos = (off_t)1032 + (off_t)total * 28 + (off_t)idx64 * 8;
			if (pread(ifd, obuf, 8, off64_pos) != 8) {
				close(ifd);
				break;
			}
			pack_off = be64_read(obuf);
		} else {
			pack_off = (uint64_t)off32;
		}
		close(ifd);

		char pack_path[PATH_MAX];
		size_t ip_len = strlen(idx_path);
		if (ip_len + 2 >= sizeof(pack_path))
			break;
		memcpy(pack_path, idx_path, ip_len - 4);
		memcpy(pack_path + ip_len - 4, ".pack", 6);

		found_rc = read_pack_entry_at(pack_path, pack_off,
		                              out_type, out_buf, out_cap, out_len);
		break;
	}

	closedir(d);
	return found_rc;
}

static void
format_git_date(int64_t unix_ts, const char *tz, char out_date[32])
{
	int64_t tz_off = 0;
	if (tz && (tz[0] == '+' || tz[0] == '-') &&
	    isdigit((unsigned char)tz[1]) && isdigit((unsigned char)tz[2]) &&
	    isdigit((unsigned char)tz[3]) && isdigit((unsigned char)tz[4]))
	{
		int hh = (tz[1] - '0') * 10 + (tz[2] - '0');
		int mm = (tz[3] - '0') * 10 + (tz[4] - '0');
		tz_off = (int64_t)(hh * 3600 + mm * 60);
		if (tz[0] == '-')
			tz_off = -tz_off;
	}
	time_t adj = (time_t)(unix_ts + tz_off);
	struct tm tm;
	if (gmtime_r(&adj, &tm) != NULL) {
		snprintf(out_date, 32, "%04d-%02d-%02d",
		         tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
	} else {
		out_date[0] = '\0';
	}
}

static int
parse_commit_payload(const char *sha, const uint8_t *data, size_t len,
                     forge_commit_t *out)
{
	memset(out, 0, sizeof(*out));
	snprintf(out->sha, sizeof(out->sha), "%s", sha);
	snprintf(out->short_sha, sizeof(out->short_sha), "%.7s", sha);

	const char *p = (const char *)data;
	const char *end = p + len;
	int got_parent = 0;
	int got_date = 0;

	while (p < end) {
		if (*p == '\n') {
			p++;
			break;
		}
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);

		if (!got_parent && llen == 47 && memcmp(p, "parent ", 7) == 0) {
			snprintf(out->parent, sizeof(out->parent), "%.40s", p + 7);
			got_parent = 1;
		} else if (llen > 7 && memcmp(p, "author ", 7) == 0) {
			const char *a = p + 7;
			const char *line_end = p + llen;
			const char *lt = NULL;
			const char *gt = NULL;
			for (const char *q = line_end; q > a; q--) {
				if (q[-1] == '>' && !gt)
					gt = q - 1;
				else if (q[-1] == '<' && gt) {
					lt = q - 1;
					break;
				}
			}
			if (lt && gt && lt < gt) {
				const char *ne = lt;
				while (ne > a && ne[-1] == ' ')
					ne--;
				snprintf(out->author, sizeof(out->author), "%.*s",
				         (int)(ne - a), a);
				snprintf(out->email, sizeof(out->email), "%.*s",
				         (int)(gt - (lt + 1)), lt + 1);
				if (!got_date) {
					const char *ts = gt + 1;
					while (ts < line_end && *ts == ' ')
						ts++;
					char *tzp = NULL;
					int64_t unix_ts = (int64_t)strtoll(ts, &tzp, 10);
					if (tzp && tzp > ts) {
						while (tzp < line_end && *tzp == ' ')
							tzp++;
						format_git_date(unix_ts, tzp, out->date);
					}
				}
			}
		} else if (llen > 10 && memcmp(p, "committer ", 10) == 0) {
			const char *line_end = p + llen;
			const char *gt = NULL;
			for (const char *q = line_end; q > p + 10; q--) {
				if (q[-1] == '>') {
					gt = q - 1;
					break;
				}
			}
			if (gt) {
				const char *ts = gt + 1;
				while (ts < line_end && *ts == ' ')
					ts++;
				char *tzp = NULL;
				int64_t unix_ts = (int64_t)strtoll(ts, &tzp, 10);
				if (tzp && tzp > ts) {
					while (tzp < line_end && *tzp == ' ')
						tzp++;
					format_git_date(unix_ts, tzp, out->date);
					got_date = 1;
				}
			}
		}

		if (!nl) {
			p = end;
			break;
		}
		p = nl + 1;
	}

	/* First paragraph -> subject (matching git log --format=%s) */
	while (p < end && (*p == '\n' || *p == '\r'))
		p++;
	size_t si = 0;
	while (p < end && si + 1 < sizeof(out->subject)) {
		if (*p == '\r') {
			p++;
			continue;
		}
		if (*p == '\n') {
			if (p + 1 >= end || p[1] == '\n' ||
			    (p[1] == '\r' && p + 2 < end && p[2] == '\n'))
				break;
			if (si > 0 && out->subject[si - 1] != ' ')
				out->subject[si++] = ' ';
			p++;
			continue;
		}
		out->subject[si++] = *p++;
	}
	while (si > 0 && out->subject[si - 1] == ' ')
		si--;
	out->subject[si] = '\0';
	return 0;
}

static int
read_commit_local(const char *repo_dir, const char *sha, forge_commit_t *out)
{
	char cur_sha[FORGE_MAX_SHA];
	if (!is_hex40(sha))
		return -1;
	memcpy(cur_sha, sha, 41);

	uint8_t buf[FORGE_OBJ_READ_MAX + 1];
	for (int depth = 0; depth < 3; depth++) {
		int type = 0;
		size_t blen = 0;
		if (read_loose_object_local(repo_dir, cur_sha, &type, buf, sizeof(buf), &blen) != 0 &&
		    read_packed_object_local(repo_dir, cur_sha, &type, buf, sizeof(buf), &blen) != 0)
			return -1;

		if (type == 1)
			return parse_commit_payload(cur_sha, buf, blen, out);

		if (type == 4 && blen >= 47 && memcmp(buf, "object ", 7) == 0) {
			char next_sha[FORGE_MAX_SHA];
			memcpy(next_sha, buf + 7, 40);
			next_sha[40] = '\0';
			if (!is_hex40(next_sha))
				return -1;
			memcpy(cur_sha, next_sha, 41);
			continue;
		}
		return -1;
	}
	return -1;
}

/* ------------------------------------------------------------------ */
/* Content-Addressed In-Memory Cache Operations                        */
/* ------------------------------------------------------------------ */

static size_t
commit_cache_slot(const char *sha)
{
	uint64_t h = fnv1a_update(14695981039346656037ULL, sha, 40);
	return (size_t)(h & (FORGE_COMMIT_CACHE_SZ - 1u));
}

static int
commit_cache_get(const char *key_sha, forge_commit_t *out)
{
	if (!is_hex40(key_sha))
		return 0;
	forge_commit_cache_t *e = &g_commit_cache[commit_cache_slot(key_sha)];
	if (e->key_sha[0] && strcmp(e->key_sha, key_sha) == 0) {
		*out = e->commit;
		out->body = NULL;
		return 1;
	}
	return 0;
}

static void
commit_cache_put(const char *key_sha, const forge_commit_t *c)
{
	if (!is_hex40(key_sha) || !c)
		return;
	forge_commit_cache_t *e = &g_commit_cache[commit_cache_slot(key_sha)];
	memcpy(e->key_sha, key_sha, 41);
	e->commit = *c;
	e->commit.body = NULL;
}

static int
tree_cache_get(const char *commit_sha, const char *subpath,
               forge_tree_entry_t *out, size_t max_out)
{
	if (!is_hex40(commit_sha))
		return -1;
	const char *sp = subpath ? subpath : "";
	for (size_t i = 0; i < FORGE_TREE_CACHE_SZ; i++) {
		forge_tree_cache_t *e = &g_tree_cache[i];
		if (e->commit_sha[0] &&
		    strcmp(e->commit_sha, commit_sha) == 0 &&
		    strcmp(e->subpath, sp) == 0)
		{
			e->last_used = ++g_cache_seq;
			size_t n = e->count < max_out ? e->count : max_out;
			if (n > 0)
				memcpy(out, e->entries, n * sizeof(*out));
			return (int)n;
		}
	}
	return -1;
}

static void
tree_cache_put(const char *commit_sha, const char *subpath,
               const forge_tree_entry_t *entries, size_t count)
{
	if (!is_hex40(commit_sha))
		return;
	const char *sp = subpath ? subpath : "";
	if (strlen(sp) >= FORGE_MAX_PATH)
		return;

	size_t victim = 0;
	uint64_t oldest = UINT64_MAX;
	for (size_t i = 0; i < FORGE_TREE_CACHE_SZ; i++) {
		forge_tree_cache_t *e = &g_tree_cache[i];
		if (e->commit_sha[0] &&
		    strcmp(e->commit_sha, commit_sha) == 0 &&
		    strcmp(e->subpath, sp) == 0)
		{
			victim = i;
			break;
		}
		if (!e->commit_sha[0]) {
			victim = i;
			break;
		}
		if (e->last_used < oldest) {
			oldest = e->last_used;
			victim = i;
		}
	}

	forge_tree_entry_t *copy = NULL;
	if (count > 0) {
		copy = malloc(count * sizeof(*copy));
		if (!copy)
			return;
		memcpy(copy, entries, count * sizeof(*copy));
	}

	forge_tree_cache_t *slot = &g_tree_cache[victim];
	free(slot->entries);
	slot->entries = copy;
	slot->count = count;
	memcpy(slot->commit_sha, commit_sha, 41);
	snprintf(slot->subpath, sizeof(slot->subpath), "%s", sp);
	slot->last_used = ++g_cache_seq;
}

static int
sublog_cache_get(const char *commit_sha, const char *subpath, forge_commit_t *out)
{
	if (!is_hex40(commit_sha) || !subpath || !subpath[0])
		return 0;
	for (size_t i = 0; i < FORGE_SUBLOG_CACHE_SZ; i++) {
		forge_sublog_cache_t *e = &g_sublog_cache[i];
		if (e->commit_sha[0] &&
		    strcmp(e->commit_sha, commit_sha) == 0 &&
		    strcmp(e->subpath, subpath) == 0)
		{
			e->last_used = ++g_cache_seq;
			*out = e->commit;
			out->body = NULL;
			return 1;
		}
	}
	return 0;
}

static void
sublog_cache_put(const char *commit_sha, const char *subpath, const forge_commit_t *c)
{
	if (!is_hex40(commit_sha) || !subpath || !subpath[0] || !c ||
	    strlen(subpath) >= FORGE_MAX_PATH)
		return;
	size_t victim = 0;
	uint64_t oldest = UINT64_MAX;
	for (size_t i = 0; i < FORGE_SUBLOG_CACHE_SZ; i++) {
		forge_sublog_cache_t *e = &g_sublog_cache[i];
		if (!e->commit_sha[0] ||
		    (strcmp(e->commit_sha, commit_sha) == 0 && strcmp(e->subpath, subpath) == 0))
		{
			victim = i;
			break;
		}
		if (e->last_used < oldest) {
			oldest = e->last_used;
			victim = i;
		}
	}
	forge_sublog_cache_t *slot = &g_sublog_cache[victim];
	memcpy(slot->commit_sha, commit_sha, 41);
	snprintf(slot->subpath, sizeof(slot->subpath), "%s", subpath);
	slot->commit = *c;
	slot->commit.body = NULL;
	slot->last_used = ++g_cache_seq;
}

static int
blob_cache_get(const char *commit_sha, const char *path,
               size_t max_bytes, uint8_t **out_data, size_t *out_len,
               int *out_truncated)
{
	if (!is_hex40(commit_sha) || !path || !path[0])
		return 0;
	for (size_t i = 0; i < FORGE_BLOB_CACHE_SZ; i++) {
		forge_blob_cache_t *e = &g_blob_cache[i];
		if (e->commit_sha[0] &&
		    strcmp(e->commit_sha, commit_sha) == 0 &&
		    strcmp(e->path, path) == 0)
		{
			e->last_used = ++g_cache_seq;
			size_t take = e->len;
			int trunc = 0;
			if (take > max_bytes) {
				take = max_bytes;
				trunc = 1;
			}
			uint8_t *copy = malloc(take + 1);
			if (!copy)
				return 0;
			if (take > 0)
				memcpy(copy, e->data, take);
			copy[take] = '\0';
			*out_data = copy;
			*out_len = take;
			if (out_truncated)
				*out_truncated = trunc;
			return 1;
		}
	}
	return 0;
}

static void
blob_cache_put(const char *commit_sha, const char *path,
               const uint8_t *data, size_t len)
{
	if (!is_hex40(commit_sha) || !path || !path[0] ||
	    strlen(path) >= FORGE_MAX_PATH || len > FORGE_BLOB_CACHE_MAX)
		return;
	size_t victim = 0;
	uint64_t oldest = UINT64_MAX;
	for (size_t i = 0; i < FORGE_BLOB_CACHE_SZ; i++) {
		forge_blob_cache_t *e = &g_blob_cache[i];
		if (!e->commit_sha[0] ||
		    (strcmp(e->commit_sha, commit_sha) == 0 && strcmp(e->path, path) == 0))
		{
			victim = i;
			break;
		}
		if (e->last_used < oldest) {
			oldest = e->last_used;
			victim = i;
		}
	}
	uint8_t *copy = malloc(len + 1);
	if (!copy)
		return;
	if (len > 0)
		memcpy(copy, data, len);
	copy[len] = '\0';

	forge_blob_cache_t *slot = &g_blob_cache[victim];
	free(slot->data);
	slot->data = copy;
	slot->len = len;
	memcpy(slot->commit_sha, commit_sha, 41);
	snprintf(slot->path, sizeof(slot->path), "%s", path);
	slot->last_used = ++g_cache_seq;
}

static void
hash_loose_refs_dir(const char *dir_path, const char *prefix, int depth,
                    uint64_t *h)
{
	if (depth > 8)
		return;
	DIR *d = opendir(dir_path);
	if (!d)
		return;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		if (name[0] == '.')
			continue;
		char full[PATH_MAX];
		if ((size_t)snprintf(full, sizeof(full), "%s/%s", dir_path, name) >= sizeof(full))
			continue;
		char rel[FORGE_MAX_REF];
		if (prefix && prefix[0]) {
			if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", prefix, name) >= sizeof(rel))
				continue;
		} else {
			if ((size_t)snprintf(rel, sizeof(rel), "%s", name) >= sizeof(rel))
				continue;
		}
		struct stat st;
		if (stat(full, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			hash_loose_refs_dir(full, rel, depth + 1, h);
		} else if (S_ISREG(st.st_mode)) {
			char sha[FORGE_MAX_SHA];
			if (read_loose_ref_file(full, sha)) {
				/* Order-independent XOR mix so readdir order never causes misses */
				uint64_t rh = fnv1a_update(14695981039346656037ULL, rel, strlen(rel));
				rh = fnv1a_update(rh, sha, 40);
				*h ^= rh;
			}
		}
	}
	closedir(d);
}

static uint64_t
compute_refs_fingerprint(const char *repo_dir)
{
	uint64_t h = 14695981039346656037ULL;
	char path[PATH_MAX];

	if ((size_t)snprintf(path, sizeof(path), "%s/packed-refs", repo_dir) < sizeof(path)) {
		int fd = open(path, O_RDONLY);
		if (fd >= 0) {
			uint8_t buf[4096];
			ssize_t n;
			while ((n = read(fd, buf, sizeof(buf))) > 0)
				h = fnv1a_update(h, buf, (size_t)n);
			close(fd);
		}
	}

	uint64_t loose_mix = 0;
	if ((size_t)snprintf(path, sizeof(path), "%s/refs/heads", repo_dir) < sizeof(path))
		hash_loose_refs_dir(path, "h:", 0, &loose_mix);
	if ((size_t)snprintf(path, sizeof(path), "%s/refs/tags", repo_dir) < sizeof(path))
		hash_loose_refs_dir(path, "t:", 0, &loose_mix);

	h = fnv1a_update(h, &loose_mix, sizeof(loose_mix));
	return h ? h : 1ULL;
}

static int
refs_cache_get(const char *repo_dir, uint64_t fp, forge_ref_t *out, size_t max_out)
{
	for (size_t i = 0; i < FORGE_REFS_CACHE_SZ; i++) {
		forge_refs_cache_t *e = &g_refs_cache[i];
		if (e->fingerprint == fp && e->repo_dir[0] &&
		    strcmp(e->repo_dir, repo_dir) == 0)
		{
			e->last_used = ++g_cache_seq;
			size_t n = e->count < max_out ? e->count : max_out;
			if (n > 0)
				memcpy(out, e->refs, n * sizeof(*out));
			return (int)n;
		}
	}
	return -1;
}

static void
refs_cache_put(const char *repo_dir, uint64_t fp, const forge_ref_t *refs, size_t count)
{
	if (!repo_dir || strlen(repo_dir) >= PATH_MAX)
		return;
	size_t victim = 0;
	uint64_t oldest = UINT64_MAX;
	for (size_t i = 0; i < FORGE_REFS_CACHE_SZ; i++) {
		forge_refs_cache_t *e = &g_refs_cache[i];
		if (!e->repo_dir[0] || strcmp(e->repo_dir, repo_dir) == 0) {
			victim = i;
			break;
		}
		if (e->last_used < oldest) {
			oldest = e->last_used;
			victim = i;
		}
	}
	forge_ref_t *copy = NULL;
	if (count > 0) {
		copy = malloc(count * sizeof(*copy));
		if (!copy)
			return;
		memcpy(copy, refs, count * sizeof(*copy));
	}
	forge_refs_cache_t *slot = &g_refs_cache[victim];
	free(slot->refs);
	slot->refs = copy;
	slot->count = count;
	slot->fingerprint = fp;
	snprintf(slot->repo_dir, sizeof(slot->repo_dir), "%s", repo_dir);
	slot->last_used = ++g_cache_seq;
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
			char head_sha[FORGE_MAX_SHA] = { 0 };
			forge_git_default_ref_sha(rdir, &meta,
			                          s->default_branch, sizeof(s->default_branch),
			                          head_sha);
			if (head_sha[0]) {
				forge_commit_t head;
				int got = commit_cache_get(head_sha, &head);
				if (!got && read_commit_local(rdir, head_sha, &head) == 0) {
					commit_cache_put(head_sha, &head);
					got = 1;
				}
				if (!got && forge_git_log(rdir, s->default_branch, NULL, 1, 0, &head, 1) == 1)
					got = 1;
				if (got) {
					snprintf(s->head_sha_short, sizeof(s->head_sha_short), "%s", head.short_sha);
					snprintf(s->head_date, sizeof(s->head_date), "%s", head.date);
					snprintf(s->head_subject, sizeof(s->head_subject), "%.*s",
					         (int)(sizeof(s->head_subject) - 1), head.subject);
				}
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
	char sha[FORGE_MAX_SHA];
	if (resolve_ref_sha_local(repo_dir, ref, sha))
		return 1;
	if (is_hex40(ref)) {
		forge_commit_t tmp;
		if (commit_cache_get(ref, &tmp) || read_commit_local(repo_dir, ref, &tmp) == 0)
			return 1;
	}
	char spec[FORGE_MAX_REF + 16];
	snprintf(spec, sizeof(spec), "%s^{commit}", ref);
	const char *args[] = { "rev-parse", "--verify", "--quiet", spec };
	return run_git_capture(repo_dir, args, 4, NULL, NULL, 256, NULL) == 0 ? 1 : 0;
}

int
forge_git_default_ref(const char *repo_dir, const forge_repo_meta_t *meta,
                      char *out_ref, size_t out_sz)
{
	return forge_git_default_ref_sha(repo_dir, meta, out_ref, out_sz, NULL);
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

	char tree_spec[FORGE_MAX_REF + FORGE_MAX_PATH + 8];
	if (subpath && subpath[0]) {
		if (!forge_valid_rel_path(subpath))
			return -1;
		/* Trailing '/' instructs git ls-tree to require a tree (fails on blobs/gitlinks) */
		snprintf(tree_spec, sizeof(tree_spec), "%s:%s/", ref, subpath);
	} else {
		snprintf(tree_spec, sizeof(tree_spec), "%s", ref);
	}

	char ref_sha[FORGE_MAX_SHA] = { 0 };
	if (!resolve_ref_sha_local(repo_dir, ref, ref_sha) && is_hex40(ref))
		memcpy(ref_sha, ref, 41);

	if (ref_sha[0]) {
		int cached = tree_cache_get(ref_sha, subpath, out, max_out);
		if (cached >= 0)
			return cached;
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
	if (ref_sha[0] && count < max_out)
		tree_cache_put(ref_sha, subpath, out, count);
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

	size_t eff_max = max_bytes ? max_bytes : FORGE_BLOB_MAX_BYTES;
	char ref_sha[FORGE_MAX_SHA] = { 0 };
	if (!resolve_ref_sha_local(repo_dir, ref, ref_sha) && is_hex40(ref))
		memcpy(ref_sha, ref, 41);

	if (ref_sha[0] &&
	    blob_cache_get(ref_sha, path, eff_max, out_data, out_len, out_truncated))
		return 0;

	char spec[FORGE_MAX_REF + FORGE_MAX_PATH + 4];
	snprintf(spec, sizeof(spec), "%s:%s", ref, path);

	/* git cat-file blob rejects trees/commits/gitlinks with exit status 128 */
	int trunc = 0;
	const char *args[] = { "cat-file", "blob", spec };
	int rc = run_git_capture(repo_dir, args, 3, out_data, out_len, eff_max, &trunc);
	if (out_truncated)
		*out_truncated = trunc;
	if (rc == 0 && ref_sha[0] && !trunc && *out_len <= FORGE_BLOB_CACHE_MAX)
		blob_cache_put(ref_sha, path, *out_data, *out_len);
	return rc;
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

	char ref_sha[FORGE_MAX_SHA] = { 0 };
	if (limit == 1 && skip == 0) {
		if (!resolve_ref_sha_local(repo_dir, ref, ref_sha) && is_hex40(ref))
			memcpy(ref_sha, ref, 41);

		if (ref_sha[0]) {
			if (!subpath || !subpath[0]) {
				if (commit_cache_get(ref_sha, &out[0]))
					return 1;
				if (read_commit_local(repo_dir, ref_sha, &out[0]) == 0) {
					commit_cache_put(ref_sha, &out[0]);
					return 1;
				}
			} else if (sublog_cache_get(ref_sha, subpath, &out[0])) {
				return 1;
			}
		}
	}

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

	if (count == 1 && limit == 1 && skip == 0 && ref_sha[0]) {
		if (!subpath || !subpath[0])
			commit_cache_put(ref_sha, &out[0]);
		else
			sublog_cache_put(ref_sha, subpath, &out[0]);
	}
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

	/* Single git invocation for metadata + body + optional unified diff */
	size_t diff_cap = max_diff_bytes ? max_diff_bytes : FORGE_DIFF_MAX_BYTES;
	uint8_t *buf = NULL;
	size_t len = 0;

	if (out_diff) {
		const char *args[] = {
			"show", "--patch", "--no-color", "--root",
			"--format=%H%x1f%h%x1f%P%x1f%an%x1f%ae%x1f%cs%x1f%s%x1e%b%x1d",
			sha
		};
		size_t cap = diff_cap + 65536u;
		if (run_git_capture(repo_dir, args, 6, &buf, &len, cap, NULL) != 0 || !buf)
			return -1;
	} else {
		const char *args[] = {
			"show", "-s",
			"--format=%H%x1f%h%x1f%P%x1f%an%x1f%ae%x1f%cs%x1f%s%x1e%b%x1d",
			sha
		};
		if (run_git_capture(repo_dir, args, 4, &buf, &len, 128u * 1024u, NULL) != 0 || !buf)
			return -1;
	}

	uint8_t *gs = memchr(buf, '\x1d', len);
	size_t meta_len = gs ? (size_t)(gs - buf) : len;
	uint8_t *sep = memchr(buf, '\x1e', meta_len);
	size_t head_len = sep ? (size_t)(sep - buf) : meta_len;

	if (parse_commit_records(buf, head_len, out_commit, 1) != 1) {
		free(buf);
		return -1;
	}
	if (sep && (size_t)(sep - buf + 1) < meta_len) {
		const char *b = (const char *)(sep + 1);
		size_t blen = meta_len - (size_t)(sep - buf + 1);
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

	if (out_diff && gs) {
		const char *d = (const char *)(gs + 1);
		size_t dlen = len - (size_t)(gs - buf + 1);
		while (dlen > 0 && (*d == '\n' || *d == '\r')) {
			d++;
			dlen--;
		}
		if (dlen > diff_cap)
			dlen = diff_cap;
		char *dcopy = malloc(dlen + 1);
		if (dcopy) {
			if (dlen > 0)
				memcpy(dcopy, d, dlen);
			dcopy[dlen] = '\0';
			*out_diff = dcopy;
			if (out_diff_len)
				*out_diff_len = dlen;
		}
	}
	free(buf);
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

static int
fast_ref_cmp(const void *a, const void *b)
{
	const forge_ref_t *ra = (const forge_ref_t *)a;
	const forge_ref_t *rb = (const forge_ref_t *)b;
	if (ra->is_tag != rb->is_tag)
		return (int)ra->is_tag - (int)rb->is_tag; /* branches first */
	if (!ra->is_tag) {
		int am = (strcmp(ra->name, "main") == 0 || strcmp(ra->name, "master") == 0) ? 0 : 1;
		int bm = (strcmp(rb->name, "main") == 0 || strcmp(rb->name, "master") == 0) ? 0 : 1;
		if (am != bm)
			return am - bm;
		return strcmp(ra->name, rb->name);
	}
	return strcmp(rb->name, ra->name); /* newest tags first */
}

static void
collect_loose_refs_rec(const char *dir_path, const char *prefix, uint8_t is_tag,
                       int depth, forge_ref_t *out, size_t *count, size_t max_out)
{
	if (depth > 8 || *count >= max_out)
		return;
	DIR *d = opendir(dir_path);
	if (!d)
		return;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && *count < max_out) {
		const char *name = ent->d_name;
		if (name[0] == '.')
			continue;
		char full[PATH_MAX];
		if ((size_t)snprintf(full, sizeof(full), "%s/%s", dir_path, name) >= sizeof(full))
			continue;
		char rel[FORGE_MAX_REF];
		if (prefix && prefix[0]) {
			if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", prefix, name) >= sizeof(rel))
				continue;
		} else {
			if ((size_t)snprintf(rel, sizeof(rel), "%s", name) >= sizeof(rel))
				continue;
		}
		struct stat st;
		if (stat(full, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			collect_loose_refs_rec(full, rel, is_tag, depth + 1, out, count, max_out);
		} else if (S_ISREG(st.st_mode) && forge_valid_ref(rel)) {
			char sha[FORGE_MAX_SHA];
			if (read_loose_ref_file(full, sha)) {
				forge_ref_t *r = &out[*count];
				memset(r, 0, sizeof(*r));
				r->is_tag = is_tag;
				snprintf(r->name, sizeof(r->name), "%s", rel);
				memcpy(r->sha, sha, 41);
				snprintf(r->short_sha, sizeof(r->short_sha), "%.7s", sha);
				(*count)++;
			}
		}
	}
	closedir(d);
}

int
forge_git_refs_fast(const char *repo_dir, forge_ref_t *out, size_t max_out)
{
	if (!repo_dir || !out || max_out == 0)
		return -1;

	size_t count = 0;
	char path[PATH_MAX];
	if ((size_t)snprintf(path, sizeof(path), "%s/refs/heads", repo_dir) < sizeof(path))
		collect_loose_refs_rec(path, "", 0, 0, out, &count, max_out);
	if ((size_t)snprintf(path, sizeof(path), "%s/refs/tags", repo_dir) < sizeof(path))
		collect_loose_refs_rec(path, "", 1, 0, out, &count, max_out);

	/* Append packed-refs not shadowed by loose refs */
	if ((size_t)snprintf(path, sizeof(path), "%s/packed-refs", repo_dir) < sizeof(path)) {
		FILE *fp = fopen(path, "r");
		if (fp) {
			char line[512];
			while (fgets(line, sizeof(line), fp) && count < max_out) {
				size_t l = strlen(line);
				while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
					line[--l] = '\0';
				if (l <= 42 || line[0] == '#' || line[0] == '^' || line[40] != ' ')
					continue;
				line[40] = '\0';
				if (!is_hex40(line))
					continue;
				const char *rname = line + 41;
				uint8_t is_tag = 0;
				const char *short_name = NULL;
				if (strncmp(rname, "refs/heads/", 11) == 0) {
					is_tag = 0;
					short_name = rname + 11;
				} else if (strncmp(rname, "refs/tags/", 10) == 0) {
					is_tag = 1;
					short_name = rname + 10;
				} else {
					continue;
				}
				if (!forge_valid_ref(short_name))
					continue;

				int dup = 0;
				for (size_t i = 0; i < count; i++) {
					if (out[i].is_tag == is_tag &&
					    strcmp(out[i].name, short_name) == 0)
					{
						dup = 1;
						break;
					}
				}
				if (dup)
					continue;

				size_t snlen = strlen(short_name);
				if (snlen >= sizeof(out[0].name))
					continue;
				forge_ref_t *r = &out[count++];
				memset(r, 0, sizeof(*r));
				r->is_tag = is_tag;
				memcpy(r->name, short_name, snlen + 1);
				memcpy(r->sha, line, 41);
				snprintf(r->short_sha, sizeof(r->short_sha), "%.7s", line);
			}
			fclose(fp);
		}
	}

	if (count > 1)
		qsort(out, count, sizeof(*out), fast_ref_cmp);
	return (int)count;
}

int
forge_git_refs(const char *repo_dir, forge_ref_t *out, size_t max_out)
{
	if (!repo_dir || !out || max_out == 0)
		return -1;

	uint64_t fp = compute_refs_fingerprint(repo_dir);
	int cached = refs_cache_get(repo_dir, fp, out, max_out);
	if (cached >= 0)
		return cached;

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
	if (count < max_out)
		refs_cache_put(repo_dir, fp, out, count);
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
